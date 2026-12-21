// The whole reader at once: the real parser, the code colors, the Mermaid
// renderer (with a fake mmdc), the images and the file watcher, in the real
// window, with the showcase document that holds every block type.
#include <QColor>
#include <QDir>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QtTest>
#include <algorithm>

#include "backend.h"
#include "codehighlighter.h"
#include "markdownparser.h"
#include "quickitems.h"
#include "textsize.h"
#include "theme.h"
#include "translator.h"

namespace {

using QuickItems::countVisible;
using QuickItems::named;

bool writeAtomically(const QString &path, const QByteArray &contents) {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size() && file.commit();
}

QByteArray readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// Every item below this one whose QML type name starts with the prefix.
QList<QQuickItem *> itemsOfType(QQuickItem *from, const QByteArray &typePrefix) {
    QList<QQuickItem *> found;
    for (auto *child : from->childItems()) {
        if (QByteArray(child->metaObject()->className()).startsWith(typePrefix))
            found << child;
        found << itemsOfType(child, typePrefix);
    }
    return found;
}

int rowOfKind(BlockModel *model, const QString &kind, int from = 0) {
    for (int row = from; row < model->rowCount(); ++row)
        if (model->data(model->index(row), BlockModel::KindRole).toString() == kind)
            return row;
    return -1;
}

} // namespace

class IntegrationTests : public QObject {
    Q_OBJECT

    // The reader's own folders and tools, never the user's.
    Backend::Locations locations(const QTemporaryDir &dir) const {
        return {dir.filePath("cache/mermaid"), QFINDTESTDATA("fake-mmdc"), dir.filePath("cache/images"), {}};
    }

    // The showcase document and its pictures, in a folder the test may change.
    QString copyShowcase(const QTemporaryDir &dir) const {
        const QString data = QFileInfo(QFINDTESTDATA("data/showcase.md")).absolutePath();
        if (!QDir(dir.path()).mkpath("img"))
            return {};
        for (const char *name : {"showcase.md", "img/gradient.png", "img/diagram.svg"})
            if (!QFile::copy(data + "/" + name, dir.filePath(QString::fromUtf8(name))))
                return {};
        return dir.filePath("showcase.md");
    }

private slots:
    // Qt's rich text folds runs of spaces into one unless told otherwise, and
    // inline code must show what was typed.
    void inlineCodeKeepsRunsOfSpaces() {
        QQmlEngine engine;
        QQmlComponent component(&engine, QUrl("qrc:/ReaderStyle.qml"));
        std::unique_ptr<QObject> style(component.create());
        QVERIFY2(style, qPrintable(component.errorString()));
        const BlockList blocks = parseMarkdown("Aligned: `a   b` and text   folded.\n");
        QCOMPARE(blocks.size(), 1);

        QTextDocument document;
        document.setHtml(style->property("richTextStyle").toString() + blocks[0].richText);
        QVERIFY2(document.toPlainText().contains("a   b"), qPrintable(document.toPlainText()));
        QVERIFY2(document.toPlainText().contains("text folded"), qPrintable(document.toPlainText()));
    }

    // A <pre> in rich text gets a margin above and below by default, which
    // would pad colored code blocks more than plain ones.
    void highlightedCodeHasNoMargin() {
        CodeHighlighter highlighter;
        QTextDocument document;
        document.setHtml(highlighter.highlight("int a = 1;\nint b = 2;\n", "cpp"));
        QCOMPARE(document.blockCount(), 2);
        QCOMPARE(document.firstBlock().blockFormat().topMargin(), 0.0);
        QCOMPARE(document.lastBlock().blockFormat().bottomMargin(), 0.0);
        QCOMPARE(document.toPlainText(), QString("int a = 1;\nint b = 2;"));
    }

