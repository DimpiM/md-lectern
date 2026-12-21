#include "mermaidrenderer.h"

#include "diskcache.h"
#include "processtree.h"

#include <QColor>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoopLocker>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <algorithm>
#include <cerrno>
#include <signal.h>

namespace {

// Each mmdc runs its own Chromium, so a document full of diagrams would
// otherwise start a dozen browsers at once.
constexpr int MAX_RUNNING_PROCESSES = 2;
constexpr int DEFAULT_TIMEOUT_MS = 20000;
// After a polite SIGTERM, which lets puppeteer close its Chromium and delete
// its profile folder, mmdc gets this long before it is killed outright.
constexpr int KILL_GRACE_MS = 2000;
// Every palette and every saved edit of a diagram is a file of its own, about
// 25 KB, so the folder would only ever grow.
const DiskCache::Limits CACHE_LIMITS{50 * 1024 * 1024, std::chrono::hours(30 * 24)};
constexpr int MAX_ERROR_CHARACTERS = 600;
constexpr int MAX_ERROR_LINES = 8;
// Set in the config as Mermaid's font size, so em offsets in its SVG can be
// turned into pixels.
constexpr double FONT_SIZE_PX = 16;
// Part of every cache key: raise it when the config or the command line
// changes what an SVG looks like, so old ones are not reused.
const char RENDER_FORMAT_VERSION[] = "5";
const char INSTALL_COMMAND[] = "PUPPETEER_SKIP_DOWNLOAD=1 npm install -g --prefix ~/.local @mermaid-js/mermaid-cli";

QString colorName(const QVariantMap &palette, const QString &name, const QString &fallback) {
    const QColor color = palette.value(name).value<QColor>();
    if (color.isValid())
        return color.name();
    return fallback.startsWith('#') ? fallback : colorName(palette, fallback, "#888888");
}

// SIGKILL to the process group of mmdc and to everything it started, which
// takes Chromium down even though puppeteer moved it to a session of its own.
void killProcessTree(qint64 groupLeader, const QList<ProcessTree::Process> &descendants) {
    ProcessTree::signalAll(descendants, SIGKILL);
    if (::kill(pid_t(-groupLeader), SIGKILL) != 0 && errno != ESRCH)
        qWarning("MermaidRenderer: cannot kill process group %lld: %s", groupLeader, strerror(errno));
}

} // namespace

struct MermaidRenderer::Job {
    QString key;
    QString source;
    QString configPath;
    QProcess *process = nullptr;
    QTimer *timer = nullptr;
    // Closing the last window would otherwise quit under a running mmdc and
    // leave its Chromium behind; the app stays up until the process is over.
    // A job still waiting for its turn doesn't hold the app.
    std::unique_ptr<QEventLoopLocker> keepAppRunning;
    // What mmdc had started when it was asked to stop, to clean up after it.
    QList<ProcessTree::Process> descendants;
    qint64 pid = 0;
    bool stopping = false;
    bool reported = false;
};

