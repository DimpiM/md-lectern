#pragma once

#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>
#include <memory>

#include "backend.h"
#include "markdownparser.h"
#include "quickitems.h"
#include "textsize.h"
#include "theme.h"
#include "translator.h"

// The reader as the user runs it, for the tests that drive its keys and wheel.
namespace ReaderWindow {

inline bool writeFile(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

// The real window with the real backend, reading its settings and caches
// from a temp folder, and failing on any QML warning.
struct Reader {
    QTemporaryDir dir;
    Translator translator{dir.filePath("language")};
    Theme theme{dir.path()};
    TextSize textSize{dir.filePath("shell.toml"), dir.filePath("theme-shell.toml")};
    std::unique_ptr<Backend> backend;
    QQmlApplicationEngine engine;
    QStringList warnings;
    QQuickWindow *window = nullptr;

    explicit Reader(QObject *context) {
        QCoreApplication::installTranslator(&translator);
        Backend::Locations locations{dir.filePath("mermaid"), dir.filePath("no-mmdc"), dir.filePath("images"),
                                     dir.filePath("settings.conf")};
        backend = std::make_unique<Backend>(nullptr, locations);
        backend->setParser(parseMarkdown);
        QObject::connect(&engine, &QQmlEngine::warnings, context, [this](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("textSize", &textSize);
        engine.rootContext()->setContextProperty("backend", backend.get());
    }

    ~Reader() { QCoreApplication::removeTranslator(&translator); }

    bool show(const QByteArray &markdown) {
        engine.load(QUrl("qrc:/Main.qml"));
        if (engine.rootObjects().isEmpty())
            return false;
        window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        if (!window || !QTest::qWaitForWindowExposed(window))
            return false;
        const QString path = dir.filePath("doc.md");
        if (!writeFile(path, markdown))
            return false;
        backend->open(path);
        return QTest::qWaitFor([this] { return !backend->loading() && backend->model()->rowCount() > 0; });
    }

    QQuickItem *item(const QString &name) const { return QuickItems::named(window->contentItem(), name); }
    QObject *root() const { return window; }
};

} // namespace ReaderWindow
