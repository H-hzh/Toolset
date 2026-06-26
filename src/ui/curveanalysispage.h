#ifndef CURVEANALYSISPAGE_H
#define CURVEANALYSISPAGE_H

#include <QWidget>
#include <QVector>

#include "../core/curvemodel.h"
#include "../core/aiprofilemanager.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class ListPanel;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTextBrowser;
class QTableWidget;
class QVBoxLayout;
class VideoCurveController;
class CurveDisplayWidget;

/**
 * @brief HSV 曲线过滤条件的单行 UI 结构体
 *
 * 用于在界面中表示一组 HSV 色彩范围过滤条件，
 * 包含标签编辑框、色相/饱和度/明度的阈值调节控件及删除按钮。
 */
struct HsvCurveRow
{
    QLineEdit *labelEdit = nullptr;      /**< 曲线标签编辑框 */
    QSpinBox *hueMinSpin = nullptr;      /**< 色相最小值调节框 */
    QSpinBox *hueMaxSpin = nullptr;      /**< 色相最大值调节框 */
    QSpinBox *satMinSpin = nullptr;      /**< 饱和度最小值调节框 */
    QSpinBox *valMinSpin = nullptr;      /**< 明度最小值调节框 */
    QPushButton *deleteButton = nullptr; /**< 删除该行的按钮 */
    QWidget *container = nullptr;        /**< 该行所有控件的容器 Widget */
};

/**
 * @brief 曲线分析页面
 *
 * 提供视频曲线提取与分析的完整操作界面，包括：
 * - 视频文件输入与 HSV 过滤条件配置
 * - 采样间隔、背景抑制、二值化等分析参数设置
 * - AI 辅助提取配置（端点、API Key、模型等）
 * - 分析结果的曲线展示与对比
 * - 日志输出与 CSV 导出
 */
class CurveAnalysisPage : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param parent 父 Widget
     */
    explicit CurveAnalysisPage(QWidget *parent = nullptr);

    /** @brief 析构函数 */
    ~CurveAnalysisPage() override;

private slots:
    /** @brief 点击"开始分析"按钮时触发，启动视频曲线分析流程 */
    void onStartAnalysis();

    /** @brief 点击"取消分析"按钮时触发，中止正在进行的分析任务 */
    void onCancelAnalysis();

    /**
     * @brief 分析进度更新时触发
     * @param currentVideo 当前已完成的视频序号
     * @param totalVideos  视频总数
     * @param message      当前进度描述信息
     */
    void onAnalysisProgress(int currentVideo, int totalVideos, const QString &message);

    /**
     * @brief 单个视频分析完成时触发
     * @param result 该视频的分析结果
     */
    void onVideoFinished(const AnalysisResult &result);

    /** @brief 所有视频分析完成时触发，汇总并展示最终结果 */
    void onAllFinished();

    /**
     * @brief 分析过程中发生错误时触发
     * @param errorMessage 错误描述信息
     */
    void onAnalysisError(const QString &errorMessage);

    /**
     * @brief 自动检测到 HSV 曲线范围时触发
     * @param ranges        检测到的 HSV 范围列表
     * @param sampleInterval 对应的采样间隔
     */
    void onCurvesDetected(const QList<CurveHSVRange> &ranges, int sampleInterval);

    /** @brief 点击"导出 CSV"按钮时触发，将分析结果导出为 CSV 文件 */
    void onExportCsv();

    /**
     * @brief AI 配置方案下拉框选项变更时触发
     * @param index 新选中的方案索引
     */
    void onAiProfileChanged(int index);

    /** @brief 点击"保存 AI 配置"按钮时触发，保存当前 AI 配置方案 */
    void onSaveAiProfile();

    /** @brief 点击"删除 AI 配置"按钮时触发，删除当前选中的 AI 配置方案 */
    void onDeleteAiProfile();

