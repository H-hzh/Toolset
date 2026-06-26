#include <QApplication>
#include <QCoreApplication>
#include <QMetaType>

#include "core/copyplan.h"
#include "core/curvemodel.h"
#include "ui/mainwindow.h"

#ifdef USE_OPENCV
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include "core/curveextractor.h"
#include <cstdio>

static int runCurveDetect(const QString &imagePath, bool useBgSuppression)
{
    cv::Mat frame = cv::imread(imagePath.toStdString());
    if (frame.empty())
    {
        fprintf(stderr, "Error: cannot load image: %s\n", imagePath.toUtf8().constData());
        return 1;
    }
    printf("Image loaded: %dx%d\n", frame.cols, frame.rows);

    QList<AutoDetectedParams> results =
        CurveExtractor::autoDetectMultiParams(frame, 1, useBgSuppression, imagePath);

    printf("Detected %d curve(s):\n", results.size());
    for (int i = 0; i < results.size(); ++i)
    {
        const AutoDetectedParams &p = results[i];
        printf("  Curve %d: hueMin=%d hueMax=%d satMin=%d valMin=%d sampleInterval=%d valid=%s\n",
               i + 1, p.hueMin, p.hueMax, p.satMin, p.valMin, p.sampleInterval,
               p.valid ? "true" : "false");
    }

    if (!results.isEmpty())
    {
        QString savedPath = CurveExtractor::saveDetectedCurveImage(
            frame, results, imagePath, useBgSuppression);
        if (!savedPath.isEmpty())
            printf("Visualization saved: %s\n", savedPath.toUtf8().constData());
    }

    return 0;
}
#endif

int main(int argc, char *argv[])
{
    QCoreApplication::setOrganizationName(QStringLiteral("Toolset"));
    QCoreApplication::setApplicationName(QStringLiteral("Toolset"));

    // CLI mode: --image <path> [--bg]
    for (int i = 1; i < argc; ++i)
    {
        if (QString(argv[i]) == "--image" && i + 1 < argc)
        {
#ifdef USE_OPENCV
            QCoreApplication app(argc, argv);
            QString imagePath = QString(argv[i + 1]);
            bool useBg = false;
            for (int j = 1; j < argc; ++j)
            {
                if (QString(argv[j]) == "--bg")
                    useBg = true;
            }
            return runCurveDetect(imagePath, useBg);
#else
            fprintf(stderr, "Error: --image requires USE_OPENCV (OpenCV not found at build time)\n");
            return 1;
#endif
        }
    }

    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication application(argc, argv);

    qRegisterMetaType<CopySummary>("CopySummary");
    qRegisterMetaType<AnalysisResult>("AnalysisResult");

    MainWindow window;
    window.show();

    return application.exec();
}