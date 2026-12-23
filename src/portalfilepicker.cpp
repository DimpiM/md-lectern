// Adapted from Omacut (MIT, David Heinemeier Hansson): https://github.com/omacom/omacut
#include "portalfilepicker.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QRandomGenerator>
#include <QStandardPaths>

namespace {

const QString requestInterface = QStringLiteral("org.freedesktop.portal.Request");

// The portal's filter rules: type 0 is a glob, type 1 a MIME type.
enum RuleType : uint { GlobRule = 0, MimeRule = 1 };

struct PortalFilterRule {
    uint type;
    QString pattern;
};

using PortalFilterRules = QList<PortalFilterRule>;

struct PortalFileFilter {
    QString name;
    PortalFilterRules rules;
};

using PortalFileFilters = QList<PortalFileFilter>;

QDBusArgument &operator<<(QDBusArgument &argument, const PortalFilterRule &rule) {
    argument.beginStructure();
    argument << rule.type << rule.pattern;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, PortalFilterRule &rule) {
    argument.beginStructure();
    argument >> rule.type >> rule.pattern;
    argument.endStructure();
    return argument;
}

QDBusArgument &operator<<(QDBusArgument &argument, const PortalFileFilter &filter) {
    argument.beginStructure();
    argument << filter.name << filter.rules;
    argument.endStructure();
    return argument;
}

const QDBusArgument &operator>>(const QDBusArgument &argument, PortalFileFilter &filter) {
    argument.beginStructure();
    argument >> filter.name >> filter.rules;
    argument.endStructure();
    return argument;
}

void registerPortalFilterTypes() {
    static const bool registered = [] {
        qDBusRegisterMetaType<PortalFilterRule>();
        qDBusRegisterMetaType<PortalFilterRules>();
        qDBusRegisterMetaType<PortalFileFilter>();
        qDBusRegisterMetaType<PortalFileFilters>();
        return true;
    }();
    Q_UNUSED(registered);
}

QString portalToken() {
    return QStringLiteral("md_lectern_%1").arg(QRandomGenerator::global()->generate());
}

// The portal wants folders as NUL-terminated bytes, not strings.
QByteArray portalPathBytes(const QString &path) {
    QByteArray bytes = path.toUtf8();
    bytes.append('\0');
    return bytes;
}

QString defaultFolder() {
    const QString documents = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QDir(documents).exists() ? documents : QDir::homePath();
}

} // namespace

PortalFilePicker::PortalFilePicker(QObject *parent)
    : PortalFilePicker(QDBusConnection::sessionBus(), defaultService, parent) {}

PortalFilePicker::PortalFilePicker(const QDBusConnection &bus, const QString &service, QObject *parent)
    : FilePicker(parent), m_bus(bus), m_service(service) {
    registerPortalFilterTypes();
}

PortalFilePicker::~PortalFilePicker() {
    closePendingRequest();
}

void PortalFilePicker::openDocument(const QString &startFolder) {
    const PortalFileFilter markdown{tr("Markdown files"),
                                    {{MimeRule, QStringLiteral("text/markdown")},
                                     {GlobRule, QStringLiteral("*.md")},
                                     {GlobRule, QStringLiteral("*.markdown")},
                                     {GlobRule, QStringLiteral("*.mdown")},
                                     {GlobRule, QStringLiteral("*.mkd")}}};
    const PortalFileFilters filters{markdown, {tr("All files"), {{GlobRule, QStringLiteral("*")}}}};
    const QString folder = !startFolder.isEmpty() && QDir(startFolder).exists() ? startFolder : defaultFolder();

    QVariantMap options;
    options.insert(QStringLiteral("accept_label"), tr("Open"));
    options.insert(QStringLiteral("modal"), true);
    options.insert(QStringLiteral("multiple"), false);
    options.insert(QStringLiteral("current_folder"), portalPathBytes(folder));
    options.insert(QStringLiteral("filters"), QVariant::fromValue(filters));
    options.insert(QStringLiteral("current_filter"), QVariant::fromValue(markdown));
    requestFile(tr("Open Markdown File"), options);
}

