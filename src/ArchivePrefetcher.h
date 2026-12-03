#pragma once

#include <QHash>
#include <QPair>
#include <QObject>
#include <QRunnable>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>

#include <atomic>
#include <condition_variable>
#include <mutex>

namespace OmniView {

class ArchivePrefetcher;

// Extracts queued entries until none are left. Holds a raw pointer:
// ArchivePrefetcher's destructor drops the queue and waits for the task.
class ArchivePrefetchTask : public QRunnable {
public:
    explicit ArchivePrefetchTask(ArchivePrefetcher* owner);
    void run() override;

private:
    // Release/acquire hand-off to the pool thread (QThreadPool's is inside Qt).
    std::atomic<ArchivePrefetcher*> m_owner;
};

// Extracts archive entries ahead of a drag (REVIEW M38), on one dedicated
// thread so the disk is not thrashed. Wanted entries come from independent
// sources (the batch selection, the hovered card, the viewer); each source
// replaces only its own list. Results are keyed by the archive's size and
// mtime, so a changed archive never serves the old bytes.
//
// Threading: public methods are for the owner (GUI) thread, except that
// readyPath() and waitUntilReady() are safe anywhere. progressChanged() is
// emitted on the owner thread.
class ArchivePrefetcher : public QObject {
    Q_OBJECT
public:
    enum class Source { Selection = 0, Hover = 1, Viewer = 2 };
    // Per source; a huge selection is not extracted wholesale in advance
    // (the rest is extracted when the drag starts, as before).
    static constexpr int MAX_WANTED_PER_SOURCE = 500;

    explicit ArchivePrefetcher(QObject* parent = nullptr);
    ~ArchivePrefetcher() override;

    Q_DISABLE_COPY_MOVE(ArchivePrefetcher)

    // The prefetcher the app created (nullptr in tests that create none).
    static ArchivePrefetcher* instance();

    // Replaces source's wanted entries. Plain (non-archive) paths are ignored.
    void setWanted(Source source, const QStringList& paths);

    // The extracted file for an archive entry, or an empty string if it is not
    // ready (or the archive changed since it was extracted).
    QString readyPath(const QString& compositePath) const;

    // Moves paths to the front of the queue and blocks until every archive
    // entry among them is ready, or timeoutMs passes. Returns true if all are.
    bool waitUntilReady(const QStringList& paths, int timeoutMs);

    int readyCount(const QStringList& paths) const;
    int pendingCount() const;

signals:
    // Across every source's wanted entries: how many are done out of the total.
    void progressChanged(int ready, int total);
    void resultAvailable(QPrivateSignal);

private:
    friend class ArchivePrefetchTask;
    struct Extracted {
        QString localPath;
        qint64 archiveSize = -1;
        qint64 archiveMtimeMs = 0;
    };

    bool takeJob(QString* path);
    void finishJob(const QString& path, const Extracted& result);
    void rebuildQueueLocked();
    void startTaskLocked();
    // Archive (size, mtime) by archive path, memoised within one pass so a
    // long list of entries from a few archives costs a few stat() calls.
    using VersionMemo = QHash<QString, QPair<qint64, qint64>>;
    bool isDoneLocked(const QString& path, VersionMemo* memo = nullptr, bool checkFile = true) const;
    void emitProgress();

    QThreadPool m_pool;

    mutable std::mutex m_mutex;          // guards everything below
    std::condition_variable m_cv;        // signalled when a job finishes
    QHash<int, QStringList> m_wanted;    // per source
    QStringList m_urgent;                // from waitUntilReady, served first
    QStringList m_queue;
    QSet<QString> m_running;
    QHash<QString, Extracted> m_done;    // localPath empty: extraction failed
    bool m_taskActive = false;
    bool m_stopping = false;
};

} // namespace OmniView
