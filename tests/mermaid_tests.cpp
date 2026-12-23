#include "mermaidrenderer.h"

#include "diskcache.h"
#include "processtree.h"

#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

namespace {

constexpr int RENDER_WAIT_MS = 5000;

QVariantMap darkPalette() {
    return {{"background", QColor("#121212")}, {"foreground", QColor("#bebebe")}, {"accent", QColor("#e68e0d")},
            {"selection", QColor("#2a2a2a")},  {"muted", QColor("#333333")},      {"blue", QColor("#7aa2f7")}};
}

// Gone, or a zombie its parent has yet to collect: either way not running.
bool isRunning(qint64 pid) {
    QFile stat(QString("/proc/%1/stat").arg(pid));
    if (!stat.open(QIODevice::ReadOnly))
        return false;
    const QByteArray line = stat.readAll();
    return !line.mid(line.lastIndexOf(')') + 2).startsWith('Z');
}

QVariantMap lightPalette() {
    return {{"background", QColor("#eff1f5")}, {"foreground", QColor("#4c4f69")}, {"accent", QColor("#1e66f5")}};
}

} // namespace

class MermaidTests : public QObject {
    Q_OBJECT

    QTemporaryDir m_folder;
    QString m_log;

    QString cache() const { return m_folder.filePath("cache"); }
    QString fakeMmdc() const { return QFINDTESTDATA("fake-mmdc"); }

    // The pids of the helpers a fake:family mmdc started, once both run.
    QList<qint64> family() const {
        QFile file(m_folder.filePath("family"));
        if (!file.open(QIODevice::ReadOnly))
            return {};
        QList<qint64> pids;
        for (const QByteArray &pid : file.readAll().trimmed().split(' '))
            pids << pid.toLongLong();
        return pids;
    }

    int starts() const {
        QFile file(m_log);
        return file.open(QIODevice::ReadOnly) ? file.readAll().count("start") : 0;
    }

private slots:
    void init() {
        QVERIFY(m_folder.isValid());
        QDir(cache()).removeRecursively();
        m_log = m_folder.filePath("starts.log");
        QFile::remove(m_log);
        qputenv("FAKE_MMDC_LOG", m_log.toLocal8Bit());
        QFile::remove(m_folder.filePath("family"));
        qputenv("FAKE_MMDC_FAMILY", m_folder.filePath("family").toLocal8Bit());
    }

    void configCarriesThePalette() {
        const QJsonObject config = QJsonDocument::fromJson(MermaidRenderer::mermaidConfig(darkPalette())).object();
        QCOMPARE(config.value("theme").toString(), QString("base"));
        // Qt's SVG renderer drops <foreignObject>, which HTML labels become.
        QCOMPARE(config.value("htmlLabels").toBool(true), false);
        QCOMPARE(config.value("flowchart").toObject().value("htmlLabels").toBool(true), false);
        const QJsonObject variables = config.value("themeVariables").toObject();
        QCOMPARE(variables.value("darkMode").toBool(), true);
        QCOMPARE(variables.value("primaryColor").toString(), QString("#2a2a2a"));
        QCOMPARE(variables.value("primaryTextColor").toString(), QString("#bebebe"));
        QCOMPARE(variables.value("primaryBorderColor").toString(), QString("#e68e0d"));
        QCOMPARE(variables.value("pie2").toString(), QString("#7aa2f7"));
        // A color the theme lacks falls back to one it has.
        QCOMPARE(variables.value("pie3").toString(), QString("#e68e0d"));

        const QJsonObject light =
            QJsonDocument::fromJson(MermaidRenderer::mermaidConfig(lightPalette())).object().value("themeVariables").toObject();
        QCOMPARE(light.value("darkMode").toBool(), false);
        QCOMPARE(light.value("textColor").toString(), QString("#4c4f69"));
    }

