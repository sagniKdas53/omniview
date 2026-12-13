#include "GalleryModel.h"

#include <utility>

namespace OmniView {

GalleryModel::GalleryModel(QObject* parent)
    : QAbstractListModel(parent)
{
}

int GalleryModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) return 0;
    return static_cast<int>(m_paths.size());
}

QVariant GalleryModel::data(const QModelIndex& index, int role) const {
    const ImageRecord* itemPtr = index.isValid() ? getItem(index.row()) : nullptr;
    if (!itemPtr) {
        return QVariant();
    }
    const ImageRecord& item = *itemPtr;

    switch (role) {
    case Qt::DisplayRole:
    case GalleryRoles::FilenameRole:
        return item.filename;
    case GalleryRoles::PathRole:
        return item.path;
    case GalleryRoles::SubfolderRole:
        return item.subfolder;
    case GalleryRoles::FileSizeRole:
        return item.fileSize;
    case GalleryRoles::MTimeRole:
        return item.mtime;
    case GalleryRoles::WidthRole:
        return item.width;
    case GalleryRoles::HeightRole:
        return item.height;
    case GalleryRoles::AspectTypeRole:
        return item.aspectType;
    case GalleryRoles::ColorNameRole:
        return item.colorName;
    case GalleryRoles::ColorRRole:
        return item.colorR;
    case GalleryRoles::ColorGRole:
        return item.colorG;
    case GalleryRoles::ColorBRole:
        return item.colorB;
    case GalleryRoles::DHashRole:
        return item.dhash;
    case GalleryRoles::ThumbPathRole:
        return item.thumbPath;
    case GalleryRoles::IsFavoriteRole:
        return item.isFavorite;
    case GalleryRoles::IndexedRole:
        return item.indexed;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> GalleryModel::roleNames() const {
    QHash<int, QByteArray> roles;
    roles[GalleryRoles::PathRole] = "path";
    roles[GalleryRoles::FilenameRole] = "filename";
    roles[GalleryRoles::SubfolderRole] = "subfolder";
    roles[GalleryRoles::FileSizeRole] = "fileSize";
    roles[GalleryRoles::MTimeRole] = "mtime";
    roles[GalleryRoles::WidthRole] = "width";
    roles[GalleryRoles::HeightRole] = "height";
    roles[GalleryRoles::AspectTypeRole] = "aspectType";
    roles[GalleryRoles::ColorNameRole] = "colorName";
    roles[GalleryRoles::ColorRRole] = "colorR";
    roles[GalleryRoles::ColorGRole] = "colorG";
    roles[GalleryRoles::ColorBRole] = "colorB";
    roles[GalleryRoles::DHashRole] = "dhash";
    roles[GalleryRoles::ThumbPathRole] = "thumbPath";
    roles[GalleryRoles::IsFavoriteRole] = "isFavorite";
    roles[GalleryRoles::IndexedRole] = "indexed";
    return roles;
}

void GalleryModel::setRows(QVector<QString> paths, QHash<QString, int> rowOfPath) {
    beginResetModel();
    m_paths = std::move(paths);
    m_pathToRow = std::move(rowOfPath);
    m_pages.clear();
    endResetModel();
}

void GalleryModel::setItems(const QVector<ImageRecord>& items) {
    beginResetModel();
    m_paths.clear();
    m_paths.reserve(items.size());
    m_pathToRow.clear();
    m_pathToRow.reserve(static_cast<int>(items.size()));
    m_pages.clear();
    for (int i = 0; i < items.size(); ++i) {
        m_pathToRow.insert(items.at(i).path, i);
        m_paths.append(items.at(i).path);
    }
    for (int start = 0; start < items.size(); start += PAGE_SIZE) {
        m_pages.insert(start / PAGE_SIZE, items.mid(start, PAGE_SIZE));
    }
    endResetModel();
}

void GalleryModel::ensurePage(int page) const {
    if (m_pages.contains(page)) return;
    const int start = page * PAGE_SIZE;
    const int end = qMin(static_cast<int>(m_paths.size()), start + PAGE_SIZE);
    QStringList wanted;
    wanted.reserve(end - start);
    for (int row = start; row < end; ++row) wanted << m_paths.at(row);

    QHash<QString, ImageRecord> byPath;
    if (m_loader) {
        const QVector<ImageRecord> loaded = m_loader(wanted);
        byPath.reserve(static_cast<int>(loaded.size()));
        for (const ImageRecord& r : loaded) byPath.insert(r.path, r);
    }
    QVector<ImageRecord> rows;
    rows.reserve(end - start);
    for (const QString& path : wanted) {
        auto it = byPath.find(path);
        if (it != byPath.end()) {
            rows.append(*it);
        } else {
            // Removed since the query ran: a bare row until the next refresh.
            ImageRecord r;
            r.path = path;
            r.filename = path.section(QLatin1Char('/'), -1);
            rows.append(r);
        }
    }
    m_pages.insert(page, rows);
}

ImageRecord* GalleryModel::loadedItem(int row) const {
    if (row < 0 || row >= m_paths.size()) return nullptr;
    auto it = m_pages.find(row / PAGE_SIZE);
    if (it == m_pages.end()) return nullptr;
    const int offset = row % PAGE_SIZE;
    return offset < it->size() ? &(*it)[offset] : nullptr;
}

const ImageRecord* GalleryModel::getItem(int row) const {
    if (row < 0 || row >= m_paths.size()) return nullptr;
    ensurePage(row / PAGE_SIZE);
    return loadedItem(row);
}

QString GalleryModel::pathAt(int row) const {
    return (row >= 0 && row < m_paths.size()) ? m_paths.at(row) : QString();
}

int GalleryModel::rowForPath(const QString& path) const {
    return m_pathToRow.value(path, -1);
}

void GalleryModel::updateItemFeatures(const QString& path, const ImageFeatures& feat) {
    const int row = rowForPath(path);
    if (row < 0) return;
    if (!feat.valid) {
        // A failed decode: repaint the card so it shows the failure instead
        // of the loading placeholder.
        const QModelIndex idx = index(row, 0);
        emit dataChanged(idx, idx, {GalleryRoles::ThumbPathRole});
        return;
    }
    // Rows on pages not loaded yet will read the stored features from the DB.
    ImageRecord* loaded = loadedItem(row);
    if (!loaded) {
        const QModelIndex idx = index(row, 0);
        emit dataChanged(idx, idx);
        return;
    }
    ImageRecord& item = *loaded;
    if (feat.width <= 0 || feat.height <= 0) {
        item.thumbPath = feat.thumbPath;
        const QModelIndex idx = index(row, 0);
        emit dataChanged(idx, idx, {GalleryRoles::ThumbPathRole});
        return;
    }
    item.width = feat.width;
    item.height = feat.height;
    item.aspectType = feat.aspectType;
    item.colorName = feat.colorName;
    item.colorR = feat.colorR;
    item.colorG = feat.colorG;
    item.colorB = feat.colorB;
    item.dhash = feat.dhash;
    item.thumbPath = feat.thumbPath;
    item.indexed = true;

    const QModelIndex idx = index(row, 0);
    emit dataChanged(idx, idx);
}

void GalleryModel::setItemFavorite(const QString& path, bool fav) {
    const int row = rowForPath(path);
    if (row < 0) return;
    if (ImageRecord* item = loadedItem(row)) item->isFavorite = fav;
    const QModelIndex idx = index(row, 0);
    emit dataChanged(idx, idx, {GalleryRoles::IsFavoriteRole});
}

} // namespace OmniView
