#pragma once

#include <QString>
#include <QVector>
#include <QByteArray>

namespace OmniView {

struct ZipImageEntry {
    QString innerPath;
    qint64 uncompressedSize = 0;
    qint64 mtime = 0;
};

// Holds part of the decompression budget (see ZipUtils) until it is released
// or destroyed. readZipEntryBytes hands one out so the caller can keep the
// budget for as long as the returned buffer is alive, e.g. through a decode.
class DecompressionReservation {
public:
    DecompressionReservation() = default;
    ~DecompressionReservation() { release(); }
    DecompressionReservation(DecompressionReservation&& other) noexcept : m_weight(other.m_weight) {
        other.m_weight = 0;
    }
    DecompressionReservation& operator=(DecompressionReservation&& other) noexcept {
        if (this != &other) {
            release();
            m_weight = other.m_weight;
            other.m_weight = 0;
        }
        return *this;
    }
    DecompressionReservation(const DecompressionReservation&) = delete;
    DecompressionReservation& operator=(const DecompressionReservation&) = delete;

    void release();
    qint64 bytes() const { return m_weight; }

private:
    friend class ZipUtils;
    explicit DecompressionReservation(qint64 weight) : m_weight(weight) {}
    qint64 m_weight = 0;
};

class ZipUtils {
public:
    // Composite paths look like "/dir/archive.zip#inner/name.png". The split
    // happens at the first ".zip#" (case-insensitive), so '#' elsewhere in the
    // directory or archive name is fine.
    static bool isZipPath(const QString& path, QString* outZipPath = nullptr, QString* outInnerPath = nullptr);
    static QString makeZipPath(const QString& zipPath, const QString& innerPath);
    // True if a raw copy of the entry exists next to the archive (either in a
    // folder named after the archive or directly beside it). When
    // expectedSize >= 0 the raw file must also have that size, so unrelated
    // files that merely share a name are not treated as duplicates.
    static bool isDuplicateOfRaw(const QString& zipDirPath, const QString& zipStem,
                                 const QString& innerPath, qint64 expectedSize = -1);
    // Lists image entries; *ok is false if the archive could not be opened
    // (as opposed to opening fine and containing no images).
    static QVector<ZipImageEntry> listZipImages(const QString& zipPath, bool* ok = nullptr);
    // Decompresses one entry. The bytes count against the decompression budget
    // until this returns; pass reservation to keep them counted until the
    // caller releases it instead (do so before reading another entry, or a
    // thread can wait on its own reservation).
    static QByteArray readZipEntryBytes(const QString& zipPath, const QString& innerPath,
                                        DecompressionReservation* reservation = nullptr);
    // Returns a real file for a composite path (extracting it into the cache
    // under its original file name) or the input unchanged for plain paths.
    static QString ensureExtracted(const QString& zipCompositePath);
    // The file ensureExtracted would return for an archive entry if it is
    // already in the extraction cache, without extracting; otherwise empty.
    static QString cachedExtraction(const QString& zipCompositePath);
    static QString generateUuidV7();
    // Rejects traversal ("..") and absolute/drive-letter paths.
    static bool isSafeInnerPath(const QString& innerPath);
    // True for entries inside hidden folders or hidden files (".x", "__MACOSX").
    static bool isHiddenInnerPath(const QString& innerPath);
    static QString extractedCacheDir();

    // --- Archive handle cache (REVIEW M59) ------------------------------------
    // readZipEntryBytes keeps the last ARCHIVE_HANDLES_PER_THREAD archives open
    // per thread, keyed by path, size and mtime, with a name -> entry index, so
    // reading many entries of one archive opens and walks it once per thread.
    // Handles are closed when their thread ends.
    static constexpr int ARCHIVE_HANDLES_PER_THREAD = 4;
    // Closes the calling thread's cached handles.
    static void releaseThreadArchiveCache();
    // Diagnostics (tests): successful archive opens so far, and handles open now.
    static int archiveOpenCount();
    static int liveArchiveHandles();

    // --- Decompression budget (REVIEW M15) --------------------------------------
    // Concurrent decompressions across all threads may hold at most this many
    // bytes of uncompressed output (and any buffers a caller keeps reserved);
    // an extraction waits until its entry fits.
    static constexpr qint64 DEFAULT_DECOMPRESSION_BUDGET = 256LL * 1024 * 1024;
    static void setDecompressionBudget(qint64 bytes); // tests
    static qint64 decompressionBudget();
    static qint64 decompressionPeak();               // highest bytes held at once
    static qint64 decompressionInUse();              // bytes held now
    static void resetDecompressionPeak();

    static constexpr qint64 MAX_UNCOMPRESSED_ENTRY_SIZE = 128LL * 1024 * 1024; // per entry
    // Entries above this size must not be compressed more than MAX_RATIO:1;
    // real image formats are already compressed, so huge ratios mean a bomb.
    static constexpr qint64 RATIO_CHECK_THRESHOLD = 32LL * 1024 * 1024;
    static constexpr qint64 MAX_COMPRESSION_RATIO = 200;
};

} // namespace OmniView
