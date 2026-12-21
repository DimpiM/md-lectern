#pragma once

#include <QAbstractListModel>

#include "outline.h"

// The table of contents for the view: one row per heading, with its title,
// its indentation and the block row it jumps to, plus which entry the reader
// is in. The view reports the block at the top of the page as `topRow`.
class OutlineModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int topRow READ topRow WRITE setTopRow NOTIFY topRowChanged)
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentIndexChanged)

public:
    enum Role {
        TitleRole = Qt::UserRole + 1,
        DepthRole,
        RowRole,
        RightToLeftRole,
    };

    explicit OutlineModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void setBlocks(const BlockList &blocks);
    const QList<Outline::Entry> &entries() const { return m_entries; }

    // The block row an entry jumps to, or -1.
    Q_INVOKABLE int rowOf(int index) const;

    int topRow() const { return m_topRow; }
    void setTopRow(int row);
    int currentIndex() const { return m_currentIndex; }

signals:
    void countChanged();
    void topRowChanged();
    void currentIndexChanged();

private:
    void updateCurrentIndex();

    QList<Outline::Entry> m_entries;
    int m_topRow = 0;
    int m_currentIndex = -1;
};