MermaidRenderer::MermaidRenderer(const QString &cacheDirectory, const QString &mmdc, QObject *parent)
    : QObject(parent),
      m_cacheDirectory(!cacheDirectory.isEmpty()
                           ? cacheDirectory
                           : QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/mermaid"),
      m_mmdcOverride(mmdc),
      m_timeoutMs(DEFAULT_TIMEOUT_MS) {
    // mmdc ships without a browser of its own here (the npm install skips the
    // download), so it is pointed at the system's Chromium.
    for (const char *name : {"chromium", "chromium-browser", "google-chrome-stable", "google-chrome"}) {
        m_chromium = QStandardPaths::findExecutable(name);
        if (!m_chromium.isEmpty())
            break;
    }
    DiskCache::pruneInBackground(m_cacheDirectory, CACHE_LIMITS);
}

// Quitting must not leave a Chromium behind, so every running mmdc gets its
// polite stop and a short wait, and what is left is killed.
MermaidRenderer::~MermaidRenderer() {
    QList<std::shared_ptr<Job>> running;
    for (const auto &job : m_jobs) {
        if (!job->process)
            continue;
        // The processes outlive m_jobs by a moment (QObject deletes its
        // children last), so they must not call back into the jobs.
        job->process->disconnect(this);
        stopJob(job.get());
        running.append(job);
    }
    QElapsedTimer waited;
    waited.start();
    for (const auto &job : running) {
        job->process->waitForFinished(int(std::max<qint64>(0, KILL_GRACE_MS - waited.elapsed())));
        killProcessTree(job->pid, job->descendants + ProcessTree::descendantsOf(job->pid));
        job->process->waitForFinished();
    }
}

// Looked up again while it is missing, so installing mmdc while the app runs
// works without a restart.
void MermaidRenderer::resolveMmdc() {
    if (!m_mmdc.isEmpty())
        return;
    if (!m_mmdcOverride.isEmpty()) {
        const QFileInfo info(m_mmdcOverride);
        m_mmdc = info.isFile() && info.isExecutable() ? info.absoluteFilePath() : QString();
    } else {
        m_mmdc = QStandardPaths::findExecutable("mmdc");
        if (m_mmdc.isEmpty())
            m_mmdc = QStandardPaths::findExecutable("mmdc", {QDir::homePath() + "/.local/bin"});
    }
    if (m_mmdc.isEmpty())
        return;
    // Asking `mmdc --version` would start Node for every launch. An npm
    // upgrade rewrites the script mmdc links to, so its path and time stand
    // in for the version.
    const QFileInfo script(QFileInfo(m_mmdc).canonicalFilePath());
    m_mmdcVersion = QString("%1|%2|%3")
                        .arg(RENDER_FORMAT_VERSION, script.filePath())
                        .arg(script.lastModified().toMSecsSinceEpoch());
}

QString MermaidRenderer::key(const QString &source, const QVariantMap &palette) {
    resolveMmdc();
    return cacheKey(source, palette, m_mmdcVersion);
}

DeferredMessage MermaidRenderer::drawingFailed(const QString &reason) {
    return drawingFailed([reason] { return reason; });
}

// The reason is translated when the message is read, so it follows a
// language switch as the rest of the message does.
DeferredMessage MermaidRenderer::drawingFailed(const DeferredMessage &reason) {
    return [reason] { return tr("The diagram could not be drawn: %1").arg(reason()); };
}

QString MermaidRenderer::svgPath(const QString &key) const {
    return m_cacheDirectory + "/" + key + ".svg";
}

QString MermaidRenderer::request(const QString &source, const QVariantMap &palette) {
    const QString diagramKey = key(source, palette);
    const QString path = svgPath(diagramKey);
    if (!m_mmdc.isEmpty() && QFileInfo::exists(path)) {
        DiskCache::markUsed(path);
        return path;
    }

    if (m_mmdc.isEmpty()) {
        reportFailure(diagramKey, [] {
            return tr("Mermaid diagrams need the program mmdc, which is not installed. "
                      "Install it with: %1")
                .arg(INSTALL_COMMAND);
        });
        return {};
    }
    if (m_rejected.contains(diagramKey)) {
        reportFailure(diagramKey, m_rejected.value(diagramKey));
        return {};
    }
    for (const auto &job : m_jobs)
        if (job->key == diagramKey && !job->reported)
            return {};

    DeferredMessage error;
    const QString configPath = writeConfig(palette, &error);
    if (configPath.isEmpty()) {
        reportFailure(diagramKey, drawingFailed(error));
        return {};
    }
    auto job = std::make_shared<Job>();
    job->key = diagramKey;
    job->source = source;
    job->configPath = configPath;
    m_jobs.append(job);
    startNextJobs();
    return {};
}

void MermaidRenderer::prioritize(const QString &key) {
    const auto waiting = std::find_if(m_jobs.begin(), m_jobs.end(), [&key](const std::shared_ptr<Job> &job) {
        return job->key == key && !job->process && !job->reported;
    });
    if (waiting == m_jobs.end())
        return;
    const std::shared_ptr<Job> job = *waiting;
    m_jobs.erase(waiting);
    m_jobs.prepend(job);
}

void MermaidRenderer::keepOnly(const QSet<QString> &keys) {
    m_rejected.removeIf([&keys](const auto &entry) { return !keys.contains(entry.key()); });
    dropJobs([&keys](const Job &job) { return !keys.contains(job.key); });
}

void MermaidRenderer::cancelAll() {
    dropJobs([](const Job &) { return true; });
}

// A waiting job just goes; a running one is stopped and goes once its
// process has ended, without a word to the caller.
void MermaidRenderer::dropJobs(const std::function<bool(const Job &job)> &unwanted) {
    m_jobs.removeIf([&unwanted](const std::shared_ptr<Job> &job) { return !job->process && unwanted(*job); });
    // Copied, because a job that ends at once leaves m_jobs while it is
    // being stopped.
    const QList<std::shared_ptr<Job>> running = m_jobs;
    for (const auto &job : running) {
        if (job->process && unwanted(*job)) {
            job->reported = true;
            stopJob(job.get());
        }
    }
}

int MermaidRenderer::waitingCount() const {
    return int(std::count_if(m_jobs.begin(), m_jobs.end(),
                             [](const std::shared_ptr<Job> &job) { return !job->process && !job->reported; }));
}

int MermaidRenderer::runningCount() const {
    int running = 0;
    for (const auto &job : m_jobs)
        if (job->process)
            ++running;
    return running;
}

// One config file per palette, in a folder that goes away with the renderer.
QString MermaidRenderer::writeConfig(const QVariantMap &palette, DeferredMessage *error) {
    if (!m_configDirectory.isValid()) {
        *error = [reason = m_configDirectory.errorString()] {
            return tr("no temporary folder for the mmdc config: %1").arg(reason);
        };
        return {};
    }
    const QByteArray config = mermaidConfig(palette);
    const QString path = m_configDirectory.filePath(
        QString::fromLatin1(QCryptographicHash::hash(config, QCryptographicHash::Sha256).toHex()) + ".json");
    if (QFileInfo::exists(path))
        return path;
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(config) != config.size() || !file.commit()) {
        *error = [reason = file.errorString()] { return tr("cannot write the mmdc config: %1").arg(reason); };
        return {};
    }
    return path;
}

