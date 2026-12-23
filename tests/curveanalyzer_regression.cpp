#ifdef NDEBUG
#undef NDEBUG
#endif
#include "curveanalyzer.h"

#include <QCoreApplication>
#include <cassert>
#include <cmath>
#include <iostream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QList<CurvePoint> points;
    for (int i = 0; i < 20; ++i)
    {
        CurvePoint p;
        p.xValue = static_cast<double>(i);
        p.yValue = 3.0 * p.xValue + 2.0;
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

    // Peak/valley prominence must be positive relative to the surrounding
    // contour; both extrema types should be reported for this periodic trace.
    QList<CurvePoint> oscillating;
    const double samples[] = {0.0, 1.0, 0.0, -1.0, 0.0, 1.0, 0.0, -1.0, 0.0};
    for (int i = 0; i < 9; ++i)
    {
        CurvePoint p;
        p.xValue = static_cast<double>(i);
        p.yValue = samples[i];
        oscillating.append(p);
    }
    const PeriodicityResult periodicity = CurveAnalyzer::analyzePeriodicity(oscillating, 0.05);
    assert(!periodicity.peakIndices.isEmpty());
    assert(!periodicity.valleyIndices.isEmpty());

    QList<CurvePoint> flatExtrema;
    const double plateauSamples[] = {0.0, 1.0, 1.0, 1.0, 0.0, -1.0, -1.0, 0.0};
    for (int i = 0; i < 8; ++i)
    {
        CurvePoint p;
        p.xValue = static_cast<double>(i);
        p.yValue = plateauSamples[i];
        flatExtrema.append(p);
    }
    const PeriodicityResult plateauResult = CurveAnalyzer::analyzePeriodicity(flatExtrema, 0.05);
    assert(!plateauResult.peakIndices.isEmpty());
    assert(!plateauResult.valleyIndices.isEmpty());

    // Long traces are downsampled only for ACF; reported periods remain in
    // original sample units rather than the reduced sequence's units.
    QList<CurvePoint> longPeriodic;
    for (int i = 0; i < 10000; ++i)
    {
        CurvePoint p;
        p.xValue = static_cast<double>(i);
        p.yValue = std::sin(2.0 * 3.141592653589793 * i / 48.0);
        longPeriodic.append(p);
    }
    const PeriodicityResult longResult = CurveAnalyzer::analyzePeriodicity(longPeriodic, 0.2);
    assert(longResult.isPeriodic);
    assert(std::abs(longResult.estimatedPeriod - 48.0) <= 6.0);

    std::cout << "Curve analyzer regression tests passed.\n";
    return 0;
}
