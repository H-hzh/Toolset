#ifndef VIDEOCURVECONTROLLER_H
#define VIDEOCURVECONTROLLER_H

#include <QObject>

#include "curvemodel.h"

class QThread;
class VideoCurveWorker;

/**
 * @brief 视频曲线分析控制器
 *
 * 管理视频曲线分析任务的生命周期，负责在独立工作线程中执行分析，
 * 并通过信号向外部报告进度、结果和错误信息。
 */
class VideoCurveController : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param parent 父对象指针
     */
    explicit VideoCurveController(QObject *parent = nullptr);

    /** @brief 析构函数，确保工作线程安全退出 */
    ~VideoCurveController() override;

    /**
     * @brief 查询当前是否正在执行分析任务
     * @return 正在运行返回 true，否则返回 false
     */
    bool isRunning() const;

    /**
     * @brief 启动视频曲线分析任务
     * @param config 分析配置参数，包含输入路径、输出设置等
     */
    void startAnalysis(const AnalysisConfig &config);

    /** @brief 取消正在执行的分析任务，等待工作线程安全终止 */
    void cancelAnalysis();

signals:
    /** @brief 分析任务已启动时触发 */
    void analysisStarted();

    /**
     * @brief 分析进度变化时触发
     * @param currentVideo 当前正在处理的视频序号
     * @param totalVideos  视频总数
     * @param message      当前进度描述信息
     */
    void progressChanged(int currentVideo, int totalVideos, const QString &message);

    /**
     * @brief 产生日志信息时触发
     * @param message 日志内容
     */
    void logMessage(const QString &message);

    /**
     * @brief 单个视频分析完成时触发
     * @param result 该视频的分析结果
     */
    void videoFinished(const AnalysisResult &result);

    /** @brief 所有视频分析完成时触发 */
    void allFinished();

    /**
     * @brief 分析过程中发生错误时触发
     * @param errorMessage 错误描述信息
     */
    void analysisError(const QString &errorMessage);

    /**
     * @brief 检测到曲线颜色范围时触发
     * @param ranges         曲线 HSV 颜色范围列表
     * @param sampleInterval 采样间隔（毫秒）
     */
    void curvesDetected(const QList<CurveHSVRange> &ranges, int sampleInterval);

private:
    QThread *m_activeThread;          ///< 当前活跃的工作线程
    VideoCurveWorker *m_activeWorker; ///< 当前活跃的工作对象
};

#endif // VIDEOCURVECONTROLLER_H
