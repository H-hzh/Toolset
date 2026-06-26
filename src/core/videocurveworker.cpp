#include "videocurveworker.h"

#include "curveanalyzer.h"
#include "aiextractor.h"

#include <QImage>
#include <QSet>

#ifdef USE_OPENCV
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/videoio.hpp>
#include <opencv2/imgcodecs.hpp>
#include "curveextractor.h"
#include "../common/opencvhelper.h"
#endif

/**
 * @brief 判断给定路径是否为支持的图片文件（png/jpg/bmp/tiff/webp）
 * @param path 文件路径
 * @return 是图片文件返回true，否则返回false
 */
static bool isImageFile(const QString &path)
{
    static const QSet<QString> exts = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("bmp"), QStringLiteral("tiff"), QStringLiteral("tif"),
        QStringLiteral("webp")};
    QString ext = path.section(QLatin1Char('.'), -1).toLower();
    return exts.contains(ext);
}

/**
 * @brief 构造函数，初始化工作器并保存分析配置
 * @param config 分析配置参数，包含视频路径、HSV范围、采样间隔等
 * @param parent 父对象，用于Qt对象树管理
 */
VideoCurveWorker::VideoCurveWorker(const AnalysisConfig &config, QObject *parent)
    : QObject(parent), m_config(config), m_cancelRequested(0)
{
}

/**
 * @brief 主处理入口，遍历所有文件并根据类型（图片/视频）和模式（AI/OpenCV）分发到对应处理路径
 */
void VideoCurveWorker::process()
{
    const QStringList &videoPaths = m_config.videoPaths;
    const int totalVideos = videoPaths.size();

    for (int videoIdx = 0; videoIdx < totalVideos; ++videoIdx)
    {
        if (m_cancelRequested.loadAcquire())
        {
            break;
        }

        const QString &videoPath = videoPaths.at(videoIdx);
        emit progressChanged(videoIdx, totalVideos,
                             QStringLiteral("正在处理视频 %1/%2: %3")
                                 .arg(videoIdx + 1)
                                 .arg(totalVideos)
                                 .arg(videoPath.section(QLatin1Char('/'), -1)));

        AnalysisResult result;
        if (isImageFile(videoPath))
        {
            result = processOneImage(videoPath, videoIdx);
        }
        else if (m_config.useAiExtraction)
        {
            result = processOneVideoWithAI(videoPath, videoIdx);
        }
        else
        {
            result = processOneVideo(videoPath, videoIdx);
        }
        emit videoFinished(result);
    }

    emit progressChanged(totalVideos, totalVideos, QStringLiteral("全部处理完成"));
    emit allFinished();
}

/**
 * @brief OpenCV模式处理单个视频：自动检测HSV参数、逐帧按采样间隔提取曲线点、执行统计分析
 * @param videoPath 视频文件路径
 * @param videoIndex 视频在列表中的索引，用于日志标识
 * @return 分析结果，包含曲线数据、统计指标、趋势和周期性分析
 */
