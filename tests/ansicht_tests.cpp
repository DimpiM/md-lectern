// Tests for the reader view: the block model, the backend, the desktop's
// text size, and the real window with every block type.
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "blockmodel.h"
#include "filepicker.h"
#include "quickitems.h"
#include "textsize.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

using QuickItems::countVisible;
using QuickItems::named;

class FakePicker : public FilePicker {
public:
    using FilePicker::FilePicker;
    void openDocument(const QString &startFolder) override {
        ++calls;
        lastFolder = startFolder;
    }
    int calls = 0;
    QString lastFolder;
};

Block paragraph(const QString &text, int quoteDepth = 0) {
    Block block;
    block.richText = text.toHtmlEscaped();
    block.plainText = text;
    block.quoteDepth = quoteDepth;
    return block;
}

Block heading(const QString &text, int level, const QString &anchor) {
    Block block = paragraph(text);
    block.type = BlockType::Heading;
    block.headingLevel = level;
    block.anchor = anchor;
    return block;
}

Block listItem(const QString &text, int depth, bool ordered, int number, TaskState task = TaskState::None) {
    Block block = paragraph(text);
    block.type = BlockType::ListItem;
    block.listDepth = depth;
    block.listOrdered = ordered;
    block.listNumber = number;
    block.taskState = task;
    return block;
}

Block verbatim(BlockType type, const QString &text, const QString &language = {}) {
    Block block;
    block.type = type;
    block.plainText = text;
    block.codeLanguage = language;
    return block;
}

Block image(const QString &source, const QString &alt, const QString &title = {}) {
    Block block;
    block.type = BlockType::Image;
    block.imageSource = source;
    block.imageAlt = alt;
    block.imageTitle = title;
    return block;
}

Block table() {
    Block block;
    block.type = BlockType::Table;
    block.tableHeader = {"Fruit", "Colour", "Price"};
    block.tableRows = {{"Apple", "green", "0.40"}, {"<b>Cherry</b>", "red", "12.90"}, {"Kiwi"}};
    block.tableAlignments = {ColumnAlignment::Left, ColumnAlignment::Center, ColumnAlignment::Right};
    return block;
}

// One of every block type, the way the parser will hand them over.
BlockList showcase(const QString &imageFolder) {
    Block rule;
    rule.type = BlockType::Rule;
    Block rich = paragraph("");
    rich.richText = "Some <b>bold</b>, <i>italic</i>, <code>inline code</code>, <s>struck</s> and "
                    "<a href=\"#lists\">a jump to the lists</a> and <a href=\"https://example.org\">a link</a>.";
    rich.plainText = "Some bold, italic, inline code, struck and a jump to the lists and a link.";
    return {
        heading("MD Lectern", 1, "md-lectern"),
        rich,
        heading("Lists", 2, "lists"),
        listItem("Apples", 1, false, 0),
        listItem("Williams", 2, false, 0),
        listItem("Boil water", 1, true, 1),
        listItem("Done task", 1, false, 0, TaskState::Done),
        listItem("Open task", 1, false, 0, TaskState::Open),
        paragraph("A quote", 1),
        paragraph("A nested quote", 2),
        heading("Code", 3, "code"),
        verbatim(BlockType::Code, "int main() {\n    return 0; // a very long comment that goes on and on and on "
                                  "and on so the block has to scroll sideways\n}\n",
                 "cpp"),
        verbatim(BlockType::Mermaid, "flowchart LR\n    A --> B\n"),
        table(),
        image(imageFolder + "/gradient.png", "A gradient", "Gradient as PNG"),
        image("img/diagram.svg", "A diagram"),
        image("https://example.org/logo.svg", "Remote logo"),
        rule,
        verbatim(BlockType::Html, "<div><script>alert(1)</script></div>"),
        heading("Level four", 4, "level-four"),
        heading("Level six", 6, "level-six"),
        paragraph(QString("A long paragraph. ").repeated(60)),
        paragraph("السلام عليكم، هذه فقرة باللغة العربية."),
    };
}

} // namespace

class AnsichtTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    // --- BlockModel ---

    // A quote bar ends where its quote does, so each row learns the next one's depth.
    void modelTellsTheNextQuoteDepth() {
        BlockModel model;
        model.setBlocks({paragraph("Outer", 1), paragraph("Inner", 2), paragraph("Outer again", 1)});
        auto nextDepth = [&](int row) { return model.data(model.index(row), BlockModel::NextQuoteDepthRole).toInt(); };
        QCOMPARE(nextDepth(0), 2);
        QCOMPARE(nextDepth(1), 1);
        QCOMPARE(nextDepth(2), 0);
    }

    // A list right after another one is set apart; its nested lists are not.
    void modelTellsWhereANewListBegins() {
        Block apples = listItem("Apples", 1, false, 0);
        apples.listStart = true;
        Block williams = listItem("Williams", 2, false, 0);
        williams.listStart = true;
        Block pears = listItem("Pears", 1, false, 0);
        Block boil = listItem("Boil water", 1, true, 1);
        boil.listStart = true;
        BlockModel model;
        model.setBlocks({apples, williams, pears, boil, paragraph("After")});
        auto nextKind = [&](int row) { return model.data(model.index(row), BlockModel::NextKindRole).toString(); };
        QCOMPARE(nextKind(0), QString("listItem"));
        QCOMPARE(nextKind(1), QString("listItem"));
        QCOMPARE(nextKind(2), QString("newList"));
        QCOMPARE(nextKind(3), QString("paragraph"));
        QCOMPARE(model.data(model.index(3), BlockModel::NextQuoteDepthRole).toInt(), 0);
    }

    void modelExposesEveryField() {
        BlockModel model;
        Block block = listItem("Milk", 2, true, 7, TaskState::Done);
        block.quoteDepth = 1;
        model.setBlocks({block, table(), heading("Title", 2, "title")});
        QCOMPARE(model.rowCount(), 3);
        auto value = [&](int row, int role) { return model.data(model.index(row), role); };
        QCOMPARE(value(0, BlockModel::KindRole).toString(), QString("listItem"));
        QCOMPARE(value(0, BlockModel::ListDepthRole).toInt(), 2);
        QCOMPARE(value(0, BlockModel::ListOrderedRole).toBool(), true);
        QCOMPARE(value(0, BlockModel::ListNumberRole).toInt(), 7);
        QCOMPARE(value(0, BlockModel::TaskStateRole).toString(), QString("done"));
        QCOMPARE(value(0, BlockModel::QuoteDepthRole).toInt(), 1);
        QCOMPARE(value(0, BlockModel::NextKindRole).toString(), QString("table"));
        QCOMPARE(value(0, BlockModel::NextQuoteDepthRole).toInt(), 0);
        QCOMPARE(value(2, BlockModel::NextQuoteDepthRole).toInt(), 0);
        QCOMPARE(value(2, BlockModel::NextKindRole).toString(), QString());
        QCOMPARE(value(2, BlockModel::HeadingLevelRole).toInt(), 2);
        QCOMPARE(value(2, BlockModel::AnchorRole).toString(), QString("title"));

        const QVariantList rows = value(1, BlockModel::TableRowsRole).toList();
        QCOMPARE(rows.size(), 3);
        QCOMPARE(rows[1].toStringList(), QStringList({"<b>Cherry</b>", "red", "12.90"}));
        QCOMPARE(value(1, BlockModel::TableAlignmentsRole).toList(),
                 QVariantList({int(Qt::AlignLeft), int(Qt::AlignHCenter), int(Qt::AlignRight)}));
        // A short row is padded, so its cells stay in their columns.
        const QVariantList cells = value(1, BlockModel::TableCellsRole).toList();
        QCOMPARE(cells.size(), 12);
        QCOMPARE(cells[0].toMap().value("row").toInt(), -1);
        QCOMPARE(cells[11].toMap().value("text").toString(), QString());
        QCOMPARE(cells[11].toMap().value("column").toInt(), 2);

        // Every role has a name the view can bind to.
        const auto names = model.roleNames();
        for (int role = BlockModel::KindRole; role <= BlockModel::TableCellsRole; ++role)
            QVERIFY2(names.contains(role), qPrintable(QString::number(role)));
    }

    void backendDescribesImagesForTheDocument() {
        QTemporaryDir dir;
        QImage picture(40, 20, QImage::Format_RGB32);
        picture.fill(Qt::red);
        QVERIFY(QDir(dir.path()).mkpath("img"));
        QVERIFY(picture.save(dir.filePath("img/a b.png")));
        QBuffer png;
        QVERIFY(png.open(QIODevice::WriteOnly) && picture.save(&png, "PNG"));
        const QString embedded = "data:image/png;base64," + QString::fromLatin1(png.data().toBase64());

        const BlockList blocks{image("img/a b.png", "a"), image("/abs/b.png", "b"), image("https://x.org/c.png", "c"),
                               image(embedded, "d"), image("javascript:alert(1)", "e")};
        const auto images = DocumentLoader::describeImages(blocks, dir.filePath("notes.md"), dir.filePath("cache"));
        const ImageInfo local = images.value("img/a b.png");
        QCOMPARE(local.shownUrl.toLocalFile(), dir.filePath("img/a b.png"));
        QCOMPARE(local.size, QSize(40, 20));
        QCOMPARE(images.value("/abs/b.png").shownUrl.toLocalFile(), QString("/abs/b.png"));
        // A web image shows nothing until it is asked for.
        QCOMPARE(images.value("https://x.org/c.png").location.kind, ImageLocation::Kind::Remote);
        QVERIFY(images.value("https://x.org/c.png").shownUrl.isEmpty());
        QCOMPARE(images.value(embedded).size, QSize(40, 20));
        QCOMPARE(images.value("javascript:alert(1)").location.kind, ImageLocation::Kind::Invalid);
        QVERIFY(images.value("javascript:alert(1)").shownUrl.isEmpty());

        // The model hands them to the view by source.
        BlockModel model;
        model.setBlocks(blocks);
        model.setImages(images);
        auto role = [&](int row, int role) { return model.data(model.index(row), role); };
        QCOMPARE(role(0, BlockModel::ImageUrlRole).toUrl(), local.shownUrl);
        QCOMPARE(role(0, BlockModel::ImageSizeRole).toSize(), QSize(40, 20));
        QVERIFY(role(2, BlockModel::ImageRemoteRole).toBool());
        QCOMPARE(role(2, BlockModel::ImageHostRole).toString(), QString("x.org"));
        QVERIFY(!role(0, BlockModel::ImageRemoteRole).toBool());
    }

    void modelUpdatesOnlyWhatChanged() {
        BlockModel model;
        model.setBlocks({paragraph("a"), paragraph("b"), paragraph("c"), paragraph("d")});
        QSignalSpy reset(&model, &QAbstractItemModel::modelReset);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        QSignalSpy inserted(&model, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&model, &QAbstractItemModel::rowsRemoved);

        // One block edited in the middle: one row changes, plus the row
        // before it, whose next block may now be a different kind.
        model.updateBlocks({paragraph("a"), paragraph("b"), paragraph("C"), paragraph("d")});
        QCOMPARE(reset.size(), 0);
        QCOMPARE(inserted.size(), 0);
        QCOMPARE(removed.size(), 0);
        QCOMPARE(changed.size(), 2);
        QCOMPARE(changed[0][0].toModelIndex().row(), 2);
        QCOMPARE(changed[0][1].toModelIndex().row(), 2);
        QCOMPARE(model.blocks()[2].plainText, QString("C"));

        // A block added: one row inserted where it belongs.
        changed.clear();
        model.updateBlocks({paragraph("a"), paragraph("b"), paragraph("new"), paragraph("C"), paragraph("d")});
        QCOMPARE(inserted.size(), 1);
        QCOMPARE(inserted[0][1].toInt(), 2);
        QCOMPARE(inserted[0][2].toInt(), 2);
        QCOMPARE(model.rowCount(), 5);

        // Two blocks removed from the start.
        model.updateBlocks({paragraph("new"), paragraph("C"), paragraph("d")});
        QCOMPARE(removed.size(), 1);
        QCOMPARE(removed[0][1].toInt(), 0);
        QCOMPARE(removed[0][2].toInt(), 1);
        QCOMPARE(model.rowCount(), 3);

        // Nothing changed: nothing is reported.
        changed.clear();
        model.updateBlocks({paragraph("new"), paragraph("C"), paragraph("d")});
        QCOMPARE(changed.size(), 0);
        QCOMPARE(reset.size(), 0);

        model.updateBlocks({});
        QCOMPARE(model.rowCount(), 0);
        model.updateBlocks({paragraph("x")});
        QCOMPARE(model.rowCount(), 1);
    }

    void modelFindsHeadingsByAnchor() {
        BlockModel model;
        Block notAHeading = paragraph("x");
        notAHeading.anchor = "intro";
        model.setBlocks({notAHeading, heading("Intro", 1, "intro"), heading("Usage", 2, "usage")});
        QCOMPARE(model.rowOfAnchor("intro"), 1);
        QCOMPARE(model.rowOfAnchor("usage"), 2);
        QCOMPARE(model.rowOfAnchor("missing"), -1);
        QCOMPARE(model.rowOfAnchor(""), -1);
    }

    // --- Backend ---

    void backendLoadsInTheBackground() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("notes.md"), "Hello <world> & you"));
        Backend backend;
        QSignalSpy loading(&backend, &Backend::loadingChanged);
        backend.open(dir.filePath("notes.md"));
        QVERIFY(backend.loading());
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(loading.size(), 2);
        QCOMPARE(backend.title(), QString("notes.md"));
        QCOMPARE(backend.filePath(), QFileInfo(dir.filePath("notes.md")).absoluteFilePath());
        QCOMPARE(backend.errorText(), QString());
        QCOMPARE(backend.model()->rowCount(), 1);
        // The placeholder parser escapes the text, so nothing in it is markup.
        QCOMPARE(backend.model()->blocks()[0].richText, QString("Hello &lt;world&gt; &amp; you"));
    }

    void backendOpensFileUrls() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("a b.md"), "x"));
        Backend backend;
        backend.open(QUrl::fromLocalFile(dir.filePath("a b.md")).toString());
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(backend.title(), QString("a b.md"));
        QCOMPARE(backend.model()->rowCount(), 1);
    }

    void backendUsesTheGivenParserAndKeepsThePlaceOnReload() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("doc.md"), "one\ntwo\nthree"));
        Backend backend;
        backend.setParser([](const QString &markdown) {
            BlockList blocks;
            for (const QString &line : markdown.split('\n'))
                blocks << paragraph(line);
            return blocks;
        });
        backend.open(dir.filePath("doc.md"));
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(backend.model()->rowCount(), 3);

        QSignalSpy reset(backend.model(), &QAbstractItemModel::modelReset);
        QSignalSpy changed(backend.model(), &QAbstractItemModel::dataChanged);
        QVERIFY(write(dir.filePath("doc.md"), "one\nTWO\nthree"));
        backend.reload();
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(reset.size(), 0);
        QVERIFY(changed.size() >= 1);
        QCOMPARE(backend.model()->blocks()[1].plainText, QString("TWO"));

        // Opening the open file again is a reload too.
        backend.open(dir.filePath("doc.md"));
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(reset.size(), 0);
    }

    void backendReportsAMissingFile() {
        QTemporaryDir dir;
        Backend backend;
        backend.open(dir.filePath("gone.md"));
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(backend.errorText(), QString("gone.md does not exist."));
        QCOMPARE(backend.model()->rowCount(), 0);

        // Once it exists, a reload clears the error.
        QVERIFY(write(dir.filePath("gone.md"), "back"));
        backend.reload();
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(backend.errorText(), QString());
        QCOMPARE(backend.model()->rowCount(), 1);
    }

    void backendReportsAnUnreadableFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("secret.md"), "x"));
        QFile::setPermissions(dir.filePath("secret.md"), QFileDevice::WriteOwner);
        if (QFile(dir.filePath("secret.md")).open(QIODevice::ReadOnly))
            QSKIP("Running as root: every file is readable.");
        Backend backend;
        backend.open(dir.filePath("secret.md"));
        QTRY_VERIFY(!backend.loading());
        QVERIFY2(backend.errorText().startsWith("secret.md could not be read: "), qPrintable(backend.errorText()));
    }

    void backendDropsAReplacedLoad() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("slow.md"), "slow"));
        QVERIFY(write(dir.filePath("fast.md"), "fast"));
        Backend backend;
        backend.setParser([](const QString &markdown) {
            if (markdown == "slow")
                QThread::msleep(300);
            return Backend::plainTextParser(markdown);
        });
        backend.open(dir.filePath("slow.md"));
        backend.open(dir.filePath("fast.md"));
        QTRY_VERIFY(!backend.loading());
        QTest::qWait(400);
        QCOMPARE(backend.model()->blocks().value(0).plainText, QString("fast"));
        QCOMPARE(backend.title(), QString("fast.md"));
    }

    void backendRoutesLinks() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("sub"));
        QVERIFY(write(dir.filePath("index.md"), "index"));
        QVERIFY(write(dir.filePath("sub/other.md"), "other"));
        QVERIFY(write(dir.filePath("notes.txt"), "text"));
        Backend backend;
        backend.setParser([](const QString &markdown) {
            return BlockList{paragraph(markdown), heading("Usage", 2, "usage"), heading("Größe", 2, "größe")};
        });
        QList<QUrl> opened;
        backend.setUrlOpener([&](const QUrl &url) { opened << url; });
        QSignalSpy jumps(&backend, &Backend::anchorRequested);
        backend.open(dir.filePath("index.md"));
        QTRY_VERIFY(!backend.loading());

        backend.openLink("https://example.org/a");
        backend.openLink("http://example.org/b");
        backend.openLink("mailto:someone@example.org");
        QCOMPARE(opened, QList<QUrl>({QUrl("https://example.org/a"), QUrl("http://example.org/b"),
                                      QUrl("mailto:someone@example.org")}));

        // Schemes the reader doesn't know, and files that aren't Markdown,
        // are never opened.
        backend.openLink("javascript:alert(1)");
        backend.openLink("ftp://example.org/file.md");
        backend.openLink("file:///etc/passwd");
        backend.openLink("notes.txt");
        QCOMPARE(opened.size(), 3);
        QCOMPARE(backend.title(), QString("index.md"));

        // An anchor jumps to its heading; one percent-encoded too.
        backend.openLink("#usage");
        QCOMPARE(jumps.size(), 1);
        QCOMPARE(jumps.last()[0].toInt(), 1);
        backend.openLink("#gr%C3%B6%C3%9Fe");
        QCOMPARE(jumps.last()[0].toInt(), 2);
        backend.openLink("#nowhere");
        QCOMPARE(jumps.size(), 2);

        // A relative Markdown link opens here, and its anchor applies once loaded.
        backend.openLink("sub/other.md#usage");
        QCOMPARE(backend.title(), QString("other.md"));
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(jumps.size(), 3);
        QCOMPARE(backend.model()->blocks()[0].plainText, QString("other"));
        // And a link back up the tree.
        backend.openLink("../index.md");
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(backend.title(), QString("index.md"));
        QCOMPARE(opened.size(), 3);
    }

    void backendReadsImageSizesInTheBackground() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("img"));
        QVERIFY(QImage(30, 20, QImage::Format_RGB32).save(dir.filePath("img/small.png")));
        QVERIFY(write(dir.filePath("doc.md"), "x"));
        Backend backend;
        backend.setParser([](const QString &) {
            return BlockList{image("img/small.png", "small"), image("img/missing.png", "missing"),
                             image("https://example.org/a.png", "remote")};
        });
        backend.open(dir.filePath("doc.md"));
        QTRY_VERIFY(!backend.loading());
        auto size = [&](int row) { return backend.model()->data(backend.model()->index(row), BlockModel::ImageSizeRole).toSize(); };
        QCOMPARE(size(0), QSize(30, 20));
        QVERIFY(!size(1).isValid());
        QVERIFY(!size(2).isValid());

        // A replaced image shows at its new size after a reload.
        QSignalSpy changed(backend.model(), &QAbstractItemModel::dataChanged);
        QVERIFY(QImage(60, 10, QImage::Format_RGB32).save(dir.filePath("img/small.png")));
        backend.reload();
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(size(0), QSize(60, 10));
        QCOMPARE(changed.size(), 1);
    }

    void backendZoomsInSteps() {
        Backend backend;
        QSignalSpy zoom(&backend, &Backend::zoomChanged);
        backend.zoomIn();
        backend.zoomIn();
        QCOMPARE(backend.zoom(), 1.2);
        backend.zoomOut();
        backend.zoomOut();
        QCOMPARE(backend.zoom(), 1.0);
        for (int i = 0; i < 50; ++i)
            backend.zoomIn();
        QCOMPARE(backend.zoom(), Backend::maximumZoom);
        for (int i = 0; i < 50; ++i)
            backend.zoomOut();
        QCOMPARE(backend.zoom(), Backend::minimumZoom);
        backend.resetZoom();
        QCOMPARE(backend.zoom(), 1.0);
        const int changes = int(zoom.size());
        backend.resetZoom();
        QCOMPARE(zoom.size(), changes);
    }

    void backendAsksThePickerAndOpensItsChoice() {
        QTemporaryDir dir;
        QVERIFY(write(dir.filePath("picked.md"), "picked"));
        FakePicker picker;
        Backend backend(&picker);
        backend.pickFile();
        QCOMPARE(picker.calls, 1);
        QCOMPARE(picker.lastFolder, QString());

        emit picker.openSelected(QUrl::fromLocalFile(dir.filePath("picked.md")));
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(backend.title(), QString("picked.md"));

        // With a document open, the picker starts in its folder.
        backend.pickFile();
        QCOMPARE(picker.lastFolder, QFileInfo(dir.path()).absoluteFilePath());

        emit picker.failed("The portal is gone.");
        QCOMPARE(backend.errorText(), QString("The portal is gone."));
    }

    void backendWithoutAPickerSaysSo() {
        Backend backend;
        backend.pickFile();
        QCOMPARE(backend.errorText(), QString("There is no file chooser to open files with."));
    }

    void backendLoadsWebImagesOnlyWhenAsked() {
        QTemporaryDir dir;
        // Port 1 refuses at once, so the failure arrives without a network.
        const QString source = "http://127.0.0.1:1/a.png";
        QVERIFY(write(dir.filePath("doc.md"), "x"));
        Backend backend(nullptr, {dir.filePath("mermaid"), dir.filePath("no-mmdc"), dir.filePath("images"), {}});
        backend.setParser([source](const QString &) { return BlockList{image(source, "remote")}; });
        backend.open(dir.filePath("doc.md"));
        QTRY_VERIFY(!backend.loading());
        BlockModel *model = backend.model();
        auto role = [&](int role) { return model->data(model->index(0), role); };
        QVERIFY(role(BlockModel::ImageRemoteRole).toBool());
        QVERIFY(!role(BlockModel::ImageLoadingRole).toBool());

        backend.requestRemoteImage(source);
        QVERIFY(role(BlockModel::ImageLoadingRole).toBool());
        QTRY_VERIFY(!role(BlockModel::ImageErrorRole).toString().isEmpty());
        QVERIFY(!role(BlockModel::ImageLoadingRole).toBool());
        QVERIFY(role(BlockModel::ImageUrlRole).toUrl().isEmpty());

        // Only web images are ever fetched.
        backend.requestRemoteImage("img/local.png");
        QCOMPARE(model->images().value("img/local.png").loading, false);
    }

    void plainTextParserMakesOneParagraph() {
        QVERIFY(Backend::plainTextParser("  \n").isEmpty());
        const BlockList blocks = Backend::plainTextParser("a\nb");
        QCOMPARE(blocks.size(), 1);
        QCOMPARE(blocks[0].type, BlockType::Paragraph);
        QCOMPARE(blocks[0].richText, QString("a<br>b"));
    }

    // --- TextSize ---

    void textSizeFollowsTheShellConfig() {
        QTemporaryDir dir;
        const QString user = dir.filePath("config/shell.toml"), themed = dir.filePath("theme/shell.toml");
        TextSize defaults(user, themed);
        QCOMPARE(defaults.baseSize(), TextSize::defaultBaseSize);

        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(themed, "[bar]\nbase-size = 99\n\n[font] # type\n# base-size = 30\nbase-size = 13.4\n"));
        QCOMPARE(TextSize::readBaseSize(themed), std::optional<int>(13));

        QVERIFY(QDir(dir.path()).mkpath("config"));
        QVERIFY(write(user, "[font]\nbase-size = 15\n"));
        TextSize size(user, themed);
        QCOMPARE(size.baseSize(), 15);

        // A change to the user's file shows without a restart.
        QVERIFY(write(user, "[font]\nbase-size = 18\n"));
        QTRY_COMPARE(size.baseSize(), 18);
        // Without the user's setting, the theme's holds.
        QVERIFY(QFile::remove(user));
        QTRY_COMPARE(size.baseSize(), 13);
    }

    // --- Reading rhythm ---

    // Lines sit about 1.5 em apart in text and 1.45 em in code, as on GitHub,
    // whatever the font's own line box: QML's proportional line height
    // multiplies that box, not the pixel size.
    void textLinesAreSpacedLikeGitHub() {
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            Item {
                property alias style: style
                property alias oneLine: oneLine
                property alias prose: prose
                property alias code: code
                ReaderStyle { id: style; baseSize: 14 }
                ReaderText { id: oneLine; width: 300; reader: style; richText: "line" }
                ReaderText { id: prose; width: 300; reader: style; richText: "line<br>".repeat(20) + "line" }
                Text {
                    id: code
                    text: "line\n".repeat(20)
                    font.family: style.monoFamily
                    font.pixelSize: style.codeSize
                    lineHeight: style.codeLineHeight
                }
            }
        )",
                          QUrl("qrc:/LineSpacingProbe.qml"));
        std::unique_ptr<QObject> probe(component.create());
        QVERIFY2(probe, qPrintable(component.errorString()));
        auto *style = probe->property("style").value<QObject *>();
        auto *oneLine = probe->property("oneLine").value<QQuickItem *>();
        auto *prose = probe->property("prose").value<QQuickItem *>();
        auto *code = probe->property("code").value<QQuickItem *>();

        const qreal bodySize = style->property("bodySize").toReal();
        const qreal codeSize = style->property("codeSize").toReal();
        const int codeLines = code->property("lineCount").toInt();
        QCOMPARE(codeLines, 20);
        // Rich text counts its lines differently, so measure what 20 more add.
        const qreal prosePitch =
            (prose->property("textHeight").toReal() - oneLine->property("textHeight").toReal()) / 20;
        const qreal codePitch = code->property("contentHeight").toReal() / codeLines;
        QVERIFY2(qAbs(prosePitch - bodySize * 1.5) <= 1, qPrintable(QString("%1 em; %2 / %3 px").arg(prosePitch / bodySize).arg(prose->property("textHeight").toReal()).arg(oneLine->property("textHeight").toReal())));
        QVERIFY2(qAbs(codePitch - codeSize * 1.45) <= 1, qPrintable(QString::number(codePitch / codeSize)));
        QVERIFY(qAbs(style->property("bodyLineHeight").toReal() - prosePitch) <= 1);
    }

    // --- The window ---

    void windowShowsEveryBlockTypeWithoutWarnings() {
        QTemporaryDir dir;
        const QString images = QFileInfo(QFINDTESTDATA("data/img/gradient.png")).absolutePath();
        QVERIFY(QDir(dir.path()).mkpath("img"));
        QVERIFY(QFile::copy(images + "/diagram.svg", dir.filePath("img/diagram.svg")));
        QVERIFY(write(dir.filePath("showcase.md"), "anything"));

        Translator translator(dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        TextSize textSize(dir.filePath("shell.toml"), dir.filePath("theme-shell.toml"));
        FakePicker picker;
        Backend backend(&picker, {dir.filePath("mermaid"), QFINDTESTDATA("fake-mmdc"), dir.filePath("images"), {}});
        backend.setParser([images](const QString &) { return showcase(images); });
        backend.setPalette(theme.colors());

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("textSize", &textSize);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        // Without a document: the welcome notice.
        auto *notice = named(window->contentItem(), "notice");
        QVERIFY(notice);
        QVERIFY(notice->isVisible());
        QCOMPARE(named(window->contentItem(), "noticeTitle")->property("text").toString(), QString("MD Lectern"));

        // Ctrl+O asks the picker.
        QTest::keyClick(window, Qt::Key_O, Qt::ControlModifier);
        QCOMPARE(picker.calls, 1);

        backend.open(dir.filePath("showcase.md"));
        QTRY_VERIFY(!backend.loading());
        auto *list = named(window->contentItem(), "blocks");
        QVERIFY(list);
        QTRY_VERIFY(list->isVisible());
        QVERIFY(!notice->isVisible());
        QCOMPARE(list->property("count").toInt(), int(showcase(images).size()));
        QCOMPARE(window->title(), QString("showcase.md – MD Lectern"));

        // Walk the whole document so every block type is made at least once.
        window->resize(900, 2400);
        QTRY_VERIFY(countVisible(list, "HeadingBlock") >= 1);
        for (const char *type : {"HeadingBlock", "ParagraphBlock", "ListItemBlock", "CodeBlock", "MermaidBlock",
                                 "TableBlock", "ImageBlock", "RuleBlock", "HtmlBlock"}) {
            int seen = 0;
            QMetaObject::invokeMethod(list, "positionViewAtBeginning");
            for (int step = 0; step < 40 && !seen; ++step) {
                seen = countVisible(list, type);
                QTest::keyClick(window, Qt::Key_Space);
                QTest::qWait(30);
            }
            QVERIFY2(seen, type);
        }
        window->resize(900, 700);
        QTRY_COMPARE(list->height(), 700.0);

        // J and K scroll by lines, G and Shift+G jump to the ends.
        QMetaObject::invokeMethod(list, "positionViewAtBeginning");
        const qreal top = list->property("contentY").toReal();
        QTest::keyClick(window, Qt::Key_J);
        QTRY_VERIFY(list->property("contentY").toReal() > top);
        const qreal afterJ = list->property("contentY").toReal();
        QTest::keyClick(window, Qt::Key_Down);
        QTRY_VERIFY(list->property("contentY").toReal() > afterJ);
        const qreal afterDown = list->property("contentY").toReal();
        QTest::keyClick(window, Qt::Key_K);
        QTest::keyClick(window, Qt::Key_Up);
        QTRY_VERIFY(list->property("contentY").toReal() < afterDown);
        QTest::keyClick(window, Qt::Key_G, Qt::ShiftModifier);
        QTRY_VERIFY(list->property("atYEnd").toBool());
        QTest::keyClick(window, Qt::Key_Space, Qt::ShiftModifier);
        QTRY_VERIFY(!list->property("atYEnd").toBool());
        QTest::keyClick(window, Qt::Key_G);
        QTRY_VERIFY(list->property("atYBeginning").toBool());
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(!list->property("atYBeginning").toBool());

        // An anchor link scrolls its heading to the top.
        QTest::keyClick(window, Qt::Key_G);
        QTRY_VERIFY(list->property("atYBeginning").toBool());
        backend.openLink("#level-four");
        QTRY_VERIFY(!list->property("atYBeginning").toBool());

        // Zoom.
        QTest::keyClick(window, Qt::Key_Plus, Qt::ControlModifier);
        QCOMPARE(backend.zoom(), 1.1);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QTest::keyClick(window, Qt::Key_Minus, Qt::ControlModifier);
        QCOMPARE(backend.zoom(), 0.9);
        QTest::keyClick(window, Qt::Key_0, Qt::ControlModifier);
        QCOMPARE(backend.zoom(), 1.0);
        QTRY_VERIFY(named(window->contentItem(), "zoomBadge")->isVisible());

        // R reloads.
        QSignalSpy loading(&backend, &Backend::loadingChanged);
        QTest::keyClick(window, Qt::Key_R);
        QVERIFY(loading.size() >= 1);
        QTRY_VERIFY(!backend.loading());

        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Narrow and wide windows only re-wrap the text.
        for (const int width : {420, 1600, 700})
            window->resize(width, 700);
        QTest::qWait(100);

        // A file that went away: the document stays, and a strip says why.
        QVERIFY(QFile::remove(dir.filePath("showcase.md")));
        QTRY_VERIFY(named(window->contentItem(), "errorStrip")->isVisible());
        QCOMPARE(backend.errorText(), QString("showcase.md was deleted. This is the last version that was read."));
        backend.reload();
        QTRY_VERIFY(!backend.loading());
        QVERIFY(list->isVisible());
        QVERIFY(!notice->isVisible());
        QCOMPARE(backend.errorText(), QString("showcase.md does not exist."));

        // Opening a missing file has nothing to keep: the notice says why.
        backend.open(dir.filePath("missing.md"));
        QTRY_VERIFY(notice->isVisible());
        QCOMPARE(named(window->contentItem(), "noticeTitle")->property("text").toString(),
                 QString("Could not open the file"));
        QCOMPARE(named(window->contentItem(), "noticeText")->property("text").toString(),
                 QString("missing.md does not exist."));

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(AnsichtTests)
#include "ansicht_tests.moc"
