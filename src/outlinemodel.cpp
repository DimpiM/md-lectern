#include "outlinemodel.h"

OutlineModel::OutlineModel(QObject *parent) : QAbstractListModel(parent) {}

int OutlineModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : int(m_entries.size());
}

QHash<int, QByteArray> OutlineModel::roleNames() const {
    return {{TitleRole, "title"}, {DepthRole, "depth"}, {RowRole, "row"}, {RightToLeftRole, "rightToLeft"}};
}

QVariant OutlineModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid))
        return {};
    const Outline::Entry &entry = m_entries.at(index.row());
    switch (role) {
    case TitleRole:
        return entry.title;
    case DepthRole:
        return entry.depth;
    case RowRole:
        return entry.row;
    case RightToLeftRole:
        return entry.rightToLeft;
    default:
        return {};
    }
}

void OutlineModel::setBlocks(const BlockList &blocks) {
    QList<Outline::Entry> entries = Outline::build(blocks);
    // A reload that doesn't touch a heading keeps the list as it is, so the
    // sidebar doesn't flicker or lose its scroll position.
    if (entries == m_entries)
        return;
    const bool countChanges = entries.size() != m_entries.size();
    beginResetModel();
    m_entries = std::move(entries);
    endResetModel();
    if (countChanges)
        emit countChanged();
    updateCurrentIndex();
}

int OutlineModel::rowOf(int index) const {
    return index >= 0 && index < m_entries.size() ? m_entries[index].row : -1;
}

void OutlineModel::setTopRow(int row) {
    if (row == m_topRow)
        return;
    m_topRow = row;
    emit topRowChanged();
    updateCurrentIndex();
}

void OutlineModel::updateCurrentIndex() {
    const int index = Outline::entryForRow(m_entries, m_topRow);
    if (index == m_currentIndex)
        return;
    m_currentIndex = index;
    emit currentIndexChanged();
}