AnalysisResult VideoCurveWorker::processOneVideo(const QString &videoPath, int videoIndex)
{
    AnalysisResult result;
    result.videoPath = videoPath;

#ifdef USE_OPENCV
    cv::VideoCapture capture(videoPath.toStdString());
    if (!capture.isOpened())
    {
        result.success = false;
        result.errorMessage = QStringLiteral("无法打开视频文件：%1").arg(videoPath);
        return result;
    }

    const int totalFrames = static_cast<int>(capture.get(cv::CAP_PROP_FRAME_COUNT));
    const double fps = capture.get(cv::CAP_PROP_FPS);

    // Auto-detect parameters if enabled
    AnalysisConfig effectiveConfig = m_config;

    // Initialize curveRanges from old scalar fields if empty
    if (effectiveConfig.curveRanges.isEmpty())
    {
        CurveHSVRange single;
        single.label = QStringLiteral("曲线1");
        single.hueMin = effectiveConfig.curveHueMin;
        single.hueMax = effectiveConfig.curveHueMax;
        single.satMin = effectiveConfig.curveSatMin;
        single.valMin = effectiveConfig.curveValMin;
        effectiveConfig.curveRanges.append(single);
    }

    if (m_config.autoDetectHsv || m_config.autoDetectInterval)
    {
        cv::Mat firstFrame;
        capture >> firstFrame;
        if (!firstFrame.empty())
        {
            if (m_config.autoDetectHsv && effectiveConfig.curveRanges.size() <= 1)
            {
                // Auto-detect all curves from hue histogram peaks
                QList<AutoDetectedParams> detectedList =
                    CurveExtractor::autoDetectMultiParams(firstFrame, totalFrames, effectiveConfig.enableBackgroundSuppression, videoPath);

                if (!detectedList.isEmpty())
                {
                    // Save visualization for all detected curves
                    QString savedPath = CurveExtractor::saveDetectedCurveImage(
                        firstFrame, detectedList, videoPath, effectiveConfig.enableBackgroundSuppression);
                    if (!savedPath.isEmpty())
                    {
                        emit logMessage(QStringLiteral("[视频 %1] 曲线检测结果已保存: %2")
                                            .arg(videoIndex + 1)
                                            .arg(savedPath));
                    }

                    // Build curve ranges from detected peaks
                    effectiveConfig.curveRanges.clear();
                    QList<CurveHSVRange> detectedRanges;
                    for (int i = 0; i < detectedList.size(); ++i)
                    {
                        const AutoDetectedParams &d = detectedList[i];
                        CurveHSVRange range;
                        range.label = QStringLiteral("曲线%1").arg(i + 1);
                        range.hueMin = d.hueMin;
                        range.hueMax = d.hueMax;
                        range.satMin = d.satMin;
                        range.valMin = d.valMin;
                        effectiveConfig.curveRanges.append(range);
                        detectedRanges.append(range);

                        emit logMessage(QStringLiteral("[视频 %1] 检测曲线%2 HSV: H[%3-%4] S[%5-255] V[%6-255]")
                                            .arg(videoIndex + 1)
                                            .arg(i + 1)
                                            .arg(d.hueMin)
                                            .arg(d.hueMax)
                                            .arg(d.satMin)
                                            .arg(d.valMin));
                    }

                    // Also fill legacy fields from first curve
                    effectiveConfig.curveHueMin = detectedList[0].hueMin;
                    effectiveConfig.curveHueMax = detectedList[0].hueMax;
                    effectiveConfig.curveSatMin = detectedList[0].satMin;
                    effectiveConfig.curveValMin = detectedList[0].valMin;

                    // Emit signal so UI can populate curve rows
                    int sampleInterval = detectedList[0].sampleInterval;
                    emit curvesDetected(detectedRanges, sampleInterval);

                    if (m_config.autoDetectInterval)
                    {
                        effectiveConfig.sampleFrameInterval = sampleInterval;
                    }
                }
                else
                {
                    emit logMessage(QStringLiteral("[视频 %1] 自动检测失败，使用手动参数").arg(videoIndex + 1));
                }
            }
            else if (m_config.autoDetectInterval)
            {
                // Only auto-detect interval, use manual HSV
                AutoDetectedParams detected = CurveExtractor::autoDetectParams(firstFrame, totalFrames, effectiveConfig.enableBackgroundSuppression);
                if (detected.valid)
                {
                    effectiveConfig.sampleFrameInterval = detected.sampleInterval;
                    emit logMessage(QStringLiteral("[视频 %1] 自动检测采样间隔: %2")
                                        .arg(videoIndex + 1)
                                        .arg(detected.sampleInterval));
                }
            }
        }
        capture.set(cv::CAP_PROP_POS_FRAMES, 0);
    }

    // 始终保存第一帧的背景抑制调试图（无论是否使用自动检测）
    {
        cv::Mat debugFrame;
        capture >> debugFrame;
        capture.set(cv::CAP_PROP_POS_FRAMES, 0);
        if (!debugFrame.empty())
        {
            AutoDetectedParams debugParams;
            debugParams.hueMin = effectiveConfig.curveHueMin;
            debugParams.hueMax = effectiveConfig.curveHueMax;
            debugParams.satMin = effectiveConfig.curveSatMin;
            debugParams.valMin = effectiveConfig.curveValMin;
            debugParams.valid = true;
            QString savedPath = CurveExtractor::saveDetectedCurveImage(
                debugFrame, debugParams, videoPath, effectiveConfig.enableBackgroundSuppression);
            if (!savedPath.isEmpty())
            {
                emit logMessage(QStringLiteral("[视频 %1] 背景抑制调试图已保存: %2")
                                    .arg(videoIndex + 1)
                                    .arg(savedPath));
            }
        }
    }

    // 如果启用了参数扫，基于第一帧对若干 S/V/bg 组合生成对比图
    if (effectiveConfig.doParameterSweep)
    {
        cv::Mat firstFrame;
        capture >> firstFrame;
        capture.set(cv::CAP_PROP_POS_FRAMES, 0);
        if (!firstFrame.empty())
        {
            // 基础 H 范围来自 effectiveConfig 的第一个曲线
            int baseHMin = effectiveConfig.curveRanges[0].hueMin;
            int baseHMax = effectiveConfig.curveRanges[0].hueMax;

            QList<int> satList = {20, 30, 50};
            QList<int> valList = {15, 30, 60};
            QList<bool> bgList = {true, false};

            for (bool bgOn : bgList)
            {
                for (int s : satList)
                {
                    for (int v : valList)
                    {
                        AutoDetectedParams p;
                        p.hueMin = baseHMin;
                        p.hueMax = baseHMax;
                        p.satMin = s;
                        p.valMin = v;
                        p.valid = true;
                        QString tag = QStringLiteral("bg%1_s%2_v%3").arg(bgOn ? "on" : "off").arg(s).arg(v);
                        QString out = CurveExtractor::saveDetectedCurveImage(firstFrame, p, videoPath, bgOn, tag);
                        if (!out.isEmpty())
                        {
                            emit logMessage(QStringLiteral("[视频 %1] 参数扫保存: %2").arg(videoIndex + 1).arg(out));
                        }
                    }
                }
            }
        }
    }

    const int interval = qMax(1, effectiveConfig.sampleFrameInterval);

    emit logMessage(QStringLiteral("[视频 %1] 总帧数: %2, FPS: %3, 采样间隔: %4")
                        .arg(videoIndex + 1)
                        .arg(totalFrames)
                        .arg(fps, 0, 'f', 1)
                        .arg(interval));

    const int curveCount = effectiveConfig.curveRanges.size();
    QList<QList<CurvePoint>> allPointsPerCurve;
    for (int i = 0; i < curveCount; ++i)
    {
        allPointsPerCurve.append(QList<CurvePoint>());
    }

    int processedFrames = 0;
    int frameIndex = 0;

    cv::Mat frame;
    while (capture.read(frame))
    {
        if (m_cancelRequested.loadAcquire())
        {
            break;
        }

        if (frameIndex % interval == 0)
        {
            if (effectiveConfig.curveRanges.size() > 1)
            {
                QList<QList<CurvePoint>> frameResults =
                    CurveExtractor::extractMultiCurvesFromFrame(
                        frame, frameIndex, effectiveConfig.curveRanges, effectiveConfig);
                for (int i = 0; i < frameResults.size() && i < curveCount; ++i)
                {
                    allPointsPerCurve[i].append(frameResults[i]);
                }
            }
            else
            {
                QList<CurvePoint> framePoints;
                if (effectiveConfig.enableBinarization)
                {
                    framePoints = CurveExtractor::extractCurveByBinarization(
                        frame, frameIndex, effectiveConfig);
                }
                else
                {
                    framePoints = CurveExtractor::extractFromFrame(
                        frame, frameIndex, effectiveConfig);
                }
                for (CurvePoint &pt : framePoints)
                {
                    pt.frameIndex = frameIndex;
                    allPointsPerCurve[0].append(pt);
                }
            }

            processedFrames++;

            if (processedFrames % 10 == 0)
            {
                emit progressChanged(videoIndex, videoPaths().size(),
                                     QStringLiteral("视频 %1: 已处理 %2 帧")
                                         .arg(videoIndex + 1)
                                         .arg(processedFrames));
            }
        }

        frameIndex++;
    }

    capture.release();

    // Check if any curve has data
    bool hasAnyData = false;
    for (const auto &pts : allPointsPerCurve)
    {
        if (!pts.isEmpty())
        {
            hasAnyData = true;
            break;
        }
    }
    if (!hasAnyData)
    {
        result.success = false;
        result.errorMessage = QStringLiteral("未能从视频中提取到曲线数据，请检查HSV颜色范围设置。");
        result.totalFramesProcessed = processedFrames;
        return result;
    }

    result.totalFramesProcessed = processedFrames;

    if (effectiveConfig.curveRanges.size() > 1)
    {
        // Multi-curve: merge and analyze each curve independently
        for (int i = 0; i < curveCount; ++i)
        {
            result.curveLabels.append(effectiveConfig.curveRanges[i].label);
            if (allPointsPerCurve[i].isEmpty())
            {
                result.multiCurvePoints.append(QList<CurvePoint>());
                result.multiStatistics.append(CurveStatistics());
                result.multiTrend.append(TrendResult());
                result.multiPeriodicity.append(PeriodicityResult());
                continue;
            }
            QList<CurvePoint> merged = mergePoints(allPointsPerCurve[i]);
            result.multiCurvePoints.append(merged);
            CurveStatistics stats = CurveAnalyzer::computeStatistics(merged);
            result.multiStatistics.append(stats);
            result.multiTrend.append(
                CurveAnalyzer::analyzeTrend(merged, m_config.trendSmoothingWindow));
            result.multiPeriodicity.append(
                CurveAnalyzer::analyzePeriodicity(merged, m_config.peakThreshold));
        }
        result.success = true;
    }
    else
    {
        // Single curve: use legacy path
        result.curvePoints = mergePoints(allPointsPerCurve[0]);
        result = runAnalysis(result);
    }

#else
    Q_UNUSED(videoPath)
    Q_UNUSED(videoIndex)
    result.success = false;
    result.errorMessage = QStringLiteral("OpenCV 未启用，无法处理视频。请在编译时定义 USE_OPENCV。");
#endif

    return result;
}

