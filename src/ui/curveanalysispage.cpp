#include "curveanalysispage.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTextStream>
#include <QTimer>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>

#include "../core/videocurvecontroller.h"
#include "curvedisplaywidget.h"
#include "listpanel.h"

/**
 * @brief 构造函数，初始化视频曲线分析页面
 * @param parent 父窗口指针
 */
CurveAnalysisPage::CurveAnalysisPage(QWidget *parent)
    : QWidget(parent), m_videoInputPanel(nullptr), m_autoDetectHsvCheck(nullptr), m_autoDetectIntervalCheck(nullptr), m_sampleIntervalSpin(nullptr), m_enableBgSuppressionCheck(nullptr), m_curveListLayout(nullptr), m_addCurveButton(nullptr), m_autoDetectAxesCheck(nullptr), m_xMinSpin(nullptr), m_xMaxSpin(nullptr), m_yMinSpin(nullptr), m_yMaxSpin(nullptr), m_smoothingWindowSpin(nullptr), m_peakThresholdSpin(nullptr), m_useAiCheck(nullptr), m_aiEndpointEdit(nullptr), m_aiApiKeyEdit(nullptr), m_aiModelEdit(nullptr), m_aiMaxFramesSpin(nullptr), m_startButton(nullptr), m_cancelButton(nullptr), m_exportCsvButton(nullptr), m_statusLabel(nullptr), m_progressBar(nullptr), m_curveDisplay(nullptr), m_comparisonText(nullptr), m_controller(new VideoCurveController(this))
{
    setupUi();

    connect(m_controller, &VideoCurveController::analysisStarted, this, [this]()
            {
        m_startButton->setEnabled(false);
        m_cancelButton->setEnabled(true);
        m_exportCsvButton->setEnabled(false);
        m_statusLabel->setText(QStringLiteral("状态：分析中..."));
        m_progressBar->setValue(0);
        m_progressBar->setVisible(true);
        m_results.clear();
        m_curveDisplay->clearAll();
        m_comparisonText->clear();
        m_logText->clear(); });
    connect(m_controller, &VideoCurveController::progressChanged,
            this, &CurveAnalysisPage::onAnalysisProgress);
    connect(m_controller, &VideoCurveController::videoFinished,
            this, &CurveAnalysisPage::onVideoFinished);
    connect(m_controller, &VideoCurveController::allFinished,
            this, &CurveAnalysisPage::onAllFinished);
    connect(m_controller, &VideoCurveController::analysisError,
            this, &CurveAnalysisPage::onAnalysisError);
    connect(m_controller, &VideoCurveController::curvesDetected,
            this, &CurveAnalysisPage::onCurvesDetected);
    connect(m_controller, &VideoCurveController::logMessage, this, [this](const QString &msg)
            { m_logText->append(msg); });

    // Load AI profiles
    m_aiProfileManager.load(AIProfileManager::defaultFilePath());
    refreshAiProfileCombo();
}

/**
 * @brief 析构函数
 */
CurveAnalysisPage::~CurveAnalysisPage()
{
}

/**
 * @brief 初始化用户界面布局和控件
 */
