// Background zip extraction for drags (REVIEW M38).
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QBuffer>
#include <QTemporaryDir>
#include <QtTest>

#include <cstring>

#include "ArchivePrefetcher.h"
#include "FileActions.h"
#include "TestSupport.h"
#include "ViewerWindow.h"
#include "ZipUtils.h"
#include "miniz.h"

using namespace OmniView;

namespace {

bool writeZip(const QString& path, const QVector<QPair<QByteArray, QByteArray>>& entries) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_writer_init_file(&zip, path.toUtf8().constData(), 0)) return false;
    bool ok = true;
    for (const auto& e : entries) {
        ok = ok && mz_zip_writer_add_mem(&zip, e.first.constData(), e.second.constData(),
                                         static_cast<size_t>(e.second.size()),
                                         static_cast<mz_uint>(MZ_DEFAULT_LEVEL));
    }
    ok = ok && mz_zip_writer_finalize_archive(&zip);
    return mz_zip_writer_end(&zip) && ok;
}

QByteArray entryName(int i) {
    return QByteArray("page_") + QByteArray::number(i).rightJustified(3, '0') + ".png";
}

QByteArray entryData(int i, const QByteArray& tag = "v1") {
    return tag + "-" + QByteArray::number(i);
}

// n entries; returns their composite paths.
QStringList makeArchive(const QString& zipPath, int n, const QByteArray& tag = "v1") {
    QVector<QPair<QByteArray, QByteArray>> entries;
    QStringList paths;
    for (int i = 0; i < n; ++i) {
        entries.append({entryName(i), entryData(i, tag)});
        paths << ZipUtils::makeZipPath(zipPath, QString::fromLatin1(entryName(i)));
    }
    return writeZip(zipPath, entries) ? paths : QStringList();
}

QByteArray readFile(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

} // namespace

class PrefetchTest : public QObject {
    Q_OBJECT

private slots:
    void selectionIsExtractedInBackground() {
        QTemporaryDir tmp;
        const QStringList paths = makeArchive(tmp.filePath(QStringLiteral("a.zip")), 150);
        QCOMPARE(paths.size(), 150);
        ArchivePrefetcher prefetcher;
        QCOMPARE(ArchivePrefetcher::instance(), &prefetcher);
        QSignalSpy progress(&prefetcher, &ArchivePrefetcher::progressChanged);
        const int syncBefore = FileActions::synchronousExtractionCount();

        prefetcher.setWanted(ArchivePrefetcher::Source::Selection, paths);
        QTRY_COMPARE_WITH_TIMEOUT(prefetcher.readyCount(paths), 150, 30000);
        for (int i = 0; i < paths.size(); ++i) {
            const QString local = prefetcher.readyPath(paths.at(i));
            QVERIFY(!local.isEmpty());
            QCOMPARE(QFileInfo(local).fileName(), QString::fromLatin1(entryName(i)));
            QCOMPARE(readFile(local), entryData(i));
        }
        QCOMPARE(FileActions::synchronousExtractionCount(), syncBefore);
        // The last progress signal is queued: it may arrive after readyCount() says 150.
        QTRY_VERIFY(!progress.isEmpty() && progress.last().at(0).toInt() == 150);
        QCOMPARE(progress.last().at(1).toInt(), 150);
    }

    void dragOfReadyEntriesExtractsNothingOnGuiThread() {
        QTemporaryDir tmp;
        const QStringList paths = makeArchive(tmp.filePath(QStringLiteral("b.zip")), 150);
        ArchivePrefetcher prefetcher;
        prefetcher.setWanted(ArchivePrefetcher::Source::Selection, paths);
        QTRY_COMPARE_WITH_TIMEOUT(prefetcher.readyCount(paths), 150, 30000);

        const int syncBefore = FileActions::synchronousExtractionCount();
        const QStringList local = FileActions::resolveLocalFiles(paths);
        QCOMPARE(FileActions::synchronousExtractionCount(), syncBefore);
        QCOMPARE(local.size(), 150);
        for (int i = 0; i < local.size(); ++i) {
            QCOMPARE(local.at(i), prefetcher.readyPath(paths.at(i)));
        }
    }

    void dragWaitsForPendingEntriesInsteadOfExtracting() {
        QTemporaryDir tmp;
        const QStringList paths = makeArchive(tmp.filePath(QStringLiteral("c.zip")), 60);
        ArchivePrefetcher prefetcher;
        prefetcher.setWanted(ArchivePrefetcher::Source::Selection, paths);
        const int syncBefore = FileActions::synchronousExtractionCount();
        const QStringList local = FileActions::resolveLocalFiles(paths); // never partial
        QCOMPARE(local.size(), 60);
        QCOMPARE(FileActions::synchronousExtractionCount(), syncBefore);
        QCOMPARE(readFile(local.last()), entryData(59));
    }

    void changedArchiveInvalidatesExtraction() {
        QTemporaryDir tmp;
        const QString zip = tmp.filePath(QStringLiteral("d.zip"));
        const QStringList paths = makeArchive(zip, 3);
        ArchivePrefetcher prefetcher;
        prefetcher.setWanted(ArchivePrefetcher::Source::Selection, paths);
        QTRY_COMPARE(prefetcher.readyCount(paths), 3);

        QCOMPARE(makeArchive(zip, 3, "second-version").size(), 3);
        QCOMPARE(prefetcher.readyCount(paths), 0);
        QVERIFY(prefetcher.readyPath(paths.first()).isEmpty());
        // A drag now gets the new bytes, never the stale extraction.
        const QStringList local = FileActions::resolveLocalFiles(paths);
        QCOMPARE(local.size(), 3);
        QCOMPARE(readFile(local.first()), entryData(0, "second-version"));
    }

