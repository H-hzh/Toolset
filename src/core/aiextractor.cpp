#include "aiextractor.h"

#include <QBuffer>
#include <QByteArray>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <cmath>

#ifdef USE_OPENCV
#include <opencv2/core.hpp>
#include <opencv2/videoio.hpp>
#endif

/**
 * @brief 构造函数
 * @param parent 父对象指针，用于 Qt 对象树管理
 */
AIExtractor::AIExtractor(QObject *parent)
    : QObject(parent)
    , m_cancelled(false)
{
}

/**
 * @brief 从单帧图像中提取曲线数据（同步阻塞）
 *
 * 将图片转为 Base64 -> 构建 prompt -> 发送 API 请求 -> 解析 JSON 响应得到数据点。
 * 使用 QEventLoop 同步等待网络响应，支持取消（cancelRequested）和 60 秒超时。
 *
 * @param frameImage 待分析的 QImage 图像帧
 * @param frameIndex 帧序号，用于日志标识和数据点标记
 * @param config     分析配置（包含 API 地址、密钥、模型名称等）
 * @return 从 AI 响应中解析出的曲线数据点列表；若 API 配置不完整、请求失败或解析失败则返回空列表
 */
QList<CurvePoint> AIExtractor::extractFromFrame(const QImage &frameImage,
                                                  int frameIndex,
                                                  const AnalysisConfig &config)
{
    QList<CurvePoint> points;
    m_cancelled = false;

    if (config.aiApiEndpoint.isEmpty() || config.aiApiKey.isEmpty()) {
        emit logMessage(QStringLiteral("[AI] API 配置不完整，跳过AI分析"));
        return points;
    }

    QString base64 = imageToBase64(frameImage);
    QString prompt = buildPrompt(config);
    QJsonObject payload = buildRequestPayload(base64, prompt, config.aiModelName);

    QNetworkRequest request(QUrl(config.aiApiEndpoint));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Authorization", QByteArray("Bearer ") + config.aiApiKey.toUtf8());

    QJsonDocument doc(payload);
    QByteArray requestData = doc.toJson(QJsonDocument::Compact);

    emit logMessage(QStringLiteral("[AI] 正在发送帧 %1 到 AI 服务...").arg(frameIndex));

    QNetworkReply *reply = m_networkManager.post(request, requestData);

    // Use event loop to wait synchronously (we're on worker thread)
    QEventLoop loop;
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    connect(this, &AIExtractor::cancelRequested, &loop, &QEventLoop::quit);

    // Timeout after 60 seconds
    QTimer::singleShot(60000, &loop, &QEventLoop::quit);
    loop.exec();

    if (m_cancelled) {
        reply->abort();
        reply->deleteLater();
        emit logMessage(QStringLiteral("[AI] 已取消"));
        return points;
    }

    int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    emit logMessage(QStringLiteral("[AI] HTTP 状态码: %1").arg(statusCode));

    if (reply->error() != QNetworkReply::NoError) {
        emit logMessage(QStringLiteral("[AI] 请求失败: %1").arg(reply->errorString()));
        QByteArray errData = reply->readAll();
        if (!errData.isEmpty()) {
            emit logMessage(QStringLiteral("[AI] 错误响应: %1")
                                .arg(QString::fromUtf8(errData).left(500)));
        }
        reply->deleteLater();
        return points;
    }

    QByteArray responseData = reply->readAll();
    reply->deleteLater();

    QJsonDocument responseDoc = QJsonDocument::fromJson(responseData);
    QJsonObject responseObj = responseDoc.object();

    if (responseObj.contains(QStringLiteral("error"))) {
        QJsonObject errorObj = responseObj.value(QStringLiteral("error")).toObject();
        QString errMsg = errorObj.value(QStringLiteral("message")).toString();
        emit logMessage(QStringLiteral("[AI] API 错误: %1").arg(errMsg));
        return points;
    }

    QString content;
    if (responseObj.contains(QStringLiteral("choices"))) {
        QJsonArray choices = responseObj.value(QStringLiteral("choices")).toArray();
        if (!choices.isEmpty()) {
            QJsonObject choice = choices.first().toObject();
            QJsonObject message = choice.value(QStringLiteral("message")).toObject();
            content = message.value(QStringLiteral("content")).toString();
        }
    }

    if (content.isEmpty()) {
        emit logMessage(QStringLiteral("[AI] 响应内容为空"));
        emit logMessage(QStringLiteral("[AI] 完整响应: %1")
                            .arg(QString::fromUtf8(responseData).left(500)));
        return points;
    }

    emit logMessage(QStringLiteral("[AI] 帧 %1 原始响应: %2")
                        .arg(frameIndex)
                        .arg(content.left(500)));

    points = parseAiResponse(content);

    // Set frame index for all points
    for (CurvePoint &pt : points) {
        pt.frameIndex = frameIndex;
    }

    emit logMessage(QStringLiteral("[AI] 帧 %1 解析完成，提取到 %2 个数据点")
                        .arg(frameIndex)
                        .arg(points.size()));

    if (!points.isEmpty()) {
        emit logMessage(QStringLiteral("[AI] 帧 %1 首个点: x=%2, y=%3; 末个点: x=%4, y=%5")
                            .arg(frameIndex)
                            .arg(points.first().xValue, 0, 'f', 4)
                            .arg(points.first().yValue, 0, 'f', 4)
                            .arg(points.last().xValue, 0, 'f', 4)
                            .arg(points.last().yValue, 0, 'f', 4));
    }

    return points;
}

