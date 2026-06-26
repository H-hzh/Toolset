#ifndef COPYPLAN_H
#define COPYPLAN_H

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>

/** 冲突处理策略 */
enum class ConflictStrategy {
    Overwrite = 0,  ///< 覆盖已有文件
    Skip,           ///< 跳过已有文件
    Rename          ///< 重命名新文件（如 "file (1).txt"）
};

/** 单个源路径条目 */
struct SourceEntry
{
    QString path;           ///< 源文件或目录的完整路径
    bool isDirectory = false; ///< 是否为目录
};

/**
 * @brief 复制计划：N源 × M目标 的笛卡尔积
 *
 * 由 CopyService::buildPlan() 构建，包含去重后的源和目标路径，
 * 以及冲突处理策略。taskCount() 返回总任务数。
 */
struct CopyPlan
{
    QList<SourceEntry> sources;                     ///< 去重后的源路径列表
    QStringList targetDirectories;                  ///< 去重后的目标目录列表
    ConflictStrategy conflictStrategy = ConflictStrategy::Overwrite; ///< 冲突处理策略

    /** 返回总任务数（源数 × 目标数） */
    int taskCount() const
    {
        return sources.count() * targetDirectories.count();
    }
};

/**
 * @brief 跨线程传递的执行结果统计
 *
 * CopyWorker 在后台线程中更新，通过信号传递给 UI 线程显示。
 */
struct CopySummary
{
    int totalTasks = 0;         ///< 总任务数
    int completedTasks = 0;     ///< 已完成任务数
    int successCount = 0;       ///< 成功数
    int failureCount = 0;       ///< 失败数
    int skippedCount = 0;       ///< 跳过数
    bool cancelled = false;     ///< 是否被用户取消
    QStringList failureMessages;///< 失败原因列表
};

Q_DECLARE_METATYPE(ConflictStrategy)
Q_DECLARE_METATYPE(CopySummary)

#endif // COPYPLAN_H
