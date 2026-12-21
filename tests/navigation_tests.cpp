// Finding one's way through a document: the table of contents and the search,
// from the plain functions behind them up to the keys in the real window.
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTextDocument>
#include <QtTest>
#include <memory>

#include "backend.h"
#include "documentsearch.h"
#include "markdownparser.h"
#include "outline.h"
#include "outlinemodel.h"
#include "readerpanels.h"
#include "quickitems.h"
#include "textsearch.h"
#include "textsize.h"
#include "theme.h"
#include "translator.h"

namespace {

using QuickItems::named;

const char *const longDocument = "# Start\n\nIntro text.\n\n"
                                 "## Second\n\nSome words about apples.\n\n"
                                 "### Deeper\n\nMore about apples & pears.\n\n"
                                 "## Third\n\nThe end, with a last apple.\n";

bool writeFile(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

// A long document: enough paragraphs between the headings that each heading
// needs a scroll to reach.
QByteArray tallDocument() {
    QByteArray markdown;
    for (const char *title : {"Alpha", "Beta", "Gamma", "Delta"}) {
        markdown += QByteArray("## ") + title + "\n\n";
        for (int i = 0; i < 25; ++i)
            markdown += "A paragraph of filler that pads the section out. Needle " + QByteArray(title) + ".\n\n";
    }
    return markdown;
}

// Types into whatever has the keyboard; QTest's keyClicks takes widgets only.
void typeText(QWindow *window, const QByteArray &text) {
    for (const char character : text)
        QTest::keyClick(window, character);
}

// Whether marking kept the rich text well formed: Qt reads it back to the
// same text the reader saw before.
QString shownText(const QString &richText) {
    QTextDocument document;
    document.setHtml(richText);
    return document.toPlainText();
}

// The real window with the real backend, reading its settings and caches
// from a temp folder, and failing on any QML warning.
struct Reader {
    QTemporaryDir dir;
    Translator translator{dir.filePath("language")};
    Theme theme{dir.path()};
    TextSize textSize{dir.filePath("shell.toml"), dir.filePath("theme-shell.toml")};
    std::unique_ptr<Backend> backend;
    QQmlApplicationEngine engine;
    QStringList warnings;
    QQuickWindow *window = nullptr;

    explicit Reader(QObject *context) {
        QCoreApplication::installTranslator(&translator);
        Backend::Locations locations{dir.filePath("mermaid"), dir.filePath("no-mmdc"), dir.filePath("images"),
                                     dir.filePath("settings.conf")};
        backend = std::make_unique<Backend>(nullptr, locations);
        backend->setParser(parseMarkdown);
        QObject::connect(&engine, &QQmlEngine::warnings, context, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("textSize", &textSize);
        engine.rootContext()->setContextProperty("backend", backend.get());
    }

    ~Reader() { QCoreApplication::removeTranslator(&translator); }

    bool show(const QByteArray &markdown) {
        engine.load(QUrl("qrc:/Main.qml"));
        if (engine.rootObjects().isEmpty())
            return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || !QTest::qWaitForWindowExposed(window))
            return false;
        const QString path = dir.filePath("doc.md");
        if (!writeFile(path, markdown))
            return false;
        backend->open(path);
        return QTest::qWaitFor([this] { return !backend->loading() && backend->model()->rowCount() > 0; });
    }

    QQuickItem *item(const QString &name) const { return named(window->contentItem(), name); }
    QObject *root() const { return window; }
};

} // namespace

class NavigationTests : public QObject {
    Q_OBJECT

private slots:
    // --- The table of contents, without a window --------------------------

    void outlineListsHeadingsByDepth() {
        const QList<Outline::Entry> entries = Outline::build(parseMarkdown("## Two\n\ntext\n\n### Three\n\n## Again\n\n##\n"));
        // The highest level present is depth 0, and an empty heading is left out.
        QCOMPARE(entries.size(), 3);
        QCOMPARE(entries[0], (Outline::Entry{"Two", 0, 0, false}));
        QCOMPARE(entries[1], (Outline::Entry{"Three", 1, 2, false}));
        QCOMPARE(entries[2].depth, 0);
        QVERIFY(Outline::build(parseMarkdown("just text\n")).isEmpty());
    }