/**
 * @brief 从整个视频文件中提取曲线数据（同步阻塞）
 *
 * 读取视频文件并编码为 Base64，根据文件大小判断是否需要拆分：
 * 若 Base64 不超过 50MB 则直接发送，否则调用 splitAndSendVideo 分段发送。
 *
 * @param videoPath 视频文件路径
 * @param config    分析配置（包含 API 地址、密钥、模型名称等）
 * @return 从 AI 响应中解析出的曲线数据点列表，结果按 x 值排序
 */
QList<CurvePoint> AIExtractor::extractFromVideo(const QString &videoPath,
                                                  const AnalysisConfig &config)
{
    QList<CurvePoint> points;
    m_cancelled = false;

    if (config.aiApiEndpoint.isEmpty() || config.aiApiKey.isEmpty()) {
        emit logMessage(QStringLiteral("[AI] API 配置不完整，跳过AI分析"));
        return points;
    }

    emit logMessage(QStringLiteral("[AI] 正在读取视频文件: %1").arg(videoPath));

    // Read video file
    QFile file(videoPath);
    if (!file.open(QIODevice::ReadOnly)) {
        emit logMessage(QStringLiteral("[AI] 视频文件读取失败"));
        return points;
    }
    qint64 rawSize = file.size();
    file.close();

    // Base64 size = raw * 4/3, limit is 50MB
    const qint64 base64Limit = 50 * 1024 * 1024; // 50MB
    qint64 estimatedBase64Size = rawSize * 4 / 3 + 4;

    if (estimatedBase64Size <= base64Limit) {
        // Under limit, send directly
        emit logMessage(QStringLiteral("[AI] 视频大小: %1 MB, base64: %2 MB, 无需拆分")
                            .arg(rawSize / 1024.0 / 1024.0, 0, 'f', 2)
                            .arg(estimatedBase64Size / 1024.0 / 1024.0, 0, 'f', 2));
        points = sendVideoToApi(videoPath, config, 1, 1);
    } else {
        // Over limit, need to split
        int segments = static_cast<int>(std::ceil(static_cast<double>(estimatedBase64Size) / base64Limit));
        emit logMessage(QStringLiteral("[AI] 视频过大 (%1 MB), 将拆分为 %2 段发送")
                            .arg(rawSize / 1024.0 / 1024.0, 0, 'f', 2)
                            .arg(segments));
        points = splitAndSendVideo(videoPath, config, segments);
    }

    emit logMessage(QStringLiteral("[AI] 视频分析完成，共提取 %1 个数据点").arg(points.size()));

    if (!points.isEmpty()) {
        std::sort(points.begin(), points.end(),
                  [](const CurvePoint &a, const CurvePoint &b) { return a.xValue < b.xValue; });
        emit logMessage(QStringLiteral("[AI] 首个点: x=%1, y=%2; 末个点: x=%3, y=%4")
                            .arg(points.first().xValue, 0, 'f', 4)
                            .arg(points.first().yValue, 0, 'f', 4)
                            .arg(points.last().xValue, 0, 'f', 4)
                            .arg(points.last().yValue, 0, 'f', 4));
    }

    return points;
}

