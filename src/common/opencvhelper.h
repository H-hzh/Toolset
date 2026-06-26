#ifndef OPENCVHELPER_H
#define OPENCVHELPER_H

/**
 * @file opencvhelper.h
 * @brief OpenCV 与 Qt 图像格式转换工具
 *
 * 提供 cv::Mat 与 QImage 之间的相互转换功能。
 * 仅在定义了 USE_OPENCV 宏时可用。
 */

#ifdef USE_OPENCV

#include <QImage>
#include <opencv2/core.hpp>

/**
 * @brief OpenCV 图像格式转换辅助命名空间
 *
 * 提供 cv::Mat 与 QImage 之间的高效转换工具函数，
 * 支持 RGB888 和灰度图格式。
 */
namespace OpenCVHelper {

/**
 * @brief 将 OpenCV 的 cv::Mat 转换为 QImage
 *
 * 支持以下格式：
 * - CV_8UC3（3通道8位）：自动从 BGR 转换为 RGB
 * - CV_8UC1（单通道8位）：转换为灰度图
 *
 * @param mat 输入的 OpenCV 矩阵
 * @return QImage 转换后的 QImage 对象，若输入为空或格式不支持则返回空 QImage
 */
inline QImage matToQImage(const cv::Mat &mat)
{
    if (mat.empty()) {
        return QImage();
    }

    if (mat.type() == CV_8UC3) {
        cv::Mat rgb;
        cv::cvtColor(mat, rgb, cv::COLOR_BGR2RGB);
        return QImage(rgb.data, rgb.cols, rgb.rows,
                      static_cast<int>(rgb.step), QImage::Format_RGB888).copy();
    }

    if (mat.type() == CV_8UC1) {
        return QImage(mat.data, mat.cols, mat.rows,
                      static_cast<int>(mat.step), QImage::Format_Grayscale8).copy();
    }

    return QImage();
}

/**
 * @brief 将 QImage 转换为 OpenCV 的 cv::Mat
 *
 * 将 QImage 转换为 BGR 格式的 3 通道 8 位矩阵。
 * 内部会交换 RGB 通道为 BGR 以符合 OpenCV 的默认格式。
 *
 * @param image 输入的 QImage 对象
 * @return cv::Mat 转换后的 OpenCV 矩阵（深拷贝，独立内存）
 */
inline cv::Mat qImageToMat(const QImage &image)
{
    QImage swapped = image.rgbSwapped();
    return cv::Mat(swapped.height(), swapped.width(), CV_8UC3,
                   const_cast<uchar*>(swapped.bits()),
                   static_cast<size_t>(swapped.bytesPerLine())).clone();
}

} // namespace OpenCVHelper

#endif // USE_OPENCV

#endif // OPENCVHELPER_H
