#ifndef CURVEMODEL_H
#define CURVEMODEL_H

#include <QList>
#include <QMetaType>
#include <QString>
#include <QVector>

/** 从视频帧中提取的单个数据点：帧序号 + 映射后的数据坐标 */
struct CurvePoint
{
    double frameIndex = 0;  ///< 来源帧序号（用于多帧合并时追溯）
    double xValue = 0;      ///< 映射后的X轴数据值
    double yValue = 0;      ///< 映射后的Y轴数据值
};

/** 单条曲线的HSV颜色阈值范围，用于从图表中分割出特定颜色的曲线 */
struct CurveHSVRange
{
    QString label;          ///< 曲线显示名称（如"曲线1"、"温度"）
    int hueMin = 100;       ///< 色相下限（OpenCV: 0-179）
    int hueMax = 130;       ///< 色相上限，若 hueMin > hueMax 表示跨越0/179边界（如红色）
    int satMin = 40;        ///< 饱和度下限
    int valMin = 40;        ///< 明度下限
};

/**
 * @brief 曲线分析的完整配置
 *
 * 包含输入路径、HSV颜色参数、坐标轴映射、分析参数和AI提取设置。
 * 由 UI 层 buildConfig() 构建，传递给 VideoCurveController 启动分析。
 */
struct AnalysisConfig
{
    QStringList videoPaths;             ///< 待分析的视频/图片文件路径列表
    int sampleFrameInterval = 1;        ///< 采样间隔（每隔N帧取一帧分析）
    bool autoDetectHsv = true;          ///< 是否自动检测曲线的HSV颜色范围
    bool autoDetectInterval = true;     ///< 是否自动计算采样间隔
    int curveHueMin = 100;              ///< 手动设置的色相下限（单曲线兼容）
    int curveHueMax = 130;              ///< 手动设置的色相上限
    int curveSatMin = 40;               ///< 手动设置的饱和度下限
    int curveValMin = 40;               ///< 手动设置的明度下限
    QList<CurveHSVRange> curveRanges;   ///< 多曲线的HSV范围列表（优先于单曲线字段）
    bool autoDetectAxes = true;         ///< 是否自动检测坐标轴区域
    bool enableBackgroundSuppression = false; ///< 是否启用背景抑制（去除网格线/背景色）
    bool enableBinarization = false;    ///< 是否启用灰度二值化提取（适用于深色曲线/浅色背景）
    bool doParameterSweep = false;      ///< 是否执行参数扫描（调试用）
    double xMin = 0.0;                  ///< X轴数据范围最小值
    double xMax = 1.0;                  ///< X轴数据范围最大值
    double yMin = 0.0;                  ///< Y轴数据范围最小值
    double yMax = 1.0;                  ///< Y轴数据范围最大值
    int trendSmoothingWindow = 5;       ///< 趋势分析的平滑窗口大小
    double peakThreshold = 0.05;        ///< 峰谷检测的突出度阈值

    // AI extraction settings
    bool useAiExtraction = false;       ///< 是否使用AI模式提取曲线
    QString aiApiEndpoint;              ///< AI API端点URL
    QString aiApiKey;                   ///< AI API密钥
    QString aiModelName;                ///< AI模型名称（如"mimo-v2.5"）
    int aiMaxFrames = 5;                ///< AI模式最大发送帧数
    int aiVideoFps = 2;                 ///< AI模式视频采样FPS
};

/** 曲线的描述性统计量 */
struct CurveStatistics
{
    double minValue = 0;          ///< 数据最小值
    double maxValue = 0;          ///< 数据最大值
    double meanValue = 0;         ///< 数据均值
    double stdDeviation = 0;      ///< 标准差
    double fluctuationRange = 0;  ///< 波动范围（最大值 - 最小值）
    int dataPointCount = 0;       ///< 数据点总数
};

/**
 * @brief 趋势分析结果：线性回归拟合 + 拐点检测
 *
 * 通过 Savitzky-Golay 平滑后做线性回归，得到斜率和R²。
 * 拐点基于一阶导数符号变化检测。
 */
struct TrendResult
{
    /** 趋势方向枚举 */
    enum Direction
    {
        Upward,     ///< 上升趋势
        Downward,   ///< 下降趋势
        Flat        ///< 平稳
    };
    Direction overallDirection = Flat;  ///< 整体趋势方向
    double slope = 0.0;                 ///< 线性回归斜率
    double rSquared = 0.0;              ///< 拟合优度 R²（越接近1线性关系越强）
    QList<int> turningPointIndices;     ///< 拐点在原始数据中的索引
};

/**
 * @brief 周期性分析结果：基于自相关函数检测周期
 *
 * 流程：线性去趋势 → 自相关函数(ACF) → 找ACF峰值估计周期 → 标记峰谷位置
 */
struct PeriodicityResult
{
    bool isPeriodic = false;            ///< 是否检测到周期性
    double estimatedPeriod = 0.0;       ///< 估计的周期（数据点数）
    QList<int> peakIndices;             ///< 峰值在数据中的索引
    QList<int> valleyIndices;           ///< 谷值在数据中的索引
    double autocorrelationPeakValue = 0.0; ///< 自相关函数的峰值（用于判断周期性强度）
};

/**
 * @brief 单个视频/图片的完整分析结果
 *
 * 包含单曲线和多曲线两套数据。当 multiCurvePoints 非空时使用多曲线数据，
 * 否则使用单曲线数据（curvePoints/statistics/trend/periodicity）。
 */
struct AnalysisResult
{
    bool success = false;               ///< 分析是否成功
    QString videoPath;                  ///< 源文件路径
    QString errorMessage;               ///< 失败时的错误信息
    QList<CurvePoint> curvePoints;      ///< 单曲线提取的数据点
    CurveStatistics statistics;         ///< 单曲线统计量
    TrendResult trend;                  ///< 单曲线趋势分析结果
    PeriodicityResult periodicity;      ///< 单曲线周期性分析结果
    int totalFramesProcessed = 0;       ///< 实际处理的帧数

    // Multi-curve results (index matches curveRanges)
    QStringList curveLabels;                    ///< 多曲线标签列表
    QVector<QList<CurvePoint>> multiCurvePoints; ///< 各曲线的数据点
    QVector<CurveStatistics> multiStatistics;    ///< 各曲线的统计量
    QVector<TrendResult> multiTrend;             ///< 各曲线的趋势分析结果
    QVector<PeriodicityResult> multiPeriodicity; ///< 各曲线的周期性分析结果
};

Q_DECLARE_METATYPE(AnalysisResult)

#endif // CURVEMODEL_H