    void showcaseReadsInTheRealWindow() {
        QTemporaryDir dir;
        const QString path = copyShowcase(dir);
        QVERIFY(!path.isEmpty());

        Translator translator(dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        TextSize textSize(dir.filePath("shell.toml"), dir.filePath("theme-shell.toml"));
        Backend backend(nullptr, locations(dir));
        backend.setParser(parseMarkdown);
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

        backend.open(path);
        QTRY_VERIFY(!backend.loading());
        QCOMPARE(backend.errorText(), QString());
        BlockModel *model = backend.model();
        auto *list = named(window->contentItem(), "blocks");
        QVERIFY(list);
        QTRY_VERIFY(list->isVisible());

        // Code is colored in the background; the C++ block has colors.
        const int code = rowOfKind(model, "code");
        QVERIFY(code >= 0);
        QVERIFY(model->data(model->index(code), BlockModel::HighlightedCodeRole).toString().contains("<span style="));

        // Another theme colors the code again, in the background.
        QVariantMap palette = theme.colors();
        for (auto it = palette.begin(); it != palette.end(); ++it)
            *it = QColor("#123456");
        backend.setPalette(palette);
        QTRY_VERIFY(model->data(model->index(code), BlockModel::HighlightedCodeRole).toString().contains("#123456"));
        backend.setPalette(theme.colors());
        QTRY_VERIFY(!model->data(model->index(code), BlockModel::HighlightedCodeRole).toString().contains("#123456"));

        // Both diagrams come back from the fake mmdc as pictures.
        const int firstDiagram = rowOfKind(model, "mermaid");
        const int secondDiagram = rowOfKind(model, "mermaid", firstDiagram + 1);
        QVERIFY(firstDiagram >= 0 && secondDiagram > firstDiagram);
        for (const int row : {firstDiagram, secondDiagram})
            QTRY_VERIFY(!model->data(model->index(row), BlockModel::DiagramUrlRole).toUrl().isEmpty());

        // Every block type shows, and a diagram shows as its picture.
        window->resize(900, 2400);
        bool diagramShown = false;
        for (const char *type : {"HeadingBlock", "ParagraphBlock", "ListItemBlock", "CodeBlock", "MermaidBlock",
                                 "TableBlock", "ImageBlock", "RuleBlock", "HtmlBlock"}) {
            int seen = 0;
            QMetaObject::invokeMethod(list, "positionViewAtBeginning");
            for (int step = 0; step < 40 && !seen; ++step) {
                QTest::qWait(30);
                seen = countVisible(list, type);
                for (QQuickItem *diagram : itemsOfType(list, "MermaidBlock"))
                    diagramShown = diagramShown || diagram->property("hasDiagram").toBool();
                QMetaObject::invokeMethod(window, "scrollBy", Q_ARG(QVariant, list->height() * 0.9));
            }
            QVERIFY2(seen, type);
        }
        QVERIFY(diagramShown);

        // A change saved the way editors do it reloads the document, and the
        // block at the top of the window stays there.
        window->resize(900, 700);
        QTRY_COMPARE(list->height(), 700.0);
        const int table = rowOfKind(model, "table");
        QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, table), Q_ARG(int, 1 /* ListView.Beginning */));
        QTest::qWait(100);
        auto topRow = [&] {
            int row = -1;
            QMetaObject::invokeMethod(list, "indexAt", Q_RETURN_ARG(int, row), Q_ARG(qreal, list->width() / 2),
                                      Q_ARG(qreal, list->property("contentY").toReal() + 1));
            return row;
        };
        const int top = topRow();
        QVERIFY(top >= 0);
        const QString topText = model->blocks()[top].plainText;
        const qreal contentY = list->property("contentY").toReal();

        QByteArray markdown = readFile(path);
        markdown.replace("Ein Absatz mit **fettem Text**", "Ein geänderter Absatz mit **fettem Text**");
        markdown.append("\nEin neuer Absatz am Ende.\n");
        QVERIFY(writeAtomically(path, markdown));
        QTRY_VERIFY(model->blocks().constLast().plainText.contains("neuer Absatz"));
        QTRY_VERIFY(!backend.loading());
        QTest::qWait(100);
        QCOMPARE(topRow(), top);
        QCOMPARE(model->blocks()[top].plainText, topText);
        QVERIFY(qAbs(list->property("contentY").toReal() - contentY) < 2);

