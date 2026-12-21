#pragma once

#include <QObject>

class BlockModel;
class DocumentSearch;

// Which of the window's panels are open and which one has the arrow keys:
// the table of contents, the search, and the page. The view lays them out
// and moves the keyboard focus when asked; every decision about what opens,
// closes or takes the keys is made here, so it is tested without a window.
class ReaderPanels : public QObject {
    Q_OBJECT
    // Whether the reader wants the table of contents; remembered by the backend.
    Q_PROPERTY(bool outlineOpen READ outlineOpen WRITE setOutlineOpen NOTIFY outlineOpenChanged)
    // Open and with a document to list.
    Q_PROPERTY(bool outlineShown READ outlineShown NOTIFY outlineShownChanged)
    // Set by the view: whether the window has room for the contents beside
    // the page, rather than over it.
    Q_PROPERTY(bool outlineDocked READ outlineDocked WRITE setOutlineDocked NOTIFY outlineDockedChanged)
    // While true, the arrow keys and Enter work the table of contents.
    Q_PROPERTY(bool outlineKeys READ outlineKeys NOTIFY outlineKeysChanged)
    Q_PROPERTY(bool searchOpen READ searchOpen NOTIFY searchOpenChanged)

public:
    ReaderPanels(BlockModel *model, DocumentSearch *search, QObject *parent = nullptr);

    bool outlineOpen() const { return m_outlineOpen; }
    void setOutlineOpen(bool open);
    bool outlineShown() const;
    bool outlineDocked() const { return m_outlineDocked; }
    void setOutlineDocked(bool docked);
    bool outlineKeys() const { return m_outlineKeys; }
    bool searchOpen() const { return m_searchOpen; }

    // T: opens the contents with the keys in them, or closes them.
    Q_INVOKABLE void toggleOutline();
    // An entry was chosen: the keys go back to the page, and contents that
    // cover the page get out of the way.
    Q_INVOKABLE void leaveOutline();
    Q_INVOKABLE void openSearch();
    Q_INVOKABLE void closeSearch();
    // The reader clicked the page: the keys go back to it.
    Q_INVOKABLE void focusPage();
    // Escape steps back one level: out of the contents, then out of the
    // search, then closes contents that cover the page.
    Q_INVOKABLE void stepBack();

signals:
    void outlineOpenChanged();
    void outlineShownChanged();
    void outlineDockedChanged();
    void outlineKeysChanged();
    void searchOpenChanged();
    // The view marks the reader's current heading in the contents.
    void outlineSelectionRequested();
    void searchFocusRequested();
    void pageFocusRequested();

private:
    void setOutlineKeys(bool keys);
    void setSearchOpen(bool open);

    BlockModel *m_model;
    DocumentSearch *m_search;
    bool m_outlineOpen = false;
    bool m_outlineDocked = false;
    bool m_outlineKeys = false;
    bool m_searchOpen = false;
};
