#ifndef AIEXTRACTOR_H
#define AIEXTRACTOR_H

#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>

#include "curvemodel.h"

/**
 * @brief AI 曲线提取器
 *
 * 通过 AI 视觉/视频 API 从图像帧或视频文件中提取曲线数据点。
 * 支持单帧提取和整段视频提取两种模式，运行时应置于工作线程中调用。
 */
class AIExtractor : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param parent 父对象指针，用于 Qt 对象树管理
     */
    explicit AIExtractor(QObject *parent = nullptr);

    /**
     * @brief 从单帧图像中提取曲线数据（同步阻塞）
     *
     * 将图像帧编码为 Base64 后发送至 AI API，解析返回结果并提取曲线点。
     * 该方法会阻塞当前线程直到收到响应，应在工作线程中调用。
     *
     * @param frameImage  待分析的 QImage 图像帧
     * @param frameIndex  帧序号，用于日志标识
     * @param config      分析配置（包含 API 地址、模型名称、提示词等）
     * @return 从 AI 响应中解析出的曲线数据点列表
     */
    QList<CurvePoint> extractFromFrame(const QImage &frameImage,
                                        int frameIndex,
                                        const AnalysisConfig &config);

    /**
     * @brief 从整个视频文件中提取曲线数据（同步阻塞）
     *
     * 将视频文件编码后直接发送至 AI API（如 MiMo 视频模型），
     * 由 AI 直接分析完整视频并返回曲线数据。若视频过大，会自动分段发送。
     * 该方法会阻塞当前线程直到收到响应，应在工作线程中调用。
     *
     * @param videoPath  视频文件路径
     * @param config     分析配置（包含 API 地址、模型名称、提示词等）
     * @return 从 AI 响应中解析出的曲线数据点列表
     */
    QList<CurvePoint> extractFromVideo(const QString &videoPath,
                                        const AnalysisConfig &config);

    /**
     * @brief 请求取消正在进行的提取操作
     *
     * 设置内部取消标志，当前正在进行的网络请求将尽快终止。
     */
    void cancel();

signals:
    /**
     * @brief 日志消息信号
     * @param message 日志内容文本
     */
    void logMessage(const QString &message);

    /**
     * @brief 取消请求信号
     *
     * 当 cancel() 被调用时发射，用于通知外部取消事件。
     */
    void cancelRequested();

private:
    /**
     * @brief 构建发送给 AI 的提示词
     * @return 格式化的提示词字符串
     */
    QString buildPrompt(const AnalysisConfig &config) const;

    /**
     * @brief 将 QImage 图像转换为 Base64 编码字符串
     * @param image 待编码的 QImage 图像
     * @return Base64 编码后的图像数据字符串
     */
    QString imageToBase64(const QImage &image) const;

    /**
     * @brief 将视频文件读取并转换为 Base64 编码字符串
     * @param videoPath 视频文件路径
     * @return Base64 编码后的视频数据字符串
     */
    QString videoToBase64(const QString &videoPath) const;

    /**
     * @brief 解析 AI API 返回的文本响应，提取曲线数据点
     * @param response AI API 返回的原始文本响应
     * @return 解析得到的曲线数据点列表
     */
    QList<CurvePoint> parseAiResponse(const QString &response) const;

    /**
     * @brief 构建发送给 AI API 的图像请求 JSON 载荷
     * @param base64Image Base64 编码的图像数据
     * @param prompt      发送给 AI 的提示词
     * @param modelName   使用的 AI 模型名称
     * @return 构造好的 JSON 请求对象
     */
    QJsonObject buildRequestPayload(const QString &base64Image, const QString &prompt,
                                     const QString &modelName) const;

    /**
     * @brief 构建发送给 AI API 的视频请求 JSON 载荷
     * @param base64Video Base64 编码的视频数据
     * @param prompt      发送给 AI 的提示词
     * @param config      分析配置
     * @param mimeType    视频 MIME 类型，默认为 "video/mp4"
     * @return 构造好的 JSON 请求对象
     */
    QJsonObject buildVideoRequestPayload(const QString &base64Video, const QString &prompt,
                                          const AnalysisConfig &config,
                                          const QString &mimeType = QStringLiteral("video/mp4")) const;

    /**
     * @brief 根据文件扩展名检测文件的 MIME 类型
     * @param filePath 文件路径
     * @return 对应的 MIME 类型字符串（如 "video/mp4"、"video/avi" 等）
     */
    static QString detectMimeType(const QString &filePath);

    /**
     * @brief 将视频分段并依次发送至 AI API 进行分析
     *
     * 当视频文件过大时，将其分割为多个片段分别发送，
     * 最后合并各片段的分析结果。
     *
     * @param videoPath  视频文件路径
     * @param config     分析配置
     * @param segments   分段数量
     * @return 合并后的曲线数据点列表
     */
    QList<CurvePoint> splitAndSendVideo(const QString &videoPath,
                                         const AnalysisConfig &config, int segments);

    /**
     * @brief 将视频的单个片段发送至 AI API 进行分析
     * @param videoPath   视频文件路径
     * @param config      分析配置
     * @param partIndex   当前片段索引（从 0 开始）
     * @param totalParts  总片段数
     * @return 该片段分析得到的曲线数据点列表
     */
    QList<CurvePoint> sendVideoToApi(const QString &videoPath,
                                      const AnalysisConfig &config,
                                      int partIndex, int totalParts);

    QNetworkAccessManager m_networkManager;  ///< 网络请求管理器，负责发送 HTTP 请求
    bool m_cancelled = false;                ///< 取消标志，为 true 时终止当前操作
};

#endif // AIEXTRACTOR_H
