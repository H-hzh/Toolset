#ifdef NDEBUG
#undef NDEBUG
#endif
#include "curveextractor.h"

#ifdef USE_OPENCV

#include <QCoreApplication>
#include <opencv2/imgproc.hpp>
#include <cassert>
#include <cmath>
#include <iostream>

static cv::Mat makeHueBoundaryAndBlueCurves()
{
    // Build in HSV so the red trace genuinely crosses OpenCV's 179 -> 0 hue seam.
    cv::Mat hsv(240, 320, CV_8UC3, cv::Scalar(0, 0, 255));
    cv::line(hsv, cv::Point(25, 70), cv::Point(155, 70), cv::Scalar(179, 230, 220), 5);
    cv::line(hsv, cv::Point(155, 70), cv::Point(295, 70), cv::Scalar(0, 230, 220), 5);
    // A nearby orange hue must not be merged into the red seam-crossing trace.
    cv::line(hsv, cv::Point(25, 115), cv::Point(295, 115), cv::Scalar(15, 120, 180), 5);
    cv::line(hsv, cv::Point(25, 160), cv::Point(295, 160), cv::Scalar(110, 230, 220), 5);

    cv::Mat bgr;
    cv::cvtColor(hsv, bgr, cv::COLOR_HSV2BGR);
    return bgr;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const cv::Mat frame = makeHueBoundaryAndBlueCurves();

    // Screenshot-like cyan chart: dashed grid, black axes and two dark traces.
    cv::Mat cyanChart(254, 884, CV_8UC3, cv::Scalar(0, 220, 235));
    for (int y = 23; y < 240; y += 22)
        for (int x = 68; x < 862; x += 12)
            cv::line(cyanChart, cv::Point(x, y), cv::Point(std::min(x + 6, 861), y),
                     cv::Scalar(90, 150, 155), 1);
    for (int x = 106; x < 862; x += 74)
        for (int y = 24; y < 240; y += 12)
            cv::line(cyanChart, cv::Point(x, y), cv::Point(x, std::min(y + 6, 239)),
                     cv::Scalar(90, 150, 155), 1);
    cv::line(cyanChart, cv::Point(66, 23), cv::Point(66, 241), cv::Scalar(15, 15, 15), 2);
    cv::line(cyanChart, cv::Point(66, 241), cv::Point(862, 241), cv::Scalar(15, 15, 15), 2);
    cv::line(cyanChart, cv::Point(220, 143), cv::Point(220, 31), cv::Scalar(90, 45, 20), 2);
    cv::line(cyanChart, cv::Point(220, 31), cv::Point(650, 31), cv::Scalar(90, 45, 20), 2);
    cv::line(cyanChart, cv::Point(650, 31), cv::Point(655, 143), cv::Scalar(90, 45, 20), 2);
    cv::line(cyanChart, cv::Point(220, 143), cv::Point(655, 143), cv::Scalar(105, 115, 110), 2);

    cv::Rect detectedChart;
    assert(CurveExtractor::detectChartRegion(cyanChart, detectedChart));
    assert(detectedChart.x >= 60 && detectedChart.x <= 75);
    assert(detectedChart.y >= 15 && detectedChart.y <= 28);
    assert(detectedChart.y + detectedChart.height >= 230);
    assert(detectedChart.y + detectedChart.height <= 240);

    const QList<AutoDetectedParams> cyanDetected =
        CurveExtractor::autoDetectMultiParams(cyanChart, 400, true);
    assert(cyanDetected.size() == 2);
    assert(cyanDetected.at(0).centerY < 60);   // upper dark-blue trace
    assert(cyanDetected.at(1).centerY > 100 &&
           cyanDetected.at(1).centerY < 175); // lower gray trace

    cv::Mat redHsv(180, 300, CV_8UC3, cv::Scalar(0, 0, 255));
    cv::line(redHsv, cv::Point(20, 90), cv::Point(145, 90), cv::Scalar(179, 230, 220), 5);
    cv::line(redHsv, cv::Point(145, 90), cv::Point(280, 90), cv::Scalar(0, 230, 220), 5);
    cv::Mat redBgr;
    cv::cvtColor(redHsv, redBgr, cv::COLOR_HSV2BGR);
    const AutoDetectedParams singleRed = CurveExtractor::autoDetectParams(redBgr, 400, true);
    assert(singleRed.valid);
    assert(singleRed.hueMin > singleRed.hueMax);

    const QList<AutoDetectedParams> detected =
        CurveExtractor::autoDetectMultiParams(frame, 400, true);

    // The red trace crosses the hue seam but must remain one curve; nearby
    // orange and blue traces must remain distinct.
    assert(detected.size() == 3);
    bool foundWrappedRed = false;
    bool foundOrange = false;
    bool foundBlue = false;
    int redSatMin = -1;
    int orangeSatMin = -1;
    for (const AutoDetectedParams &p : detected)
    {
        assert(p.valid);
        if (p.hueMin > p.hueMax)
        {
            foundWrappedRed = true;
            redSatMin = p.satMin;
        }
        if (p.hueMin <= 130 && p.hueMax >= 90)
            foundBlue = true;
        if (p.hueMin <= 15 && p.hueMax >= 15)
        {
            foundOrange = true;
            orangeSatMin = p.satMin;
        }
    }
    assert(foundWrappedRed);
    assert(foundOrange);
    assert(foundBlue);
    assert(redSatMin > orangeSatMin);

    AnalysisConfig config;
    assert(CurveExtractor::extractFromFrame(cv::Mat(), 0, config).isEmpty());
    config.xMin = 0.0;
    config.xMax = 10.0;
    config.yMin = -5.0;
    config.yMax = 5.0;

    const cv::Rect chart(10, 20, 101, 51);
    const CurvePoint topLeft = CurveExtractor::mapPixelToData(10.0, 20.0, chart, config);
    const CurvePoint bottomRight = CurveExtractor::mapPixelToData(110.0, 70.0, chart, config);
    assert(std::abs(topLeft.xValue - config.xMin) < 1e-9);
    assert(std::abs(topLeft.yValue - config.yMax) < 1e-9);
    assert(std::abs(bottomRight.xValue - config.xMax) < 1e-9);
    assert(std::abs(bottomRight.yValue - config.yMin) < 1e-9);

    const CurvePoint invalid = CurveExtractor::mapPixelToData(
        10.0, 10.0, cv::Rect(0, 0, 0, 0), config);
    assert(std::isfinite(invalid.xValue));
    assert(std::isfinite(invalid.yValue));
    assert(invalid.xValue == config.xMin);
    assert(invalid.yValue == config.yMin);

    std::cout << "Curve extractor regression tests passed.\n";
    return 0;
}

#endif // USE_OPENCV
