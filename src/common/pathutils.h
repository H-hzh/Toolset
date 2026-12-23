#ifndef PATHUTILS_H
#define PATHUTILS_H

#include <functional>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include "../core/copyplan.h"

namespace PathUtils {

enum class CopyResult {
    Success,
    Skipped,
    Cancelled,
    Failed
};

inline QString normalizePath(const QString &path)
{
    const QFileInfo originalInfo(path);
    const QString canonicalPath = originalInfo.canonicalFilePath();
    if (!canonicalPath.isEmpty()) {
        return QDir::fromNativeSeparators(QDir::cleanPath(canonicalPath));
    }

    // For a not-yet-created destination, canonicalize the nearest existing
    // ancestor. This resolves symlinked parent directories before containment
    // checks, instead of comparing an unresolved lexical path.
    QString probe = QDir::cleanPath(originalInfo.absoluteFilePath());
    QStringList suffix;
    while (!QFileInfo(probe).exists() && !QFileInfo(probe).isSymLink()) {
        const QFileInfo probeInfo(probe);
        const QString component = probeInfo.fileName();
        const QString parent = probeInfo.dir().absolutePath();
        if (parent == probe || component.isEmpty()) {
            break;
        }
        suffix.prepend(component);
        probe = parent;
    }

    QString resolvedAncestor = QFileInfo(probe).canonicalFilePath();
    if (resolvedAncestor.isEmpty()) {
        resolvedAncestor = probe;
    }

    QString resolved = QDir::cleanPath(resolvedAncestor);
    for (const QString &component : suffix) {
        resolved = QDir(resolved).filePath(component);
    }

    return QDir::fromNativeSeparators(QDir::cleanPath(resolved));
}

inline QString pathComparisonKey(const QString &path)
{
    const QString normalized = normalizePath(path);
#ifdef Q_OS_WIN
    return normalized.toCaseFolded();
#else
    return normalized;
#endif
}

inline bool pathsEqual(const QString &left, const QString &right)
{
    return pathComparisonKey(left) == pathComparisonKey(right);
}

// Returns true when candidate is the same path as parent or is below it.
inline bool isSameOrChildPath(const QString &parent, const QString &candidate)
{
    const QString parentKey = pathComparisonKey(parent);
    const QString candidateKey = pathComparisonKey(candidate);

    if (candidateKey == parentKey) {
        return true;
    }

    QString prefix = parentKey;
    if (!prefix.endsWith(QLatin1Char('/'))) {
        prefix.append(QLatin1Char('/'));
    }
    return candidateKey.startsWith(prefix);
}

inline QString displayPath(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

inline QString uniquePathVariant(const QString &targetPath, bool directory)
{
    const QFileInfo info(targetPath);
    const QDir parentDirectory = info.dir();
    const QString baseName = directory ? info.fileName() : info.completeBaseName();
    const QString suffix = directory ? QString() : info.completeSuffix();

    int index = 1;
    while (true) {
        QString candidateName;
        if (directory || suffix.isEmpty()) {
            candidateName = QStringLiteral("%1 (%2)").arg(baseName).arg(index);
        } else {
            candidateName = QStringLiteral("%1 (%2).%3").arg(baseName).arg(index).arg(suffix);
        }

        const QString candidatePath = parentDirectory.filePath(candidateName);
        if (!QFileInfo::exists(candidatePath)) {
            return candidatePath;
        }

        ++index;
    }
}

inline bool ensureDirectory(const QString &directoryPath, QString *errorMessage)
{
    QDir directory;
    if (directory.mkpath(directoryPath)) {
        return true;
    }

    if (errorMessage != nullptr) {
        *errorMessage = QStringLiteral("无法创建目录：%1").arg(displayPath(directoryPath));
    }
    return false;
}

inline CopyResult copyFileWithStrategy(const QString &sourceFilePath,
                                       QString targetFilePath,
                                       ConflictStrategy strategy,
                                       QString *detailMessage,
                                       const std::function<bool()> &continueCheck = nullptr)
{
    const QFileInfo sourceInfo(sourceFilePath);
    if (!sourceInfo.exists() || !sourceInfo.isFile()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("源文件不存在或不是普通文件：%1").arg(displayPath(sourceFilePath));
        }
        return CopyResult::Failed;
    }

    if (continueCheck && !continueCheck()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("任务已取消。");
        }
        return CopyResult::Cancelled;
    }

    const QFileInfo targetInfo(targetFilePath);
    QString ensureError;
    if (!ensureDirectory(targetInfo.absolutePath(), &ensureError)) {
        if (detailMessage != nullptr) {
            *detailMessage = ensureError;
        }
        return CopyResult::Failed;
    }