    void outlineKnowsWhichSectionARowIsIn() {
        const QList<Outline::Entry> entries = Outline::build(parseMarkdown(longDocument));
        QCOMPARE(Outline::entryForRow(entries, 0), 0);
        QCOMPARE(Outline::entryForRow(entries, entries[1].row), 1);
        QCOMPARE(Outline::entryForRow(entries, entries[1].row + 1), 1);
        QCOMPARE(Outline::entryForRow(entries, 1000), int(entries.size()) - 1);
        const QList<Outline::Entry> late = Outline::build(parseMarkdown("intro\n\n# Late\n"));
        QCOMPARE(Outline::entryForRow(late, 0), -1);
    }

    void outlineModelFollowsTheTopRow() {
        OutlineModel model;
        QSignalSpy current(&model, &OutlineModel::currentIndexChanged);
        model.setBlocks(parseMarkdown(longDocument));
        QCOMPARE(model.rowCount(), 4);
        QCOMPARE(model.currentIndex(), 0);
        model.setTopRow(model.rowOf(2) + 1);
        QCOMPARE(model.currentIndex(), 2);
        QVERIFY(current.count() >= 2);
        // A reload with the same headings changes nothing.
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        model.setBlocks(parseMarkdown(longDocument));
        QCOMPARE(reset.count(), 0);
        QCOMPARE(model.rowOf(99), -1);
    }

    // --- Finding and marking text, without a window -----------------------

    void matchesIgnoreCaseAndDontOverlap() {
        const BlockList blocks = parseMarkdown("Apple apple APPLE\n\nno fruit\n\naaaa\n");
        const QList<TextSearch::Match> matches = TextSearch::findMatches(blocks, "apple");
        QCOMPARE(matches.size(), 3);
        QCOMPARE(matches[2], (TextSearch::Match{0, 2}));
        QCOMPARE(TextSearch::findMatches(blocks, "aa").size(), 2);
        QVERIFY(TextSearch::findMatches(blocks, "").isEmpty());
    }

    // --- Which panel is open and has the keys, without a window -----------

    void escapeStepsBackOneLevelAtATime() {
        BlockModel model;
        model.setBlocks(parseMarkdown(longDocument));
        DocumentSearch search(&model);
        ReaderPanels panels(&model, &search);
        QSignalSpy selection(&panels, &ReaderPanels::outlineSelectionRequested);
        QSignalSpy pageFocus(&panels, &ReaderPanels::pageFocusRequested);

        panels.openSearch();
        panels.toggleOutline();
        QVERIFY(panels.outlineShown());
        QVERIFY(panels.outlineKeys());
        QCOMPARE(selection.count(), 1);

        // Over the page: Escape takes the keys away and closes the contents.
        panels.stepBack();
        QVERIFY(!panels.outlineKeys());
        QVERIFY(!panels.outlineOpen());
        QVERIFY(panels.searchOpen());
        panels.stepBack();
        QVERIFY(!panels.searchOpen());
        QCOMPARE(pageFocus.count(), 1);
        panels.stepBack();
        QVERIFY(!panels.outlineOpen());
    }

    void dockedContentsStayOpen() {
        BlockModel model;
        model.setBlocks(parseMarkdown(longDocument));
        DocumentSearch search(&model);
        ReaderPanels panels(&model, &search);
        panels.setOutlineDocked(true);
        panels.toggleOutline();
        panels.leaveOutline();
        QVERIFY(panels.outlineOpen());
        QVERIFY(!panels.outlineKeys());
        panels.stepBack();
        QVERIFY(panels.outlineOpen());

        // Contents over the page close on Escape even without the keys.
        panels.setOutlineDocked(false);
        panels.stepBack();
        QVERIFY(!panels.outlineOpen());
    }

    void searchTakesTheKeysFromTheContents() {
        BlockModel model;
        model.setBlocks(parseMarkdown(longDocument));
        DocumentSearch search(&model);
        ReaderPanels panels(&model, &search);
        QSignalSpy searchFocus(&panels, &ReaderPanels::searchFocusRequested);
        panels.toggleOutline();
        panels.openSearch();
        QVERIFY(!panels.outlineKeys());
        QVERIFY(panels.outlineOpen());
        QCOMPARE(searchFocus.count(), 1);

        search.find("apple");
        QTRY_COMPARE(search.matchCount(), 3);
        panels.closeSearch();
        QCOMPARE(search.matchCount(), 0);
    }

