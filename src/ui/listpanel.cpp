#include "listpanel.h"

#include <QAbstractItemView>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QPushButton>
#include <QSettings>
#include <QUrl>
#include <QVBoxLayout>

#include "../common/pathutils.h"

namespace {

/**
 * @brief 生成用于 QSettings 存储最近目录的键名
 * @param settingsKey 设置项的标识键
 * @return 格式化后的完整设置键路径
 */
QString settingsPathKey(const QString &settingsKey)
{
    return QStringLiteral("listPanel/%1/recentDirectory").arg(settingsKey);
}

/**
 * @brief 弹出文件选择对话框，允许用户选择多个已有文件
 * @param parent 父窗口指针
 * @param title 对话框标题
 * @param initialDirectory 初始打开目录
 * @return 用户选择的文件路径列表，取消时返回空列表
 */
QStringList selectFiles(QWidget *parent, const QString &title, const QString &initialDirectory)
{
    QFileDialog dialog(parent, title, initialDirectory);
    dialog.setFileMode(QFileDialog::ExistingFiles);

    if (dialog.exec() != QDialog::Accepted) {
        return QStringList();
    }

    return dialog.selectedFiles();
}

/**
 * @brief 弹出目录选择对话框，允许用户多选目录
 * @param parent 父窗口指针
 * @param title 对话框标题
 * @param initialDirectory 初始打开目录
 * @return 用户选择的目录路径列表（已去重），取消时返回空列表
 */
QStringList selectDirectories(QWidget *parent, const QString &title, const QString &initialDirectory)
{
    QFileDialog dialog(parent, title, initialDirectory);
    dialog.setFileMode(QFileDialog::Directory);
    dialog.setOption(QFileDialog::ShowDirsOnly, true);
    dialog.setOption(QFileDialog::DontUseNativeDialog, true);

    const auto views = dialog.findChildren<QAbstractItemView *>();
    for (QAbstractItemView *view : views) {
        view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    }

    if (dialog.exec() != QDialog::Accepted) {
        return QStringList();
    }

    QStringList directories;
    const QStringList selectedPaths = dialog.selectedFiles();
    for (const QString &path : selectedPaths) {
        if (!path.isEmpty()) {
            directories.append(path);
        }
    }

    directories.removeDuplicates();
    return directories;
}

} // namespace

/**
 * @brief 构造函数，初始化列表面板的 UI 布局和信号连接
 * @param title 面板标题文本
 * @param settingsKey 用于持久化最近目录的设置键
 * @param allowFiles 是否允许添加文件（true 表示源面板，false 表示目标面板仅允许目录）
 * @param parent 父窗口指针
 */
ListPanel::ListPanel(const QString &title,
                     const QString &settingsKey,
                     bool allowFiles,
                     QWidget *parent)
    : QWidget(parent)
    , m_listWidget(new QListWidget(this))
    , m_settingsKey(settingsKey)
    , m_allowFiles(allowFiles)
{
    auto *titleLabel = new QLabel(title, this);
    auto *rootLayout = new QVBoxLayout(this);
    auto *buttonLayout = new QHBoxLayout();

    m_listWidget->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_listWidget->setAcceptDrops(true);
    m_listWidget->viewport()->setAcceptDrops(true);
    setAcceptDrops(true);
    installEventFilter(this);
    m_listWidget->installEventFilter(this);
    m_listWidget->viewport()->installEventFilter(this);

    if (m_allowFiles) {
        auto *addFileButton = new QPushButton(QStringLiteral("添加文件"), this);
        connect(addFileButton, &QPushButton::clicked, this, &ListPanel::addFiles);
        buttonLayout->addWidget(addFileButton);
    }

    auto *addDirectoryButton = new QPushButton(QStringLiteral("添加文件夹(可多选)"), this);
    auto *removeButton = new QPushButton(QStringLiteral("移除选中"), this);
    auto *clearButton = new QPushButton(QStringLiteral("清空"), this);

    connect(addDirectoryButton, &QPushButton::clicked, this, &ListPanel::addDirectory);
    connect(removeButton, &QPushButton::clicked, this, &ListPanel::removeSelected);
    connect(clearButton, &QPushButton::clicked, this, &ListPanel::clearAll);

    buttonLayout->addWidget(addDirectoryButton);
    buttonLayout->addWidget(removeButton);
    buttonLayout->addWidget(clearButton);

    rootLayout->addWidget(titleLabel);
    rootLayout->addWidget(m_listWidget, 1);
    rootLayout->addLayout(buttonLayout);
}

/**
 * @brief 获取当前列表中所有路径
 * @return 路径字符串列表
 */
QStringList ListPanel::paths() const
{
    QStringList result;
    for (int index = 0; index < m_listWidget->count(); ++index) {
        result.append(m_listWidget->item(index)->data(Qt::UserRole).toString());
    }
    return result;
}

/**
 * @brief 清空当前列表并设置新的路径列表
 * @param paths 要设置的路径列表
 */
void ListPanel::setPaths(const QStringList &paths)
{
    m_listWidget->clear();
    addPaths(paths);
}

/**
 * @brief 事件过滤器，处理拖放操作
 * @param watched 被监视的对象
 * @param event 事件对象
 * @return 如果事件被处理则返回 true，否则交给基类处理
 */
