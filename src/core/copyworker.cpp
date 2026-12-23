#include "copyworker.h"

#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>

#include "../common/pathutils.h"

CopyWorker::CopyWorker(const CopyPlan &plan, QObject *parent)
    : QObject(parent)
    , m_plan(plan)
{
}

void CopyWorker::process()
{
    CopySummary summary;
    summary.totalTasks = m_plan.taskCount();

    if (summary.totalTasks == 0) {
        emit finished(summary);
        return;
    }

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

    const QFileInfo sourceInfo(source.path);
    const QString targetPath = QDir(targetDirectory).filePath(sourceInfo.fileName());

    // Validate containment before creating the destination directory: creating
    // a destination below the source would otherwise mutate the source tree
    // before the recursive-copy guard gets a chance to reject it.
    if (source.isDirectory
            && (PathUtils::isSameOrChildPath(source.path, targetDirectory)
                || PathUtils::isSameOrChildPath(source.path, targetPath))) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("拒绝将目录复制到自身或其子目录：%1 -> %2")
                    .arg(PathUtils::displayPath(source.path),
                         PathUtils::displayPath(targetPath));
        }
        return PathUtils::CopyResult::Failed;
    }

    QString ensureError;
    if (!PathUtils::ensureDirectory(targetDirectory, &ensureError)) {
        if (detailMessage != nullptr) {
            *detailMessage = ensureError;
        }
        return PathUtils::CopyResult::Failed;
    }

    if (source.isDirectory) {
        return copyDirectoryToTarget(source.path, targetPath, detailMessage);
    }

    return copyFileToTarget(source.path, targetPath, detailMessage);
}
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

    const QFileInfo sourceInfo(sourceDirectoryPath);
    const QDir sourceDirectory(sourceDirectoryPath);
    if (!sourceInfo.exists() || !sourceInfo.isDir() || sourceInfo.isSymLink()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("源目录不存在、不是目录或为符号链接：%1")
                    .arg(PathUtils::displayPath(sourceDirectoryPath));
        }
        return PathUtils::CopyResult::Failed;
    }

    if (PathUtils::isSameOrChildPath(sourceDirectoryPath, targetDirectoryPath)) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("拒绝将目录复制到自身或其子目录：%1 -> %2")
                    .arg(PathUtils::displayPath(sourceDirectoryPath),
                         PathUtils::displayPath(targetDirectoryPath));
        }
        return PathUtils::CopyResult::Failed;
    }

    const QFileInfo targetInfo(targetDirectoryPath);
    if (targetInfo.exists() && !targetInfo.isDir()) {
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

    QStringList failures;
    QStringList notes;
    bool skipped = false;

    for (const QFileInfo &entry : entries) {
        if (!waitIfPausedOrCancelled()) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("任务已取消。");
            }
            return PathUtils::CopyResult::Cancelled;
        }

        if (entry.isSymLink()) {
            skipped = true;
            notes.append(QStringLiteral("已跳过符号链接：%1").arg(PathUtils::displayPath(entry.absoluteFilePath())));
            continue;
        }

        QString itemMessage;
        const QString targetPath = QDir(targetDirectoryPath).filePath(entry.fileName());
        const PathUtils::CopyResult result = entry.isDir()
                ? copyDirectoryToTarget(entry.absoluteFilePath(), targetPath, &itemMessage)
                : copyFileToTarget(entry.absoluteFilePath(), targetPath, &itemMessage);

        if (result == PathUtils::CopyResult::Cancelled) {
            if (detailMessage != nullptr) {
                *detailMessage = itemMessage;
            }
            return PathUtils::CopyResult::Cancelled;
        }
        if (result == PathUtils::CopyResult::Failed) {
            failures.append(itemMessage);
        } else if (result == PathUtils::CopyResult::Skipped) {
            skipped = true;
        }
        if (!itemMessage.isEmpty()) {
            notes.append(itemMessage);
        }
    }

    if (detailMessage != nullptr) {
        if (!failures.isEmpty()) {
            *detailMessage = QStringLiteral("目录复制部分失败（%1 项）：\n%2")
                    .arg(failures.size()).arg(failures.join(QLatin1Char('\n')));
        } else if (!notes.isEmpty()) {
            *detailMessage = notes.join(QLatin1Char('\n'));
        } else {
            *detailMessage = QStringLiteral("完成：%1").arg(PathUtils::displayPath(targetDirectoryPath));
        }
    }

    if (!failures.isEmpty()) {
        return PathUtils::CopyResult::Failed;
    }
    return skipped ? PathUtils::CopyResult::Skipped : PathUtils::CopyResult::Success;
}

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

bool CopyWorker::waitIfPausedOrCancelled()
{
    QMutexLocker locker(&m_stateMutex);
    while (m_pauseRequested && !m_cancelRequested) {
        m_pauseCondition.wait(&m_stateMutex);
    }

    return !m_cancelRequested;
}