void CurveAnalysisPage::setupUi()
{
    // 整体布局：左侧固定宽度参数面板（文件选择、采样间隔、HSV曲线颜色、坐标轴、分析参数、AI设置）
    //          右侧弹性区域（顶部操作栏 + 中部图表 + 底部结果/日志选项卡）
    auto *rootLayout = new QVBoxLayout(this);

    // Header
    auto *headerLayout = new QHBoxLayout();
    auto *titleLabel = new QLabel(QStringLiteral("视频曲线分析"), this);
    titleLabel->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 600;"));
    auto *hintLabel = new QLabel(QStringLiteral("支持视频和图片文件，可多选同时分析。"), this);
    hintLabel->setStyleSheet(QStringLiteral("color: #666666;"));
    headerLayout->addWidget(titleLabel);
    headerLayout->addWidget(hintLabel);
    headerLayout->addStretch(1);
    rootLayout->addLayout(headerLayout);

    // Main content: left params + right chart
    auto *mainLayout = new QHBoxLayout();

    // Left panel: parameters
    auto *paramCard = new QFrame(this);
    paramCard->setFrameShape(QFrame::StyledPanel);
    paramCard->setFixedWidth(280);
    auto *paramLayout = new QVBoxLayout(paramCard);

    // Video input
    m_videoInputPanel = new ListPanel(QStringLiteral("文件（视频/图片，可多选）"), QStringLiteral("curveVideo"), true, paramCard);

    // Sampling interval
    m_autoDetectIntervalCheck = new QCheckBox(QStringLiteral("自动识别采样间隔"), paramCard);
    m_autoDetectIntervalCheck->setChecked(true);
    auto *sampleLayout = new QHBoxLayout();
    sampleLayout->addWidget(m_autoDetectIntervalCheck);
    sampleLayout->addWidget(new QLabel(QStringLiteral("间隔(帧)"), paramCard));
    m_sampleIntervalSpin = new QSpinBox(paramCard);
    m_sampleIntervalSpin->setRange(1, 100);
    m_sampleIntervalSpin->setValue(1);
    m_sampleIntervalSpin->setEnabled(false);
    sampleLayout->addWidget(m_sampleIntervalSpin);

    connect(m_autoDetectIntervalCheck, &QCheckBox::toggled, this, [this](bool checked)
            { m_sampleIntervalSpin->setEnabled(!checked); });

    // HSV color range — dynamic multi-curve list
    auto *hsvGroup = new QGroupBox(QStringLiteral("曲线颜色范围 (HSV)"), paramCard);
    auto *hsvMainLayout = new QVBoxLayout(hsvGroup);
    m_autoDetectHsvCheck = new QCheckBox(QStringLiteral("自动识别曲线颜色"), hsvGroup);
    m_autoDetectHsvCheck->setChecked(true);
    hsvMainLayout->addWidget(m_autoDetectHsvCheck);

    m_curveListLayout = new QVBoxLayout();
    hsvMainLayout->addLayout(m_curveListLayout);

    m_addCurveButton = new QPushButton(QStringLiteral("+ 添加曲线"), hsvGroup);
    m_addCurveButton->setEnabled(false);
    hsvMainLayout->addWidget(m_addCurveButton);

    connect(m_autoDetectHsvCheck, &QCheckBox::toggled, this, [this](bool checked)
            {
        for (const auto &row : m_curveRows) {
            row.labelEdit->setEnabled(!checked);
            row.hueMinSpin->setEnabled(!checked);
            row.hueMaxSpin->setEnabled(!checked);
            row.satMinSpin->setEnabled(!checked);
            row.valMinSpin->setEnabled(!checked);
        }
        m_addCurveButton->setEnabled(!checked); });

    connect(m_addCurveButton, &QPushButton::clicked, this, [this]()
            {
        int idx = m_curveRows.size() + 1;
        addCurveRow(QStringLiteral("曲线%1").arg(idx)); });

    // Defer initial curve row creation to avoid nested WM_CREATE during setup
    QTimer::singleShot(0, this, [this]()
                       { addCurveRow(QStringLiteral("曲线1")); });

    // Axis range
    auto *axisGroup = new QGroupBox(QStringLiteral("坐标轴范围"), paramCard);
    auto *axisLayout = new QGridLayout(axisGroup);
    m_autoDetectAxesCheck = new QCheckBox(QStringLiteral("自动检测坐标轴"), axisGroup);
    m_autoDetectAxesCheck->setChecked(true);
    axisLayout->addWidget(m_autoDetectAxesCheck, 0, 0, 1, 4);
    axisLayout->addWidget(new QLabel(QStringLiteral("X 范围")), 1, 0);
    m_xMinSpin = new QDoubleSpinBox(axisGroup);
    m_xMinSpin->setRange(-1e9, 1e9);
    m_xMinSpin->setValue(0);
    m_xMinSpin->setEnabled(false);
    axisLayout->addWidget(m_xMinSpin, 1, 1);
    m_xMaxSpin = new QDoubleSpinBox(axisGroup);
    m_xMaxSpin->setRange(-1e9, 1e9);
    m_xMaxSpin->setValue(100);
    m_xMaxSpin->setEnabled(false);
    axisLayout->addWidget(m_xMaxSpin, 1, 2);
    axisLayout->addWidget(new QLabel(QStringLiteral("Y 范围")), 2, 0);
    m_yMinSpin = new QDoubleSpinBox(axisGroup);
    m_yMinSpin->setRange(-1e9, 1e9);
    m_yMinSpin->setValue(0);
    m_yMinSpin->setEnabled(false);
    axisLayout->addWidget(m_yMinSpin, 2, 1);
    m_yMaxSpin = new QDoubleSpinBox(axisGroup);
    m_yMaxSpin->setRange(-1e9, 1e9);
    m_yMaxSpin->setValue(100);
    m_yMaxSpin->setEnabled(false);
    axisLayout->addWidget(m_yMaxSpin, 2, 2);

    connect(m_autoDetectAxesCheck, &QCheckBox::toggled, this, [this](bool checked)
            {
        m_xMinSpin->setEnabled(!checked);
        m_xMaxSpin->setEnabled(!checked);
        m_yMinSpin->setEnabled(!checked);
        m_yMaxSpin->setEnabled(!checked); });

    // Analysis params
    auto *analysisGroup = new QGroupBox(QStringLiteral("分析参数"), paramCard);
    auto *analysisLayout = new QGridLayout(analysisGroup);
    analysisLayout->addWidget(new QLabel(QStringLiteral("平滑窗口")), 0, 0);
    m_smoothingWindowSpin = new QSpinBox(analysisGroup);
    m_smoothingWindowSpin->setRange(1, 100);
    m_smoothingWindowSpin->setValue(5);
    analysisLayout->addWidget(m_smoothingWindowSpin, 0, 1);
    analysisLayout->addWidget(new QLabel(QStringLiteral("峰谷阈值")), 1, 0);
    m_peakThresholdSpin = new QDoubleSpinBox(analysisGroup);
    m_peakThresholdSpin->setRange(0.001, 1.0);
    m_peakThresholdSpin->setDecimals(3);
    m_peakThresholdSpin->setValue(0.05);
    m_peakThresholdSpin->setSingleStep(0.01);
    analysisLayout->addWidget(m_peakThresholdSpin, 1, 1);

    // Background suppression toggle
    m_enableBgSuppressionCheck = new QCheckBox(QStringLiteral("启用背景抑制"), analysisGroup);
    m_enableBgSuppressionCheck->setChecked(true);
    analysisLayout->addWidget(m_enableBgSuppressionCheck, 2, 0, 1, 2);

    // Binarization extraction toggle
    m_enableBinarizationCheck = new QCheckBox(QStringLiteral("二值化提取（深色曲线/浅色背景）"), analysisGroup);
    m_enableBinarizationCheck->setChecked(false);
    analysisLayout->addWidget(m_enableBinarizationCheck, 3, 0, 1, 2);

    // AI extraction settings
    auto *aiGroup = new QGroupBox(QStringLiteral("AI 辅助分析"), paramCard);
    auto *aiLayout = new QGridLayout(aiGroup);
    m_useAiCheck = new QCheckBox(QStringLiteral("启用AI识别"), aiGroup);
    m_useAiCheck->setChecked(false);
    aiLayout->addWidget(m_useAiCheck, 0, 0, 1, 4);

    // Profile selector row
    aiLayout->addWidget(new QLabel(QStringLiteral("配置")), 1, 0);
    m_aiProfileCombo = new QComboBox(aiGroup);
    m_aiProfileCombo->setEnabled(false);
    aiLayout->addWidget(m_aiProfileCombo, 1, 1, 1, 2);
    m_aiSaveButton = new QPushButton(QStringLiteral("保存"), aiGroup);
    m_aiSaveButton->setEnabled(false);
    m_aiSaveButton->setMaximumWidth(50);
    aiLayout->addWidget(m_aiSaveButton, 1, 3);
    m_aiDeleteButton = new QPushButton(QStringLiteral("删除"), aiGroup);
    m_aiDeleteButton->setEnabled(false);
    m_aiDeleteButton->setMaximumWidth(50);
    aiLayout->addWidget(m_aiDeleteButton, 2, 3);

    aiLayout->addWidget(new QLabel(QStringLiteral("API 地址")), 2, 0);
    m_aiEndpointEdit = new QLineEdit(aiGroup);
    m_aiEndpointEdit->setPlaceholderText(QStringLiteral("https://api.xiaomimimo.com/v1/chat/completions"));
    m_aiEndpointEdit->setEnabled(false);
    aiLayout->addWidget(m_aiEndpointEdit, 2, 1, 1, 2);
    aiLayout->addWidget(new QLabel(QStringLiteral("API Key")), 3, 0);
    m_aiApiKeyEdit = new QLineEdit(aiGroup);
    m_aiApiKeyEdit->setEchoMode(QLineEdit::Password);
    m_aiApiKeyEdit->setPlaceholderText(QStringLiteral("sk-..."));
    m_aiApiKeyEdit->setEnabled(false);
    aiLayout->addWidget(m_aiApiKeyEdit, 3, 1, 1, 2);
    aiLayout->addWidget(new QLabel(QStringLiteral("模型名称")), 4, 0);
    m_aiModelEdit = new QLineEdit(aiGroup);
    m_aiModelEdit->setPlaceholderText(QStringLiteral("mimo-v2.5"));
    m_aiModelEdit->setEnabled(false);
    aiLayout->addWidget(m_aiModelEdit, 4, 1, 1, 2);
    aiLayout->addWidget(new QLabel(QStringLiteral("最大帧数")), 5, 0);
    m_aiMaxFramesSpin = new QSpinBox(aiGroup);
    m_aiMaxFramesSpin->setRange(1, 20);
    m_aiMaxFramesSpin->setValue(5);
    m_aiMaxFramesSpin->setEnabled(false);
    aiLayout->addWidget(m_aiMaxFramesSpin, 5, 1);
    aiLayout->addWidget(new QLabel(QStringLiteral("采样FPS")), 5, 2);
    m_aiVideoFpsSpin = new QSpinBox(aiGroup);
    m_aiVideoFpsSpin->setRange(1, 10);
    m_aiVideoFpsSpin->setValue(2);
    m_aiVideoFpsSpin->setEnabled(false);
    aiLayout->addWidget(m_aiVideoFpsSpin, 5, 3);

    connect(m_useAiCheck, &QCheckBox::toggled, this, [this](bool checked)
            {
        m_aiProfileCombo->setEnabled(checked);
        m_aiSaveButton->setEnabled(checked);
        m_aiDeleteButton->setEnabled(checked && m_aiProfileCombo->currentIndex() >= 0
                                     && m_aiProfileCombo->currentIndex() < m_aiProfileManager.count());
        m_aiEndpointEdit->setEnabled(checked);
        m_aiApiKeyEdit->setEnabled(checked);
        m_aiModelEdit->setEnabled(checked);
        m_aiMaxFramesSpin->setEnabled(checked);
        m_aiVideoFpsSpin->setEnabled(checked);
        // Disable OpenCV params when AI is enabled
        m_autoDetectHsvCheck->setEnabled(!checked);
        m_autoDetectIntervalCheck->setEnabled(!checked);
        if (!checked) {
            bool hsvEnabled = !m_autoDetectHsvCheck->isChecked();
            for (const auto &row : m_curveRows) {
                row.labelEdit->setEnabled(hsvEnabled);
                row.hueMinSpin->setEnabled(hsvEnabled);
                row.hueMaxSpin->setEnabled(hsvEnabled);
                row.satMinSpin->setEnabled(hsvEnabled);
                row.valMinSpin->setEnabled(hsvEnabled);
            }
            m_addCurveButton->setEnabled(hsvEnabled);
            m_sampleIntervalSpin->setEnabled(!m_autoDetectIntervalCheck->isChecked());
        } else {
            for (const auto &row : m_curveRows) {
                row.labelEdit->setEnabled(false);
                row.hueMinSpin->setEnabled(false);
                row.hueMaxSpin->setEnabled(false);
                row.satMinSpin->setEnabled(false);
                row.valMinSpin->setEnabled(false);
            }
            m_addCurveButton->setEnabled(false);
            m_sampleIntervalSpin->setEnabled(false);
        } });

    connect(m_aiProfileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &CurveAnalysisPage::onAiProfileChanged);
    connect(m_aiSaveButton, &QPushButton::clicked, this, &CurveAnalysisPage::onSaveAiProfile);
    connect(m_aiDeleteButton, &QPushButton::clicked, this, &CurveAnalysisPage::onDeleteAiProfile);

    // Add all to param layout
    paramLayout->addWidget(m_videoInputPanel, 1);
    paramLayout->addLayout(sampleLayout);
    paramLayout->addWidget(hsvGroup);
    paramLayout->addWidget(axisGroup);
    paramLayout->addWidget(analysisGroup);
    paramLayout->addWidget(aiGroup);

    // 右侧区域：操作栏（状态、进度条、开始/取消/导出按钮）+ 垂直分割器（图表占3/4，结果+日志占1/4）
    auto *rightPanel = new QVBoxLayout();

    // Action bar (top of right side)
    auto *actionLayout = new QHBoxLayout();
    m_startButton = new QPushButton(QStringLiteral("开始分析"), this);
    m_cancelButton = new QPushButton(QStringLiteral("取消"), this);
    m_cancelButton->setEnabled(false);
    m_exportCsvButton = new QPushButton(QStringLiteral("导出CSV"), this);
    m_exportCsvButton->setEnabled(false);
    m_statusLabel = new QLabel(QStringLiteral("状态：空闲"), this);
    m_progressBar = new QProgressBar(this);
    m_progressBar->setVisible(false);
    m_progressBar->setRange(0, 100);

    actionLayout->addWidget(m_statusLabel);
    actionLayout->addStretch(1);
    actionLayout->addWidget(m_progressBar);
    actionLayout->addWidget(m_startButton);
    actionLayout->addWidget(m_cancelButton);
    actionLayout->addWidget(m_exportCsvButton);
    rightPanel->addLayout(actionLayout);

    // Vertical splitter: chart (top) + results/log (bottom)
    auto *rightSplitter = new QSplitter(Qt::Vertical, this);

    // Chart display (top)
    m_curveDisplay = new CurveDisplayWidget(this);
    rightSplitter->addWidget(m_curveDisplay);

    // Bottom: tab widget for results + log
    auto *bottomTabs = new QTabWidget(this);

    m_comparisonText = new QTextBrowser(this);
    bottomTabs->addTab(m_comparisonText, QStringLiteral("分析结果"));

    m_logText = new QTextBrowser(this);
    m_logText->setFontFamily(QStringLiteral("Consolas"));
    bottomTabs->addTab(m_logText, QStringLiteral("运行日志"));

    rightSplitter->addWidget(bottomTabs);
    rightSplitter->setStretchFactor(0, 3); // chart gets 3/4
    rightSplitter->setStretchFactor(1, 1); // tabs get 1/4

    rightPanel->addWidget(rightSplitter, 1);

    mainLayout->addWidget(paramCard);
    mainLayout->addLayout(rightPanel, 1);
    rootLayout->addLayout(mainLayout, 1);

    connect(m_startButton, &QPushButton::clicked, this, &CurveAnalysisPage::onStartAnalysis);
    connect(m_cancelButton, &QPushButton::clicked, this, &CurveAnalysisPage::onCancelAnalysis);
    connect(m_exportCsvButton, &QPushButton::clicked, this, &CurveAnalysisPage::onExportCsv);
}

