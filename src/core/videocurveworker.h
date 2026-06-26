#ifndef VIDEOCURVEWORKER_H
#define VIDEOCURVEWORKER_H

#include <QObject>
#include <QAtomicInt>

#include "curvemodel.h"

/**
 * @brief 视频/图片曲线提取与分析的工作线程
 *
 * 在独立线程中执行视频帧采样、曲线像素提取、坐标映射及统计分析。
 * 支持传统 HSV 颜色阈值提取和 AI 智能提取两种模式。
 * 通过信号将进度、日志和分析结果回传给 UI 线程，支持中途取消。
 */
class VideoCurveWorker : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param config 曲线分析配置（包含输入路径、HSV 参数、坐标映射、AI 设置等）
     * @param parent 父对象
     */
    explicit VideoCurveWorker(const AnalysisConfig &config, QObject *parent = nullptr);

public slots:
    /**
     * @brief 开始执行批量分析任务
     *
     * 按顺序处理配置中的所有视频/图片，逐个发送分析结果。
     * 处理完成后发送 allFinished 信号。
     */
    void process();

    /**
     * @brief 请求取消当前分析任务
     *
     * 设置取消标志，工作线程在下一个处理周期检查到后会提前终止。
     */
    void requestCancel();

signals:
    /**
     * @brief 进度变化信号
     * @param currentVideo 当前正在处理的视频序号（从 1 开始）
     * @param totalVideos 视频总数
     * @param message 当前阶段的描述文本
     */
    void progressChanged(int currentVideo, int totalVideos, const QString &message);

    /**
     * @brief 日志消息信号
     * @param message 日志内容，用于在 UI 中显示处理过程信息
     */
    void logMessage(const QString &message);

    /**
     * @brief 单个视频/图片分析完成信号
     * @param result 该视频的完整分析结果（含曲线数据、统计量、趋势等）
     */
    void videoFinished(const AnalysisResult &result);

    /**
     * @brief 全部分析任务完成信号
     */
    void allFinished();

    /**
     * @brief 自动检测到曲线 HSV 范围后发出的信号
     * @param ranges 检测到的各条曲线 HSV 颜色范围列表
     * @param sampleInterval 自动检测的采样帧间隔
     */
    void curvesDetected(const QList<CurveHSVRange> &ranges, int sampleInterval);

private:
    /**
     * @brief 使用传统 HSV 方法处理单个视频
     * @param videoPath 视频文件路径
     * @param videoIndex 视频在列表中的索引
     * @return 该视频的分析结果
     */
    AnalysisResult processOneVideo(const QString &videoPath, int videoIndex);

    /**
     * @brief 使用 AI 方法处理单个视频
     * @param videoPath 视频文件路径
     * @param videoIndex 视频在列表中的索引
     * @return 该视频的分析结果
     */
    AnalysisResult processOneVideoWithAI(const QString &videoPath, int videoIndex);

    /**
     * @brief 处理单张图片（提取曲线数据）
     * @param imagePath 图片文件路径
     * @param imageIndex 图片在列表中的索引
     * @return 该图片的分析结果
     */
    AnalysisResult processOneImage(const QString &imagePath, int imageIndex);

    /**
     * @brief 合并多帧提取的数据点，去除重复或相近的点
     * @param allPoints 所有帧提取的原始数据点列表
     * @return 合并去重后的数据点列表
     */
    QList<CurvePoint> mergePoints(const QList<CurvePoint> &allPoints);

    /**
     * @brief 对已有曲线数据执行统计分析和趋势分析
     * @param result 包含曲线数据的分析结果（将被就地补充统计量和趋势信息）
     * @return 补充完整后的分析结果
     */
    AnalysisResult runAnalysis(AnalysisResult result);

    /**
     * @brief 获取当前配置中的所有视频/图片路径列表
     * @return 文件路径列表
     */
    QStringList videoPaths() const;

    AnalysisConfig m_config;           /** 分析配置（HSV 参数、坐标范围、AI 设置等） */
    QAtomicInt m_cancelRequested;      /** 线程安全的取消标志，非 0 表示已请求取消 */
};

#endif // VIDEOCURVEWORKER_H
