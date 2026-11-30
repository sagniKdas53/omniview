// Lazy, paged gallery model with off-thread queries (REVIEW M50).
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "Database.h"
#include "FilterState.h"
#include "GalleryModel.h"
#include "GalleryQuery.h"
#include "TestSupport.h"

using namespace OmniView;

namespace {

#ifdef OMNIVIEW_SANITIZED
constexpr qint64 kSlowdown = 15; // sanitizer builds run several times slower
#else
constexpr qint64 kSlowdown = 1;
#endif

QString pathFor(int i) {
    return QStringLiteral("/lib/sub%1/img%2.png").arg(i % 7).arg(i, 6, 10, QLatin1Char('0'));
}

ImageRecord recordFor(int i) {
    ImageRecord r;
    r.path = pathFor(i);
    r.filename = r.path.section(QLatin1Char('/'), -1);
    r.subfolder = QStringLiteral("sub%1").arg(i % 7);
    r.fileSize = 1000 + (i * 7919) % 5000;
    r.mtime = 1.0e9 + (i * 104729) % 100000;
    return r;
}

struct Rows {
    QVector<QString> paths;
    QHash<QString, int> index;
};

Rows syntheticRows(int n) {
    Rows rows;
    rows.paths.reserve(n);
    for (int i = 0; i < n; ++i) {
        rows.index.insert(pathFor(i), i);
        rows.paths.append(pathFor(i));
    }
    return rows;
}

QVector<QString> pathsOf(const QVector<ImageRecord>& records) {
    QVector<QString> out;
    for (const auto& r : records) out.append(r.path);
    return out;
}

QVector<QString> pathsOf(const QVector<ImageKey>& keys) {
    QVector<QString> out;
    for (const auto& k : keys) out.append(k.path);
    return out;
}

// A database of n rows whose files do not need to exist (no scan runs).
bool fillDatabase(Database& db, int n) {
    if (!db.initSchema()) return false;
    QVector<ImageRecord> rows;
    rows.reserve(n);
    for (int i = 0; i < n; ++i) rows.append(recordFor(i));
    return db.batchSyncFiles(rows);
}

} // namespace

class GalleryPagingTest : public QObject {
    Q_OBJECT

private slots:
    void rowsLoadPageByPageOnDemand() {
        GalleryModel model;
        QStringList requested;
        int calls = 0;
        model.setPageLoader([&](const QStringList& paths) {
            ++calls;
            requested = paths;
            QVector<ImageRecord> out;
            for (const QString& p : paths) {
                ImageRecord r;
                r.path = p;
                r.filename = QStringLiteral("loaded");
                out.append(r);
            }
            return out;
        });
        Rows rows = syntheticRows(100000);
        model.setRows(rows.paths, rows.index);
        QCOMPARE(model.rowCount(), 100000);
        QCOMPARE(calls, 0);

        QCOMPARE(model.pathAt(54321), pathFor(54321)); // never loads
        QCOMPARE(model.rowForPath(pathFor(54321)), 54321);
        QCOMPARE(calls, 0);

        const ImageRecord* item = model.getItem(54321);
        QVERIFY(item);
        QCOMPARE(item->path, pathFor(54321));
        QCOMPARE(calls, 1);
        QCOMPARE(requested.size(), GalleryModel::PAGE_SIZE);
        QCOMPARE(requested.first(), pathFor(54000));

        // Same page: no new query.
        QCOMPARE(model.data(model.index(54499, 0), GalleryRoles::FilenameRole).toString(),
                 QStringLiteral("loaded"));
        QCOMPARE(calls, 1);
        QCOMPARE(model.loadedPageCount(), 1);
        // The last, partial page.
        QVERIFY(model.getItem(99999));
        QCOMPARE(calls, 2);
        QVERIFY(!model.getItem(100000));
    }

