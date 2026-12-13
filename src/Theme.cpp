#include "Theme.h"

#include <QApplication>
#include <QColor>
#include <QPair>
#include <QVector>

namespace OmniView {

namespace {

const QString kFontFamily = QStringLiteral(
    "    font-family: \"Noto Sans\", \"Ubuntu\", \"DejaVu Sans\", \"Symbola\", \"Noto Color Emoji\", \"Segoe UI Emoji\", sans-serif;");

// Main window. Tokens: @name@ (see Theme::expand).
const QString kMainTemplate = QStringLiteral(
    "QMainWindow, QWidget {"
    "@font@"
    "}"
    "QMainWindow {"
    "    background-color: @windowBg@;"
    "    color: @text@;"
    "}"
    "QSplitter::handle {"
    "    background-color: @splitter@;"
    "}"
    "QLineEdit, QComboBox {"
    "    background-color: @inputBg@;"
    "    border: 1px solid @border@;"
    "    border-radius: 5px;"
    "    color: @text@;"
    "    padding: 5px 8px;"
    "}"
    "QLineEdit:focus, QComboBox:focus {"
    "    border-color: @accent@;"
    "}"
    "QComboBox QAbstractItemView {"
    "    background-color: @inputBg@;"
    "    color: @text@;"
    "    selection-background-color: @accent@;"
    "    selection-color: #ffffff;"
    "    border: 1px solid @border@;"
    "    border-radius: 5px;"
    "}"
    "QPushButton {"
    "    background-color: @buttonBg@;"
    "    border: 1px solid @border@;"
    "    border-radius: 5px;"
    "    color: @text@;"
    "    padding: 5px 12px;"
    "}"
    "QPushButton:hover {"
    "    background-color: @buttonHover@;"
    "    border-color: @accent@;"
    "}"
    "QPushButton:checked {"
    "    background-color: @accent@;"
    "    color: #ffffff;"
    "    border-color: @checkedBorder@;"
    "}"
    "QListWidget {"
    "    background-color: @listBg@;"
    "    border: 1px solid @border@;"
    "    border-radius: 6px;"
    "    color: @text@;"
    "    outline: none;"
    "    padding: 4px;"
    "}"
    "QListWidget::item {"
    "    padding: 6px 10px;"
    "    border-radius: 5px;"
    "    margin: 1px 2px;"
    "}"
    "QListWidget::item:hover {"
    "    background-color: @listItemHover@;"
    "}"
    "QListWidget::item:selected {"
    "    background-color: @listSelectedBg@;"
    "    color: @listSelectedText@;"
    "    font-weight: bold;"
    "}"
    "QFrame {"
    "    background-color: @frameBg@;"
    "    border: 1px solid @border@;"
    "    border-radius: 6px;"
    "}"
    "QFrame#batchToolbar {"
    "    background-color: @batchBg@;"
    "    border: 1px solid @batchBorder@;"
    "    border-radius: 8px;"
    "}"
    "QFrame#similarityBanner {"
    "    background-color: @similarityBg@;"
    "    border: 1px solid @similarityBorder@;"
    "    border-radius: 6px;"
    "}"
    "QLabel {"
    "    background-color: transparent;"
    "    color: @text@;"
    "    border: none;"
    "}"
    // Dialogs opened from the main window (the folder picker) inherit this
    // stylesheet; the QFrame rule above also matches their item views.
    "QDialog {"
    "    background-color: @windowBg@;"
    "    color: @text@;"
    "}"
    "QAbstractItemView {"
    "    background-color: @listBg@;"
    "    alternate-background-color: @listItemHover@;"
    "    color: @text@;"
    "    selection-background-color: @accent@;"
    "    selection-color: #ffffff;"
    "}"
    "QHeaderView {"
    "    background-color: @buttonBg@;"
    "    border: none;"
    "}"
    "QHeaderView::section {"
    "    background-color: @buttonBg@;"
    "    color: @text@;"
    "    border: none;"
    "    border-right: 1px solid @border@;"
    "    border-bottom: 1px solid @border@;"
    "    padding: 4px 6px;"
    "}"
    "QToolButton {"
    "    background-color: @buttonBg@;"
    "    border: 1px solid @border@;"
    "    border-radius: 5px;"
    "    color: @text@;"
    "    padding: 3px;"
    "}"
    "QToolButton:hover {"
    "    background-color: @buttonHover@;"
    "    border-color: @accent@;"
    "}"
    "QToolButton:checked {"
    "    background-color: @accent@;"
    "    border-color: @checkedBorder@;"
    "}"
    "QPushButton:disabled, QToolButton:disabled, QLabel:disabled {"
    "    color: @disabledText@;"
    "}"
    "QScrollBar:vertical {"
    "    background: @scrollTrack@;"
    "    width: 8px;"
    "    margin: 0px;"
    "}"
    "QScrollBar::handle:vertical {"
    "    background: @scrollHandle@;"
    "    min-height: 20px;"
    "    border-radius: 4px;"
    "}"
    "QScrollBar::handle:vertical:hover {"
    "    background: @accent@;"
    "}"
    "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {"
    "    height: 0px;"
    "}"
    "QScrollBar:horizontal {"
    "    background: @scrollTrack@;"
    "    height: 8px;"
    "    margin: 0px;"
    "}"
    "QScrollBar::handle:horizontal {"
    "    background: @scrollHandle@;"
    "    min-width: 20px;"
    "    border-radius: 4px;"
    "}"
    "QScrollBar::handle:horizontal:hover {"
    "    background: @accent@;"
    "}"
    "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {"
    "    width: 0px;"
    "}"
);

const QString kViewerTemplate = QStringLiteral(
    "QMainWindow, QWidget {"
    "@font@"
    "    background-color: @viewerBg@;"
    "    color: @viewerText@;"
    "}"
    "QPushButton {"
    "    background-color: @viewerButtonBg@;"
    "    color: @viewerText@;"
    "    border: 1px solid @viewerButtonBorder@;"
    "    border-radius: 5px;"
    "    padding: 5px 10px;"
    "    font-size: 11px;"
    "}"
    "QPushButton:hover {"
    "    background-color: @viewerButtonHover@;"
    "    border-color: @accent@;"
    "}"
    "QScrollArea {"
    "    background-color: @viewerCanvas@;"
    "    border: none;"
    "}"
    "QLabel {"
    "    color: @viewerLabel@;"
    "}"
);

const QString kMenuTemplate = QStringLiteral(
    "QMenu {"
    "    background-color: @menuBg@;"
    "    color: @menuText@;"
    "    border: 1px solid @menuBorder@;"
    "    border-radius: 6px;"
    "    padding: 4px;"
    "}"
    "QMenu::item {"
    "    padding: 6px 20px 6px 12px;"
    "    border-radius: 4px;"
    "}"
    "QMenu::item:selected {"
    "    background-color: @accent@;"
    "    color: #ffffff;"
    "}"
    "QMenu::separator {"
    "    height: 1px;"
    "    background-color: @menuSeparator@;"
    "    margin: 4px 8px;"
    "}"
);

const QString kAspectPillTemplate = QStringLiteral(
    "QPushButton {"
    "    background-color: @pillBg@;"
    "    color: @pillText@;"
    "    border: 1px solid @pillBorder@;"
    "    border-radius: 4px;"
    "    padding: 3px 9px;"
    "    font-size: 11px;"
    "    font-weight: normal;"
    "}"
    "QPushButton:hover {"
    "    background-color: @pillHover@;"
    "    border-color: @accent@;"
    "}"
);

Theme makeDark() {
    // A slate dark theme: surfaces sit well above black and borders are clearly
    // visible, so text, inputs and cards keep their contrast.
    Theme t;
    t.dark = true;
    t.windowBg = QStringLiteral("#1f2430");
    t.text = QStringLiteral("#e8ecf3");
    t.disabledText = QStringLiteral("#8691a6");
    t.splitter = QStringLiteral("#3b4357");
    t.inputBg = QStringLiteral("#2a3142");
    t.border = QStringLiteral("#434c62");
    t.buttonBg = QStringLiteral("#2c3446");
    t.buttonHover = QStringLiteral("#38425a");
    t.checkedBorder = QStringLiteral("#818cf8");
    t.listBg = QStringLiteral("#262c3a");
    t.listItemHover = QStringLiteral("#313a4d");
    t.listSelectedBg = QStringLiteral("#2f3f5c");
    t.listSelectedText = QStringLiteral("#7dd3fc");
    t.frameBg = QStringLiteral("#262c3a");
    t.batchBg = QStringLiteral("#1e2b46");
    t.batchBorder = QStringLiteral("#3d5ca8");
    t.similarityBg = QStringLiteral("#2b2862");
    t.similarityBorder = QStringLiteral("#6366f1");
    t.scrollTrack = QStringLiteral("#1f2430");
    t.scrollHandle = QStringLiteral("#536079");

    t.pillBg = QStringLiteral("#2c3446");
    t.pillText = QStringLiteral("#e8ecf3");
    t.pillBorder = QStringLiteral("#434c62");
    t.pillHover = QStringLiteral("#38425a");

    t.viewerBg = QStringLiteral("#1f2430");
    t.viewerText = QStringLiteral("#e8ecf3");
    t.viewerButtonBg = QStringLiteral("#2c3446");
    t.viewerButtonBorder = QStringLiteral("#434c62");
    t.viewerButtonHover = QStringLiteral("#38425a");
    t.viewerCanvas = QStringLiteral("#171b25");
    t.viewerLabel = QStringLiteral("#b6c1d4");

    t.galleryBg = QStringLiteral("#1f2430");
    t.cardBg = QStringLiteral("#2a3142");
    t.cardHoverBg = QStringLiteral("#343d52");
    t.cardSelectedBg = QStringLiteral("#1f3a5c");
    t.cardBorder = QStringLiteral("#434c62");
    t.thumbPlaceholder = QStringLiteral("#353e52");
    t.placeholderIcon = QStringLiteral("#7f8ba3");
    t.cardTitle = QStringLiteral("#eef1f6");
    t.cardSubtitle = QStringLiteral("#aab5c8");

    t.menuBg = QStringLiteral("#2a3142");
    t.menuText = QStringLiteral("#eef2f7");
    t.menuBorder = QStringLiteral("#4a5470");
    t.menuSeparator = QStringLiteral("#4a5470");
    return t;
}

Theme makeLight() {
    Theme t;
    t.dark = false;
    t.windowBg = QStringLiteral("#f8fafc");
    t.text = QStringLiteral("#0f172a");
    t.disabledText = QStringLiteral("#94a3b8");
    t.splitter = QStringLiteral("#cbd5e1");
    t.inputBg = QStringLiteral("#ffffff");
    t.border = QStringLiteral("#cbd5e1");
    t.buttonBg = QStringLiteral("#ffffff");
    t.buttonHover = QStringLiteral("#f1f5f9");
    t.checkedBorder = QStringLiteral("#4338ca");
    t.listBg = QStringLiteral("#ffffff");
    t.listItemHover = QStringLiteral("#f1f5f9");
    t.listSelectedBg = QStringLiteral("#e0f2fe");
    t.listSelectedText = QStringLiteral("#0284c7");
    t.frameBg = QStringLiteral("#ffffff");
    t.batchBg = QStringLiteral("#f0f5ff");
    t.batchBorder = QStringLiteral("#b4c8f0");
    t.similarityBg = QStringLiteral("#e0e7ff");
    t.similarityBorder = QStringLiteral("#6366f1");
    t.scrollTrack = QStringLiteral("#f8fafc");
    t.scrollHandle = QStringLiteral("#cbd5e1");

    t.pillBg = QStringLiteral("#f1f5f9");
    t.pillText = QStringLiteral("#334155");
    t.pillBorder = QStringLiteral("#cbd5e1");
    t.pillHover = QStringLiteral("#e2e8f0");

    t.viewerBg = QStringLiteral("#f8fafc");
    t.viewerText = QStringLiteral("#0f172a");
    t.viewerButtonBg = QStringLiteral("#ffffff");
    t.viewerButtonBorder = QStringLiteral("#cbd5e1");
    t.viewerButtonHover = QStringLiteral("#f1f5f9");
    t.viewerCanvas = QStringLiteral("#e2e8f0");
    t.viewerLabel = QStringLiteral("#475569");

    t.galleryBg = QStringLiteral("#f8fafc");
    t.cardBg = QStringLiteral("#f8fafc");
    t.cardHoverBg = QStringLiteral("#ebf2fc");
    t.cardSelectedBg = QStringLiteral("#e0f2fe");
    t.cardBorder = QStringLiteral("#dce1eb");
    t.thumbPlaceholder = QStringLiteral("#e6ebf5");
    t.placeholderIcon = QStringLiteral("#a0afc3");
    t.cardTitle = QStringLiteral("#1e2837");
    t.cardSubtitle = QStringLiteral("#64748b");

    t.menuBg = QStringLiteral("#ffffff");
    t.menuText = QStringLiteral("#0f172a");
    t.menuBorder = QStringLiteral("#cbd5e1");
    t.menuSeparator = QStringLiteral("#e2e8f0");
    return t;
}

} // namespace

const QString& Theme::accent() {
    static const QString value = QStringLiteral("#4f46e5");
    return value;
}

const QString& Theme::accentPressed() {
    static const QString value = QStringLiteral("#4338ca");
    return value;
}

const QString& Theme::highlight() {
    static const QString value = QStringLiteral("#38bdf8");
    return value;
}

const Theme& Theme::darkTheme() {
    static const Theme theme = makeDark();
    return theme;
}

const Theme& Theme::lightTheme() {
    static const Theme theme = makeLight();
    return theme;
}

QString Theme::expand(const QString& tmpl) const {
    const QVector<QPair<QString, const QString*>> tokens = {
        {QStringLiteral("font"), &kFontFamily},
        {QStringLiteral("accent"), &accent()},
        {QStringLiteral("windowBg"), &windowBg},
        {QStringLiteral("text"), &text},
        {QStringLiteral("disabledText"), &disabledText},
        {QStringLiteral("splitter"), &splitter},
        {QStringLiteral("inputBg"), &inputBg},
        {QStringLiteral("border"), &border},
        {QStringLiteral("buttonBg"), &buttonBg},
        {QStringLiteral("buttonHover"), &buttonHover},
        {QStringLiteral("checkedBorder"), &checkedBorder},
        {QStringLiteral("listBg"), &listBg},
        {QStringLiteral("listItemHover"), &listItemHover},
        {QStringLiteral("listSelectedBg"), &listSelectedBg},
        {QStringLiteral("listSelectedText"), &listSelectedText},
        {QStringLiteral("frameBg"), &frameBg},
        {QStringLiteral("batchBg"), &batchBg},
        {QStringLiteral("batchBorder"), &batchBorder},
        {QStringLiteral("similarityBg"), &similarityBg},
        {QStringLiteral("similarityBorder"), &similarityBorder},
        {QStringLiteral("scrollTrack"), &scrollTrack},
        {QStringLiteral("scrollHandle"), &scrollHandle},
        {QStringLiteral("pillBg"), &pillBg},
        {QStringLiteral("pillText"), &pillText},
        {QStringLiteral("pillBorder"), &pillBorder},
        {QStringLiteral("pillHover"), &pillHover},
        {QStringLiteral("viewerBg"), &viewerBg},
        {QStringLiteral("viewerText"), &viewerText},
        {QStringLiteral("viewerButtonBg"), &viewerButtonBg},
        {QStringLiteral("viewerButtonBorder"), &viewerButtonBorder},
        {QStringLiteral("viewerButtonHover"), &viewerButtonHover},
        {QStringLiteral("viewerCanvas"), &viewerCanvas},
        {QStringLiteral("viewerLabel"), &viewerLabel},
        {QStringLiteral("menuBg"), &menuBg},
        {QStringLiteral("menuText"), &menuText},
        {QStringLiteral("menuBorder"), &menuBorder},
        {QStringLiteral("menuSeparator"), &menuSeparator},
    };
    QString out = tmpl;
    for (const auto& token : tokens) {
        out.replace(QLatin1Char('@') + token.first + QLatin1Char('@'), *token.second);
    }
    return out;
}

QString Theme::mainWindowStyleSheet() const {
    return expand(kMainTemplate);
}

QString Theme::viewerStyleSheet() const {
    return expand(kViewerTemplate);
}

QString Theme::menuStyleSheet() const {
    return expand(kMenuTemplate);
}

QString Theme::aspectPillStyleSheet(bool selected) const {
    if (selected) {
        return QStringLiteral(
            "QPushButton {"
            "    background-color: %1;"
            "    color: #ffffff;"
            "    border: 1px solid #6366f1;"
            "    border-radius: 4px;"
            "    padding: 3px 9px;"
            "    font-size: 11px;"
            "    font-weight: bold;"
            "}"
        ).arg(accent());
    }
    return expand(kAspectPillTemplate);
}

QPalette Theme::palette() const {
    const QColor window(windowBg);
    const QColor fg(text);
    const QColor base(listBg);
    const QColor button(buttonBg);
    const QColor muted(disabledText);
    const QColor accentColor(accent());

    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, fg);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, QColor(listItemHover));
    p.setColor(QPalette::Text, fg);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, fg);
    p.setColor(QPalette::BrightText, QColor(dark ? "#ffffff" : "#000000"));
    p.setColor(QPalette::ToolTipBase, QColor(menuBg));
    p.setColor(QPalette::ToolTipText, QColor(menuText));
    p.setColor(QPalette::Highlight, accentColor);
    p.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    p.setColor(QPalette::Link, QColor(highlight()));
    p.setColor(QPalette::PlaceholderText, muted);
    p.setColor(QPalette::Light, QColor(buttonHover));
    p.setColor(QPalette::Midlight, QColor(buttonHover));
    p.setColor(QPalette::Mid, QColor(border));
    p.setColor(QPalette::Dark, QColor(splitter));
    p.setColor(QPalette::Shadow, QColor(dark ? "#0b0d12" : "#94a3b8"));
    for (const QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text,
                                           QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, role, muted);
    }
    return p;
}

