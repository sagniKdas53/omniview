#include "ArchivePrefetcher.h"
#include "ZipUtils.h"

#include <QDateTime>
#include <QFileInfo>

#include <chrono>

namespace OmniView {

namespace {

std::atomic<ArchivePrefetcher*> g_instance{nullptr}; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)

bool archiveVersion(const QString& compositePath, qint64* size, qint64* mtimeMs,
                    QHash<QString, QPair<qint64, qint64>>* memo = nullptr) {
    QString zipPath;
    if (!ZipUtils::isZipPath(compositePath, &zipPath)) return false;
    if (memo) {
        const auto it = memo->constFind(zipPath);
        if (it != memo->constEnd()) {
            *size = it->first;
            *mtimeMs = it->second;
            return *size >= 0;
        }
    }
    const QFileInfo info(zipPath);
    const bool exists = info.isFile();
    *size = exists ? info.size() : -1;
    *mtimeMs = exists ? info.lastModified().toMSecsSinceEpoch() : 0;
    if (memo) memo->insert(zipPath, qMakePair(*size, *mtimeMs));
    return exists;
}

} // namespace

ArchivePrefetchTask::ArchivePrefetchTask(ArchivePrefetcher* owner)
    : m_owner(nullptr)
{
    setAutoDelete(true);
    m_owner.store(owner, std::memory_order_release);
}

void ArchivePrefetchTask::run() {
    ArchivePrefetcher* const owner = m_owner.load(std::memory_order_acquire);
    QString path;
    while (owner->takeJob(&path)) {
        ArchivePrefetcher::Extracted result;
        // Version first: if the archive changes during extraction, the result
        // is filed under the old version and simply never matches.
        archiveVersion(path, &result.archiveSize, &result.archiveMtimeMs);
        const QString local = ZipUtils::ensureExtracted(path);
        if (!local.isEmpty() && QFileInfo(local).isFile()) result.localPath = local;
        owner->finishJob(path, result);
    }
}

ArchivePrefetcher::ArchivePrefetcher(QObject* parent)
    : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
    connect(this, &ArchivePrefetcher::resultAvailable, this, &ArchivePrefetcher::emitProgress,
            Qt::QueuedConnection);
    ArchivePrefetcher* expected = nullptr;
    g_instance.compare_exchange_strong(expected, this);
}

ArchivePrefetcher::~ArchivePrefetcher() {
    ArchivePrefetcher* self = this;
    g_instance.compare_exchange_strong(self, nullptr);
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_stopping = true;
        m_queue.clear();
        m_urgent.clear();
        m_wanted.clear();
    }
    m_cv.notify_all();
    m_pool.waitForDone();
    const std::lock_guard<std::mutex> lock(m_mutex); // make the order visible to TSan
}

ArchivePrefetcher* ArchivePrefetcher::instance() {
    return g_instance.load(std::memory_order_acquire);
}

void ArchivePrefetcher::setWanted(Source source, const QStringList& paths) {
    QStringList archiveEntries;
    for (const QString& p : paths) {
        if (archiveEntries.size() >= MAX_WANTED_PER_SOURCE) break;
        if (ZipUtils::isZipPath(p)) archiveEntries << p;
    }
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_wanted.insert(static_cast<int>(source), archiveEntries);
        rebuildQueueLocked();
        startTaskLocked();
    }
    emitProgress();
}

void ArchivePrefetcher::rebuildQueueLocked() {
    // Urgent first, then the viewer, the hovered card and the selection.
    QStringList order = m_urgent;
    for (const Source s : {Source::Viewer, Source::Hover, Source::Selection}) {
        order += m_wanted.value(static_cast<int>(s));
    }
    QSet<QString> seen;
    VersionMemo memo;
    m_queue.clear();
    // Urgent entries are about to be waited on, so a done entry whose file was
    // deleted since must be extracted again. Others skip that stat() per entry.
    const QSet<QString> urgent(m_urgent.cbegin(), m_urgent.cend());
    for (const QString& p : order) {
        if (seen.contains(p) || m_running.contains(p)
            || isDoneLocked(p, &memo, urgent.contains(p))) {
            continue;
        }
        seen.insert(p);
        m_queue << p;
    }
}

void ArchivePrefetcher::startTaskLocked() {
    if (m_taskActive || m_queue.isEmpty() || m_stopping) return;
    m_taskActive = true;
    m_pool.start(new ArchivePrefetchTask(this));
}

bool ArchivePrefetcher::isDoneLocked(const QString& path, VersionMemo* memo, bool checkFile) const {
    const auto it = m_done.constFind(path);
    if (it == m_done.constEnd()) return false;
    qint64 size = -1;
    qint64 mtime = 0;
    if (!archiveVersion(path, &size, &mtime, memo)) {
        return it->localPath.isEmpty(); // archive gone: a failure stays done
    }
    if (size != it->archiveSize || mtime != it->archiveMtimeMs) return false;
    return it->localPath.isEmpty() || !checkFile || QFileInfo(it->localPath).isFile();
}

bool ArchivePrefetcher::takeJob(QString* path) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    while (!m_queue.isEmpty()) {
        const QString next = m_queue.takeFirst();
        if (m_running.contains(next) || isDoneLocked(next)) continue;
        *path = next;
        m_running.insert(next);
        return true;
    }
    m_taskActive = false;
    return false;
}

void ArchivePrefetcher::finishJob(const QString& path, const Extracted& result) {
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_running.remove(path);
        m_done.insert(path, result);
        m_urgent.removeAll(path);
    }
    m_cv.notify_all();
    emit resultAvailable(QPrivateSignal());
}

QString ArchivePrefetcher::readyPath(const QString& compositePath) const {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (!isDoneLocked(compositePath)) return QString();
    return m_done.value(compositePath).localPath;
}

bool ArchivePrefetcher::waitUntilReady(const QStringList& paths, int timeoutMs) {
    QStringList needed;
    for (const QString& p : paths) {
        if (ZipUtils::isZipPath(p)) needed << p;
    }
    std::unique_lock<std::mutex> lock(m_mutex);
    const auto allDone = [&]() {
        VersionMemo memo;
        for (const QString& p : needed) {
            if (!isDoneLocked(p, &memo)) return false;
        }
        return true;
    };
    if (allDone()) return true;
    if (m_stopping) return false;
    m_urgent = needed;
    rebuildQueueLocked();
    startTaskLocked();
    const bool done = m_cv.wait_for(lock, std::chrono::milliseconds(qMax(0, timeoutMs)),
                                    [&]() { return m_stopping || allDone(); });
    m_urgent.clear();
    rebuildQueueLocked();
    return done && allDone();
}

int ArchivePrefetcher::readyCount(const QStringList& paths) const {
    const std::lock_guard<std::mutex> lock(m_mutex);
    int n = 0;
    VersionMemo memo;
    for (const QString& p : paths) {
        if (ZipUtils::isZipPath(p) && isDoneLocked(p, &memo, false)) ++n;
    }
    return n;
}

int ArchivePrefetcher::pendingCount() const {
    const std::lock_guard<std::mutex> lock(m_mutex);
    return static_cast<int>(m_queue.size() + m_running.size());
}

void ArchivePrefetcher::emitProgress() {
    int ready = 0;
    int total = 0;
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        QSet<QString> all;
        for (const QStringList& list : m_wanted) {
            for (const QString& p : list) all.insert(p);
        }
        total = static_cast<int>(all.size());
        VersionMemo memo;
        for (const QString& p : all) {
            if (isDoneLocked(p, &memo, false)) ++ready;
        }
    }
    emit progressChanged(ready, total);
}

} // namespace OmniView
