#pragma once

#include <QPalette>
#include <QString>

namespace OmniView {

// The dark and light palettes and every stylesheet built from them, in one
// place. MainWindow, ViewerWindow and GalleryView only pick a mode and apply
// the stylesheets; none of them hold colour literals.
struct Theme {
    bool dark = true;

    // Main window chrome.
    QString windowBg;
    QString text;
    QString disabledText;
    QString splitter;
    QString inputBg;
    QString border;
    QString buttonBg;
    QString buttonHover;
    QString checkedBorder;
    QString listBg;
    QString listItemHover;
    QString listSelectedBg;
    QString listSelectedText;
    QString frameBg;
    QString batchBg;
    QString batchBorder;
    QString similarityBg;
    QString similarityBorder;
    QString scrollTrack;
    QString scrollHandle;

    // Unselected aspect-ratio pills.
    QString pillBg;
    QString pillText;
    QString pillBorder;
    QString pillHover;

    // Viewer window.
    QString viewerBg;
    QString viewerText;
    QString viewerButtonBg;
    QString viewerButtonBorder;
    QString viewerButtonHover;
    QString viewerCanvas;
    QString viewerLabel;

    // Gallery cards, painted by GalleryDelegate on the GalleryView viewport.
    QString galleryBg;
    QString cardBg;
    QString cardHoverBg;
    QString cardSelectedBg;
    QString cardBorder;
    QString thumbPlaceholder;
    QString placeholderIcon;
    QString cardTitle;
    QString cardSubtitle;

    // Card context menu.
    QString menuBg;
    QString menuText;
    QString menuBorder;
    QString menuSeparator;

    // Shared by both modes.
    static const QString& accent();        // indigo: focus, hover borders, primary buttons
    static const QString& accentPressed(); // primary button hover
    static const QString& highlight();     // sky blue: counters and info text

    static const Theme& darkTheme();
    static const Theme& lightTheme();
    static const Theme& forMode(bool dark) { return dark ? darkTheme() : lightTheme(); }

    QString mainWindowStyleSheet() const;
    QString viewerStyleSheet() const;
    QString menuStyleSheet() const;
    QString aspectPillStyleSheet(bool selected) const;

    // A full widget palette for this mode. Applied to the whole application so
    // widgets the stylesheets do not name (Qt's own file dialog, its item
    // views, headers and tool buttons) get readable colours too, whatever the
    // desktop's own theme is.
    QPalette palette() const;
    void applyApplicationPalette() const;

    // Mode-independent pieces.
    static QString colorPillStyleSheet(const QString& background, bool darkText, bool selected);
    // Primary "Drag to Attach" button; padding differs between the toolbars.
    static QString dragButtonStyleSheet(const QString& padding);
    static QString selectModeActiveStyleSheet();
    static QString similarityLabelStyleSheet();
    static QString similarityClearButtonStyleSheet();
    static QString batchCountStyleSheet(bool emphasised);
    static QString viewerInfoStyleSheet();

private:
    // Replaces every @name@ token in tmpl with this theme's value.
    QString expand(const QString& tmpl) const;
};

} // namespace OmniView
