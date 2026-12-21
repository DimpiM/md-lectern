// Adapted from Omacut (MIT, David Heinemeier Hansson): https://github.com/omacom/omacut
#pragma once

#include <QObject>
#include <QUrl>

// Asks the user for a document to open. Abstract, so tests can inject a fake
// instead of talking to the desktop portal.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    virtual ~FilePicker() = default;

    // startFolder is where the dialog opens; empty means the user's documents.
    virtual void openDocument(const QString &startFolder) = 0;

signals:
    void openSelected(const QUrl &url);
    void failed(const QString &message);
};
