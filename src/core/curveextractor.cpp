#include "curveextractor.h"

#ifdef USE_OPENCV

#include <QDir>
#include <QFileInfo>
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

/**
 * @brief 从单帧图像中提取曲线数据点
 *
 * 整体流程：检测图表区域 → HSV颜色分割曲线 → 逐列扫描追踪曲线 → 像素坐标映射为数据坐标
 *
 * @param frame 输入帧图像
 * @param frameIndex 帧序号
 * @param config 分析配置（含HSV阈值、坐标范围等）
 * @return 提取到的曲线数据点列表
 */
QList<CurvePoint> CurveExtractor::extractFromFrame(const cv::Mat &frame,
                                                   int frameIndex,
                                                   const AnalysisConfig &config)
{
    QList<CurvePoint> points;
    if (frame.empty())
        return points;

    // 1. 确定图表区域：自动检测坐标轴，或使用整帧
    cv::Rect chartRegion;
    if (config.autoDetectAxes)
    {
        if (!detectChartRegion(frame, chartRegion))
        {
            chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
        }
    }
    else
    {
        chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
    }

    // 2. HSV颜色阈值分割，提取曲线像素掩码
    cv::Mat mask = isolateCurvePixels(frame, config, chartRegion);

    // 3. 逐列扫描追踪曲线，带亚像素精度
    QList<QPointF> pixelPoints = traceCurveSubpixel(mask, chartRegion);

    // 4. 将像素坐标映射为真实数据坐标
    for (const QPointF &px : pixelPoints)
    {
        points.append(mapPixelToData(px.x(), px.y(), chartRegion, config));
    }

    return points;
}

/**
 * @brief 从单帧图像中提取多条曲线数据点
 *
 * 对每条曲线分别使用各自的HSV范围进行颜色分割和追踪，共享同一图表区域检测结果。
 *
 * @param frame 输入帧图像
 * @param frameIndex 帧序号
 * @param ranges 各条曲线的HSV颜色范围列表
 * @param config 分析配置（含坐标映射等参数）
 * @return 每条曲线对应的数据点列表，外层列表与 ranges 一一对应
 */
QList<QList<CurvePoint>> CurveExtractor::extractMultiCurvesFromFrame(
    const cv::Mat &frame, int frameIndex,
    const QList<CurveHSVRange> &ranges,
    const AnalysisConfig &config)
{
    QList<QList<CurvePoint>> results;
    if (frame.empty() || ranges.isEmpty())
    {
        return results;
    }

    // Detect chart region once, shared by all curves
    cv::Rect chartRegion;
    if (config.autoDetectAxes)
    {
        if (!detectChartRegion(frame, chartRegion))
        {
            chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
        }
    }
    else
    {
        chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
    }

    for (const CurveHSVRange &range : ranges)
    {
        // Build a temporary config with this curve's HSV range
        AnalysisConfig curveConfig = config;
        curveConfig.curveHueMin = range.hueMin;
        curveConfig.curveHueMax = range.hueMax;
        curveConfig.curveSatMin = range.satMin;
        curveConfig.curveValMin = range.valMin;

        cv::Mat mask = isolateCurvePixels(frame, curveConfig, chartRegion);
        QList<QPointF> pixelPoints = traceCurveSubpixel(mask, chartRegion);

        QList<CurvePoint> curvePoints;
        for (const QPointF &px : pixelPoints)
        {
            CurvePoint pt = mapPixelToData(px.x(), px.y(), chartRegion, curveConfig);
            pt.frameIndex = frameIndex;
            curvePoints.append(pt);
        }
        results.append(curvePoints);
    }

    return results;
}

/**
 * @brief 自动检测图表区域（坐标轴围成的绘图区）
 *
 * 主方案：形态学提取横/竖线 → 找最底水平线(X轴) + 最左垂直线(Y轴) → 确定绘图区域
 * 备选方案：Hough直线检测
 *
 * @param frame 输入帧图像
 * @param chartRegion 输出参数，检测到的图表区域矩形
 * @return 检测成功返回 true，失败返回 false
 */
bool CurveExtractor::detectChartRegion(const cv::Mat &frame, cv::Rect &chartRegion)
{
    if (frame.empty() || (frame.channels() != 1 && frame.channels() != 3 && frame.channels() != 4))
    {
        return false;
    }

    cv::Mat gray;
    if (frame.channels() == 1)
        gray = frame;
    else if (frame.channels() == 4)
        cv::cvtColor(frame, gray, cv::COLOR_BGRA2GRAY);
    else
        cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);

    // 自适应二值化，对光照不均匀的图表更鲁棒
    cv::Mat binary;
    cv::adaptiveThreshold(gray, binary, 255, cv::ADAPTIVE_THRESH_GAUSSIAN_C,
                          cv::THRESH_BINARY_INV, 15, 5);

    // 用细长核做形态学开运算，分别提取水平线和垂直线
    cv::Mat hKernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(50, 1));
    cv::Mat vKernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(1, 50));

    cv::Mat hLines, vLines;
    cv::morphologyEx(binary, hLines, cv::MORPH_OPEN, hKernel);
    cv::morphologyEx(binary, vLines, cv::MORPH_OPEN, vKernel);

    // The top plot boundary is often a dashed grid line rather than a solid
    // frame. Find the first row with enough dark pixels across the plot width;
    // ignore the Y-axis itself and tick labels to the left.
    auto findTopPlotBoundary = [&](int left, int bottom) -> int
    {
        const int x0 = std::max(0, left + 8);
        const int x1 = std::max(x0, frame.cols - 8);
        const int span = x1 - x0;
        if (span < 60)
            return -1;
        const int minRowPixels = std::max(8, span / 12);
        const int searchEnd = std::max(2, bottom - 20);
        for (int y = 2; y < searchEnd; ++y)
        {
            int darkPixels = 0;
            const uchar *row = binary.ptr<uchar>(y);
            for (int x = x0; x < x1; ++x)
                darkPixels += row[x] > 0;
            if (darkPixels >= minRowPixels)
                return y;
        }
        return -1;
    };

    // 从图像下半部分向下扫描，找最底部的水平线（即X轴）
    // 使用连通域分析：找每行中最长的连续线段，避免虚线网格被误判为X轴
    int bestHorizontalY = -1;
    int minHLineLen = frame.cols / 3; // 最短线段长度阈值
    for (int y = frame.rows - 1; y >= frame.rows / 2; --y)
    {
        int longestRun = 0;
        int curRun = 0;
        for (int x = 0; x < frame.cols; ++x)
        {
            if (hLines.at<uchar>(y, x) > 0)
            {
                curRun++;
            }
            else
            {
                if (curRun > longestRun)
                    longestRun = curRun;
                curRun = 0;
            }
        }
        if (curRun > longestRun)
            longestRun = curRun;
        if (longestRun > minHLineLen)
        {
            bestHorizontalY = y;
            break;
        }
    }

    // 从图像左半部分向右扫描，找最左侧的垂直线（即Y轴）
    // 使用连通域分析：找每列中最长的连续线段，避免虚线网格被误判为Y轴
    int bestVerticalX = -1;
    int minVLineLen = frame.rows / 3; // 最短线段长度阈值
    for (int x = 0; x < frame.cols / 2; ++x)
    {
        int longestRun = 0;
        int curRun = 0;
        for (int y = 0; y < frame.rows; ++y)
        {
            if (vLines.at<uchar>(y, x) > 0)
            {
                curRun++;
            }
            else
            {
                if (curRun > longestRun)
                    longestRun = curRun;
                curRun = 0;
            }
        }
        if (curRun > longestRun)
            longestRun = curRun;
        if (longestRun > minVLineLen)
        {
            bestVerticalX = x;
            break;
        }
    }

    // 两条线都找到 → 以交点为基准确定图表区域（留5px边距）
    if (bestHorizontalY > 0 && bestVerticalX > 0)
    {
        const int margin = 5;
        const int left = std::max(0, bestVerticalX + margin);
        const int right = std::min(frame.cols, frame.cols - margin);
        const int bottom = std::min(frame.rows, bestHorizontalY - margin);
        const int detectedTop = findTopPlotBoundary(left, bottom);
        const int top = detectedTop >= 0 ? std::max(0, detectedTop - 1) : 0;
        if (right - left > 50 && bottom - top > 50)
        {
            chartRegion = cv::Rect(left, top, right - left, bottom - top);
            return true;
        }
    }

    // 备选方案：形态学失败时，用Canny边缘 + Hough直线检测
    cv::Mat edges;
    cv::Canny(gray, edges, 50, 150);
    std::vector<cv::Vec4i> lines;
    cv::HoughLinesP(edges, lines, 1, CV_PI / 180, 80, 50, 10);

    // 在Hough线中找最底部水平线和最左侧垂直线
    int fallbackHY = -1, fallbackVX = -1;
    for (const cv::Vec4i &line : lines)
    {
        int dx = std::abs(line[2] - line[0]);
        int dy = std::abs(line[3] - line[1]);
        // 近似水平的线（dy<5, 长度>100px）
        if (dy < 5 && dx > 100)
        {
            int y = (line[1] + line[3]) / 2;
            if (fallbackHY < 0 || y > fallbackHY)
                fallbackHY = y;
        }
        // 近似垂直的线（dx<5, 长度>100px）
        if (dx < 5 && dy > 100)
        {
            int x = (line[0] + line[2]) / 2;
            if (fallbackVX < 0 || x < fallbackVX)
                fallbackVX = x;
        }
    }

    if (fallbackHY > 0 && fallbackVX > 0)
    {
        const int left = fallbackVX + 5;
        const int bottom = fallbackHY - 5;
        const int detectedTop = findTopPlotBoundary(left, bottom);
        const int top = detectedTop >= 0 ? std::max(0, detectedTop - 1) : 5;
        chartRegion = cv::Rect(left, top,
                               frame.cols - left - 5, bottom - top);
        return chartRegion.width > 50 && chartRegion.height > 50;
    }

    return false;
}

/**
 * @brief 用HSV颜色阈值从帧中分割出曲线像素
 *
 * 流程：BGR→HSV → inRange阈值分割 → 开运算去噪 → 闭运算填补空洞 → 去除小连通域
 *
 * @param frame 输入帧图像
 * @param config 分析配置（含HSV阈值范围、背景抑制开关等）
 * @param chartRegion 图表区域，仅在此区域内处理
 * @return 曲线像素的二值掩码（255=曲线，0=背景）
 */
cv::Mat CurveExtractor::isolateCurvePixels(const cv::Mat &frame, const AnalysisConfig &config,
                                           const cv::Rect &chartRegion)
{
    cv::Mat hsv;
    cv::cvtColor(frame, hsv, cv::COLOR_BGR2HSV);

    // 用配置的HSV范围做阈值分割，生成二值掩码
    // 处理色相环绕（如红色跨越0/179边界，curveHueMin > curveHueMax）
    cv::Mat mask;
    if (config.curveHueMin <= config.curveHueMax)
    {
        cv::inRange(hsv,
                    cv::Scalar(config.curveHueMin, config.curveSatMin, config.curveValMin),
                    cv::Scalar(config.curveHueMax, 255, 255),
                    mask);
    }
    else
    {
        cv::Mat mask1, mask2;
        cv::inRange(hsv,
                    cv::Scalar(config.curveHueMin, config.curveSatMin, config.curveValMin),
                    cv::Scalar(179, 255, 255),
                    mask1);
        cv::inRange(hsv,
                    cv::Scalar(0, config.curveSatMin, config.curveValMin),
                    cv::Scalar(config.curveHueMax, 255, 255),
                    mask2);
        cv::bitwise_or(mask1, mask2, mask);
    }

    // 闭运算：先填补曲线中的小间隙，避免线段断裂
    // 开运算：再清理孤立噪点，但只在掩码足够稳定时执行
    cv::Mat openKernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    // 增大闭运算核以更好地连接断裂的细线，但保持椭圆形以保留细节
    cv::Mat closeKernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(mask, mask, cv::MORPH_CLOSE, closeKernel);
    if (cv::countNonZero(mask) > 20)
    {
        cv::morphologyEx(mask, mask, cv::MORPH_OPEN, openKernel);
    }

    // 背景抑制：去除与背景色匹配的像素（网格线、彩色背景等）
    cv::Rect region = (chartRegion.width > 0 && chartRegion.height > 0)
                          ? chartRegion
                          : cv::Rect(0, 0, frame.cols, frame.rows);

    int regionArea = region.width * region.height;
    int maskCount = 0;
    if (regionArea > 0)
    {
        maskCount = cv::countNonZero(mask(region));
    }

    cv::Mat bgMask;
    if (config.enableBackgroundSuppression)
    {
        bgMask = suppressBackground(frame, region);
    }

    if (!bgMask.empty() && regionArea > 0)
    {
        cv::Mat masked;
        cv::bitwise_and(mask, bgMask, masked);
        int maskedCount = cv::countNonZero(masked(region));
        int minFgThreshold = std::max(100, regionArea / 50);
        int minKeepCount = std::max(20, maskCount / 10);

        if (maskedCount >= minFgThreshold && maskedCount >= minKeepCount)
        {
            mask = masked;
        }
        else
        {
            // 背景抑制结果过稀疏或误删曲线时，保留原始 HSV 掩码
        }
    }

    removeAxisLines(mask, region);

    // 去除面积小于1像素的连通域，保留细线段
    removeSmallComponents(mask, 1);

    return mask;
}

