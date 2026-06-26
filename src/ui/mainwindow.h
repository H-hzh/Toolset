#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>

#include <QStringList>

#include "../core/copyplan.h"

class QComboBox;
class QCloseEvent;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QStackedWidget;
class QThread;
class QWidget;

class CopyWorker;
class CurveAnalysisPage;
class HistoryDetailDialog;
class ListPanel;
class ProgressDialog;

/**
 * @brief 应用程序主窗口
 *
 * 承载所有工具页面的顶层窗口，左侧提供导航列表切换不同工具模块，
 * 包括文件分发、曲线分析等。同时管理复制任务的执行、进度展示和历史记录。
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数，初始化主窗口及所有子控件
     * @param parent 父窗口指针
     */
    explicit MainWindow(QWidget *parent = nullptr);

    /** @brief 析构函数，释放资源 */
    ~MainWindow() override;

protected:
    /**
     * @brief 窗口关闭事件处理
     * @param event 关闭事件对象
     *
     * 在窗口关闭前保存界面状态，确保下次启动时恢复用户配置。
     */
    void closeEvent(QCloseEvent *event) override;

private slots:
    /**
     * @brief 启动文件复制任务
     *
     * 校验源/目标路径后，创建 CopyWorker 并在后台线程中执行复制操作。
     */
    void startCopy();

    /**
     * @brief 接收复制进度更新并刷新界面
     * @param completedTasks 已完成的任务数量
     * @param totalTasks     总任务数量
     * @param message        当前进度描述信息
     */
    void onCopyProgress(int completedTasks, int totalTasks, const QString &message);

    /**
     * @brief 复制任务完成后的处理
     * @param summary 本次复制的汇总信息
     *
     * 更新状态栏、将结果写入历史记录列表，并清理后台线程资源。
     */
    void handleCopyFinished(const CopySummary &summary);

    /**
     * @brief 切换左侧导航对应的功能页面
     * @param index 目标页面在 QStackedWidget 中的索引
     */
    void switchToolPage(int index);

    /**
     * @brief 在详情对话框中展示当前选中的历史记录
     */
    void showSelectedHistoryEntry();

    /**
     * @brief 将选中的历史记录配置应用到当前界面
     */
    void applySelectedHistoryConfig();

    /**
     * @brief 清空所有历史记录并刷新列表
     */
    void clearHistory();

    /**
     * @brief 响应后台工作线程暂停/恢复状态变化
     * @param paused true 表示已暂停，false 表示已恢复
     */
    void onWorkerPausedStateChanged(bool paused);

private:
    /**
     * @brief 创建文件分发工具页面
     * @param parent 父容器控件
     * @return 文件分发页面指针
     */
    QWidget *createDispatcherPage(QWidget *parent);

    /**
     * @brief 创建曲线分析工具页面
     * @param parent 父容器控件
     * @return 曲线分析页面指针
     */
    QWidget *createCurveAnalysisPage(QWidget *parent);

    /**
     * @brief 创建占位页面（用于尚未实现的工具模块）
     * @param parent 父容器控件
     * @return 占位页面指针
     */
    QWidget *createPlaceholderPage(QWidget *parent) const;

    /**
     * @brief 将一次复制结果追加到历史记录列表
     * @param summary 本次复制的汇总信息
     */
    void appendHistoryEntry(const CopySummary &summary);

    /**
     * @brief 获取当前界面所选的冲突处理策略
     * @return 当前冲突策略枚举值
     */
    ConflictStrategy currentConflictStrategy() const;

    /**
     * @brief 从持久化存储加载并刷新历史记录列表
     */
    void refreshHistoryList();

    /**
     * @brief 从持久化存储恢复上次的界面状态（窗口位置、选中项等）
     */
    void restoreUiState();

    /**
     * @brief 将当前界面状态保存到持久化存储
     */
    void saveUiState() const;

    /**
     * @brief 初始化主窗口的整体布局和子控件
     */
    void setupUi();

    /**
     * @brief 将复制汇总信息格式化为可读文本
     * @param summary 复制汇总信息
     * @return 格式化后的摘要字符串
     */
    QString summaryText(const CopySummary &summary) const;

    QListWidget *m_navigationList;          ///< 左侧导航列表控件
    QListWidget *m_historyList;             ///< 历史记录列表控件
    QStackedWidget *m_toolStack;            ///< 工具页面堆栈容器
    ListPanel *m_sourcePanel;               ///< 源路径选择面板
    ListPanel *m_targetPanel;               ///< 目标路径选择面板
    QComboBox *m_conflictStrategyBox;       ///< 冲突策略下拉选择框
    QPushButton *m_startButton;             ///< 启动复制按钮
    QPushButton *m_viewHistoryButton;       ///< 查看历史详情按钮
    QPushButton *m_applyHistoryButton;      ///< 应用历史配置按钮
    QPushButton *m_clearHistoryButton;      ///< 清空历史记录按钮
    QLabel *m_statusLabel;                  ///< 状态栏文本标签
    QLabel *m_summaryLabel;                 ///< 复制结果摘要标签
    QThread *m_activeThread;                ///< 当前活跃的后台工作线程
    CopyWorker *m_activeWorker;             ///< 当前活跃的复制工作对象
    ProgressDialog *m_progressDialog;       ///< 复制进度对话框
    HistoryDetailDialog *m_historyDetailDialog; ///< 历史记录详情对话框
    CurveAnalysisPage *m_curveAnalysisPage; ///< 曲线分析工具页面
    QStringList m_taskHistory;              ///< 持久化的历史记录列表
    bool m_restoringState = false;          ///< 标记是否正在恢复界面状态，防止触发保存
};

#endif // MAINWINDOW_H