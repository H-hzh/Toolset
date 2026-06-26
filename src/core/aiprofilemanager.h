#ifndef AIPROFILEMANAGER_H
#define AIPROFILEMANAGER_H

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

/**
 * @brief AI 曲线提取配置文件的管理器
 *
 * 管理多组 AI 提取配置（以 JSON 对象存储），支持从文件加载、保存，
 * 以及增删改查等操作。配置文件默认存储在用户目录下。
 */
class AIProfileManager
{
public:
    AIProfileManager();

    /**
     * @brief 从指定 JSON 文件加载配置列表
     * @param filePath JSON 文件路径
     * @return 加载成功返回 true，失败返回 false
     */
    bool load(const QString &filePath);

    /**
     * @brief 将当前配置列表保存到指定 JSON 文件
     * @param filePath 目标 JSON 文件路径
     * @return 保存成功返回 true，失败返回 false
     */
    bool save(const QString &filePath) const;

    /**
     * @brief 获取当前配置总数
     * @return 配置项数量
     */
    int count() const;

    /**
     * @brief 获取所有配置的名称列表
     * @return 按顺序返回每条配置的 name 字段值
     */
    QStringList profileNames() const;

    /**
     * @brief 根据索引获取单条配置的完整 JSON 对象
     * @param index 配置索引（从 0 开始）
     * @return 对应索引的 QJsonObject，索引越界时返回空对象
     */
    QJsonObject profile(int index) const;

    /**
     * @brief 根据索引获取配置名称
     * @param index 配置索引（从 0 开始）
     * @return 配置的 name 字段值，索引越界时返回空字符串
     */
    QString profileName(int index) const;

    /**
     * @brief 添加一条新配置
     * @param profile 要添加的配置 JSON 对象
     */
    void addProfile(const QJsonObject &profile);

    /**
     * @brief 更新指定索引的配置
     * @param index 要更新的配置索引
     * @param profile 新的配置 JSON 对象
     */
    void updateProfile(int index, const QJsonObject &profile);

    /**
     * @brief 删除指定索引的配置
     * @param index 要删除的配置索引
     */
    void removeProfile(int index);

    /**
     * @brief 获取默认配置文件路径
     * @return 用户目录下默认的 AI 配置文件完整路径
     */
    static QString defaultFilePath();

private:
    QVector<QJsonObject> m_profiles;  /** 所有配置的 JSON 对象列表 */
    QString m_filePath;               /** 当前关联的文件路径 */
};

#endif // AIPROFILEMANAGER_H