bool ListPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == this || watched == m_listWidget || watched == m_listWidget->viewport()) {
        if (event->type() == QEvent::DragEnter) {
            auto *dragEvent = static_cast<QDragEnterEvent *>(event);
            if (!extractAcceptedPaths(dragEvent->mimeData()).isEmpty()) {
                dragEvent->acceptProposedAction();
                return true;
            }
        }

        if (event->type() == QEvent::DragMove) {
            auto *dragEvent = static_cast<QDragMoveEvent *>(event);
            if (!extractAcceptedPaths(dragEvent->mimeData()).isEmpty()) {
                dragEvent->acceptProposedAction();
                return true;
            }
        }

        if (event->type() == QEvent::Drop) {
            auto *dropEvent = static_cast<QDropEvent *>(event);
            const QStringList acceptedPaths = extractAcceptedPaths(dropEvent->mimeData());
            if (!acceptedPaths.isEmpty()) {
                addPaths(acceptedPaths);
                rememberRecentPath(acceptedPaths.first());
                dropEvent->acceptProposedAction();
                return true;
            }
        }
    }

    return QWidget::eventFilter(watched, event);
}

/**
 * @brief 弹出文件选择对话框，将用户选择的文件添加到列表
 */
void ListPanel::addFiles()
{
    const QStringList selectedFiles = selectFiles(this,
                                                  QStringLiteral("选择源文件"),
                                                  recentDirectory());
    if (selectedFiles.isEmpty()) {
        return;
    }

    addPaths(selectedFiles);
    rememberRecentPath(selectedFiles.first());
}

/**
 * @brief 弹出目录选择对话框，将用户选择的目录添加到列表
 */
void ListPanel::addDirectory()
{
    const QStringList directoryPaths = selectDirectories(
        this,
        m_allowFiles ? QStringLiteral("选择源文件夹") : QStringLiteral("选择目标文件夹"),
        recentDirectory());

    if (directoryPaths.isEmpty()) {
        return;
    }

    addPaths(directoryPaths);
    rememberRecentPath(directoryPaths.first());
}

/**
 * @brief 移除列表中当前选中的项，并发出路径变更信号
 */
void ListPanel::removeSelected()
{
    if (m_listWidget->selectedItems().isEmpty()) {
        return;
    }

    qDeleteAll(m_listWidget->selectedItems());
    emit pathsChanged();
}

/**
 * @brief 清空列表中的所有项，并发出路径变更信号
 */
void ListPanel::clearAll()
{
    if (m_listWidget->count() == 0) {
        return;
    }

    m_listWidget->clear();
    emit pathsChanged();
}

/**
 * @brief 批量添加路径到列表，自动去重，若有新增则发出路径变更信号
 * @param paths 要添加的路径列表
 */
void ListPanel::addPaths(const QStringList &paths)
{
    bool changed = false;
    for (const QString &path : paths) {
        changed = addUniquePath(path) || changed;
    }

    if (changed) {
        emit pathsChanged();
    }
}

/**
 * @brief 添加单个路径到列表，如果路径已存在则跳过
 * @param path 要添加的路径
 * @return 成功添加返回 true，路径已存在返回 false
 */
bool ListPanel::addUniquePath(const QString &path)
{
    const QString normalizedPath = PathUtils::normalizePath(path);
    for (int index = 0; index < m_listWidget->count(); ++index) {
        if (m_listWidget->item(index)->data(Qt::UserRole).toString() == normalizedPath) {
            return false;
        }
    }

    auto *item = new QListWidgetItem(PathUtils::displayPath(normalizedPath), m_listWidget);
    item->setData(Qt::UserRole, normalizedPath);
    return true;
}

/**
 * @brief 判断给定的文件信息是否可被接受（存在且符合文件/目录类型要求）
 * @param fileInfo 文件信息对象
 * @return 可接受返回 true，否则返回 false
 */
bool ListPanel::isAcceptedPath(const QFileInfo &fileInfo) const
{
    if (!fileInfo.exists()) {
        return false;
    }

    if (m_allowFiles) {
        return fileInfo.isFile() || fileInfo.isDir();
    }

    return fileInfo.isDir();
}

/**
 * @brief 从 MIME 数据中提取可接受的本地文件/目录路径（已去重）
 * @param mimeData 拖放操作携带的 MIME 数据
 * @return 可接受的路径列表
 */
QStringList ListPanel::extractAcceptedPaths(const QMimeData *mimeData) const
{
    if (mimeData == nullptr || !mimeData->hasUrls()) {
        return QStringList();
    }

    QStringList acceptedPaths;
    for (const QUrl &url : mimeData->urls()) {
        if (!url.isLocalFile()) {
            continue;
        }

        const QFileInfo fileInfo(url.toLocalFile());
        if (isAcceptedPath(fileInfo)) {
            acceptedPaths.append(fileInfo.absoluteFilePath());
        }
    }

    acceptedPaths.removeDuplicates();
    return acceptedPaths;
}

/**
 * @brief 从 QSettings 中读取最近使用的目录路径
 * @return 最近目录路径，未记录时返回空字符串
 */
QString ListPanel::recentDirectory() const
{
    QSettings settings;
    const QString value = settings.value(settingsPathKey(m_settingsKey)).toString();
    return value;
}

/**
 * @brief 将指定路径的父目录保存到 QSettings 中作为最近使用目录
 * @param path 文件或目录路径
 */
void ListPanel::rememberRecentPath(const QString &path)
{
    const QFileInfo fileInfo(path);
    const QString directory = fileInfo.isDir() ? fileInfo.absoluteFilePath() : fileInfo.absolutePath();
    if (directory.isEmpty()) {
        return;
    }

    QSettings settings;
    settings.setValue(settingsPathKey(m_settingsKey), directory);
}