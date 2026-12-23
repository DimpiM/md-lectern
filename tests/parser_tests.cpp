#include <QElapsedTimer>
#include <QFile>
#include <QTextBlock>
#include <QTextDocument>
#include <QtTest>

#include "block.h"
#include "headinganchors.h"
#include "markdownparser.h"
#include "richtext.h"

namespace {

constexpr qint64 oneMegabyte = 1024 * 1024;
constexpr qint64 parseBudgetMilliseconds = 100;

QString readTestFile(const QString &name) {
    QFile file(QStringLiteral(MD_LECTERN_TEST_DATA "/") + name);
    if (!file.open(QIODevice::ReadOnly))
        qFatal("cannot open test data %s", qPrintable(file.fileName()));
    return QString::fromUtf8(file.readAll());
}

// What a reader sees when the view hands this rich text to Qt: proves that
// escaped document text comes out as the characters the author typed.
QString visibleText(const QString &richText) {
    QTextDocument document;
    document.setHtml(richText);
    return document.toPlainText();
}

QList<BlockType> typesOf(const BlockList &blocks) {
    QList<BlockType> types;
    for (const Block &block : blocks)
        types.append(block.type);
    return types;
}

int countOf(const BlockList &blocks, BlockType type) {
    return int(typesOf(blocks).count(type));
}

const Block &onlyBlock(const BlockList &blocks) {
    if (blocks.size() != 1)
        qFatal("expected exactly one block, got %d", int(blocks.size()));
    return blocks.first();
}

} // namespace

class ParserTests : public QObject {
    Q_OBJECT

private slots:
    void emptyDocumentHasNoBlocks();
    void headingsKeepLevelAndText();
    void inlineFormattingBecomesSafeRichText();
    void softAndHardLineBreaks();
    void entitiesAreDecoded();
    void bulletListsFlattenIntoDepths();
    void orderedListsCountFromTheirStart();
    void taskListsKeepTheirState();
    void firstItemOfEachListIsMarked();
    void looseListItemKeepsItsParagraphs();
    void textAfterNestedListBecomesIndentedParagraph();
    void codeInsideListItemKeepsTheListDepth();
    void quotesBecomeDepths();
    void listInsideQuote();
    void fencedCodeKeepsLanguageAndSource();
    void indentedCodeHasNoLanguage();
    void mermaidFenceBecomesMermaidBlock();
    void tableKeepsCellsAndAlignment();
    void imageAloneReplacesItsParagraph();
    void imageInsideParagraphFollowsIt();
    void imageInsideListItemFollowsTheItem();
    void ruleBecomesRuleBlock();
    void htmlBlockIsKeptAsText();
    void inlineHtmlIsEscaped();
    void textIsEscaped();
    void safeLinksStayLinks_data();
    void safeLinksStayLinks();
    void dangerousLinksBecomeText_data();
    void dangerousLinksBecomeText();
    void linkTargetIsEscapedInTheAttribute();
    void autolinksGetTheirScheme();
    void autolinksLeaveTrailingPunctuationOut_data();
    void autolinksLeaveTrailingPunctuationOut();
    void headingAnchorsFollowGitHub_data();
    void headingAnchorsFollowGitHub();
    void duplicateHeadingAnchorsAreNumbered();
    void codeSpansAreCodeElements();
    void showcaseParsesCompletely();
    void oneMegabyteParsesQuickly();
};

void ParserTests::emptyDocumentHasNoBlocks() {
    QVERIFY(parseMarkdown(QString()).isEmpty());
    QVERIFY(parseMarkdown(QStringLiteral("\n\n   \n")).isEmpty());
}