        // A block added above the window: the same block stays at the top.
        markdown.prepend("Ein neuer Absatz am Anfang.\n\n");
        QVERIFY(writeAtomically(path, markdown));
        QTRY_VERIFY(model->blocks().constFirst().plainText.contains("neuer Absatz"));
        QTRY_VERIFY(!backend.loading());
        QTest::qWait(100);
        QCOMPARE(model->blocks()[topRow()].plainText, topText);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    // A diagram wider than the column shrinks to fit while its labels stay
    // readable; one that would get smaller scrolls sideways, also with H
    // and L, as wide code and tables do.
    void wideBlocksFitOrScrollSideways() {
        QTemporaryDir dir;
        const QByteArray wideCode = "```\n" + QByteArray("wide ").repeated(80) + "\n```\n\n";
        const QByteArray wideTable = "|" + QByteArray(" a long column |").repeated(20) + "\n|"
                                     + QByteArray("---|").repeated(20) + "\n|" + QByteArray(" cell |").repeated(20) + "\n\n";
        QVERIFY(writeAtomically(dir.filePath("doc.md"), "```mermaid\nflowchart LR\n  fake:width=800\n```\n\n"
                                                        "```mermaid\nflowchart LR\n  fake:width=3000\n```\n\n"
                                                        + wideCode + wideTable));
        Theme theme(dir.path());
        TextSize textSize(dir.filePath("shell.toml"), dir.filePath("theme-shell.toml"));
        Translator translator(dir.filePath("language"));
        Backend backend(nullptr, locations(dir));
        backend.setParser(parseMarkdown);
        backend.setPalette(theme.colors());

        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("textSize", &textSize);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        window->resize(900, 1000);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        backend.open(dir.filePath("doc.md"));

        auto *list = named(window->contentItem(), "blocks");
        QVERIFY(list);
        QList<QQuickItem *> blocks;
        QTRY_VERIFY((blocks = itemsOfType(list, "MermaidBlock")).size() == 2
                    && blocks[0]->property("hasDiagram").toBool() && blocks[1]->property("hasDiagram").toBool());
        std::sort(blocks.begin(), blocks.end(), [](QQuickItem *a, QQuickItem *b) { return a->y() < b->y(); });
        auto scroller = [](QQuickItem *block) { return itemsOfType(block, "QQuickFlickable").value(0); };

        QQuickItem *fitting = scroller(blocks[0]);
        QVERIFY(fitting);
        QVERIFY2(fitting->property("contentWidth").toReal() <= fitting->width(),
                 qPrintable(QString("%1 > %2").arg(fitting->property("contentWidth").toReal()).arg(fitting->width())));
        QVERIFY(fitting->property("contentWidth").toReal() > 0.6 * 800);
        QVERIFY(!fitting->property("interactive").toBool());

        QQuickItem *wide = scroller(blocks[1]);
        QVERIFY(wide);
        QCOMPARE(wide->property("contentWidth").toReal(), 0.6 * 3000);
        QVERIFY(wide->property("interactive").toBool());
        QQuickItem *code = scroller(itemsOfType(list, "CodeBlock").value(0));
        QQuickItem *table = scroller(itemsOfType(list, "TableBlock").value(0));
        QVERIFY(code && code->property("interactive").toBool());
        QVERIFY(table && table->property("interactive").toBool());

        const QList<QQuickItem *> sideways{wide, code, table};
        for (QQuickItem *item : sideways)
            QCOMPARE(item->property("contentX").toReal(), 0.0);
        QTest::keyClick(window, Qt::Key_L);
        for (QQuickItem *item : sideways)
            QTRY_VERIFY(item->property("contentX").toReal() > 0);
        QTest::keyClick(window, Qt::Key_H);
        for (QQuickItem *item : sideways)
            QTRY_COMPARE(item->property("contentX").toReal(), 0.0);
    }