void MermaidRenderer::startNextJobs() {
    while (runningCount() < MAX_RUNNING_PROCESSES) {
        const auto waiting = std::find_if(m_jobs.begin(), m_jobs.end(), [](const std::shared_ptr<Job> &job) {
            return !job->process && !job->reported;
        });
        if (waiting == m_jobs.end())
            return;
        // A process that fails to start removes its job from inside start(),
        // so this copy keeps the job alive until startJob() returns.
        const std::shared_ptr<Job> job = *waiting;
        startJob(job.get());
    }
}

void MermaidRenderer::startJob(Job *job) {
    QStringList arguments{"--input", "-", "--output", "-", "--outputFormat", "svg", "--backgroundColor",
                          "transparent", "--configFile", job->configPath, "--quiet"};
    if (!m_chromium.isEmpty()) {
        const QString puppeteerConfig = m_configDirectory.filePath("puppeteer.json");
        QSaveFile file(puppeteerConfig);
        file.setDirectWriteFallback(false);
        const QByteArray json = QJsonDocument(QJsonObject{{"executablePath", m_chromium}}).toJson();
        if (file.open(QIODevice::WriteOnly) && file.write(json) == json.size() && file.commit())
            arguments << "--puppeteerConfigFile" << puppeteerConfig;
        else
            qWarning("MermaidRenderer: cannot write %s: %s", qPrintable(puppeteerConfig),
                     qPrintable(file.errorString()));
    }

    job->process = new QProcess(this);
    // A session of its own makes mmdc and the helpers it runs one process
    // group, which a stop signals as a whole.
    job->process->setUnixProcessParameters(QProcess::UnixProcessFlag::CreateNewSession);
    job->keepAppRunning = std::make_unique<QEventLoopLocker>();
    job->timer = new QTimer(this);
    job->timer->setSingleShot(true);
    connect(job->timer, &QTimer::timeout, this, [this, job] { timeOutJob(job); });
    connect(job->process, &QProcess::finished, this,
            [this, job](int exitCode, QProcess::ExitStatus status) {
                finishJob(job, exitCode, status == QProcess::CrashExit);
            });
    connect(job->process, &QProcess::errorOccurred, this, [this, job](QProcess::ProcessError error) {
        // A process that never started sends no finished(); one that did
        // reports its end there.
        if (error != QProcess::FailedToStart)
            return;
        reportFailure(job->key, drawingFailed(job->process->errorString()));
        job->reported = true;
        removeJob(job);
    });
    job->process->start(m_mmdc, arguments);
    if (job->reported)
        return;
    job->pid = job->process->processId();
    job->process->write(job->source.toUtf8());
    job->process->closeWriteChannel();
    job->timer->start(m_timeoutMs);
}

