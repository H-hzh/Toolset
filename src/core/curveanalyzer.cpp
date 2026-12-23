#include "curveanalyzer.h"

#include <QtMath>
#include <algorithm>
#include <cmath>
#include <numeric>

/**
 * @brief 计算曲线数据的基本统计量
 *
 * 包括均值、标准差、最小值、最大值和波动幅度。
 *
 * @param points  曲线数据点列表
 * @return 包含各项统计数据的 CurveStatistics 结构体
 */
CurveStatistics CurveAnalyzer::computeStatistics(const QList<CurvePoint> &points)
{
    CurveStatistics stats;
    if (points.isEmpty()) {
        return stats;
    }

    stats.dataPointCount = points.size();

    double sum = 0;
    double minVal = points.first().yValue;
    double maxVal = points.first().yValue;

    for (const CurvePoint &pt : points) {
        sum += pt.yValue;
        if (pt.yValue < minVal) minVal = pt.yValue;
        if (pt.yValue > maxVal) maxVal = pt.yValue;
    }

    stats.minValue = minVal;
    stats.maxValue = maxVal;
    stats.meanValue = sum / stats.dataPointCount;
    stats.fluctuationRange = maxVal - minVal;

    double sumSqDiff = 0;
    for (const CurvePoint &pt : points) {
        double diff = pt.yValue - stats.meanValue;
        sumSqDiff += diff * diff;
    }
    stats.stdDeviation = qSqrt(sumSqDiff / stats.dataPointCount);

    return stats;
}

/**
 * @brief 分析曲线的整体趋势
 *
 * 流程：SG 平滑 → 线性回归拟合 → 一阶导数拐点检测。
 *
 * @param points           曲线数据点列表
 * @param smoothingWindow  平滑窗口大小（会被调整为不小于 5 的奇数）
 * @return 包含斜率、R²、整体方向和拐点索引的 TrendResult
 */
TrendResult CurveAnalyzer::analyzeTrend(const QList<CurvePoint> &points, int smoothingWindow)
{
    TrendResult result;
    if (points.size() < 3) {
        return result;
    }

    QVector<double> xValues(points.size());
    QVector<double> yValues(points.size());
    for (int i = 0; i < points.size(); ++i) {
        xValues[i] = points.at(i).xValue;
        yValues[i] = points.at(i).yValue;
    }

    // Use Savitzky-Golay smoothing for better accuracy
    QVector<double> smoothed = savitzkyGolaySmooth(yValues, qMax(5, smoothingWindow | 1));

    // The smoother preserves input length and is centered on each sample.
    QVector<double> smoothX(smoothed.size());
    for (int i = 0; i < smoothed.size(); ++i) {
        smoothX[i] = xValues[i];
    }

    // Linear regression on smoothed data
    double slope = 0, intercept = 0, rSquared = 0;
    linearRegression(smoothX, smoothed, &slope, &intercept, &rSquared);

    result.slope = slope;
    result.rSquared = rSquared;

    if (slope > 0.0001) {
        result.overallDirection = TrendResult::Upward;
    } else if (slope < -0.0001) {
        result.overallDirection = TrendResult::Downward;
    } else {
        result.overallDirection = TrendResult::Flat;
    }

    // Turning point detection using first derivative sign change
    // with prominence filtering
    const auto bounds = std::minmax_element(smoothed.begin(), smoothed.end());
    const double signalAmplitude = *bounds.second - *bounds.first;
    result.turningPointIndices = findTurningPoints(smoothed, xValues,
                                                    signalAmplitude * 0.03);

    return result;
}

/**
 * @brief 分析曲线的周期性特征
 *
 * 流程：线性去趋势 → 自相关函数 (ACF) 估计周期 → 峰谷检测。
 *
 * @param points         曲线数据点列表
 * @param peakThreshold  ACF 峰值阈值和峰谷检测的突出度比例
 * @return 包含周期性标志、估计周期、峰谷索引的 PeriodicityResult
 */