/**
 * @brief 开始分析按钮点击槽函数，构建配置参数并启动后台分析任务
 */
void CurveAnalysisPage::onStartAnalysis()
{
    if (m_controller->isRunning())
    {
        QMessageBox::information(this, QStringLiteral("任务进行中"), QStringLiteral("请等待当前分析任务结束。"));
        return;
    }

    const QStringList paths = m_videoInputPanel->paths();
    if (paths.isEmpty())
    {
        QMessageBox::warning(this, QStringLiteral("无法执行"), QStringLiteral("请先选择至少一个文件。"));
        return;
    }

    AnalysisConfig config = buildConfig();
    config.videoPaths = paths;

    m_results.clear();
    m_curveDisplay->clearAll();
    m_comparisonText->clear();

    m_controller->startAnalysis(config);
}

/**
 * @brief 取消分析按钮点击槽函数，取消当前分析任务
 */
void CurveAnalysisPage::onCancelAnalysis()
{
    m_controller->cancelAnalysis();
}

/**
 * @brief 分析进度回调槽函数，更新进度条和状态文本
 * @param currentVideo 当前正在处理的视频索引
 * @param totalVideos 视频总数
 * @param message 进度描述消息
 */
void CurveAnalysisPage::onAnalysisProgress(int currentVideo, int totalVideos, const QString &message)
{
    if (totalVideos > 0)
    {
        m_progressBar->setValue(currentVideo * 100 / totalVideos);
    }
    m_statusLabel->setText(QStringLiteral("状态：%1").arg(message));
}