void Theme::applyApplicationPalette() const {
    QApplication::setPalette(palette());
}

QString Theme::colorPillStyleSheet(const QString& background, bool darkText, bool selected) {
    const QString textColor = darkText ? QStringLiteral("#0f172a") : QStringLiteral("#ffffff");
    const QString border = selected
        ? QStringLiteral("border: 2px solid #ffffff; font-weight: bold;")
        : QStringLiteral("border: 1px solid rgba(255, 255, 255, 0.25); font-weight: normal;");
    return QStringLiteral(
        "QPushButton {"
        "    background-color: %1;"
        "    color: %2;"
        "    %3"
        "    border-radius: 4px;"
        "    padding: 2px 7px;"
        "    font-size: 11px;"
        "}"
        "QPushButton:hover {"
        "    border: 2px solid #00d2ff;"
        "}"
    ).arg(background, textColor, border);
}

QString Theme::dragButtonStyleSheet(const QString& padding) {
    return QStringLiteral(
        "QPushButton {"
        "    background-color: %1;"
        "    color: #ffffff;"
        "    font-weight: bold;"
        "    padding: %3;"
        "    border-radius: 5px;"
        "    border: none;"
        "}"
        "QPushButton:hover {"
        "    background-color: %2;"
        "}"
    ).arg(accent(), accentPressed(), padding);
}

QString Theme::selectModeActiveStyleSheet() {
    return QStringLiteral(
        "QPushButton {"
        "    background-color: #12263e;"
        "    color: #00d2ff;"
        "    border: 1.5px solid #00d2ff;"
        "    font-weight: bold;"
        "    border-radius: 5px;"
        "    padding: 5px 12px;"
        "}"
    );
}

QString Theme::similarityLabelStyleSheet() {
    return QStringLiteral("font-weight: bold; font-size: 13px; color: #a5b4fc;");
}

QString Theme::similarityClearButtonStyleSheet() {
    return QStringLiteral("background-color: %1; color: #ffffff; padding: 4px 10px; border-radius: 4px; font-weight: bold;")
        .arg(accentPressed());
}

QString Theme::batchCountStyleSheet(bool emphasised) {
    return emphasised
        ? QStringLiteral("color: %1; font-weight: bold; font-size: 13px;").arg(highlight())
        : QStringLiteral("color: %1;").arg(highlight());
}

QString Theme::viewerInfoStyleSheet() {
    return QStringLiteral("color: %1; font-weight: bold; font-size: 11px;").arg(highlight());
}

} // namespace OmniView
