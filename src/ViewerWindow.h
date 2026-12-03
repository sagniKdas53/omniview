#pragma once

#include <QMainWindow>
#include <QScrollArea>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVector>
#include <QHash>
#include "Database.h"
#include "ImageDecoder.h"

#include <functional>

namespace OmniView {

class DragButton : public QPushButton {
    Q_OBJECT
public:
    explicit DragButton(const QString& text, QWidget* parent = nullptr);
    void setFilePath(const QString& path) {
        m_filePaths = path.isEmpty() ? QStringList() : QStringList{path};
    }
    void setFilePaths(const QStringList& paths) { m_filePaths = paths; }
    QStringList filePaths() const { return m_filePaths; }
    QString filePath() const { return m_filePaths.isEmpty() ? QString() : m_filePaths.first(); }

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    QStringList m_filePaths;
    QPoint m_dragStartPos;
    bool m_pressed = false; // (0,0) is a valid press position, so track it explicitly
};

class ViewerWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit ViewerWindow(QWidget* parent = nullptr);

    using RecordLookup = std::function<ImageRecord(const QString& path)>;

    // Shows items[index]; the viewer keeps its own copy of the list.
    void showImage(const QVector<ImageRecord>& items, int index);
    // Same, for a list of paths whose records are looked up only when shown
    // (the gallery passes its row order; copying it is O(1)).
    void showPaths(QVector<QString> paths, RecordLookup lookup, int index);
    int itemCount() const { return static_cast<int>(m_paths.size()); }
    int currentIndex() const { return m_currentIndex; }
    double zoomFactor() const { return m_zoomFactor; }
    bool fitMode() const { return m_fitMode; }

    static constexpr double MIN_ZOOM = 0.01;
    static constexpr double MAX_ZOOM = 10.0;
    static constexpr int MAX_VIEW_DIMENSION = 8192;
    // Decoded full-size images kept for the current and neighbouring items.
    static constexpr int DECODE_CACHE_ENTRIES = 3;
    static constexpr qint64 DECODE_CACHE_BYTES = qint64(512) * 1024 * 1024;

    void setDarkMode(bool dark);
    void setFavoriteState(const QString& path, bool favorite);
    // Supplies an already cached thumbnail, shown scaled up while the full
    // image decodes. May return a null pixmap.
    void setPreviewProvider(std::function<QPixmap(const QString&)> provider) {
        m_previewProvider = std::move(provider);
    }

    // True while the current item's full decode has not arrived yet.
    bool isLoading() const { return m_loading; }
    const QImage& currentImage() const { return m_currentImage; }
    ImageDecoder* decoder() const { return m_decoder; }
    const DecodedImageCache& decodeCache() const { return m_decodeCache; }

signals:
    void favoriteToggled(int index, const QString& path);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void zoomIn();
    void zoomOut();
    void zoomFit();
    void zoomOriginal();
    void showPrevious();
    void showNext();
    void copyFile();
    void copyPath();
    void copyImage();
    void openDefaultViewer();
    void toggleFavorite();
    void showInFolder();

private:
    void showList(QVector<QString> paths, RecordLookup lookup, int index);
    ImageRecord recordAt(int index) const;
    void loadCurrentImage();
    void applyDecoded(const DecodedImage& decoded);
    void onDecoded(const DecodedImage& decoded);
    void requestDecodes();
    QStringList neighbourhoodPaths() const;
    void updateDisplay();
    void applyTheme();
    void zoomBy(double factor);

    QVector<QString> m_paths;
    RecordLookup m_lookup;
    mutable QHash<QString, ImageRecord> m_records;   // looked up so far (plus favourite changes)
    int m_currentIndex = 0;
    double m_zoomFactor = 1.0;
    bool m_fitMode = true;
    bool m_darkMode = true;

    QScrollArea* m_scrollArea = nullptr;
    QLabel* m_imageLabel = nullptr;
    QLabel* m_infoLabel = nullptr;
    QPushButton* m_btnFav = nullptr;
    DragButton* m_dragBtn = nullptr;

    ImageDecoder* m_decoder = nullptr;
    DecodedImageCache m_decodeCache{DECODE_CACHE_ENTRIES, DECODE_CACHE_BYTES};
    std::function<QPixmap(const QString&)> m_previewProvider;
    quint64 m_listGeneration = 0; // bumped for every new list; tags decode requests
    bool m_loading = false;     // m_currentImage is a preview (or empty) until the decode lands

    QImage m_currentImage;
    QSize m_originalSize;      // full, orientation-corrected size of the source
    QString m_loadError;
    QPoint m_panStartPos;
    bool m_panning = false;
    int m_wheelAccumulator = 0;
};

} // namespace OmniView
