#ifndef HISTORYDETAILDIALOG_H
#define HISTORYDETAILDIALOG_H

#include <QDialog>

class QLabel;
class QPlainTextEdit;
class QPushButton;

/**
 * @brief 历史记录详情对话框
 *
 * 用于展示单条历史记录的详细内容，支持复制全部文本和导出为文件操作。
 */
class HistoryDetailDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param parent 父窗口指针
     */
    explicit HistoryDetailDialog(QWidget *parent = nullptr);

    /**
     * @brief 设置对话框显示的条目内容
     * @param title     对话框标题文本
     * @param detailText 详情正文内容
     */
    void setEntryContent(const QString &title, const QString &detailText);

private slots:
    /** @brief 将详情文本复制到系统剪贴板 */
    void copyAllText();

    /** @brief 将详情文本导出为本地文件 */
    void exportText();

private:
    QLabel *m_titleLabel;          ///< 标题标签
    QPlainTextEdit *m_detailEdit;  ///< 详情文本编辑区（只读）
    QPushButton *m_copyButton;     ///< "复制全部"按钮
    QPushButton *m_exportButton;   ///< "导出"按钮
    QPushButton *m_closeButton;    ///< "关闭"按钮
};

#endif // HISTORYDETAILDIALOG_H