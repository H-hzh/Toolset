#include "curveextractor.h"

#ifdef USE_OPENCV

#include <QCoreApplication>
#include <opencv2/imgproc.hpp>
#ifdef NDEBUG
#undef NDEBUG
#endif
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

    cv::Mat redHsv(180, 300, CV_8UC3, cv::Scalar(0, 0, 255));
    cv::line(redHsv, cv::Point(20, 90), cv::Point(145, 90), cv::Scalar(179, 230, 220), 5);
    cv::line(redHsv, cv::Point(145, 90), cv::Point(280, 90), cv::Scalar(0, 230, 220), 5);
    cv::Mat redBgr;
    cv::cvtColor(redHsv, redBgr, cv::COLOR_HSV2BGR);
    const AutoDetectedParams singleRed = CurveExtractor::autoDetectParams(redBgr, 400, false);
    assert(singleRed.valid);
    assert(singleRed.hueMin > singleRed.hueMax);

    const QList<AutoDetectedParams> detected =
        CurveExtractor::autoDetectMultiParams(frame, 400, false);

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
