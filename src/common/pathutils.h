#ifndef PATHUTILS_H
#define PATHUTILS_H

#include <functional>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include "../core/copyplan.h"

/** 路径处理和文件复制工具函数集合 */
namespace PathUtils {

/** 文件复制操作的结果 */
enum class CopyResult {
    Success,    ///< 复制成功
    Skipped,    ///< 因冲突策略为Skip而跳过
    Cancelled,  ///< 被用户取消
    Failed      ///< 操作失败
};

/**
 * @brief 将路径转为统一的正斜杠格式
 *
 * 优先使用 canonical 路径以解析符号链接，失败时回退到绝对路径。
 * @param path 原始路径
 * @return 标准化后的路径
 */
inline QString normalizePath(const QString &path)
{
    const QFileInfo info(path);
    const QString canonicalPath = info.canonicalFilePath();
    if (!canonicalPath.isEmpty()) {
        return QDir::fromNativeSeparators(canonicalPath);
    }

    return QDir::fromNativeSeparators(info.absoluteFilePath());
}

/** 将路径转为系统原生分隔符格式（用于显示） */
inline QString displayPath(const QString &path)
{
    return QDir::toNativeSeparators(path);
}

/**
 * @brief 生成不冲突的文件名
 *
 * 在目标路径基础上追加序号，如 "file (1).txt"、"folder (2)"。
 * @param targetPath 目标路径
 * @param directory 是否为目录
 * @return 不冲突的完整路径
 */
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

/**
 * @brief 确保目录存在，不存在则递归创建
 * @param directoryPath 目录路径
 * @param errorMessage [out] 失败时的错误信息
 * @return 是否成功
 */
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

/**
 * @brief 核心文件复制函数
 *
 * 支持 Skip/Rename/Overwrite 三种冲突策略，用 64KB 缓冲区分块复制，支持取消检查。
 * @param sourceFilePath 源文件路径
 * @param targetFilePath 目标文件路径（Rename策略下可能被修改）
 * @param strategy 冲突处理策略
 * @param detailMessage [out] 操作详情信息
 * @param continueCheck 取消检查回调，返回 false 表示应取消
 * @return 复制结果状态
 */
    inline CopyResult copyFileWithStrategy(const QString &sourceFilePath,
                                           QString targetFilePath,
                                           ConflictStrategy strategy,
                                           QString *detailMessage,
                                           const std::function<bool()> &continueCheck = nullptr)
{
    const QFileInfo sourceInfo(sourceFilePath);
    if (!sourceInfo.exists() || !sourceInfo.isFile()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("源文件不存在：%1").arg(displayPath(sourceFilePath));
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

    if (QFile::exists(targetFilePath)) {
        if (strategy == ConflictStrategy::Skip) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("已跳过已存在文件：%1").arg(displayPath(targetFilePath));
            }
            return CopyResult::Skipped;
        }

        if (strategy == ConflictStrategy::Rename) {
            targetFilePath = uniquePathVariant(targetFilePath, false);
        } else if (!QFile::remove(targetFilePath)) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("无法覆盖目标文件：%1").arg(displayPath(targetFilePath));
            }
            return CopyResult::Failed;
        }
    }

    QFile source(sourceFilePath);
    if (!source.open(QIODevice::ReadOnly)) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("无法打开源文件：%1").arg(displayPath(sourceFilePath));
        }
        return CopyResult::Failed;
    }

    QFile target(targetFilePath);
    if (!target.open(QIODevice::WriteOnly)) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("无法创建目标文件：%1").arg(displayPath(targetFilePath));
        }
        return CopyResult::Failed;
    }

    const qint64 bufferSize = 64 * 1024;
    while (!source.atEnd()) {
        if (continueCheck && !continueCheck()) {
            source.close();
            target.close();
            target.remove();
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("任务已取消。");
            }
            return CopyResult::Cancelled;
        }

        const QByteArray chunk = source.read(bufferSize);
        if (chunk.isEmpty() && !source.atEnd()) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("读取源文件失败：%1").arg(displayPath(sourceFilePath));
            }
            target.close();
            target.remove();
            return CopyResult::Failed;
        }

        qint64 written = target.write(chunk);
        if (written != chunk.size()) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("写入目标文件失败：%1").arg(displayPath(targetFilePath));
            }
            target.close();
            target.remove();
            return CopyResult::Failed;
        }
    }

    if (!target.flush()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("无法保存目标文件：%1").arg(displayPath(targetFilePath));
        }
        target.close();
        target.remove();
        return CopyResult::Failed;
    }

    if (detailMessage != nullptr) {
        *detailMessage = sourceFilePath == targetFilePath
                ? QStringLiteral("完成：%1").arg(displayPath(targetFilePath))
                : QStringLiteral("完成：%1 -> %2")
                      .arg(displayPath(sourceFilePath), displayPath(targetFilePath));
    }

    return CopyResult::Success;
}