/**
 * @brief 单个视频分析完成槽函数，将曲线数据添加到图表并绘制趋势线和峰谷标记
 * @param result 视频分析结果，包含曲线数据点、趋势和周期性信息
 */
void CurveAnalysisPage::onVideoFinished(const AnalysisResult &result)
{
    m_results.append(result);

    if (result.success)
    {
        QString videoName = result.videoPath.section(QLatin1Char('/'), -1);

        if (!result.multiCurvePoints.isEmpty())
        {
            // Multi-curve: add each curve independently
            for (int i = 0; i < result.multiCurvePoints.size(); ++i)
            {
                const QList<CurvePoint> &points = result.multiCurvePoints[i];
                if (points.isEmpty())
                    continue;

                QString label = result.curveLabels.value(i, QStringLiteral("曲线%1").arg(i + 1));
                label = videoName + QStringLiteral(" - ") + label;
                m_curveDisplay->addCurve(label, points);

                int curveIdx = m_curveDisplay->seriesCount() - 1;

                if (i < result.multiTrend.size() && points.size() >= 2)
                {
                    const TrendResult &trend = result.multiTrend[i];
                    QVector<QPointF> trendLine;
                    double xStart = points.first().xValue;
                    double xEnd = points.last().xValue;
                    double intercept = points.first().yValue - trend.slope * xStart;
                    trendLine.append(QPointF(xStart, intercept + trend.slope * xStart));
                    trendLine.append(QPointF(xEnd, intercept + trend.slope * xEnd));
                    m_curveDisplay->setTrendLine(curveIdx, trendLine);

                    if (i < result.multiPeriodicity.size())
                    {
                        m_curveDisplay->setPeaksAndValleys(
                            curveIdx, trend.turningPointIndices,
                            result.multiPeriodicity[i].valleyIndices);
                    }
                }
            }
        }
        else
        {
            // Single curve: legacy path
            m_curveDisplay->addCurve(videoName, result.curvePoints);

            int curveIdx = m_curveDisplay->seriesCount() - 1;

            QVector<QPointF> trendLine;
            if (result.curvePoints.size() >= 2)
            {
                double xStart = result.curvePoints.first().xValue;
                double xEnd = result.curvePoints.last().xValue;
                double intercept = result.curvePoints.first().yValue - result.trend.slope * xStart;
                trendLine.append(QPointF(xStart, intercept + result.trend.slope * xStart));
                trendLine.append(QPointF(xEnd, intercept + result.trend.slope * xEnd));
                m_curveDisplay->setTrendLine(curveIdx, trendLine);
            }

            m_curveDisplay->setPeaksAndValleys(curveIdx,
                                               result.trend.turningPointIndices,
                                               result.periodicity.valleyIndices);
        }
    }

    updateComparisonTable();
}

