// Dumps every widget's stylesheet and grabs the main window, the viewer and the
// card menu in both themes, so a styling refactor can be checked pixel for
// pixel: run it on the old and the new tree and compare the output folders.
// Usage: SHOT_OUT=<output dir> [SHOT_BASE=<dir>] QT_QPA_PLATFORM=offscreen ./theme_shot
// Scratch data (library, cache) goes in a private temporary directory, or in
// <SHOT_BASE>/theme-shot-scratch when SHOT_BASE is set. Pass the same SHOT_BASE
// to both runs of a comparison: the library path is drawn in the main window.
#include <QApplication>
#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QListView>
#include <QMenu>
#include <QPushButton>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTextStream>
#include <QTimer>
#include <cstdio>
#include <functional>
#include "MainWindow.h"
#include "GalleryView.h"
#include "ViewerWindow.h"

using namespace OmniView;

static bool waitFor(const std::function<bool()>& cond, int ms = 5000) {
    for (int i = 0; i < ms / 10; ++i) { if (cond()) return true; QTest::qWait(10); }
    qFatal("timeout");
    return false;
}

static void dump(QTextStream& out, QWidget* root, const QString& tag) {
    QList<QWidget*> all = root->findChildren<QWidget*>();
    all.prepend(root);
    int i = 0;
    for (QWidget* w : all) {
        out << tag << " #" << i++ << " " << w->metaObject()->className() << " '" << w->objectName() << "'";
        if (auto* b = qobject_cast<QPushButton*>(w)) out << " [" << b->text() << "]";
        out << "\n  " << w->styleSheet() << "\n";
    }
}

int main(int argc, char** argv) {
    const QString outDir = QString::fromLocal8Bit(qgetenv("SHOT_OUT"));
    if (outDir.isEmpty()) {
        fprintf(stderr, "usage: SHOT_OUT=<output dir> QT_QPA_PLATFORM=offscreen %s\n", argv[0]);
        return 2;
    }
    // Only a directory this tool owns is ever cleared: a private temporary
    // directory, or the fixed subdirectory of SHOT_BASE.
    QTemporaryDir scratch;
    const QString shotBase = QString::fromLocal8Bit(qgetenv("SHOT_BASE"));
    QString base;
    if (shotBase.isEmpty()) {
        if (!scratch.isValid()) qFatal("could not create a temporary directory");
        base = scratch.path();
    } else {
        base = QDir(shotBase).absoluteFilePath(QStringLiteral("theme-shot-scratch"));
        QDir(base).removeRecursively();
    }
    QDir().mkpath(base + "/cache");
    QDir().mkpath(base + "/root");
    qputenv("OMNIVIEW_CACHE_DIR", (base + "/cache").toUtf8());
    QApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    qRegisterMetaType<OmniView::ImageRecord>("OmniView::ImageRecord");
    qRegisterMetaType<OmniView::ImageFeatures>("OmniView::ImageFeatures");
    qRegisterMetaType<OmniView::Stats>("OmniView::Stats");
    QDir().mkpath(outDir);
    struct { QString p; QString path() const { return p; } QString filePath(const QString& n) const { return p + "/" + n; } } root{base + "/root"};
    QImage img(64, 40, QImage::Format_RGB32);
    img.fill(QColor(200, 30, 30));
    img.save(root.filePath("a.png"));

    QFile f(outDir + "/styles.txt");
    f.open(QIODevice::WriteOnly);
    QTextStream out(&f);

    MainWindow w(root.path());
    w.resize(1200, 800);
    w.show();
    if (!QTest::qWaitForWindowExposed(&w)) qFatal("window not exposed");
    waitFor([&]() { return !w.isScanInProgress(); }, 10000);
    waitFor([&]() { return !w.isGalleryRefreshPending(); });
    auto* view = w.findChild<GalleryView*>();
    waitFor([&]() { return view->model()->rowCount() == 1; }, 5000);
    QTest::qWait(1500); // thumbnail
    QPushButton* themeBtn = nullptr;
    for (auto* b : w.findChildren<QPushButton*>()) if (b->text() == QStringLiteral("🌙 Dark")) themeBtn = b;

    for (int pass = 0; pass < 2; ++pass) {
        const QString mode = pass == 0 ? "dark" : "light";
        QTest::qWait(200);
        dump(out, &w, mode + "-main");
        w.grab().save(outDir + "/" + mode + "-main.png");
        // Card menu.
        QTimer::singleShot(100, [&]() {
            if (auto* m = view->findChild<QMenu*>()) {
                out << mode << "-menu\n  " << m->styleSheet() << "\n";
                m->grab().save(outDir + "/" + mode + "-menu.png");
                m->close();
            }
        });
        const QPoint pos = view->visualRect(view->model()->index(0, 0)).center();
        QContextMenuEvent ev(QContextMenuEvent::Mouse, pos, view->viewport()->mapToGlobal(pos));
        QApplication::sendEvent(view->viewport(), &ev);
        // Viewer.
        auto* viewer = w.findChild<ViewerWindow*>();

        QMetaObject::invokeMethod(&w, "onOpenViewer", Qt::DirectConnection,
                                  Q_ARG(ImageRecord, *static_cast<const GalleryModel*>(view->model())->getItem(0)),
                                  Q_ARG(int, 0));
        viewer->resize(900, 600);
        if (!QTest::qWaitForWindowExposed(viewer)) qFatal("window not exposed");
        waitFor([&]() { return !viewer->isLoading(); });
        QTest::qWait(300);
        viewer->resize(900, 600); // the toolbar's minimum width settles after the first layout
        QTest::qWait(300);
        dump(out, viewer, mode + "-viewer");
        viewer->grab().save(outDir + "/" + mode + "-viewer.png");
        viewer->close();
        themeBtn->click();
    }
    out.flush();
    return 0;
}