/**
 * @brief AI模式处理单个视频，调用AIExtractor从视频中提取曲线点并执行统计分析
 * @param videoPath 视频文件路径
 * @param videoIndex 视频在列表中的索引，用于日志标识
 * @return 分析结果，包含曲线数据、统计指标、趋势和周期性分析
 */
AnalysisResult VideoCurveWorker::processOneVideoWithAI(const QString &videoPath, int videoIndex)
{
    AnalysisResult result;
    result.videoPath = videoPath;

    emit logMessage(QStringLiteral("[视频 %1] AI视频模式: %2")
                        .arg(videoIndex + 1)
                        .arg(videoPath.section(QLatin1Char('/'), -1)));

    AIExtractor aiExtractor;
    connect(&aiExtractor, &AIExtractor::logMessage, this, &VideoCurveWorker::logMessage);

    QList<CurvePoint> allPoints = aiExtractor.extractFromVideo(videoPath, m_config);

    if (m_cancelRequested.loadAcquire())
    {
        result.success = false;
        result.errorMessage = QStringLiteral("已取消");
        return result;
    }

    if (allPoints.isEmpty())
    {
        result.success = false;
        result.errorMessage = QStringLiteral("AI未能从视频中提取到曲线数据，请检查API配置和视频内容。");
        return result;
    }

    result.curvePoints = mergePoints(allPoints);
    result.totalFramesProcessed = 1;
    result = runAnalysis(result);

    return result;
}