/**
 * @brief 所有视频分析完成槽函数，恢复按钮状态并显示成功/失败统计
 */
void CurveAnalysisPage::onAllFinished()
{
    m_startButton->setEnabled(true);
    m_cancelButton->setEnabled(false);
    m_progressBar->setVisible(false);

    int successCount = 0;
    for (const AnalysisResult &r : m_results)
    {
        if (r.success)
            successCount++;
    }

    m_statusLabel->setText(QStringLiteral("状态：分析完成，%1/%2 个成功")
                               .arg(successCount)
                               .arg(m_results.size()));
    m_exportCsvButton->setEnabled(successCount > 0);
}

/**
 * @brief 自动检测到曲线颜色后，清空现有HSV行并根据检测结果重新生成参数行
 * @param ranges 检测到的曲线HSV范围列表
 * @param sampleInterval 检测到的采样间隔
 */
void CurveAnalysisPage::onCurvesDetected(const QList<CurveHSVRange> &ranges, int sampleInterval)
{
    if (ranges.isEmpty())
        return;

    // Clear existing curve rows
    while (!m_curveRows.isEmpty())
    {
        HsvCurveRow &row = m_curveRows.last();
        m_curveListLayout->removeWidget(row.container);
        row.container->deleteLater();
        m_curveRows.removeLast();
    }

    // Add a row for each detected curve
    for (const CurveHSVRange &range : ranges)
    {
        addCurveRow(range.label, range.hueMin, range.hueMax, range.satMin, range.valMin);
    }

    if (m_autoDetectIntervalCheck->isChecked())
    {
        m_sampleIntervalSpin->setValue(sampleInterval);
    }
}

/**
 * @brief 分析错误槽函数，恢复按钮状态并显示错误消息
 * @param errorMessage 错误描述信息
 */
void CurveAnalysisPage::onAnalysisError(const QString &errorMessage)
{
    m_startButton->setEnabled(true);
    m_cancelButton->setEnabled(false);
    m_progressBar->setVisible(false);
    m_statusLabel->setText(QStringLiteral("状态：错误"));
    QMessageBox::warning(this, QStringLiteral("分析错误"), errorMessage);
}

/**
 * @brief 导出CSV按钮点击槽函数，将分析结果导出为CSV文件
 * @details 先写各视频/曲线的数据点（帧序号,X值,Y值），再写对比分析汇总表
 */