    // Without a document there are no contents to show, whatever is wanted.
    void contentsShowOnlyWithADocument() {
        BlockModel model;
        DocumentSearch search(&model);
        ReaderPanels panels(&model, &search);
        QSignalSpy shown(&panels, &ReaderPanels::outlineShownChanged);
        panels.setOutlineOpen(true);
        QVERIFY(!panels.outlineShown());
        model.setBlocks(parseMarkdown(longDocument));
        QVERIFY(panels.outlineShown());
        QVERIFY(shown.count() >= 2);
    }

    // Only text the reader sees, and where it can be marked, counts: not an
    // image's description, not a query spread over two table cells, and not
    // the source of a diagram shown as a picture.
    void onlyShownTextCounts() {
        const BlockList blocks = parseMarkdown("![a hidden word](pic.png \"hidden title\")\n\n"
                                               "| one | two |\n|---|---|\n| left | right |\n\n"
                                               "```mermaid\ngraph TD; hidden-->x\n```\n");
        QCOMPARE(TextSearch::findMatches(blocks, "hidden").size(), 1);
        QCOMPARE(TextSearch::findMatches(blocks, "hidden", {blocks.last().plainText}).size(), 0);
        QCOMPARE(TextSearch::findMatches(blocks, "left").size(), 1);
        QCOMPARE(TextSearch::findMatches(blocks, "left\tright").size(), 0);
        QCOMPARE(TextSearch::findMatches(blocks, "one\ttwo").size(), 0);
    }

    // A diagram drawn while a search is on takes its matches away.
    void drawingADiagramCountsAgain() {
        BlockModel model;
        model.setBlocks(parseMarkdown("Word.\n\n```mermaid\ngraph TD; Word-->x\n```\n"));
        DocumentSearch search(&model);
        search.find("word");
        QTRY_COMPARE(search.matchCount(), 2);
        model.setDiagram(model.blocks().last().plainText, {QUrl("file:///tmp/diagram.svg"), {}});
        QTRY_COMPARE(search.matchCount(), 1);
    }

    // The parser's plain text is what the reader sees: matching on it finds
    // the same occurrences the marks are drawn on.
    void visibleTextMatchesThePlainText() {
        const BlockList blocks = parseMarkdown("A **bold** `<code>` & [link](https://example.org) 3 < 5.  \nNext line &copy;\n");
        QCOMPARE(blocks.size(), 1);
        QCOMPARE(TextSearch::visibleText(blocks[0].richText), blocks[0].plainText);
    }

    void markingKeepsTheEscaping() {
        const BlockList blocks = parseMarkdown("Keep <b>tags</b> & 3 < 5 &amp; done\n");
        const QString rich = blocks[0].richText;

        const QString lessThan = TextSearch::markMatches(rich, "<");
        // Two in the escaped tags, one in "3 < 5".
        QCOMPARE(lessThan.count("<span class=\"match\">&lt;</span>"), 3);
        QCOMPARE(shownText(lessThan), shownText(rich));

        const QString ampersand = TextSearch::markMatches(rich, "&");
        QCOMPARE(ampersand.count("<span class=\"match\">&amp;</span>"), 2);
        QCOMPARE(shownText(ampersand), shownText(rich));

        // "amp" and "lt" are only spelled in the markup, never seen.
        QCOMPARE(TextSearch::markMatches(rich, "amp"), rich);
        QCOMPARE(TextSearch::markMatches(rich, "lt;"), rich);
        // A query that looks like a tag is text like any other.
        const QString tag = TextSearch::markMatches(rich, "<b>");
        QCOMPARE(tag.count("class=\"match\""), 1);
        QCOMPARE(shownText(tag), shownText(rich));
    }

    void markingNeverTouchesTags() {
        const QString rich = "<a href=\"https://b.example/span\">span</a> and <b>span</b>";
        const QString marked = TextSearch::markMatches(rich, "span");
        QVERIFY(marked.contains("<a href=\"https://b.example/span\">"));
        QCOMPARE(marked.count("class=\"match\""), 2);
        QCOMPARE(shownText(marked), shownText(rich));
    }

    // A match across bold text is marked piece by piece, so every span
    // closes inside the tag it opened in.
    void matchAcrossTagsStaysWellFormed() {
        const QString rich = "fo<b>o b</b>ar";
        const QString marked = TextSearch::markMatches(rich, "oo ba", 0);
        QCOMPARE(marked, QString("f<span class=\"current\">o</span><b><span class=\"current\">o b</span></b>"
                                 "<span class=\"current\">a</span>r"));
    }