/**
 * @brief 去除二值掩码中靠近图表边框的坐标轴线段
 *
 * 通过连通域分析，识别并清除紧贴图表区域四边的细长连通域（坐标轴线）。
 *
 * @param binaryMask 输入输出：二值掩码，会被原地修改
 * @param chartRegion 图表区域矩形，用于判断连通域是否贴近边框
 */
void CurveExtractor::removeAxisLines(cv::Mat &binaryMask, const cv::Rect &chartRegion)
{
    if (binaryMask.empty() || chartRegion.width <= 0 || chartRegion.height <= 0)
    {
        return;
    }

    cv::Mat labels, stats, centroids;
    int nLabels = cv::connectedComponentsWithStats(binaryMask, labels, stats, centroids, 8);
    for (int i = 1; i < nLabels; ++i)
    {
        int left = stats.at<int>(i, cv::CC_STAT_LEFT);
        int top = stats.at<int>(i, cv::CC_STAT_TOP);
        int width = stats.at<int>(i, cv::CC_STAT_WIDTH);
        int height = stats.at<int>(i, cv::CC_STAT_HEIGHT);
        int area = stats.at<int>(i, cv::CC_STAT_AREA);
        if (area < 20)
        {
            continue;
        }

        int right = left + width;
        int bottom = top + height;
        bool nearLeft = std::abs(left - chartRegion.x) <= 4;
        bool nearRight = std::abs(right - (chartRegion.x + chartRegion.width)) <= 4;
        bool nearTop = std::abs(top - chartRegion.y) <= 4;
        bool nearBottom = std::abs(bottom - (chartRegion.y + chartRegion.height)) <= 4;

        bool verticalBorder = (nearLeft || nearRight) && height > chartRegion.height / 4 && width > 0 && static_cast<double>(height) / width > 5.0;
        bool horizontalBorder = (nearTop || nearBottom) && width > chartRegion.width / 4 && height > 0 && static_cast<double>(width) / height > 5.0;
        if (verticalBorder || horizontalBorder)
        {
            binaryMask.setTo(0, labels == i);
        }
    }
}

/**
 * @brief 去除二值掩码中面积过小的连通域（噪声过滤）
 *
 * 同时过滤面积虽小但呈近方形的区域（通常是文字、图例、刻度等非曲线元素）。
 *
 * @param binaryMask 输入输出：二值掩码，会被原地修改
 * @param minSize 最小面积阈值，低于此值的连通域将被置零
 */
void CurveExtractor::removeSmallComponents(cv::Mat &binaryMask, int minSize)
{
    cv::Mat labels, stats, centroids;
    int nLabels = cv::connectedComponentsWithStats(binaryMask, labels, stats, centroids, 8);

    // 预计算每个连通域是否应被移除
    QVector<bool> remove(nLabels, false);
    for (int i = 1; i < nLabels; ++i)
    {
        int area = stats.at<int>(i, cv::CC_STAT_AREA);
        if (area < minSize)
        {
            remove[i] = true;
            continue;
        }
        // 过滤近方形的小区域（文字/图例/刻度，曲线是长条形）
        int w = stats.at<int>(i, cv::CC_STAT_WIDTH);
        int h = stats.at<int>(i, cv::CC_STAT_HEIGHT);
        double aspect = (w > 0 && h > 0) ? static_cast<double>(std::max(w, h)) / std::min(w, h) : 1.0;
        if (area < 100 && aspect < 2.5)
        {
            remove[i] = true;
        }
    }

    // Single pass: remove pixels belonging to filtered components
    for (int y = 0; y < labels.rows; ++y)
    {
        const int *labelRow = labels.ptr<int>(y);
        uchar *maskRow = binaryMask.ptr<uchar>(y);
        for (int x = 0; x < labels.cols; ++x)
        {
            int lbl = labelRow[x];
            if (lbl > 0 && remove[lbl])
            {
                maskRow[x] = 0;
            }
        }
    }
}

/**
 * @brief 从图表边缘采样背景色并生成背景抑制掩码
 *
 * 流程：边缘采样 → 构建HSV直方图找主背景色 → 计算像素与背景色的HSV距离 → 二值化 + 形态学精化
 * 返回的掩码中 255=前景(曲线)，0=背景，可直接与HSV分割结果做AND操作
 *
 * @param frame 输入帧图像
 * @param chartRegion 图表区域，背景色从其边缘采样
 * @return 前景掩码（255=前景，0=背景），采样失败时返回全255掩码或空Mat
 */
cv::Mat CurveExtractor::suppressBackground(const cv::Mat &frame, const cv::Rect &chartRegion)
{
    if (frame.empty() || chartRegion.width < 20 || chartRegion.height < 20)
    {
        return cv::Mat();
    }

    cv::Mat hsv;
    cv::cvtColor(frame, hsv, cv::COLOR_BGR2HSV);

    // 边缘采样区域（图表区域的上下左右各8px条带，排除最外圈坐标轴标签）
    int stripW = std::min(8, chartRegion.width / 10);
    int stripH = std::min(8, chartRegion.height / 10);
    cv::Rect top(chartRegion.x + stripW, chartRegion.y,
                 chartRegion.width - stripW * 2, stripH);
    cv::Rect bottom(chartRegion.x + stripW, chartRegion.y + chartRegion.height - stripH,
                    chartRegion.width - stripW * 2, stripH);
    cv::Rect left(chartRegion.x, chartRegion.y + stripH,
                  stripW, chartRegion.height - stripH * 2);
    cv::Rect right(chartRegion.x + chartRegion.width - stripW, chartRegion.y + stripH,
                   stripW, chartRegion.height - stripH * 2);

    // 裁剪到图像范围
    auto clamp = [&](cv::Rect r)
    {
        r &= cv::Rect(0, 0, frame.cols, frame.rows);
        return r.area() > 0 ? r : cv::Rect();
    };
    cv::Rect rects[] = {clamp(top), clamp(bottom), clamp(left), clamp(right)};

    // 用色相直方图找主背景色
    int hueHist[180] = {};
    int bgSampleCount = 0;
    for (const cv::Rect &r : rects)
    {
        if (r.area() == 0)
            continue;
        for (int y = r.y; y < r.y + r.height; y += 2)
        {
            for (int x = r.x; x < r.x + r.width; x += 2)
            {
                cv::Vec3b px = hsv.at<cv::Vec3b>(y, x);
                if (px[1] < 30)
                    continue; // 跳过低饱和度（灰白）像素
                hueHist[px[0]]++;
                bgSampleCount++;
            }
        }
    }

    // 如果有色相样本，找主峰；否则回退到灰度背景处理
    int bgHue = -1;
    if (bgSampleCount > 20)
    {
        // 平滑直方图（5-bin移动平均）
        int smoothed[180];
        for (int i = 0; i < 180; ++i)
        {
            int sum = 0;
            for (int d = -2; d <= 2; ++d)
                sum += hueHist[(i + d + 180) % 180];
            smoothed[i] = sum / 5;
        }
        int peakBin = 0, peakVal = 0;
        for (int i = 0; i < 180; ++i)
        {
            if (smoothed[i] > peakVal)
            {
                peakVal = smoothed[i];
                peakBin = i;
            }
        }
        bgHue = peakBin;
    }

    // 计算背景色的均值HSV（色相必须按圆周变量求均值）
    double sumHSin = 0, sumHCos = 0, sumS = 0, sumV = 0;
    int bgCount = 0;
    for (const cv::Rect &r : rects)
    {
        if (r.area() == 0)
            continue;
        for (int y = r.y; y < r.y + r.height; y += 2)
        {
            for (int x = r.x; x < r.x + r.width; x += 2)
            {
                cv::Vec3b px = hsv.at<cv::Vec3b>(y, x);
                if (bgHue >= 0)
                {
                    // 只统计色相接近主峰的像素
                    int dist = std::min(std::abs(px[0] - bgHue), 180 - std::abs(px[0] - bgHue));
                    if (dist > 20)
                        continue;
                }
                const double hueAngle = static_cast<double>(px[0]) * 2.0 * CV_PI / 180.0;
                sumHSin += std::sin(hueAngle);
                sumHCos += std::cos(hueAngle);
                sumS += px[1];
                sumV += px[2];
                bgCount++;
            }
        }
    }

    if (bgCount < 10)
    {
        // 无法确定背景色，返回全前景掩码（不做抑制）
        return cv::Mat(frame.size(), CV_8UC1, cv::Scalar(255));
    }

    double meanH = std::atan2(sumHSin, sumHCos) * 180.0 / (2.0 * CV_PI);
    if (meanH < 0.0)
        meanH += 180.0;
    double meanS = sumS / bgCount;
    double meanV = sumV / bgCount;

    // 对图表区域内每个像素，判断是否属于背景
    cv::Mat bgMask = cv::Mat::zeros(frame.size(), CV_8UC1);
    int x0 = std::max(0, chartRegion.x);
    int y0 = std::max(0, chartRegion.y);
    int x1 = std::min(frame.cols, chartRegion.x + chartRegion.width);
    int y1 = std::min(frame.rows, chartRegion.y + chartRegion.height);

    // 阈值：色相距离、饱和度/明度距离
    // 有色背景：HSV欧氏距离 < 阈值 → 背景
    // 灰色背景：低饱和度 → 背景
    double hThresh = 25.0;  // 色相距离阈值
    double svThresh = 80.0; // 饱和度+明度距离阈值

    for (int y = y0; y < y1; ++y)
    {
        const cv::Vec3b *hsvRow = hsv.ptr<cv::Vec3b>(y);
        uchar *outRow = bgMask.ptr<uchar>(y);
        for (int x = x0; x < x1; ++x)
        {
            int h = hsvRow[x][0];
            int s = hsvRow[x][1];
            int v = hsvRow[x][2];

            // 低饱和度（灰色/白色/黑色）→ 背景
            if (s < 15)
            {
                outRow[x] = 0;
                continue;
            }

            // 有色背景匹配：色相距离 + 饱和度/明度距离
            if (bgHue >= 0)
            {
                int hDist = std::min(std::abs(h - (int)meanH), 180 - std::abs(h - (int)meanH));
                double svDist = std::sqrt((s - meanS) * (s - meanS) + (v - meanV) * (v - meanV));
                if (hDist < hThresh && svDist < svThresh)
                {
                    outRow[x] = 0; // 匹配背景色 → 背景
                    continue;
                }
            }

            outRow[x] = 255; // 前景
        }
    }

    // 形态学精化：闭运算填补背景中的小洞，开运算去除孤立前景点
    cv::Mat closeK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(5, 5));
    cv::Mat openK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(bgMask, bgMask, cv::MORPH_CLOSE, closeK);
    cv::morphologyEx(bgMask, bgMask, cv::MORPH_OPEN, openK);

    // 连通域分析：去除面积太小的前景区域（噪声）
    cv::Mat labels, stats, centroids;
    int n = cv::connectedComponentsWithStats(bgMask, labels, stats, centroids, 8);
    for (int i = 1; i < n; ++i)
    {
        if (stats.at<int>(i, cv::CC_STAT_AREA) < 30)
        {
            bgMask.setTo(0, labels == i);
        }
    }

    return bgMask;
}

/**
 * @brief 逐列扫描掩码，追踪曲线的亚像素精度位置
 *
 * 核心思路：对每一列，找到所有白色(ON)像素 → 聚类 → 用连续性约束选择最可能属于曲线的簇 → 亚像素精化
 *
 * @param mask 曲线像素的二值掩码
 * @param chartRegion 图表区域（只在此区域内扫描）
 * @return 曲线上的像素坐标点列表
 */