    void evictedExtractionIsPreparedAgain() {
        QTemporaryDir tmp;
        const QStringList paths = makeArchive(tmp.filePath(QStringLiteral("evict.zip")), 2);
        ArchivePrefetcher prefetcher;
        prefetcher.setWanted(ArchivePrefetcher::Source::Selection, paths);
        QTRY_COMPARE(prefetcher.readyCount(paths), 2);
        const QString local = prefetcher.readyPath(paths.first());
        QVERIFY(QFile::remove(local));                // cache cleaned behind our back
        QVERIFY(prefetcher.readyPath(paths.first()).isEmpty());

        // The entry must be extracted again, not waited on until the timeout.
        QElapsedTimer timer;
        timer.start();
        QVERIFY(prefetcher.waitUntilReady(paths, 5000));
        QVERIFY2(timer.elapsed() < 2000, qPrintable(QString::number(timer.elapsed())));
        QCOMPARE(readFile(prefetcher.readyPath(paths.first())), entryData(0));
    }

    // Entries already in the on-disk extraction cache (e.g. from an earlier
    // session) are used directly, without queueing behind background work.
    void warmCacheEntriesDoNotWaitForThePrefetcher() {
        QTemporaryDir tmp;
        const QStringList paths = makeArchive(tmp.filePath(QStringLiteral("warm.zip")), 5);
        QStringList expected;
        for (const QString& p : paths) expected << ZipUtils::ensureExtracted(p);
        ArchivePrefetcher prefetcher;              // knows nothing about them
        const int syncBefore = FileActions::synchronousExtractionCount();
        const QStringList local = FileActions::resolveLocalFiles(paths);
        QCOMPARE(local, expected);
        QCOMPARE(FileActions::synchronousExtractionCount(), syncBefore);
        QCOMPARE(prefetcher.readyCount(paths), 0); // nothing was queued for them
        QCOMPARE(prefetcher.pendingCount(), 0);
    }

    void plainFilesAreIgnoredAndFallbackStillWorks() {
        QTemporaryDir tmp;
        const QString plain = tmp.filePath(QStringLiteral("plain.png"));
        QVERIFY(QImage(4, 4, QImage::Format_RGB32).save(plain));
        const QStringList paths = makeArchive(tmp.filePath(QStringLiteral("e.zip")), 2);
        {
            ArchivePrefetcher prefetcher;
            prefetcher.setWanted(ArchivePrefetcher::Source::Selection, {plain});
            QCOMPARE(prefetcher.pendingCount(), 0);
            QCOMPARE(FileActions::resolveLocalFiles({plain}), QStringList{plain});
        }
        // No prefetcher (e.g. a bare drag button): extraction happens inline.
        QVERIFY(!ArchivePrefetcher::instance());
        const int syncBefore = FileActions::synchronousExtractionCount();
        QCOMPARE(FileActions::resolveLocalFiles(paths).size(), 2);
        QCOMPARE(FileActions::synchronousExtractionCount() - syncBefore, 2);
    }

    void failedEntryIsNotRetriedForever() {
        QTemporaryDir tmp;
        const QString zip = tmp.filePath(QStringLiteral("f.zip"));
        QVERIFY(!makeArchive(zip, 1).isEmpty());
        const QString missing = ZipUtils::makeZipPath(zip, QStringLiteral("nope.png"));
        ArchivePrefetcher prefetcher;
        prefetcher.setWanted(ArchivePrefetcher::Source::Selection, {missing});
        QTRY_COMPARE(prefetcher.pendingCount(), 0);
        QVERIFY(prefetcher.readyPath(missing).isEmpty());
        QVERIFY(prefetcher.waitUntilReady({missing}, 0)); // done, as a failure
        QVERIFY(FileActions::resolveLocalFiles({missing}).isEmpty());
    }

    void viewerPrefetchesItsArchiveEntry() {
        QTemporaryDir tmp;
        const QString zip = tmp.filePath(QStringLiteral("g.zip"));
        QImage img(8, 8, QImage::Format_RGB32);
        img.fill(Qt::red);
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        QVERIFY(writeZip(zip, {{"red.png", png}}));
        ImageRecord rec;
        rec.path = ZipUtils::makeZipPath(zip, QStringLiteral("red.png"));
        rec.filename = QStringLiteral("red.png");

        ArchivePrefetcher prefetcher;
        ViewerWindow viewer;
        viewer.showImage({rec}, 0);
        QTRY_VERIFY(!prefetcher.readyPath(rec.path).isEmpty());
        viewer.close();
        QTRY_VERIFY(!viewer.isLoading());
    }

    void destroyingWithQueuedWorkIsPrompt() {
        QTemporaryDir tmp;
        const QStringList paths = makeArchive(tmp.filePath(QStringLiteral("h.zip")), 400);
        QElapsedTimer timer;
        timer.start();
        {
            ArchivePrefetcher prefetcher;
            prefetcher.setWanted(ArchivePrefetcher::Source::Selection, paths);
        }
        QVERIFY(timer.elapsed() < 5000);
        QVERIFY(!ArchivePrefetcher::instance());
    }
};

OMNIVIEW_TEST_MAIN(PrefetchTest)
#include "test_prefetch.moc"
