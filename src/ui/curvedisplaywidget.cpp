#include "curvedisplaywidget.h"

#include <QPainter>
#include <QPen>
#include <QResizeEvent>

const QColor CurveDisplayWidget::s_colors[] = {
    QColor(0, 120, 215),    // Blue
    QColor(255, 87, 34),    // Orange
    QColor(76, 175, 80),    // Green
    QColor(156, 39, 176),   // Purple
    QColor(255, 193, 7),    // Amber
    QColor(0, 150, 136),    // Teal
    QColor(244, 67, 54),    // Red
    QColor(63, 81, 181),    // Indigo
};
const int CurveDisplayWidget::s_colorCount = sizeof(s_colors) / sizeof(s_colors[0]);

/**
 * @brief 构造函数，初始化曲线显示控件的默认尺寸和白色背景
 * @param parent 父窗口指针
 */
CurveDisplayWidget::CurveDisplayWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(400, 300);
    setAutoFillBackground(true);
    QPalette pal = palette();
    pal.setColor(QPalette::Window, Qt::white);
    setPalette(pal);
}

/**
 * @brief 添加一条曲线数据，自动分配颜色并刷新绘图区域
 * @param label 曲线名称，用于图例显示
 * @param points 曲线数据点列表
 */
void CurveDisplayWidget::addCurve(const QString &label, const QList<CurvePoint> &points)
{
    CurveSeries series;
    series.label = label;
    series.points = points;
    series.color = s_colors[m_series.size() % s_colorCount];
    m_series.append(series);
    m_trendLines.append(QVector<QPointF>());
    m_peakIndices.append(QList<int>());
    m_valleyIndices.append(QList<int>());
    updateDataRange();
    update();
}

/**
 * @brief 设置指定曲线的趋势线数据，以虚线样式叠加绘制
 * @param curveIndex 曲线索引（从 0 开始）
 * @param trendLinePoints 趋势线数据点列表
 */
void CurveDisplayWidget::setTrendLine(int curveIndex, const QVector<QPointF> &trendLinePoints)
{
    if (curveIndex >= 0 && curveIndex < m_trendLines.size()) {
        m_trendLines[curveIndex] = trendLinePoints;
        update();
    }
}

/**
 * @brief 设置指定曲线的峰谷标记索引，峰显示圆点，谷显示三角
 * @param curveIndex 曲线索引（从 0 开始）
 * @param peakIndices 峰值点在数据点列表中的索引集合
 * @param valleyIndices 谷值点在数据点列表中的索引集合
 */
void CurveDisplayWidget::setPeaksAndValleys(int curveIndex,
                                             const QList<int> &peakIndices,
                                             const QList<int> &valleyIndices)
{
    if (curveIndex >= 0 && curveIndex < m_peakIndices.size()) {
        m_peakIndices[curveIndex] = peakIndices;
        m_valleyIndices[curveIndex] = valleyIndices;
        update();
    }
}

/**
 * @brief 清除所有曲线数据、趋势线和峰谷标记，重置数据范围
 */
void CurveDisplayWidget::clearAll()
{
    m_series.clear();
    m_trendLines.clear();
    m_peakIndices.clear();
    m_valleyIndices.clear();
    m_xMin = 0;
    m_xMax = 1;
    m_yMin = 0;
    m_yMax = 1;
    update();
}

/**
 * @brief 绘制事件处理，按顺序绘制背景、网格、坐标轴、曲线和图例
 * @param event 绘制事件对象（未使用）
 */
void CurveDisplayWidget::paintEvent(QPaintEvent * /*event*/)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing); // 开启抗锯齿，使曲线平滑

    // 无数据时显示占位提示
    if (m_series.isEmpty()) {
        drawPlaceholder(painter);
        return;
    }

    // 定义绘图区域的边距（左/上/右/下）
    const int marginLeft = 60;
    const int marginTop = 30;
    const int marginRight = 20;
    const int marginBottom = 50;
    const QRect chartRect(marginLeft, marginTop,
                          width() - marginLeft - marginRight,
                          height() - marginTop - marginBottom);

    if (chartRect.width() <= 0 || chartRect.height() <= 0) {
        return;
    }

    // 按顺序绘制：背景 → 网格 → 坐标轴 → 曲线 → 图例
    drawBackground(painter, chartRect);
    drawGrid(painter, chartRect);
    drawAxes(painter, chartRect);
    drawCurves(painter, chartRect);
    drawLegend(painter, chartRect);
}

/**
 * @brief 窗口大小变化事件处理，触发重绘以适配新尺寸
 * @param event 尺寸变化事件对象（未使用）
 */
void CurveDisplayWidget::resizeEvent(QResizeEvent * /*event*/)
{
    update();
}

