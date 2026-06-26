#ifndef LISTPANEL_H
#define LISTPANEL_H

#include <QStringList>
#include <QWidget>

class QFileInfo;
class QListWidget;
class QMimeData;
class QEvent;

/**
 * @brief 文件/目录路径列表面板组件
 *
 * 提供一个可拖放的列表界面，用于管理和展示文件或目录路径。
 * 支持通过对话框添加文件或目录，支持拖放操作，支持删除和清空，
 * 并通过 QSettings 记住最近访问的目录路径。
 */
class ListPanel : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param title       面板标题文本
     * @param settingsKey 用于持久化最近目录的 QSettings 键名
     * @param allowFiles  true 表示接受文件路径，false 表示仅接受目录路径
     * @param parent      父窗口指针
     */
    explicit ListPanel(const QString &title,
                       const QString &settingsKey,
                       bool allowFiles,
                       QWidget *parent = nullptr);

    /**
     * @brief 获取当前列表中的所有路径
     * @return 路径字符串列表
     */
    QStringList paths() const;

    /**
     * @brief 批量设置列表中的路径（会先清空现有内容）
     * @param paths 要设置的路径列表
     */
    void setPaths(const QStringList &paths);

signals:
    /** @brief 当列表中的路径发生变化时触发 */
    void pathsChanged();

protected:
    /**
     * @brief 事件过滤器，用于拦截列表控件的拖放事件
     * @param watched 被监听的对象
     * @param event   事件对象
     * @return true 表示事件已被处理，false 交给默认处理
     */
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    /** @brief 弹出文件选择对话框添加文件路径 */
    void addFiles();

    /** @brief 弹出目录选择对话框添加目录路径 */
    void addDirectory();

    /** @brief 删除列表中当前选中的路径项 */
    void removeSelected();

    /** @brief 清空列表中的所有路径 */
    void clearAll();

private:
    /**
     * @brief 批量添加路径到列表，自动去重并滚动到最新项
     * @param paths 要添加的路径列表
     */
    void addPaths(const QStringList &paths);

    /**
     * @brief 将单个路径添加到列表（如果不存在）
     * @param path 要添加的路径
     * @return true 表示成功添加，false 表示路径已存在
     */
    bool addUniquePath(const QString &path);

    /**
     * @brief 判断指定文件信息是否符合当前面板的接受类型（文件或目录）
     * @param fileInfo 待检查的文件信息
     * @return true 表示可接受，false 表示不接受
     */
    bool isAcceptedPath(const QFileInfo &fileInfo) const;

    /**
     * @brief 从 MIME 数据中提取符合接受类型的路径列表（用于拖放处理）
     * @param mimeData 拖放操作中的 MIME 数据
     * @return 符合条件的路径列表
     */
    QStringList extractAcceptedPaths(const QMimeData *mimeData) const;

    /**
     * @brief 从 QSettings 中读取最近使用的目录路径
     * @return 最近使用的目录路径，若无记录则返回空字符串
     */
    QString recentDirectory() const;

    /**
     * @brief 将指定路径的所在目录保存到 QSettings 作为最近使用目录
     * @param path 要记住的路径
     */
    void rememberRecentPath(const QString &path);

    QListWidget *m_listWidget;   /**< 路径列表控件 */
    QString m_settingsKey;       /**< QSettings 持久化键名 */
    bool m_allowFiles;           /**< 是否允许添加文件（false 时仅允许目录） */
};

#endif // LISTPANEL_H
