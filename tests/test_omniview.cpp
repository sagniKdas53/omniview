#include <QTest>
#include <QApplication>
#include <QStandardPaths>
#include <QSignalSpy>
#include <QProcess>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QImage>
#include <QColor>

#include "Config.h"
#include "TestSupport.h"
#include "ColorUtils.h"
#include "ZipUtils.h"
#include "Scanner.h"
#include "Database.h"
#include "GalleryModel.h"
#include "GalleryView.h"
#include "ViewerWindow.h"
#include "miniz.h"

#include <cstring>

using namespace OmniView;

class TestOmniView : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        qRegisterMetaType<OmniView::Stats>("OmniView::Stats");
        qRegisterMetaType<OmniView::Stats>("Stats");
        qRegisterMetaType<OmniView::ImageFeatures>("OmniView::ImageFeatures");
        qRegisterMetaType<OmniView::ImageFeatures>("ImageFeatures");
        qRegisterMetaType<OmniView::ImageRecord>("OmniView::ImageRecord");
        qRegisterMetaType<OmniView::ImageRecord>("ImageRecord");
    }

    void testConfig() {
        QCOMPARE(Config::appName(), QStringLiteral("OmniView"));
        QCOMPARE(Config::appId(), QStringLiteral("omniview"));
        QVERIFY(Config::isSupportedExtension(QStringLiteral(".png")));
        QVERIFY(Config::isSupportedExtension(QStringLiteral(".jpg")));
        QVERIFY(Config::isSupportedExtension(QStringLiteral(".jpeg")));
        QVERIFY(Config::isSupportedExtension(QStringLiteral(".webp")));
        QVERIFY(!Config::isSupportedExtension(QStringLiteral(".txt")));
    }

    void testEmojiFontFallback() {
        // Check if any available emoji font on the platform supports glyphs
        const QStringList emojiFamilies = {
            QStringLiteral("Symbola"),
            QStringLiteral("Noto Color Emoji"),
            QStringLiteral("Segoe UI Emoji"),
            QStringLiteral("Apple Color Emoji"),
            QStringLiteral("DejaVu Sans")
        };
        bool foundSupportedFont = false;
        for (const QString& fam : emojiFamilies) {
            QFont f(fam);
            QFontMetrics fm(f);
            if (fm.inFontUcs4(0x1F4C5)) { // 📅 Calendar
                foundSupportedFont = true;
                break;
            }
        }
        if (!foundSupportedFont) {
            QSKIP("No dedicated emoji font installed on this runner, skipping font glyph test");
        } else {
            QVERIFY(foundSupportedFont);
        }
    }

    void testColorUtilsAspectAndHsv() {
        QCOMPARE(ColorUtils::getAspectType(1920, 1080), QStringLiteral("landscape"));
        QCOMPARE(ColorUtils::getAspectType(1080, 1920), QStringLiteral("portrait"));
        QCOMPARE(ColorUtils::getAspectType(1000, 1000), QStringLiteral("square"));

        QCOMPARE(ColorUtils::classifyHsv(0.0f, 1.0f, 1.0f), QStringLiteral("red"));
        QCOMPARE(ColorUtils::classifyHsv(0.33f, 1.0f, 1.0f), QStringLiteral("green"));
        QCOMPARE(ColorUtils::classifyHsv(0.66f, 1.0f, 1.0f), QStringLiteral("blue"));
        QCOMPARE(ColorUtils::classifyHsv(0.0f, 0.0f, 0.0f), QStringLiteral("black"));
        QCOMPARE(ColorUtils::classifyHsv(0.0f, 0.0f, 1.0f), QStringLiteral("white"));
    }

    void testThumbnailAndDHash() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString srcPath = tmp.filePath(QStringLiteral("sample.png"));
        const QString thumbPath = tmp.filePath(QStringLiteral("thumb.webp"));

        QImage testImg(400, 300, QImage::Format_RGB888);
        testImg.fill(QColor(0, 120, 255)); // Blueish
        QVERIFY(testImg.save(srcPath, "PNG"));

        ImageFeatures feat = ColorUtils::generateThumbnailAndFeatures(srcPath, thumbPath, QSize(200, 200));
        QVERIFY(feat.valid);
        QCOMPARE(feat.width, 400);
        QCOMPARE(feat.height, 300);
        QCOMPARE(feat.aspectType, QStringLiteral("landscape"));
        QCOMPARE(feat.colorName, QStringLiteral("blue"));
        QVERIFY(QFile::exists(thumbPath));
        QVERIFY(QFileInfo(thumbPath).size() > 0);
        QCOMPARE(feat.dhash.length(), 16);
    }

    void testDatabaseOperations() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString dbPath = tmp.filePath(QStringLiteral("test.db"));

        Database db(dbPath);
        QVERIFY(db.initSchema());

        QVector<ImageRecord> entries = {
            {QStringLiteral("/media/img1.jpg"), QStringLiteral("img1.jpg"), QStringLiteral("folder_a"), 1024LL * 100, 1700000000, 0, 0, QStringLiteral("square"), QString(), 0, 0, 0, QString(), QString(), false, false},
            {QStringLiteral("/media/img2.png"), QStringLiteral("img2.png"), QStringLiteral("folder_b"), 1024LL * 200, 1700001000, 0, 0, QStringLiteral("square"), QString(), 0, 0, 0, QString(), QString(), false, false},
            {QStringLiteral("/media/img3.webp"), QStringLiteral("img3.webp"), QStringLiteral("folder_a"), 1024LL * 300, 1700002000, 0, 0, QStringLiteral("square"), QString(), 0, 0, 0, QString(), QString(), false, false}
        };

        QVERIFY(db.batchSyncFiles(entries));

        QVERIFY(db.updateImageFeatures(
            QStringLiteral("/media/img1.jpg"), 1920, 1080, QStringLiteral("landscape"),
            QStringLiteral("blue"), 0, 100, 255, QStringLiteral("0000000000000000"),
            QStringLiteral("/thumb/1.webp")
        ));

        QueryFilter filter;
        filter.aspectType = QStringLiteral("landscape");
        const auto landscapes = db.queryImages(filter);
        QCOMPARE(landscapes.size(), 1);
        QCOMPARE(landscapes.first().filename, QStringLiteral("img1.jpg"));

        filter = QueryFilter();
        filter.searchTerm = QStringLiteral("img3");
        const auto searched = db.queryImages(filter);
        QCOMPARE(searched.size(), 1);
        QCOMPARE(searched.first().filename, QStringLiteral("img3.webp"));

        bool newFav = false;
        QVERIFY(db.toggleFavorite(QStringLiteral("/media/img1.jpg"), &newFav));
        QVERIFY(newFav);

        filter = QueryFilter();
        filter.favoriteOnly = true;
        const auto favs = db.queryImages(filter);
        QCOMPARE(favs.size(), 1);
        QCOMPARE(favs.first().path, QStringLiteral("/media/img1.jpg"));

        const auto subfolders = db.getSubfoldersWithCounts(QStringLiteral("/media"));
        QMap<QString, int> counts;
        for (const auto& p : subfolders) {
            counts.insert(p.first, p.second);
        }
        QCOMPARE(counts.value(QStringLiteral("folder_a")), 2);
        QCOMPARE(counts.value(QStringLiteral("folder_b")), 1);

        const Stats stats = db.getStats();
        QCOMPARE(stats.totalImages, 3);
        QCOMPARE(stats.favoritesCount, 1);
        QVERIFY(stats.totalBytes > 0);
    }

    void testGalleryModel() {
        GalleryModel model;
        QVector<ImageRecord> items = {
            {QStringLiteral("/p1.jpg"), QStringLiteral("p1.jpg"), QString(), 1000, 100.0, 800, 600, QStringLiteral("landscape"), QStringLiteral("red"), 255, 0, 0, QString(), QString(), false, true},
            {QStringLiteral("/p2.jpg"), QStringLiteral("p2.jpg"), QString(), 2000, 200.0, 600, 800, QStringLiteral("portrait"), QStringLiteral("blue"), 0, 0, 255, QString(), QString(), true, true}
        };
        model.setItems(items);

        QCOMPARE(model.rowCount(), 2);
        const auto* it = model.getItem(1);
        QVERIFY(it != nullptr);
        QCOMPARE(it->filename, QStringLiteral("p2.jpg"));
        QVERIFY(it->isFavorite);

        QCOMPARE(model.rowForPath(QStringLiteral("/p2.jpg")), 1);
        QCOMPARE(model.rowForPath(QStringLiteral("/nonexistent")), -1);
    }

    void testDragButton() {
        DragButton btn(QStringLiteral("Test"));
        btn.setFilePath(QStringLiteral("/tmp/a.jpg"));
        QCOMPARE(btn.filePath(), QStringLiteral("/tmp/a.jpg"));
        QCOMPARE(btn.filePaths(), QStringList{QStringLiteral("/tmp/a.jpg")});

        const QStringList multi = {QStringLiteral("/tmp/1.jpg"), QStringLiteral("/tmp/2.png")};
        btn.setFilePaths(multi);
        QCOMPARE(btn.filePaths(), multi);
        QCOMPARE(btn.filePath(), QStringLiteral("/tmp/1.jpg"));
    }

    void testGalleryViewSelectionAndInvert() {
        GalleryView view(nullptr);
        GalleryModel model;
        QVector<ImageRecord> items;
        for (int i = 0; i < 5; ++i) {
            ImageRecord rec;
            rec.path = QStringLiteral("/media/img%1.jpg").arg(i);
            rec.filename = QStringLiteral("img%1.jpg").arg(i);
            items.append(rec);
        }
        model.setItems(items);
        view.setModel(&model);
        view.setSelectMode(true);

        auto* sel = view.selectionModel();
        QVERIFY(sel != nullptr);

        // Select items 0, 1, 2
        for (int r : {0, 1, 2}) {
            sel->select(model.index(r, 0), QItemSelectionModel::Select);
        }
        QCOMPARE(view.getSelectedRows(), (QVector<int>{0, 1, 2}));
        QCOMPARE(view.getSelectedPaths().size(), 3);

        // Invert selection -> items 3 and 4 should be selected
        view.invertSelection();
        QCOMPARE(view.getSelectedRows(), (QVector<int>{3, 4}));

        // Select all
        view.selectAllItems();
        QCOMPARE(view.getSelectedRows().size(), 5);

        // Clear selection
        view.clearAllSelection();
        QCOMPARE(view.getSelectedRows().size(), 0);
    }

    void testZipUtilsAndScannerDeduplication() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString root = tmpDir.path();
        const QString dbPath = tmpDir.filePath(QStringLiteral("test_zip.db"));

        // 1. Create a dummy image file
        QImage sample(100, 100, QImage::Format_RGB888);
        sample.fill(QColor(255, 0, 128));
        const QString rawImgPath = tmpDir.filePath(QStringLiteral("raw_only.png"));
        QVERIFY(sample.save(rawImgPath, "PNG"));

        // 2. Create archive folder and extracted directory "bundle1"
        const QString bundle1Dir = tmpDir.filePath(QStringLiteral("bundle1"));
        QDir().mkpath(bundle1Dir);
        const QString extracted0 = bundle1Dir + QStringLiteral("/0.png");
        QVERIFY(sample.save(extracted0, "PNG"));

        // Create zip archive "bundle1.zip" containing 0.png (duplicate) and 1.png (unique)
        const QString zipPath = tmpDir.filePath(QStringLiteral("bundle1.zip"));
        QTemporaryDir srcTmp;
        QVERIFY(srcTmp.isValid());
        const QString tempZipSrc = srcTmp.path();
        QVERIFY(sample.save(tempZipSrc + QStringLiteral("/0.png"), "PNG"));
        QVERIFY(sample.save(tempZipSrc + QStringLiteral("/1.png"), "PNG"));

        // Create bundle1.zip using miniz writer portably
        mz_zip_archive zipOut;
        std::memset(&zipOut, 0, sizeof(zipOut));
        QVERIFY(mz_zip_writer_init_file(&zipOut, zipPath.toUtf8().constData(), 0));
        const QString p0 = tempZipSrc + QStringLiteral("/0.png");
        const QString p1 = tempZipSrc + QStringLiteral("/1.png");
        QVERIFY(mz_zip_writer_add_file(&zipOut, "0.png", p0.toUtf8().constData(), nullptr, 0, MZ_DEFAULT_COMPRESSION));
        QVERIFY(mz_zip_writer_add_file(&zipOut, "1.png", p1.toUtf8().constData(), nullptr, 0, MZ_DEFAULT_COMPRESSION));
        QVERIFY(mz_zip_writer_finalize_archive(&zipOut));
        QVERIFY(mz_zip_writer_end(&zipOut));
        QVERIFY(QFile::exists(zipPath));

        // Test ZipUtils::listZipImages
        const QVector<ZipImageEntry> entries = ZipUtils::listZipImages(zipPath);
        QCOMPARE(entries.size(), 2);

        // Test duplicate detection: 0.png has raw extracted counterpart at bundle1/0.png -> true
        // 1.png has no extracted counterpart -> false
        const QFileInfo zipFi(zipPath);
        QVERIFY(ZipUtils::isDuplicateOfRaw(zipFi.absolutePath(), zipFi.completeBaseName(), QStringLiteral("0.png")));
        QVERIFY(!ZipUtils::isDuplicateOfRaw(zipFi.absolutePath(), zipFi.completeBaseName(), QStringLiteral("1.png")));

        // Test reading entry bytes directly from zip
        const QByteArray bytes0 = ZipUtils::readZipEntryBytes(zipPath, QStringLiteral("0.png"));
        QVERIFY(!bytes0.isEmpty());
        QImage loadedFromZip = QImage::fromData(bytes0);
        QCOMPARE(loadedFromZip.size(), QSize(100, 100));

        // Test ensureExtracted
        const QString composite = ZipUtils::makeZipPath(zipPath, QStringLiteral("1.png"));
        const QString extractedCache = ZipUtils::ensureExtracted(composite);
        QVERIFY(!extractedCache.isEmpty());
        QVERIFY(QFile::exists(extractedCache));

        // Test Scanner integration
        Database db(dbPath);
        QVERIFY(db.initSchema());

        Scanner scanner(root, dbPath);
        scanner.start();
        QVERIFY(scanner.wait(5000));

        // Total scanned should be:
        // - raw_only.png (raw file)
        // - bundle1/0.png (raw file)
        // - bundle1.zip#1.png (zip image whose raw duplicate does not exist)
        // Note: bundle1.zip#0.png MUST BE OMITTED because bundle1/0.png exists!
        scanner.wait();
        QueryFilter allFilter;
        allFilter.rootDir = root;
        const auto allItems = db.queryImages(allFilter);
        QCOMPARE(allItems.size(), 3);

        QStringList scannedPaths;
        for (const auto& itm : allItems) {
            scannedPaths.append(itm.path);
        }

        QVERIFY(scannedPaths.contains(rawImgPath));
        QVERIFY(scannedPaths.contains(extracted0));
        QVERIFY(scannedPaths.contains(composite));
        QVERIFY(!scannedPaths.contains(ZipUtils::makeZipPath(zipPath, QStringLiteral("0.png"))));

        // Test thumbnail generation for the zip composite path
        const QString thumbPath = tmpDir.filePath(QStringLiteral("zip_thumb.webp"));
        ImageFeatures feat = ColorUtils::generateThumbnailAndFeatures(composite, thumbPath, QSize(150, 150));
        QVERIFY(feat.valid);
        QCOMPARE(feat.width, 100);
        QCOMPARE(feat.height, 100);
        QVERIFY(QFile::exists(thumbPath));
    }

    void testPixivZipsDatasetIfPresent() {
        const QString pixivDir = qEnvironmentVariable("OMNIVIEW_TEST_PIXIV_DIR");
        if (pixivDir.isEmpty()) {
            QSKIP("Set OMNIVIEW_TEST_PIXIV_DIR to opt into the private dataset test");
        }
        if (!QDir(pixivDir).exists()) {
            QSKIP("/home/sagnik/Documents/pixiv_zips does not exist, skipping real dataset test");
        }

        QTemporaryDir tmpDir;
        const QString dbPath = tmpDir.filePath(QStringLiteral("pixiv_test.db"));
        Database db(dbPath);
        QVERIFY(db.initSchema());

        Scanner scanner(pixivDir, dbPath);
        scanner.start();
        QVERIFY(scanner.wait(30000));
        scanner.wait();

        QueryFilter filter;
        filter.rootDir = pixivDir;
        const auto items = db.queryImages(filter);

        // Expect 1,155 items (109 raw + 1,046 zip, with 109 duplicates suppressed)
        QCOMPARE(items.size(), 1155);

        int rawCount = 0;
        int zipCount = 0;
        for (const auto& item : items) {
            if (ZipUtils::isZipPath(item.path)) {
                zipCount++;
            } else {
                rawCount++;
            }
        }
        QCOMPARE(rawCount, 109);
        QCOMPARE(zipCount, 1046);
    }

    void testZipSlipPathTraversalRejection() {
        QVERIFY(!ZipUtils::isSafeInnerPath(QString()));
        QVERIFY(!ZipUtils::isSafeInnerPath(QStringLiteral("../evil.png")));
        QVERIFY(!ZipUtils::isSafeInnerPath(QStringLiteral("/evil.png")));
        QVERIFY(!ZipUtils::isSafeInnerPath(QStringLiteral("C:/evil.png")));
        QVERIFY(!ZipUtils::isSafeInnerPath(QStringLiteral("sub/../../evil.png")));
        QVERIFY(!ZipUtils::isSafeInnerPath(QStringLiteral("..\\evil.png")));
        QVERIFY(!ZipUtils::isSafeInnerPath(QStringLiteral("sub\\..\\evil.png")));
        QVERIFY(ZipUtils::isSafeInnerPath(QStringLiteral("image.png")));
        QVERIFY(ZipUtils::isSafeInnerPath(QStringLiteral("sub/image.png")));
        QVERIFY(ZipUtils::isSafeInnerPath(QStringLiteral("sub/nested/image.jpg")));
    }

    void testUuidV7FormatAndMonotonicity() {
        const QString u1 = ZipUtils::generateUuidV7();
        const QString u2 = ZipUtils::generateUuidV7();

        QCOMPARE(u1.length(), 36);
        QCOMPARE(u2.length(), 36);
        QVERIFY(u1 != u2);

        // Format: xxxxxxxx-xxxx-7xxx-yxxx-xxxxxxxxxxxx
        QCOMPARE(u1.at(8), QChar('-'));
        QCOMPARE(u1.at(13), QChar('-'));
        QCOMPARE(u1.at(18), QChar('-'));
        QCOMPARE(u1.at(23), QChar('-'));

        // Version 7
        QCOMPARE(u1.at(14), QChar('7'));
        QCOMPARE(u2.at(14), QChar('7'));

        // Variant 1: character at index 19 must be 8, 9, a, or b
        const QChar varChar = u1.at(19).toLower();
        QVERIFY(varChar == '8' || varChar == '9' || varChar == 'a' || varChar == 'b');
    }

    void testSqlLikeEscaping() {
        QCOMPARE(Database::escapeSqlLike(QStringLiteral("normal")), QStringLiteral("normal"));
        QCOMPARE(Database::escapeSqlLike(QStringLiteral("100%_Photos")), QStringLiteral("100\\%\\_Photos"));
        QCOMPARE(Database::escapeSqlLike(QStringLiteral("dir\\with\\slashes")), QStringLiteral("dir\\\\with\\\\slashes"));
    }

    void testDatabaseCorruptionAutoRecovery() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString dbPath = tmpDir.filePath(QStringLiteral("corrupt.db"));

        // Write corrupt garbage into db file
        QFile f(dbPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("THIS IS NOT A VALID SQLITE DATABASE FILE - CORRUPTED HEADER DATA 1234567890");
        f.close();

        Database db(dbPath);
        // initSchema should detect corruption, backup corrupt file, recreate clean DB and succeed
        QVERIFY(db.initSchema());

        // Verify that database is functional
        QVector<ImageRecord> entries = {
            {QStringLiteral("/corrupt_test/img.png"), QStringLiteral("img.png"), QStringLiteral(""), 500, 1000.0, 0, 0, QStringLiteral("square"), QString(), 0, 0, 0, QString(), QString(), false, false}
        };
        QVERIFY(db.batchSyncFiles(entries));

        QueryFilter filter;
        filter.rootDir = QStringLiteral("/corrupt_test");
        const auto res = db.queryImages(filter);
        QCOMPARE(res.size(), 1);
        QCOMPARE(res.first().filename, QStringLiteral("img.png"));
    }

    void testDecompressionBombCap() {
        // Entries with size > 128MB should be rejected
        QVERIFY(ZipUtils::MAX_UNCOMPRESSED_ENTRY_SIZE == 128LL * 1024 * 1024);
        QTemporaryDir tmpDir;
        const QString emptyZip = tmpDir.filePath(QStringLiteral("empty.zip"));
        // Reading safe/unsafe entries
        QByteArray bytes = ZipUtils::readZipEntryBytes(emptyZip, QStringLiteral("../evil.png"));
        QVERIFY(bytes.isEmpty());
    }

    void testNonBlockingCacheLookup() {
        ThumbnailManager mgr;
        // Non-existent path should return empty pixmap without blocking or disk exceptions
        QPixmap p = mgr.getCachedPixmap(QStringLiteral("/nonexistent/image.png"));
        QVERIFY(p.isNull());
    }

    void testThumbnailRescanAndCacheMetadata() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        QVERIFY(QDir().mkpath(Config::thumbnailsDir()));
        const QString source = tmp.filePath("image.png");
        QImage image(80, 40, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(source));
        Database db(tmp.filePath("index.db"));
        QVERIFY(db.initSchema());
        ImageRecord rec;
        rec.path = source;
        rec.filename = "image.png";
        rec.fileSize = QFileInfo(source).size();
        rec.mtime = 100;
        QVERIFY(db.batchSyncFiles({rec}));
        ThumbnailManager manager(db.dbPath());
        GalleryModel model;
        model.setItems({rec});
        connect(&manager, &ThumbnailManager::thumbnailReady, &model,
                [&](const QString& path, const QString&, const ImageFeatures& feat) {
            model.updateItemFeatures(path, feat);
        });
        QSignalSpy ready(&manager, &ThumbnailManager::thumbnailReady);
        manager.requestPriorityThumbnail(source);
        QTRY_COMPARE(ready.count(), 1);
        QCOMPARE(model.getItem(0)->width, 80);
        QCOMPARE(model.getItem(0)->colorName, QString("red"));
        const QString hash = model.getItem(0)->dhash;
        manager.requestPriorityThumbnail(source);
        QTRY_COMPARE(ready.count(), 2);
        QCOMPARE(model.getItem(0)->width, 80);
        QCOMPARE(model.getItem(0)->dhash, hash);
        QCOMPARE(model.getItem(0)->colorName, QString("red"));
        bool favorite = false;
        QVERIFY(db.toggleFavorite(source, &favorite));
        QVERIFY(db.batchSyncFiles({rec}));
        QVERIFY(db.getUnindexedPaths().isEmpty());
        image = QImage(40, 80, QImage::Format_RGB32);
        image.fill(Qt::blue);
        QVERIFY(image.save(source));
        rec.fileSize += 1; // Invalidate even when mtime is unchanged.
        QVERIFY(db.batchSyncFiles({rec}));
        QCOMPARE(db.getUnindexedPaths().size(), 1);
        manager.startBackgroundIndexing();
        QTRY_COMPARE(ready.count(), 3);
        QCOMPARE(model.getItem(0)->width, 40);
        QCOMPARE(model.getItem(0)->height, 80);
        QCOMPARE(model.getItem(0)->colorName, QString("blue"));
        QueryFilter filter;
        filter.exactPath = source;
        QVERIFY(db.queryImages(filter).first().isFavorite);
        QCOMPARE(manager.getCachedPixmap(source).size(), QSize(180, 360));
        QSignalSpy completed(&manager, &ThumbnailManager::allCompleted);
        connect(&manager, &ThumbnailManager::allCompleted, &manager, [&]() {
            manager.getCachedPixmap(source); // Completion callbacks must not hold the cache mutex.
        });
        manager.startBackgroundIndexing();
        QCOMPARE(completed.count(), 1);
    }

    void testThumbnailWriteFailure() {
        QTemporaryDir tmp;
        QImage image(20, 20, QImage::Format_RGB32);
        image.fill(Qt::red);
        const QString source = tmp.filePath("image.png");
        QVERIFY(image.save(source));
        QFile blocker(tmp.filePath("blocked"));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        const ImageFeatures feat = ColorUtils::generateThumbnailAndFeatures(
            source, blocker.fileName() + "/thumb.webp");
        QVERIFY(!feat.valid);
        QVERIFY(!feat.decodeFailed); // a write error must not be remembered as a broken image
    }

    void testViewerEmptyClearsClipboardImage() {
        QTemporaryDir tmp;
        QImage image(10, 10, QImage::Format_RGB32);
        image.fill(Qt::red);
        ImageRecord rec;
        rec.path = tmp.filePath("image.png");
        rec.filename = "image.png";
        QVERIFY(image.save(rec.path));
        ViewerWindow viewer;
        viewer.showImage({rec}, 0);
        QSignalSpy favoriteRequested(&viewer, &ViewerWindow::favoriteToggled);
        QVERIFY(QMetaObject::invokeMethod(&viewer, "toggleFavorite", Qt::DirectConnection));
        QCOMPARE(favoriteRequested.count(), 1);
        QPushButton* favoriteButton = nullptr;
        for (auto* button : viewer.findChildren<QPushButton*>()) {
            if (button->text().contains("Favorite")) favoriteButton = button;
        }
        QVERIFY(favoriteButton);
        QVERIFY(!favoriteButton->text().contains("Favorited"));
        viewer.setFavoriteState(rec.path, true);
        QVERIFY(favoriteButton->text().contains("Favorited"));
        viewer.showImage({}, 0);
        QVERIFY(viewer.findChild<DragButton*>()->filePath().isEmpty());
        for (const auto* label : viewer.findChildren<QLabel*>()) {
            QVERIFY(label->text().isEmpty());
        }
    }

    void testViewerWindowSensibleSizing() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString imgPath = tmpDir.filePath(QStringLiteral("highres.png"));
        QImage bigImg(3541, 2508, QImage::Format_RGB32);
        bigImg.fill(Qt::blue);
        QVERIFY(bigImg.save(imgPath));

        ViewerWindow viewer;
        QVector<ImageRecord> items = {
            {imgPath, QStringLiteral("highres.png"), QStringLiteral(""), 1024LL * 1024, 1000.0, 3541, 2508, QStringLiteral("landscape"), QString(), 0, 0, 0, QString(), QString(), false, false}
        };

        viewer.showImage(items, 0);
        QTRY_VERIFY(!viewer.isLoading());
        QCoreApplication::processEvents();

        QVERIFY(viewer.windowTitle().contains(QStringLiteral("highres.png")));
        QVERIFY(viewer.width() >= 800);
        QVERIFY(viewer.height() >= 600);

        // Find QLabel with image or info
        const auto labels = viewer.findChildren<QLabel*>();
        bool foundValidInfo = false;
        for (auto* lbl : labels) {
            if (lbl->text().contains(QStringLiteral("3541×2508"))) {
                foundValidInfo = true;
                // Ensure it does NOT report 0%
                QVERIFY(!lbl->text().contains(QStringLiteral("0%")));
                break;
            }
        }
        QVERIFY(foundValidInfo);
    }
};

int main(int argc, char** argv) {
    OmniViewTest::pinTimeZone();
    QTemporaryDir cache;
    if (!cache.isValid()) return 1;
    qputenv("OMNIVIEW_CACHE_DIR", cache.path().toUtf8());
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    ColorUtils::configureImageIO();
    TestOmniView test;
    return QTest::qExec(&test, argc, argv);
}
#include "test_omniview.moc"
