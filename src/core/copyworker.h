#ifndef COPYWORKER_H
#define COPYWORKER_H

#include <QObject>
#include <QMutex>
#include <QWaitCondition>

#include "../common/pathutils.h"
#include "copyplan.h"

/**
 * @brief 文件复制工作线程
 *
 * 根据 CopyPlan 执行文件/目录的复制操作，支持暂停、取消和进度汇报。
 * 设计为在独立线程中运行，通过信号与主线程通信。
 */
class CopyWorker : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param plan  复制计划，包含源路径和目标路径列表
     * @param parent 父对象
     */
    explicit CopyWorker(const CopyPlan &plan, QObject *parent = nullptr);

public slots:
    /**
     * @brief 开始执行复制任务
     *
     * 遍历 CopyPlan 中的所有条目，依次执行复制操作，
     * 并通过信号汇报进度和日志。任务全部完成后发射 finished 信号。
     */
    void process();

    /**
     * @brief 请求暂停或恢复复制任务
     * @param paused true 表示暂停，false 表示恢复
     */
    void requestPause(bool paused);

    /**
     * @brief 请求取消复制任务
     *
     * 设置取消标志，当前复制步骤完成后将不再继续后续任务。
     */
    void requestCancel();

signals:
    /**
     * @brief 复制进度变化信号
     * @param completedTasks 已完成的任务数
     * @param totalTasks     总任务数
     * @param message        当前进度描述信息
     */
    void progressChanged(int completedTasks, int totalTasks, const QString &message);

    /**
     * @brief 日志消息信号
     * @param message 日志内容，在复制操作的各个阶段触发
     */
    void logMessage(const QString &message);

    /**
     * @brief 暂停状态变化信号
     * @param paused true 表示已暂停，false 表示已恢复
     */
    void pausedStateChanged(bool paused);

    /**
     * @brief 复制任务完成信号
     * @param summary 复制结果摘要，包含成功/失败数量等统计信息
     */
    void finished(const CopySummary &summary);

private:
    /**
     * @brief 将单个源条目复制到目标目录
     * @param source           源条目，可为文件或目录
     * @param targetDirectory  目标目录路径
     * @param detailMessage    输出参数，操作详情或错误信息
     * @return 复制结果状态
     */
    PathUtils::CopyResult copySourceToTarget(const SourceEntry &source,
                                             const QString &targetDirectory,
                                             QString *detailMessage);

    /**
     * @brief 将整个目录递归复制到目标路径
     * @param sourceDirectoryPath 源目录路径
     * @param targetDirectoryPath 目标目录路径
     * @param detailMessage       输出参数，操作详情或错误信息
     * @return 复制结果状态
     */
    PathUtils::CopyResult copyDirectoryToTarget(const QString &sourceDirectoryPath,
                                                QString targetDirectoryPath,
                                                QString *detailMessage);

    /**
     * @brief 将单个文件复制到目标路径
     * @param sourceFilePath  源文件路径
     * @param targetFilePath  目标文件路径
     * @param detailMessage   输出参数，操作详情或错误信息
     * @return 复制结果状态
     */
    PathUtils::CopyResult copyFileToTarget(const QString &sourceFilePath,
                                           const QString &targetFilePath,
                                           QString *detailMessage);

    /**
     * @brief 检查暂停或取消状态，必要时阻塞等待
     * @return true 表示任务已取消，应中止；false 表示可继续执行
     */
    bool waitIfPausedOrCancelled();

    CopyPlan m_plan;                   ///< 复制计划，保存所有待复制的源和目标路径
    mutable QMutex m_stateMutex;       ///< 保护暂停/取消状态的互斥锁
    QWaitCondition m_pauseCondition;   ///< 暂停等待条件变量
    bool m_pauseRequested = false;     ///< 暂停请求标志
    bool m_cancelRequested = false;    ///< 取消请求标志
};

#endif // COPYWORKER_H