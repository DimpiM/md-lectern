#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTemporaryDir>
#include <QVariantMap>
#include <functional>
#include <memory>

#include "deferredmessage.h"

class QProcess;

// Turns Mermaid source into an SVG file with the mermaid-cli (mmdc), in the
// Omarchy palette. mmdc starts a headless Chromium for every diagram, which
// takes most of a second, so results are cached on disk by source, palette
// and mmdc version, and rendering always runs as an asynchronous QProcess:
// the window never waits for it.
class MermaidRenderer : public QObject {
    Q_OBJECT

public:
    // Tests pass a temp cache directory and a fake mmdc. An empty cache
    // directory means ~/.cache/md-lectern/mermaid, an empty mmdc means the one
    // on PATH or in ~/.local/bin, where `npm install -g --prefix ~/.local`
    // puts it.
    explicit MermaidRenderer(const QString &cacheDirectory = {}, const QString &mmdc = {},
                             QObject *parent = nullptr);
    ~MermaidRenderer() override;

    // The id that ready() and failed() report for this diagram in this palette.
    QString key(const QString &source, const QVariantMap &palette);

    // The SVG's path when it is cached. Otherwise an empty string: rendering
    // starts (or joins the identical one already under way), and ready() or
    // failed() follows later with key(source, palette), never from inside
    // this call. palette is Theme::colors(): color names to QColor.
    Q_INVOKABLE QString request(const QString &source, const QVariantMap &palette);

    // How long one diagram may take before its mmdc is stopped.
    void setTimeout(int milliseconds) { m_timeoutMs = milliseconds; }

    // Moves a waiting diagram to the front of the queue, for one the
    // reader can see.
    void prioritize(const QString &key);
    // Forgets every diagram but these: one that waits is dropped, one being
    // drawn is stopped. Neither reports anything.
    void keepOnly(const QSet<QString> &keys);
    // The same for all of them, once the window is gone.
    void cancelAll();

    // Processes running now, stopping ones included; the rest wait their turn.
    int runningCount() const;
    // Diagrams waiting for a process, in the order they will get one.
    int waitingCount() const;

    // Pure helpers, public so the tests can check them without a process.
    static QByteArray mermaidConfig(const QVariantMap &palette);
    static QString cacheKey(const QString &source, const QVariantMap &palette, const QString &version);
    // Empty when mmdc said nothing before its stack trace.
    static QString shortenError(const QByteArray &mmdcOutput);
    static QByteArray adaptForQtSvg(const QByteArray &svg);
    static QString placeTextBaselines(QString svg);
    static QString colorSequenceActors(QString svg);

signals:
    void ready(const QString &key, const QString &svgPath);
    // Call the message to get it in the current language.
    void failed(const QString &key, const DeferredMessage &message);

private:
    struct Job;

    void resolveMmdc();
    QString svgPath(const QString &key) const;
    QString writeConfig(const QVariantMap &palette, DeferredMessage *error);
    void startNextJobs();
    void startJob(Job *job);
    void finishJob(Job *job, int exitCode, bool crashed);
    void timeOutJob(Job *job);
    void stopJob(Job *job);
    void dropJobs(const std::function<bool(const Job &job)> &unwanted);
    void reportFailure(const QString &key, const DeferredMessage &message);
    static DeferredMessage drawingFailed(const QString &reason);
    static DeferredMessage drawingFailed(const DeferredMessage &reason);
    void removeJob(Job *job);

    QString m_cacheDirectory;
    QString m_mmdcOverride;
    QString m_mmdc;
    QString m_mmdcVersion;
    QString m_chromium;
    QTemporaryDir m_configDirectory;
    int m_timeoutMs;
    QList<std::shared_ptr<Job>> m_jobs;
    // Diagrams mmdc rejected (a syntax error), so a list view scrolling one
    // back into sight doesn't start Chromium for it again.
    QHash<QString, DeferredMessage> m_rejected;
};
