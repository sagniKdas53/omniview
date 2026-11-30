#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QQueue>
#include <QRunnable>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <mutex>

namespace OmniView {

// One full-size (bounded) decode for the viewer.
struct DecodedImage {
    QString path;
    QImage image;          // null when the decode failed
    QSize originalSize;    // orientation-corrected size of the source
    QString error;

    qint64 cost() const { return image.isNull() ? 0 : static_cast<qint64>(image.sizeInBytes()); }
};

class ImageDecoder;

// Pulls requests from its decoder until none are left. Holds a raw pointer:
// ImageDecoder's destructor drops the queue and waits for running tasks.
class ImageDecodeTask : public QRunnable {
public:
    explicit ImageDecodeTask(ImageDecoder* decoder);
    void run() override;

private:
    // Stored with release, loaded with acquire: an explicit happens-before edge
    // for the hand-off to the pool thread (QThreadPool's own is inside Qt).
    std::atomic<ImageDecoder*> m_decoder;
};

// Decodes viewer images on a small private thread pool.
// Threading contract: public methods are called on the owner (GUI) thread.
// Results come back through a mutex-guarded queue and a queued signal, so
// decoded() is always emitted on the owner thread.
class ImageDecoder : public QObject {
    Q_OBJECT
public:
    using DecodeFunction = std::function<QImage(const QString& path, const QSize& boundingBox,
                                                QSize* originalSize, QString* error)>;

    static constexpr int MAX_THREADS = 2;

    explicit ImageDecoder(const QSize& boundingBox, QObject* parent = nullptr);
    ~ImageDecoder() override;

    Q_DISABLE_COPY_MOVE(ImageDecoder)

    // Replaces the queue with paths, most wanted first. A path that is already
    // being decoded is not queued again; its result still arrives.
    void setWanted(const QStringList& paths);
    // Drops every queued request. Running decodes finish and still report.
    void cancelPending();
    // True while a request for path is queued or running.
    bool isBusyWith(const QString& path) const;
    // Replaces ColorUtils::loadImage (tests). Takes effect for later decodes.
    void setDecodeFunction(DecodeFunction fn);

signals:
    void decoded(const OmniView::DecodedImage& result);
    // Emitted on a pool thread once per queued result; carries no data so the
    // hand-off stays inside the mutex that TSan can see.
    void resultAvailable(QPrivateSignal);

private:
    friend class ImageDecodeTask;
    bool takeJob(QString* path, DecodeFunction* fn);
    void finishJob(const DecodedImage& result);
    void taskExiting();
    void startTasks();
    void deliverNextResult();

    const QSize m_boundingBox;
    QThreadPool m_pool;

    // Guarded by m_mutex. std::mutex so TSan sees the locking on Qt 5 too.
    mutable std::mutex m_mutex;
    QStringList m_queue;
    QSet<QString> m_running;
    QQueue<DecodedImage> m_results;
    DecodeFunction m_decode;
    int m_activeTasks = 0;
};

// Small LRU of decoded viewer images, bounded by entry count and bytes. The
// most recently inserted entry is always kept, even when it alone is over the
// byte budget, because it is the one being shown.
class DecodedImageCache {
public:
    DecodedImageCache(int maxEntries, qint64 maxBytes)
        : m_maxEntries(maxEntries), m_maxBytes(maxBytes) {}

    // Returns nullptr when absent; a hit becomes the most recently used entry.
    const DecodedImage* find(const QString& path);
    bool contains(const QString& path) const;
    void insert(DecodedImage image);
    void clear();

    int count() const { return static_cast<int>(m_entries.size()); }
    qint64 bytes() const { return m_bytes; }
    int maxEntries() const { return m_maxEntries; }
    qint64 maxBytes() const { return m_maxBytes; }

private:
    void evict();

    int m_maxEntries;
    qint64 m_maxBytes;
    qint64 m_bytes = 0;
    QList<DecodedImage> m_entries; // front: most recently used
};

} // namespace OmniView