private:
    /** @brief 初始化界面布局和所有控件 */
    void setupUi();

    /** @brief 刷新 AI 配置方案下拉框，从 AIProfileManager 重新加载方案列表 */
    void refreshAiProfileCombo();

    /** @brief 更新结果对比表格，汇总所有视频的分析结果 */
    void updateComparisonTable();

    /**
     * @brief 构建分析结果对比的 HTML 内容
     * @return 用于在 QTextBrowser 中展示的 HTML 字符串
     */
    QString buildComparisonHtml() const;

    /**
     * @brief 根据当前界面配置构建分析参数
     * @return 包含所有分析参数的 AnalysisConfig 结构体
     */
    AnalysisConfig buildConfig() const;

    /**
     * @brief 在曲线列表中添加一行 HSV 过滤条件
     * @param label 标签文本，默认为空
     * @param hMin  色相最小值，默认 100
     * @param hMax  色相最大值，默认 130
     * @param sMin  饱和度最小值，默认 40
     * @param vMin  明度最小值，默认 40
     * @return 新创建的 HsvCurveRow 结构体
     */
    HsvCurveRow addCurveRow(const QString &label = QString(), int hMin = 100, int hMax = 130, int sMin = 40, int vMin = 40);

    /**
     * @brief 移除指定索引的曲线行
     * @param index 要移除的曲线行索引
     */
    void removeCurveRow(int index);

    // ---- 输入区域 ----
    ListPanel *m_videoInputPanel;            /**< 视频文件输入面板 */
    QCheckBox *m_autoDetectHsvCheck;         /**< 是否自动检测 HSV 范围 */
    QCheckBox *m_autoDetectIntervalCheck;    /**< 是否自动检测采样间隔 */
    QSpinBox *m_sampleIntervalSpin;          /**< 手动设置的采样间隔（帧） */
    QCheckBox *m_enableBgSuppressionCheck;   /**< 是否启用背景抑制 */
    QCheckBox *m_enableBinarizationCheck;    /**< 是否启用二值化处理 */
    QList<HsvCurveRow> m_curveRows;          /**< 当前所有 HSV 曲线过滤行 */
    QVBoxLayout *m_curveListLayout;          /**< 曲线行列表的垂直布局 */
    QPushButton *m_addCurveButton;           /**< 添加新曲线行的按钮 */
    QCheckBox *m_autoDetectAxesCheck;        /**< 是否自动检测坐标轴范围 */
    QDoubleSpinBox *m_xMinSpin;              /**< X 轴最小值输入框 */
    QDoubleSpinBox *m_xMaxSpin;              /**< X 轴最大值输入框 */
    QDoubleSpinBox *m_yMinSpin;              /**< Y 轴最小值输入框 */
    QDoubleSpinBox *m_yMaxSpin;              /**< Y 轴最大值输入框 */
    QSpinBox *m_smoothingWindowSpin;         /**< 平滑窗口大小（帧数） */
    QDoubleSpinBox *m_peakThresholdSpin;     /**< 峰值检测阈值 */

    // ---- AI 配置区域 ----
    QCheckBox *m_useAiCheck;                 /**< 是否启用 AI 辅助提取 */
    QComboBox *m_aiProfileCombo;             /**< AI 配置方案下拉选择框 */
    QPushButton *m_aiSaveButton;             /**< 保存当前 AI 配置方案的按钮 */
    QPushButton *m_aiDeleteButton;           /**< 删除当前 AI 配置方案的按钮 */
    QLineEdit *m_aiEndpointEdit;             /**< AI 服务端点地址输入框 */
    QLineEdit *m_aiApiKeyEdit;               /**< AI API Key 输入框 */
    QLineEdit *m_aiModelEdit;                /**< AI 模型名称输入框 */
    QSpinBox *m_aiMaxFramesSpin;             /**< AI 分析最大帧数 */
    QSpinBox *m_aiVideoFpsSpin;              /**< AI 分析时的视频采样帧率 */
    AIProfileManager m_aiProfileManager;     /**< AI 配置方案管理器 */

    // ---- 操作按钮 ----
    QPushButton *m_startButton;              /**< 开始分析按钮 */
    QPushButton *m_cancelButton;             /**< 取消分析按钮 */
    QPushButton *m_exportCsvButton;          /**< 导出 CSV 结果按钮 */

    // ---- 状态显示 ----
    QLabel *m_statusLabel;                   /**< 当前分析状态文本标签 */
    QProgressBar *m_progressBar;             /**< 分析进度条 */

    // ---- 结果展示 ----
    CurveDisplayWidget *m_curveDisplay;      /**< 曲线可视化展示控件 */
    QTextBrowser *m_comparisonText;          /**< 结果对比文本浏览器 */
    QTextBrowser *m_logText;                 /**< 分析日志输出文本浏览器 */

    // ---- 后端逻辑 ----
    VideoCurveController *m_controller;      /**< 视频曲线分析控制器 */
    QVector<AnalysisResult> m_results;       /**< 所有视频的分析结果集合 */
};

#endif // CURVEANALYSISPAGE_H