/**
 * @brief 处理单张静态图片，AI模式使用QImage调用AI API，OpenCV模式使用cv::imread进行HSV提取
 * @param imagePath 图片文件路径
 * @param imageIndex 图片在列表中的索引，用于日志标识
 * @return 分析结果，包含曲线数据、统计指标、趋势和周期性分析
 */
AnalysisResult VideoCurveWorker::processOneImage(const QString &imagePath, int imageIndex)
{
    AnalysisResult result;
    result.videoPath = imagePath;

    emit logMessage(QStringLiteral("[图片 %1] 正在处理: %2")
                        .arg(imageIndex + 1)
                        .arg(imagePath.section(QLatin1Char('/'), -1)));

    if (m_config.useAiExtraction)
    {
        // AI mode: load image with QImage and send to AI API
        QImage image(imagePath);
        if (image.isNull())
        {
            result.success = false;
            result.errorMessage = QStringLiteral("无法加载图片文件：%1").arg(imagePath);
            return result;
        }

        AIExtractor aiExtractor;
        connect(&aiExtractor, &AIExtractor::logMessage, this, &VideoCurveWorker::logMessage);

        QList<CurvePoint> points = aiExtractor.extractFromFrame(image, 0, m_config);

        if (m_cancelRequested.loadAcquire())
        {
            result.success = false;
            result.errorMessage = QStringLiteral("已取消");
            return result;
        }

        if (points.isEmpty())
        {
            result.success = false;
            result.errorMessage = QStringLiteral("AI未能从图片中提取到曲线数据，请检查API配置和图片内容。");
            return result;
        }

        result.curvePoints = mergePoints(points);
        result.totalFramesProcessed = 1;
        result = runAnalysis(result);
    }
    else
    {
#ifdef USE_OPENCV
        // OpenCV mode: load image with cv::imread
        cv::Mat frame = cv::imread(imagePath.toStdString(), cv::IMREAD_COLOR);
        if (frame.empty())
        {
            result.success = false;
            result.errorMessage = QStringLiteral("无法加载图片文件：%1").arg(imagePath);
            return result;
        }

        emit logMessage(QStringLiteral("[图片 %1] 尺寸: %2x%3")
                            .arg(imageIndex + 1)
                            .arg(frame.cols)
                            .arg(frame.rows));

        // Build effective config with curve ranges
        AnalysisConfig effectiveConfig = m_config;
        if (effectiveConfig.curveRanges.isEmpty())
        {
            CurveHSVRange single;
            single.label = QStringLiteral("曲线1");
            single.hueMin = effectiveConfig.curveHueMin;
            single.hueMax = effectiveConfig.curveHueMax;
            single.satMin = effectiveConfig.curveSatMin;
            single.valMin = effectiveConfig.curveValMin;
            effectiveConfig.curveRanges.append(single);
        }

        // Auto-detect HSV if enabled
        if (m_config.autoDetectHsv && effectiveConfig.curveRanges.size() <= 1)
        {
            QList<AutoDetectedParams> detectedList =
                CurveExtractor::autoDetectMultiParams(frame, 1, effectiveConfig.enableBackgroundSuppression, imagePath);

            if (!detectedList.isEmpty())
            {
                // Save visualization for all detected curves
                QString savedPath = CurveExtractor::saveDetectedCurveImage(
                    frame, detectedList, imagePath, effectiveConfig.enableBackgroundSuppression);
                if (!savedPath.isEmpty())
                {
                    emit logMessage(QStringLiteral("[图片 %1] 曲线检测结果已保存: %2")
                                        .arg(imageIndex + 1)
                                        .arg(savedPath));
                }

                effectiveConfig.curveRanges.clear();
                QList<CurveHSVRange> detectedRanges;
                for (int i = 0; i < detectedList.size(); ++i)
                {
                    const AutoDetectedParams &d = detectedList[i];
                    CurveHSVRange range;
                    range.label = QStringLiteral("曲线%1").arg(i + 1);
                    range.hueMin = d.hueMin;
                    range.hueMax = d.hueMax;
                    range.satMin = d.satMin;
                    range.valMin = d.valMin;
                    effectiveConfig.curveRanges.append(range);
                    detectedRanges.append(range);

                    emit logMessage(QStringLiteral("[图片 %1] 检测曲线%2 HSV: H[%3-%4] S[%5-255] V[%6-255]")
                                        .arg(imageIndex + 1)
                                        .arg(i + 1)
                                        .arg(d.hueMin)
                                        .arg(d.hueMax)
                                        .arg(d.satMin)
                                        .arg(d.valMin));
                }

                effectiveConfig.curveHueMin = detectedList[0].hueMin;
                effectiveConfig.curveHueMax = detectedList[0].hueMax;
                effectiveConfig.curveSatMin = detectedList[0].satMin;
                effectiveConfig.curveValMin = detectedList[0].valMin;

                emit curvesDetected(detectedRanges, 1);
            }
            else
            {
                emit logMessage(QStringLiteral("[图片 %1] 自动检测失败，使用手动参数").arg(imageIndex + 1));
            }
        }

        // 始终保存背景抑制调试图（无论是否使用自动检测）
        {
            AutoDetectedParams debugParams;
            debugParams.hueMin = effectiveConfig.curveHueMin;
            debugParams.hueMax = effectiveConfig.curveHueMax;
            debugParams.satMin = effectiveConfig.curveSatMin;
            debugParams.valMin = effectiveConfig.curveValMin;
            debugParams.valid = true;
            QString savedPath = CurveExtractor::saveDetectedCurveImage(
                frame, debugParams, imagePath, effectiveConfig.enableBackgroundSuppression);
            if (!savedPath.isEmpty())
            {
                emit logMessage(QStringLiteral("[图片 %1] 背景抑制调试图已保存: %2")
                                    .arg(imageIndex + 1)
                                    .arg(savedPath));
            }
        }

        // 如果启用了参数扫，为图片生成参数对比图
        if (effectiveConfig.doParameterSweep)
        {
            // 基础 H 范围来自 effectiveConfig 的第一个曲线
            int baseHMin = effectiveConfig.curveRanges[0].hueMin;
            int baseHMax = effectiveConfig.curveRanges[0].hueMax;

            QList<int> satList = {20, 30, 50};
            QList<int> valList = {15, 30, 60};
            QList<bool> bgList = {true, false};

            for (bool bgOn : bgList)
            {
                for (int s : satList)
                {
                    for (int v : valList)
                    {
                        AutoDetectedParams p;
                        p.hueMin = baseHMin;
                        p.hueMax = baseHMax;
                        p.satMin = s;
                        p.valMin = v;
                        p.valid = true;
                        QString tag = QStringLiteral("bg%1_s%2_v%3").arg(bgOn ? "on" : "off").arg(s).arg(v);
                        QString out = CurveExtractor::saveDetectedCurveImage(frame, p, imagePath, bgOn, tag);
                        if (!out.isEmpty())
                        {
                            emit logMessage(QStringLiteral("[图片 %1] 参数扫保存: %2").arg(imageIndex + 1).arg(out));
                        }
                    }
                }
            }
        }

        // Extract curves
        const int curveCount = effectiveConfig.curveRanges.size();
        if (curveCount > 1)
        {
            QList<QList<CurvePoint>> frameResults =
                CurveExtractor::extractMultiCurvesFromFrame(
                    frame, 0, effectiveConfig.curveRanges, effectiveConfig);

            bool hasAnyData = false;
            for (const auto &pts : frameResults)
            {
                if (!pts.isEmpty())
                {
                    hasAnyData = true;
                    break;
                }
            }
            if (!hasAnyData)
            {
                result.success = false;
                result.errorMessage = QStringLiteral("未能从图片中提取到曲线数据，请检查HSV颜色范围设置。");
                result.totalFramesProcessed = 1;
                return result;
            }

            result.totalFramesProcessed = 1;
            for (int i = 0; i < curveCount; ++i)
            {
                result.curveLabels.append(effectiveConfig.curveRanges[i].label);
                if (frameResults[i].isEmpty())
                {
                    result.multiCurvePoints.append(QList<CurvePoint>());
                    result.multiStatistics.append(CurveStatistics());
                    result.multiTrend.append(TrendResult());
                    result.multiPeriodicity.append(PeriodicityResult());
                    continue;
                }
                QList<CurvePoint> merged = mergePoints(frameResults[i]);
                result.multiCurvePoints.append(merged);
                CurveStatistics stats = CurveAnalyzer::computeStatistics(merged);
                result.multiStatistics.append(stats);
                result.multiTrend.append(
                    CurveAnalyzer::analyzeTrend(merged, m_config.trendSmoothingWindow));
                result.multiPeriodicity.append(
                    CurveAnalyzer::analyzePeriodicity(merged, m_config.peakThreshold));
            }
            result.success = true;
        }
        else
        {
            QList<CurvePoint> framePoints = CurveExtractor::extractFromFrame(
                frame, 0, effectiveConfig);
            for (CurvePoint &pt : framePoints)
            {
                pt.frameIndex = 0;
            }

            if (framePoints.isEmpty())
            {
                result.success = false;
                result.errorMessage = QStringLiteral("未能从图片中提取到曲线数据，请检查HSV颜色范围设置。");
                result.totalFramesProcessed = 1;
                return result;
            }

            result.curvePoints = mergePoints(framePoints);
            result.totalFramesProcessed = 1;
            result = runAnalysis(result);
        }
#else
        Q_UNUSED(imagePath)
        Q_UNUSED(imageIndex)
        result.success = false;
        result.errorMessage = QStringLiteral("OpenCV 未启用，无法处理图片。请在编译时定义 USE_OPENCV。");
#endif
    }

    return result;
}