/**
 * @brief 将过大视频拆分为多段并逐段发送至 AI API
 *
 * 当视频 Base64 编码超过 50MB 限制时，使用 OpenCV 按帧段拆分为多个临时视频文件，
 * 逐段调用 sendVideoToApi 发送并合并各段结果。需要 OpenCV 支持（USE_OPENCV 宏）。
 *
 * @param videoPath 视频文件路径
 * @param config    分析配置
 * @param segments  拆分的段数
 * @return 合并各段结果后的曲线数据点列表
 */
QList<CurvePoint> AIExtractor::splitAndSendVideo(const QString &videoPath,
                                                   const AnalysisConfig &config,
                                                   int segments)
{
    QList<CurvePoint> allPoints;

#ifdef USE_OPENCV
    cv::VideoCapture capture(videoPath.toStdString());
    if (!capture.isOpened()) {
        emit logMessage(QStringLiteral("[AI] 无法打开视频进行拆分"));
        return allPoints;
    }

    int totalFrames = static_cast<int>(capture.get(cv::CAP_PROP_FRAME_COUNT));
    double fps = capture.get(cv::CAP_PROP_FPS);
    int frameW = static_cast<int>(capture.get(cv::CAP_PROP_FRAME_WIDTH));
    int frameH = static_cast<int>(capture.get(cv::CAP_PROP_FRAME_HEIGHT));

    int framesPerSegment = totalFrames / segments;

    QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        emit logMessage(QStringLiteral("[AI] 无法创建临时目录"));
        capture.release();
        return allPoints;
    }

    for (int seg = 0; seg < segments; ++seg) {
        if (m_cancelled) break;

        int startFrame = seg * framesPerSegment;
        int endFrame = (seg == segments - 1) ? totalFrames : (seg + 1) * framesPerSegment;

        // Write segment to temp file
        QString segPath = tempDir.path() + QStringLiteral("/segment_%1.mp4").arg(seg);
        cv::VideoWriter writer(segPath.toStdString(),
                               cv::VideoWriter::fourcc('m', 'p', '4', 'v'),
                               fps, cv::Size(frameW, frameH));

        if (!writer.isOpened()) {
            emit logMessage(QStringLiteral("[AI] 无法创建视频片段 %1").arg(seg + 1));
            continue;
        }

        capture.set(cv::CAP_PROP_POS_FRAMES, startFrame);
        cv::Mat frame;
        for (int i = startFrame; i < endFrame; ++i) {
            if (!capture.read(frame)) break;
            writer.write(frame);
        }
        writer.release();

        emit logMessage(QStringLiteral("[AI] 发送片段 %1/%2 (帧 %3-%4)")
                            .arg(seg + 1).arg(segments)
                            .arg(startFrame).arg(endFrame - 1));

        QList<CurvePoint> segPoints = sendVideoToApi(segPath, config, seg + 1, segments);
        allPoints.append(segPoints);
    }

    capture.release();
#else
    Q_UNUSED(videoPath)
    Q_UNUSED(config)
    Q_UNUSED(segments)
    emit logMessage(QStringLiteral("[AI] 视频拆分需要 OpenCV 支持"));