void ParserTests::headingsKeepLevelAndText() {
    const BlockList blocks = parseMarkdown(QStringLiteral("# One\n\n### Three *em*\n\nSetext\n---\n"));
    QCOMPARE(typesOf(blocks),
             QList<BlockType>({BlockType::Heading, BlockType::Heading, BlockType::Heading}));
    QCOMPARE(blocks[0].headingLevel, 1);
    QCOMPARE(blocks[0].richText, QStringLiteral("One"));
    QCOMPARE(blocks[1].headingLevel, 3);
    QCOMPARE(blocks[1].richText, QStringLiteral("Three <i>em</i>"));
    QCOMPARE(blocks[1].plainText, QStringLiteral("Three em"));
    QCOMPARE(blocks[2].headingLevel, 2);
}

void ParserTests::inlineFormattingBecomesSafeRichText() {
    const Block block = onlyBlock(parseMarkdown(QStringLiteral(
        "**bold** *italic* ***both*** ~~gone~~ `a < b` [link](https://doc.qt.io)")));
    QCOMPARE(block.type, BlockType::Paragraph);
    QCOMPARE(block.richText,
             QStringLiteral("<b>bold</b> <i>italic</i> <i><b>both</b></i> <s>gone</s> "
                            "<code>a &lt; b</code> <a href=\"https://doc.qt.io\">link</a>"));
    QCOMPARE(block.plainText, QStringLiteral("bold italic both gone a < b link"));
}

void ParserTests::softAndHardLineBreaks() {
    const Block block = onlyBlock(parseMarkdown(QStringLiteral("one\ntwo  \nthree")));
    QCOMPARE(block.richText, QStringLiteral("one two<br>three"));
    QCOMPARE(block.plainText, QStringLiteral("one two\nthree"));
}

void ParserTests::entitiesAreDecoded() {
    const Block block = onlyBlock(
        parseMarkdown(QStringLiteral("&amp; &#228; &#xE4; &copy; &lt;b&gt; &unknown; &#0;")));
    QCOMPARE(block.plainText, QStringLiteral("& ä ä © <b> &unknown; �"));
    QCOMPARE(block.richText, QStringLiteral("&amp; ä ä © &lt;b&gt; &amp;unknown; �"));
}

void ParserTests::bulletListsFlattenIntoDepths() {
    const BlockList blocks = parseMarkdown(QStringLiteral("- a\n- b\n  - c\n    - d\n- e\n"));
    QCOMPARE(blocks.size(), 5);
    const QList<int> depths = {1, 1, 2, 3, 1};
    const QStringList texts = {"a", "b", "c", "d", "e"};
    for (int index = 0; index < blocks.size(); ++index) {
        QCOMPARE(blocks[index].type, BlockType::ListItem);
        QCOMPARE(blocks[index].listDepth, depths[index]);
        QCOMPARE(blocks[index].richText, texts[index]);
        QVERIFY(!blocks[index].listOrdered);
        QCOMPARE(blocks[index].taskState, TaskState::None);
    }
}

void ParserTests::orderedListsCountFromTheirStart() {
    const BlockList blocks =
        parseMarkdown(QStringLiteral("1. a\n2. b\n   1. b1\n   2. b2\n3. c\n\ntext\n\n7. x\n8. y\n"));
    QCOMPARE(typesOf(blocks).count(BlockType::ListItem), 7);
    QCOMPARE(blocks[0].listNumber, 1);
    QCOMPARE(blocks[1].listNumber, 2);
    QCOMPARE(blocks[2].listNumber, 1);
    QCOMPARE(blocks[2].listDepth, 2);
    QCOMPARE(blocks[3].listNumber, 2);
    QCOMPARE(blocks[4].listNumber, 3);
    QCOMPARE(blocks[5].type, BlockType::Paragraph);
    QCOMPARE(blocks[5].listDepth, 0);
    QCOMPARE(blocks[6].listNumber, 7);
    QCOMPARE(blocks[7].listNumber, 8);
    QVERIFY(blocks[7].listOrdered);
}

void ParserTests::firstItemOfEachListIsMarked() {
    const BlockList blocks = parseMarkdown(QStringLiteral("- a\n- b\n  - c\n  - d\n\n1. e\n2. f\n"));
    QList<bool> starts;
    for (const Block &block : blocks)
        starts.append(block.listStart);
    QCOMPARE(starts, (QList<bool>{true, false, true, false, true, false}));
}