    void keyFollowsSourcePaletteAndVersion() {
        const QString key = MermaidRenderer::cacheKey("graph TD; A-->B", darkPalette(), "1");
        QCOMPARE(key.size(), 64);
        QCOMPARE(MermaidRenderer::cacheKey("graph TD; A-->B", darkPalette(), "1"), key);
        QVERIFY(MermaidRenderer::cacheKey("graph TD; A-->C", darkPalette(), "1") != key);
        QVERIFY(MermaidRenderer::cacheKey("graph TD; A-->B", lightPalette(), "1") != key);
        QVERIFY(MermaidRenderer::cacheKey("graph TD; A-->B", darkPalette(), "2") != key);
    }

    void errorKeepsOnlyTheMessage() {
        const QByteArray output = "\n\x1b[31mError: Parse error on line 2:\x1b[0m\n...A -->\n------^\n"
                                  "Expecting NODE_STRING, got EOF\n"
                                  "Parser.parseError (https://example.invalid/mermaid.mjs:1721:21)\n"
                                  "    at async renderMermaid (file:///cli/index.js:690:22)\n";
        QCOMPARE(MermaidRenderer::shortenError(output),
                 QString("Error: Parse error on line 2:\n...A -->\n------^\nExpecting NODE_STRING, got EOF"));
        QVERIFY(MermaidRenderer::shortenError(QByteArray(5000, 'x')).size() <= 600);
        QVERIFY(MermaidRenderer::shortenError("").isEmpty());
    }

    void labelLinesBecomeTextQtCanPlace() {
        const QByteArray svg =
            "<svg><g><text y=\"-10.1\" text-anchor=\"middle\" style=\"\">"
            "<tspan class=\"text-outer-tspan row\" x=\"0\" y=\"-0.1em\" dy=\"1.1em\" text-anchor=\"middle\">"
            "<tspan class=\"text-inner-tspan\">Line</tspan><tspan class=\"text-inner-tspan\"> one</tspan></tspan>"
            "<tspan class=\"text-outer-tspan row\" x=\"0\" y=\"1em\" dy=\"1.1em\">"
            "<tspan class=\"text-inner-tspan\">two</tspan></tspan></text>"
            "<text x=\"5\" y=\"6\">plain &amp; kept</text></g></svg>";
        QCOMPARE(MermaidRenderer::adaptForQtSvg(svg),
                 QByteArray("<svg><g>"
                            "<text text-anchor=\"middle\" style=\"\" xml:space=\"preserve\" font-size=\"16\" x=\"0\" y=\"16\">"
                            "<tspan class=\"text-inner-tspan\">Line</tspan><tspan class=\"text-inner-tspan\"> one</tspan></text>"
                            "<text text-anchor=\"middle\" style=\"\" xml:space=\"preserve\" font-size=\"16\" x=\"0\" y=\"33.6\">"
                            "<tspan class=\"text-inner-tspan\">two</tspan></text>"
                            "<text x=\"5\" y=\"6\">plain &amp; kept</text></g></svg>"));
        const QByteArray untouched = "<svg><text x=\"1\" y=\"2\"><tspan dy=\"0\">Bob</tspan></text></svg>";
        QCOMPARE(MermaidRenderer::adaptForQtSvg(untouched), untouched);
    }

    void sequenceActorsTakeTheThemeColors() {
        const QString style = "<style>#m .actor{stroke:#e68e0d;fill:#2a2a2a;}#m text.actor&gt;tspan{fill:#bebebe;}</style>";
        const QString svg = style
                            + "<rect x=\"0\" fill=\"#eaeaea\" stroke=\"#666\" width=\"150\" class=\"actor actor-top\"/>"
                              "<text x=\"75\" y=\"32.5\" dominant-baseline=\"central\" class=\"actor actor-box\"><tspan>A</tspan></text>"
                              "<rect fill=\"#123456\" stroke=\"#654321\" class=\"note\"/>";
        QCOMPARE(MermaidRenderer::adaptForQtSvg(svg.toUtf8()),
                 (style
                  + "<rect x=\"0\" fill=\"#2a2a2a\" stroke=\"#e68e0d\" width=\"150\" class=\"actor actor-top\"/>"
                    "<text x=\"75\" y=\"38.1\" fill=\"#bebebe\" class=\"actor actor-box\"><tspan>A</tspan></text>"
                    "<rect fill=\"#123456\" stroke=\"#654321\" class=\"note\"/>")
                     .toUtf8());
    }