#endif

    return allPoints;
}

/**
 * @brief 将视频的单个片段发送至 AI API 进行分析（同步阻塞）
 *
 * 读取视频文件并编码为 Base64，构建请求 payload 后通过 POST 发送至 AI API。
 * 使用 QEventLoop 同步等待响应，支持取消（cancelRequested）和 120 秒超时。
 *
 * @param videoPath  视频文件路径（可以是原始视频或拆分后的片段）
 * @param config     分析配置
 * @param partIndex  当前片段索引（从 1 开始），用于日志标识
 * @param totalParts 总片段数，用于日志标识
 * @return 该片段分析得到的曲线数据点列表；若编码失败、请求失败或解析失败则返回空列表
 */
QList<CurvePoint> AIExtractor::sendVideoToApi(const QString &videoPath,
                                                const AnalysisConfig &config,
                                                int partIndex, int totalParts)
{
    QList<CurvePoint> points;

    QString base64 = videoToBase64(videoPath);
    if (base64.isEmpty()) {
        emit logMessage(QStringLiteral("[AI] 视频编码失败"));
        return points;
    }

    emit logMessage(QStringLiteral("[AI] 视频编码完成，大小: %1 MB")
                        .arg(base64.size() / 1024.0 / 1024.0, 0, 'f', 2));

    QString prompt = buildPrompt(config);
    QString mimeType = detectMimeType(videoPath);
    QJsonObject payload = buildVideoRequestPayload(base64, prompt, config, mimeType);

    QNetworkRequest request(QUrl(config.aiApiEndpoint));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("api-key", config.aiApiKey.toUtf8());

    QJsonDocument doc(payload);
    QByteArray requestData = doc.toJson(QJsonDocument::Compact);

    emit logMessage(QStringLiteral("[AI] 请求地址: %1").arg(config.aiApiEndpoint));
    emit logMessage(QStringLiteral("[AI] 请求体大小: %1 KB").arg(requestData.size() / 1024));
    emit logMessage(QStringLiteral("[AI] 正在发送视频到 AI 服务 (%1/%2)...").arg(partIndex).arg(totalParts));

    QNetworkReply *reply = m_networkManager.post(request, requestData);

    QEventLoop loop;
    connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    connect(this, &AIExtractor::cancelRequested, &loop, &QEventLoop::quit);

    // Timeout after 120 seconds for video processing
    QTimer::singleShot(120000, &loop, &QEventLoop::quit);
    loop.exec();

    if (m_cancelled) {
        reply->abort();
        reply->deleteLater();
        emit logMessage(QStringLiteral("[AI] 已取消"));
        return points;
    }

    int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    emit logMessage(QStringLiteral("[AI] HTTP 状态码: %1").arg(statusCode));

    if (reply->error() != QNetworkReply::NoError) {
        emit logMessage(QStringLiteral("[AI] 请求失败: %1").arg(reply->errorString()));
        QByteArray errData = reply->readAll();
        if (!errData.isEmpty()) {
            emit logMessage(QStringLiteral("[AI] 错误响应: %1")
                                .arg(QString::fromUtf8(errData).left(500)));
        }
        reply->deleteLater();
        return points;
    }

    QByteArray responseData = reply->readAll();
    reply->deleteLater();

    emit logMessage(QStringLiteral("[AI] 响应大小: %1 字节").arg(responseData.size()));

    QJsonDocument responseDoc = QJsonDocument::fromJson(responseData);
    QJsonObject responseObj = responseDoc.object();

    // Check for API error in response body
    if (responseObj.contains(QStringLiteral("error"))) {
        QJsonObject errorObj = responseObj.value(QStringLiteral("error")).toObject();
        QString errMsg = errorObj.value(QStringLiteral("message")).toString();
        QString errType = errorObj.value(QStringLiteral("type")).toString();
        emit logMessage(QStringLiteral("[AI] API 错误: [%1] %2").arg(errType, errMsg));
        emit logMessage(QStringLiteral("[AI] 完整响应: %1")
                            .arg(QString::fromUtf8(responseData).left(1000)));
        return points;
    }

    QString content;
    if (responseObj.contains(QStringLiteral("choices"))) {
        QJsonArray choices = responseObj.value(QStringLiteral("choices")).toArray();
        if (!choices.isEmpty()) {
            QJsonObject choice = choices.first().toObject();
            QJsonObject message = choice.value(QStringLiteral("message")).toObject();
            content = message.value(QStringLiteral("content")).toString();
            // Some models put content in reasoning_content
            if (content.isEmpty()) {
                content = message.value(QStringLiteral("reasoning_content")).toString();
                if (!content.isEmpty()) {
                    emit logMessage(QStringLiteral("[AI] 内容在 reasoning_content 字段中"));
                }
            }
        }
    }

    if (content.isEmpty()) {
        emit logMessage(QStringLiteral("[AI] 响应内容为空"));
        emit logMessage(QStringLiteral("[AI] 完整响应: %1")
                            .arg(QString::fromUtf8(responseData).left(1000)));
        return points;
    }

    emit logMessage(QStringLiteral("[AI] 原始响应: %1").arg(content.left(500)));
    points = parseAiResponse(content);

    emit logMessage(QStringLiteral("[AI] 片段 %1/%2 解析完成，提取到 %3 个数据点")
                        .arg(partIndex).arg(totalParts).arg(points.size()));

    return points;
}

