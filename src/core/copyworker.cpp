#include "copyworker.h"

#include <QDir>
#include <QMutexLocker>

#include "../common/pathutils.h"

/**
 * @brief 构造函数，初始化复制工作器
 * @param plan  复制计划，包含源文件列表、目标目录列表和冲突策略
 * @param parent  父对象指针，用于 Qt 对象树管理
 */
CopyWorker::CopyWorker(const CopyPlan &plan, QObject *parent)
    : QObject(parent)
    , m_plan(plan)
{
}

/**
 * @brief 执行复制任务的主入口，在独立 QThread 上运行
 *
 * 双层循环遍历所有目标目录和源文件/目录，逐一执行复制操作。
 * 通过信号 logMessage/progressChanged/finished 与 UI 线程通信。
 */
void CopyWorker::process()
{
    CopySummary summary;
    summary.totalTasks = m_plan.taskCount();

    if (summary.totalTasks == 0) {
        emit finished(summary);
        return;
    }

    // 双层循环：外层遍历所有目标目录，内层遍历所有源文件/目录，逐一执行复制
    for (const QString &targetDirectory : m_plan.targetDirectories) {
        for (const SourceEntry &source : m_plan.sources) {
            if (!waitIfPausedOrCancelled()) {
                summary.cancelled = true;
                emit logMessage(QStringLiteral("任务已取消。"));
                emit finished(summary);
                return;
            }

            const QString taskLabel = QStringLiteral("正在复制：%1 -> %2")
                    .arg(PathUtils::displayPath(source.path), PathUtils::displayPath(targetDirectory));

            emit logMessage(taskLabel);

            QString detailMessage;
            const PathUtils::CopyResult result = copySourceToTarget(source, targetDirectory, &detailMessage);
            if (result == PathUtils::CopyResult::Success) {
                ++summary.successCount;
            } else if (result == PathUtils::CopyResult::Skipped) {
                ++summary.skippedCount;
            } else if (result == PathUtils::CopyResult::Cancelled) {
                summary.cancelled = true;
                if (!detailMessage.isEmpty()) {
                    emit logMessage(detailMessage);
                }
                emit finished(summary);
                return;
            } else {
                ++summary.failureCount;
                summary.failureMessages.append(detailMessage);
            }

            if (!detailMessage.isEmpty()) {
                emit logMessage(detailMessage);
            }

            ++summary.completedTasks;
            emit progressChanged(summary.completedTasks, summary.totalTasks, taskLabel);
        }
    }

    emit finished(summary);
}

/**
 * @brief 线程安全的暂停/恢复控制
 *
 * 通过 m_stateMutex 保护共享状态，用 m_pauseCondition 唤醒挂起的线程。
 *
 * @param paused  true 表示请求暂停，false 表示请求恢复
 */
void CopyWorker::requestPause(bool paused)
{
    {
        QMutexLocker locker(&m_stateMutex);
        m_pauseRequested = paused;
        if (!m_pauseRequested) {
            m_pauseCondition.wakeAll();
        }
    }

    emit pausedStateChanged(paused);
}

/**
 * @brief 线程安全的取消控制
 *
 * 设置取消标志后唤醒可能处于暂停挂起状态的工作线程。
 */
void CopyWorker::requestCancel()
{
    {
        QMutexLocker locker(&m_stateMutex);
        m_cancelRequested = true;
        m_pauseRequested = false;
        m_pauseCondition.wakeAll();
    }

    emit pausedStateChanged(false);
}

/**
 * @brief 将单个源条目复制到目标目录，根据类型分发到文件或目录复制函数
 * @param source           源文件或目录条目
 * @param targetDirectory  目标目录路径
 * @param detailMessage    [out] 操作详情或错误信息，可为 nullptr
 * @return 复制结果：Success/Failed/Skipped/Cancelled
 */
PathUtils::CopyResult CopyWorker::copySourceToTarget(const SourceEntry &source,
                                                     const QString &targetDirectory,
                                                     QString *detailMessage)
{
    if (!waitIfPausedOrCancelled()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("任务已取消。");
        }
        return PathUtils::CopyResult::Cancelled;
    }

    QString ensureError;
    if (!PathUtils::ensureDirectory(targetDirectory, &ensureError)) {
        if (detailMessage != nullptr) {
            *detailMessage = ensureError;
        }
        return PathUtils::CopyResult::Failed;
    }

    const QFileInfo sourceInfo(source.path);
    const QString targetPath = QDir(targetDirectory).filePath(sourceInfo.fileName());

    if (source.isDirectory) {
        return copyDirectoryToTarget(source.path, targetPath, detailMessage);
    }

    return copyFileToTarget(source.path, targetPath, detailMessage);
}