void ParserTests::taskListsKeepTheirState() {
    const BlockList blocks = parseMarkdown(QStringLiteral("- [x] done\n- [ ] open\n- [X] Done\n- plain\n"));
    QCOMPARE(blocks.size(), 4);
    QCOMPARE(blocks[0].taskState, TaskState::Done);
    QCOMPARE(blocks[0].richText, QStringLiteral("done"));
    QCOMPARE(blocks[1].taskState, TaskState::Open);
    QCOMPARE(blocks[2].taskState, TaskState::Done);
    QCOMPARE(blocks[3].taskState, TaskState::None);
}

void ParserTests::looseListItemKeepsItsParagraphs() {
    const BlockList blocks =
        parseMarkdown(QStringLiteral("- first *para*\n\n  second para\n\n- next\n"));
    QCOMPARE(typesOf(blocks), QList<BlockType>({BlockType::ListItem, BlockType::ListItem}));
    QCOMPARE(blocks[0].richText, QStringLiteral("first <i>para</i><br><br>second para"));
    QCOMPARE(blocks[0].plainText, QStringLiteral("first para\n\nsecond para"));
    QCOMPARE(blocks[1].richText, QStringLiteral("next"));
}

void ParserTests::textAfterNestedListBecomesIndentedParagraph() {
    const BlockList blocks = parseMarkdown(QStringLiteral("- outer\n\n  - inner\n\n  after\n"));
    QCOMPARE(typesOf(blocks),
             QList<BlockType>({BlockType::ListItem, BlockType::ListItem, BlockType::Paragraph}));
    QCOMPARE(blocks[0].richText, QStringLiteral("outer"));
    QCOMPARE(blocks[1].listDepth, 2);
    QCOMPARE(blocks[2].richText, QStringLiteral("after"));
    QCOMPARE(blocks[2].listDepth, 1);
}

void ParserTests::codeInsideListItemKeepsTheListDepth() {
    const BlockList blocks =
        parseMarkdown(QStringLiteral("- item\n\n  ```sh\n  ls\n  ```\n- next\n"));
    QCOMPARE(typesOf(blocks),
             QList<BlockType>({BlockType::ListItem, BlockType::Code, BlockType::ListItem}));
    QCOMPARE(blocks[1].listDepth, 1);
    QCOMPARE(blocks[1].plainText, QStringLiteral("ls"));
}

void ParserTests::quotesBecomeDepths() {
    const BlockList blocks = parseMarkdown(QStringLiteral("> one\n>\n> > two\n\nthree\n"));
    QCOMPARE(typesOf(blocks),
             QList<BlockType>({BlockType::Paragraph, BlockType::Paragraph, BlockType::Paragraph}));
    QCOMPARE(blocks[0].quoteDepth, 1);
    QCOMPARE(blocks[1].quoteDepth, 2);
    QCOMPARE(blocks[1].richText, QStringLiteral("two"));
    QCOMPARE(blocks[2].quoteDepth, 0);
}

void ParserTests::listInsideQuote() {
    const BlockList blocks = parseMarkdown(QStringLiteral("> - a\n> - b\n\n- > quoted item\n"));
    QCOMPARE(blocks.size(), 4);
    QCOMPARE(blocks[0].type, BlockType::ListItem);
    QCOMPARE(blocks[0].quoteDepth, 1);
    QCOMPARE(blocks[0].listDepth, 1);
    QCOMPARE(blocks[1].quoteDepth, 1);
    // A quote inside a list item keeps its own block, so its depth survives.
    QCOMPARE(blocks[2].type, BlockType::ListItem);
    QCOMPARE(blocks[2].richText, QString());
    QCOMPARE(blocks[3].type, BlockType::Paragraph);
    QCOMPARE(blocks[3].quoteDepth, 1);
    QCOMPARE(blocks[3].listDepth, 1);
}