    // Flipping through themes asked mmdc for every diagram in every theme,
    // one after the other; only the current theme's pictures are drawn now.
    void themeSwitchesDropDiagramsForTheOldTheme() {
        QTemporaryDir dir;
        const QString log = dir.filePath("starts.log");
        qputenv("FAKE_MMDC_LOG", log.toLocal8Bit());
        QByteArray markdown;
        constexpr int diagrams = 6;
        for (int i = 0; i < diagrams; ++i)
            markdown += QString("```mermaid\nflowchart LR\n  fake:slow %1\n```\n\n").arg(i).toUtf8();
        QVERIFY(writeAtomically(dir.filePath("doc.md"), markdown));
        Backend backend(nullptr, locations(dir));
        backend.setParser(parseMarkdown);
        backend.open(dir.filePath("doc.md"));
        BlockModel *model = backend.model();
        auto starts = [&] { return readFile(log).count("start"); };
        QTRY_COMPARE(model->rowCount(), diagrams);
        QTRY_COMPARE(starts(), 2);

        for (const char *background : {"#ffffff", "#000000"})
            backend.setPalette({{"background", QColor(background)}});
        auto shown = [&] {
            for (int row = 0; row < diagrams; ++row)
                if (!model->data(model->index(row), BlockModel::DiagramUrlRole).toString().contains(".svg"))
                    return false;
            return true;
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown(), 10000);
        QTest::qWait(500);
        // At most the two that ran for each old theme, which were stopped;
        // nothing else of theirs started. All of them would be 3 × 6.
        QVERIFY2(starts() <= 2 + 2 + diagrams, qPrintable(QString::number(starts())));
        qunsetenv("FAKE_MMDC_LOG");
    }

    // Each saved edit of a diagram is a new source, and its picture is only
    // kept while the document still has it.
    void editedDiagramsDoNotPileUp() {
        QTemporaryDir dir;
        Backend backend(nullptr, locations(dir));
        backend.setParser(parseMarkdown);
        BlockModel *model = backend.model();
        for (int edit = 0; edit < 3; ++edit) {
            QVERIFY(writeAtomically(dir.filePath("doc.md"),
                                    QString("```mermaid\nflowchart LR\n  A%1 --> B\n```\n").arg(edit).toUtf8()));
            backend.open(dir.filePath("doc.md"));
            QTRY_VERIFY(model->rowCount() == 1
                        && model->data(model->index(0), BlockModel::PlainTextRole).toString().contains(QString("A%1").arg(edit))
                        && !model->data(model->index(0), BlockModel::DiagramUrlRole).toUrl().isEmpty());
        }
        QCOMPARE(model->diagrams().size(), 1);
    }

    // A message shown before a language switch is shown in the new language
    // after it, not left in the old one.
    void diagramErrorsFollowTheLanguage() {
        QTemporaryDir dir;
        QVERIFY(writeAtomically(dir.filePath("doc.md"), "```mermaid\nflowchart LR\n  fake:fail\n```\n"));
        Translator translator(dir.filePath("language"));
        QCoreApplication::installTranslator(&translator);
        Backend backend(nullptr, locations(dir));
        connect(&translator, &Translator::changed, &backend, &Backend::retranslate);
        backend.setParser(parseMarkdown);
        backend.open(dir.filePath("doc.md"));
        BlockModel *model = backend.model();
        auto error = [&] { return model->data(model->index(0), BlockModel::DiagramErrorRole).toString(); };
        QTRY_COMPARE(model->rowCount(), 1);
        QTRY_VERIFY(error().startsWith("The diagram could not be drawn"));

        QSignalSpy changed(model, &QAbstractItemModel::dataChanged);
        QVERIFY(writeAtomically(dir.filePath("language"), "de\n"));
        QTRY_VERIFY(!changed.isEmpty());
        QVERIFY2(error().startsWith("Das Diagramm konnte nicht gezeichnet werden"), qPrintable(error()));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(IntegrationTests)
#include "integration_tests.moc"