void MermaidRenderer::finishJob(Job *job, int exitCode, bool crashed) {
    // mmdc ended, but what it started may live on: a Chromium whose mmdc
    // died before it could close it.
    if (job->stopping)
        killProcessTree(job->pid, job->descendants);
    if (!job->reported) {
        job->reported = true;
        const QByteArray output = job->process->readAllStandardOutput();
        const QByteArray errors = job->process->readAllStandardError();
        if (crashed || exitCode != 0) {
            const QString reason = shortenError(errors);
            const DeferredMessage message = reason.isEmpty()
                ? drawingFailed(DeferredMessage([] { return tr("mmdc failed without saying why"); }))
                : drawingFailed(reason);
            if (!crashed)
                m_rejected.insert(job->key, message);
            reportFailure(job->key, message);
        } else if (!output.contains("<svg")) {
            reportFailure(job->key, drawingFailed(DeferredMessage([] { return tr("mmdc returned no SVG"); })));
        } else {
            QDir().mkpath(m_cacheDirectory);
            QSaveFile file(svgPath(job->key));
            file.setDirectWriteFallback(false);
            const QByteArray svg = adaptForQtSvg(output);
            if (file.open(QIODevice::WriteOnly) && file.write(svg) == svg.size() && file.commit())
                emit ready(job->key, svgPath(job->key));
            else
                reportFailure(job->key, drawingFailed(file.errorString()));
        }
    }
    removeJob(job);
}

void MermaidRenderer::timeOutJob(Job *job) {
    reportFailure(job->key, [seconds = m_timeoutMs / 1000] {
        return tr("The diagram took longer than %Ln seconds and was stopped.", "", seconds);
    });
    job->reported = true;
    stopJob(job);
}

// SIGTERM to the whole group: puppeteer then closes its Chromium itself.
// SIGKILL would leave that Chromium running for good, so it only follows
// when mmdc hasn't ended after the grace time, and then hits everything mmdc
// started as well.
void MermaidRenderer::stopJob(Job *job) {
    if (job->stopping || job->pid <= 0)
        return;
    job->stopping = true;
    job->timer->stop();
    job->descendants = ProcessTree::descendantsOf(job->pid);
    if (::kill(pid_t(-job->pid), SIGTERM) != 0 && errno != ESRCH)
        qWarning("MermaidRenderer: cannot stop process group %lld: %s", job->pid, strerror(errno));
    QTimer::singleShot(KILL_GRACE_MS, job->process, [pid = job->pid, descendants = job->descendants] {
        killProcessTree(pid, descendants + ProcessTree::descendantsOf(pid));
    });
}

