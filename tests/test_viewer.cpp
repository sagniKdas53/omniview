// Asynchronous viewer decode with prefetch (REVIEW M46).
#include <QApplication>
#include <QColor>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QTemporaryDir>
#include <QThread>
#include <QtTest>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <utility>

#include "ColorUtils.h"
#include "ImageDecoder.h"
#include "TestSupport.h"
#include "ViewerWindow.h"

using namespace OmniView;

namespace {

const QColor kColors[] = {Qt::red, Qt::green, Qt::blue, Qt::yellow, Qt::cyan, Qt::magenta};

// Holds every decode until opened. Opens itself on destruction so a failed
// test never leaves a pool thread blocked while the viewer waits for it.
struct DecodeGate {
    std::mutex mutex;
    std::condition_variable cv;
    bool open = false;
    std::atomic<int> started{0};
    std::atomic<int> onGuiThread{0};

    void release() {
        {
            const std::lock_guard<std::mutex> lock(mutex);
            open = true;
        }
        cv.notify_all();
    }
    void wait() {
        std::unique_lock<std::mutex> lock(mutex);
        cv.wait(lock, [this]() { return open; });
    }
};

struct GateGuard {
    explicit GateGuard(std::shared_ptr<DecodeGate> g) : gate(std::move(g)) {}
    ~GateGuard() { gate->release(); }
    GateGuard(const GateGuard&) = delete;
    GateGuard& operator=(const GateGuard&) = delete;
    GateGuard(GateGuard&&) = delete;
    GateGuard& operator=(GateGuard&&) = delete;
    std::shared_ptr<DecodeGate> gate;
};

ImageDecoder::DecodeFunction gatedDecode(const std::shared_ptr<DecodeGate>& gate, QThread* guiThread) {
    return [gate, guiThread](const QString& path, const QSize& box, QSize* original, QString* error) {
        ++gate->started;
        if (QThread::currentThread() == guiThread) ++gate->onGuiThread;
        gate->wait();
        return ColorUtils::loadImage(path, box, original, error);
    };
}

QVector<ImageRecord> colouredImages(const QTemporaryDir& tmp, int n, int w = 64, int h = 48) {
    QVector<ImageRecord> items;
    for (int i = 0; i < n; ++i) {
        ImageRecord r;
        r.path = tmp.filePath(QStringLiteral("img%1.png").arg(i));
        r.filename = QFileInfo(r.path).fileName();
        r.width = w;
        r.height = h;
        QImage img(w, h, QImage::Format_RGB32);
        img.fill(kColors[i % 6]);
        img.save(r.path);
        items.append(r);
    }
    return items;
}

QColor centreColour(const QImage& img) {
    return img.pixelColor(img.width() / 2, img.height() / 2);
}

} // namespace

class ViewerTest : public QObject {
    Q_OBJECT

private slots:
    void navigationReturnsBeforeDecodeFinishes() {
        QTemporaryDir tmp;
        const auto items = colouredImages(tmp, 3);
        auto gate = std::make_shared<DecodeGate>();
        ViewerWindow viewer;
        GateGuard guard(gate);
        viewer.decoder()->setDecodeFunction(gatedDecode(gate, QThread::currentThread()));

        viewer.showImage(items, 0);
        QVERIFY(viewer.isLoading());
        QElapsedTimer timer;
        timer.start();
        QTest::keyClick(&viewer, Qt::Key_Right);
        QCOMPARE(viewer.currentIndex(), 1);
        QVERIFY(viewer.isLoading());               // decode still blocked
        QVERIFY(timer.elapsed() < 1000);
        QTRY_VERIFY(gate->started.load() >= 1);

        gate->release();
        QTRY_VERIFY(!viewer.isLoading());
        QCOMPARE(centreColour(viewer.currentImage()), QColor(kColors[1]));
        QCOMPARE(gate->onGuiThread.load(), 0);
    }