QList<QPointF> CurveExtractor::traceCurveSubpixel(const cv::Mat &mask, const cv::Rect &chartRegion)
{
    QList<QPointF> points;
    if (mask.empty() || mask.type() != CV_8UC1)
        return points;

    const cv::Rect bounds(0, 0, mask.cols, mask.rows);
    const cv::Rect region = chartRegion & bounds;
    if (region.width <= 0 || region.height <= 0)
        return points;

    struct Cluster
    {
        double center = 0.0;
        int size = 0;
    };

    double lastY = -1.0;
    double lastSlope = 0.0;
    int lastX = -1;
    int missingColumns = 0;
    const double baseMaxJump = std::max(8.0, region.height * 0.08);

    for (int x = region.x; x < region.x + region.width; ++x)
    {
        QList<Cluster> clusters;
        int runStart = -1;
        int runLast = -1;
        double runSum = 0.0;
        int runCount = 0;

        auto finishRun = [&]()
        {
            if (runCount <= 0)
                return;
            Cluster cluster;
            cluster.center = runSum / runCount;
            cluster.size = runCount;
            clusters.append(cluster);
            runStart = -1;
            runLast = -1;
            runSum = 0.0;
            runCount = 0;
        };

        for (int y = region.y; y < region.y + region.height; ++y)
        {
            if (mask.at<uchar>(y, x) > 0)
            {
                if (runCount == 0)
                    runStart = y;
                else if (y - runLast > 2)
                {
                    finishRun();
                    runStart = y;
                }

                runLast = y;
                runSum += y;
                ++runCount;
            }
            else if (runCount > 0 && y - runLast > 2)
            {
                finishRun();
            }
        }
        finishRun();

        if (clusters.isEmpty())
        {
            ++missingColumns;
            if (missingColumns > 3)
            {
                lastY = -1.0;
                lastSlope = 0.0;
                lastX = -1;
            }
            continue;
        }

        int bestIndex = -1;
        double bestScore = -1.0;
        double predictedY = lastY;
        double maxJump = baseMaxJump;

        if (lastY >= 0.0 && lastX >= 0)
        {
            const int dx = x - lastX;
            predictedY = lastY + lastSlope * dx;
            maxJump *= 1.0 + std::min(missingColumns, 2);
        }

        for (int i = 0; i < clusters.size(); ++i)
        {
            const Cluster &cluster = clusters[i];
            double score;
            if (lastY >= 0.0 && lastX >= 0)
            {
                const double distance = std::abs(cluster.center - predictedY);
                // Reject implausible jumps instead of switching to another
                // similarly colored trace, legend, or grid component.
                if (distance > maxJump)
                    continue;
                score = 1.0 / (1.0 + distance) +
                        0.02 * std::min(cluster.size, 10);
            }
            else
            {
                // With no reliable history, prefer the strongest continuous run.
                score = static_cast<double>(cluster.size);
            }

            if (score > bestScore)
            {
                bestScore = score;
                bestIndex = i;
            }
        }

        if (bestIndex < 0)
        {
            ++missingColumns;
            if (missingColumns > 3)
            {
                lastY = -1.0;
                lastSlope = 0.0;
                lastX = -1;
            }
            continue;
        }

        const Cluster &best = clusters[bestIndex];
        const double bestY = best.center;
        points.append(QPointF(x, bestY));

        if (lastY >= 0.0 && lastX >= 0 && x > lastX)
        {
            const double measuredSlope = (bestY - lastY) / (x - lastX);
            lastSlope = 0.65 * lastSlope + 0.35 * measuredSlope;
        }
        else
        {
            lastSlope = 0.0;
        }

        lastY = bestY;
        lastX = x;
        missingColumns = 0;
    }

    return points;
}
/**
 * @brief 从二值掩码中追踪曲线像素位置（委托给亚像素追踪）
 *
 * 提供统一的对外接口，内部直接转发到 traceCurveSubpixel。
 *
 * @param mask 曲线像素的二值掩码
 * @param chartRegion 图表区域（只在此区域内扫描）
 * @return 曲线上的像素坐标点列表
 */
QList<QPointF> CurveExtractor::traceCurveFromMask(const cv::Mat &mask, const cv::Rect &chartRegion)
{
    return traceCurveSubpixel(mask, chartRegion);
}

/**
 * @brief 基于灰度二值化生成曲线像素掩码
 *
 * 适用于深色曲线在浅色背景上的图表。流程：
 * 灰度化 → 高斯降噪 → 自适应阈值二值化 → 去除竖线(网格/坐标轴)
 * → 形态学处理 → 连通域过滤 → 可选与 HSV 掩码合并
 *
 * @param frame 原始帧
 * @param chartRegion 图表区域
 * @param hsvMask 可选的 HSV 掩码，若提供则与二值化结果做 AND 运算
 * @return 曲线像素二值掩码 (255=曲线, 0=背景)
 */
cv::Mat CurveExtractor::binarizeForCurve(const cv::Mat &frame, const cv::Rect &chartRegion,
                                         const cv::Mat &hsvMask)
{
    if (frame.empty())
    {
        return cv::Mat();
    }

    // 1. 灰度化
    cv::Mat gray;
    cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);

    // 2. 高斯模糊降噪（保留曲线结构的同时抑制噪点）
    cv::Mat blurred;
    cv::GaussianBlur(gray, blurred, cv::Size(3, 3), 0);

    // 3. 自适应阈值二值化（反转：曲线为白色，背景为黑色）
    cv::Mat binary;
    cv::adaptiveThreshold(blurred, binary, 255,
                          cv::ADAPTIVE_THRESH_GAUSSIAN_C,
                          cv::THRESH_BINARY_INV, 15, 8);

    // 4. 限制在图表区域内
    cv::Rect region = (chartRegion.width > 0 && chartRegion.height > 0)
                          ? chartRegion
                          : cv::Rect(0, 0, frame.cols, frame.rows);
    cv::Mat roiMask = cv::Mat::zeros(frame.size(), CV_8UC1);
    binary(region).copyTo(roiMask(region));

    // 5. 去除竖线（网格线、坐标轴）：用细长竖核做开运算提取竖线，再从掩码中减去
    cv::Mat vKernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(1, 15));
    cv::Mat vLines;
    cv::morphologyEx(roiMask, vLines, cv::MORPH_OPEN, vKernel);
    cv::subtract(roiMask, vLines, roiMask);

    // 6. 形态学处理：闭运算连接断裂曲线，开运算去除残留噪点
    cv::Mat closeK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::Mat openK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(roiMask, roiMask, cv::MORPH_CLOSE, closeK);
    cv::morphologyEx(roiMask, roiMask, cv::MORPH_OPEN, openK);

    // 7. 连通域过滤
    removeAxisLines(roiMask, region);
    removeSmallComponents(roiMask, 5);

    // 8. 若提供了 HSV 掩码，合并两者（取交集，提高精度）
    if (!hsvMask.empty())
    {
        cv::Mat combined;
        cv::bitwise_or(roiMask, hsvMask, combined);
        // 若交集太稀疏则用并集（HSV 和二值化互补）
        cv::Mat intersection;
        cv::bitwise_and(roiMask, hsvMask, intersection);
        int regionArea = region.width * region.height;
        int intersectCount = cv::countNonZero(intersection(region));
        if (regionArea > 0 && intersectCount > regionArea / 200)
        {
            roiMask = intersection;
        }
        else
        {
            roiMask = combined;
        }
    }

    return roiMask;
}

/**
 * @brief 基于灰度二值化提取曲线数据点
 *
 * 流程：detectChartRegion → binarizeForCurve → traceCurveSubpixel → mapPixelToData
 * 当 config.enableBinarization 时使用此方法替代/补充 HSV 方法。
 * 可选与HSV掩码合并以提高精度。
 *
 * @param frame 输入帧图像
 * @param frameIndex 帧序号
 * @param config 分析配置（含坐标范围、二值化参数等）
 * @return 提取到的曲线数据点列表
 */
QList<CurvePoint> CurveExtractor::extractCurveByBinarization(const cv::Mat &frame, int frameIndex,
                                                             const AnalysisConfig &config)
{
    QList<CurvePoint> points;

    cv::Rect chartRegion;
    if (config.autoDetectAxes)
    {
        if (!detectChartRegion(frame, chartRegion))
        {
            chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
        }
    }
    else
    {
        chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
    }

    // 可选：先用 HSV 生成掩码，再与二值化结果合并
    cv::Mat hsvMask;
    if (config.curveSatMin > 0)
    {
        hsvMask = isolateCurvePixels(frame, config, chartRegion);
    }

    cv::Mat mask = binarizeForCurve(frame, chartRegion, hsvMask);

    QList<QPointF> pixelPoints = traceCurveSubpixel(mask, chartRegion);

    for (const QPointF &px : pixelPoints)
    {
        points.append(mapPixelToData(px.x(), px.y(), chartRegion, config));
    }

    return points;
}

/**
 * @brief 将像素坐标映射为真实数据坐标
 *
 * 做线性插值：像素位置在图表区域中的相对比例 → 对应到配置的数据范围
 * 注意Y轴方向：像素坐标向下增长，数据坐标向上增长，所以用 yMax 减
 *
 * @param pixelX 像素X坐标
 * @param pixelY 像素Y坐标
 * @param chartRegion 图表区域矩形
 * @param config 分析配置（含 xMin/xMax/yMin/yMax 数据范围）
 * @return 映射后的曲线数据点（含 xValue 和 yValue）
 */
CurvePoint CurveExtractor::mapPixelToData(double pixelX, double pixelY,
                                          const cv::Rect &chartRegion,
                                          const AnalysisConfig &config)
{
    CurvePoint point;
    const double xRange = config.xMax - config.xMin;
    const double yRange = config.yMax - config.yMin;

    // Invalid geometry or degenerate data ranges must not produce NaN/Inf.
    if (chartRegion.width <= 0 || chartRegion.height <= 0 ||
        !std::isfinite(pixelX) || !std::isfinite(pixelY) ||
        !std::isfinite(xRange) || !std::isfinite(yRange))
    {
        point.xValue = config.xMin;
        point.yValue = config.yMin;
        return point;
    }

    // Pixel coordinates are inclusive: the first and last pixels represent
    // the configured axis endpoints, hence width-1 / height-1 denominators.
    const double pixelWidth = std::max(1, chartRegion.width - 1);
    const double pixelHeight = std::max(1, chartRegion.height - 1);
    point.xValue = config.xMin + (pixelX - chartRegion.x) / pixelWidth * xRange;
    // Y is inverted because image coordinates increase downward.
    point.yValue = config.yMax - (pixelY - chartRegion.y) / pixelHeight * yRange;

    return point;
}

/**
 * @brief 从第一帧自动检测曲线的HSV颜色范围和采样间隔
 *
 * 算法：在图表区域内网格采样像素 → 过滤背景 → 统计有色像素的HSV极值 → 加余量得到阈值范围
 * 采样间隔：总帧数/40，目标约采样40帧
 *
 * @param frame 视频的第一帧
 * @param totalFrames 视频总帧数（用于计算采样间隔）
 * @param useBgSuppression 是否启用背景抑制（排除背景色像素以提高检测精度）
 * @return 检测到的参数，valid=false表示检测失败
 */
