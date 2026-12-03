#include "FileActions.h"
#include "ArchivePrefetcher.h"
#include "ZipUtils.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFontMetrics>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QUrl>

#include <atomic>

namespace OmniView {
namespace FileActions {

namespace {
std::atomic<int> g_syncExtractions{0}; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables)
} // namespace

int synchronousExtractionCount() {
    return g_syncExtractions.load(std::memory_order_relaxed);
}

QStringList resolveLocalFiles(const QStringList& paths) {
    ArchivePrefetcher* prefetcher = ArchivePrefetcher::instance();
    // Use what is already on disk (prepared by the prefetcher, or extracted
    // earlier, even in a previous session) and wait only for the rest, so a
    // warm-cache drag never queues behind unrelated background work.
    QStringList resolved;
    resolved.reserve(paths.size());
    QStringList pending;
    for (const QString& p : paths) {
        QString local;
        if (!ZipUtils::isZipPath(p)) {
            local = p;
        } else {
            if (prefetcher) local = prefetcher->readyPath(p);
            if (local.isEmpty()) local = ZipUtils::cachedExtraction(p);
            if (local.isEmpty()) pending << p;
        }
        resolved << local;
    }
    if (prefetcher && !pending.isEmpty()) {
        prefetcher->waitUntilReady(pending, PREFETCH_WAIT_MS);
    }
    QStringList out;
    out.reserve(paths.size());
    for (int i = 0; i < paths.size(); ++i) {
        const QString& p = paths.at(i);
        QString local = resolved.at(i);
        if (local.isEmpty() && prefetcher) local = prefetcher->readyPath(p);
        if (local.isEmpty()) {
            if (ZipUtils::isZipPath(p)) g_syncExtractions.fetch_add(1, std::memory_order_relaxed);
            local = ZipUtils::ensureExtracted(p);
        }
        if (!local.isEmpty() && QFileInfo(local).isFile()) {
            out.append(local);
        }
    }
    return out;
}

QMimeData* createFileMimeData(const QStringList& localFiles) {
    auto* mime = new QMimeData();
    QList<QUrl> urls;
    QStringList urlStrings;
    for (const QString& p : localFiles) {
        const QUrl url = QUrl::fromLocalFile(p);
        urls.append(url);
        urlStrings.append(QString::fromUtf8(url.toEncoded()));
    }
    mime->setUrls(urls);
    mime->setText(localFiles.join(QLatin1Char('\n')));
    mime->setData(QStringLiteral("x-special/gnome-copied-files"),
                  "copy\n" + urlStrings.join(QLatin1Char('\n')).toUtf8());
    return mime;
}

bool copyFilesToClipboard(const QStringList& paths) {
    const QStringList local = resolveLocalFiles(paths);
    if (local.isEmpty()) return false;
    QApplication::clipboard()->setMimeData(createFileMimeData(local));
    return true;
}

QPixmap makeDragBadge(const QPixmap& thumbnail, int fileCount) {
    if (thumbnail.isNull()) return QPixmap();
    constexpr int badgeMax = 120;
    const QPixmap scaled = thumbnail.scaled(badgeMax, badgeMax, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QPixmap badge(scaled.width() + 12, scaled.height() + 12);
    badge.fill(Qt::transparent);

    QPainter p(&badge);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath shape;
    shape.addRoundedRect(QRectF(1, 1, scaled.width() + 10, scaled.height() + 10), 8, 8);
    p.fillPath(shape, QColor(20, 24, 38, 230));
    p.setPen(QPen(QColor(99, 102, 241), 2));
    p.drawPath(shape);
    p.drawPixmap(6, 6, scaled);

    if (fileCount > 1) {
        const QString countStr = QStringLiteral("📦 %1 files").arg(fileCount);
        QFont f = p.font();
        f.setBold(true);
        f.setPointSize(9);
        p.setFont(f);
        const QFontMetrics fm(f);
        const int pillW = fm.horizontalAdvance(countStr) + 12;
        const QRectF pill(badge.width() - pillW - 4, badge.height() - 22, pillW, 18);
        QPainterPath pp;
        pp.addRoundedRect(pill, 6, 6);
        p.fillPath(pp, QColor(79, 70, 229, 240));
        p.setPen(QColor(255, 255, 255));
        p.drawText(pill, Qt::AlignCenter, countStr);
    }
    p.end();
    return badge;
}

bool revealInFileManager(const QString& path) {
    QString target = path;
    QString zipPath;
    if (ZipUtils::isZipPath(path, &zipPath)) {
        target = zipPath; // highlight the archive itself
    }
    const QFileInfo fi(target);
    // Linux only: file managers that can select the file, else open its folder.
    if (QProcess::startDetached(QStringLiteral("dolphin"), {QStringLiteral("--select"), fi.absoluteFilePath()})) {
        return true;
    }
    if (QProcess::startDetached(QStringLiteral("nautilus"), {QStringLiteral("--select"), fi.absoluteFilePath()})) {
        return true;
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(fi.absolutePath()));
}

bool openWithDefaultApp(const QString& path) {
    const QString local = ZipUtils::ensureExtracted(path);
    if (local.isEmpty() || !QFileInfo(local).isFile()) return false;
    return QDesktopServices::openUrl(QUrl::fromLocalFile(local));
}

QString escapeMnemonics(QString text) {
    return text.replace(QLatin1Char('&'), QStringLiteral("&&"));
}

} // namespace FileActions
} // namespace OmniView
