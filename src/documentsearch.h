#pragma once

#include <QObject>
#include <QString>

#include "textsearch.h"

class BlockModel;

// Find in the document, for the view: the query, how many matches it has,
// which one is current, and moving between them. Matching runs on a worker
// thread, so a query in a huge document never freezes the window. The marks
// themselves are drawn by the block model, which this keeps informed.
class DocumentSearch : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString query READ query NOTIFY queryChanged)
    Q_PROPERTY(int matchCount READ matchCount NOTIFY matchesChanged)
    // Counted from 0; -1 while there is no match.
    Q_PROPERTY(int currentIndex READ currentIndex NOTIFY currentChanged)
    Q_PROPERTY(int currentRow READ currentRow NOTIFY currentChanged)
    // True from a new query until its matches are in.
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)

public:
    explicit DocumentSearch(BlockModel *model, QObject *parent = nullptr);

    QString query() const { return m_query; }
    int matchCount() const { return int(m_matches.size()); }
    int currentIndex() const { return m_current; }
    int currentRow() const;
    bool searching() const { return m_searching; }

    // Searches for the query. The first match at or after `fromRow` (the
    // block at the top of the page) becomes current, so searching starts
    // where the reader is.
    Q_INVOKABLE void find(const QString &query, int fromRow = 0);
    // Next and previous wrap around the ends.
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void clear();
    // The document changed: matches again, keeping the current match's place.
    void refresh();
    // Another document was opened: matches again from its top and jumps to
    // the first match, since the old match's place means nothing there.
    void restart();

signals:
    void queryChanged();
    void matchesChanged();
    void currentChanged();
    void searchingChanged();
    // The view brings this row into sight.
    void jumpRequested(int row);

private:
    void start(int fromRow, bool jump);
    void finish(const QList<TextSearch::Match> &matches, int fromRow, bool jump);
    void setCurrent(int index);
    TextSearch::Match currentMatch() const;
    void setSearching(bool searching);

    BlockModel *m_model;
    QString m_query;
    QList<TextSearch::Match> m_matches;
    int m_current = -1;
    bool m_searching = false;
    // Bumped per search, so the matches of a query typed over are dropped.
    int m_generation = 0;
};