AutoDetectedParams CurveExtractor::autoDetectParams(const cv::Mat &frame, int totalFrames, bool useBgSuppression)
{
    AutoDetectedParams params;

    if (frame.empty())
    {
        return params;
    }

    cv::Mat hsv;
    cv::cvtColor(frame, hsv, cv::COLOR_BGR2HSV);

    // 检测图表区域，缩小分析范围
    cv::Rect chartRegion;
    if (!detectChartRegion(frame, chartRegion))
    {
        chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
    }

    // 内缩5%边距，排除坐标轴标签、刻度线和图例
    // A 5% inset can clip valid traces close to the top or side axes.
    int marginX = std::max(2, chartRegion.width / 100);
    int marginY = std::max(2, chartRegion.height / 100);
    cv::Rect innerRegion(
        std::max(0, chartRegion.x + marginX),
        std::max(0, chartRegion.y + marginY),
        std::min(chartRegion.width - marginX * 2, frame.cols - chartRegion.x - marginX),
        std::min(chartRegion.height - marginY * 2, frame.rows - chartRegion.y - marginY));
    if (innerRegion.width < 20 || innerRegion.height < 20)
    {
        innerRegion = chartRegion;
    }

    // 生成背景抑制掩码，用于排除背景色像素（仅当启用时）
    cv::Mat bgMask;
    if (useBgSuppression)
    {
        bgMask = suppressBackground(frame, chartRegion);
    }

    // 构建候选像素掩码，同时收集HSV统计
    cv::Mat candidateMask = cv::Mat::zeros(frame.size(), CV_8UC1);
    int sMin = 255, sMax = 0;
    int vMin = 255, vMax = 0;
    int coloredPixelCount = 0;

    // 色相直方图（180个bin，对应OpenCV的H通道范围）
    int hueHist[180] = {};

    int step = 1;
    int xEnd = std::min(innerRegion.x + innerRegion.width, frame.cols);
    int yEnd = std::min(innerRegion.y + innerRegion.height, frame.rows);

    for (int y = innerRegion.y; y < yEnd; y += step)
    {
        for (int x = innerRegion.x; x < xEnd; x += step)
        {
            // 背景抑制：跳过被标记为背景的像素
            if (!bgMask.empty() && bgMask.at<uchar>(y, x) == 0)
                continue;

            cv::Vec3b pixel = hsv.at<cv::Vec3b>(y, x);
            int h = pixel[0];
            int s = pixel[1];
            int v = pixel[2];

            // 背景过滤：低饱和度(灰白)、过暗(黑)、高亮低饱和(白)
            // 放宽饱和度阈值以保留较淡的曲线颜色
            if (s < 30 || v < 20)
                continue;
            if (v > 240 && s < 60)
                continue;

            coloredPixelCount++;
            candidateMask.at<uchar>(y, x) = 255;
            hueHist[h]++;
            if (s < sMin)
                sMin = s;
            if (s > sMax)
                sMax = s;
            if (v < vMin)
                vMin = v;
            if (v > vMax)
                vMax = v;
        }
    }

    if (coloredPixelCount < 10)
    {
        params.valid = false;
        return params;
    }

    // 连通域分析：过滤掉面积过小的噪点和近似方形的文字区域
    cv::Mat cleanMask;
    cv::Mat morphKernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(candidateMask, cleanMask, cv::MORPH_OPEN, morphKernel);

    cv::Mat labels, stats, centroids;
    int nLabels = cv::connectedComponentsWithStats(cleanMask, labels, stats, centroids, 8);

    // 保留所有满足形状约束的连通域，而不是只保留最大连通域。
    // 多条曲线、遮挡后断裂的曲线通常会形成多个独立连通域；
    // 只取最大域会让较短/较小的真实曲线在自动识别阶段直接丢失。
    for (int i = 1; i < nLabels; ++i)
    {
        const int area = stats.at<int>(i, cv::CC_STAT_AREA);
        const int w = stats.at<int>(i, cv::CC_STAT_WIDTH);
        const int h = stats.at<int>(i, cv::CC_STAT_HEIGHT);
        if (area < 10)
        {
            cleanMask.setTo(0, labels == i);
            continue;
        }
        const double aspect = (w > 0 && h > 0)
                                  ? static_cast<double>(std::max(w, h)) / std::min(w, h)
                                  : 1.0;
        if (area < 50 && aspect < 2.0)
            cleanMask.setTo(0, labels == i);
    }

    // Rebuild hue and robust S/V statistics from all retained components.
    // Percentiles prevent a few anti-aliased/noisy pixels from widening thresholds.
    memset(hueHist, 0, sizeof(hueHist));
    std::vector<int> cleanSValues;
    std::vector<int> cleanVValues;
    for (int y = innerRegion.y; y < yEnd; y += step)
    {
        for (int x = innerRegion.x; x < xEnd; x += step)
        {
            if (cleanMask.at<uchar>(y, x) == 0)
                continue;
            const cv::Vec3b pixel = hsv.at<cv::Vec3b>(y, x);
            ++hueHist[pixel[0]];
            cleanSValues.push_back(pixel[1]);
            cleanVValues.push_back(pixel[2]);
        }
    }
    if (!cleanSValues.empty())
    {
        std::sort(cleanSValues.begin(), cleanSValues.end());
        std::sort(cleanVValues.begin(), cleanVValues.end());
        const int p5 = static_cast<int>(cleanSValues.size()) * 5 / 100;
        const int p95 = std::min(static_cast<int>(cleanSValues.size()) - 1,
                                 static_cast<int>(cleanSValues.size()) * 95 / 100);
        sMin = cleanSValues[p5];
        sMax = cleanSValues[p95];
        vMin = cleanVValues[p5];
    }

    // 色相直方图聚类：找主峰并确定H范围
    // 平滑直方图（3-bin移动平均）
    int smoothed[180];
    for (int i = 0; i < 180; ++i)
    {
        int prev = hueHist[(i - 1 + 180) % 180];
        int curr = hueHist[i];
        int next = hueHist[(i + 1) % 180];
        smoothed[i] = (prev + curr + next) / 3;
    }

    // 找主峰
    int peakBin = 0;
    int peakVal = 0;
    for (int i = 0; i < 180; ++i)
    {
        if (smoothed[i] > peakVal)
        {
            peakVal = smoothed[i];
            peakBin = i;
        }
    }

    if (peakVal < 10)
    {
        params.valid = false;
        return params;
    }

    // 从主峰向两侧扩展，直到计数降到峰值的20%以下
    // 使用更严格的扩展条件：必须 >= threshold 且 >= 峰值的一半，防止噪声驱动的过度扩展
    int hDetectedMin = peakBin;
    int hDetectedMax = peakBin;
    int threshold = std::max(1, peakVal / 5);
    int expandMin = std::max(threshold, peakVal / 2);

    for (int d = 1; d < 90; ++d)
    {
        int left = (peakBin - d + 180) % 180;
        int right = (peakBin + d) % 180;
        if (smoothed[left] >= threshold && smoothed[left] >= expandMin)
            hDetectedMin = left;
        if (smoothed[right] >= threshold && smoothed[right] >= expandMin)
            hDetectedMax = right;
        if (smoothed[left] < threshold && smoothed[right] < threshold)
            break;
    }

    // 加余量，避免漏掉曲线边缘像素，但限制最大跨度
    int hSpan = (hDetectedMin <= hDetectedMax)
                    ? (hDetectedMax - hDetectedMin)
                    : (179 - hDetectedMin + hDetectedMax + 1);
    int hMargin = std::max(3, std::min(hSpan / 4, 15));
    int sMargin = std::max(20, (sMax - sMin) / 4);

    if (hDetectedMin <= hDetectedMax)
    {
        params.hueMin = std::max(0, hDetectedMin - hMargin);
        params.hueMax = std::min(179, hDetectedMax + hMargin);
    }
    else
    {
        // Wrapping: expand both ends, keep hMin > hMax to indicate wrap
        // Expand both ends along the circular hue axis.
        params.hueMin = (hDetectedMin - hMargin + 180) % 180;
        params.hueMax = (hDetectedMax + hMargin) % 180;
    }
    params.satMin = std::max(0, sMin - sMargin);
    params.valMin = std::max(0, vMin - 20);

    // 采样间隔 = 总帧数 / 40，目标约提取40个数据点
    if (totalFrames > 0)
    {
        params.sampleInterval = std::max(1, totalFrames / 40);
    }
    else
    {
        params.sampleInterval = 1;
    }

    params.valid = true;
    return params;
}

/**
 * @brief 从第一帧自动检测多条曲线的HSV颜色范围和采样间隔
 *
 * 算法：在图表区域内采样有色像素 → 构建色相直方图 → 平滑后找多个局部峰 →
 * 每个峰独立扩展H范围 → 解决重叠 → 分别统计S/V极值 → 加余量得到各曲线阈值。
 * 最多检测5条曲线，峰间距至少20个色相bin。
 *
 * @param frame 视频的第一帧
 * @param totalFrames 视频总帧数（用于计算采样间隔）
 * @param useBgSuppression 是否启用背景抑制
 * @return 每条曲线对应的检测参数列表，无有效结果时返回空列表
 */