// Always queued, so a caller gets the answer after request() returns, the
// same as for a diagram that had to be rendered.
void MermaidRenderer::reportFailure(const QString &key, const DeferredMessage &message) {
    QMetaObject::invokeMethod(this, [this, key, message] { emit failed(key, message); }, Qt::QueuedConnection);
}

void MermaidRenderer::removeJob(Job *job) {
    job->process->disconnect(this);
    job->timer->stop();
    job->timer->deleteLater();
    job->process->deleteLater();
    // The job's locker lets go here; erasing it last keeps job valid above.
    m_jobs.removeIf([job](const std::shared_ptr<Job> &candidate) { return candidate.get() == job; });
    startNextJobs();
}

QByteArray MermaidRenderer::mermaidConfig(const QVariantMap &palette) {
    const QColor background = palette.value("background").value<QColor>();
    const bool dark = !background.isValid() || background.lightnessF() < 0.5;
    const QString foreground = colorName(palette, "foreground", dark ? "#e6e6e9" : "#1e1e1e");
    const QString surface = colorName(palette, "selection", "muted");
    const QString accent = colorName(palette, "accent", "#FFD60A");
    const QJsonObject variables{
        {"darkMode", dark},
        {"background", colorName(palette, "background", dark ? "#0e0e10" : "#ffffff")},
        {"fontFamily", "sans-serif"},
        {"fontSize", QString("%1px").arg(FONT_SIZE_PX)},
        {"primaryColor", surface},
        {"primaryTextColor", foreground},
        {"primaryBorderColor", accent},
        {"secondaryColor", colorName(palette, "muted", "selection")},
        {"secondaryTextColor", foreground},
        {"secondaryBorderColor", foreground},
        {"tertiaryColor", colorName(palette, "background", surface)},
        {"tertiaryTextColor", foreground},
        {"tertiaryBorderColor", foreground},
        {"lineColor", foreground},
        {"textColor", foreground},
        {"mainBkg", surface},
        {"nodeBorder", accent},
        {"clusterBkg", colorName(palette, "background", surface)},
        {"clusterBorder", foreground},
        {"edgeLabelBackground", colorName(palette, "background", surface)},
        {"titleColor", foreground},
        {"noteBkgColor", colorName(palette, "muted", surface)},
        {"noteTextColor", foreground},
        {"noteBorderColor", accent},
        {"actorBkg", surface},
        {"actorBorder", accent},
        {"actorTextColor", foreground},
        {"signalColor", foreground},
        {"signalTextColor", foreground},
        {"labelTextColor", foreground},
        {"pie1", accent},
        {"pie2", colorName(palette, "blue", accent)},
        {"pie3", colorName(palette, "green", accent)},
        {"pie4", colorName(palette, "red", accent)},
        {"pie5", colorName(palette, "magenta", accent)},
        {"pie6", colorName(palette, "cyan", accent)},
        {"pie7", colorName(palette, "yellow", accent)},
        {"pie8", colorName(palette, "orange", accent)},
        {"pieTitleTextColor", foreground},
        {"pieLegendTextColor", foreground},
        {"pieStrokeColor", foreground},
    };
    // "base" is the one theme that derives everything from themeVariables.
    // HTML labels become <foreignObject>, which Qt's SVG renderer skips, so
    // every label would vanish; plain SVG text draws everywhere.
    // The "neo" look strokes with gradients and drop shadows, which Qt's SVG
    // renderer can't draw, so nodes lost their borders.
    const QJsonObject config{
        {"theme", "base"},
        {"look", "classic"},
        {"themeVariables", variables},
        {"htmlLabels", false},
        {"flowchart", QJsonObject{{"htmlLabels", false}}},
        {"class", QJsonObject{{"htmlLabels", false}}},
        {"state", QJsonObject{{"htmlLabels", false}}},
    };
    return QJsonDocument(config).toJson(QJsonDocument::Compact);
}

