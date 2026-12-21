// Adapted from Omacut (MIT, David Heinemeier Hansson): https://github.com/omacom/omacut
#pragma once

#include <QDBusConnection>
#include <QVariantMap>

#include "filepicker.h"

class QDBusPendingCallWatcher;

// The file chooser of xdg-desktop-portal over D-Bus, so the desktop's own
// dialog opens instead of Qt's fallback one.
class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    static constexpr const char *defaultService = "org.freedesktop.portal.Desktop";

    explicit PortalFilePicker(QObject *parent = nullptr);
    // Talks to another D-Bus service in the portal's place; tests use one
    // that never answers, on a bus of their own.
    PortalFilePicker(const QDBusConnection &bus, const QString &service, QObject *parent = nullptr);
    ~PortalFilePicker() override;

    void openDocument(const QString &startFolder) override;

private slots:
    void handleResponse(uint response, const QVariantMap &results);

private:
    void requestFile(const QString &title, QVariantMap options);
    bool connectToRequestPath(const QString &path);
    void clearPending();
    // Best-effort Close of the pending portal request, if there is one.
    void closePendingRequest();

    QDBusConnection m_bus;
    QString m_service;
    QString m_pendingPath;
    bool m_pending = false;
    // Bumped per request, so a late reply for a replaced request is ignored.
    int m_pendingGeneration = 0;
    QDBusPendingCallWatcher *m_pendingWatcher = nullptr;
};