/**
 * @brief 合并曲线点：按x值排序后，对相同x值（容差0.001）的点取y均值
 * @param allPoints 待合并的原始曲线点列表
 * @return 合并后的曲线点列表
 */
QList<CurvePoint> VideoCurveWorker::mergePoints(const QList<CurvePoint> &allPoints)
{
    if (allPoints.isEmpty())
    {
        return {};
    }

    // Sort by x value
    QList<CurvePoint> sorted = allPoints;
    std::sort(sorted.begin(), sorted.end(),
              [](const CurvePoint &a, const CurvePoint &b)
              {
                  return a.xValue < b.xValue;
              });

    // Merge points with same x value (average y)
    QList<CurvePoint> mergedPoints;
    QList<CurvePoint> currentGroup;
    currentGroup.append(sorted.first());

    for (int i = 1; i < sorted.size(); ++i)
    {
        if (qAbs(sorted[i].xValue - currentGroup.last().xValue) < 0.001)
        {
            currentGroup.append(sorted[i]);
        }
        else
        {
            CurvePoint avg;
            avg.xValue = currentGroup.first().xValue;
            avg.frameIndex = currentGroup.first().frameIndex;
            double sumY = 0;
            for (const CurvePoint &p : currentGroup)
            {
                sumY += p.yValue;
            }
            avg.yValue = sumY / currentGroup.size();
            mergedPoints.append(avg);
            currentGroup.clear();
            currentGroup.append(sorted[i]);
        }
    }
    if (!currentGroup.isEmpty())
    {
        CurvePoint avg;
        avg.xValue = currentGroup.first().xValue;
        avg.frameIndex = currentGroup.first().frameIndex;
        double sumY = 0;
        for (const CurvePoint &p : currentGroup)
        {
            sumY += p.yValue;
        }
        avg.yValue = sumY / currentGroup.size();
        mergedPoints.append(avg);
    }

    return mergedPoints;
}