    void currentOccurrenceCountsFromTheFirst() {
        const QString marked = TextSearch::markMatches("x x x", "x", 3, 2);
        QCOMPARE(marked, QString("<span class=\"match\">x</span> <span class=\"current\">x</span> "
                                 "<span class=\"match\">x</span>"));
        QCOMPARE(TextSearch::markMatches("line<br>line", "line").count("class=\"match\""), 2);
    }

    // --- The model marks what the view shows ------------------------------

    void modelMarksTextCodeAndTables() {
        BlockModel model;
        model.setBlocks(parseMarkdown("pear & apple\n\n```\n<pear>\n```\n\n| a | b |\n|---|---|\n| pear | pear |\n"));
        QCOMPARE(model.rowCount(), 3);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.setSearch("pear", {2, 1});
        QCOMPARE(changed.count(), 1);

        const QString text = model.data(model.index(0), BlockModel::RichTextRole).toString();
        QCOMPARE(text, QString("<span class=\"match\">pear</span> &amp; apple"));
        // Uncolored code becomes escaped rich text once it has a match.
        const QString code = model.data(model.index(1), BlockModel::HighlightedCodeRole).toString();
        QVERIFY2(code.contains("&lt;<span class=\"match\">pear</span>&gt;"), qPrintable(code));
        QCOMPARE(shownText(code), QString("<pear>"));
        // Occurrences count on through the cells: the second "pear" is current.
        const QVariantList cells = model.data(model.index(2), BlockModel::TableCellsRole).toList();
        QCOMPARE(cells[2].toMap()["text"].toString(), QString("<span class=\"match\">pear</span>"));
        QCOMPARE(cells[3].toMap()["text"].toString(), QString("<span class=\"current\">pear</span>"));

        // Moving the current match tells only its old and new rows.
        changed.clear();
        model.setCurrentMatch({0, 0});
        QCOMPARE(changed.count(), 2);
        model.setSearch({}, {});
        QCOMPARE(model.data(model.index(0), BlockModel::RichTextRole).toString(), QString("pear &amp; apple"));
        QCOMPARE(model.data(model.index(1), BlockModel::HighlightedCodeRole).toString(), QString());
    }

    void searchStepsThroughMatchesAndWraps() {
        BlockModel model;
        model.setBlocks(parseMarkdown(longDocument));
        DocumentSearch search(&model);
        QSignalSpy jumps(&search, &DocumentSearch::jumpRequested);

        // Starting below the first match picks the next one after the row.
        search.find("APPLE", 5);
        QVERIFY(search.searching());
        QTRY_COMPARE(search.matchCount(), 3);
        QVERIFY(!search.searching());
        QCOMPARE(search.currentRow(), 5);
        QCOMPARE(search.currentIndex(), 1);
        QCOMPARE(jumps.count(), 1);

        search.next();
        search.next();
        QCOMPARE(search.currentIndex(), 0);
        search.previous();
        QCOMPARE(search.currentIndex(), 2);
        QCOMPARE(jumps.count(), 4);

        search.find("nothing like it");
        QTRY_VERIFY(!search.searching());
        QCOMPARE(search.matchCount(), 0);
        QCOMPARE(search.currentIndex(), -1);
        search.next();
        QCOMPARE(search.currentIndex(), -1);

        search.find("apple");
        QTRY_COMPARE(search.matchCount(), 3);
        search.clear();
        QCOMPARE(search.query(), QString());
        QCOMPARE(search.matchCount(), 0);
        QCOMPARE(model.data(model.index(2), BlockModel::RichTextRole).toString(),
                 model.blocks()[2].richText);
    }

    // Typing fast starts a search per letter; only the last one counts.
    void aNewerQueryWins() {
        BlockModel model;
        model.setBlocks(parseMarkdown(longDocument));
        DocumentSearch search(&model);
        search.find("a");
        search.find("ap");
        search.find("pears");
        QTRY_VERIFY(!search.searching());
        QTest::qWait(50);
        QCOMPARE(search.query(), QString("pears"));
        QCOMPARE(search.matchCount(), 1);
    }

