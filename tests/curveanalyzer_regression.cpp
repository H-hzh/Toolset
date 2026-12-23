#include "curveanalyzer.h"

#include <QCoreApplication>
#include <cassert>
#include <cmath>
#include <iostream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QList<CurvePoint> points;
    const double xValues[] = {0.0, 1.0, 2.0, 10.0, 11.0, 12.0, 20.0, 21.0, 22.0, 30.0};
    for (double x : xValues)
    {
        CurvePoint p;
        p.xValue = x;
        p.yValue = 3.0 * x + 2.0;
        points.append(p);
    }

    const TrendResult trend = CurveAnalyzer::analyzeTrend(points, 5);
    assert(std::abs(trend.slope - 3.0) < 1e-6);
    assert(trend.rSquared > 0.999);

    // Short series must still produce a stable trend result without shifting
    // or truncating the x/y sample alignment.
    QList<CurvePoint> shortSeries;
    for (int i = 0; i < 4; ++i)
    {
        CurvePoint p;
        p.xValue = static_cast<double>(i * i + i);
        p.yValue = 2.0 * p.xValue - 1.0;
        shortSeries.append(p);
    }
    const TrendResult shortTrend = CurveAnalyzer::analyzeTrend(shortSeries, 9);
    assert(std::abs(shortTrend.slope - 2.0) < 1e-6);

    std::cout << "Curve analyzer regression tests passed.\n";
    return 0;
}