/**
 * @brief 请求取消正在进行的提取操作
 *
 * 设置内部取消标志并发射 cancelRequested 信号，当前正在进行的 QEventLoop 将退出。
 */
void AIExtractor::cancel()
{
    m_cancelled = true;
    emit cancelRequested();
}

/**
 * @brief 构建发送给 AI 的提示词
 *
 * 提示词要求 AI 从图像/视频中提取曲线数据点，返回 JSON 数组格式 [{x, y}, ...]。
 *
 * @return 格式化的提示词字符串
 */
QString AIExtractor::buildPrompt(const AnalysisConfig &config) const
{
    return QStringLiteral(
        "请从图表中提取主要数据曲线的采样点。不要把坐标轴、网格线、刻度文字、图例或标题当作数据曲线。"
        "先识别绘图区，再按曲线实际走向采样；输出必须是图表的数据坐标，不是像素坐标。"
        "用户指定的坐标范围为 X=[%1, %2]，Y=[%3, %4]，请严格按此范围映射像素位置。"
        "沿X轴从小到大排序，尽量均匀采样，最多返回2000个点；无法可靠判断的点不要猜测或填0。"
        "只返回JSON数组，每个元素必须包含数值型x和y字段，不要输出解释或Markdown。"
        "格式示例:[{\\"x\\":1,\\"y\\":2}]")
        .arg(config.xMin, 0, 'g', 12)
        .arg(config.xMax, 0, 'g', 12)
        .arg(config.yMin, 0, 'g', 12)
        .arg(config.yMax, 0, 'g', 12);
}

/**
 * @brief 将 QImage 图像转换为 Base64 编码字符串
 *
 * 图像先以 PNG 格式写入内存缓冲区，再进行 Base64 编码。
 *
 * @param image 待编码的 QImage 图像
 * @return Base64 编码后的图像数据字符串
 */
QString AIExtractor::imageToBase64(const QImage &image) const
{
    QByteArray byteArray;
    QBuffer buffer(&byteArray);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    buffer.close();
    return byteArray.toBase64();
}

/**
 * @brief 将视频文件读取并转换为 Base64 编码字符串
 * @param videoPath 视频文件路径
 * @return Base64 编码后的视频数据字符串；若文件打开失败则返回空字符串
 */
