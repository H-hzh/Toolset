#ifndef PROGRESSDIALOG_H
#define PROGRESSDIALOG_H

#include <QDialog>

#include "../core/copyplan.h"

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QCloseEvent;

/**
 * @brief 文件复制进度对话框
 *
 * 显示文件复制任务的实时进度，包括当前状态、进度条和详细日志。
 * 支持暂停/继续和取消操作，任务完成后可导出日志并显示汇总信息。
 */
class ProgressDialog : public QDialog
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param parent 父窗口指针
     */
    explicit ProgressDialog(QWidget *parent = nullptr);

    /**
     * @brief 初始化对话框，重置进度条和日志，准备接收指定数量的任务
     * @param totalTasks 总任务数
     */
    void prepare(int totalTasks);

    /**
     * @brief 获取日志区域的全部文本内容
     * @return 日志文本字符串
     */
    QString logText() const;

signals:
    /**
     * @brief 用户点击暂停/继续按钮时触发
     * @param paused true 表示请求暂停，false 表示请求继续
     */
    void pauseToggled(bool paused);

    /** @brief 用户点击取消按钮时触发 */
    void cancelRequested();

public slots:
    /**
     * @brief 更新进度显示
     * @param completedTasks 已完成的任务数
     * @param totalTasks     总任务数
     * @param message        当前状态描述信息
     */
    void setProgress(int completedTasks, int totalTasks, const QString &message);

    /**
     * @brief 向日志区域追加一条消息
     * @param message 要追加的日志消息
     */
    void appendMessage(const QString &message);

    /**
     * @brief 更新暂停/继续按钮的显示状态
     * @param paused true 显示为"已暂停"状态，false 显示为"运行中"状态
     */
    void setPausedState(bool paused);

    /**
     * @brief 标记任务已完成，显示汇总信息并切换按钮状态
     * @param summary 复制任务的汇总数据
     */
    void markFinished(const CopySummary &summary);

protected:
    /**
     * @brief 窗口关闭事件处理，任务未完成时拦截关闭请求
     * @param event 关闭事件对象
     */
    void closeEvent(QCloseEvent *event) override;

private slots:
    /** @brief 将日志内容导出到文件 */
    void exportLog();

    /** @brief 切换暂停/继续状态并发射 pauseToggled 信号 */
    void togglePause();

    /** @brief 发射取消请求信号 */
    void requestCancel();

private:
    /**
     * @brief 根据汇总数据构建可读的汇总文本
     * @param summary 复制任务的汇总数据
     * @return 格式化后的汇总文本
     */
    QString buildSummaryText(const CopySummary &summary) const;

    QLabel *m_currentLabel;          /**< 当前任务状态标签 */
    QLabel *m_summaryLabel;          /**< 汇总信息标签（任务完成后显示） */
    QProgressBar *m_progressBar;     /**< 进度条 */
    QPlainTextEdit *m_logEdit;       /**< 日志文本编辑区 */
    QPushButton *m_pauseButton;      /**< 暂停/继续按钮 */
    QPushButton *m_cancelButton;     /**< 取消按钮 */
    QPushButton *m_exportButton;     /**< 导出日志按钮 */
    QPushButton *m_closeButton;      /**< 关闭按钮（任务完成后启用） */
    bool m_isFinished;               /**< 任务是否已完成 */
    bool m_isPaused;                 /**< 是否处于暂停状态 */
};

#endif // PROGRESSDIALOG_H
