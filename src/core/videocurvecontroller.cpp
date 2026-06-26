#include "videocurvecontroller.h"

#include <QThread>

#include "videocurveworker.h"

// Controller模式：将Worker对象移到子线程执行，通过信号将结果跨线程转发给UI。
// Controller本身留在主线程，仅负责线程生命周期管理和信号中转。

/**
 * @brief 构造函数，初始化控制器并清空线程和工作器指针
 * @param parent 父对象，用于Qt对象树管理
 */
VideoCurveController::VideoCurveController(QObject *parent)
    : QObject(parent)
    , m_activeThread(nullptr)
    , m_activeWorker(nullptr)
{
}

/**
 * @brief 析构函数，请求子线程退出并阻塞等待其结束，确保安全释放资源
 */
VideoCurveController::~VideoCurveController()
{
    if (m_activeThread != nullptr) {
        m_activeThread->quit();
        m_activeThread->wait();
    }
}

/**
 * @brief 查询当前是否有分析任务正在运行
 * @return 若存在活跃的工作线程则返回true，否则返回false
 */
bool VideoCurveController::isRunning() const
{
    return m_activeThread != nullptr;
}

/**
 * @brief 启动曲线分析任务，创建工作线程并开始异步处理
 *
 * 线程生命周期链：started -> process(执行) -> allFinished -> quit(退出事件循环)
 *   -> deleteLater(释放worker) -> finished -> deleteLater(释放线程) -> 清空指针
 * 所有worker信号通过Qt::QueuedConnection跨线程转发给Controller，再由Controller通知UI。
 *
 * @param config 分析配置参数，包含视频路径、HSV范围、采样间隔等
 */
void VideoCurveController::startAnalysis(const AnalysisConfig &config)
{
    if (m_activeThread != nullptr) {
        return;
    }

    auto *worker = new VideoCurveWorker(config);
    m_activeWorker = worker;
    m_activeThread = new QThread(this);
    worker->moveToThread(m_activeThread);

    connect(m_activeThread, &QThread::started, worker, &VideoCurveWorker::process);
    connect(worker, &VideoCurveWorker::progressChanged, this, &VideoCurveController::progressChanged, Qt::QueuedConnection);
    connect(worker, &VideoCurveWorker::logMessage, this, &VideoCurveController::logMessage, Qt::QueuedConnection);
    connect(worker, &VideoCurveWorker::videoFinished, this, &VideoCurveController::videoFinished, Qt::QueuedConnection);
    connect(worker, &VideoCurveWorker::curvesDetected, this, &VideoCurveController::curvesDetected, Qt::QueuedConnection);
    connect(worker, &VideoCurveWorker::allFinished, this, &VideoCurveController::allFinished, Qt::QueuedConnection);
    connect(worker, &VideoCurveWorker::allFinished, m_activeThread, &QThread::quit);
    connect(worker, &VideoCurveWorker::allFinished, worker, &QObject::deleteLater);
    connect(m_activeThread, &QThread::finished, m_activeThread, &QObject::deleteLater);
    connect(m_activeThread, &QThread::finished, this, [this]() {
        m_activeWorker = nullptr;
        m_activeThread = nullptr;
    });

    emit analysisStarted();
    m_activeThread->start();
}

/**
 * @brief 请求取消当前分析任务，通过设置Worker内部的原子标志位实现协作式取消
 */
void VideoCurveController::cancelAnalysis()
{
    if (m_activeWorker != nullptr) {
        m_activeWorker->requestCancel();
    }
}