QString AIExtractor::videoToBase64(const QString &videoPath) const
{
    QFile file(videoPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return QString();
    }
    QByteArray fileData = file.readAll();
    file.close();
    return fileData.toBase64();
}

/**
 * @brief 构建发送给 AI API 的视频请求 JSON 载荷
 *
 * 构造包含 model、system/user 消息、Base64 视频数据、fps 参数（范围 0.1-10，默认 2）
 * 和 max_completion_tokens 的完整请求对象。
 *
 * @param base64Video Base64 编码的视频数据
 * @param prompt      发送给 AI 的提示词
 * @param config      分析配置（包含模型名称、fps 设置等）
 * @param mimeType    视频 MIME 类型
 * @return 构造好的 JSON 请求对象
 */
QJsonObject AIExtractor::buildVideoRequestPayload(const QString &base64Video,
                                                    const QString &prompt,
                                                    const AnalysisConfig &config,
                                                    const QString &mimeType) const
{
    QJsonObject payload;

    payload.insert(QStringLiteral("model"),
                   config.aiModelName.isEmpty() ? QStringLiteral("mimo-v2.5") : config.aiModelName);

    // System message to reduce reasoning overhead
    QJsonObject systemMessage;
    systemMessage.insert(QStringLiteral("role"), QStringLiteral("system"));
    systemMessage.insert(QStringLiteral("content"),
                         QStringLiteral("你是一个数据提取助手。直接输出JSON数组，不要输出任何分析过程、解释或多余文字。只返回JSON数组。"));
    QJsonArray messages;
    messages.append(systemMessage);

    QJsonObject userMessage;
    userMessage.insert(QStringLiteral("role"), QStringLiteral("user"));

    QJsonArray contentArray;

    // Video part
    QJsonObject videoPart;
    videoPart.insert(QStringLiteral("type"), QStringLiteral("video_url"));
    QJsonObject videoUrl;
    videoUrl.insert(QStringLiteral("url"),
                    QStringLiteral("data:") + mimeType + QStringLiteral(";base64,") + base64Video);
    videoPart.insert(QStringLiteral("video_url"), videoUrl);
    // fps range: [0.1, 10], default 2
    double fps = qBound(0.1, static_cast<double>(config.aiVideoFps), 10.0);
    videoPart.insert(QStringLiteral("fps"), fps);
    videoPart.insert(QStringLiteral("media_resolution"), QStringLiteral("default"));
    contentArray.append(videoPart);

    // Text part
    QJsonObject textPart;
    textPart.insert(QStringLiteral("type"), QStringLiteral("text"));
    textPart.insert(QStringLiteral("text"), prompt);
    contentArray.append(textPart);

    userMessage.insert(QStringLiteral("content"), contentArray);

    messages.append(userMessage);
    payload.insert(QStringLiteral("messages"), messages);

    payload.insert(QStringLiteral("max_completion_tokens"), 8192);

    return payload;
}

/**
 * @brief 构建发送给 AI API 的图像请求 JSON 载荷
 *
 * 构造包含 model、用户消息（文本提示 + Base64 图像）、max_tokens 和 temperature 的请求对象。
 *
 * @param base64Image Base64 编码的图像数据
 * @param prompt      发送给 AI 的提示词
 * @param modelName   使用的 AI 模型名称
 * @return 构造好的 JSON 请求对象
 */