    // A sequence diagram's message sits one line below its y and is centered
    // on it there; Qt only reads y.
    void centeredAndShiftedTextGetsItsBaselineInY() {
        const QString message =
            "<text x=\"174\" y=\"80\" text-anchor=\"middle\" dominant-baseline=\"middle\" "
            "alignment-baseline=\"middle\" class=\"messageText\" dy=\"1em\" style=\"font-size: 20px;\">Open</text>";
        QCOMPARE(MermaidRenderer::placeTextBaselines(message),
                 QString("<text x=\"174\" y=\"107\" text-anchor=\"middle\" class=\"messageText\" "
                         "style=\"font-size: 20px;\">Open</text>"));
        // Without a font size of its own, Mermaid's size from the config.
        QCOMPARE(MermaidRenderer::placeTextBaselines("<text y=\"10\" dy=\"-4px\">a</text>"),
                 QString("<text y=\"6\">a</text>"));
        const QString plain = "<text x=\"1\" y=\"2\" class=\"label\">b</text><tspan dy=\"1em\">c</tspan>";
        QCOMPARE(MermaidRenderer::placeTextBaselines(plain), plain);
    }

    void rendersOnceThenAnswersFromTheCache() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy ready(&renderer, &MermaidRenderer::ready);
        const QString source = "graph TD; A-->B";
        QVERIFY(renderer.request(source, darkPalette()).isEmpty());
        QVERIFY(ready.wait(RENDER_WAIT_MS));
        QCOMPARE(ready.first().at(0).toString(), renderer.key(source, darkPalette()));
        const QString path = ready.first().at(1).toString();
        QVERIFY(path.startsWith(cache() + "/"));
        QFile svg(path);
        QVERIFY(svg.open(QIODevice::ReadOnly));
        // The fake writes the config it was given into the SVG.
        QVERIFY(svg.readAll().contains("#e68e0d"));

        QCOMPARE(renderer.request(source, darkPalette()), path);
        // A new renderer, as after a restart, finds it on disk.
        MermaidRenderer restarted(cache(), fakeMmdc());
        QCOMPARE(restarted.request(source, darkPalette()), path);
        QCOMPARE(starts(), 1);