    QFileInfo effectiveTargetInfo(targetFilePath);
    if (effectiveTargetInfo.exists() && effectiveTargetInfo.isDir()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("目标路径被目录占用：%1").arg(displayPath(targetFilePath));
        }
        return CopyResult::Failed;
    }

    if (pathsEqual(sourceFilePath, targetFilePath)) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("拒绝将文件复制到自身：%1").arg(displayPath(sourceFilePath));
        }
        return CopyResult::Failed;
    }

    if (QFileInfo::exists(targetFilePath)) {
        if (strategy == ConflictStrategy::Skip) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("已跳过已存在文件：%1").arg(displayPath(targetFilePath));
            }
            return CopyResult::Skipped;
        }

        if (strategy == ConflictStrategy::Rename) {
            targetFilePath = uniquePathVariant(targetFilePath, false);
        }
    }

    // Open the source before creating the transactional destination. QSaveFile
    // keeps an existing destination intact until commit() succeeds.
    QFile source(sourceFilePath);
    if (!source.open(QIODevice::ReadOnly)) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("无法打开源文件：%1").arg(displayPath(sourceFilePath));
        }
        return CopyResult::Failed;
    }

    QSaveFile target(targetFilePath);
    target.setDirectWriteFallback(false);
    if (!target.open(QIODevice::WriteOnly)) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("无法创建临时目标文件：%1").arg(displayPath(targetFilePath));
        }
        return CopyResult::Failed;
    }

    const qint64 bufferSize = 64 * 1024;
    while (!source.atEnd()) {
        if (continueCheck && !continueCheck()) {
            target.cancelWriting();
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("任务已取消，原目标文件未改变。");
            }
            return CopyResult::Cancelled;
        }

        const QByteArray chunk = source.read(bufferSize);
        if (chunk.isEmpty() && source.error() != QFile::NoError) {
            target.cancelWriting();
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("读取源文件失败：%1").arg(displayPath(sourceFilePath));
            }
            return CopyResult::Failed;
        }

        if (!chunk.isEmpty() && target.write(chunk) != chunk.size()) {
            target.cancelWriting();
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("写入目标文件失败：%1").arg(displayPath(targetFilePath));
            }
            return CopyResult::Failed;
        }
    }

    if (!source.atEnd() && source.error() != QFile::NoError) {
        target.cancelWriting();
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("读取源文件失败：%1").arg(displayPath(sourceFilePath));
        }
        return CopyResult::Failed;
    }

    if (continueCheck && !continueCheck()) {
        target.cancelWriting();
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("任务已取消，原目标文件未改变。");
        }
        return CopyResult::Cancelled;
    }

    if (!target.commit()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("提交目标文件失败：%1（%2）")
                    .arg(displayPath(targetFilePath), target.errorString());
        }
        return CopyResult::Failed;
    }

    if (detailMessage != nullptr) {
        *detailMessage = QStringLiteral("完成：%1 -> %2")
                .arg(displayPath(sourceFilePath), displayPath(targetFilePath));
    }

    return CopyResult::Success;
}

inline CopyResult copyDirectoryRecursively(const QString &sourceDirectoryPath,
                                           QString targetDirectoryPath,
                                           ConflictStrategy strategy,
                                           QString *detailMessage,
                                           const std::function<bool()> &continueCheck = nullptr)
{
    if (continueCheck && !continueCheck()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("任务已取消。");
        }
        return CopyResult::Cancelled;
    }

    const QFileInfo sourceInfo(sourceDirectoryPath);
    const QDir sourceDirectory(sourceDirectoryPath);
    if (!sourceInfo.exists() || !sourceInfo.isDir() || sourceInfo.isSymLink()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("源目录不存在、不是目录或为符号链接：%1")
                    .arg(displayPath(sourceDirectoryPath));
        }
        return CopyResult::Failed;
    }

    if (isSameOrChildPath(sourceDirectoryPath, targetDirectoryPath)) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("拒绝将目录复制到自身或其子目录：%1 -> %2")
                    .arg(displayPath(sourceDirectoryPath), displayPath(targetDirectoryPath));
        }
        return CopyResult::Failed;
    }

    const QFileInfo targetInfo(targetDirectoryPath);
    if (targetInfo.exists() && !targetInfo.isDir()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("目标路径被文件占用：%1").arg(displayPath(targetDirectoryPath));
        }
        return CopyResult::Failed;
    }

    if (targetInfo.exists()) {
        if (strategy == ConflictStrategy::Skip) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("已跳过已存在目录：%1").arg(displayPath(targetDirectoryPath));
            }
            return CopyResult::Skipped;
        }
        if (strategy == ConflictStrategy::Rename) {
            targetDirectoryPath = uniquePathVariant(targetDirectoryPath, true);
        }
    }

    QString ensureError;
    if (!ensureDirectory(targetDirectoryPath, &ensureError)) {
        if (detailMessage != nullptr) {
            *detailMessage = ensureError;
        }
        return CopyResult::Failed;
    }

    const QFileInfoList entries = sourceDirectory.entryInfoList(
        QDir::NoDotAndDotDot | QDir::AllEntries,
        QDir::DirsFirst | QDir::Name);

    QStringList failures;
    QStringList notes;
    bool skipped = false;

    for (const QFileInfo &entry : entries) {
        if (continueCheck && !continueCheck()) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("任务已取消。");
            }
            return CopyResult::Cancelled;
        }

        if (entry.isSymLink()) {
            skipped = true;
            notes.append(QStringLiteral("已跳过符号链接：%1").arg(displayPath(entry.absoluteFilePath())));
            continue;
        }

        const QString targetPath = QDir(targetDirectoryPath).filePath(entry.fileName());
        QString itemMessage;
        CopyResult result;

        if (entry.isDir()) {
            result = copyDirectoryRecursively(entry.absoluteFilePath(), targetPath,
                                              strategy, &itemMessage, continueCheck);
        } else {
            result = copyFileWithStrategy(entry.absoluteFilePath(), targetPath,
                                          strategy, &itemMessage, continueCheck);
        }

        if (result == CopyResult::Cancelled) {
            if (detailMessage != nullptr) {
                *detailMessage = itemMessage;
            }
            return CopyResult::Cancelled;
        }
        if (result == CopyResult::Failed) {
            failures.append(itemMessage);
        } else if (result == CopyResult::Skipped) {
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
            *detailMessage = QStringLiteral("完成：%1").arg(displayPath(targetDirectoryPath));
        }
    }

    if (!failures.isEmpty()) {
        return CopyResult::Failed;
    }
    return skipped ? CopyResult::Skipped : CopyResult::Success;
}

} // namespace PathUtils

#endif // PATHUTILS_H