QJsonObject AIExtractor::buildRequestPayload(const QString &base64Image, const QString &prompt,
                                               const QString &modelName) const
{
    QJsonObject payload;

    // Model name
    payload.insert(QStringLiteral("model"),
                   modelName.isEmpty() ? QStringLiteral("deepseek-chat") : modelName);

    // Messages array with image
    QJsonObject userMessage;
    userMessage.insert(QStringLiteral("role"), QStringLiteral("user"));

    QJsonArray contentArray;

    // Text part
    QJsonObject textPart;
    textPart.insert(QStringLiteral("type"), QStringLiteral("text"));
    textPart.insert(QStringLiteral("text"), prompt);
    contentArray.append(textPart);

    // Image part
    QJsonObject imagePart;
    imagePart.insert(QStringLiteral("type"), QStringLiteral("image_url"));
    QJsonObject imageUrl;
    imageUrl.insert(QStringLiteral("url"),
                    QStringLiteral("data:image/png;base64,") + base64Image);
    imagePart.insert(QStringLiteral("image_url"), imageUrl);
    contentArray.append(imagePart);

    userMessage.insert(QStringLiteral("content"), contentArray);

    QJsonArray messages;
    messages.append(userMessage);
    payload.insert(QStringLiteral("messages"), messages);

    payload.insert(QStringLiteral("max_tokens"), 4096);
    payload.insert(QStringLiteral("temperature"), 0.1);

    return payload;
}

/**
 * @brief 解析 AI API 返回的文本响应，提取曲线数据点
 *
 * 从响应文本中定位 JSON 数组（支持被 markdown 代码块包裹的情况），
 * 解析每个元素的 x、y 字段构建 CurvePoint。
 *
 * @param response AI API 返回的原始文本响应
 * @return 解析得到的曲线数据点列表；若未找到有效 JSON 数组则返回空列表
 */
QList<CurvePoint> AIExtractor::parseAiResponse(const QString &response) const
{
    QList<CurvePoint> points;

    // 尝试从响应中找到JSON数组
    QString jsonStr = response.trimmed();

    // If response contains markdown code block, extract it
    int startIdx = jsonStr.indexOf(QLatin1Char('['));
    int endIdx = jsonStr.lastIndexOf(QLatin1Char(']'));

    if (startIdx < 0 || endIdx < 0 || endIdx <= startIdx) {
        return points;
    }

    jsonStr = jsonStr.mid(startIdx, endIdx - startIdx + 1);

    QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
    if (!doc.isArray()) {
        return points;
    }

    QJsonArray array = doc.array();
    const int maxPointCount = 20000;
    for (const QJsonValue &val : array) {
        if (points.size() >= maxPointCount)
            break;
        if (!val.isObject())
            continue;

        const QJsonObject obj = val.toObject();
        const QJsonValue xValue = obj.value(QStringLiteral("x"));
        const QJsonValue yValue = obj.value(QStringLiteral("y"));
        // Missing or non-numeric fields must not silently become (0, 0).
        if (!xValue.isDouble() || !yValue.isDouble())
            continue;

        const double x = xValue.toDouble();
        const double y = yValue.toDouble();
        if (!std::isfinite(x) || !std::isfinite(y))
            continue;

        CurvePoint pt;
        pt.xValue = x;
        pt.yValue = y;
        points.append(pt);
    }

    std::sort(points.begin(), points.end(),
              [](const CurvePoint &a, const CurvePoint &b) {
                  return a.xValue < b.xValue;
              });
    return points;
}

/**
 * @brief 根据文件扩展名检测文件的 MIME 类型
 *
 * 支持 mp4、mov、avi、wmv、webm、mkv 格式，未知格式默认返回 "video/mp4"。
 *
 * @param filePath 文件路径
 * @return 对应的 MIME 类型字符串
 */
QString AIExtractor::detectMimeType(const QString &filePath)
{
    QString ext = filePath.section(QLatin1Char('.'), -1).toLower();
    if (ext == QStringLiteral("mp4"))  return QStringLiteral("video/mp4");
    if (ext == QStringLiteral("mov"))  return QStringLiteral("video/quicktime");
    if (ext == QStringLiteral("avi"))  return QStringLiteral("video/x-msvideo");
    if (ext == QStringLiteral("wmv"))  return QStringLiteral("video/x-ms-wmv");
    if (ext == QStringLiteral("webm")) return QStringLiteral("video/webm");
    if (ext == QStringLiteral("mkv"))  return QStringLiteral("video/x-matroska");
    return QStringLiteral("video/mp4"); // fallback
}
