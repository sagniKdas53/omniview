#pragma once

#include <QHash>
#include <QMetaType>
#include <QObject>
#include <QRunnable>
#include <QString>
#include <QThreadPool>
#include <QVector>

#include <atomic>
#include <mutex>

#include "Database.h"

namespace OmniView {

// The ordered rows of one gallery query: paths only, plus their row index.
struct GalleryQueryResult {
    quint64 generation = 0;
    QVector<QString> paths;
    QHash<QString, int> rowOfPath;
};

class GalleryQuery;

class GalleryQueryTask : public QRunnable {
public:
    explicit GalleryQueryTask(GalleryQuery* owner);
    void run() override;

private:
    // Release/acquire hand-off to the pool thread (QThreadPool's is inside Qt).
    std::atomic<GalleryQuery*> m_owner;
};

// Runs the gallery query on a worker with its own Database connection
// (REVIEW M50). Only the newest request matters: an older one still queued is
// replaced, and results of outdated requests are dropped.
// Threading: public methods on the owner (GUI) thread; finished() is emitted
// there, through a mutex-guarded hand-off and a queued, data-free signal.
class GalleryQuery : public QObject {
    Q_OBJECT
public:
    explicit GalleryQuery(QString dbPath, QObject* parent = nullptr);
    ~GalleryQuery() override;

    Q_DISABLE_COPY_MOVE(GalleryQuery)

    // Queues a query; similarityHash non-empty ranks rows by visual similarity
    // instead of the filter's sort. Returns the request's generation.
    quint64 request(const QueryFilter& filter, const QString& similarityHash = QString());
    // True until the newest request's result has been delivered.
    bool isPending() const { return m_delivered != m_requested; }

signals:
    void finished(const OmniView::GalleryQueryResult& result);
    void resultAvailable(QPrivateSignal);

private:
    friend class GalleryQueryTask;
    struct Request {
        quint64 generation = 0;
        QueryFilter filter;
        QString similarityHash;
    };

    bool takeRequest(Request* out);
    void finishRequest(GalleryQueryResult result);
    void deliverResult();

    const QString m_dbPath;
    QThreadPool m_pool;

    mutable std::mutex m_mutex;     // guards the three below
    bool m_hasNext = false;
    Request m_next;
    bool m_taskActive = false;
    bool m_hasResult = false;
    GalleryQueryResult m_result;    // newest finished result, not yet delivered
    quint64 m_newest = 0;           // newest generation requested (for the task)

    // Owner thread only.
    quint64 m_requested = 0;
    quint64 m_delivered = 0;
};

} // namespace OmniView

Q_DECLARE_METATYPE(OmniView::GalleryQueryResult)
