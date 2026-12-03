#include "ImageDecoder.h"
#include "ColorUtils.h"

#include <utility>

namespace OmniView {

ImageDecodeTask::ImageDecodeTask(ImageDecoder* decoder)
    : m_decoder(nullptr)
{
    setAutoDelete(true);
    m_decoder.store(decoder, std::memory_order_release);
}

void ImageDecodeTask::run() {
    ImageDecoder* const decoder = m_decoder.load(std::memory_order_acquire);
    QString path;
    quint64 generation = 0;
    ImageDecoder::DecodeFunction decode;
    while (decoder->takeJob(&path, &generation, &decode)) {
        DecodedImage result;
        result.path = path;
        result.generation = generation;
        result.image = decode(path, decoder->m_boundingBox, &result.originalSize, &result.error);
        if (result.image.isNull() && result.error.isEmpty()) {
            result.error = QStringLiteral("Could not load image");
        }
        decoder->finishJob(result);
    }
}

ImageDecoder::ImageDecoder(const QSize& boundingBox, QObject* parent)
    : QObject(parent)
    , m_boundingBox(boundingBox)
    , m_decode([](const QString& path, const QSize& box, QSize* original, QString* error) {
          return ColorUtils::loadImage(path, box, original, error);
      })
{
    m_pool.setMaxThreadCount(MAX_THREADS);
    connect(this, &ImageDecoder::resultAvailable, this, &ImageDecoder::deliverNextResult,
            Qt::QueuedConnection);
}

ImageDecoder::~ImageDecoder() {
    cancelPending();
    m_pool.waitForDone();
    // waitForDone() orders the tasks' last use of the guarded members before
    // their destruction, but inside Qt where TSan cannot see it.
    const std::lock_guard<std::mutex> lock(m_mutex);
}

void ImageDecoder::setWanted(const QStringList& paths, quint64 generation) {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.clear();
        m_generation = generation;
        for (const QString& path : paths) {
            if (!path.isEmpty() && !m_running.contains(qMakePair(path, generation))
                && !m_queue.contains(path)) {
                m_queue.append(path);
            }
        }
    }
    startTasks();
}

void ImageDecoder::cancelPending() {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_queue.clear();
}

bool ImageDecoder::isBusyWith(const QString& path) const {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (m_queue.contains(path)) return true;
    for (const auto& running : m_running) {
        if (running.first == path) return true;
    }
    return false;
}

void ImageDecoder::setDecodeFunction(DecodeFunction fn) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_decode = std::move(fn);
}

void ImageDecoder::startTasks() {
    int toStart = 0;
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        // Running tasks are busy with a job: fill the free slots.
        toStart = qMax(0, qMin(static_cast<int>(m_queue.size()), MAX_THREADS - m_activeTasks));
        m_activeTasks += toStart;
    }
    for (int i = 0; i < toStart; ++i) {
        m_pool.start(new ImageDecodeTask(this));
    }
}

bool ImageDecoder::takeJob(QString* path, quint64* generation, DecodeFunction* fn) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (m_queue.isEmpty()) {
        --m_activeTasks;
        return false;
    }
    *path = m_queue.takeFirst();
    *generation = m_generation;
    *fn = m_decode;
    m_running.insert(qMakePair(*path, *generation));
    return true;
}

void ImageDecoder::finishJob(const DecodedImage& result) {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_running.remove(qMakePair(result.path, result.generation));
        m_results.enqueue(result);
    }
    emit resultAvailable(QPrivateSignal());
}

void ImageDecoder::deliverNextResult() {
    DecodedImage result;
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (m_results.isEmpty()) return;
        result = m_results.dequeue();
    }
    emit decoded(result);
}

// ------------------------------------------------------------ DecodedImageCache

const DecodedImage* DecodedImageCache::find(const QString& path) {
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).path == path) {
            if (i != 0) m_entries.move(i, 0);
            return &m_entries.first();
        }
    }
    return nullptr;
}

bool DecodedImageCache::contains(const QString& path) const {
    for (const DecodedImage& entry : m_entries) {
        if (entry.path == path) return true;
    }
    return false;
}

void DecodedImageCache::insert(DecodedImage image) {
    for (int i = 0; i < m_entries.size(); ++i) {
        if (m_entries.at(i).path == image.path) {
            m_bytes -= m_entries.at(i).cost();
            m_entries.removeAt(i);
            break;
        }
    }
    m_bytes += image.cost();
    m_entries.prepend(std::move(image));
    evict();
}

void DecodedImageCache::retainOnly(const QStringList& paths) {
    for (int i = static_cast<int>(m_entries.size()) - 1; i >= 0; --i) {
        if (!paths.contains(m_entries.at(i).path)) {
            m_bytes -= m_entries.at(i).cost();
            m_entries.removeAt(i);
        }
    }
}

void DecodedImageCache::clear() {
    m_entries.clear();
    m_bytes = 0;
}

void DecodedImageCache::evict() {
    while (m_entries.size() > 1
           && (m_entries.size() > m_maxEntries || m_bytes > m_maxBytes)) {
        m_bytes -= m_entries.last().cost();
        m_entries.removeLast();
    }
}

} // namespace OmniView