/**
 * @brief 递归复制目录
 *
 * 遍历源目录下所有文件和子目录，逐个复制到目标目录。遇到失败或取消立即中止。
 * @param sourceDirectoryPath 源目录路径
 * @param targetDirectoryPath 目标目录路径
 * @param strategy 冲突处理策略
 * @param detailMessage [out] 操作详情信息
 * @param continueCheck 取消检查回调
 * @return 复制结果状态
 */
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

    const QDir sourceDirectory(sourceDirectoryPath);
    if (!sourceDirectory.exists()) {
        if (detailMessage != nullptr) {
            *detailMessage = QStringLiteral("源目录不存在：%1").arg(displayPath(sourceDirectoryPath));
        }
        return CopyResult::Failed;
    }

    const QFileInfo targetInfo(targetDirectoryPath);
    if (targetInfo.exists() && targetInfo.isFile()) {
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

    QStringList subMessages;

    for (const QFileInfo &entry : entries) {
        if (continueCheck && !continueCheck()) {
            if (detailMessage != nullptr) {
                *detailMessage = QStringLiteral("任务已取消。");
            }
            return CopyResult::Cancelled;
        }

        const QString targetPath = QDir(targetDirectoryPath).filePath(entry.fileName());

        if (entry.isDir()) {
            QString nestedMessage;
            const CopyResult result = copyDirectoryRecursively(entry.absoluteFilePath(), targetPath, strategy, &nestedMessage, continueCheck);
            if (result == CopyResult::Failed) {
                if (detailMessage != nullptr) {
                    *detailMessage = nestedMessage;
                }
                return CopyResult::Failed;
            }
            if (result == CopyResult::Cancelled) {
                if (detailMessage != nullptr) {
                    *detailMessage = nestedMessage;
                }
                return CopyResult::Cancelled;
            }
            if (!nestedMessage.isEmpty()) {
                subMessages.append(nestedMessage);
            }
            continue;
        }

        QString fileMessage;
        const CopyResult result = copyFileWithStrategy(entry.absoluteFilePath(), targetPath, strategy, &fileMessage, continueCheck);
        if (result == CopyResult::Failed) {
            if (detailMessage != nullptr) {
                *detailMessage = fileMessage;
            }
            return CopyResult::Failed;
        }
        if (result == CopyResult::Cancelled) {
            if (detailMessage != nullptr) {
                *detailMessage = fileMessage;
            }
            return CopyResult::Cancelled;
        }
        if (!fileMessage.isEmpty()) {
            subMessages.append(fileMessage);
        }
    }

    if (detailMessage != nullptr) {
        if (subMessages.isEmpty()) {
            *detailMessage = QStringLiteral("完成：%1").arg(displayPath(targetDirectoryPath));
        } else {
            *detailMessage = subMessages.last();
        }
    }

    return CopyResult::Success;
}

} // namespace PathUtils

#endif // PATHUTILS_H