void CurveAnalysisPage::onExportCsv()
{
    if (m_results.isEmpty())
    {
        return;
    }

    QString filePath = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("导出CSV"),
        QStringLiteral("curve_analysis.csv"),
        QStringLiteral("CSV文件 (*.csv)"));

    if (filePath.isEmpty())
    {
        return;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    {
        QMessageBox::warning(this, QStringLiteral("导出失败"), QStringLiteral("无法打开文件进行写入。"));
        return;
    }

    QTextStream stream(&file);
    stream.setCodec("UTF-8");

    // Write data points for each video
    for (const AnalysisResult &result : m_results)
    {
        if (!result.success)
            continue;

        QString videoName = result.videoPath.section(QLatin1Char('/'), -1);

        if (!result.multiCurvePoints.isEmpty())
        {
            for (int i = 0; i < result.multiCurvePoints.size(); ++i)
            {
                const QList<CurvePoint> &points = result.multiCurvePoints[i];
                if (points.isEmpty())
                    continue;
                QString curveLabel = result.curveLabels.value(i, QStringLiteral("曲线%1").arg(i + 1));
                stream << QStringLiteral("\n=== %1 - %2 ===\n").arg(videoName, curveLabel);
                stream << QStringLiteral("帧序号,X值,Y值\n");
                for (const CurvePoint &pt : points)
                {
                    stream << QStringLiteral("%1,%2,%3\n")
                                  .arg(pt.frameIndex)
                                  .arg(pt.xValue, 0, 'f', 4)
                                  .arg(pt.yValue, 0, 'f', 4);
                }
            }
        }
        else
        {
            stream << QStringLiteral("\n=== %1 ===\n").arg(videoName);
            stream << QStringLiteral("帧序号,X值,Y值\n");
            for (const CurvePoint &pt : result.curvePoints)
            {
                stream << QStringLiteral("%1,%2,%3\n")
                              .arg(pt.frameIndex)
                              .arg(pt.xValue, 0, 'f', 4)
                              .arg(pt.yValue, 0, 'f', 4);
            }
        }
    }

    // Write comparison summary
    stream << QStringLiteral("\n=== 对比分析 ===\n");
    stream << QStringLiteral("视频名称,数据点数,最小值,最大值,均值,标准差,波动范围,趋势方向,斜率,R²,拐点数,是否周期,估计周期,峰数,谷数\n");

    for (const AnalysisResult &result : m_results)
    {
        if (!result.success)
            continue;

        QString videoName = result.videoPath.section(QLatin1Char('/'), -1);

        if (!result.multiStatistics.isEmpty())
        {
            for (int i = 0; i < result.multiStatistics.size(); ++i)
            {
                const CurveStatistics &stats = result.multiStatistics[i];
                const TrendResult &trend = result.multiTrend.value(i);
                const PeriodicityResult &period = result.multiPeriodicity.value(i);
                QString curveLabel = result.curveLabels.value(i, QStringLiteral("曲线%1").arg(i + 1));
                QString name = videoName + QStringLiteral(" - ") + curveLabel;
                QString direction;
                switch (trend.overallDirection)
                {
                case TrendResult::Upward:
                    direction = QStringLiteral("上升");
                    break;
                case TrendResult::Downward:
                    direction = QStringLiteral("下降");
                    break;
                case TrendResult::Flat:
                    direction = QStringLiteral("平稳");
                    break;
                }
                stream << QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8,%9,%10,%11,%12,%13,%14,%15\n")
                              .arg(name)
                              .arg(stats.dataPointCount)
                              .arg(stats.minValue, 0, 'f', 4)
                              .arg(stats.maxValue, 0, 'f', 4)
                              .arg(stats.meanValue, 0, 'f', 4)
                              .arg(stats.stdDeviation, 0, 'f', 4)
                              .arg(stats.fluctuationRange, 0, 'f', 4)
                              .arg(direction)
                              .arg(trend.slope, 0, 'f', 6)
                              .arg(trend.rSquared, 0, 'f', 4)
                              .arg(trend.turningPointIndices.size())
                              .arg(period.isPeriodic ? QStringLiteral("是") : QStringLiteral("否"))
                              .arg(period.estimatedPeriod, 0, 'f', 2)
                              .arg(period.peakIndices.size())
                              .arg(period.valleyIndices.size());
            }
        }
        else
        {
            QString direction;
            switch (result.trend.overallDirection)
            {
            case TrendResult::Upward:
                direction = QStringLiteral("上升");
                break;
            case TrendResult::Downward:
                direction = QStringLiteral("下降");
                break;
            case TrendResult::Flat:
                direction = QStringLiteral("平稳");
                break;
            }
            stream << QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8,%9,%10,%11,%12,%13,%14,%15\n")
                          .arg(videoName)
                          .arg(result.statistics.dataPointCount)
                          .arg(result.statistics.minValue, 0, 'f', 4)
                          .arg(result.statistics.maxValue, 0, 'f', 4)
                          .arg(result.statistics.meanValue, 0, 'f', 4)
                          .arg(result.statistics.stdDeviation, 0, 'f', 4)
                          .arg(result.statistics.fluctuationRange, 0, 'f', 4)
                          .arg(direction)
                          .arg(result.trend.slope, 0, 'f', 6)
                          .arg(result.trend.rSquared, 0, 'f', 4)
                          .arg(result.trend.turningPointIndices.size())
                          .arg(result.periodicity.isPeriodic ? QStringLiteral("是") : QStringLiteral("否"))
                          .arg(result.periodicity.estimatedPeriod, 0, 'f', 2)
                          .arg(result.periodicity.peakIndices.size())
                          .arg(result.periodicity.valleyIndices.size());
        }
    }

    file.close();
    QMessageBox::information(this, QStringLiteral("导出成功"), QStringLiteral("CSV文件已导出到：\n%1").arg(filePath));
}

/**
 * @brief 更新对比分析表格显示
 */
void CurveAnalysisPage::updateComparisonTable()
{
    m_comparisonText->setHtml(buildComparisonHtml());
}

/**
 * @brief 构建对比分析结果的HTML表格内容
 * @return 包含统计信息的HTML字符串，无结果时返回空字符串
 */
QString CurveAnalysisPage::buildComparisonHtml() const
{
    if (m_results.isEmpty())
    {
        return QString();
    }

    QString html = QStringLiteral(
        "<table border='1' cellpadding='4' cellspacing='0' style='font-size:12px; border-collapse:collapse;'>"
        "<tr style='background-color:#e0e0e0; font-weight:bold;'>"
        "<td>视频</td><td>数据点</td><td>最小值</td><td>最大值</td>"
        "<td>均值</td><td>标准差</td><td>波动范围</td>"
        "<td>趋势</td><td>斜率</td><td>R²</td>"
        "<td>拐点数</td><td>周期性</td><td>估计周期</td>"
        "</tr>");

    for (const AnalysisResult &result : m_results)
    {
        QString videoName = result.videoPath.section(QLatin1Char('/'), -1);
        if (videoName.length() > 20)
        {
            videoName = videoName.left(17) + QStringLiteral("...");
        }

        if (!result.success)
        {
            html += QStringLiteral("<tr><td>%1</td><td colspan='12' style='color:red;'>%2</td></tr>")
                        .arg(videoName, result.errorMessage);
            continue;
        }

        auto buildRow = [&](const QString &name, const CurveStatistics &stats,
                            const TrendResult &trend, const PeriodicityResult &period)
        {
            QString direction;
            switch (trend.overallDirection)
            {
            case TrendResult::Upward:
                direction = QStringLiteral("上升");
                break;
            case TrendResult::Downward:
                direction = QStringLiteral("下降");
                break;
            case TrendResult::Flat:
                direction = QStringLiteral("平稳");
                break;
            }
            return QStringLiteral(
                       "<tr>"
                       "<td>%1</td><td>%2</td><td>%3</td><td>%4</td>"
                       "<td>%5</td><td>%6</td><td>%7</td>"
                       "<td>%8</td><td>%9</td><td>%10</td>"
                       "<td>%11</td><td>%12</td><td>%13</td>"
                       "</tr>")
                .arg(name)
                .arg(stats.dataPointCount)
                .arg(stats.minValue, 0, 'f', 2)
                .arg(stats.maxValue, 0, 'f', 2)
                .arg(stats.meanValue, 0, 'f', 2)
                .arg(stats.stdDeviation, 0, 'f', 2)
                .arg(stats.fluctuationRange, 0, 'f', 2)
                .arg(direction)
                .arg(trend.slope, 0, 'f', 4)
                .arg(trend.rSquared, 0, 'f', 3)
                .arg(trend.turningPointIndices.size())
                .arg(period.isPeriodic ? QStringLiteral("是") : QStringLiteral("否"))
                .arg(period.estimatedPeriod, 0, 'f', 1);
        };

        if (!result.multiStatistics.isEmpty())
        {
            for (int i = 0; i < result.multiStatistics.size(); ++i)
            {
                QString curveLabel = result.curveLabels.value(i, QStringLiteral("曲线%1").arg(i + 1));
                QString name = videoName + QStringLiteral(" - ") + curveLabel;
                html += buildRow(name, result.multiStatistics[i],
                                 result.multiTrend.value(i),
                                 result.multiPeriodicity.value(i));
            }
        }
        else
        {
            html += buildRow(videoName, result.statistics, result.trend, result.periodicity);
        }
    }

    html += QStringLiteral("</table>");
    return html;
}

