// Archive handle cache and decompression budget (REVIEW M59, M15).
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QtTest>

#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

#include "ColorUtils.h"
#include "TestSupport.h"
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
    return QByteArray("page_") + QByteArray::number(i).rightJustified(4, '0') + ".png";
}

QByteArray smallData(int i) {
    return QByteArray("data-") + QByteArray::number(i);
}

QByteArray bigData(int i, int size) {
    QByteArray out(size, Qt::Uninitialized);
    for (int k = 0; k < size; ++k) out[k] = static_cast<char>((k * 31 + i * 7) & 0xFF);
    return out;
}

QString makeManyEntryZip(const QTemporaryDir& tmp, int n) {
    QVector<QPair<QByteArray, QByteArray>> entries;
    for (int i = 0; i < n; ++i) entries.append({entryName(i), smallData(i)});
    const QString path = tmp.filePath(QStringLiteral("many.zip"));
    return writeZip(path, entries) ? path : QString();
}

} // namespace

class ArchiveCacheTest : public QObject {
    Q_OBJECT

private slots:
    void init() {
        ZipUtils::releaseThreadArchiveCache();
    }

    void readingManyEntriesOpensArchiveOnce() {
        QTemporaryDir tmp;
        const QString zip = makeManyEntryZip(tmp, 1000);
        QVERIFY(!zip.isEmpty());
        const int before = ZipUtils::archiveOpenCount();
        for (int i = 0; i < 1000; ++i) {
            QCOMPARE(ZipUtils::readZipEntryBytes(zip, QString::fromLatin1(entryName(i))), smallData(i));
        }
        QCOMPARE(ZipUtils::archiveOpenCount() - before, 1);
        // Case-sensitive, exact lookup still holds with the index.
        QVERIFY(ZipUtils::readZipEntryBytes(zip, QStringLiteral("PAGE_0001.PNG")).isEmpty());
        QVERIFY(ZipUtils::readZipEntryBytes(zip, QStringLiteral("missing.png")).isEmpty());
    }

    void workersOpenOncePerThreadAndCloseOnExit() {
        QTemporaryDir tmp;
        const QString zip = makeManyEntryZip(tmp, 1000);
        QVERIFY(!zip.isEmpty());
        const int liveBefore = ZipUtils::liveArchiveHandles();
        const int opensBefore = ZipUtils::archiveOpenCount();
        constexpr int kThreads = 4;
        std::atomic<int> mismatches{0};
        std::vector<std::thread> threads;
        threads.reserve(kThreads);
        for (int t = 0; t < kThreads; ++t) {
            threads.emplace_back([&, t]() {
                for (int i = t; i < 1000; i += kThreads) {
                    if (ZipUtils::readZipEntryBytes(zip, QString::fromLatin1(entryName(i))) != smallData(i)) {
                        ++mismatches;
                    }
                }
            });
        }
        for (auto& th : threads) th.join();
        QCOMPARE(mismatches.load(), 0);
        QCOMPARE(ZipUtils::archiveOpenCount() - opensBefore, kThreads);
        QCOMPARE(ZipUtils::liveArchiveHandles(), liveBefore); // closed at thread exit
    }

    void changedArchiveIsReopened() {
        QTemporaryDir tmp;
        const QString zip = tmp.filePath(QStringLiteral("a.zip"));
        QVERIFY(writeZip(zip, {{"x.png", "old"}}));
        QCOMPARE(ZipUtils::readZipEntryBytes(zip, QStringLiteral("x.png")), QByteArray("old"));
        QVERIFY(writeZip(zip, {{"x.png", "newer bytes"}, {"y.png", "y"}}));
        QCOMPARE(ZipUtils::readZipEntryBytes(zip, QStringLiteral("x.png")), QByteArray("newer bytes"));
        QCOMPARE(ZipUtils::readZipEntryBytes(zip, QStringLiteral("y.png")), QByteArray("y"));
    }

    void cacheIsBoundedPerThread() {
        QTemporaryDir tmp;
        const int liveBefore = ZipUtils::liveArchiveHandles();
        for (int i = 0; i < ZipUtils::ARCHIVE_HANDLES_PER_THREAD + 3; ++i) {
            const QString zip = tmp.filePath(QStringLiteral("z%1.zip").arg(i));
            QVERIFY(writeZip(zip, {{"e.png", smallData(i)}}));
            QCOMPARE(ZipUtils::readZipEntryBytes(zip, QStringLiteral("e.png")), smallData(i));
            QVERIFY(ZipUtils::liveArchiveHandles() - liveBefore <= ZipUtils::ARCHIVE_HANDLES_PER_THREAD);
        }
        ZipUtils::releaseThreadArchiveCache();
        QCOMPARE(ZipUtils::liveArchiveHandles(), liveBefore);
    }

    void deletedArchiveReleasesHandle() {
        QTemporaryDir tmp;
        const QString zip = tmp.filePath(QStringLiteral("gone.zip"));
        QVERIFY(writeZip(zip, {{"e.png", "e"}}));
        const int liveBefore = ZipUtils::liveArchiveHandles();
        QCOMPARE(ZipUtils::readZipEntryBytes(zip, QStringLiteral("e.png")), QByteArray("e"));
        QCOMPARE(ZipUtils::liveArchiveHandles(), liveBefore + 1);
        QVERIFY(QFile::remove(zip));
        QVERIFY(ZipUtils::readZipEntryBytes(zip, QStringLiteral("e.png")).isEmpty());
        QCOMPARE(ZipUtils::liveArchiveHandles(), liveBefore);
    }