QString MermaidRenderer::cacheKey(const QString &source, const QVariantMap &palette, const QString &version) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(source.toUtf8());
    hash.addData(QByteArrayView("\0", 1));
    // QVariantMap iterates in key order, so equal palettes hash alike.
    for (auto it = palette.begin(); it != palette.end(); ++it) {
        const QColor color = it.value().value<QColor>();
        hash.addData(QString("%1=%2;").arg(it.key(), color.isValid() ? color.name(QColor::HexArgb) : "").toUtf8());
    }
    hash.addData(QByteArrayView("\0", 1));
    hash.addData(version.toUtf8());
    return QString::fromLatin1(hash.result().toHex());
}

// mmdc prints the parser's message followed by a long JavaScript stack trace.
// Only the message helps the reader, so it ends at the first stack frame.
QString MermaidRenderer::shortenError(const QByteArray &mmdcOutput) {
    static const QRegularExpression colorCodes("\x1b\\[[0-9;]*m");
    static const QRegularExpression stackFrame("^\\s*at\\s|\\(\\S+:\\d+:\\d+\\)\\s*$");
    QStringList kept;
    const QStringList lines = QString::fromUtf8(mmdcOutput).remove(colorCodes).split('\n');
    for (const QString &line : lines) {
        if (stackFrame.match(line).hasMatch())
            break;
        if (kept.isEmpty() && line.trimmed().isEmpty())
            continue;
        kept << line;
        if (kept.size() == MAX_ERROR_LINES)
            break;
    }
    QString message = kept.join('\n').trimmed();
    if (message.size() > MAX_ERROR_CHARACTERS)
        message = message.left(MAX_ERROR_CHARACTERS - 1) + QChar(0x2026);
    return message;
}