    void reloadKeepsTheSearch() {
        QTemporaryDir dir;
        const QString path = dir.filePath("doc.md");
        QVERIFY(writeFile(path, longDocument));
        Backend backend(nullptr, {dir.filePath("m"), dir.filePath("no-mmdc"), dir.filePath("i"), {}});
        backend.setParser(parseMarkdown);
        backend.open(path);
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(backend.outline()->rowCount(), 4);

        backend.search()->find("apple");
        QTRY_COMPARE(backend.search()->matchCount(), 3);
        QVERIFY(writeFile(path, QByteArray(longDocument) + "\n## More\n\nAnother apple.\n"));
        backend.reload();
        QTRY_COMPARE(backend.search()->matchCount(), 4);
        QTRY_COMPARE(backend.outline()->rowCount(), 5);
    }

    void openingAnotherDocumentJumpsToItsFirstMatch() {
        QTemporaryDir dir;
        const QString first = dir.filePath("first.md");
        const QString second = dir.filePath("second.md");
        QVERIFY(writeFile(first, longDocument));
        QVERIFY(writeFile(second, "# Other\n\nNothing here.\n\n## Fruit\n\nOne apple.\n"));
        Backend backend(nullptr, {dir.filePath("m"), dir.filePath("no-mmdc"), dir.filePath("i"), {}});
        backend.setParser(parseMarkdown);
        backend.open(first);
        QTRY_VERIFY(!backend.loading());
        DocumentSearch &search = *backend.search();
        search.find("apple");
        QTRY_COMPARE(search.matchCount(), 3);
        search.next();
        search.next();
        QCOMPARE(search.currentIndex(), 2);

        QSignalSpy jumps(&search, &DocumentSearch::jumpRequested);
        backend.open(second);
        QTRY_VERIFY(jumps.count() > 0);
        QCOMPARE(search.matchCount(), 1);
        QCOMPARE(search.currentIndex(), 0);
        QCOMPARE(jumps.last().first().toInt(), search.currentRow());
    }

    void outlineStateIsRemembered() {
        QTemporaryDir dir;
        const Backend::Locations locations{dir.filePath("m"), dir.filePath("no-mmdc"), dir.filePath("i"),
                                           dir.filePath("config/md-quill.conf")};
        {
            Backend backend(nullptr, locations);
            QVERIFY(!backend.outlineOpen());
            backend.setOutlineOpen(true);
        }
        Backend again(nullptr, locations);
        QVERIFY(again.outlineOpen());
        // Without a settings file nothing is read or written.
        Backend forgetful;
        QVERIFY(!forgetful.outlineOpen());
    }

    // --- The real window --------------------------------------------------

    void contentsOpenJumpAndFollowTheReader() {
        Reader reader(this);
        QVERIFY(reader.show(tallDocument()));
        reader.window->resize(1100, 700);
        OutlineModel *outline = reader.backend->outline();
        QCOMPARE(outline->rowCount(), 4);

        QQuickItem *pane = reader.item("outline");
        QQuickItem *blocks = reader.item("blocks");
        QVERIFY(pane && blocks);
        QVERIFY(!pane->isVisible());
        QTest::keyClick(reader.window, Qt::Key_T);
        QTRY_VERIFY(pane->isVisible());
        QVERIFY(reader.backend->outlineOpen());
        // A wide window has room for both: the page moves aside.
        QTRY_COMPARE(blocks->x(), pane->width());

        // The arrows move the pane's selection, Enter jumps there.
        QTest::keyClick(reader.window, Qt::Key_Down);
        QTest::keyClick(reader.window, Qt::Key_Down);
        QTest::keyClick(reader.window, Qt::Key_Return);
        QTRY_COMPARE(outline->currentIndex(), 2);
        QVERIFY(outline->topRow() >= outline->rowOf(2) && outline->topRow() < outline->rowOf(3));

        // The arrows scroll the page again, and the current heading follows.
        QTest::keyClick(reader.window, Qt::Key_G, Qt::ShiftModifier);
        QTRY_COMPARE(outline->currentIndex(), 3);
        QTest::keyClick(reader.window, Qt::Key_G);
        QTRY_COMPARE(outline->currentIndex(), 0);

        // A click on an entry jumps too.
        QQuickItem *entries = reader.item("outlineEntries");
        QVERIFY(entries);
        QQuickItem *entry = nullptr;
        QVERIFY(QMetaObject::invokeMethod(entries, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, entry), Q_ARG(int, 1)));
        QVERIFY(entry);
        QTest::mouseClick(reader.window, Qt::LeftButton, {},
                          entry->mapToScene(QPointF(entry->width() / 2, entry->height() / 2)).toPoint());
        QTRY_COMPARE(outline->currentIndex(), 1);