    void budgetBoundsConcurrentDecompression() {
        QTemporaryDir tmp;
        constexpr qint64 kEntrySize = 1024 * 1024;
        constexpr int kEntries = 8;
        QVector<QPair<QByteArray, QByteArray>> entries;
        for (int i = 0; i < kEntries; ++i) entries.append({entryName(i), bigData(i, static_cast<int>(kEntrySize))});
        const QString zip = tmp.filePath(QStringLiteral("big.zip"));
        QVERIFY(writeZip(zip, entries));

        const qint64 savedBudget = ZipUtils::decompressionBudget();
        ZipUtils::setDecompressionBudget(3LL * kEntrySize);
        ZipUtils::resetDecompressionPeak();
        std::atomic<int> mismatches{0};
        std::vector<std::thread> threads;
        threads.reserve(8);
        for (int t = 0; t < 8; ++t) {
            threads.emplace_back([&, t]() {
                for (int round = 0; round < 3; ++round) {
                    for (int k = 0; k < kEntries; ++k) {
                        const int i = (k + t) % kEntries;
                        if (ZipUtils::readZipEntryBytes(zip, QString::fromLatin1(entryName(i)))
                            != bigData(i, static_cast<int>(kEntrySize))) {
                            ++mismatches;
                        }
                    }
                }
            });
        }
        for (auto& th : threads) th.join();
        const qint64 peak = ZipUtils::decompressionPeak();
        ZipUtils::setDecompressionBudget(savedBudget);
        QCOMPARE(mismatches.load(), 0);
        QVERIFY2(peak <= 3LL * kEntrySize, qPrintable(QString::number(peak)));
        QVERIFY(peak >= kEntrySize);
    }

    void entryLargerThanBudgetStillReads() {
        QTemporaryDir tmp;
        const QString zip = tmp.filePath(QStringLiteral("one.zip"));
        const QByteArray data = bigData(1, 1024 * 1024);
        QVERIFY(writeZip(zip, {{"one.png", data}}));
        const qint64 savedBudget = ZipUtils::decompressionBudget();
        ZipUtils::setDecompressionBudget(512 * 1024);
        const QByteArray read = ZipUtils::readZipEntryBytes(zip, QStringLiteral("one.png"));
        ZipUtils::setDecompressionBudget(savedBudget);
        QCOMPARE(read, data);
    }

    // The budget must cover a buffer the caller still holds (e.g. while it is
    // being decoded), not only the decompression itself.
    void reservationHoldsBudgetUntilReleased() {
        QTemporaryDir tmp;
        constexpr int kEntrySize = 256 * 1024;
        const QString zip = tmp.filePath(QStringLiteral("held.zip"));
        QVERIFY(writeZip(zip, {{"a.png", bigData(1, kEntrySize)}, {"b.png", bigData(2, kEntrySize)}}));
        const qint64 savedBudget = ZipUtils::decompressionBudget();
        ZipUtils::setDecompressionBudget(kEntrySize);
        QCOMPARE(ZipUtils::decompressionInUse(), qint64(0));

        auto reservation = std::make_unique<DecompressionReservation>();
        const QByteArray a = ZipUtils::readZipEntryBytes(zip, QStringLiteral("a.png"), reservation.get());
        QCOMPARE(a, bigData(1, kEntrySize));
        QCOMPARE(reservation->bytes(), qint64(kEntrySize));
        QCOMPARE(ZipUtils::decompressionInUse(), qint64(kEntrySize));

        std::atomic<bool> done{false};
        QByteArray b;
        std::thread other([&]() {
            b = ZipUtils::readZipEntryBytes(zip, QStringLiteral("b.png"));
            done = true;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        const bool finishedWhileHeld = done.load();
        reservation.reset();
        other.join();
        ZipUtils::setDecompressionBudget(savedBudget);
        QVERIFY(!finishedWhileHeld);
        QCOMPARE(b, bigData(2, kEntrySize));
        QCOMPARE(ZipUtils::decompressionInUse(), qint64(0));
    }

    void readersReturnTheirReservations() {
        QTemporaryDir tmp;
        QImage img(32, 24, QImage::Format_RGB32);
        img.fill(Qt::red);
        const QString png = tmp.filePath(QStringLiteral("p.png"));
        QVERIFY(img.save(png));
        QFile f(png);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString zip = tmp.filePath(QStringLiteral("img.zip"));
        QVERIFY(writeZip(zip, {{"p.png", f.readAll()}}));
        const QString composite = ZipUtils::makeZipPath(zip, QStringLiteral("p.png"));

        QSize original;
        QString error;
        const QImage decoded = ColorUtils::loadImage(composite, QSize(100, 100), &original, &error);
        QVERIFY2(!decoded.isNull(), qPrintable(error));
        QCOMPARE(ZipUtils::decompressionInUse(), qint64(0));
        QVERIFY(!ZipUtils::ensureExtracted(composite).isEmpty());
        QCOMPARE(ZipUtils::decompressionInUse(), qint64(0));
    }
};

OMNIVIEW_TEST_MAIN(ArchiveCacheTest)
#include "test_archive_cache.moc"