    void rowsGoneFromTheDatabaseStayAddressable() {
        GalleryModel model;
        model.setPageLoader([](const QStringList&) { return QVector<ImageRecord>(); });
        Rows rows = syntheticRows(3);
        model.setRows(rows.paths, rows.index);
        const ImageRecord* item = model.getItem(1);
        QVERIFY(item);
        QCOMPARE(item->path, pathFor(1));
        QCOMPARE(item->filename, QStringLiteral("img000001.png"));
    }

    void updatesReachLoadedAndUnloadedRows() {
        GalleryModel model;
        model.setPageLoader([](const QStringList& paths) {
            QVector<ImageRecord> out;
            for (const QString& p : paths) {
                ImageRecord r;
                r.path = p;
                out.append(r);
            }
            return out;
        });
        Rows rows = syntheticRows(2000);
        model.setRows(rows.paths, rows.index);
        QVERIFY(model.getItem(0));
        QSignalSpy changed(&model, &GalleryModel::dataChanged);
        model.setItemFavorite(pathFor(0), true);
        QVERIFY(model.getItem(0)->isFavorite);
        ImageFeatures feat;
        feat.valid = true;
        feat.width = 40;
        feat.height = 20;
        model.updateItemFeatures(pathFor(1999), feat); // page not loaded
        QCOMPARE(model.loadedPageCount(), 1);
        QCOMPARE(changed.count(), 2);
    }

    void keyQueryMatchesFullQuery() {
        QTemporaryDir dir;
        Database db(dir.filePath(QStringLiteral("index.db")));
        QVERIFY(fillDatabase(db, 400));
        const QStringList sorts = {QStringLiteral("mtime_desc"), QStringLiteral("mtime_asc"),
                                   QStringLiteral("size_desc"), QStringLiteral("size_asc"),
                                   QStringLiteral("name_asc")};
        for (const QString& sort : sorts) {
            QueryFilter f;
            f.rootDir = QStringLiteral("/lib");
            f.sortBy = sort;
            QCOMPARE(pathsOf(db.queryImageKeys(f)), pathsOf(db.queryImages(f)));
            f.folderScope = FolderScope::Subfolder;
            f.subfolder = QStringLiteral("sub3");
            f.searchTerm = QStringLiteral("img0001");
            QCOMPARE(pathsOf(db.queryImageKeys(f)), pathsOf(db.queryImages(f)));
        }
        QueryFilter all;
        QCOMPARE(db.queryImageKeys(all).size(), 400);

        // Records by path: any order, unknown paths left out, chunking works.
        QStringList wanted;
        for (int i = 0; i < 400; i += 1) wanted << pathFor(i);
        wanted << QStringLiteral("/nope.png");
        QCOMPARE(db.queryImagesByPaths(wanted).size(), 400);
    }

    void similarityRankingOverKeysMatchesRecords() {
        QVector<ImageRecord> records;
        QVector<ImageKey> keys;
        const QStringList hashes = {QStringLiteral("ffffffffffffffff"), QStringLiteral("fffffffffffffff0"),
                                    QStringLiteral("0000000000000000"), QString(),
                                    QStringLiteral("ffffffffffff0000"), QStringLiteral("fffffffffffffff0")};
        for (int i = 0; i < hashes.size(); ++i) {
            ImageRecord r = recordFor(i);
            r.dhash = hashes.at(i);
            records.append(r);
            keys.append(ImageKey{r.path, r.dhash});
        }
        const QString target = QStringLiteral("ffffffffffffffff");
        QCOMPARE(pathsOf(FilterState::rankKeysBySimilarity(keys, target)),
                 pathsOf(FilterState::rankBySimilarity(records, target)));
    }