void ParserTests::fencedCodeKeepsLanguageAndSource() {
    const Block block = onlyBlock(parseMarkdown(
        QStringLiteral("```cpp title=x\nint main() {\n    return a < b && c;\n}\n```\n")));
    QCOMPARE(block.type, BlockType::Code);
    QCOMPARE(block.codeLanguage, QStringLiteral("cpp"));
    QCOMPARE(block.plainText, QStringLiteral("int main() {\n    return a < b && c;\n}"));
    QVERIFY(block.richText.isEmpty());
}

void ParserTests::indentedCodeHasNoLanguage() {
    const Block block = onlyBlock(parseMarkdown(QStringLiteral("    plain code\n    second\n")));
    QCOMPARE(block.type, BlockType::Code);
    QVERIFY(block.codeLanguage.isEmpty());
    QCOMPARE(block.plainText, QStringLiteral("plain code\nsecond"));
}

void ParserTests::mermaidFenceBecomesMermaidBlock() {
    const Block block =
        onlyBlock(parseMarkdown(QStringLiteral("```Mermaid\nflowchart LR\n  A --> B\n```\n")));
    QCOMPARE(block.type, BlockType::Mermaid);
    QCOMPARE(block.plainText, QStringLiteral("flowchart LR\n  A --> B"));
}

void ParserTests::tableKeepsCellsAndAlignment() {
    const Block table = onlyBlock(parseMarkdown(QStringLiteral(
        "| A | B | C | D |\n|:--|:-:|--:|---|\n| **x** | <b> | 1 | |\n| `y` | z | 2 | w |\n")));
    QCOMPARE(table.type, BlockType::Table);
    QCOMPARE(table.tableHeader, QStringList({"A", "B", "C", "D"}));
    QCOMPARE(table.tableAlignments,
             QList<ColumnAlignment>({ColumnAlignment::Left, ColumnAlignment::Center,
                                     ColumnAlignment::Right, ColumnAlignment::Default}));
    QCOMPARE(table.tableRows.size(), 2);
    QCOMPARE(table.tableRows[0], QStringList({"<b>x</b>", "&lt;b&gt;", "1", ""}));
    QCOMPARE(table.tableRows[1], QStringList({"<code>y</code>", "z", "2", "w"}));
    QCOMPARE(table.plainText, QStringLiteral("A\tB\tC\tD\nx\t<b>\t1\t\ny\tz\t2\tw"));
}

void ParserTests::imageAloneReplacesItsParagraph() {
    const Block image = onlyBlock(
        parseMarkdown(QStringLiteral("![A *nice* picture](img/a.png \"The title\")\n")));
    QCOMPARE(image.type, BlockType::Image);
    QCOMPARE(image.imageSource, QStringLiteral("img/a.png"));
    QCOMPARE(image.imageAlt, QStringLiteral("A nice picture"));
    QCOMPARE(image.imageTitle, QStringLiteral("The title"));
    QCOMPARE(image.plainText, QStringLiteral("A nice picture"));
}

void ParserTests::imageInsideParagraphFollowsIt() {
    const BlockList blocks =
        parseMarkdown(QStringLiteral("> Before ![one](1.png) middle ![two](2.svg) after.\n"));
    QCOMPARE(typesOf(blocks),
             QList<BlockType>({BlockType::Paragraph, BlockType::Image, BlockType::Image}));
    QCOMPARE(blocks[0].richText, QStringLiteral("Before  middle  after."));
    QCOMPARE(blocks[1].imageSource, QStringLiteral("1.png"));
    QCOMPARE(blocks[1].quoteDepth, 1);
    QCOMPARE(blocks[2].imageSource, QStringLiteral("2.svg"));
}

