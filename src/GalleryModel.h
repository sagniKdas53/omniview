#pragma once

#include <QAbstractListModel>
#include <QVector>
#include <QHash>
#include <QStringList>
#include <functional>
#include "Database.h"
#include "ColorUtils.h"

namespace OmniView {

namespace GalleryRoles {
    enum {
        PathRole = Qt::UserRole + 1,
        FilenameRole,
        SubfolderRole,
        FileSizeRole,
        MTimeRole,
        WidthRole,
        HeightRole,
        AspectTypeRole,
        ColorNameRole,
        ColorRRole,
        ColorGRole,
        ColorBRole,
        DHashRole,
        ThumbPathRole,
        IsFavoriteRole,
        IndexedRole
    };
}

// Rows are identified by path. Two ways to fill the model:
//  - setRows(paths, rowOfPath): the row order only (from GalleryQuery). Full
//    records are loaded on demand, PAGE_SIZE rows at a time, through the page
//    loader, so a refresh costs O(1) on the GUI thread whatever the row count.
//  - setItems(records): everything at once (tests, small lists).
class GalleryModel : public QAbstractListModel {
    Q_OBJECT
public:
    static constexpr int PAGE_SIZE = 500;
    using PageLoader = std::function<QVector<ImageRecord>(const QStringList& paths)>;

    explicit GalleryModel(QObject* parent = nullptr);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setPageLoader(PageLoader loader) { m_loader = std::move(loader); }
    void setRows(QVector<QString> paths, QHash<QString, int> rowOfPath);
    void setItems(const QVector<ImageRecord>& items);

    // Loads the row's page if needed. The pointer stays valid until the next
    // reset.
    const ImageRecord* getItem(int row) const;
    // Never loads anything.
    QString pathAt(int row) const;
    const QVector<QString>& paths() const { return m_paths; }
    int rowForPath(const QString& path) const;
    int loadedPageCount() const { return static_cast<int>(m_pages.size()); }

    void updateItemFeatures(const QString& path, const ImageFeatures& feat);
    void setItemFavorite(const QString& path, bool fav);

private:
    ImageRecord* loadedItem(int row) const;   // nullptr if its page isn't loaded
    void ensurePage(int page) const;

    QVector<QString> m_paths;
    QHash<QString, int> m_pathToRow;
    PageLoader m_loader;
    // Loaded pages by page number. Lazily filled from const accessors.
    mutable QHash<int, QVector<ImageRecord>> m_pages;
};

} // namespace OmniView
