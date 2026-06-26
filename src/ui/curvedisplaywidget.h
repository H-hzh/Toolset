#ifndef CURVEDISPLAYWIDGET_H
#define CURVEDISPLAYWIDGET_H

#include <QWidget>
#include <QVector>
#include <QColor>

#include "../core/curvemodel.h"

/**
 * @brief 曲线数据序列结构体
 *
 * 封装一条曲线的标签、数据点和显示颜色。
 */
struct CurveSeries {
    QString label;              ///< 曲线名称标签
    QList<CurvePoint> points;   ///< 曲线数据点列表
    QColor color;               ///< 曲线绘制颜色
};

/**
 * @brief 曲线显示控件
 *
 * 自定义 QWidget，用于以折线图形式绘制多条曲线数据，
 * 支持叠加趋势线以及标注波峰/波谷位置。
 */
class CurveDisplayWidget : public QWidget
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param parent 父窗口指针
     */
    explicit CurveDisplayWidget(QWidget *parent = nullptr);

    /**
     * @brief 添加一条曲线到图表中
     * @param label  曲线名称，用于图例显示
     * @param points 曲线数据点列表
     */
    void addCurve(const QString &label, const QList<CurvePoint> &points);

    /**
     * @brief 为指定曲线设置趋势线数据
     * @param curveIndex      目标曲线索引（从 0 开始）
     * @param trendLinePoints 趋势线采样点列表
     */
    void setTrendLine(int curveIndex, const QVector<QPointF> &trendLinePoints);

    /**
     * @brief 为指定曲线设置波峰和波谷的索引位置
     * @param curveIndex  目标曲线索引（从 0 开始）
     * @param peakIndices 波峰在数据点列表中的索引集合
     * @param valleyIndices 波谷在数据点列表中的索引集合
     */
    void setPeaksAndValleys(int curveIndex, const QList<int> &peakIndices,
                            const QList<int> &valleyIndices);

    /** @brief 清除所有曲线数据及趋势线、峰谷标记 */
    void clearAll();

    /**
     * @brief 获取当前已添加的曲线数量
     * @return 曲线序列数量
     */
    int seriesCount() const { return m_series.size(); }

protected:
    /** @brief 绘制事件，负责整个图表的渲染 */
    void paintEvent(QPaintEvent *event) override;

    /** @brief 窗口大小变化事件，触发重新绘制 */
    void resizeEvent(QResizeEvent *event) override;

private:
    /**
     * @brief 绘制图表背景
     * @param painter    QPainter 引用
     * @param chartRect  绘图区域矩形
     */
    void drawBackground(QPainter &painter, const QRect &chartRect);

    /**
     * @brief 绘制网格线
     * @param painter    QPainter 引用
     * @param chartRect  绘图区域矩形
     */
    void drawGrid(QPainter &painter, const QRect &chartRect);

    /**
     * @brief 绘制坐标轴及刻度标签
     * @param painter    QPainter 引用
     * @param chartRect  绘图区域矩形
     */
    void drawAxes(QPainter &painter, const QRect &chartRect);

    /**
     * @brief 绘制所有曲线及其趋势线、峰谷标记
     * @param painter    QPainter 引用
     * @param chartRect  绘图区域矩形
     */
    void drawCurves(QPainter &painter, const QRect &chartRect);

    /**
     * @brief 绘制图例
     * @param painter    QPainter 引用
     * @param chartRect  绘图区域矩形
     */
    void drawLegend(QPainter &painter, const QRect &chartRect);

    /**
     * @brief 无数据时绘制占位提示文字
     * @param painter QPainter 引用
     */
    void drawPlaceholder(QPainter &painter);

    /**
     * @brief 将数据坐标转换为像素坐标
     * @param dataPoint 数据空间中的坐标点
     * @param chartRect 绘图区域矩形
     * @return 对应的像素坐标点
     */
    QPointF dataToPixel(const QPointF &dataPoint, const QRect &chartRect) const;

    /** @brief 根据当前所有曲线数据重新计算 X/Y 轴范围 */
    void updateDataRange();

    static const QColor s_colors[];   ///< 曲线默认调色板数组
    static const int s_colorCount;    ///< 调色板中颜色数量

    QVector<CurveSeries> m_series;                ///< 已添加的曲线序列列表
    QVector<QVector<QPointF>> m_trendLines;       ///< 每条曲线对应的趋势线点集
    QVector<QList<int>> m_peakIndices;            ///< 每条曲线的波峰索引列表
    QVector<QList<int>> m_valleyIndices;          ///< 每条曲线的波谷索引列表

    double m_xMin = 0;  ///< X 轴最小数据值
    double m_xMax = 1;  ///< X 轴最大数据值
    double m_yMin = 0;  ///< Y 轴最小数据值
    double m_yMax = 1;  ///< Y 轴最大数据值
};

#endif // CURVEDISPLAYWIDGET_H
