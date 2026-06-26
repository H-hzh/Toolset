#include "copyservice.h"

#include <QFileInfo>
#include <QSet>

#include "../common/pathutils.h"

/**
 * @brief 构建复制计划
 *
 * 验证用户输入的源路径和目标路径，对路径去重，区分文件/目录类型，最终构建出可执行的 CopyPlan。
 *
 * @param rawSources  用户输入的原始源路径列表
 * @param rawTargets  用户输入的原始目标路径列表
 * @param plan        输出参数，用于接收构建好的复制计划
 * @param errorMessage 输出参数，若构建失败则写入错误描述（可为 nullptr）
 * @return true  构建成功
 * @return false 构建失败（输入无效或路径不存在等）
 */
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

    // 源路径验证：逐条检查路径是否存在，去重，并记录是文件还是目录
    QSet<QString> uniqueSources;
    for (const QString &rawSource : rawSources) {
        const QString normalizedSource = PathUtils::normalizePath(rawSource);
        const QFileInfo sourceInfo(normalizedSource);

        if (!sourceInfo.exists()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("源路径不存在：%1")
                        .arg(PathUtils::displayPath(normalizedSource));
            }
            return false;
        }

        if (uniqueSources.contains(normalizedSource)) {
            continue;
        }

        uniqueSources.insert(normalizedSource);

        SourceEntry entry;
        entry.path = normalizedSource;
        entry.isDirectory = sourceInfo.isDir();
        plan->sources.append(entry);
    }

    // 目标路径验证：目标必须是目录或不存在（不能是文件），并对路径去重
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

        if (uniqueTargets.contains(normalizedTarget)) {
            continue;
        }

        uniqueTargets.insert(normalizedTarget);
        plan->targetDirectories.append(normalizedTarget);
    }

    if (plan->sources.isEmpty() || plan->targetDirectories.isEmpty()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("复制计划为空，请检查输入项。");
        }
        return false;
    }

    return true;
}