/**
 * @brief 刷新AI配置下拉框，重新加载所有配置名称
 */
void CurveAnalysisPage::refreshAiProfileCombo()
{
    m_aiProfileCombo->blockSignals(true);
    m_aiProfileCombo->clear();
    m_aiProfileCombo->addItems(m_aiProfileManager.profileNames());
    m_aiProfileCombo->blockSignals(false);

    if (m_aiProfileManager.count() > 0)
    {
        m_aiProfileCombo->setCurrentIndex(0);
        onAiProfileChanged(0);
    }
}

/**
 * @brief AI配置选择变化槽函数，加载选中配置的参数到界面控件
 * @param index 选中的配置索引
 */
void CurveAnalysisPage::onAiProfileChanged(int index)
{
    if (index < 0 || index >= m_aiProfileManager.count())
    {
        return;
    }

    QJsonObject p = m_aiProfileManager.profile(index);
    m_aiEndpointEdit->setText(p.value(QStringLiteral("endpoint")).toString());
    m_aiApiKeyEdit->setText(p.value(QStringLiteral("apiKey")).toString());
    m_aiModelEdit->setText(p.value(QStringLiteral("model")).toString());
    m_aiMaxFramesSpin->setValue(p.value(QStringLiteral("maxFrames")).toInt(5));
    m_aiVideoFpsSpin->setValue(p.value(QStringLiteral("videoFps")).toInt(2));

    m_aiDeleteButton->setEnabled(m_useAiCheck->isChecked());
}

/**
 * @brief 保存AI配置按钮点击槽函数，将当前参数保存为新配置或更新已有配置
 */
void CurveAnalysisPage::onSaveAiProfile()
{
    QJsonObject p;
    p[QStringLiteral("endpoint")] = m_aiEndpointEdit->text().trimmed();
    p[QStringLiteral("apiKey")] = m_aiApiKeyEdit->text().trimmed();
    p[QStringLiteral("model")] = m_aiModelEdit->text().trimmed();
    p[QStringLiteral("maxFrames")] = m_aiMaxFramesSpin->value();
    p[QStringLiteral("videoFps")] = m_aiVideoFpsSpin->value();

    int currentIdx = m_aiProfileCombo->currentIndex();
    bool isExisting = (currentIdx >= 0 && currentIdx < m_aiProfileManager.count());

    QString name;
    if (isExisting)
    {
        name = m_aiProfileManager.profileName(currentIdx);
    }

    bool ok;
    name = QInputDialog::getText(this, QStringLiteral("保存AI配置"),
                                 QStringLiteral("配置名称:"),
                                 QLineEdit::Normal, name, &ok);
    if (!ok || name.trimmed().isEmpty())
    {
        return;
    }
    p[QStringLiteral("name")] = name.trimmed();

    if (isExisting)
    {
        m_aiProfileManager.updateProfile(currentIdx, p);
    }
    else
    {
        m_aiProfileManager.addProfile(p);
    }

    m_aiProfileManager.save(AIProfileManager::defaultFilePath());
    refreshAiProfileCombo();

    // Select the saved profile
    for (int i = 0; i < m_aiProfileCombo->count(); ++i)
    {
        if (m_aiProfileCombo->itemText(i) == name.trimmed())
        {
            m_aiProfileCombo->setCurrentIndex(i);
            break;
        }
    }
}

/**
 * @brief 删除AI配置按钮点击槽函数，删除选中的配置并刷新下拉框
 */
void CurveAnalysisPage::onDeleteAiProfile()
{
    int idx = m_aiProfileCombo->currentIndex();
    if (idx < 0 || idx >= m_aiProfileManager.count())
    {
        return;
    }

    QString name = m_aiProfileManager.profileName(idx);
    QMessageBox::StandardButton btn = QMessageBox::question(
        this, QStringLiteral("删除配置"),
        QStringLiteral("确定删除配置 \"%1\"？").arg(name));
    if (btn != QMessageBox::Yes)
    {
        return;
    }

    m_aiProfileManager.removeProfile(idx);
    m_aiProfileManager.save(AIProfileManager::defaultFilePath());
    refreshAiProfileCombo();
}

/**
 * @brief 动态添加一条曲线的HSV参数行，追加到曲线列表末尾
 * @param label 曲线标签名，为空时自动生成
 * @param hMin 色相最小值（0-179）
 * @param hMax 色相最大值（0-179）
 * @param sMin 饱和度最小值（0-255）
 * @param vMin 明度最小值（0-255）
 * @return 新创建的HSV曲线行结构体
 */