/**
 * @brief 绘制图表区域的浅灰色背景
 * @param painter 画笔对象
 * @param chartRect 图表绘图区域矩形
 */
void CurveDisplayWidget::drawBackground(QPainter &painter, const QRect &chartRect)
{
    painter.fillRect(chartRect, QColor(250, 250, 250));
}

/**
 * @brief 绘制图表区域的虚线网格
 * @param painter 画笔对象
 * @param chartRect 图表绘图区域矩形
 */
void CurveDisplayWidget::drawGrid(QPainter &painter, const QRect &chartRect)
{
    QPen gridPen(QColor(220, 220, 220));
    gridPen.setStyle(Qt::DotLine);
    painter.setPen(gridPen);

    const int hLines = 5;
    const int vLines = 5;
    for (int i = 1; i < hLines; ++i) {
        int y = chartRect.top() + chartRect.height() * i / hLines;
        painter.drawLine(chartRect.left(), y, chartRect.right(), y);
    }
    for (int i = 1; i < vLines; ++i) {
        int x = chartRect.left() + chartRect.width() * i / vLines;
        painter.drawLine(x, chartRect.top(), x, chartRect.bottom());
    }
}

/**
 * @brief 绘制坐标轴及刻度标签，X 轴在底部，Y 轴在左侧
 * @param painter 画笔对象
 * @param chartRect 图表绘图区域矩形
 */
void CurveDisplayWidget::drawAxes(QPainter &painter, const QRect &chartRect)
{
    QPen axisPen(Qt::black);
    axisPen.setWidth(2);
    painter.setPen(axisPen);

    painter.drawLine(chartRect.bottomLeft(), chartRect.topLeft());
    painter.drawLine(chartRect.bottomLeft(), chartRect.bottomRight());

    painter.setFont(QFont(QStringLiteral("Arial"), 8));
    const int labelCount = 5;
    for (int i = 0; i <= labelCount; ++i) {
        double ratio = static_cast<double>(i) / labelCount;

        double xVal = m_xMin + (m_xMax - m_xMin) * ratio;
        int x = chartRect.left() + static_cast<int>(chartRect.width() * ratio);
        painter.drawText(x - 25, chartRect.bottom() + 5, 50, 20,
                         Qt::AlignCenter | Qt::AlignTop, QString::number(xVal, 'f', 1));

        double yVal = m_yMin + (m_yMax - m_yMin) * ratio;
        int y = chartRect.bottom() - static_cast<int>(chartRect.height() * ratio);
        painter.drawText(chartRect.left() - 55, y - 10, 50, 20,
                         Qt::AlignRight | Qt::AlignVCenter, QString::number(yVal, 'f', 1));
    }
}

/**
 * @brief 绘制所有曲线，包括折线连线、趋势虚线、峰标记圆点和谷标记三角
 * @param painter 画笔对象
 * @param chartRect 图表绘图区域矩形
 */
void CurveDisplayWidget::drawCurves(QPainter &painter, const QRect &chartRect)
{
    for (int s = 0; s < m_series.size(); ++s) {
        const CurveSeries &series = m_series.at(s);
        if (series.points.size() < 2) {
            continue;
        }

        // 绘制折线连线：依次连接相邻数据点
        QPen curvePen(series.color);
        curvePen.setWidth(2);
        painter.setPen(curvePen);

        QPointF prev = dataToPixel(QPointF(series.points.first().xValue,
                                            series.points.first().yValue),
                                   chartRect);
        for (int i = 1; i < series.points.size(); ++i) {
            QPointF current = dataToPixel(QPointF(series.points.at(i).xValue,
                                                  series.points.at(i).yValue),
                                          chartRect);
            painter.drawLine(prev, current);
            prev = current;
        }

        // 绘制趋势虚线：使用虚线样式绘制趋势线
        if (s < m_trendLines.size() && m_trendLines.at(s).size() >= 2) {
            QPen trendPen(series.color);
            trendPen.setWidth(2);
            trendPen.setStyle(Qt::DashLine);
            painter.setPen(trendPen);

            QPointF tPrev = dataToPixel(m_trendLines.at(s).first(), chartRect);
            for (int i = 1; i < m_trendLines.at(s).size(); ++i) {
                QPointF tCurr = dataToPixel(m_trendLines.at(s).at(i), chartRect);
                painter.drawLine(tPrev, tCurr);
                tPrev = tCurr;
            }
        }

        // 绘制峰标记圆点：在峰值位置绘制圆形标记
        if (s < m_peakIndices.size()) {
            painter.setPen(QPen(series.color, 2));
            painter.setBrush(series.color.lighter(130));
            for (int idx : m_peakIndices.at(s)) {
                if (idx >= 0 && idx < series.points.size()) {
                    const CurvePoint &pt = series.points.at(idx);
                    QPointF pixel = dataToPixel(QPointF(pt.xValue, pt.yValue), chartRect);
                    painter.drawEllipse(pixel, 4, 4);
                }
            }
        }

        // 绘制谷标记三角：在谷值位置绘制三角形标记
        if (s < m_valleyIndices.size()) {
            painter.setPen(QPen(series.color, 2));
            painter.setBrush(series.color.lighter(130));
            for (int idx : m_valleyIndices.at(s)) {
                if (idx >= 0 && idx < series.points.size()) {
                    const CurvePoint &pt = series.points.at(idx);
                    QPointF pixel = dataToPixel(QPointF(pt.xValue, pt.yValue), chartRect);
                    // 绘制三角形：顶点朝上，底边朝下
                    QPolygonF triangle;
                    triangle << QPointF(pixel.x(), pixel.y() - 5)
                             << QPointF(pixel.x() - 5, pixel.y() + 4)
                             << QPointF(pixel.x() + 5, pixel.y() + 4);
                    painter.drawPolygon(triangle);
                }
            }
        }
    }
}