        QTest::keyClick(reader.window, Qt::Key_T);
        QTRY_VERIFY(!pane->isVisible());
        QTRY_COMPARE(blocks->x(), 0.0);
        QVERIFY2(reader.warnings.isEmpty(), qPrintable(reader.warnings.join('\n')));
    }

    // A jump with the pane open takes the selection along, so Enter goes
    // where the reader is; once the reader picks an entry, it stays put.
    void contentsSelectionFollowsJumpsUntilTheReaderChooses() {
        Reader reader(this);
        QVERIFY(reader.show(tallDocument()));
        reader.window->resize(1100, 700);
        OutlineModel *outline = reader.backend->outline();
        QQuickItem *pane = reader.item("outline");
        QTest::keyClick(reader.window, Qt::Key_T);
        QTRY_VERIFY(pane->isVisible());
        QCOMPARE(pane->property("selectedIndex").toInt(), 0);

        QTest::keyClick(reader.window, Qt::Key_G, Qt::ShiftModifier);
        QTRY_COMPARE(outline->currentIndex(), 3);
        QTRY_COMPARE(pane->property("selectedIndex").toInt(), 3);

        QTest::keyClick(reader.window, Qt::Key_Up);
        QCOMPARE(pane->property("selectedIndex").toInt(), 2);
        QTest::keyClick(reader.window, Qt::Key_G);
        QTRY_COMPARE(outline->currentIndex(), 0);
        QCOMPARE(pane->property("selectedIndex").toInt(), 2);
        QVERIFY2(reader.warnings.isEmpty(), qPrintable(reader.warnings.join('\n')));
    }

    void narrowWindowLaysTheContentsOverThePage() {
        Reader reader(this);
        QVERIFY(reader.show(tallDocument()));
        reader.window->resize(500, 600);
        QTest::keyClick(reader.window, Qt::Key_T);
        QQuickItem *pane = reader.item("outline");
        QTRY_VERIFY(pane->isVisible());
        QCOMPARE(reader.item("blocks")->x(), 0.0);
        QVERIFY(reader.item("outlineScrim")->isVisible());
        // Escape closes it.
        QTest::keyClick(reader.window, Qt::Key_Escape);
        QTRY_VERIFY(!pane->isVisible());
        QVERIFY(!reader.backend->outlineOpen());
        QVERIFY2(reader.warnings.isEmpty(), qPrintable(reader.warnings.join('\n')));
    }

    void contentsWithoutHeadingsSaySo() {
        Reader reader(this);
        QVERIFY(reader.show("Just a paragraph.\n\nAnd another.\n"));
        QTest::keyClick(reader.window, Qt::Key_T);
        QTRY_VERIFY(reader.item("outline")->isVisible());
        QVERIFY(reader.item("outlineEmpty")->isVisible());
        QVERIFY2(reader.warnings.isEmpty(), qPrintable(reader.warnings.join('\n')));
    }

    // At the top of a document, the open search bar sits above the first
    // line instead of covering it, and the page goes back when it closes.
    void searchBarLeavesTheFirstLineVisible() {
        Reader reader(this);
        QVERIFY(reader.show(tallDocument()));
        reader.window->resize(480, 700);
        QQuickItem *blocks = reader.item("blocks");
        QQuickItem *bar = reader.item("searchBar");
        auto firstRowTop = [&] {
            QQuickItem *row = nullptr;
            QMetaObject::invokeMethod(blocks, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(int, 0));
            return row ? row->mapToScene(QPointF(0, 0)).y() : -1.0;
        };
        QTRY_VERIFY(blocks->property("atYBeginning").toBool() && firstRowTop() >= 0);
        const qreal closedTop = firstRowTop();

        QTest::keyClick(reader.window, Qt::Key_Slash);
        QTRY_VERIFY(bar->isVisible());
        const qreal barBottom = bar->mapToScene(QPointF(0, bar->height())).y();
        QTRY_VERIFY2(firstRowTop() >= barBottom, qPrintable(QString("%1 < %2").arg(firstRowTop()).arg(barBottom)));

        QTest::keyClick(reader.window, Qt::Key_Escape);
        QTRY_VERIFY(!bar->isVisible());
        QTRY_COMPARE(firstRowTop(), closedTop);
        QVERIFY2(reader.warnings.isEmpty(), qPrintable(reader.warnings.join('\n')));
    }