void ParserTests::imageInsideListItemFollowsTheItem() {
    const BlockList blocks =
        parseMarkdown(QStringLiteral("- see ![pic](p.png)\n  - nested\n- last\n"));
    QCOMPARE(typesOf(blocks), QList<BlockType>({BlockType::ListItem, BlockType::Image,
                                                BlockType::ListItem, BlockType::ListItem}));
    QCOMPARE(blocks[1].listDepth, 1);
    QCOMPARE(blocks[2].listDepth, 2);
}

void ParserTests::ruleBecomesRuleBlock() {
    const BlockList blocks = parseMarkdown(QStringLiteral("a\n\n---\n\n***\n"));
    QCOMPARE(typesOf(blocks),
             QList<BlockType>({BlockType::Paragraph, BlockType::Rule, BlockType::Rule}));
}

void ParserTests::htmlBlockIsKeptAsText() {
    const QString source =
        QStringLiteral("<div class=\"x\">\n  <script>alert(\"no\");</script>\n</div>");
    const Block block = onlyBlock(parseMarkdown(source + QStringLiteral("\n")));
    QCOMPARE(block.type, BlockType::Html);
    QCOMPARE(block.plainText, source);
    QVERIFY(block.richText.isEmpty());
}

void ParserTests::inlineHtmlIsEscaped() {
    const Block block = onlyBlock(parseMarkdown(
        QStringLiteral("Hi <script>alert(1)</script> and <img src=x onerror=alert(1)>!")));
    QCOMPARE(block.type, BlockType::Paragraph);
    QVERIFY(!block.richText.contains(QStringLiteral("<script")));
    QVERIFY(!block.richText.contains(QStringLiteral("<img")));
    QCOMPARE(visibleText(block.richText),
             QStringLiteral("Hi <script>alert(1)</script> and <img src=x onerror=alert(1)>!"));
}

void ParserTests::textIsEscaped() {
    const Block block = onlyBlock(parseMarkdown(QStringLiteral("3 < 5 & 7 > 2, \"quoted\" 'single'")));
    QCOMPARE(block.richText,
             QStringLiteral("3 &lt; 5 &amp; 7 &gt; 2, &quot;quoted&quot; 'single'"));
    QCOMPARE(visibleText(block.richText), block.plainText);
}

void ParserTests::safeLinksStayLinks_data() {
    QTest::addColumn<QString>("target");
    QTest::newRow("https") << QStringLiteral("https://example.org/a?b=c");
    QTest::newRow("http") << QStringLiteral("http://example.org");
    QTest::newRow("mailto") << QStringLiteral("mailto:me@example.org");
    QTest::newRow("relative") << QStringLiteral("other.md");
    QTest::newRow("parent") << QStringLiteral("../docs/other.md#part");
    QTest::newRow("anchor") << QStringLiteral("#tabelle--table");
    QTest::newRow("upper case scheme") << QStringLiteral("HTTPS://example.org");
}

void ParserTests::safeLinksStayLinks() {
    QFETCH(QString, target);
    const Block block = onlyBlock(parseMarkdown(QStringLiteral("[go](%1)").arg(target)));
    QCOMPARE(block.richText, QStringLiteral("<a href=\"%1\">go</a>").arg(target));
}

void ParserTests::dangerousLinksBecomeText_data() {
    QTest::addColumn<QString>("markdown");
    QTest::newRow("javascript") << QStringLiteral("[go](javascript:alert(1))");
    QTest::newRow("upper case javascript") << QStringLiteral("[go](JaVaScRiPt:alert(1))");
    QTest::newRow("entity in scheme") << QStringLiteral("[go](javascript&#58;alert(1))");
    QTest::newRow("tab in scheme") << QStringLiteral("[go](<java\tscript:alert(1)>)");
    QTest::newRow("vbscript") << QStringLiteral("[go](vbscript:msgbox)");
    QTest::newRow("data") << QStringLiteral("[go](data:text/html;base64,PHNjcmlwdD4=)");
    QTest::newRow("file") << QStringLiteral("[go](file:///etc/passwd)");
    QTest::newRow("protocol relative") << QStringLiteral("[go](//evil.example)");
    QTest::newRow("autolink") << QStringLiteral("<javascript:alert(1)>");
    QTest::newRow("reference") << QStringLiteral("[go][x]\n\n[x]: javascript:alert(1)");
}

