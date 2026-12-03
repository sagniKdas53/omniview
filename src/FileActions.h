#pragma once

#include <QPixmap>
#include <QString>
#include <QStringList>

class QMimeData;

namespace OmniView {

// Shared file operations for the gallery, the viewer and the batch toolbar
// (previously copied four times with diverging behaviour).
namespace FileActions {

// Maps gallery paths to real files: archive entries are extracted into the
// cache, missing files are dropped. Order is preserved. Entries the
// ArchivePrefetcher already extracted are used as they are; entries it is
// still working on are waited for (at most PREFETCH_WAIT_MS), and anything
// left is extracted on the calling thread.
QStringList resolveLocalFiles(const QStringList& paths);
constexpr int PREFETCH_WAIT_MS = 2000;

// Archive entries resolveLocalFiles had to extract itself (tests).
int synchronousExtractionCount();

// MIME data for dragging or copying files: file URLs, plain-text paths and
// the GNOME/KDE "x-special/gnome-copied-files" copy format. Caller owns it.
QMimeData* createFileMimeData(const QStringList& localFiles);

// Puts the files on the clipboard. Returns false if none of them exist.
bool copyFilesToClipboard(const QStringList& paths);

// Drag preview: the thumbnail on a rounded card, plus a "N files" pill.
QPixmap makeDragBadge(const QPixmap& thumbnail, int fileCount);

// Shows the file (or, for archive entries, the archive) in the file manager:
// Dolphin or Nautilus with the file selected, else its folder via xdg-open.
bool revealInFileManager(const QString& path);

// Opens the file (extracting archive entries first) with the default app.
bool openWithDefaultApp(const QString& path);

// "&" in user-provided text would become a mnemonic in menu/button labels.
QString escapeMnemonics(QString text);

} // namespace FileActions
} // namespace OmniView