/**
 * @brief 对曲线数据执行三项分析：统计指标计算、趋势分析、周期性检测
 * @param result 包含曲线点数据的分析结果对象，函数会填充其中的统计、趋势和周期性字段
 * @return 填充完成的分析结果
 */
AnalysisResult VideoCurveWorker::runAnalysis(AnalysisResult result)
{
    result.statistics = CurveAnalyzer::computeStatistics(result.curvePoints);
    result.trend = CurveAnalyzer::analyzeTrend(result.curvePoints, m_config.trendSmoothingWindow);
    result.periodicity = CurveAnalyzer::analyzePeriodicity(result.curvePoints, m_config.peakThreshold);
    result.success = true;

    emit logMessage(QStringLiteral("分析完成: %1 个数据点, 波动范围: %2")
                        .arg(result.curvePoints.size())
                        .arg(result.statistics.fluctuationRange, 0, 'f', 4));

    return result;
}

/**
 * @brief 获取当前配置中的视频/图片文件路径列表
 * @return 文件路径列表
 */
QStringList VideoCurveWorker::videoPaths() const
{
    return m_config.videoPaths;
}

/**
 * @brief 请求取消当前处理任务，通过原子标志位实现协作式取消
 */
void VideoCurveWorker::requestCancel()
{
    m_cancelRequested.storeRelease(1);
}
