#include <QElapsedTimer>
#include <QRegularExpression>
#include <QTextDocument>
#include <QtTest>
#include <thread>
#include <vector>

#include "codehighlighter.h"

namespace {

const QString Keyword = "#bb9af7";
const QString String = "#9ece6a";
const QString Type = "#e0af68";
const QString Function = "#7aa2f7";

QVariantMap testPalette() {
    return {
        {"foreground", QColor("#e0e0e0")}, {"background", QColor("#101010")}, {"magenta", QColor(Keyword)},
        {"green", QColor(String)},         {"yellow", QColor(Type)},          {"blue", Function},
        {"cyan", QColor("#7dcfff")},       {"orange", QColor("#ff9e64")},     {"red", QColor("#f7768e")},
        {"accent", QColor("#ffd60a")},
    };
}

QString span(const QString &color) {
    return QString("<span style=\"color:%1\">").arg(color);
}

// What a Text item would show: the rich text read back as plain text.
QString shownText(const QString &html) {
    QTextDocument document;
    document.setHtml(html);
    return document.toPlainText();
}

// The output for one source line, found by its text.
QString lineContaining(const QString &html, const QString &needle) {
    for (const QString &line : html.split('\n'))
        if (line.contains(needle))
            return line;
    return {};
}

QString cppSource(int lineCount) {
    static const QStringList block{
        "#include <vector>",
        "// Sums the values, skipping negative ones.",
        "template <typename T> T sum(const std::vector<T> &values) {",
        "    T total{};",
        "    for (const auto &value : values)",
        "        if (value >= 0 && value < 1000) total += value; /* keep */",
        "    return total * 0x10 + 3.5f;",
        "}",
        "static const char *name = \"sum <&> \\\"quoted\\\"\";",
        "",
    };
    QStringList lines;
    while (lines.size() < lineCount)
        lines << block;
    return lines.mid(0, lineCount).join('\n') + '\n';
}

} // namespace

class HighlighterTests : public QObject {
    Q_OBJECT

private slots:
    void findsLanguagesByNameAliasAndExtension_data() {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("definition");
        QTest::newRow("cpp") << "cpp" << "C++";
        QTest::newRow("c++") << "c++" << "C++";
        QTest::newRow("C++") << "C++" << "C++";
        QTest::newRow("c") << "c" << "C";
        QTest::newRow("py") << "py" << "Python";
        QTest::newRow("python") << "python" << "Python";
        QTest::newRow("sh") << "sh" << "Bash";
        QTest::newRow("bash") << "bash" << "Bash";
        QTest::newRow("shell") << "shell" << "Bash";
        QTest::newRow("zsh") << "zsh" << "Zsh";
        QTest::newRow("js") << "js" << "JavaScript";
        QTest::newRow("ts") << "ts" << "TypeScript";
        QTest::newRow("tsx") << "tsx" << "TypeScript React (TSX)";
        QTest::newRow("json") << "json" << "JSON";
        QTest::newRow("yaml") << "yaml" << "YAML";
        QTest::newRow("yml") << "yml" << "YAML";
        QTest::newRow("rust") << "rust" << "Rust";
        QTest::newRow("rs") << "rs" << "Rust";
        QTest::newRow("go") << "go" << "Go";
        QTest::newRow("golang") << "golang" << "Go";
        QTest::newRow("toml") << "toml" << "TOML";
        QTest::newRow("diff") << "diff" << "Diff";
        QTest::newRow("qml") << "qml" << "QML";
        QTest::newRow("cmake") << "cmake" << "CMake";
        QTest::newRow("Makefile") << "Makefile" << "Makefile";
        QTest::newRow("info string") << "python title=\"x.py\"" << "Python";
        QTest::newRow("pandoc") << "{.rust}" << "Rust";
        QTest::newRow("unknown") << "nosuchlanguage" << "";
        QTest::newRow("empty") << "" << "";
    }
    void findsLanguagesByNameAliasAndExtension() {
        QFETCH(QString, language);
        QFETCH(QString, definition);
        CodeHighlighter highlighter(testPalette());
        QCOMPARE(highlighter.definitionName(language), definition);
    }

    void colorsWithThePalette() {
        CodeHighlighter highlighter(testPalette());
        const QString html = highlighter.highlight("int main() {\n    return \"hi\";\n}\n", "cpp");
        QVERIFY(html.startsWith("<pre"));
        QVERIFY(html.endsWith("</pre>"));
        QVERIFY2(html.contains(span(Type) + "int</span>"), qPrintable(html));
        QVERIFY2(html.contains(span(Keyword) + "return</span>"), qPrintable(html));
        QVERIFY2(html.contains(span(String) + "&quot;hi&quot;</span>"), qPrintable(html));
    }

    void dimsCommentsAndSetsThemItalic() {
        CodeHighlighter highlighter(testPalette());
        const QString html = highlighter.highlight("x = 1  # a note\n", "python");
        // 60 % of #e0e0e0 over #101010: 0.6 * 0xe0 + 0.4 * 0x10 = 0x8d.
        QVERIFY2(html.contains("<span style=\"color:#8d8d8d;font-style:italic\"># a note</span>"), qPrintable(html));
    }

    void carriesMultiLineCommentsOver() {
        CodeHighlighter highlighter(testPalette());
        const QString html = highlighter.highlight("/* opens\nstill inside */ int x;\n", "cpp");
        QVERIFY2(lineContaining(html, "still inside").contains("font-style:italic\">still inside"), qPrintable(html));
    }