/**
 * @brief 递归复制整个目录到目标路径
 *
 * 处理目录冲突策略（Skip/Rename），递归遍历子目录和文件。
 *
 * @param sourceDirectoryPath   源目录路径
 * @param targetDirectoryPath   目标目录路径（Rename 策略下可能被修改）
 * @param detailMessage         [out] 操作详情或错误信息，可为 nullptr
 * @return 复制结果：Success/Failed/Skipped/Cancelled
 */
PathUtils::CopyResult CopyWorker::copyDirectoryToTarget(const QString &sourceDirectoryPath,
                                                        QString targetDirectoryPath,
                                                        QString *detailMessage)
{
    if (!waitIfPausedOrCancelled()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("任务已取消。");
        }
        return PathUtils::CopyResult::Cancelled;
    }

    const QDir sourceDirectory(sourceDirectoryPath);
    if (!sourceDirectory.exists()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("源目录不存在：%1").arg(PathUtils::displayPath(sourceDirectoryPath));
        }
        return PathUtils::CopyResult::Failed;
    }

    const QFileInfo targetInfo(targetDirectoryPath);
    if (targetInfo.exists() && targetInfo.isFile()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("目标路径被文件占用：%1").arg(PathUtils::displayPath(targetDirectoryPath));
        }
        return PathUtils::CopyResult::Failed;
    }

    if (targetInfo.exists()) {
        if (m_plan.conflictStrategy == ConflictStrategy::Skip) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("已跳过已存在目录：%1").arg(PathUtils::displayPath(targetDirectoryPath));
            }
            return PathUtils::CopyResult::Skipped;
        }

        if (m_plan.conflictStrategy == ConflictStrategy::Rename) {
            targetDirectoryPath = PathUtils::uniquePathVariant(targetDirectoryPath, true);
        }
    }

    QString ensureError;
    if (!PathUtils::ensureDirectory(targetDirectoryPath, &ensureError)) {
        if (detailMessage != nullptr) {
            *detailMessage = ensureError;
        }
        return PathUtils::CopyResult::Failed;
    }

    const QFileInfoList entries = sourceDirectory.entryInfoList(
        QDir::NoDotAndDotDot | QDir::AllEntries,
        QDir::DirsFirst | QDir::Name);

    QString lastMessage = QStringLiteral("完成：%1").arg(PathUtils::displayPath(targetDirectoryPath));
    PathUtils::CopyResult aggregateResult = PathUtils::CopyResult::Success;

    for (const QFileInfo &entry : entries) {
        if (!waitIfPausedOrCancelled()) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("任务已取消。");
            }
            return PathUtils::CopyResult::Cancelled;
        }

        QString nestedMessage;
        const QString targetPath = QDir(targetDirectoryPath).filePath(entry.fileName());
        const PathUtils::CopyResult result = entry.isDir()
                ? copyDirectoryToTarget(entry.absoluteFilePath(), targetPath, &nestedMessage)
                : copyFileToTarget(entry.absoluteFilePath(), targetPath, &nestedMessage);

        if (result == PathUtils::CopyResult::Cancelled || result == PathUtils::CopyResult::Failed) {
            if (detailMessage != nullptr) {
                *detailMessage = nestedMessage;
            }
            return result;
        }

        if (result == PathUtils::CopyResult::Skipped) {
            aggregateResult = PathUtils::CopyResult::Skipped;
        }

        if (!nestedMessage.isEmpty()) {
            lastMessage = nestedMessage;
        }
    }

    if (detailMessage != nullptr) {
        *detailMessage = lastMessage;
    }

    return aggregateResult;
}

/**
 * @brief 复制单个文件到目标路径
 * @param sourceFilePath  源文件路径
 * @param targetFilePath  目标文件路径
 * @param detailMessage   [out] 操作详情或错误信息，可为 nullptr
 * @return 复制结果：Success/Failed/Skipped/Cancelled
 */
PathUtils::CopyResult CopyWorker::copyFileToTarget(const QString &sourceFilePath,
                                                   const QString &targetFilePath,
                                                   QString *detailMessage)
{
    return PathUtils::copyFileWithStrategy(sourceFilePath,
                                           targetFilePath,
                                           m_plan.conflictStrategy,
                                           detailMessage,
                                           [this]() { return waitIfPausedOrCancelled(); });
}

/**
 * @brief 阻塞等待点，当请求暂停时线程在此挂起
 *
 * 当请求暂停时线程在此挂起，直到恢复或取消。
 *
 * @return true 表示可继续执行，false 表示已取消
 */
bool CopyWorker::waitIfPausedOrCancelled()
{
    QMutexLocker locker(&m_stateMutex);
    while (m_pauseRequested && !m_cancelRequested) {
        m_pauseCondition.wait(&m_stateMutex);
    }

    return !m_cancelRequested;
}