QList<AutoDetectedParams> CurveExtractor::autoDetectMultiParams(const cv::Mat &frame, int totalFrames, bool useBgSuppression, const QString &sourcePath)
{
    QList<AutoDetectedParams> results;
    if (frame.empty())
    {
        return results;
    }

    // 调试输出目录：与源图片同目录
    QString debugDir;
    if (!sourcePath.isEmpty())
    {
        QFileInfo fi(sourcePath);
        debugDir = fi.absolutePath() + "/";
    }

    cv::Mat hsv;
    cv::cvtColor(frame, hsv, cv::COLOR_BGR2HSV);

    cv::Mat gray;
    cv::cvtColor(frame, gray, cv::COLOR_BGR2GRAY);

    cv::Rect chartRegion;
    if (!detectChartRegion(frame, chartRegion))
    {
        chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
    }

    // A 5% inset can clip valid traces close to the top or side axes.
    int marginX = std::max(2, chartRegion.width / 100);
    int marginY = std::max(2, chartRegion.height / 100);
    cv::Rect innerRegion(
        std::max(0, chartRegion.x + marginX),
        std::max(0, chartRegion.y + marginY),
        std::min(chartRegion.width - marginX * 2, frame.cols - chartRegion.x - marginX),
        std::min(chartRegion.height - marginY * 2, frame.rows - chartRegion.y - marginY));
    if (innerRegion.width < 20 || innerRegion.height < 20)
    {
        innerRegion = chartRegion;
    }

    // ========== 新增：背景类型检测 ==========
    // 判断是"浅色背景+有色曲线"还是"彩色背景+深色/灰色曲线"
    long totalSamples = 0;
    long highSatCount = 0;  // s > 50 的高饱和度像素数
    long lowGrayCount = 0;  // 灰度 < 128 的暗像素数
    long highGrayCount = 0; // 灰度 > 200 的亮像素数
    int avgSat = 0;
    int avgVal = 0;

    // Coarse sampling is sufficient for the background classification pass.
    const int backgroundStep = 2;
    int xEnd = std::min(innerRegion.x + innerRegion.width, frame.cols);
    int yEnd = std::min(innerRegion.y + innerRegion.height, frame.rows);

    for (int y = innerRegion.y; y < yEnd; y += backgroundStep)
    {
        for (int x = innerRegion.x; x < xEnd; x += backgroundStep)
        {
            cv::Vec3b pixel = hsv.at<cv::Vec3b>(y, x);
            int s = pixel[1];
            int v = pixel[2];
            int g = gray.at<uchar>(y, x);

            totalSamples++;
            avgSat += s;
            avgVal += v;

            if (s > 50) highSatCount++;
            if (g < 128) lowGrayCount++;
            if (g > 200) highGrayCount++;
        }
    }

    bool isColoredBackground = false;
    if (totalSamples > 0)
    {
        avgSat /= totalSamples;
        avgVal /= totalSamples;
        double highSatRatio = static_cast<double>(highSatCount) / totalSamples;
        // 如果高饱和度像素占比超过55%，且平均饱和度高，认为是有色背景
        isColoredBackground = (highSatRatio > 0.55 && avgSat > 80);
    }

    // 保存调试信息
    if (!debugDir.isEmpty())
    {
        FILE *fp = fopen((debugDir + "debug_bg_analysis.txt").toStdString().c_str(), "w");
        if (fp)
        {
            fprintf(fp, "Total samples: %ld\n", totalSamples);
            fprintf(fp, "High sat (s>50): %ld (%.1f%%)\n", highSatCount, totalSamples > 0 ? 100.0*highSatCount/totalSamples : 0);
            fprintf(fp, "Low gray (<128): %ld (%.1f%%)\n", lowGrayCount, totalSamples > 0 ? 100.0*lowGrayCount/totalSamples : 0);
            fprintf(fp, "High gray (>200): %ld (%.1f%%)\n", highGrayCount, totalSamples > 0 ? 100.0*highGrayCount/totalSamples : 0);
            fprintf(fp, "Avg saturation: %d\n", avgSat);
            fprintf(fp, "Avg value: %d\n", avgVal);
            fprintf(fp, "Is colored background: %s\n", isColoredBackground ? "TRUE" : "FALSE");
            fclose(fp);
        }
    }

    // ========== 分支处理：彩色背景 vs 浅色背景 ==========
    if (isColoredBackground)
    {
        // 彩色背景模式：使用灰度差异检测深色/浅色曲线
        return detectCurvesOnColoredBackground(frame, gray, hsv, chartRegion, innerRegion,
                                                totalFrames, debugDir, useBgSuppression);
    }

    // 原有逻辑：浅色背景+有色曲线的模式
    // 生成背景抑制掩码，用于排除背景色像素（仅当启用时）
    cv::Mat bgMask;
    if (useBgSuppression)
    {
        bgMask = suppressBackground(frame, chartRegion);
    }

    // Candidate pixels must be sampled densely; a stride of 2 creates
    // isolated dots that the following 3x3 OPEN operation removes.
    const int step = 1;
    cv::Mat candidateMask = cv::Mat::zeros(frame.size(), CV_8UC1);
    int sMin = 255, sMax = 0;
    int vMin = 255, vMax = 0;
    int coloredPixelCount = 0;
    int hueHist[180] = {};

    // step, xEnd, yEnd 已在上面（背景类型检测部分）定义

    for (int y = innerRegion.y; y < yEnd; y += step)
    {
        for (int x = innerRegion.x; x < xEnd; x += step)
        {
            // 背景抑制：跳过被标记为背景的像素
            if (!bgMask.empty() && bgMask.at<uchar>(y, x) == 0)
                continue;

            cv::Vec3b pixel = hsv.at<cv::Vec3b>(y, x);
            int h = pixel[0];
            int s = pixel[1];
            int v = pixel[2];

            // 放宽饱和度阈值，避免将颜色较淡的曲线误判为背景
            if (s < 30 || v < 20)
                continue;
            if (v > 240 && s < 60)
                continue;

            coloredPixelCount++;
            candidateMask.at<uchar>(y, x) = 255;
            hueHist[h]++;
            if (s < sMin)
                sMin = s;
            if (s > sMax)
                sMax = s;
            if (v < vMin)
                vMin = v;
            if (v > vMax)
                vMax = v;
        }
    }

    if (coloredPixelCount < 10)
    {
        return results;
    }

    // 保存候选像素掩码
    if (!debugDir.isEmpty())
        cv::imwrite((debugDir + "debug_candidateMask.png").toStdString(), candidateMask);

    // Connected component filtering
    cv::Mat cleanMask;
    cv::Mat morphKernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(candidateMask, cleanMask, cv::MORPH_OPEN, morphKernel);

    cv::Mat labels, stats, centroids;
    int nLabels = cv::connectedComponentsWithStats(cleanMask, labels, stats, centroids, 8);

    for (int i = 1; i < nLabels; ++i)
    {
        int area = stats.at<int>(i, cv::CC_STAT_AREA);
        int w = stats.at<int>(i, cv::CC_STAT_WIDTH);
        int h = stats.at<int>(i, cv::CC_STAT_HEIGHT);
        if (area < 10)
        {
            cleanMask.setTo(0, labels == i);
            continue;
        }
        double aspect = (w > 0 && h > 0) ? static_cast<double>(std::max(w, h)) / std::min(w, h) : 1.0;
        if (area < 50 && aspect < 2.0)
        {
            cleanMask.setTo(0, labels == i);
        }
    }

    // 保存连通域过滤后的掩码
    if (!debugDir.isEmpty())
        cv::imwrite((debugDir + "debug_cleanMask.png").toStdString(), cleanMask);

    // Rebuild histogram from all valid pixels (not just largest component)
    memset(hueHist, 0, sizeof(hueHist));
    for (int y = innerRegion.y; y < yEnd; y += step)
    {
        for (int x = innerRegion.x; x < xEnd; x += step)
        {
            if (cleanMask.at<uchar>(y, x) > 0)
            {
                hueHist[hsv.at<cv::Vec3b>(y, x)[0]]++;
            }
        }
    }

    // Smooth histogram (window of 5 for better noise suppression)
    int smoothed[180];
    for (int i = 0; i < 180; ++i)
    {
        int sum = 0;
        for (int d = -2; d <= 2; ++d)
            sum += hueHist[(i + d + 180) % 180];
        smoothed[i] = sum / 5;
    }

    // 保存色相直方图可视化
    if (!debugDir.isEmpty())
    {
        int histMax = 0;
        for (int i = 0; i < 180; ++i)
            if (smoothed[i] > histMax) histMax = smoothed[i];
        if (histMax > 0)
        {
            int histW = 540, histH = 200;
            cv::Mat histImg = cv::Mat::zeros(histH, histW, CV_8UC3);
            for (int i = 0; i < 180; ++i)
            {
                int barH = static_cast<int>(static_cast<double>(smoothed[i]) / histMax * (histH - 10));
                int x = i * 3;
                // 用该色相的纯色绘制柱状图
                cv::Mat hsvColor(1, 1, CV_8UC3, cv::Scalar(i, 255, 255));
                cv::Mat bgrColor;
                cv::cvtColor(hsvColor, bgrColor, cv::COLOR_HSV2BGR);
                cv::Scalar color(bgrColor.at<cv::Vec3b>(0, 0)[0],
                                 bgrColor.at<cv::Vec3b>(0, 0)[1],
                                 bgrColor.at<cv::Vec3b>(0, 0)[2]);
                cv::rectangle(histImg, cv::Point(x, histH - barH), cv::Point(x + 2, histH), color, -1);
            }
            cv::imwrite((debugDir + "debug_hueHist.png").toStdString(), histImg);
        }
    }

    // Find global max for threshold
    int globalMax = 0;
    for (int i = 0; i < 180; ++i)
    {
        if (smoothed[i] > globalMax)
            globalMax = smoothed[i];
    }
    if (globalMax < 5)
        return results;

    int peakThreshold = std::max(3, globalMax / 10); // retain weaker but spatially coherent curves

    // Find all local peaks above threshold; nearby peaks are merged only within 10 hue bins.
    struct Peak
    {
        int bin;
        int value;
    };
    QList<Peak> peaks;
    for (int i = 0; i < 180; ++i)
    {
        if (smoothed[i] < peakThreshold)
            continue;
        // Plateau-aware circular local maximum detection.
        // A hue peak may straddle bins 179/0; strict comparison against both
        // neighbors rejects that legitimate plateau and can miss red curves.
        bool isMax = true;
        bool hasLowerNeighbor = false;
        for (int d = 1; d <= 5; ++d)
        {
            const int left = smoothed[(i - d + 180) % 180];
            const int right = smoothed[(i + d) % 180];
            if (left > smoothed[i] || right > smoothed[i])
            {
                isMax = false;
                break;
            }
            if (left < smoothed[i] || right < smoothed[i])
                hasLowerNeighbor = true;
        }
        if (!isMax || !hasLowerNeighbor)
            continue;

        // Check min distance from existing peaks, remove weaker conflicts
        bool tooClose = false;
        for (int j = peaks.size() - 1; j >= 0; --j)
        {
            int dist = std::min(std::abs(i - peaks[j].bin), 180 - std::abs(i - peaks[j].bin));
            if (dist < 10)
            {
                if (smoothed[i] > peaks[j].value)
                {
                    peaks.removeAt(j);
                }
                else
                {
                    tooClose = true;
                }
            }
        }
        if (!tooClose)
        {
            peaks.append({i, smoothed[i]});
        }
    }

    // Sort peaks by value descending, keep top 5
    std::sort(peaks.begin(), peaks.end(), [](const Peak &a, const Peak &b)
              { return a.value > b.value; });
    if (peaks.size() > 5)
        peaks = peaks.mid(0, 5);

    // Sort peaks by bin position for consistent labeling
    std::sort(peaks.begin(), peaks.end(), [](const Peak &a, const Peak &b)
              { return a.bin < b.bin; });

    int sampleInterval = (totalFrames > 0) ? std::max(1, totalFrames / 40) : 1;

    // First pass: expand each peak to find raw H range (preserve wrapping info)
    struct PeakRange
    {
        int hMin;
        int hMax;
        int peakBin;
        bool wraps;
    };
    QList<PeakRange> rawRanges;
    for (int pi = 0; pi < peaks.size(); ++pi)
    {
        int peakBin = peaks[pi].bin;
        int peakVal = peaks[pi].value;
        int threshold = std::max(peakVal / 4, 10);
        int expandMin = std::max(threshold, peakVal / 2);

        int hDetectedMin = peakBin;
        int hDetectedMax = peakBin;
        for (int d = 1; d < 40; ++d)
        {
            int left = (peakBin - d + 180) % 180;
            int right = (peakBin + d) % 180;
            if (smoothed[left] >= threshold && smoothed[left] >= expandMin)
                hDetectedMin = left;
            if (smoothed[right] >= threshold && smoothed[right] >= expandMin)
                hDetectedMax = right;
            if (smoothed[left] < threshold && smoothed[right] < threshold)
                break;
        }
        bool wraps = hDetectedMin > hDetectedMax;
        rawRanges.append({hDetectedMin, hDetectedMax, peakBin, wraps});
    }

    // Split wrapping peaks that span > 150 bins at the histogram valley
    QList<PeakRange> nonWrapping;
    for (const PeakRange &r : rawRanges)
    {
        if (!r.wraps)
        {
            nonWrapping.append(r);
            continue;
        }
        int span = 179 - r.hMin + r.hMax + 1;
        if (span <= 150)
        {
            // Preserve a hue range crossing 179 -> 0 as ONE curve.
            // Splitting it into two linear intervals produced duplicate curves
            // for a single red/orange trace.
            nonWrapping.append(r);
            continue;
        }
        // Find the global minimum in the wrapping range to split
        int splitBin = r.hMin;
        int minVal = smoothed[r.hMin];
        for (int b = r.hMin; b <= 179; ++b)
        {
            if (smoothed[b] < minVal)
            {
                minVal = smoothed[b];
                splitBin = b;
            }
        }
        for (int b = 0; b <= r.hMax; ++b)
        {
            if (smoothed[b] < minVal)
            {
                minVal = smoothed[b];
                splitBin = b;
            }
        }
        // Split: [hMin, splitBin-1] and [splitBin, hMax]
        if (splitBin > r.hMin && splitBin <= 179)
            nonWrapping.append({r.hMin, splitBin - 1, r.peakBin, false});
        if (splitBin <= r.hMax)
            nonWrapping.append({splitBin, r.hMax, r.peakBin, false});
    }

    // Resolve overlaps (clip at midpoint)
    std::sort(nonWrapping.begin(), nonWrapping.end(), [](const PeakRange &a, const PeakRange &b)
              { return a.hMin < b.hMin; });
    for (int i = 0; i + 1 < nonWrapping.size(); ++i)
    {
        if (nonWrapping[i].hMax >= nonWrapping[i + 1].hMin)
        {
            int mid = (nonWrapping[i].hMax + nonWrapping[i + 1].hMin) / 2;
            nonWrapping[i].hMax = mid;
            nonWrapping[i + 1].hMin = mid + 1;
        }
    }
    QList<PeakRange> allRanges = nonWrapping;
    std::sort(allRanges.begin(), allRanges.end(), [](const PeakRange &a, const PeakRange &b)
              { return a.peakBin < b.peakBin; });

    // Second pass: compute per-curve S/V statistics and build results.
    for (const PeakRange &pr : allRanges)
    {
        // Output H range: use the detected range with a small margin
        const int hSpan = pr.wraps ? (180 - pr.hMin + pr.hMax) : (pr.hMax - pr.hMin);
        const int hMargin = std::max(3, std::min(hSpan / 4, 15));
        const int outHMin = pr.wraps ? (pr.hMin - hMargin + 180) % 180
                                     : std::max(0, pr.hMin - hMargin);
        const int outHMax = pr.wraps ? (pr.hMax + hMargin) % 180
                                     : std::min(179, pr.hMax + hMargin);

        // Keep S/V statistics local to this peak. A fixed ±30-bin window
        // contaminates nearby colors (for example red and orange) with each
        // other's saturation/brightness values.
        const int statRadius = std::min(30, std::max(5, hSpan / 2 + 3));

        std::vector<int> sValues, vValues;
        for (int y = innerRegion.y; y < yEnd; y += step)
        {
            for (int x = innerRegion.x; x < xEnd; x += step)
            {
                if (cleanMask.at<uchar>(y, x) == 0)
                    continue;
                int h = hsv.at<cv::Vec3b>(y, x)[0];
                int s = hsv.at<cv::Vec3b>(y, x)[1];
                int v = hsv.at<cv::Vec3b>(y, x)[2];

                const int hueDistance = std::min(std::abs(h - pr.peakBin),
                                                 180 - std::abs(h - pr.peakBin));
                if (hueDistance <= statRadius)
                {
                    sValues.push_back(s);
                    vValues.push_back(v);
                }
            }
        }

        if (sValues.size() < 5)
            continue;

        // Use 5th/95th percentile for robust S/V bounds
        std::sort(sValues.begin(), sValues.end());
        std::sort(vValues.begin(), vValues.end());
        int p5Idx = std::max(0, static_cast<int>(sValues.size()) * 5 / 100);
        int p95Idx = std::min(static_cast<int>(sValues.size()) - 1,
                              static_cast<int>(sValues.size()) * 95 / 100);

        int sMargin = std::max(20, (sValues[p95Idx] - sValues[p5Idx]) / 4);

        AutoDetectedParams p;
        p.hueMin = outHMin;
        p.hueMax = outHMax;
        p.satMin = std::max(0, sValues[p5Idx] - sMargin);
        p.valMin = std::max(0, vValues[p5Idx] - 20);
        p.sampleInterval = sampleInterval;
        p.valid = true;
        results.append(p);
    }

    // 保存最终检测结果叠加图：在原图上用不同颜色标出每条曲线的像素
    if (!debugDir.isEmpty() && !results.isEmpty())
    {
        cv::Mat resultImg = frame.clone();
        // 颜色表：红、绿、蓝、黄、青
        cv::Scalar colors[] = {
            cv::Scalar(0, 0, 255), cv::Scalar(0, 255, 0), cv::Scalar(255, 0, 0),
            cv::Scalar(0, 255, 255), cv::Scalar(255, 255, 0)
        };
        for (int ri = 0; ri < results.size(); ++ri)
        {
            const AutoDetectedParams &rp = results[ri];
            bool wraps = rp.hueMin > rp.hueMax;
            cv::Scalar color = colors[ri % 5];
            for (int y = 0; y < frame.rows; ++y)
            {
                for (int x = 0; x < frame.cols; ++x)
                {
                    if (cleanMask.at<uchar>(y, x) == 0)
                        continue;
                    cv::Vec3b px = hsv.at<cv::Vec3b>(y, x);
                    int h = px[0], s = px[1], v = px[2];
                    bool inH = wraps ? (h >= rp.hueMin || h <= rp.hueMax)
                                     : (h >= rp.hueMin && h <= rp.hueMax);
                    if (inH && s >= rp.satMin && v >= rp.valMin)
                    {
                        resultImg.at<cv::Vec3b>(y, x)[0] = color[0];
                        resultImg.at<cv::Vec3b>(y, x)[1] = color[1];
                        resultImg.at<cv::Vec3b>(y, x)[2] = color[2];
                    }
                }
            }
        }
        cv::imwrite((debugDir + "debug_result.png").toStdString(), resultImg);
    }

    return results;
}

/**
 * @brief 将自动检测到的曲线绘制在第一帧上并保存为图片
 *
 * 绘制内容：
 * - 图表区域矩形（蓝色）
 * - 曲线像素掩码区域（绿色半透明叠加）
 * - 追踪到的曲线点连线（红色）
 *
 * @param frame 原始帧（不会被修改）
 * @param params autoDetectParams检测到的参数
 * @param videoPath 视频文件路径，图片保存在同一目录下
 * @param useBgSuppression 是否启用背景抑制，启用时会额外保存背景抑制后的图像
 * @param tag 文件名后缀标签，用于区分不同检测结果
 * @return 保存的图片路径，失败返回空字符串
 */
