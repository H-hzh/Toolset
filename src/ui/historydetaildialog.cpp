#include "historydetaildialog.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStandardPaths>
#include <QTextStream>
#include <QVBoxLayout>

/**
 * @brief 构造函数，初始化历史详情对话框的界面布局和信号连接
 * @param parent 父窗口指针
 */
HistoryDetailDialog::HistoryDetailDialog(QWidget *parent)
    : QDialog(parent)
    , m_titleLabel(new QLabel(this))
    , m_detailEdit(new QPlainTextEdit(this))
    , m_copyButton(new QPushButton(QStringLiteral("复制文本"), this))
    , m_exportButton(new QPushButton(QStringLiteral("导出文本"), this))
    , m_closeButton(new QPushButton(QStringLiteral("关闭"), this))
{
    setWindowTitle(QStringLiteral("任务详情"));
    resize(760, 520);

    m_titleLabel->setWordWrap(true);
    m_titleLabel->setStyleSheet(QStringLiteral("font-size: 16px; font-weight: 600;"));
    m_detailEdit->setReadOnly(true);

    connect(m_copyButton, &QPushButton::clicked, this, &HistoryDetailDialog::copyAllText);
    connect(m_exportButton, &QPushButton::clicked, this, &HistoryDetailDialog::exportText);
    connect(m_closeButton, &QPushButton::clicked, this, &QDialog::accept);

    auto *layout = new QVBoxLayout(this);
    auto *buttonLayout = new QHBoxLayout();
    layout->addWidget(m_titleLabel);
    layout->addWidget(m_detailEdit, 1);
    buttonLayout->addWidget(m_copyButton);
    buttonLayout->addWidget(m_exportButton);
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(m_closeButton);
    layout->addLayout(buttonLayout);
}

/**
 * @brief 设置对话框显示的标题和详情文本内容
 * @param title 对话框标题文本
 * @param detailText 详情正文文本，支持多行
 */
void HistoryDetailDialog::setEntryContent(const QString &title, const QString &detailText)
{
    m_titleLabel->setText(title);
    m_detailEdit->setPlainText(detailText);
}

/**
 * @brief 将标题和详情文本复制到系统剪贴板
 */
void HistoryDetailDialog::copyAllText()
{
    QApplication::clipboard()->setText(QStringLiteral("%1\n\n%2")
                                           .arg(m_titleLabel->text(), m_detailEdit->toPlainText()));
}

/**
 * @brief 将标题和详情文本导出为 UTF-8 编码的文本文件
 *
 * 弹出文件保存对话框让用户选择路径，默认保存到用户文档目录，
 * 文件名包含时间戳。导出完成后显示成功提示，失败时显示错误信息。
 */
void HistoryDetailDialog::exportText()
{
    const QString defaultDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString defaultFileName = QStringLiteral("toolset-history-%1.txt")
                                        .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    const QString filePath = QFileDialog::getSaveFileName(this,
                                                          QStringLiteral("导出任务详情"),
                                                          QDir(defaultDirectory).filePath(defaultFileName),
                                                          QStringLiteral("Text Files (*.txt);;All Files (*.*)"));
    if (filePath.isEmpty()) {
        return;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"), QStringLiteral("无法写入详情文件。"));
        return;
    }

    QTextStream stream(&file);
    stream.setCodec("UTF-8");
    stream << m_titleLabel->text() << "\n\n";
    stream << m_detailEdit->toPlainText();
    file.close();

    QMessageBox::information(this, QStringLiteral("导出完成"), QStringLiteral("详情已导出到：%1").arg(filePath));
}