        // Another palette is another picture.
        QVERIFY(renderer.request(source, lightPalette()).isEmpty());
        QVERIFY(ready.wait(RENDER_WAIT_MS));
        QCOMPARE(starts(), 2);
    }

    void identicalRequestsShareOneProcess() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy ready(&renderer, &MermaidRenderer::ready);
        for (int i = 0; i < 3; ++i)
            QVERIFY(renderer.request("graph TD; fake:slow", darkPalette()).isEmpty());
        QCOMPARE(renderer.runningCount(), 1);
        QVERIFY(ready.wait(RENDER_WAIT_MS));
        QTest::qWait(200);
        QCOMPARE(ready.size(), 1);
        QCOMPARE(starts(), 1);
    }

    void runsAtMostTwoProcesses() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy ready(&renderer, &MermaidRenderer::ready);
        for (int i = 0; i < 5; ++i)
            renderer.request(QString("graph TD; fake:slow %1").arg(i), darkPalette());
        QCOMPARE(renderer.runningCount(), 2);
        QTRY_COMPARE_WITH_TIMEOUT(ready.size(), 5, RENDER_WAIT_MS);
        QCOMPARE(renderer.runningCount(), 0);
        QCOMPARE(starts(), 5);
    }

    void syntaxErrorIsReportedShortAndOnlyOnce() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy failed(&renderer, &MermaidRenderer::failed);
        const QString source = "graph TD; fake:fail";
        QVERIFY(renderer.request(source, darkPalette()).isEmpty());
        QVERIFY(failed.wait(RENDER_WAIT_MS));
        QCOMPARE(failed.first().at(0).toString(), renderer.key(source, darkPalette()));
        const QString message = failed.first().at(1).value<DeferredMessage>()();
        QVERIFY2(message.contains("Parse error on line 2"), qPrintable(message));
        QVERIFY2(!message.contains("renderMermaid"), qPrintable(message));

        // Scrolling back to the diagram must not start Chromium again.
        QVERIFY(renderer.request(source, darkPalette()).isEmpty());
        QVERIFY(failed.wait(RENDER_WAIT_MS));
        QCOMPARE(failed.at(1).at(1).value<DeferredMessage>()(), message);
        QCOMPARE(starts(), 1);
        QVERIFY(QDir(cache()).entryList({"*.svg"}).isEmpty());
    }

    void outputWithoutSvgFails() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy failed(&renderer, &MermaidRenderer::failed);
        renderer.request("graph TD; fake:empty", darkPalette());
        QVERIFY(failed.wait(RENDER_WAIT_MS));
        QVERIFY(failed.first().at(1).value<DeferredMessage>()().contains("no SVG"));
    }

    void missingMmdcSaysHowToInstallIt() {
        MermaidRenderer renderer(cache(), m_folder.filePath("no-such-mmdc"));
        QSignalSpy failed(&renderer, &MermaidRenderer::failed);
        QVERIFY(renderer.request("graph TD; A-->B", darkPalette()).isEmpty());
        // Never from inside request(), so a caller can connect afterwards.
        QCOMPARE(failed.size(), 0);
        QVERIFY(failed.wait(RENDER_WAIT_MS));
        const QString message = failed.first().at(1).value<DeferredMessage>()();
        QVERIFY2(message.contains("mmdc") && message.contains("npm install"), qPrintable(message));
        QCOMPARE(renderer.runningCount(), 0);
    }

    void hangingMmdcIsStopped() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        renderer.setTimeout(300);
        QSignalSpy failed(&renderer, &MermaidRenderer::failed);
        QElapsedTimer clock;
        clock.start();
        renderer.request("graph TD; fake:hang", darkPalette());
        QVERIFY(failed.wait(RENDER_WAIT_MS));
        QVERIFY(clock.elapsed() < 3000);
        QVERIFY2(failed.first().at(1).value<DeferredMessage>()().contains("stopped"), qPrintable(failed.first().at(1).value<DeferredMessage>()()));
        QTRY_COMPARE_WITH_TIMEOUT(renderer.runningCount(), 0, RENDER_WAIT_MS);
        QCOMPARE(failed.size(), 1);
    }

    // A SIGKILL to mmdc left its Chromium running for good, in a session of
    // its own. Gone with the renderer, as when the app quits, must be
    // everything mmdc started.
    void quittingLeavesNoProcessBehind() {
        qint64 mmdc = 0;
        {
            MermaidRenderer renderer(cache(), fakeMmdc());
            renderer.request("graph TD; fake:family", darkPalette());
            QTRY_COMPARE_WITH_TIMEOUT(family().size(), 2, RENDER_WAIT_MS);
            const QList<ProcessTree::Process> children = ProcessTree::descendantsOf(QCoreApplication::applicationPid());
            QVERIFY(!children.isEmpty());
            mmdc = children.first().pid;
            for (const qint64 pid : family())
                QVERIFY(isRunning(pid));
        }
        QVERIFY(!isRunning(mmdc));
        for (const qint64 pid : family())
            QTRY_VERIFY2_WITH_TIMEOUT(!isRunning(pid), qPrintable(QString("pid %1 still runs").arg(pid)), 1000);
    }

    void timeOutStopsEverythingMmdcStarted() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        renderer.setTimeout(300);
        QSignalSpy failed(&renderer, &MermaidRenderer::failed);
        renderer.request("graph TD; fake:family", darkPalette());
        QVERIFY(failed.wait(RENDER_WAIT_MS));
        QTRY_COMPARE_WITH_TIMEOUT(renderer.runningCount(), 0, RENDER_WAIT_MS);
        QCOMPARE(family().size(), 2);
        for (const qint64 pid : family())
            QTRY_VERIFY_WITH_TIMEOUT(!isRunning(pid), 1000);
    }

    // An mmdc that ignores the polite stop is killed after the grace time.
    void stubbornMmdcIsKilled() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy failed(&renderer, &MermaidRenderer::failed);
        renderer.request("graph TD; fake:stubborn", darkPalette());
        QTRY_COMPARE(starts(), 1);
        renderer.cancelAll();
        QCOMPARE(renderer.runningCount(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(renderer.runningCount(), 0, RENDER_WAIT_MS);
        QCOMPARE(failed.size(), 0);
    }

    // Closing the window: the queue is dropped, the running ones stop at
    // once, and nobody hears about any of them.
    void cancelAllDropsTheQueueAndStopsTheRest() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy ready(&renderer, &MermaidRenderer::ready);
        QSignalSpy failed(&renderer, &MermaidRenderer::failed);
        for (int i = 0; i < 6; ++i)
            renderer.request(QString("graph TD; fake:hang %1").arg(i), darkPalette());
        QCOMPARE(renderer.runningCount(), 2);
        QCOMPARE(renderer.waitingCount(), 4);
        QTRY_COMPARE(starts(), 2);
        renderer.cancelAll();
        QCOMPARE(renderer.waitingCount(), 0);
        QTRY_COMPARE_WITH_TIMEOUT(renderer.runningCount(), 0, 1500);
        QTest::qWait(100);
        QCOMPARE(starts(), 2);
        QCOMPARE(ready.size() + failed.size(), 0);
    }

    // A theme switch or another document: the diagrams no longer wanted
    // don't hold up the ones that are.
    void keepOnlyForgetsWhatIsNoLongerWanted() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy ready(&renderer, &MermaidRenderer::ready);
        QStringList keys;
        for (int i = 0; i < 5; ++i) {
            const QString source = QString("graph TD; fake:slow %1").arg(i);
            keys << renderer.key(source, darkPalette());
            renderer.request(source, darkPalette());
        }
        QTRY_COMPARE(starts(), 2);
        renderer.keepOnly({keys[0], keys[4]});
        QCOMPARE(renderer.waitingCount(), 1);
        QTRY_COMPARE_WITH_TIMEOUT(renderer.runningCount() + renderer.waitingCount(), 0, RENDER_WAIT_MS);
        QStringList readyKeys;
        for (const QList<QVariant> &signal : ready)
            readyKeys << signal.at(0).toString();
        QCOMPARE(readyKeys, QStringList({keys[0], keys[4]}));
        QCOMPARE(starts(), 3);
    }

    void prioritizeDrawsADiagramInViewFirst() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy ready(&renderer, &MermaidRenderer::ready);
        QStringList keys;
        for (int i = 0; i < 5; ++i) {
            const QString source = QString("graph TD; fake:slow %1").arg(i);
            keys << renderer.key(source, darkPalette());
            renderer.request(source, darkPalette());
        }
        renderer.prioritize(keys[4]);
        // Two at a time: 0 and 1 first, then 4 with 2, and 3 last.
        QTRY_VERIFY_WITH_TIMEOUT(ready.size() >= 4, RENDER_WAIT_MS);
        QStringList firstFour;
        for (const QList<QVariant> &signal : ready.mid(0, 4))
            firstFour << signal.at(0).toString();
        QVERIFY2(firstFour.contains(keys[4]) && !firstFour.contains(keys[3]), qPrintable(firstFour.join(' ')));
    }

    // A cache hit counts as a use, so the diagrams still read stay longest.
    void cacheHitMarksTheFileAsUsed() {
        MermaidRenderer renderer(cache(), fakeMmdc());
        QSignalSpy ready(&renderer, &MermaidRenderer::ready);
        renderer.request("graph TD; A-->B", darkPalette());
        QVERIFY(ready.wait(RENDER_WAIT_MS));
        const QString path = ready.first().at(1).toString();
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        const QDateTime longAgo = QDateTime::currentDateTimeUtc().addDays(-100);
        QVERIFY(file.setFileTime(longAgo, QFileDevice::FileModificationTime));
        file.close();
        QCOMPARE(renderer.request("graph TD; A-->B", darkPalette()), path);
        QVERIFY(QFileInfo(path).lastModified() > longAgo.addDays(99));
    }

    void cacheDropsOldFilesThenTheLeastRecentlyUsed() {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        const DiskCache::Limits limits{100, std::chrono::hours(24)};
        const QList<DiskCache::Entry> entries{
            {"fresh", 40, now.addSecs(-60)},
            {"stale", 1, now.addDays(-2)},
            {"older", 40, now.addSecs(-3600)},
            {"oldest", 40, now.addSecs(-7200)},
        };
        QCOMPARE(DiskCache::entriesToRemove(entries, limits, now), QList<QString>({"stale", "oldest"}));
        QCOMPARE(DiskCache::entriesToRemove(entries.mid(0, 1), limits, now), QList<QString>());

        QDir().mkpath(cache());
        for (const DiskCache::Entry &entry : entries) {
            QFile file(cache() + "/" + entry.path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            QCOMPARE(file.write(QByteArray(entry.bytes, 'x')), entry.bytes);
            // Written out first, or closing the file would make it new again.
            QVERIFY(file.flush());
            QVERIFY(file.setFileTime(entry.lastUsed, QFileDevice::FileModificationTime));
        }
        QCOMPARE(DiskCache::prune(cache(), limits, now), 2);
        QCOMPARE(QDir(cache()).entryList(QDir::Files, QDir::Name), QStringList({"fresh", "older"}));
    }

    void processTreeFindsChildrenInOtherSessions() {
        const auto process = ProcessTree::parseStat(
            "4242 (a (strange) name) S 17 4242 4242 0 -1 4194560 1 0 0 0 0 0 0 0 20 0 1 0 987654 1 2 3");
        QVERIFY(process);
        QCOMPARE(process->pid, 4242);
        QCOMPARE(process->parentPid, 17);
        QCOMPARE(process->startTime, 987654u);
        QVERIFY(!ProcessTree::parseStat("garbage"));

        const QList<ProcessTree::Process> all{{1, 0, 1}, {10, 1, 5}, {11, 10, 6}, {12, 11, 7}, {20, 1, 8}};
        const QList<ProcessTree::Process> below = ProcessTree::descendantsIn(all, 10);
        QCOMPARE(below.size(), 2);
        QCOMPARE(below.at(0).pid, 11);
        QCOMPARE(below.at(1).pid, 12);
    }

    // mmdc comes from npm, not from an Arch package, so CI can't list it as a
    // check dependency. CMake registers this case as its own test, with
    // MD_LECTERN_REAL_MMDC set, only where it finds mmdc, and says so when it
    // doesn't; once switched on, a missing or broken mmdc fails.
    void realMmdcDrawsTheDiagram() {
        const QString mmdc = qEnvironmentVariable("MD_LECTERN_REAL_MMDC");
        if (mmdc.isEmpty())
            QSKIP("runs as the mermaid_real_mmdc test, which CMake registers where mmdc is installed");
        QVERIFY2(QFileInfo(mmdc).isExecutable(), qPrintable("not an executable: " + mmdc));

        MermaidRenderer renderer(cache(), mmdc);
        QSignalSpy ready(&renderer, &MermaidRenderer::ready);
        QSignalSpy failed(&renderer, &MermaidRenderer::failed);
        renderer.request("flowchart LR\n  A[Start] --> B{Done?}\n", darkPalette());
        QTRY_VERIFY_WITH_TIMEOUT(!ready.isEmpty() || !failed.isEmpty(), 30000);
        QVERIFY2(failed.isEmpty(), qPrintable(failed.isEmpty() ? QString() : failed.first().at(1).value<DeferredMessage>()()));

        QFile file(ready.first().at(1).toString());
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray svg = file.readAll();
        QVERIFY(svg.contains("Start"));
        QVERIFY(svg.contains("#e68e0d"));
        QVERIFY(!svg.contains("<foreignObject"));
        QVERIFY(!svg.contains("text-outer-tspan row"));
        QVERIFY(!QImage(file.fileName()).isNull());

        QSignalSpy broken(&renderer, &MermaidRenderer::failed);
        renderer.request("flowchart LR\n  A[Start] -->\n", darkPalette());
        QVERIFY(broken.wait(30000));
        const QString message = broken.first().at(1).value<DeferredMessage>()();
        QVERIFY2(message.contains("Parse error") && !message.contains("puppeteer"), qPrintable(message));
    }
};

QTEST_MAIN(MermaidTests)
#include "mermaid_tests.moc"
