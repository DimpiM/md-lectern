#include "readerpanels.h"

#include "blockmodel.h"
#include "documentsearch.h"

ReaderPanels::ReaderPanels(BlockModel *model, DocumentSearch *search, QObject *parent)
    : QObject(parent), m_model(model), m_search(search) {
    connect(m_model, &BlockModel::countChanged, this, &ReaderPanels::outlineShownChanged);
}

void ReaderPanels::setOutlineOpen(bool open) {
    if (open == m_outlineOpen)
        return;
    m_outlineOpen = open;
    emit outlineOpenChanged();
    emit outlineShownChanged();
}

bool ReaderPanels::outlineShown() const {
    return m_outlineOpen && m_model->rowCount() > 0;
}

void ReaderPanels::setOutlineDocked(bool docked) {
    if (docked == m_outlineDocked)
        return;
    m_outlineDocked = docked;
    emit outlineDockedChanged();
}

void ReaderPanels::toggleOutline() {
    const bool open = !m_outlineOpen;
    setOutlineOpen(open);
    setOutlineKeys(open);
    if (open)
        emit outlineSelectionRequested();
}

void ReaderPanels::leaveOutline() {
    setOutlineKeys(false);
    if (!m_outlineDocked)
        setOutlineOpen(false);
}

void ReaderPanels::openSearch() {
    setSearchOpen(true);
    setOutlineKeys(false);
    emit searchFocusRequested();
}

void ReaderPanels::closeSearch() {
    setSearchOpen(false);
    m_search->clear();
    emit pageFocusRequested();
}

void ReaderPanels::focusPage() {
    setOutlineKeys(false);
}

void ReaderPanels::stepBack() {
    if (m_outlineKeys)
        leaveOutline();
    else if (m_searchOpen)
        closeSearch();
    else if (outlineShown() && !m_outlineDocked)
        setOutlineOpen(false);
}

void ReaderPanels::setOutlineKeys(bool keys) {
    if (keys == m_outlineKeys)
        return;
    m_outlineKeys = keys;
    emit outlineKeysChanged();
}

void ReaderPanels::setSearchOpen(bool open) {
    if (open == m_searchOpen)
        return;
    m_searchOpen = open;
    emit searchOpenChanged();
}