QString CurveExtractor::saveDetectedCurveImage(const cv::Mat &frame,
                                               const AutoDetectedParams &params,
                                               const QString &videoPath,
                                               bool useBgSuppression,
                                               const QString &tag)
{
    if (frame.empty() || !params.valid)
    {
        return QString();
    }

    // 用检测到的参数构造临时config
    AnalysisConfig tmpConfig;
    tmpConfig.autoDetectHsv = true;
    tmpConfig.curveHueMin = params.hueMin;
    tmpConfig.curveHueMax = params.hueMax;
    tmpConfig.curveSatMin = params.satMin;
    tmpConfig.curveValMin = params.valMin;
    tmpConfig.autoDetectAxes = true;
    tmpConfig.xMin = 0;
    tmpConfig.xMax = 100;
    tmpConfig.yMin = 0;
    tmpConfig.yMax = 100;
    tmpConfig.enableBackgroundSuppression = useBgSuppression;

    // 在原帧上绘制，创建叠加层
    cv::Mat display = frame.clone();

    // 1. 检测并绘制图表区域（蓝色矩形）
    cv::Rect chartRegion;
    if (detectChartRegion(frame, chartRegion))
    {
        cv::rectangle(display, chartRegion, cv::Scalar(255, 100, 0), 2);
    }

    // 2. 获取曲线像素掩码，用绿色半透明叠加
    cv::Mat mask = isolateCurvePixels(frame, tmpConfig, chartRegion);
    cv::Mat greenOverlay(frame.size(), CV_8UC3, cv::Scalar(0, 0, 0));
    greenOverlay.setTo(cv::Scalar(0, 255, 0), mask);
    cv::addWeighted(display, 1.0, greenOverlay, 0.3, 0, display);

    // 3. 追踪曲线点并连线（红色）
    QList<QPointF> curvePoints = traceCurveSubpixel(mask, chartRegion);
    if (curvePoints.size() >= 2)
    {
        for (int i = 1; i < curvePoints.size(); ++i)
        {
            cv::Point p1(static_cast<int>(curvePoints[i - 1].x()),
                         static_cast<int>(curvePoints[i - 1].y()));
            cv::Point p2(static_cast<int>(curvePoints[i].x()),
                         static_cast<int>(curvePoints[i].y()));
            cv::line(display, p1, p2, cv::Scalar(0, 0, 255), 2);
        }
    }

    // 4. 在左上角标注检测到的HSV参数
    QString info = QStringLiteral("H[%1-%2] S[%3-255] V[%4-255] | Points: %5")
                       .arg(params.hueMin)
                       .arg(params.hueMax)
                       .arg(params.satMin)
                       .arg(params.valMin)
                       .arg(curvePoints.size());
    cv::putText(display, info.toStdString(), cv::Point(10, 25),
                cv::FONT_HERSHEY_SIMPLEX, 0.6, cv::Scalar(0, 0, 255), 2);

    // 5. 保存背景抑制后的图像（用于调试）
    QFileInfo videoInfo(videoPath);
    QString basePath = videoInfo.absolutePath() + QStringLiteral("/%1")
                                                      .arg(videoInfo.completeBaseName());
    QString tagSuffix;
    if (!tag.isEmpty())
    {
        // sanitize tag for filename: replace spaces with '_' and remove unsafe chars
        tagSuffix = QStringLiteral("_") + tag;
        tagSuffix.replace(' ', '_');
        tagSuffix.remove(QRegExp("[^A-Za-z0-9_\-]"));
    }

    cv::Mat bgMask;
    if (tmpConfig.enableBackgroundSuppression)
    {
        bgMask = suppressBackground(frame, chartRegion);
        if (!bgMask.empty())
        {
            // 用原图 × 背景掩码，只保留前景（曲线）区域
            cv::Mat suppressed;
            frame.copyTo(suppressed, bgMask);
            cv::imwrite((basePath + tagSuffix + "_bg_suppressed.png").toStdString(), suppressed);

            // 也保存掩码本身（白色=前景，黑色=背景）
            cv::imwrite((basePath + tagSuffix + "_bg_mask.png").toStdString(), bgMask);
        }
    }

    // 额外保存仅基于 HSV 阈值（不做背景抑制）的掩码和去背景图，便于对比
    {
        cv::Mat hsv;
        cv::cvtColor(frame, hsv, cv::COLOR_BGR2HSV);
        cv::Mat hsvMask;
        if (params.hueMin <= params.hueMax)
        {
            cv::inRange(hsv,
                        cv::Scalar(params.hueMin, params.satMin, params.valMin),
                        cv::Scalar(params.hueMax, 255, 255),
                        hsvMask);
        }
        else
        {
            cv::Mat hm1, hm2;
            cv::inRange(hsv,
                        cv::Scalar(params.hueMin, params.satMin, params.valMin),
                        cv::Scalar(179, 255, 255),
                        hm1);
            cv::inRange(hsv,
                        cv::Scalar(0, params.satMin, params.valMin),
                        cv::Scalar(params.hueMax, 255, 255),
                        hm2);
            cv::bitwise_or(hm1, hm2, hsvMask);
        }

        cv::Mat hsvRawMask = hsvMask.clone();
        cv::imwrite((basePath + tagSuffix + "_hsv_raw_mask.png").toStdString(), hsvRawMask);

        cv::Mat openK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
        cv::Mat closeK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(5, 5));
        cv::morphologyEx(hsvMask, hsvMask, cv::MORPH_OPEN, openK);
        cv::morphologyEx(hsvMask, hsvMask, cv::MORPH_CLOSE, closeK);

        removeSmallComponents(hsvMask, 20);

        // 保存仅HSV掩码和对应的去背景图，便于与基于背景抑制的结果对比
        cv::imwrite((basePath + tagSuffix + "_hsv_mask.png").toStdString(), hsvMask);
        cv::Mat hsvSuppressed;
        frame.copyTo(hsvSuppressed, hsvMask);
        cv::imwrite((basePath + tagSuffix + "_hsv_suppressed.png").toStdString(), hsvSuppressed);
    }

    // 6. 保存带标注的检测结果图
    QString savePath = basePath + tagSuffix + "_curve_detected.png";
    bool ok = cv::imwrite(savePath.toStdString(), display);
    return ok ? savePath : QString();
}

/**
 * @brief 将多条自动检测到的曲线绘制在第一帧上并保存为图片
 *
 * 每条曲线使用不同颜色区分，分别叠加掩膜区域和追踪连线，并在左上角标注各曲线的HSV参数。
 * 仅一条有效曲线时退化为单曲线版本。最多支持5条不同颜色。
 *
 * @param frame 原始帧（不会被修改）
 * @param paramsList 多条曲线的检测参数列表
 * @param videoPath 视频文件路径，图片保存在同一目录下
 * @param useBgSuppression 是否启用背景抑制
 * @param tag 文件名后缀标签，用于区分不同检测结果
 * @return 保存的图片路径，失败返回空字符串
 */
QString CurveExtractor::saveDetectedCurveImage(const cv::Mat &frame,
                                               const QList<AutoDetectedParams> &paramsList,
                                               const QString &videoPath,
                                               bool useBgSuppression,
                                               const QString &tag)
{
    if (frame.empty() || paramsList.isEmpty())
    {
        return QString();
    }

    // 只保留有效的参数
    QList<AutoDetectedParams> validParams;
    for (const auto &p : paramsList)
    {
        if (p.valid)
            validParams.append(p);
    }
    if (validParams.isEmpty())
        return QString();

    // 只有一条曲线时，直接调用单曲线版本
    if (validParams.size() == 1)
        return saveDetectedCurveImage(frame, validParams.first(), videoPath, useBgSuppression, tag);

    // 多曲线：检测图表区域
    cv::Rect chartRegion;
    if (!detectChartRegion(frame, chartRegion))
    {
        chartRegion = cv::Rect(0, 0, frame.cols, frame.rows);
    }

    cv::Mat display = frame.clone();

    // 1. 绘制图表区域（蓝色矩形）
    cv::rectangle(display, chartRegion, cv::Scalar(255, 100, 0), 2);

    // 2. 颜色列表（BGR），用于区分不同曲线
    std::vector<cv::Scalar> colors = {
        cv::Scalar(0, 0, 255),   // 红色
        cv::Scalar(0, 255, 255), // 黄色
        cv::Scalar(255, 0, 0),   // 蓝色
        cv::Scalar(0, 255, 0),   // 绿色
        cv::Scalar(255, 0, 255), // 品红
    };

    // 3. 对每条曲线分别提取掩膜、追踪、绘制
    for (int ci = 0; ci < validParams.size(); ++ci)
    {
        const AutoDetectedParams &params = validParams[ci];
        cv::Scalar color = colors[ci % colors.size()];

        // 构造临时config
        AnalysisConfig tmpConfig;
        tmpConfig.curveHueMin = params.hueMin;
        tmpConfig.curveHueMax = params.hueMax;
        tmpConfig.curveSatMin = params.satMin;
        tmpConfig.curveValMin = params.valMin;
        tmpConfig.autoDetectAxes = true;
        tmpConfig.enableBackgroundSuppression = useBgSuppression;

        cv::Mat mask;

        // 判断HSV范围是否有效
        int hSpan = (params.hueMax >= params.hueMin) ? (params.hueMax - params.hueMin) : (179 - params.hueMin + params.hueMax + 1);
        bool isLowSatCurve = (hSpan > 150 || (params.satMin < 30 && params.valMin < 100));

        // 【修复】判断是否有预生成的连通域掩码（来自彩色背景检测模式）
        bool hasPrecomputedMask = !params.maskPath.isEmpty();

        if (hasPrecomputedMask)
        {
            // 【优先使用预生成的精确掩码】
            // 彩色背景模式下，detectCurvesOnColoredBackground 已经通过连通域分析
            // 为每条曲线生成了独立的精确掩码，比HSV重新分割更可靠
            mask = cv::imread(params.maskPath.toStdString(), cv::IMREAD_GRAYSCALE);
            if (mask.empty())
            {
                // 掩码文件读取失败，回退到其他策略
                hasPrecomputedMask = false;
            }
        }

        if (!hasPrecomputedMask && isLowSatCurve)
        {
            // 低饱和度曲线且无预生成掩码：用灰度二值化并根据centerY分离
            cv::Mat allCurvesMask = binarizeForCurve(frame, chartRegion);

            if (validParams.size() > 1 && params.centerY > 0)
            {
                // 【修复】使用加权中点分离，在边界处留缓冲区避免硬切割
                int splitUp = chartRegion.y;
                int splitDown = chartRegion.y + chartRegion.height;

                // 向上查找相邻曲线的centerY
                for (int j = ci - 1; j >= 0; --j)
                {
                    if (validParams[j].centerY > 0)
                    {
                        // 向当前曲线中心偏移30%（给下方曲线更多空间）
                        splitUp = params.centerY + (validParams[j].centerY - params.centerY) * 3 / 10;
                        break;
                    }
                }
                // 向下查找相邻曲线的centerY
                for (size_t j = ci + 1; j < validParams.size(); ++j)
                {
                    if (validParams[j].centerY > 0)
                    {
                        // 向当前曲线中心偏移30%
                        splitDown = params.centerY + (validParams[j].centerY - params.centerY) * 7 / 10;
                        break;
                    }
                }

                mask = cv::Mat::zeros(frame.size(), CV_8UC1);
                for (int y = splitUp; y < splitDown && y < frame.rows; ++y)
                {
                    if (y < 0) continue;
                    for (int x = chartRegion.x; x < chartRegion.x + chartRegion.width && x < frame.cols; ++x)
                    {
                        if (y < allCurvesMask.rows && x < allCurvesMask.cols && allCurvesMask.at<uchar>(y, x) > 0)
                            mask.at<uchar>(y, x) = 255;
                    }
                }
            }
            else
            {
                mask = allCurvesMask;
            }
        }
        else
        {
            // 正常情况：使用HSV颜色分割
            mask = isolateCurvePixels(frame, tmpConfig, chartRegion);
        }

        // 用半透明颜色叠加该曲线的掩膜区域
        cv::Mat overlay(frame.size(), CV_8UC3, cv::Scalar(0, 0, 0));
        overlay.setTo(color, mask);
        cv::addWeighted(display, 1.0, overlay, 0.2, 0, display);

        // 追踪曲线并连线
        QList<QPointF> curvePoints = traceCurveSubpixel(mask, chartRegion);
        if (curvePoints.size() >= 2)
        {
            for (int i = 1; i < curvePoints.size(); ++i)
            {
                cv::Point p1(static_cast<int>(curvePoints[i - 1].x()),
                             static_cast<int>(curvePoints[i - 1].y()));
                cv::Point p2(static_cast<int>(curvePoints[i].x()),
                             static_cast<int>(curvePoints[i].y()));
                cv::line(display, p1, p2, color, 2);
            }
        }

        // 标注HSV参数
        QString info = QStringLiteral("Curve%1: H[%2-%3] S[%4-255] V[%5-255] pts:%6")
                           .arg(ci + 1)
                           .arg(params.hueMin)
                           .arg(params.hueMax)
                           .arg(params.satMin)
                           .arg(params.valMin)
                           .arg(curvePoints.size());
        cv::putText(display, info.toStdString(), cv::Point(10, 25 + ci * 22),
                    cv::FONT_HERSHEY_SIMPLEX, 0.5, color, 1);
    }

    // 4. 保存结果
    QFileInfo videoInfo(videoPath);
    QString basePath = videoInfo.absolutePath() + QStringLiteral("/%1")
                                                      .arg(videoInfo.completeBaseName());
    QString tagSuffix;
    if (!tag.isEmpty())
    {
        tagSuffix = QStringLiteral("_") + tag;
        tagSuffix.replace(' ', '_');
        tagSuffix.remove(QRegExp("[^A-Za-z0-9_\-]"));
    }

    QString savePath = basePath + tagSuffix + "_curve_detected.png";
    bool ok = cv::imwrite(savePath.toStdString(), display);
    return ok ? savePath : QString();
}