PeriodicityResult CurveAnalyzer::analyzePeriodicity(const QList<CurvePoint> &points, double peakThreshold)
{
    PeriodicityResult result;
    if (points.size() < 6) {
        return result;
    }

    QVector<double> yValues(points.size());
    QVector<double> xValues(points.size());
    for (int i = 0; i < points.size(); ++i) {
        yValues[i] = points.at(i).yValue;
        xValues[i] = points.at(i).xValue;
    }

    // Remove linear trend
    double slope = 0, intercept = 0, rSq = 0;
    linearRegression(xValues, yValues, &slope, &intercept, &rSq);

    QVector<double> detrended(yValues.size());
    for (int i = 0; i < yValues.size(); ++i) {
        detrended[i] = yValues[i] - (slope * xValues[i] + intercept);
    }

    // Bound the quadratic autocorrelation cost for long extracted traces.
    // Keep a uniform stride and convert the detected lag back to source samples.
    const int maxAcfSamples = 4096;
    const int sampleStride = qMax(1, (detrended.size() + maxAcfSamples - 1) / maxAcfSamples);
    QVector<double> periodicitySamples;
    periodicitySamples.reserve((detrended.size() + sampleStride - 1) / sampleStride);
    for (int i = 0; i < detrended.size(); i += sampleStride)
        periodicitySamples.append(detrended[i]);

    // Smooth the detrended signal for better peak detection.
    QVector<double> smoothed = savitzkyGolaySmooth(periodicitySamples, 5);

    // Autocorrelation for periodicity estimation (bounded to maxAcfSamples).
    QVector<double> acf = autocorrelation(smoothed);

    // 在ACF中寻找第一个显著峰值（跳过lag=0和lag=1），其对应lag即为估计周期
    double maxAcf = 0;
    int bestLag = 0;
    for (int lag = 3; lag < acf.size() / 2; ++lag) {
        if (acf[lag] > peakThreshold && acf[lag] > maxAcf) {
            // Check if it's a local maximum
            if (lag + 1 < acf.size() && acf[lag] > acf[lag - 1] && acf[lag] > acf[lag + 1]) {
                maxAcf = acf[lag];
                bestLag = lag;
            }
        }
    }

    if (bestLag > 0) {
        result.isPeriodic = true;
        result.estimatedPeriod = static_cast<double>(bestLag * sampleStride);
        result.autocorrelationPeakValue = maxAcf;
    }

    // Peak and valley detection with prominence filtering
    double amplitude = *std::max_element(yValues.begin(), yValues.end()) -
                       *std::min_element(yValues.begin(), yValues.end());
    double prominenceThreshold = amplitude * peakThreshold;

    result.peakIndices = findLocalPeaks(yValues, prominenceThreshold, true);
    result.valleyIndices = findLocalPeaks(yValues, prominenceThreshold, false);

    return result;
}

/**
 * @brief 简单移动平均平滑
 * @param values      输入数据序列
 * @param windowSize  移动窗口大小
 * @return 平滑后的数据序列，长度为 values.size() - windowSize + 1
 */
QVector<double> CurveAnalyzer::movingAverage(const QVector<double> &values, int windowSize)
{
    if (windowSize <= 1 || values.size() <= windowSize) {
        return values;
    }

    QVector<double> result;
    result.reserve(values.size() - windowSize + 1);

    double windowSum = 0;
    for (int i = 0; i < windowSize; ++i) {
        windowSum += values[i];
    }
    result.append(windowSum / windowSize);

    for (int i = windowSize; i < values.size(); ++i) {
        windowSum += values[i] - values[i - windowSize];
        result.append(windowSum / windowSize);
    }

    return result;
}

/**
 * @brief 二阶局部多项式 Savitzky-Golay 平滑
 *
 * 使用最小二乘拟合局部二次多项式，短序列自动缩小窗口并保持输出长度。
 *
 * @param values      输入数据序列
 * @param windowSize  平滑窗口大小
 * @return 平滑后的数据序列，长度与输入相同
 */