void ParserTests::dangerousLinksBecomeText() {
    QFETCH(QString, markdown);
    const Block block = onlyBlock(parseMarkdown(markdown));
    QVERIFY2(!block.richText.contains(QStringLiteral("<a")), qPrintable(block.richText));
    QVERIFY(!block.richText.contains(QStringLiteral("href")));
}

void ParserTests::linkTargetIsEscapedInTheAttribute() {
    const Block block =
        onlyBlock(parseMarkdown(QStringLiteral("[x](<https://a.example/\"onmouseover=\"alert(1)>)")));
    QCOMPARE(block.richText,
             QStringLiteral("<a href=\"https://a.example/&quot;onmouseover=&quot;alert(1)\">x</a>"));
    QTextDocument document;
    document.setHtml(block.richText);
    const QTextFragment fragment = document.begin().begin().fragment();
    QCOMPARE(fragment.charFormat().anchorHref(),
             QStringLiteral("https://a.example/\"onmouseover=\"alert(1)"));
}

void ParserTests::autolinksGetTheirScheme() {
    const Block block = onlyBlock(parseMarkdown(
        QStringLiteral("See https://example.org/a, www.example.com and me@example.org.")));
    QVERIFY2(block.richText.contains(
                 QStringLiteral("<a href=\"https://example.org/a\">https://example.org/a</a>")),
             qPrintable(block.richText));
    QVERIFY2(block.richText.contains(
                 QStringLiteral("<a href=\"http://www.example.com\">www.example.com</a>")),
             qPrintable(block.richText));
    QVERIFY2(block.richText.contains(
                 QStringLiteral("<a href=\"mailto:me@example.org\">me@example.org</a>")),
             qPrintable(block.richText));
}

void ParserTests::autolinksLeaveTrailingPunctuationOut_data() {
    QTest::addColumn<QString>("markdown");
    QTest::addColumn<QString>("link");
    QTest::addColumn<QString>("visible");
    QTest::newRow("full stop")
        << QStringLiteral("See https://example.org/markdown.")
        << QStringLiteral("<a href=\"https://example.org/markdown\">https://example.org/markdown</a>.")
        << QStringLiteral("See https://example.org/markdown.");
    QTest::newRow("full stop mid-sentence")
        << QStringLiteral("At https://example.org/markdown. Then more.")
        << QStringLiteral("<a href=\"https://example.org/markdown\">https://example.org/markdown</a>. Then")
        << QStringLiteral("At https://example.org/markdown. Then more.");
    QTest::newRow("several marks")
        << QStringLiteral("Really www.example.com?!")
        << QStringLiteral("<a href=\"http://www.example.com\">www.example.com</a>?!")
        << QStringLiteral("Really www.example.com?!");
    QTest::newRow("ellipsis after a dotted path")
        << QStringLiteral("Read https://example.org/a.b... and on")
        << QStringLiteral("<a href=\"https://example.org/a.b\">https://example.org/a.b</a>... and")
        << QStringLiteral("Read https://example.org/a.b... and on");
    // md4c already leaves out a closing parenthesis it has no opening one for.
    QTest::newRow("unmatched parenthesis")
        << QStringLiteral("(see https://example.org/page)")
        << QStringLiteral("<a href=\"https://example.org/page\">https://example.org/page</a>)")
        << QStringLiteral("(see https://example.org/page)");
    QTest::newRow("mail address")
        << QStringLiteral("Write to me@example.org.")
        << QStringLiteral("<a href=\"mailto:me@example.org\">me@example.org</a>.")
        << QStringLiteral("Write to me@example.org.");
    QTest::newRow("explicit link keeps its target")
        << QStringLiteral("[here](https://example.org/a.)")
        << QStringLiteral("<a href=\"https://example.org/a.\">here</a>")
        << QStringLiteral("here");
}