/**
 * @brief 彩色背景上的多曲线检测（基于灰度/亮度差异）
 *
 * 适用于背景是彩色（高饱和度），而曲线是深色/灰色（低饱和度）的情况。
 * 算法流程：
 * 1. 统计灰度直方图，找背景主亮度
 * 2. 多阈值二值化，分离出与背景亮度差异大的区域
 * 3. 连通域分析，识别各条曲线
 * 4. 对每条曲线统计HSV特征，生成检测参数
 *
 * @param frame 原始帧
 * @param gray 灰度图
 * @param hsv HSV图
 * @param chartRegion 图表区域
 * @param innerRegion 内部采样区域
 * @param totalFrames 总帧数（计算采样间隔）
 * @param debugDir 调试图片输出目录
 * @param useBgSuppression 是否启用背景抑制
 * @return 检测到的多条曲线参数列表
 */
QList<AutoDetectedParams> CurveExtractor::detectCurvesOnColoredBackground(
    const cv::Mat &frame, const cv::Mat &gray, const cv::Mat &hsv,
    const cv::Rect &chartRegion, const cv::Rect &innerRegion,
    int totalFrames, const QString &debugDir, bool useBgSuppression)
{
    QList<AutoDetectedParams> results;

    // 1. 统计图表区域内的灰度直方图，确定背景主亮度
    int grayHist[256] = {};
    int xEnd = std::min(innerRegion.x + innerRegion.width, frame.cols);
    int yEnd = std::min(innerRegion.y + innerRegion.height, frame.rows);

    for (int y = innerRegion.y; y < yEnd; ++y)
    {
        for (int x = innerRegion.x; x < xEnd; ++x)
        {
            grayHist[gray.at<uchar>(y, x)]++;
        }
    }

    // 找灰度直方图的峰值（主背景亮度）
    int bgGrayPeak = 0;
    int bgGrayMaxCount = 0;
    for (int i = 0; i < 256; ++i)
    {
        if (grayHist[i] > bgGrayMaxCount)
        {
            bgGrayMaxCount = grayHist[i];
            bgGrayPeak = i;
        }
    }

    // 平滑后重新找峰值（避免噪声干扰）
    int smoothedGray[256];
    for (int i = 0; i < 256; ++i)
    {
        int sum = 0;
        for (int d = -3; d <= 3; ++d)
        {
            int idx = i + d;
            if (idx >= 0 && idx < 256)
                sum += grayHist[idx];
        }
        smoothedGray[i] = sum / 7;
    }
    bgGrayPeak = 0;
    bgGrayMaxCount = 0;
    for (int i = 0; i < 256; ++i)
    {
        if (smoothedGray[i] > bgGrayMaxCount)
        {
            bgGrayMaxCount = smoothedGray[i];
            bgGrayPeak = i;
        }
    }

    // 保存灰度直方图调试图
    if (!debugDir.isEmpty())
    {
        int histW = 512, histH = 200;
        cv::Mat histImg(histH, histW, CV_8UC3, cv::Scalar(0));
        int maxVal = 0;
        for (int i = 0; i < 256; ++i)
            if (smoothedGray[i] > maxVal) maxVal = smoothedGray[i];
        if (maxVal > 0)
        {
            for (int i = 0; i < 256; ++i)
            {
                int barH = static_cast<int>(static_cast<double>(smoothedGray[i]) / maxVal * (histH - 10));
                cv::rectangle(histImg, cv::Point(i * 2, histH - barH), cv::Point(i * 2 + 1, histH), cv::Scalar(255, 255, 255), -1);
                // 标记峰值位置
                if (i == bgGrayPeak)
                    cv::line(histImg, cv::Point(i * 2, histH), cv::Point(i * 2, 0), cv::Scalar(0, 0, 255), 2);
            }
            char txt[64];
            sprintf(txt, "Bg peak=%d", bgGrayPeak);
            cv::putText(histImg, txt, cv::Point(10, 20), cv::FONT_HERSHEY_SIMPLEX, 0.5, cv::Scalar(0, 0, 255), 1);
        }
        cv::imwrite((debugDir + "debug_grayHist.png").toStdString(), histImg);
    }

    // 2. 基于多特征的曲线像素检测
    // 对于彩色背景，曲线的主要特征是：饱和度明显低于背景 + 色相/亮度与背景不同

    // 首先计算背景的平均HSV值（从边缘采样）
    double bgAvgH = 0, bgAvgS = 0, bgAvgV = 0;
    double bgHueSin = 0, bgHueCos = 0;
    long bgCount = 0;
    int sampleStrip = 5; // 边缘采样宽度
    {
        // 采样图表区域边缘
        cv::Rect topEdge(chartRegion.x + 10, chartRegion.y, chartRegion.width - 20, sampleStrip);
        cv::Rect bottomEdge(chartRegion.x + 10, chartRegion.y + chartRegion.height - sampleStrip, chartRegion.width - 20, sampleStrip);

        auto sampleRect = [&](const cv::Rect &r) {
            if (r.x < 0 || r.y < 0 || r.x + r.width > frame.cols || r.y + r.height > frame.rows) return;
            for (int y = r.y; y < r.y + r.height; y += 2) {
                for (int x = r.x; x < r.x + r.width; x += 2) {
                    cv::Vec3b px = hsv.at<cv::Vec3b>(y, x);
                    const double hueAngle = static_cast<double>(px[0]) * 2.0 * CV_PI / 180.0;
                    bgHueSin += std::sin(hueAngle);
                    bgHueCos += std::cos(hueAngle);
                    bgAvgS += px[1];
                    bgAvgV += px[2];
                    bgCount++;
                }
            }
        };
        sampleRect(topEdge);
        sampleRect(bottomEdge);
    }

    if (bgCount <= 0)
    {
        // Without a valid background sample, thresholds are undefined. Returning
        // no automatic detections is safer than classifying most of the frame.
        return results;
    }

    {
        const double meanAngle = std::atan2(bgHueSin, bgHueCos);
        bgAvgH = meanAngle * 180.0 / (2.0 * CV_PI);
        if (bgAvgH < 0.0)
            bgAvgH += 180.0;
        bgAvgS /= bgCount;
        bgAvgV /= bgCount;
    }

    // 调试输出
    if (!debugDir.isEmpty()) {
        FILE *fp = fopen((debugDir + "debug_bg_hsv.txt").toStdString().c_str(), "w");
        if (fp) {
            fprintf(fp, "Background HSV: H=%.1f S=%.1f V=%.1f\n", bgAvgH, bgAvgS, bgAvgV);
            fprintf(fp, "Gray peak: %d\n", bgGrayPeak);
            fclose(fp);
        }
    }

    // 创建曲线掩码：基于以下条件之一即可认为是曲线像素
    //
    // 【重要改进】原有算法只考虑"低于背景阈值"的条件，只能检测灰色/深色曲线。
    // 对于彩色背景上的有色曲线（如青色背景上的蓝色曲线），需要额外的颜色差异检测。
    //
    // 检测策略（多条件OR）：
    // 1. 饱和度显著低于背景 → 捕捉灰色/低饱和度曲线
    // 2. 明度显著低于背景 → 捕捉深色曲线
    // 3. 灰度显著低于背景峰值 → 捕捉暗色区域
    // 4.【新增】HSV综合距离超过阈值 → 捕捉有色曲线（解决蓝线/青色背景hDist过小的问题）
    cv::Mat curveMask = cv::Mat::zeros(frame.size(), CV_8UC1);

    int satThreshold = std::max(50, static_cast<int>(bgAvgS) - 40); // 饱和度阈值
    int valThreshold = std::max(100, static_cast<int>(bgAvgV) - 50); // 明度阈值

    // 条件4的参数：HSV加权欧氏距离阈值
    //
    // 【关键数值分析】青色背景上的蓝色曲线：
    //   背景:     H≈93, S≈255, V≈255
    //   蓝线亮点: H≈100, S≈230, V=230 → dist≈36
    //   蓝线中点: H≈100, S≈200, V=200 → dist≈78
    //   蓝线暗点: H≈100, S≈150, V=140 → dist≈154
    //   背景噪声: H≈95, S≈250, V=252  → dist≈6
    //
    // 阈值取25：高于噪声(≈6)，可捕获蓝线中暗部及以上(>36的大部分)，
    //         配合15x11闭运算核桥接间隙，再由CC合并算法整合碎片。
    const double colorDistThreshold = 25.0; // 综合颜色距离阈值（经实测校准的折中值）
    double wH = 1.0; // 色相权重（考虑环绕：0和179相邻）
    double wS = 1.0; // 饱和度权重
    double wV = 1.0; // 明度权重

    for (int y = chartRegion.y; y < chartRegion.y + chartRegion.height; ++y)
    {
        for (int x = chartRegion.x; x < chartRegion.x + chartRegion.width; ++x)
        {
            cv::Vec3b px = hsv.at<cv::Vec3b>(y, x);
            int h = px[0], s = px[1], v = px[2];
            int g = gray.at<uchar>(y, x);

            bool isCurve = false;

            // 条件1: 低饱和度（最关键的特征）→ 捕捉灰色曲线
            if (s < satThreshold) isCurve = true;

            // 条件2: 低明度 → 捕捉深色曲线
            if (v < valThreshold) isCurve = true;

            // 条件3: 灰度显著低于背景峰值 → 捕捉暗色区域
            if (g < bgGrayPeak - 25) isCurve = true;

            // 条件4【新增】: HSV加权欧氏距离 → 捕捉有色曲线（如蓝线）
            // 核心改进：不再依赖单一色相距离，而是用综合颜色距离。
            // 解决问题：蓝线(H≈100)与青色背景(H≈93)色相差仅7，单纯hDist无法区分，
            // 但结合S/V差异后，蓝线与背景的综合距离足够大。
            if (!isCurve && s > 30)
            {
                // 计算色相的环形距离（0和179相邻）
                int hDist = std::min(std::abs(h - static_cast<int>(bgAvgH)),
                                      180 - std::abs(h - static_cast<int>(bgAvgH)));
                int sDiff = std::abs(s - static_cast<int>(bgAvgS));
                int vDiff = std::abs(v - static_cast<int>(bgAvgV));

                // 加权欧氏距离
                double colorDist = std::sqrt(
                    wH * hDist * hDist +
                    wS * sDiff * sDiff +
                    wV * vDiff * vDiff);

                if (colorDist >= colorDistThreshold)
                {
                    isCurve = true;
                }
            }

            if (isCurve)
                curveMask.at<uchar>(y, x) = 255;
        }
    }

    // Remove isolated short grid dashes before the large closing operation.
    // Closing first would join dashed horizontal grid lines into false curves.
    removeSmallComponents(curveMask, 30);

    // Bridge small gaps in genuine traces after short grid fragments are gone.
    cv::Mat closeK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(15, 11));
    cv::Mat openK = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(3, 3));
    cv::morphologyEx(curveMask, curveMask, cv::MORPH_CLOSE, closeK);
    cv::morphologyEx(curveMask, curveMask, cv::MORPH_OPEN, openK);

    // 去除网格线
    removeAxisLines(curveMask, chartRegion);

    // 用竖线开运算去除残留网格线
    cv::Mat vKernel = cv::getStructuringElement(cv::MORPH_RECT, cv::Size(1, 15));
    cv::Mat vLines;
    cv::morphologyEx(curveMask, vLines, cv::MORPH_OPEN, vKernel);
    cv::subtract(curveMask, vLines, curveMask);

    // 再次形态学清理
    cv::morphologyEx(curveMask, curveMask, cv::MORPH_CLOSE, closeK);
    removeSmallComponents(curveMask, 30);

    // 保存中间结果
    if (!debugDir.isEmpty())
    {
        cv::imwrite((debugDir + "debug_curveMask.png").toStdString(), curveMask);
    }

    // 3. 连通域分析：识别各条曲线
    cv::Mat labels, stats, centroids;
    int nLabels = cv::connectedComponentsWithStats(curveMask, labels, stats, centroids, 8);

    if (nLabels <= 1)
    {
        // 没有检测到曲线，返回空结果
        return results;
    }

    // 收集有效连通域（按面积排序）
    struct ComponentInfo
    {
        int label;
        int area;
        int centerX;
        int centerY;
        double avgGray;
        double avgSat;
        double avgHue;
        double avgVal;
    };
    std::vector<ComponentInfo> components;

    for (int i = 1; i < nLabels; ++i)
    {
        int area = stats.at<int>(i, cv::CC_STAT_AREA);
        int w = stats.at<int>(i, cv::CC_STAT_WIDTH);
        int h = stats.at<int>(i, cv::CC_STAT_HEIGHT);

        // 过滤太小的区域（曲线应该是较长的线段）
        if (area < 200)
            continue;

        // 过滤近似方形的区域（文字、刻度等）
        double aspect = (w > 0 && h > 0) ? static_cast<double>(std::max(w, h)) / std::min(w, h) : 1.0;
        if (area < 200 && aspect < 2.0)
            continue;

        ComponentInfo info;
        info.label = i;
        info.area = area;
        info.centerX = stats.at<int>(i, cv::CC_STAT_LEFT) + w / 2;
        info.centerY = stats.at<int>(i, cv::CC_STAT_TOP) + h / 2;

        // 计算该连通域的平均HSV和灰度值
        long sumG = 0, sumS = 0, sumH = 0, sumV = 0, count = 0;
        for (int y = innerRegion.y; y < yEnd; ++y)
        {
            for (int x = innerRegion.x; x < xEnd; ++x)
            {
                if (labels.at<int>(y, x) == i)
                {
                    sumG += gray.at<uchar>(y, x);
                    cv::Vec3b px = hsv.at<cv::Vec3b>(y, x);
                    sumS += px[1];
                    sumH += px[0];
                    sumV += px[2];
                    count++;
                }
            }
        }

        if (count > 0)
        {
            info.avgGray = static_cast<double>(sumG) / count;
            info.avgSat = static_cast<double>(sumS) / count;
            info.avgHue = static_cast<double>(sumH) / count;
            info.avgVal = static_cast<double>(sumV) / count;
        }
        else
        {
            info.avgGray = info.avgSat = info.avgHue = info.avgVal = 0;
        }

        components.push_back(info);
    }

    // 按面积降序排序
    std::sort(components.begin(), components.end(),
              [](const ComponentInfo &a, const ComponentInfo &b) { return a.area > b.area; });

    if (components.size() > 5)
        components.resize(5);

    // 【修复3】智能连通域合并：基于Y方向邻近度+X轴重叠的合并策略
    // 问题：一条曲线（特别是粗/有断裂的曲线）可能被分成多个连通域，
    //       简单按面积取TopN会导致同一曲线的不同片段被误判为不同曲线。
    // 解决：将Y中心接近且X范围有重叠的连通域合并为同一条曲线。
    struct MergedGroup
    {
        std::vector<int> labelIndices; // components中的索引列表
        int totalArea = 0;
        int yGroup = 0; // 加权平均Y坐标
        int xMin = INT_MAX, xMax = 0;
        double avgGray = 0;
        double avgSat = 0;
        double avgHue = 0;
        double avgVal = 0;
    };
    std::vector<MergedGroup> groups;

    for (size_t i = 0; i < components.size(); ++i)
    {
        const ComponentInfo &ci = components[i];
        int ciLeft = stats.at<int>(ci.label, cv::CC_STAT_LEFT);
        int ciRight = ciLeft + stats.at<int>(ci.label, cv::CC_STAT_WIDTH);

        bool merged = false;
        for (auto &grp : groups)
        {
            // 计算当前组与该分量的Y距离和X重叠
            int yDist = std::abs(ci.centerY - grp.yGroup);
            int overlap = std::min(ciRight, grp.xMax) - std::max(ciLeft, grp.xMin);

            // 合并条件：Y方向接近(同一曲线的不同片段) 且 X轴有重叠
            // 【修复】放宽合并条件以适应碎裂严重的蓝线：
            //   Y距离阈值从60提高到120（蓝线在某些区域波动较大）
            //   X重叠要求从width/10降到width/20（碎片可能较短）
            // 合并条件：Y方向接近(同一曲线的不同片段) 且 X轴有重叠
            // 【修复】放宽合并条件：
            //   Y距离阈值90，X重叠要求降低到width/25（碎片可能很短且水平错位）
            if (yDist < 90 && overlap > chartRegion.width / 25)
            {
                grp.labelIndices.push_back(static_cast<int>(i));
                grp.totalArea += ci.area;
                grp.xMin = std::min(grp.xMin, ciLeft);
                grp.xMax = std::max(grp.xMax, ciRight);
                // 更新加权平均Y坐标
                grp.yGroup = (grp.yGroup * (grp.totalArea - ci.area) + ci.centerY * ci.area) / grp.totalArea;
                // 加权平均HSV/灰度
                int newCount = 0;
                for (int idx : grp.labelIndices) newCount += components[idx].area;
                grp.avgGray = 0; grp.avgSat = 0; grp.avgHue = 0; grp.avgVal = 0;
                for (int idx : grp.labelIndices)
                {
                    grp.avgGray += components[idx].avgGray * components[idx].area;
                    grp.avgSat += components[idx].avgSat * components[idx].area;
                    grp.avgHue += components[idx].avgHue * components[idx].area;
                    grp.avgVal += components[idx].avgVal * components[idx].area;
                }
                if (newCount > 0)
                {
                    grp.avgGray /= newCount;
                    grp.avgSat /= newCount;
                    grp.avgHue /= newCount;
                    grp.avgVal /= newCount;
                }
                merged = true;
                break;
            }
        }

        if (!merged)
        {
            MergedGroup newGroup;
            newGroup.labelIndices.push_back(static_cast<int>(i));
            newGroup.totalArea = ci.area;
            newGroup.yGroup = ci.centerY;
            newGroup.xMin = ciLeft;
            newGroup.xMax = ciRight;
            newGroup.avgGray = ci.avgGray;
            newGroup.avgSat = ci.avgSat;
            newGroup.avgHue = ci.avgHue;
            newGroup.avgVal = ci.avgVal;
            groups.push_back(newGroup);
        }
    }

    // 按总面积排序，保留最大的几组
    std::sort(groups.begin(), groups.end(),
              [](const MergedGroup &a, const MergedGroup &b) { return a.totalArea > b.totalArea; });
    if (groups.size() > 5)
        groups.resize(5);

    // 按 Y 坐标重新排序（从上到下），确保Curve1=上方，Curve2=下方
    std::sort(groups.begin(), groups.end(),
              [](const MergedGroup &a, const MergedGroup &b) { return a.yGroup < b.yGroup; });

    int sampleInterval = (totalFrames > 0) ? std::max(1, totalFrames / 40) : 1;

    // 调试输出合并信息
    if (!debugDir.isEmpty())
    {
        FILE *fp = fopen((debugDir + "debug_merge_info.txt").toStdString().c_str(), "w");
        if (fp)
        {
            fprintf(fp, "Components: %zu, Groups after merge: %zu\n", components.size(), groups.size());
            for (size_t gi = 0; gi < groups.size(); ++gi)
            {
                fprintf(fp, "  Group %zu: Y=%d area=%d labels=[", gi, groups[gi].yGroup, groups[gi].totalArea);
                for (int li : groups[gi].labelIndices) fprintf(fp, "%d ", li);
                fprintf(fp, "] avgGray=%.0f avgSat=%.0f\n", groups[gi].avgGray, groups[gi].avgSat);
            }
            fclose(fp);
        }
    }

    // 4. 为每个合并组生成检测参数
    for (size_t ci = 0; ci < groups.size(); ++ci)
    {
        const MergedGroup &grp = groups[ci];

        AutoDetectedParams params;
        params.valid = true;
        params.sampleInterval = sampleInterval;

        // 收集该合并组内所有像素的HSV范围（遍历组内所有连通域标签）
        int localSMin = 255, localSMax = 0;
        int localVMin = 255, localVMax = 0;
        int localHMin = 180, localHMax = 0;
        int pixCount = 0;

        for (int labelIdx : grp.labelIndices)
        {
            int targetLabel = components[labelIdx].label;
            for (int y = chartRegion.y; y < chartRegion.y + chartRegion.height; ++y)
            {
                for (int x = chartRegion.x; x < chartRegion.x + chartRegion.width; ++x)
                {
                    if (labels.at<int>(y, x) == targetLabel)
                    {
                        cv::Vec3b px = hsv.at<cv::Vec3b>(y, x);
                        int h = px[0], s = px[1], v = px[2];

                        if (h < localHMin) localHMin = h;
                        if (h > localHMax) localHMax = h;
                        if (s < localSMin) localSMin = s;
                        if (s > localSMax) localSMax = s;
                        if (v < localVMin) localVMin = v;
                        if (v > localVMax) localVMax = v;
                        pixCount++;
                    }
                }
            }
        }

        if (pixCount < 10)
            continue;

        // 设置 HSV 范围（加余量）
        int hSpan = (localHMax >= localHMin) ? (localHMax - localHMin) : (179 - localHMin + localHMax + 1);
        int hMargin = std::max(5, std::min(hSpan / 3, 20));

        if (localHMin <= localHMax)
        {
            params.hueMin = std::max(0, localHMin - hMargin);
            params.hueMax = std::min(179, localHMax + hMargin);
        }
        else
        {
            // 色相环绕
            params.hueMin = (localHMin + hMargin) % 180;
            params.hueMax = (localHMax - hMargin + 180) % 180;
        }

        int sMargin = std::max(15, (localSMax - localSMin) / 3);
        params.satMin = std::max(0, localSMin - sMargin);
        params.valMin = std::max(0, localVMin - 25);

        // 设置Y坐标信息（使用合并组的加权平均Y），用于后续多曲线分离
        params.centerY = grp.yGroup;
        params.avgY = static_cast<int>(grp.avgGray); // 复用字段存储平均灰度（用于分离）

        // 生成并保存该曲线的独立掩码（包含合并组内所有连通域）
        if (!debugDir.isEmpty())
        {
            cv::Mat singleMask = cv::Mat::zeros(frame.size(), CV_8UC1);
            for (int labelIdx : grp.labelIndices)
            {
                int targetLabel = components[labelIdx].label;
                for (int y = chartRegion.y; y < chartRegion.y + chartRegion.height; ++y)
                {
                    for (int x = chartRegion.x; x < chartRegion.x + chartRegion.width; ++x)
                    {
                        if (labels.at<int>(y, x) == targetLabel)
                            singleMask.at<uchar>(y, x) = 255;
                    }
                }
            }
            QString maskPath = debugDir + QStringLiteral("curveMask_%1.png").arg(ci);
            cv::imwrite(maskPath.toStdString(), singleMask);
            params.maskPath = maskPath;
        }

        results.append(params);
    }

    // 5. 保存可视化结果
    if (!debugDir.isEmpty() && !results.isEmpty())
    {
        cv::Mat resultImg = frame.clone();
        cv::Scalar colors[] = {
            cv::Scalar(0, 0, 255),   // 红
            cv::Scalar(0, 255, 255), // 黄
            cv::Scalar(255, 0, 0),   // 蓝
            cv::Scalar(0, 255, 0),   // 绿
            cv::Scalar(255, 0, 255)  // 品红
        };

        for (int ri = 0; ri < results.size(); ++ri)
        {
            cv::Scalar color = colors[ri % 5];
            const MergedGroup &grp = groups[ri];

            // 用颜色标记该合并组的所有连通域像素
            for (int labelIdx : grp.labelIndices)
            {
                int targetLabel = components[labelIdx].label;
                for (int y = chartRegion.y; y < chartRegion.y + chartRegion.height; ++y)
                {
                    for (int x = chartRegion.x; x < chartRegion.x + chartRegion.width; ++x)
                    {
                        if (labels.at<int>(y, x) == targetLabel)
                        {
                            resultImg.at<cv::Vec3b>(y, x)[0] = color[0];
                            resultImg.at<cv::Vec3b>(y, x)[1] = color[1];
                            resultImg.at<cv::Vec3b>(y, x)[2] = color[2];
                        }
                    }
                }
            }

            // 标注信息（使用合并组的统计数据）
            char txt[256];
            sprintf(txt, "Curve%d: area=%d center(%d,%d) avgGray=%.0f H[%d-%d] S[%d-]",
                    ri + 1, grp.totalArea,
                    (grp.xMin + grp.xMax) / 2, grp.yGroup,
                    static_cast<int>(grp.avgGray),
                    results[ri].hueMin, results[ri].hueMax, results[ri].satMin);
            cv::putText(resultImg, txt, cv::Point(10, 20 + ri * 18),
                       cv::FONT_HERSHEY_SIMPLEX, 0.4, color, 1);
        }

        cv::imwrite((debugDir + "debug_coloredBg_result.png").toStdString(), resultImg);
    }

    // Post-processing for colored background mode: keep only top + bottom curves by Y position
    if (results.size() > 2)
    {
        // Manual sort by centerY ascending (top to bottom) to avoid Qt iterator issues
        for (int i = 0; i < results.size() - 1; ++i)
        {
            for (int j = i + 1; j < results.size(); ++j)
            {
                if (results.at(j).centerY < results.at(i).centerY)
                {
                    AutoDetectedParams tmp = results[i];
                    results[i] = results[j];
                    results[j] = tmp;
                }
            }
        }

        AutoDetectedParams topCurve = results.first();
        AutoDetectedParams bottomCurve = results.at(results.size() - 1);

        results.clear();
        results.append(topCurve);
        results.append(bottomCurve);

        if (!debugDir.isEmpty())
        {
            FILE *fp = fopen((debugDir + "debug_postprocess.txt").toStdString().c_str(), "w");
            if (fp)
            {
                fprintf(fp, "Post-processed: kept top(Y=%d) + bottom(Y=%d) curves\n",
                        results.at(0).centerY, results.at(1).centerY);
                for (int i = 0; i < results.size(); ++i)
                    fprintf(fp, "  Curve %d: H[%d-%d] S[%d-255] V[%d-255] Y=%d\n",
                            i + 1, results.at(i).hueMin, results.at(i).hueMax, results.at(i).satMin,
                            results.at(i).valMin, results.at(i).centerY);
                fclose(fp);
            }
        }
    }

    return results;
}

#endif // USE_OPENCV
