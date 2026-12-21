#include "documentsearch.h"

#include <QtConcurrent/QtConcurrentRun>

#include "blockmodel.h"

DocumentSearch::DocumentSearch(BlockModel *model, QObject *parent) : QObject(parent), m_model(model) {
    connect(m_model, &BlockModel::shownTextChanged, this, &DocumentSearch::refresh);
}

int DocumentSearch::currentRow() const {
    return currentMatch().row;
}

void DocumentSearch::find(const QString &query, int fromRow) {
    if (query != m_query) {
        m_query = query;
        emit queryChanged();
    }
    start(fromRow, true);
}

void DocumentSearch::refresh() {
    if (!m_query.isEmpty())
        start(std::max(0, currentRow()), false);
}

void DocumentSearch::restart() {
    if (!m_query.isEmpty())
        start(0, true);
}

void DocumentSearch::clear() {
    ++m_generation;
    setSearching(false);
    if (!m_query.isEmpty()) {
        m_query.clear();
        emit queryChanged();
    }
    finish({}, 0, false);
}

void DocumentSearch::start(int fromRow, bool jump) {
    const int generation = ++m_generation;
    if (m_query.isEmpty()) {
        setSearching(false);
        finish({}, 0, false);
        return;
    }
    setSearching(true);
    // The block list is shared, not copied, and the worker only reads it.
    QtConcurrent::run([blocks = m_model->blocks(), query = m_query, drawn = m_model->drawnDiagrams()] {
        return TextSearch::findMatches(blocks, query, drawn);
    })
        .then(this, [this, generation, fromRow, jump](const QList<TextSearch::Match> &matches) {
            if (generation != m_generation)
                return;
            setSearching(false);
            finish(matches, fromRow, jump);
        });
}

void DocumentSearch::finish(const QList<TextSearch::Match> &matches, int fromRow, bool jump) {
    const bool countChanges = matches.size() != m_matches.size();
    m_matches = matches;
    const auto first = std::find_if(m_matches.cbegin(), m_matches.cend(),
                                    [fromRow](const TextSearch::Match &match) { return match.row >= fromRow; });
    // Past the last match, the search wraps to the first.
    m_current = m_matches.isEmpty() ? -1 : first == m_matches.cend() ? 0 : int(first - m_matches.cbegin());
    m_model->setSearch(m_query, currentMatch());
    if (countChanges)
        emit matchesChanged();
    emit currentChanged();
    if (jump && m_current >= 0)
        emit jumpRequested(currentRow());
}

void DocumentSearch::next() {
    if (!m_matches.isEmpty())
        setCurrent((m_current + 1) % int(m_matches.size()));
}

void DocumentSearch::previous() {
    if (!m_matches.isEmpty())
        setCurrent((m_current - 1 + int(m_matches.size())) % int(m_matches.size()));
}

TextSearch::Match DocumentSearch::currentMatch() const {
    return m_current >= 0 ? m_matches[m_current] : TextSearch::Match{};
}

void DocumentSearch::setCurrent(int index) {
    m_current = index;
    m_model->setCurrentMatch(currentMatch());
    emit currentChanged();
    emit jumpRequested(currentRow());
}

void DocumentSearch::setSearching(bool searching) {
    if (searching == m_searching)
        return;
    m_searching = searching;
    emit searchingChanged();
}
