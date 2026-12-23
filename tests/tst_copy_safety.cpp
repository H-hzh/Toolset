#include <QtTest>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "../src/common/pathutils.h"
#include "../src/core/copyservice.h"
#include "../src/core/copyworker.h"

class CopySafetyTest : public QObject
{
    Q_OBJECT

private:
    static bool writeFile(const QString &path, const QByteArray &data)
    {
        if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
            return false;
        }
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            return false;
        }
        return file.write(data) == data.size();
    }

    static QByteArray readFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return QByteArray();
        }
        return file.readAll();
    }

private slots:
    void overwriteCommitsNewContents()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString source = temporary.filePath(QStringLiteral("source.bin"));
        const QString target = temporary.filePath(QStringLiteral("target.bin"));
        QVERIFY(writeFile(source, QByteArray(180000, 'N')));
        QVERIFY(writeFile(target, QByteArray("old contents")));

        QString message;
        const PathUtils::CopyResult result = PathUtils::copyFileWithStrategy(
                    source, target, ConflictStrategy::Overwrite, &message);

        QVERIFY(result == PathUtils::CopyResult::Success);
        QCOMPARE(readFile(target), QByteArray(180000, 'N'));
    }

    void cancellationPreservesExistingTarget()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString source = temporary.filePath(QStringLiteral("source.bin"));
        const QString target = temporary.filePath(QStringLiteral("target.bin"));
        QVERIFY(writeFile(source, QByteArray(256 * 1024, 'N')));
        QVERIFY(writeFile(target, QByteArray("must survive")));

        int checks = 0;
        QString message;
        const PathUtils::CopyResult result = PathUtils::copyFileWithStrategy(
                    source, target, ConflictStrategy::Overwrite, &message,
                    [&checks]() { return ++checks < 3; });

        QVERIFY(result == PathUtils::CopyResult::Cancelled);
        QCOMPARE(readFile(target), QByteArray("must survive"));
    }

    void fileSelfCopyIsRejected()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString source = temporary.filePath(QStringLiteral("same.txt"));
        QVERIFY(writeFile(source, QByteArray("keep")));

        QString message;
        const PathUtils::CopyResult result = PathUtils::copyFileWithStrategy(
                    source, source, ConflictStrategy::Overwrite, &message);

        QVERIFY(result == PathUtils::CopyResult::Failed);
        QCOMPARE(readFile(source), QByteArray("keep"));
    }

    void planRejectsDirectoryChildDestination()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString source = temporary.filePath(QStringLiteral("source"));
        const QString target = QDir(source).filePath(QStringLiteral("nested"));
        QVERIFY(QDir().mkpath(source));

        CopyPlan plan;
        QString error;
        QVERIFY(!CopyService::buildPlan(QStringList() << source,
                                        QStringList() << target,
                                        &plan, &error));
        QVERIFY(!error.isEmpty());
    }

    void planRejectsDirectoryCopiedToItsParent()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString parent = temporary.path();
        const QString source = QDir(parent).filePath(QStringLiteral("folder"));
        QVERIFY(QDir().mkpath(source));

        CopyPlan plan;
        QString error;
        QVERIFY(!CopyService::buildPlan(QStringList() << source,
                                        QStringList() << parent,
                                        &plan, &error));
        QVERIFY(!error.isEmpty());
    }

#ifdef Q_OS_UNIX
    void destinationPathResolvesSymlinkedAncestor()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString realRoot = temporary.filePath(QStringLiteral("real"));
        const QString source = QDir(realRoot).filePath(QStringLiteral("source"));
        const QString aliasRoot = temporary.filePath(QStringLiteral("alias"));
        QVERIFY(QDir().mkpath(source));
        if (!QFile::link(realRoot, aliasRoot)) {
            QSKIP("The test environment does not permit creating directory symlinks.");
        }

        const QString aliasedDestination =
                QDir(aliasRoot).filePath(QStringLiteral("source/new-output"));
        QVERIFY(PathUtils::isSameOrChildPath(source, aliasedDestination));

        CopyPlan plan;
        QString error;
        QVERIFY(!CopyService::buildPlan(QStringList() << source,
                                        QStringList() << aliasedDestination,
                                        &plan, &error));
        QVERIFY(!error.isEmpty());
    }