HsvCurveRow CurveAnalysisPage::addCurveRow(const QString &label, int hMin, int hMax, int sMin, int vMin)
{
    HsvCurveRow row;
    row.container = new QWidget();

    auto *layout = new QHBoxLayout(row.container);
    layout->setContentsMargins(0, 2, 0, 2);
    layout->setSpacing(4);

    row.labelEdit = new QLineEdit(label.isEmpty() ? QStringLiteral("曲线%1").arg(m_curveRows.size() + 1) : label);
    row.labelEdit->setMaximumWidth(80);
    row.labelEdit->setEnabled(!m_autoDetectHsvCheck->isChecked());
    layout->addWidget(row.labelEdit);

    layout->addWidget(new QLabel(QStringLiteral("H")));
    row.hueMinSpin = new QSpinBox();
    row.hueMinSpin->setRange(0, 179);
    row.hueMinSpin->setValue(hMin);
    row.hueMinSpin->setEnabled(!m_autoDetectHsvCheck->isChecked());
    layout->addWidget(row.hueMinSpin);

    row.hueMaxSpin = new QSpinBox();
    row.hueMaxSpin->setRange(0, 179);
    row.hueMaxSpin->setValue(hMax);
    row.hueMaxSpin->setEnabled(!m_autoDetectHsvCheck->isChecked());
    layout->addWidget(row.hueMaxSpin);

    layout->addWidget(new QLabel(QStringLiteral("S")));
    row.satMinSpin = new QSpinBox();
    row.satMinSpin->setRange(0, 255);
    row.satMinSpin->setValue(sMin);
    row.satMinSpin->setEnabled(!m_autoDetectHsvCheck->isChecked());
    layout->addWidget(row.satMinSpin);

    layout->addWidget(new QLabel(QStringLiteral("V")));
    row.valMinSpin = new QSpinBox();
    row.valMinSpin->setRange(0, 255);
    row.valMinSpin->setValue(vMin);
    row.valMinSpin->setEnabled(!m_autoDetectHsvCheck->isChecked());
    layout->addWidget(row.valMinSpin);

    row.deleteButton = new QPushButton(QStringLiteral("X"));
    row.deleteButton->setFixedWidth(28);
    row.deleteButton->setEnabled(!m_autoDetectHsvCheck->isChecked());
    layout->addWidget(row.deleteButton);

    int idx = m_curveRows.size();
    m_curveRows.append(row);
    m_curveListLayout->addWidget(row.container);

    connect(row.deleteButton, &QPushButton::clicked, this, [this, idx]()
            { removeCurveRow(idx); });

    return row;
}

/**
 * @brief 移除指定索引的曲线HSV参数行，并重新连接剩余行的删除按钮以保持索引正确
 * @param index 要移除的行索引
 */
void CurveAnalysisPage::removeCurveRow(int index)
{
    if (index < 0 || index >= m_curveRows.size() || m_curveRows.size() <= 1)
    {
        return; // Keep at least one row
    }
    HsvCurveRow &row = m_curveRows[index];
    m_curveListLayout->removeWidget(row.container);
    row.container->deleteLater();
    m_curveRows.removeAt(index);

    // Reconnect delete buttons with updated indices
    for (int i = 0; i < m_curveRows.size(); ++i)
    {
        disconnect(m_curveRows[i].deleteButton, nullptr, this, nullptr);
        int idx = i;
        connect(m_curveRows[i].deleteButton, &QPushButton::clicked, this, [this, idx]()
                { removeCurveRow(idx); });
    }
}

/**
 * @brief 从所有UI控件收集配置参数，构建分析配置对象
 * @details 包括采样间隔、HSV范围（多曲线）、坐标轴范围、分析参数、AI设置
 * @return 构建完成的AnalysisConfig配置对象
 */
AnalysisConfig CurveAnalysisPage::buildConfig() const
{
    AnalysisConfig config;
    config.sampleFrameInterval = m_sampleIntervalSpin->value();
    config.autoDetectHsv = m_autoDetectHsvCheck->isChecked();
    config.autoDetectInterval = m_autoDetectIntervalCheck->isChecked();

    // Pack curve ranges from dynamic rows
    for (const auto &row : m_curveRows)
    {
        CurveHSVRange range;
        range.label = row.labelEdit->text().trimmed();
        range.hueMin = row.hueMinSpin->value();
        range.hueMax = row.hueMaxSpin->value();
        range.satMin = row.satMinSpin->value();
        range.valMin = row.valMinSpin->value();
        config.curveRanges.append(range);
    }

    // Fill legacy scalar fields from first row for backward compat
    if (!config.curveRanges.isEmpty())
    {
        config.curveHueMin = config.curveRanges[0].hueMin;
        config.curveHueMax = config.curveRanges[0].hueMax;
        config.curveSatMin = config.curveRanges[0].satMin;
        config.curveValMin = config.curveRanges[0].valMin;
    }

    config.autoDetectAxes = m_autoDetectAxesCheck->isChecked();
    config.xMin = m_xMinSpin->value();
    config.xMax = m_xMaxSpin->value();
    config.yMin = m_yMinSpin->value();
    config.yMax = m_yMaxSpin->value();
    config.trendSmoothingWindow = m_smoothingWindowSpin->value();
    config.peakThreshold = m_peakThresholdSpin->value();
    config.enableBackgroundSuppression = m_enableBgSuppressionCheck ? m_enableBgSuppressionCheck->isChecked() : true;
    config.enableBinarization = m_enableBinarizationCheck ? m_enableBinarizationCheck->isChecked() : false;

    // AI settings
    config.useAiExtraction = m_useAiCheck->isChecked();
    config.aiApiEndpoint = m_aiEndpointEdit->text().trimmed();
    config.aiApiKey = m_aiApiKeyEdit->text().trimmed();
    config.aiModelName = m_aiModelEdit->text().trimmed();
    config.aiMaxFrames = m_aiMaxFramesSpin->value();
    config.aiVideoFps = m_aiVideoFpsSpin->value();

    return config;
}