    void rapidNavigationShowsFinalImage() {
        QTemporaryDir tmp;
        const auto items = colouredImages(tmp, 5);
        auto gate = std::make_shared<DecodeGate>();
        ViewerWindow viewer;
        GateGuard guard(gate);
        viewer.decoder()->setDecodeFunction(gatedDecode(gate, QThread::currentThread()));

        viewer.showImage(items, 2);
        QTest::keyClick(&viewer, Qt::Key_Left);
        QTest::keyClick(&viewer, Qt::Key_Right);
        QTest::keyClick(&viewer, Qt::Key_Left);
        QCOMPARE(viewer.currentIndex(), 1);
        gate->release();
        QTRY_VERIFY(!viewer.isLoading());
        QCOMPARE(centreColour(viewer.currentImage()), QColor(kColors[1]));
        // Results for the items we moved through must not replace the image later.
        QTest::qWait(100);
        QCOMPARE(centreColour(viewer.currentImage()), QColor(kColors[1]));
    }

    void showsThumbnailPreviewWhileDecoding() {
        QTemporaryDir tmp;
        const auto items = colouredImages(tmp, 2, 400, 300);
        auto gate = std::make_shared<DecodeGate>();
        ViewerWindow viewer;
        GateGuard guard(gate);
        viewer.decoder()->setDecodeFunction(gatedDecode(gate, QThread::currentThread()));
        viewer.setPreviewProvider([](const QString&) {
            QPixmap thumb(40, 30);
            thumb.fill(Qt::black);
            return thumb;
        });
        viewer.resize(900, 700);
        viewer.showImage(items, 0);
        QVERIFY(QTest::qWaitForWindowExposed(&viewer));
        QVERIFY(viewer.isLoading());
        QCOMPARE(viewer.currentImage().size(), QSize(40, 30));
        QCOMPARE(centreColour(viewer.currentImage()), QColor(Qt::black));
        const double previewZoom = viewer.zoomFactor();

        gate->release();
        QTRY_VERIFY(!viewer.isLoading());
        QCOMPARE(viewer.currentImage().size(), QSize(400, 300));
        QCOMPARE(centreColour(viewer.currentImage()), QColor(kColors[0]));
        // The preview was laid out at the record's real size, so fit is unchanged.
        QCOMPARE(viewer.zoomFactor(), previewZoom);
    }

    void neighboursArePrefetched() {
        QTemporaryDir tmp;
        const auto items = colouredImages(tmp, 5);
        ViewerWindow viewer;
        viewer.showImage(items, 2);
        QTRY_VERIFY(!viewer.isLoading());
        QTRY_COMPARE(viewer.decodeCache().count(), 3);

        // Next is already decoded: shown without a loading phase.
        QTest::keyClick(&viewer, Qt::Key_Right);
        QVERIFY(!viewer.isLoading());
        QCOMPARE(centreColour(viewer.currentImage()), QColor(kColors[3]));
        QTest::keyClick(&viewer, Qt::Key_Left);
        QVERIFY(!viewer.isLoading());
        QCOMPARE(centreColour(viewer.currentImage()), QColor(kColors[2]));
    }

    void decodeCacheStaysWithinBudget() {
        QTemporaryDir tmp;
        const auto items = colouredImages(tmp, 6, 300, 200);
        ViewerWindow viewer;
        viewer.showImage(items, 0);
        for (int i = 0; i < items.size(); ++i) {
            QTRY_VERIFY(!viewer.isLoading());
            QVERIFY(viewer.decodeCache().count() <= ViewerWindow::DECODE_CACHE_ENTRIES);
            QVERIFY(viewer.decodeCache().bytes() <= ViewerWindow::DECODE_CACHE_BYTES);
            QTest::keyClick(&viewer, Qt::Key_Right);
        }
        viewer.close();
        QCOMPARE(viewer.decodeCache().count(), 0);
        QCOMPARE(viewer.decodeCache().bytes(), qint64(0));
    }

