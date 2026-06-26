#ifndef COPYSERVICE_H
#define COPYSERVICE_H

#include <QString>
#include <QStringList>

#include "copyplan.h"

/**
 * @brief 文件复制服务类
 *
 * 提供文件复制计划的构建功能，将原始的源路径和目标路径转换为
 * 结构化的复制计划对象。
 */
class CopyService
{
public:
    /**
     * @brief 构建文件复制计划
     *
     * 根据提供的源路径列表和目标路径列表，生成一个完整的复制计划。
     * 会验证路径的有效性，并在出错时提供错误信息。
     *
     * @param rawSources 原始源文件路径列表
     * @param rawTargets 原始目标文件路径列表
     * @param plan 输出参数，用于存储构建好的复制计划
     * @param errorMessage 输出参数，用于存储错误信息（如果发生错误）
     * @return 成功返回 true，失败返回 false
     */
    static bool buildPlan(const QStringList &rawSources,
                          const QStringList &rawTargets,
                          CopyPlan *plan,
                          QString *errorMessage);
};

#endif // COPYSERVICE_H