    void escapesMarkup_data() {
        QTest::addColumn<QString>("language");
        QTest::newRow("known") << "cpp";
        QTest::newRow("unknown") << "nosuchlanguage";
        QTest::newRow("none") << "";
    }
    void escapesMarkup() {
        QFETCH(QString, language);
        CodeHighlighter highlighter(testPalette());
        const QString source = "if (a < b && c > d) s = \"<img src=x onerror=alert(1)>\"; // &amp; <b>\n\tnext";
        const QString html = highlighter.highlight(source, language);
        QCOMPARE(shownText(html), source);
        QVERIFY(!html.contains("<img"));
        QVERIFY(!html.contains("<b>"));
        QVERIFY(html.contains("&amp;amp;"));
    }

    void leavesUnknownLanguagesUncolored() {
        CodeHighlighter highlighter(testPalette());
        const QString html = highlighter.highlight("return <x>;\n", "nosuchlanguage");
        QCOMPARE(html, QString("<pre style=\"margin:0\">return &lt;x&gt;;</pre>"));
    }

    void keepsEveryLineButTheFinalNewline() {
        CodeHighlighter highlighter(testPalette());
        QCOMPARE(shownText(highlighter.highlight("a\r\n\nb\n", "cpp")), QString("a\n\nb"));
        QCOMPARE(shownText(highlighter.highlight("", "cpp")), QString());
    }

    void escapesButDoesNotColorVeryLongLines() {
        CodeHighlighter highlighter(testPalette());
        const QString longLine = "/* " + QString("int x = 1 < 2; ").repeated(400);
        QVERIFY(longLine.size() > CodeHighlighter::MaxColoredLineLength);
        const QString source = "int before;\n" + longLine + "\nstill inside */ int after;\n";
        const QString html = highlighter.highlight(source, "cpp");
        QCOMPARE(shownText(html), source.chopped(1));
        const QString longOutput = lineContaining(html, "int x = 1");
        QVERIFY(!longOutput.contains("<span"));
        QVERIFY(longOutput.contains("1 &lt; 2"));
        // The long line still opened the comment.
        QVERIFY2(lineContaining(html, "still inside").contains("font-style:italic\">still inside"), qPrintable(html));
        QVERIFY(lineContaining(html, "before").contains(span(Type) + "int</span>"));
    }

    void newPaletteRecolorsCachedCode() {
        CodeHighlighter highlighter(testPalette());
        const QString source = "return 0;\n";
        QVERIFY(highlighter.highlight(source, "cpp").contains(span(Keyword)));

        QVariantMap palette = testPalette();
        palette["magenta"] = QColor("#ff00ff");
        highlighter.setPalette(palette);
        const QString html = highlighter.highlight(source, "cpp");
        QVERIFY2(html.contains(span("#ff00ff") + "return</span>"), qPrintable(html));
        QVERIFY(!html.contains(Keyword));
    }

    void takesColorNamesAndTerminalColors() {
        CodeHighlighter highlighter({{"color5", "#123456"}, {"foreground", "#ffffff"}});
        QVERIFY(highlighter.highlight("return 0;", "cpp").contains(span("#123456") + "return</span>"));
    }

    void cachesBySourceAndLanguage() {
        CodeHighlighter highlighter(testPalette());
        const QString first = highlighter.highlight("x = 1", "py");
        QCOMPARE(highlighter.highlight("x = 1", "python"), first);
        QVERIFY(highlighter.highlight("x = 2", "py") != first);
        QVERIFY(highlighter.highlight("x = 1", "nosuchlanguage") != first);
    }

    void sharedAcrossThreads() {
        CodeHighlighter highlighter(testPalette());
        const QString source = cppSource(200);
        const QStringList languages{"cpp", "rust", "python", "bash"};
        std::vector<QString> results(languages.size());
        std::vector<std::thread> threads;
        for (qsizetype i = 0; i < languages.size(); ++i)
            threads.emplace_back([&, i] { results[i] = highlighter.highlight(source, languages[i]); });
        for (auto &thread : threads)
            thread.join();
        CodeHighlighter alone(testPalette());
        for (qsizetype i = 0; i < languages.size(); ++i)
            QCOMPARE(results[i], alone.highlight(source, languages[i]));
    }

    void highlightsTenThousandLinesQuickly() {
        constexpr qint64 BudgetMs = 200;
        CodeHighlighter highlighter(testPalette());
        QElapsedTimer cold;
        cold.start();
        highlighter.highlight("int x;", "cpp");
        const qint64 coldMs = cold.elapsed();

        const QString source = cppSource(10000);
        QElapsedTimer timer;
        timer.start();
        const QString html = highlighter.highlight(source, "cpp");
        const qint64 elapsedMs = timer.elapsed();

        QElapsedTimer cached;
        cached.start();
        QCOMPARE(highlighter.highlight(source, "cpp"), html);
        const qint64 cachedMs = cached.elapsed();

        qInfo("first C++ definition load: %lld ms, 10000 lines: %lld ms, cached: %lld ms", coldMs, elapsedMs, cachedMs);
        QVERIFY2(elapsedMs < BudgetMs, qPrintable(QString("took %1 ms").arg(elapsedMs)));
        QCOMPARE(html.count('\n'), 9999);
    }
};

QTEST_MAIN(HighlighterTests)
#include "highlighter_tests.moc"