#endif

    void partialDirectoryFailureDoesNotStopSiblings()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString source = temporary.filePath(QStringLiteral("source"));
        const QString target = temporary.filePath(QStringLiteral("target"));
        QVERIFY(QDir().mkpath(source));
        QVERIFY(QDir().mkpath(target));
        QVERIFY(writeFile(QDir(source).filePath(QStringLiteral("blocked.txt")),
                          QByteArray("cannot replace a directory")));
        QVERIFY(writeFile(QDir(source).filePath(QStringLiteral("good.txt")),
                          QByteArray("copied")));
        QVERIFY(QDir().mkpath(QDir(target).filePath(QStringLiteral("blocked.txt"))));

        QString message;
        const PathUtils::CopyResult result = PathUtils::copyDirectoryRecursively(
                    source, target, ConflictStrategy::Overwrite, &message);

        QCOMPARE(result, PathUtils::CopyResult::Failed);
        QCOMPARE(readFile(QDir(target).filePath(QStringLiteral("good.txt"))),
                 QByteArray("copied"));
        QVERIFY(message.contains(QStringLiteral("部分失败")));
    }

    void workerReportsPartialFailureAndCopiesSiblings()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString source = temporary.filePath(QStringLiteral("source"));
        const QString targetRoot = temporary.filePath(QStringLiteral("target"));
        const QString targetDirectory = QDir(targetRoot).filePath(QStringLiteral("source"));
        QVERIFY(QDir().mkpath(source));
        QVERIFY(QDir().mkpath(targetDirectory));
        QVERIFY(writeFile(QDir(source).filePath(QStringLiteral("blocked.txt")),
                          QByteArray("cannot replace a directory")));
        QVERIFY(writeFile(QDir(source).filePath(QStringLiteral("good.txt")),
                          QByteArray("copied")));
        QVERIFY(QDir().mkpath(QDir(targetDirectory).filePath(QStringLiteral("blocked.txt"))));

        CopyPlan plan;
        SourceEntry entry;
        entry.path = source;
        entry.isDirectory = true;
        plan.sources.append(entry);
        plan.targetDirectories.append(targetRoot);
        plan.conflictStrategy = ConflictStrategy::Overwrite;

        CopySummary summary;
        bool finished = false;
        CopyWorker worker(plan);
        QObject::connect(&worker, &CopyWorker::finished, &worker,
                         [&summary, &finished](const CopySummary &result) {
            summary = result;
            finished = true;
        });
        worker.process();

        QVERIFY(finished);
        QCOMPARE(summary.failureCount, 1);
        QCOMPARE(summary.completedTasks, 1);
        QCOMPARE(readFile(QDir(targetDirectory).filePath(QStringLiteral("good.txt"))),
                 QByteArray("copied"));
    }

    void skipAndRenameStrategiesRemainFunctional()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString source = temporary.filePath(QStringLiteral("source.txt"));
        const QString target = temporary.filePath(QStringLiteral("target.txt"));
        QVERIFY(writeFile(source, QByteArray("new")));
        QVERIFY(writeFile(target, QByteArray("old")));

        QString message;
        QVERIFY(PathUtils::copyFileWithStrategy(source, target,
                                                  ConflictStrategy::Skip, &message)
                == PathUtils::CopyResult::Skipped);
        QCOMPARE(readFile(target), QByteArray("old"));

        QVERIFY(PathUtils::copyFileWithStrategy(source, target,
                                                  ConflictStrategy::Rename, &message)
                == PathUtils::CopyResult::Success);
        QCOMPARE(readFile(temporary.filePath(QStringLiteral("target (1).txt"))),
                 QByteArray("new"));
        QCOMPARE(readFile(target), QByteArray("old"));
    }

#ifdef Q_OS_UNIX
    void directorySymlinksAreSkipped()
    {
        QTemporaryDir temporary;
        QVERIFY(temporary.isValid());

        const QString source = temporary.filePath(QStringLiteral("source"));
        const QString target = temporary.filePath(QStringLiteral("target"));
        const QString external = temporary.filePath(QStringLiteral("external"));
        QVERIFY(QDir().mkpath(source));
        QVERIFY(QDir().mkpath(external));
        QVERIFY(writeFile(QDir(external).filePath(QStringLiteral("outside.txt")),
                          QByteArray("outside")));

        const QString linkPath = QDir(source).filePath(QStringLiteral("loop"));
        if (!QFile::link(source, linkPath)) {
            QSKIP("The test environment does not permit creating directory symlinks.");
        }

        QString message;
        const PathUtils::CopyResult result = PathUtils::copyDirectoryRecursively(
                    source, target, ConflictStrategy::Overwrite, &message);

        QVERIFY(result == PathUtils::CopyResult::Skipped);
        QVERIFY(!QFileInfo::exists(QDir(target).filePath(QStringLiteral("loop"))));
    }
#endif
};

QTEST_MAIN(CopySafetyTest)
#include "tst_copy_safety.moc"