void ParserTests::autolinksLeaveTrailingPunctuationOut() {
    QFETCH(QString, markdown);
    QFETCH(QString, link);
    QFETCH(QString, visible);
    const Block block = onlyBlock(parseMarkdown(markdown));
    QVERIFY2(block.richText.contains(link), qPrintable(block.richText));
    QCOMPARE(visibleText(block.richText), visible);
    QCOMPARE(block.plainText, visible);
}

void ParserTests::headingAnchorsFollowGitHub_data() {
    QTest::addColumn<QString>("heading");
    QTest::addColumn<QString>("anchor");
    QTest::newRow("simple") << QStringLiteral("Hello World") << QStringLiteral("hello-world");
    QTest::newRow("punctuation") << QStringLiteral("What's new? (v2.0)!")
                                 << QStringLiteral("whats-new-v20");
    QTest::newRow("slash keeps both spaces") << QStringLiteral("Tabelle / Table")
                                             << QStringLiteral("tabelle--table");
    QTest::newRow("umlauts") << QStringLiteral("Überschrift Ärger Straße")
                             << QStringLiteral("überschrift-ärger-straße");
    QTest::newRow("underscore and hyphen") << QStringLiteral("snake_case and-kebab")
                                           << QStringLiteral("snake_case-and-kebab");
    QTest::newRow("inline code") << QStringLiteral("The `parse()` call")
                                 << QStringLiteral("the-parse-call");
    QTest::newRow("emoji") << QStringLiteral("Done ✅ now") << QStringLiteral("done--now");
}

void ParserTests::headingAnchorsFollowGitHub() {
    QFETCH(QString, heading);
    QFETCH(QString, anchor);
    const Block block = onlyBlock(parseMarkdown(QStringLiteral("## ") + heading));
    QCOMPARE(block.anchor, anchor);
}

void ParserTests::duplicateHeadingAnchorsAreNumbered() {
    const BlockList blocks =
        parseMarkdown(QStringLiteral("# Usage\n## Usage\n### Usage\n## Usage 1\n# Other\n"));
    QStringList anchors;
    for (const Block &block : blocks)
        anchors.append(block.anchor);
    QCOMPARE(anchors,
             QStringList({"usage", "usage-1", "usage-2", "usage-1-1", "other"}));

    HeadingAnchors fresh;
    QCOMPARE(fresh.claim(QStringLiteral("Usage")), QStringLiteral("usage"));
}

// The view styles code spans with a style sheet for the <code> element, so a
// span must be exactly that element, and its spaces must reach the view.
void ParserTests::codeSpansAreCodeElements() {
    const Block block = onlyBlock(parseMarkdown(QStringLiteral("`a` and `b   c`")));
    QCOMPARE(block.richText, QStringLiteral("<code>a</code> and <code>b   c</code>"));
}

