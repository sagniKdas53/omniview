#include "GalleryQuery.h"
#include "FilterState.h"

#include <utility>

namespace OmniView {

GalleryQueryTask::GalleryQueryTask(GalleryQuery* owner)
    : m_owner(nullptr)
{
    setAutoDelete(true);
    m_owner.store(owner, std::memory_order_release);
}

void GalleryQueryTask::run() {
    GalleryQuery* const owner = m_owner.load(std::memory_order_acquire);
    // One connection for every request this task serves; closed when it ends.
    Database db(owner->m_dbPath);
    GalleryQuery::Request req;
    while (owner->takeRequest(&req)) {
        const bool ranked = !req.similarityHash.isEmpty();
        QVector<ImageKey> keys = db.queryImageKeys(req.filter, ranked);
        if (ranked) {
            keys = FilterState::rankKeysBySimilarity(keys, req.similarityHash);
        }
        GalleryQueryResult result;
        result.generation = req.generation;
        result.paths.reserve(keys.size());
        result.rowOfPath.reserve(static_cast<int>(keys.size()));
        for (const ImageKey& key : keys) {
            result.rowOfPath.insert(key.path, static_cast<int>(result.paths.size()));
            result.paths.append(key.path);
        }
        owner->finishRequest(std::move(result));
    }
}

GalleryQuery::GalleryQuery(QString dbPath, QObject* parent)
    : QObject(parent)
    , m_dbPath(std::move(dbPath))
{
    // finished() carries the result by value, so queued connections and
    // QSignalSpy need the type registered (Qt 5 does not do it implicitly).
    qRegisterMetaType<GalleryQueryResult>("OmniView::GalleryQueryResult");
    m_pool.setMaxThreadCount(1);
    connect(this, &GalleryQuery::resultAvailable, this, &GalleryQuery::deliverResult,
            Qt::QueuedConnection);
}

GalleryQuery::~GalleryQuery() {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_hasNext = false;
    }
    m_pool.waitForDone();
    const std::lock_guard<std::mutex> lock(m_mutex); // make the order visible to TSan
}

quint64 GalleryQuery::request(const QueryFilter& filter, const QString& similarityHash) {
    const quint64 generation = ++m_requested;
    bool start = false;
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_next = Request{generation, filter, similarityHash};
        m_hasNext = true;
        m_newest = generation;
        if (!m_taskActive) {
            m_taskActive = true;
            start = true;
        }
    }
    if (start) m_pool.start(new GalleryQueryTask(this));
    return generation;
}

bool GalleryQuery::takeRequest(Request* out) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_hasNext) {
        m_taskActive = false;
        return false;
    }
    *out = m_next;
    m_hasNext = false;
    return true;
}

void GalleryQuery::finishRequest(GalleryQueryResult result) {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (result.generation != m_newest) return; // superseded while running
        m_result = std::move(result);
        m_hasResult = true;
    }
    emit resultAvailable(QPrivateSignal());
}

void GalleryQuery::deliverResult() {
    GalleryQueryResult result;
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_hasResult) return;
        result = std::move(m_result);
        m_result = GalleryQueryResult();
        m_hasResult = false;
    }
    if (result.generation != m_requested) return; // a newer request is on its way
    m_delivered = result.generation;
    emit finished(result);
}

} // namespace OmniView