    void cacheEvictsByBytesButKeepsNewest() {
        auto entry = [](const QString& path, int w) {
            DecodedImage d;
            d.path = path;
            d.image = QImage(w, 100, QImage::Format_ARGB32);
            d.image.fill(Qt::white);
            return d;
        };
        const qint64 oneImage = entry(QStringLiteral("a"), 100).cost();
        DecodedImageCache cache(3, oneImage * 2);
        cache.insert(entry(QStringLiteral("a"), 100));
        cache.insert(entry(QStringLiteral("b"), 100));
        QCOMPARE(cache.count(), 2);
        QVERIFY(cache.find(QStringLiteral("a")));     // a is now most recent
        cache.insert(entry(QStringLiteral("c"), 100)); // over budget: b goes
        QCOMPARE(cache.count(), 2);
        QVERIFY(cache.contains(QStringLiteral("a")));
        QVERIFY(!cache.contains(QStringLiteral("b")));
        QVERIFY(cache.bytes() <= cache.maxBytes());

        cache.insert(entry(QStringLiteral("huge"), 1000)); // alone over budget
        QCOMPARE(cache.count(), 1);
        QVERIFY(cache.contains(QStringLiteral("huge")));
    }

    void reopenedListNeverShowsAnInFlightOldDecode() {
        QTemporaryDir tmp;
        auto items = colouredImages(tmp, 1);
        auto gate = std::make_shared<DecodeGate>();
        ViewerWindow viewer;
        GateGuard guard(gate);
        viewer.decoder()->setDecodeFunction(gatedDecode(gate, QThread::currentThread()));
        viewer.showImage(items, 0);
        QTRY_COMPARE(gate->started.load(), 1);   // old decode is running

        // The file changes and the gallery reopens the viewer on it.
        QImage changed(64, 48, QImage::Format_RGB32);
        changed.fill(Qt::white);
        QVERIFY(changed.save(items.first().path));
        viewer.showImage(items, 0);
        QTRY_COMPARE(gate->started.load(), 2);   // decoded again, not skipped

        gate->release();
        QTRY_VERIFY(!viewer.isLoading());
        QTest::qWait(100);
        QCOMPARE(centreColour(viewer.currentImage()), QColor(Qt::white));
    }

    void freeDecoderSlotIsUsedWhileAnotherDecodeRuns() {
        QTemporaryDir tmp;
        const auto items = colouredImages(tmp, 2);
        auto gate = std::make_shared<DecodeGate>();
        ImageDecoder decoder(QSize(1000, 1000));
        GateGuard guard(gate);
        decoder.setDecodeFunction(gatedDecode(gate, QThread::currentThread()));
        decoder.setWanted({items.at(0).path});
        QTRY_COMPARE(gate->started.load(), 1);
        decoder.setWanted({items.at(1).path}); // one queued, one slot free
        QTRY_COMPARE(gate->started.load(), 2);
        gate->release();
    }

    void prefetchNeverEvictsTheCurrentNeighbourhood() {
        QTemporaryDir tmp;
        const auto items = colouredImages(tmp, 5);
        ViewerWindow viewer;
        viewer.showImage(items, 2);
        QTRY_COMPARE(viewer.decodeCache().count(), 3);
        QTest::keyClick(&viewer, Qt::Key_Right);      // now at 3: wants 2, 3, 4
        QTRY_VERIFY(viewer.decodeCache().contains(items.at(4).path));
        QVERIFY(viewer.decodeCache().contains(items.at(2).path));
        QVERIFY(viewer.decodeCache().contains(items.at(3).path));
        QVERIFY(!viewer.decodeCache().contains(items.at(1).path));
        QTest::keyClick(&viewer, Qt::Key_Left);       // back to 2: no decode needed
        QVERIFY(!viewer.isLoading());
        QCOMPARE(centreColour(viewer.currentImage()), QColor(kColors[2]));
    }

    void failedDecodeIsReportedAsync() {
        QTemporaryDir tmp;
        ImageRecord bad;
        bad.path = tmp.filePath(QStringLiteral("broken.png"));
        bad.filename = QStringLiteral("broken.png");
        QFile f(bad.path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not an image");
        f.close();
        ViewerWindow viewer;
        viewer.showImage({bad}, 0);
        QTRY_VERIFY(!viewer.isLoading());
        QVERIFY(viewer.currentImage().isNull());
    }
};

OMNIVIEW_TEST_MAIN(ViewerTest)
#include "test_viewer.moc"