QVector<double> CurveAnalyzer::savitzkyGolaySmooth(const QVector<double> &values, int windowSize)
{
    const int n = values.size();
    if (n < 3)
        return values;

    // Keep a centered odd window that fits the signal. The output always has
    // exactly n samples, aligned with the original x coordinates.
    if (windowSize < 3)
        windowSize = 3;
    if (windowSize % 2 == 0)
        --windowSize;
    if (windowSize > n)
        windowSize = (n % 2 == 0) ? n - 1 : n;
    if (windowSize < 3)
        return values;

    const int half = windowSize / 2;
    QVector<double> result(n);

    // Fit a local quadratic by least squares and evaluate it at the current
    // sample (t=0). This is a true second-order Savitzky-Golay operation and
    // preserves linear trends instead of flattening them with positive weights.
    for (int i = 0; i < n; ++i)
    {
        const int windowStart = qBound(0, i - half, n - windowSize);
        double s1 = 0.0, s2 = 0.0, s3 = 0.0, s4 = 0.0;
        double sy = 0.0, sty = 0.0, st2y = 0.0;

        for (int j = 0; j < windowSize; ++j)
        {
            const double t = static_cast<double>(windowStart + j - i);
            const double t2 = t * t;
            const double y = values[windowStart + j];
            s1 += t;
            s2 += t2;
            s3 += t2 * t;
            s4 += t2 * t2;
            sy += y;
            sty += t * y;
            st2y += t2 * y;
        }

        // Solve the 3x3 normal equations for a + b*t + c*t^2.
        double a[3][4] = {
            {static_cast<double>(windowSize), s1, s2, sy},
            {s1, s2, s3, sty},
            {s2, s3, s4, st2y}
        };

        bool solvable = true;
        for (int col = 0; col < 3; ++col)
        {
            int pivot = col;
            for (int row = col + 1; row < 3; ++row)
            {
                if (std::abs(a[row][col]) > std::abs(a[pivot][col]))
                    pivot = row;
            }
            if (std::abs(a[pivot][col]) < 1e-12)
            {
                solvable = false;
                break;
            }
            if (pivot != col)
            {
                for (int k = col; k < 4; ++k)
                    std::swap(a[pivot][k], a[col][k]);
            }

            const double divisor = a[col][col];
            for (int k = col; k < 4; ++k)
                a[col][k] /= divisor;

            for (int row = 0; row < 3; ++row)
            {
                if (row == col)
                    continue;
                const double factor = a[row][col];
                for (int k = col; k < 4; ++k)
                    a[row][k] -= factor * a[col][k];
            }
        }

        result[i] = solvable ? a[0][3] : values[i];
    }

    return result;
}

/**
 * @brief 最小二乘法线性回归
 *
 * 对输入数据拟合 y = slope * x + intercept，并计算 R² 决定系数。
 *
 * @param x          自变量数据序列
 * @param y          因变量数据序列
 * @param slope      [out] 回归斜率，可为 nullptr
 * @param intercept  [out] 回归截距，可为 nullptr
 * @param rSquared   [out] R² 决定系数，可为 nullptr
 */
void CurveAnalyzer::linearRegression(const QVector<double> &x, const QVector<double> &y,
                                      double *slope, double *intercept, double *rSquared)
{
    int n = qMin(x.size(), y.size());
    if (n < 2) {
        if (slope) *slope = 0;
        if (intercept) *intercept = 0;
        if (rSquared) *rSquared = 0;
        return;
    }

    double sumX = 0, sumY = 0, sumXY = 0, sumX2 = 0, sumY2 = 0;
    for (int i = 0; i < n; ++i) {
        sumX += x[i];
        sumY += y[i];
        sumXY += x[i] * y[i];
        sumX2 += x[i] * x[i];
        sumY2 += y[i] * y[i];
    }

    double denom = n * sumX2 - sumX * sumX;
    if (qAbs(denom) < 1e-12) {
        if (slope) *slope = 0;
        if (intercept) *intercept = sumY / n;
        if (rSquared) *rSquared = 0;
        return;
    }

    double s = (n * sumXY - sumX * sumY) / denom;
    double b = (sumY - s * sumX) / n;

    if (slope) *slope = s;
    if (intercept) *intercept = b;

    if (rSquared) {
        double ssRes = 0, ssTot = 0;
        double meanY = sumY / n;
        for (int i = 0; i < n; ++i) {
            double fitted = s * x[i] + b;
            ssRes += (y[i] - fitted) * (y[i] - fitted);
            ssTot += (y[i] - meanY) * (y[i] - meanY);
        }
        *rSquared = (ssTot > 0) ? 1.0 - ssRes / ssTot : 0;
    }
}

/**
 * @brief 计算归一化自相关函数 (ACF)
 *
 * 用于检测信号的周期性，返回各 lag 下的自相关系数。
 *
 * @param values  输入数据序列
 * @return 自相关系数序列，长度与输入相同，lag=0 处为 1.0
 */
QVector<double> CurveAnalyzer::autocorrelation(const QVector<double> &values)
{
    int n = values.size();
    if (n < 2) {
        return {1.0};
    }

    double mean = 0;
    for (double v : values) mean += v;
    mean /= n;

    double variance = 0;
    for (double v : values) variance += (v - mean) * (v - mean);

    if (variance < 1e-12) {
        QVector<double> acf(n, 0);
        acf[0] = 1.0;
        return acf;
    }

    QVector<double> acf(n);
    for (int lag = 0; lag < n; ++lag) {
        double sum = 0;
        for (int i = 0; i < n - lag; ++i) {
            sum += (values[i] - mean) * (values[i + lag] - mean);
        }
        acf[lag] = sum / variance;
    }

    return acf;
}

