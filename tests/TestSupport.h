#pragma once

#include <QApplication>
#include <QByteArray>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <ctime>

#include "ColorUtils.h"
#include "Database.h"

namespace OmniViewTest {

inline void registerMetaTypes() {
    qRegisterMetaType<OmniView::Stats>("OmniView::Stats");
    qRegisterMetaType<OmniView::Stats>("Stats");
    qRegisterMetaType<OmniView::ImageFeatures>("OmniView::ImageFeatures");
    qRegisterMetaType<OmniView::ImageFeatures>("ImageFeatures");
    qRegisterMetaType<OmniView::ImageRecord>("OmniView::ImageRecord");
    qRegisterMetaType<OmniView::ImageRecord>("ImageRecord");
}

// With TZ unset, glibc's tzset_internal() frees and re-strdups its copy of
// the zone name on every mktime()/localtime() call (miniz stats each entry with
// mktime; QFileInfo::lastModified uses localtime). glibc does that under an
// internal lock ThreadSanitizer cannot see, so concurrent zip readers are
// reported as racing. With TZ set to the same zone, glibc sees an unchanged
// value and returns early without writing, so there is nothing to report.
// Must run before any thread starts.
inline void pinTimeZone() {
    if (qEnvironmentVariableIsEmpty("TZ")) qputenv("TZ", ":/etc/localtime");
    tzset();
}

} // namespace OmniViewTest

// Every test binary gets a private, throw-away OmniView cache so tests never
// touch (or depend on) the developer's real ~/.cache/omniview.
#define OMNIVIEW_TEST_MAIN(TestClass)                                   \
    int main(int argc, char** argv) {                                   \
        OmniViewTest::pinTimeZone();                                    \
        QTemporaryDir cache;                                            \
        if (!cache.isValid()) return 1;                                 \
        qputenv("OMNIVIEW_CACHE_DIR", cache.path().toUtf8());           \
        QApplication app(argc, argv);                                   \
        QStandardPaths::setTestModeEnabled(true);                       \
        OmniViewTest::registerMetaTypes();                              \
        TestClass test;                                                 \
        return QTest::qExec(&test, argc, argv);                         \
    }
