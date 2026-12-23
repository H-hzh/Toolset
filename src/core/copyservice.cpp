#include "copyservice.h"

#include <QFileInfo>
#include <QSet>

#include "../common/pathutils.h"

bool CopyService::buildPlan(const QStringList &rawSources,
                            const QStringList &rawTargets,
                            CopyPlan *plan,
                            QString *errorMessage)
{
    if (plan == nullptr) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("内部错误：复制计划输出为空。");
        }
        return false;
    }

    plan->sources.clear();
    plan->targetDirectories.clear();

    if (rawSources.isEmpty()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("请至少添加一个源文件或源文件夹。");
        }
        return false;
    }

    if (rawTargets.isEmpty()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("请至少添加一个目标文件夹。");
        }
        return false;
    }

    QSet<QString> uniqueSources;
    for (const QString &rawSource : rawSources) {
        const QFileInfo rawSourceInfo(rawSource);
        if (rawSourceInfo.isSymLink() && rawSourceInfo.isDir()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("不支持将目录符号链接作为复制源：%1")
                        .arg(PathUtils::displayPath(rawSource));
            }
            return false;
        }

        const QString normalizedSource = PathUtils::normalizePath(rawSource);
        const QFileInfo sourceInfo(normalizedSource);

        if (!sourceInfo.exists()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("源路径不存在：%1")
                        .arg(PathUtils::displayPath(normalizedSource));
            }
            return false;
        }

        if (sourceInfo.isSymLink() && sourceInfo.isDir()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("不支持将目录符号链接作为复制源：%1")
                        .arg(PathUtils::displayPath(normalizedSource));
            }
            return false;
        }

        if (uniqueSources.contains(PathUtils::pathComparisonKey(normalizedSource))) {
            continue;
        }

        uniqueSources.insert(PathUtils::pathComparisonKey(normalizedSource));

        SourceEntry entry;
        entry.path = normalizedSource;
        entry.isDirectory = sourceInfo.isDir();
        plan->sources.append(entry);
    }

    QSet<QString> uniqueTargets;
    for (const QString &rawTarget : rawTargets) {
        const QString normalizedTarget = PathUtils::normalizePath(rawTarget);
        const QFileInfo targetInfo(normalizedTarget);

        if (targetInfo.exists() && !targetInfo.isDir()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("目标路径不是文件夹：%1")
                        .arg(PathUtils::displayPath(normalizedTarget));
            }
            return false;
        }

        const QString targetKey = PathUtils::pathComparisonKey(normalizedTarget);
        if (uniqueTargets.contains(targetKey)) {
            continue;
        }

        uniqueTargets.insert(targetKey);
        plan->targetDirectories.append(normalizedTarget);
    }

    for (const SourceEntry &source : plan->sources) {
        const QFileInfo sourceInfo(source.path);
        for (const QString &targetDirectory : plan->targetDirectories) {
            if (source.isDirectory
                    && PathUtils::isSameOrChildPath(source.path, targetDirectory)) {
                if (errorMessage != nullptr) {
                    *errorMessage = QStringLiteral("目标目录不能与源目录相同或位于源目录内部：%1 -> %2")
                            .arg(PathUtils::displayPath(source.path),
                                 PathUtils::displayPath(targetDirectory));
                }
                plan->sources.clear();
                plan->targetDirectories.clear();
                return false;
            }

            if (!source.isDirectory) {
                const QString finalTarget = QDir(targetDirectory).filePath(sourceInfo.fileName());
                if (PathUtils::pathsEqual(source.path, finalTarget)) {
                    if (errorMessage != nullptr) {
                        *errorMessage = QStringLiteral("目标文件与源文件相同，拒绝复制：%1")
                                .arg(PathUtils::displayPath(source.path));
                    }
                    plan->sources.clear();
                    plan->targetDirectories.clear();
                    return false;
                }
            }
        }
    }

    if (plan->sources.isEmpty() || plan->targetDirectories.isEmpty()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("复制计划为空，请检查输入项。");
        }
        return false;
    }

    return true;
}