void ParserTests::showcaseParsesCompletely() {
    const BlockList blocks = parseMarkdown(readTestFile(QStringLiteral("showcase.md")));

    QCOMPARE(countOf(blocks, BlockType::Heading), 15);
    QCOMPARE(countOf(blocks, BlockType::Code), 4);
    QCOMPARE(countOf(blocks, BlockType::Mermaid), 2);
    QCOMPARE(countOf(blocks, BlockType::Table), 1);
    QCOMPARE(countOf(blocks, BlockType::Image), 3);
    QCOMPARE(countOf(blocks, BlockType::Rule), 1);
    QCOMPARE(countOf(blocks, BlockType::Html), 1);
    QCOMPARE(countOf(blocks, BlockType::ListItem), 20);

    const Block &title = blocks.first();
    QCOMPARE(title.type, BlockType::Heading);
    QCOMPARE(title.anchor, QStringLiteral("md-lectern-showcase--schaufenster"));

    QStringList anchors;
    for (const Block &block : blocks) {
        if (block.type == BlockType::Heading)
            anchors.append(block.anchor);
        // Raw HTML from the file must never reach rich text as markup.
        QVERIFY2(!block.richText.contains(QStringLiteral("<script")), qPrintable(block.richText));
        QVERIFY2(!block.richText.contains(QStringLiteral("<div")), qPrintable(block.richText));
    }
    // The document's own "#tabelle--table" link must find its heading.
    QVERIFY(anchors.contains(QStringLiteral("tabelle--table")));

    const auto deepest = std::max_element(blocks.begin(), blocks.end(),
        [](const Block &a, const Block &b) { return a.listDepth < b.listDepth; });
    QCOMPARE(deepest->richText, QStringLiteral("sehr reif"));
    QCOMPARE(deepest->listDepth, 3);

    // The list that claims to start at seven does.
    const auto seven = std::find_if(blocks.begin(), blocks.end(), [](const Block &block) {
        return block.plainText == QStringLiteral("A list that starts at seven");
    });
    QVERIFY(seven != blocks.end());
    QCOMPARE(seven->listNumber, 7);
    QVERIFY(seven->listStart);

    const auto quoted = std::max_element(blocks.begin(), blocks.end(),
        [](const Block &a, const Block &b) { return a.quoteDepth < b.quoteDepth; });
    QCOMPARE(quoted->quoteDepth, 2);
    QCOMPARE(quoted->plainText, QStringLiteral("Ein verschachteltes Zitat. A nested quote."));

    const auto table = std::find_if(blocks.begin(), blocks.end(),
        [](const Block &block) { return block.type == BlockType::Table; });
    QCOMPARE(table->tableHeader, QStringList({"Frucht", "Farbe", "Preis (€)"}));
    QCOMPARE(table->tableRows.size(), 4);
    QCOMPARE(table->tableRows[2][1], QStringLiteral("<b>rot</b>"));

    const auto remote = std::find_if(blocks.begin(), blocks.end(), [](const Block &block) {
        return block.type == BlockType::Image && block.imageSource.startsWith("https://");
    });
    QCOMPARE(remote->imageTitle, QStringLiteral("Remote image"));

    const auto special = std::find_if(blocks.begin(), blocks.end(), [](const Block &block) {
        return block.plainText.startsWith(QStringLiteral("Sonderzeichen"));
    });
    QVERIFY(special->plainText.contains(QStringLiteral("<b>kein fett</b>, 3 < 5 & 7 > 2")));
    QVERIFY(special->plainText.contains(QStringLiteral("Ärger, Öl, Übermut, Straße")));
    QCOMPARE(visibleText(special->richText), special->plainText);

    const auto searchable = std::find_if(blocks.begin(), blocks.end(), [](const Block &block) {
        return block.plainText.contains(QStringLiteral("Zitronenfalter"));
    });
    QVERIFY(searchable != blocks.end());
}

void ParserTests::oneMegabyteParsesQuickly() {
    const QString showcase = readTestFile(QStringLiteral("showcase.md"));
    const QString chunk = showcase + QStringLiteral("\n\n");
    const qint64 chunkBytes = chunk.toUtf8().size();
    QString large;
    for (qint64 bytes = 0; bytes < oneMegabyte; bytes += chunkBytes)
        large += chunk;

    QElapsedTimer timer;
    timer.start();
    const BlockList blocks = parseMarkdown(large);
    const qint64 elapsed = timer.elapsed();

    qInfo("parsed %lld bytes into %lld blocks in %lld ms", qint64(large.toUtf8().size()),
          qint64(blocks.size()), elapsed);
    QVERIFY(blocks.size() > 1000);
    QVERIFY2(elapsed < parseBudgetMilliseconds,
             qPrintable(QStringLiteral("parsing 1 MB took %1 ms").arg(elapsed)));
}

QTEST_MAIN(ParserTests)
#include "parser_tests.moc"
