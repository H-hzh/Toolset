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
    cv::line(hsv, cv::Point(25, 160), cv::Point(295, 160), cv::Scalar(110, 230, 220), 5);

    cv::Mat bgr;
    cv::cvtColor(hsv, bgr, cv::COLOR_HSV2BGR);
    return bgr;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    const cv::Mat frame = makeHueBoundaryAndBlueCurves();
    const QList<AutoDetectedParams> detected =
        CurveExtractor::autoDetectMultiParams(frame, 400, false);

    // The red trace crosses the hue seam but must remain one curve; the blue
    // trace must remain a second, distinct curve (not two red fragments).
    assert(detected.size() == 2);
    bool foundWrappedRed = false;
    bool foundBlue = false;
    for (const AutoDetectedParams &p : detected)
    {
        assert(p.valid);
        if (p.hueMin > p.hueMax)
            foundWrappedRed = true;
        if (p.hueMin <= 130 && p.hueMax >= 90)
            foundBlue = true;
    }
    assert(foundWrappedRed);
    assert(foundBlue);

    AnalysisConfig config;
    config.xMin = 0.0;
    config.xMax = 10.0;
    config.yMin = -5.0;
    config.yMax = 5.0;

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
