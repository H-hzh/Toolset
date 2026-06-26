#ifndef CURVEEXTRACTOR_H
#define CURVEEXTRACTOR_H

#include <QList>
#include <QPointF>

#include "curvemodel.h"

#ifdef USE_OPENCV
#include <opencv2/core.hpp>
#endif

struct AutoDetectedParams
{
    int hueMin = 0;
    int hueMax = 30;
    int satMin = 100;
    int valMin = 100;
    int sampleInterval = 1;
    bool valid = false;
    int avgY = 0;       // 曲线平均Y坐标（用于多曲线分离）
    int centerY = 0;    // 曲线中心Y坐标
    QString maskPath;   // 曲线独立掩码文件路径（用于彩色背景模式）
};

class CurveExtractor
{
public:
#ifdef USE_OPENCV
    static QList<CurvePoint> extractFromFrame(const cv::Mat &frame,
                                              int frameIndex,
                                              const AnalysisConfig &config);

    // Extract multiple curves from a single frame, one per HSV range
    static QList<QList<CurvePoint>> extractMultiCurvesFromFrame(
        const cv::Mat &frame, int frameIndex,
        const QList<CurveHSVRange> &ranges,
        const AnalysisConfig &config);

    static bool detectChartRegion(const cv::Mat &frame, cv::Rect &chartRegion);

    static CurvePoint mapPixelToData(double pixelX, double pixelY,
                                     const cv::Rect &chartRegion,
                                     const AnalysisConfig &config);

    // Auto-detect HSV color range of the curve from the first frame
    static AutoDetectedParams autoDetectParams(const cv::Mat &frame, int totalFrames, bool useBgSuppression = true);

    // Auto-detect multiple curves by finding multiple peaks in hue histogram
    // sourcePath: 原始图片路径，调试图片保存到同目录下
    static QList<AutoDetectedParams> autoDetectMultiParams(const cv::Mat &frame, int totalFrames, bool useBgSuppression = true, const QString &sourcePath = QString());

    // 将自动检测到的曲线描在帧上并保存图片，返回保存路径
    static QString saveDetectedCurveImage(const cv::Mat &frame, const AutoDetectedParams &params,
                                          const QString &videoPath, bool useBgSuppression = true,
                                          const QString &tag = QString());

    // 多曲线版本：在同一帧上用不同颜色绘制所有检测到的曲线
    static QString saveDetectedCurveImage(const cv::Mat &frame, const QList<AutoDetectedParams> &paramsList,
                                          const QString &videoPath, bool useBgSuppression = true,
                                          const QString &tag = QString());

    // 基于灰度二值化提取曲线（适用于深色曲线在浅色背景上）
    static QList<CurvePoint> extractCurveByBinarization(const cv::Mat &frame, int frameIndex,
                                                        const AnalysisConfig &config);

private:
    static cv::Mat isolateCurvePixels(const cv::Mat &frame, const AnalysisConfig &config,
                                      const cv::Rect &chartRegion);
    // 灰度二值化生成曲线掩码
    static cv::Mat binarizeForCurve(const cv::Mat &frame, const cv::Rect &chartRegion,
                                    const cv::Mat &hsvMask = cv::Mat());
    static cv::Mat suppressBackground(const cv::Mat &frame, const cv::Rect &chartRegion);
    static void removeSmallComponents(cv::Mat &binaryMask, int minSize);
    static void removeAxisLines(cv::Mat &binaryMask, const cv::Rect &chartRegion);
    static QList<QPointF> traceCurveSubpixel(const cv::Mat &mask, const cv::Rect &chartRegion);
    static QList<QPointF> traceCurveFromMask(const cv::Mat &mask, const cv::Rect &chartRegion);

    // 彩色背景上的多曲线检测（基于灰度/亮度差异）
    static QList<AutoDetectedParams> detectCurvesOnColoredBackground(
        const cv::Mat &frame, const cv::Mat &gray, const cv::Mat &hsv,
        const cv::Rect &chartRegion, const cv::Rect &innerRegion,
        int totalFrames, const QString &debugDir, bool useBgSuppression);
#endif
};

#endif // CURVEEXTRACTOR_H
