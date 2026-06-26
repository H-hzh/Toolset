#ifndef CURVEANALYZER_H
#define CURVEANALYZER_H

#include <QList>
#include <QVector>

#include "curvemodel.h"

/**
 * @brief 曲线数据分析器
 *
 * 提供对曲线数据点的统计分析、趋势分析和周期性分析功能。
 * 所有方法均为静态方法，无需实例化即可使用。
 */
class CurveAnalyzer
{
public:
    /**
     * @brief 计算曲线数据的描述性统计量
     * @param points 曲线数据点列表
     * @return 包含最小值、最大值、均值、标准差、波动范围和数据点数量的统计结果
     */
    static CurveStatistics computeStatistics(const QList<CurvePoint> &points);

    /**
     * @brief 分析曲线的整体趋势
     *
     * 使用移动平均平滑数据后进行线性回归，检测趋势方向和拐点。
     *
     * @param points         曲线数据点列表
     * @param smoothingWindow 移动平均的窗口大小
     * @return 趋势分析结果，包含方向、斜率、R² 拟合优度和拐点索引
     */
    static TrendResult analyzeTrend(const QList<CurvePoint> &points, int smoothingWindow);

    /**
     * @brief 分析曲线的周期性特征
     *
     * 基于自相关函数检测数据中的周期性模式，并标记峰谷位置。
     *
     * @param points         曲线数据点列表
     * @param peakThreshold  峰值检测的最小显著性阈值
     * @return 周期性分析结果，包含是否周期性、估计周期、峰谷索引和自相关峰值
     */
    static PeriodicityResult analyzePeriodicity(const QList<CurvePoint> &points, double peakThreshold);

private:
    /**
     * @brief 计算一维数据的简单移动平均
     * @param values     输入数据序列
     * @param windowSize 移动平均窗口大小
     * @return 平滑后的数据序列（长度为 values.size() - windowSize + 1）
     */
    static QVector<double> movingAverage(const QVector<double> &values, int windowSize);

    /**
     * @brief 使用 Savitzky-Golay 滤波器对数据进行平滑
     * @param values     输入数据序列
     * @param windowSize 滤波窗口大小（必须为奇数）
     * @return 平滑后的数据序列
     */
    static QVector<double> savitzkyGolaySmooth(const QVector<double> &values, int windowSize);

    /**
     * @brief 对二维数据进行最小二乘线性回归
     * @param x         自变量数据序列
     * @param y         因变量数据序列
     * @param slope     [输出] 回归直线的斜率
     * @param intercept [输出] 回归直线的截距
     * @param rSquared  [输出] 拟合优度 R²（越接近 1 线性关系越强）
     */
    static void linearRegression(const QVector<double> &x, const QVector<double> &y,
                                  double *slope, double *intercept, double *rSquared);

    /**
     * @brief 计算一维数据的归一化自相关函数
     * @param values 输入数据序列
     * @return 自相关系数序列
     */
    static QVector<double> autocorrelation(const QVector<double> &values);

    /**
     * @brief 在平滑后的数据中查找拐点（趋势方向改变的位置）
     * @param smoothed    平滑后的数据序列
     * @param xValues     对应的 x 坐标序列
     * @param minAmplitude 拐点处的最小振幅阈值
     * @return 拐点在原始数据中的索引列表
     */
    static QList<int> findTurningPoints(const QVector<double> &smoothed,
                                         const QVector<double> &xValues,
                                         double minAmplitude);

    /**
     * @brief 在数据中查找局部极值点（峰值或谷值）
     * @param values       输入数据序列
     * @param minProminence 局部极值的最小突出度阈值
     * @param findPeaks    true 查找峰值，false 查找谷值
     * @return 局部极值点的索引列表
     */
    static QList<int> findLocalPeaks(const QVector<double> &values, double minProminence, bool findPeaks);
};

#endif // CURVEANALYZER_H
