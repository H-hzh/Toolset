#include "aiprofilemanager.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>

/**
 * @brief 默认构造函数
 *
 * 创建一个空的 AIProfileManager 实例，需后续调用 load() 加载配置。
 */
AIProfileManager::AIProfileManager()
{
}

/**
 * @brief 从 JSON 文件加载 AI 配置列表
 *
 * 读取指定路径的 JSON 文件，解析其中的配置数组并存储到内存中。
 *
 * @param filePath JSON 文件路径
 * @return true  加载成功
 * @return false 文件无法打开或 JSON 格式不正确
 */
bool AIProfileManager::load(const QString &filePath)
{
    m_filePath = filePath;
    m_profiles.clear();

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }

    QByteArray data = file.readAll();
    file.close();

    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (!doc.isArray()) {
        return false;
    }

    QJsonArray array = doc.array();
    for (const QJsonValue &val : array) {
        if (val.isObject()) {
            m_profiles.append(val.toObject());
        }
    }
    return true;
}

/**
 * @brief 将 AI 配置列表保存到 JSON 文件
 *
 * 将当前内存中的配置列表序列化为 JSON 并写入文件。
 *
 * @param filePath 目标文件路径，为空时使用上次加载时的路径
 * @return true  保存成功
 * @return false 文件无法打开或写入失败
 */
bool AIProfileManager::save(const QString &filePath) const
{
    QJsonArray array;
    for (const QJsonObject &obj : m_profiles) {
        array.append(obj);
    }

    QJsonDocument doc(array);
    QFile file(filePath.isEmpty() ? m_filePath : filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return false;
    }
    file.write(doc.toJson(QJsonDocument::Indented));
    file.close();
    return true;
}

/**
 * @brief 获取当前配置数量
 *
 * @return int 配置项的数量
 */
int AIProfileManager::count() const
{
    return m_profiles.size();
}

/**
 * @brief 获取所有配置的名称列表
 *
 * 遍历所有配置项，提取每个配置的 "name" 字段并返回。
 *
 * @return QStringList 配置名称列表，顺序与配置顺序一致
 */
QStringList AIProfileManager::profileNames() const
{
    QStringList names;
    for (const QJsonObject &obj : m_profiles) {
        names.append(obj.value(QStringLiteral("name")).toString());
    }
    return names;
}

/**
 * @brief 根据索引获取指定配置
 *
 * @param index 配置的索引（从 0 开始）
 * @return QJsonObject 配置的 JSON 对象，索引无效时返回空对象
 */
QJsonObject AIProfileManager::profile(int index) const
{
    if (index >= 0 && index < m_profiles.size()) {
        return m_profiles.at(index);
    }
    return {};
}

/**
 * @brief 根据索引获取配置名称
 *
 * @param index 配置的索引（从 0 开始）
 * @return QString 配置的名称，索引无效时返回空字符串
 */
QString AIProfileManager::profileName(int index) const
{
    if (index >= 0 && index < m_profiles.size()) {
        return m_profiles.at(index).value(QStringLiteral("name")).toString();
    }
    return {};
}

/**
 * @brief 添加一个新的 AI 配置
 *
 * @param profile 要添加的配置 JSON 对象
 */
void AIProfileManager::addProfile(const QJsonObject &profile)
{
    m_profiles.append(profile);
}

/**
 * @brief 更新指定索引处的配置
 *
 * @param index   要更新的配置索引（从 0 开始），索引无效时不做任何操作
 * @param profile 新的配置 JSON 对象
 */
void AIProfileManager::updateProfile(int index, const QJsonObject &profile)
{
    if (index >= 0 && index < m_profiles.size()) {
        m_profiles[index] = profile;
    }
}

/**
 * @brief 删除指定索引处的配置
 *
 * @param index 要删除的配置索引（从 0 开始），索引无效时不做任何操作
 */
void AIProfileManager::removeProfile(int index)
{
    if (index >= 0 && index < m_profiles.size()) {
        m_profiles.removeAt(index);
    }
}

/**
 * @brief 获取默认配置文件路径
 *
 * 返回应用程序目录下的 ai_profiles.json 文件路径。
 *
 * @return QString 默认配置文件的完整路径
 */
QString AIProfileManager::defaultFilePath()
{
    return QCoreApplication::applicationDirPath()
           + QDir::separator()
           + QStringLiteral("ai_profiles.json");
}