bool PortalFilePicker::connectToRequestPath(const QString &path) {
    m_pendingPath = path;
    return m_bus.connect(m_service, m_pendingPath, requestInterface,
                                                 QStringLiteral("Response"), this,
                                                 SLOT(handleResponse(uint,QVariantMap)));
}

void PortalFilePicker::closePendingRequest() {
    if (m_pendingPath.isEmpty())
        return;
    // Send directly rather than through QDBusInterface, whose constructor
    // blocks on synchronous Introspect and could stall shutdown if the portal hung.
    m_bus.send(
        QDBusMessage::createMethodCall(m_service, m_pendingPath, requestInterface, QStringLiteral("Close")));
}

void PortalFilePicker::requestFile(const QString &title, QVariantMap options) {
    // A request whose Response never arrives (the portal crashed or was
    // killed with the dialog up) must not wedge every later dialog behind
    // it: close the stuck one best-effort and replace it.
    if (m_pending) {
        closePendingRequest();
        clearPending();
    }

    if (!m_bus.isConnected()) {
        emit failed(tr("The XDG desktop portal file chooser is not available."));
        return;
    }

    // Subscribe to the Response signal at the request path the portal will
    // derive from our handle_token *before* making the call, so a response
    // can't slip past while our match rule is still being installed.
    const QString token = portalToken();
    options.insert(QStringLiteral("handle_token"), token);
    QString sender = m_bus.baseService().mid(1);
    sender.replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString predictedPath = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);

    m_pending = true;
    if (!connectToRequestPath(predictedPath)) {
        clearPending();
        emit failed(tr("Could not listen for the portal file picker response."));
        return;
    }

    const int generation = ++m_pendingGeneration;
    // Built by hand rather than through QDBusInterface, whose constructor
    // asks the portal to describe itself and waits for the answer: a portal
    // that hangs would freeze the window until D-Bus gives up.
    QDBusMessage openFile = QDBusMessage::createMethodCall(m_service, QStringLiteral("/org/freedesktop/portal/desktop"),
                                                           QStringLiteral("org.freedesktop.portal.FileChooser"),
                                                           QStringLiteral("OpenFile"));
    openFile << QString() << title << options;
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(openFile), this);
    m_pendingWatcher = watcher;

    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation]() {
        QDBusPendingReply<QDBusObjectPath> reply = *watcher;
        watcher->deleteLater();
        if (m_pendingWatcher == watcher)
            m_pendingWatcher = nullptr;

        // Superseded by a newer request, or a response may already have
        // been handled while the reply was in flight.
        if (generation != m_pendingGeneration || !m_pending)
            return;

        if (reply.isError()) {
            clearPending();
            emit failed(tr("The portal file picker failed: %1").arg(reply.error().message()));
            return;
        }

        // Old portal versions can hand back a different request path than the
        // handle_token predicts; move our subscription over if so.
        const QString actualPath = reply.value().path();
        if (actualPath != m_pendingPath) {
            m_bus.disconnect(m_service, m_pendingPath, requestInterface,
                                                     QStringLiteral("Response"), this,
                                                     SLOT(handleResponse(uint,QVariantMap)));
            if (!connectToRequestPath(actualPath)) {
                clearPending();
                emit failed(tr("Could not listen for the portal file picker response."));
            }
        }
    });
}

void PortalFilePicker::handleResponse(uint response, const QVariantMap &results) {
    clearPending();
    // Any response but 0 means the user cancelled, which is not an error.
    if (response != 0)
        return;
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (!uris.isEmpty())
        emit openSelected(QUrl(uris.first()));
}

void PortalFilePicker::clearPending() {
    // A caller that never gets its reply must not outlive the request it
    // belonged to (repeated stuck requests would otherwise pile them up).
    if (m_pendingWatcher) {
        m_pendingWatcher->deleteLater();
        m_pendingWatcher = nullptr;
    }
    if (!m_pendingPath.isEmpty()) {
        m_bus.disconnect(m_service, m_pendingPath, requestInterface,
                                                 QStringLiteral("Response"), this,
                                                 SLOT(handleResponse(uint,QVariantMap)));
    }
    m_pendingPath.clear();
    m_pending = false;
}
