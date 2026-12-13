// Theme and stylesheet extraction (issue #7).
#include <QMenu>
#include <QPushButton>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "MainWindow.h"
#include "TestSupport.h"
#include "Theme.h"
#include "ViewerWindow.h"

using namespace OmniView;

namespace {

QStringList allStyleSheets(const Theme& t) {
    return {t.mainWindowStyleSheet(), t.viewerStyleSheet(), t.menuStyleSheet(),
            t.aspectPillStyleSheet(false), t.aspectPillStyleSheet(true),
            Theme::colorPillStyleSheet(QStringLiteral("#ef4444"), false, true),
            Theme::dragButtonStyleSheet(QStringLiteral("5px 12px")),
            Theme::selectModeActiveStyleSheet(), Theme::similarityLabelStyleSheet(),
            Theme::similarityClearButtonStyleSheet(), Theme::batchCountStyleSheet(true),
            Theme::viewerInfoStyleSheet()};
}

} // namespace

class ThemeTest : public QObject {
    Q_OBJECT

private slots:
    void everyTokenIsReplaced() {
        const QRegularExpression leftover(QStringLiteral("@\\w+@|%\\d"));
        for (const Theme* t : {&Theme::darkTheme(), &Theme::lightTheme()}) {
            for (const QString& css : allStyleSheets(*t)) {
                QVERIFY2(!css.contains(leftover), qPrintable(css));
                QCOMPARE(css.count(QLatin1Char('{')), css.count(QLatin1Char('}')));
            }
        }
    }

    void modesDiffer() {
        const Theme& dark = Theme::darkTheme();
        const Theme& light = Theme::lightTheme();
        QVERIFY(dark.dark);
        QVERIFY(!light.dark);
        QCOMPARE(&Theme::forMode(true), &dark);
        QCOMPARE(&Theme::forMode(false), &light);
        QVERIFY(dark.mainWindowStyleSheet() != light.mainWindowStyleSheet());
        QVERIFY(dark.viewerStyleSheet() != light.viewerStyleSheet());
        QVERIFY(dark.menuStyleSheet() != light.menuStyleSheet());
        QVERIFY(dark.mainWindowStyleSheet().contains(QStringLiteral("background-color: #1f2430;")));
        QVERIFY(light.mainWindowStyleSheet().contains(QStringLiteral("background-color: #f8fafc;")));
    }

    void windowsApplyTheThemeAndFollowTheToggle() {
        QTemporaryDir root;
        MainWindow w(root.path());
        QTRY_VERIFY_WITH_TIMEOUT(!w.isScanInProgress(), 10000);
        auto* viewer = w.findChild<ViewerWindow*>();
        QVERIFY(viewer);
        QCOMPARE(w.styleSheet(), Theme::darkTheme().mainWindowStyleSheet());
        QCOMPARE(viewer->styleSheet(), Theme::darkTheme().viewerStyleSheet());
        // The application palette follows too, for Qt's own dialogs and views.
        QCOMPARE(QApplication::palette().color(QPalette::Window), QColor(Theme::darkTheme().windowBg));
        QCOMPARE(QApplication::palette().color(QPalette::Text), QColor(Theme::darkTheme().text));

        QPushButton* toggle = nullptr;
        for (auto* b : w.findChildren<QPushButton*>()) {
            if (b->text() == QStringLiteral("🌙 Dark")) toggle = b;
        }
        QVERIFY(toggle);
        toggle->click();
        QCOMPARE(toggle->text(), QStringLiteral("☀️ Light"));
        QCOMPARE(w.styleSheet(), Theme::lightTheme().mainWindowStyleSheet());
        QCOMPARE(viewer->styleSheet(), Theme::lightTheme().viewerStyleSheet());
        QCOMPARE(QApplication::palette().color(QPalette::Window), QColor(Theme::lightTheme().windowBg));
        toggle->click();
        QCOMPARE(w.styleSheet(), Theme::darkTheme().mainWindowStyleSheet());
    }
};

OMNIVIEW_TEST_MAIN(ThemeTest)
#include "test_theme.moc"