/**
 * @brief 绘制曲线图例，显示各曲线的颜色标识和名称，仅多曲线时生效
 * @param painter 画笔对象
 * @param chartRect 图表绘图区域矩形
 */
void CurveDisplayWidget::drawLegend(QPainter &painter, const QRect &chartRect)
{
    if (m_series.size() <= 1) {
        return;
    }

    painter.setFont(QFont(QStringLiteral("Arial"), 9));
    int y = chartRect.top() + 5;

    for (int s = 0; s < m_series.size(); ++s) {
        const CurveSeries &series = m_series.at(s);
        int x = chartRect.right() - 150;

        painter.setPen(QPen(series.color, 2));
        painter.drawLine(x, y + 7, x + 20, y + 7);
        painter.setPen(Qt::black);
        painter.drawText(x + 25, y, 120, 16, Qt::AlignLeft | Qt::AlignVCenter, series.label);
        y += 20;
    }
}

/**
 * @brief 无数据时绘制占位提示文本
 * @param painter 画笔对象
 */
void CurveDisplayWidget::drawPlaceholder(QPainter &painter)
{
    painter.setPen(QColor(150, 150, 150));
    painter.setFont(QFont(QStringLiteral("Arial"), 14));
    painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("分析结果将在此显示曲线图表"));
}

/**
 * @brief 将数据坐标映射为像素坐标，Y 轴方向反转（数据 Y 增大向上，像素 Y 增大向下）
 * @param dataPoint 数据坐标点
 * @param chartRect 图表绘图区域矩形
 * @return 对应的像素坐标点
 */
QPointF CurveDisplayWidget::dataToPixel(const QPointF &dataPoint, const QRect &chartRect) const
{
    double xRange = m_xMax - m_xMin;
    double yRange = m_yMax - m_yMin;
    if (xRange == 0) xRange = 1;
    if (yRange == 0) yRange = 1;

    // X轴：数据值线性映射到像素坐标（左→右）
    double px = chartRect.left() + (dataPoint.x() - m_xMin) / xRange * chartRect.width();
    // Y轴：数据值线性映射到像素坐标，但方向反转（底部→顶部）
    double py = chartRect.bottom() - (dataPoint.y() - m_yMin) / yRange * chartRect.height();
    return QPointF(px, py);
}

/**
 * @brief 遍历所有曲线数据点，自动计算 X/Y 轴的数据范围并添加 5% 边距
 */
void CurveDisplayWidget::updateDataRange()
{
    if (m_series.isEmpty()) {
        return;
    }

    // 遍历所有数据点，计算X/Y的最小值和最大值
    bool first = true;
    for (const CurveSeries &series : m_series) {
        for (const CurvePoint &pt : series.points) {
            if (first) {
                m_xMin = pt.xValue;
                m_xMax = pt.xValue;
                m_yMin = pt.yValue;
                m_yMax = pt.yValue;
                first = false;
            } else {
                if (pt.xValue < m_xMin) m_xMin = pt.xValue;
                if (pt.xValue > m_xMax) m_xMax = pt.xValue;
                if (pt.yValue < m_yMin) m_yMin = pt.yValue;
                if (pt.yValue > m_yMax) m_yMax = pt.yValue;
            }
        }
    }

    // 在数据范围的各方向添加5%边距
    double xMargin = (m_xMax - m_xMin) * 0.05;
    double yMargin = (m_yMax - m_yMin) * 0.05;
    if (xMargin == 0) xMargin = 1;
    if (yMargin == 0) yMargin = 1;
    m_xMin -= xMargin;
    m_xMax += xMargin;
    m_yMin -= yMargin;
    m_yMax += yMargin;
}