// Mermaid writes each line of a label as a <tspan> placed with y and dy in em.
// Qt's SVG renderer ignores positions on a tspan, so every line landed on the
// text's own y, too high and on top of each other, and it drops the spaces
// between the word tspans. Each line becomes a <text> of its own at its
// baseline in pixels, keeping its spaces.
QByteArray MermaidRenderer::adaptForQtSvg(const QByteArray &svg) {
    static const QRegularExpression textElement("<text([^>]*)>(.*?)</text>",
                                                     QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression labelLine(
        "<tspan class=\"text-outer-tspan row\" x=\"([^\"]*)\" y=\"(-?[0-9.]+)em\" dy=\"(-?[0-9.]+)em\"[^>]*>"
        "((?:<tspan[^>]*>[^<]*</tspan>)*)</tspan>");
    static const QRegularExpression position("\\s(?:x|y|xml:space)=\"[^\"]*\"");

    const QString source = QString::fromUtf8(svg);
    QString adapted;
    qsizetype copiedUpTo = 0;
    for (auto texts = textElement.globalMatch(source); texts.hasNext();) {
        const QRegularExpressionMatch text = texts.next();
        QString lines;
        for (auto rows = labelLine.globalMatch(text.captured(2)); rows.hasNext();) {
            const QRegularExpressionMatch row = rows.next();
            const double baseline = (row.captured(2).toDouble() + row.captured(3).toDouble()) * FONT_SIZE_PX;
            // The label size is set on the root by an id rule, which Qt
            // doesn't pass down; without it labels shrink to Qt's default.
            lines += QString("<text%1 xml:space=\"preserve\" font-size=\"%5\" x=\"%2\" y=\"%3\">%4</text>")
                         .arg(QString(text.captured(1)).remove(position), row.captured(1), QString::number(baseline),
                              row.captured(4), QString::number(FONT_SIZE_PX));
        }
        if (lines.isEmpty())
            continue;
        adapted += QStringView(source).mid(copiedUpTo, text.capturedStart() - copiedUpTo);
        adapted += lines;
        copiedUpTo = text.capturedEnd();
    }
    adapted += QStringView(source).mid(copiedUpTo);
    return colorSequenceActors(placeTextBaselines(adapted)).toUtf8();
}

// Qt's SVG renderer places a <text> by its y alone: it ignores dy, and
// dominant-baseline, with which Mermaid centers a label on its y. A sequence
// diagram's messages floated a line above their arrows. Both are written into
// y instead, in pixels.
QString MermaidRenderer::placeTextBaselines(QString svg) {
    static const QRegularExpression textTag("<text\\b([^>]*)>");
    static const QRegularExpression yAttribute("\\sy=\"(-?[0-9.]+)\"");
    static const QRegularExpression dyAttribute("\\sdy=\"(-?[0-9.]+)(em|px)?\"");
    static const QRegularExpression centered("\\s(?:dominant|alignment)-baseline=\"(?:middle|central)\"");
    static const QRegularExpression fontSize("font-size:\\s*([0-9.]+)px");
    // How far below the middle of a line its baseline lies, as Chromium
    // places it for Mermaid's fonts.
    constexpr double centralShiftEm = 0.35;

    QString adapted;
    qsizetype copiedUpTo = 0;
    for (auto tags = textTag.globalMatch(svg); tags.hasNext();) {
        const QRegularExpressionMatch tag = tags.next();
        QString attributes = tag.captured(1);
        const QRegularExpressionMatch y = yAttribute.match(attributes);
        const QRegularExpressionMatch dy = dyAttribute.match(attributes);
        const bool isCentered = attributes.contains(centered);
        if (!y.hasMatch() || (!dy.hasMatch() && !isCentered))
            continue;
        const QRegularExpressionMatch size = fontSize.match(attributes);
        const double em = size.hasMatch() ? size.captured(1).toDouble() : FONT_SIZE_PX;
        double baseline = y.captured(1).toDouble();
        if (dy.hasMatch())
            baseline += dy.captured(1).toDouble() * (dy.captured(2) == "px" ? 1 : em);
        if (isCentered)
            baseline += centralShiftEm * em;
        attributes.replace(y.capturedStart(), y.capturedLength(), QString(" y=\"%1\"").arg(baseline));
        attributes.remove(dyAttribute).remove(centered);
        adapted += QStringView(svg).mid(copiedUpTo, tag.capturedStart() - copiedUpTo);
        adapted += "<text" + attributes + ">";
        copiedUpTo = tag.capturedEnd();
    }
    adapted += QStringView(svg).mid(copiedUpTo);
    return adapted;
}

// Sequence diagrams draw their actors' boxes with fixed fill and stroke
// attributes and color the names with a child selector, both meant to give
// way to the theme's style sheet. Qt lets attributes win over the style sheet
// and doesn't apply these rules, which left light boxes with black names on a
// dark theme. The style sheet's colors are written into the attributes
// instead.
QString MermaidRenderer::colorSequenceActors(QString svg) {
    static const QRegularExpression boxRule("\\.actor\\{stroke:([^;}]+);fill:([^;}]+)");
    static const QRegularExpression nameRule("text\\.actor(?:&gt;|>)tspan\\{fill:([^;}]+)");
    static const QRegularExpression box("<rect([^>]*?) fill=\"[^\"]*\" stroke=\"[^\"]*\"([^>]*class=\"actor[ \"])");
    static const QRegularExpression name("<text( x=\"[^\"]*\" y=\"[^\"]*\")([^>]*class=\"actor[ \"])");

    const QRegularExpressionMatch boxColors = boxRule.match(svg);
    if (boxColors.hasMatch())
        svg.replace(box, QString("<rect\\1 fill=\"%1\" stroke=\"%2\"\\2").arg(boxColors.captured(2), boxColors.captured(1)));
    const QString nameColor = nameRule.match(svg).captured(1);
    if (!nameColor.isEmpty())
        svg.replace(name, QString("<text\\1 fill=\"%1\"\\2").arg(nameColor));
    return svg;
}