    void searchFromTheKeyboard() {
        Reader reader(this);
        QVERIFY(reader.show(tallDocument() + "Ends with a <b>tag</b> & an ampersand.\n"));
        DocumentSearch *search = reader.backend->search();
        QQuickItem *bar = reader.item("searchBar");
        QQuickItem *field = reader.item("searchField");
        QVERIFY(bar && field);
        QVERIFY(!bar->isVisible());

        QTest::keyClick(reader.window, Qt::Key_F, Qt::ControlModifier);
        QTRY_VERIFY(field->hasActiveFocus());
        QVERIFY(bar->isVisible());

        // Single keys type into the field: N and T don't step or toggle.
        typeText(reader.window, "needle gamma");
        QTRY_VERIFY(search->query() == "needle gamma" && !search->searching());
        QCOMPARE(search->matchCount(), 25);
        QCOMPARE(field->property("text").toString(), QString("needle gamma"));
        QVERIFY(!reader.backend->outlineOpen());
        QCOMPARE(search->currentIndex(), 0);
        QVERIFY(reader.item("searchCount")->property("text").toString().contains("25"));

        // Enter and Shift+Enter step through the matches.
        QTest::keyClick(reader.window, Qt::Key_Return);
        QCOMPARE(search->currentIndex(), 1);
        QTest::keyClick(reader.window, Qt::Key_Return, Qt::ShiftModifier);
        QTest::keyClick(reader.window, Qt::Key_Return, Qt::ShiftModifier);
        QCOMPARE(search->currentIndex(), 24);
        // The current match is on screen.
        QQuickItem *blocks = reader.item("blocks");
        QTRY_VERIFY(reader.root()->property("topRow").toInt() <= search->currentRow());
        QQuickItem *row = nullptr;
        QVERIFY(QMetaObject::invokeMethod(blocks, "itemAtIndex", Q_RETURN_ARG(QQuickItem *, row),
                                          Q_ARG(int, search->currentRow())));
        QVERIFY(row);
        QTRY_VERIFY(row->y() >= blocks->property("contentY").toReal()
                    && row->y() + row->height() <= blocks->property("contentY").toReal() + blocks->height());

        // Out of the field, N steps; Escape closes and clears the marks.
        QTest::mouseClick(reader.window, Qt::LeftButton, {}, QPoint(reader.window->width() / 2, reader.window->height() - 40));
        QTRY_VERIFY(!field->hasActiveFocus());
        QTest::keyClick(reader.window, Qt::Key_N);
        QCOMPARE(search->currentIndex(), 0);
        QTest::keyClick(reader.window, Qt::Key_N, Qt::ShiftModifier);
        QCOMPARE(search->currentIndex(), 24);
        QTest::keyClick(reader.window, Qt::Key_Escape);
        QTRY_VERIFY(!bar->isVisible());
        QCOMPARE(search->query(), QString());

        // "<" and "&" are found as text and marked without breaking the markup.
        QTest::keyClick(reader.window, Qt::Key_Slash);
        QTRY_VERIFY(field->hasActiveFocus());
        // Reopened, the field selects the old query, so typing replaces it.
        typeText(reader.window, "<b>");
        QTRY_VERIFY(search->query() == "<b>" && !search->searching());
        QCOMPARE(search->matchCount(), 1);
        const int lastRow = search->currentRow();
        const QString marked =
            reader.backend->model()->data(reader.backend->model()->index(lastRow), BlockModel::RichTextRole).toString();
        QVERIFY2(marked.contains("<span class=\"current\">&lt;b&gt;</span>"), qPrintable(marked));
        // Escape in the field closes the search too.
        QTest::keyClick(reader.window, Qt::Key_Escape);
        QTRY_VERIFY(!bar->isVisible());
        QVERIFY2(reader.warnings.isEmpty(), qPrintable(reader.warnings.join('\n')));
    }
};

QTEST_MAIN(NavigationTests)
#include "navigation_tests.moc"