    void onlyTheNewestRequestIsDelivered() {
        QTemporaryDir dir;
        const QString dbPath = dir.filePath(QStringLiteral("index.db"));
        Database db(dbPath);
        QVERIFY(fillDatabase(db, 300));
        GalleryQuery query(dbPath);
        QSignalSpy finished(&query, &GalleryQuery::finished);

        QueryFilter a;
        QueryFilter b;
        b.folderScope = FolderScope::Subfolder;
        b.subfolder = QStringLiteral("sub1");
        QueryFilter c;
        c.searchTerm = QStringLiteral("img00002");
        query.request(a);
        query.request(b);
        const quint64 last = query.request(c);
        QVERIFY(query.isPending());
        QTRY_VERIFY(!query.isPending());
        QTest::qWait(50);
        QCOMPARE(finished.count(), 1);
        const auto result = finished.first().at(0).value<GalleryQueryResult>();
        QCOMPARE(result.generation, last);
        QCOMPARE(result.paths, pathsOf(db.queryImageKeys(c)));
        for (int i = 0; i < result.paths.size(); ++i) {
            QCOMPARE(result.rowOfPath.value(result.paths.at(i)), i);
        }
    }

    void similarityQueryRanksOnTheWorker() {
        QTemporaryDir dir;
        const QString dbPath = dir.filePath(QStringLiteral("index.db"));
        Database db(dbPath);
        QVERIFY(fillDatabase(db, 20));
        QVERIFY(db.updateImageFeatures(pathFor(3), 8, 8, QStringLiteral("square"), QStringLiteral("red"),
                                       1, 2, 3, QStringLiteral("ffffffffffffffff"), QString()));
        QVERIFY(db.updateImageFeatures(pathFor(5), 8, 8, QStringLiteral("square"), QStringLiteral("red"),
                                       1, 2, 3, QStringLiteral("0000000000000000"), QString()));
        GalleryQuery query(dbPath);
        QSignalSpy finished(&query, &GalleryQuery::finished);
        query.request(QueryFilter(), QStringLiteral("fffffffffffffff0"));
        QTRY_COMPARE(finished.count(), 1);
        const auto result = finished.first().at(0).value<GalleryQueryResult>();
        QCOMPARE(result.paths, QVector<QString>{pathFor(3)});
    }

    void refreshOf100kRowsStaysWithinAFrameOnTheGuiThread() {
        QTemporaryDir dir;
        const QString dbPath = dir.filePath(QStringLiteral("index.db"));
        {
            Database db(dbPath);
            QVERIFY(fillDatabase(db, 100000));
        }
        Database guiDb(dbPath);
        guiDb.getStats(); // the app's GUI connection is already open
        GalleryModel model;
        model.setPageLoader([&](const QStringList& paths) { return guiDb.queryImagesByPaths(paths); });
        GalleryQuery query(dbPath);
        QSignalSpy finished(&query, &GalleryQuery::finished);

        QElapsedTimer gui;
        gui.start();
        query.request(QueryFilter());
        qint64 guiMs = gui.elapsed();
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 60000);
        const auto result = finished.first().at(0).value<GalleryQueryResult>();
        QCOMPARE(result.paths.size(), 100000);

        gui.restart();
        model.setRows(result.paths, result.rowOfPath);
        guiMs += gui.elapsed();
        // What the view needs for the first screen: one page.
        gui.restart();
        for (int row = 0; row < 120; ++row) QVERIFY(model.getItem(row));
        const qint64 pageMs = gui.elapsed();
        qInfo("GUI thread, 100k-row refresh: request + reset %lld ms, first page %lld ms", guiMs, pageMs);
        QVERIFY2(guiMs <= 16 * kSlowdown, qPrintable(QString::number(guiMs)));
        QVERIFY2(pageMs <= 50 * kSlowdown, qPrintable(QString::number(pageMs)));
        QCOMPARE(model.rowCount(), 100000);
        QCOMPARE(model.loadedPageCount(), 1);

        // For comparison: the old refresh (full query + every record, GUI thread).
        gui.restart();
        GalleryModel eager;
        eager.setItems(guiDb.queryImages(QueryFilter()));
        qInfo("Old full refresh of the same rows: %lld ms", gui.elapsed());
        QCOMPARE(eager.rowCount(), 100000);
    }
};

Q_DECLARE_METATYPE(OmniView::GalleryQueryResult)

OMNIVIEW_TEST_MAIN(GalleryPagingTest)
#include "test_gallery_paging.moc"