/**
 * @brief 检测曲线的拐点（一阶导数符号变化位置）
 *
 * 基于一阶导数符号变化检测拐点，配合局部幅度阈值过滤虚假拐点。
 *
 * @param smoothed     平滑后的数据序列
 * @param xValues      原始 x 坐标序列，用于索引映射
 * @param minAmplitude 局部最小振幅阈值，低于此值的波动被忽略
 * @return 拐点在原始数据中的索引列表
 */
QList<int> CurveAnalyzer::findTurningPoints(const QVector<double> &smoothed,
                                             const QVector<double> &xValues,
                                             double minAmplitude)
{
    QList<int> turningPoints;
    if (smoothed.size() < 3 || xValues.isEmpty())
        return turningPoints;

    QVector<double> derivative(smoothed.size() - 1);
    for (int i = 0; i < smoothed.size() - 1; ++i)
        derivative[i] = smoothed[i + 1] - smoothed[i];

    // Ignore zero-slope samples while tracking direction. This detects a
    // turning point even when the curve has a flat-topped/flat-bottomed plateau.
    int previousSign = 0;
    int previousDerivativeIndex = -1;
    for (int i = 0; i < derivative.size(); ++i)
    {
        const double delta = derivative[i];
        const int sign = (delta > 1e-12) ? 1 : ((delta < -1e-12) ? -1 : 0);
        if (sign == 0)
            continue;

        if (previousSign != 0 && sign != previousSign)
        {
            const int turningIdx = qBound(0,
                (previousDerivativeIndex + i + 1) / 2,
                smoothed.size() - 1);

            double localMax = smoothed[turningIdx];
            double localMin = smoothed[turningIdx];
            const int searchRange = qMax(3, smoothed.size() / 10);
            const int start = qMax(0, turningIdx - searchRange);
            const int end = qMin(smoothed.size() - 1, turningIdx + searchRange);
            for (int j = start; j <= end; ++j)
            {
                localMax = qMax(localMax, smoothed[j]);
                localMin = qMin(localMin, smoothed[j]);
            }

            if (localMax - localMin >= minAmplitude)
            {
                const int originalIndex = qMin(turningIdx, xValues.size() - 1);
                if (turningPoints.isEmpty() || turningPoints.last() != originalIndex)
                    turningPoints.append(originalIndex);
            }
        }

        previousSign = sign;
        previousDerivativeIndex = i;
    }

    return turningPoints;
}

/**
 * @brief 检测局部峰值或谷值
 *
 * 基于 prominence（突出度）过滤，避免噪声引起的虚假极值。
 *
 * @param values         输入数据序列
 * @param minProminence  最小突出度阈值
 * @param findPeaks      true 检测峰值，false 检测谷值
 * @return 峰值或谷值在数据中的索引列表
 */
QList<int> CurveAnalyzer::findLocalPeaks(const QVector<double> &values,
                                              double minProminence, bool findPeaks)
{
    QList<int> peaks;
    if (values.size() < 3)
        return peaks;

    const int searchRange = qMax(3, values.size() / 8);
    const double epsilon = 1e-12;
    int i = 1;
    while (i < values.size() - 1)
    {
        const int plateauStart = i;
        int plateauEnd = i;
        while (plateauEnd + 1 < values.size() - 1 &&
               std::abs(values[plateauEnd + 1] - values[plateauStart]) <= epsilon)
        {
            ++plateauEnd;
        }

        const double candidate = values[plateauStart];
        const bool isExtreme = findPeaks
            ? (candidate > values[plateauStart - 1] && candidate > values[plateauEnd + 1])
            : (candidate < values[plateauStart - 1] && candidate < values[plateauEnd + 1]);

        if (isExtreme)
        {
            const int index = (plateauStart + plateauEnd) / 2;
            double leftBase = candidate;
            double rightBase = candidate;

            for (int j = qMax(0, plateauStart - searchRange); j < plateauStart; ++j)
            {
                if (findPeaks)
                    leftBase = qMin(leftBase, values[j]);
                else
                    leftBase = qMax(leftBase, values[j]);
            }
            for (int j = plateauEnd + 1;
                 j < qMin(values.size(), plateauEnd + searchRange + 1); ++j)
            {
                if (findPeaks)
                    rightBase = qMin(rightBase, values[j]);
                else
                    rightBase = qMax(rightBase, values[j]);
            }

            const double base = findPeaks ? qMax(leftBase, rightBase)
                                          : qMin(leftBase, rightBase);
            const double prominence = findPeaks ? candidate - base : base - candidate;
            if (prominence >= minProminence)
                peaks.append(index);
        }

        i = plateauEnd + 1;
    }

    return peaks;
}
