// md-lectern: a fast, good-looking Markdown reader for Omarchy.

#include <QCommandLineParser>
#include <algorithm>
#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "markdownparser.h"
#include "portalfilepicker.h"
#include "textsize.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName("md-lectern");
    app.setApplicationVersion(MD_LECTERN_VERSION);

    // Matches the window to md-lectern.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("md-lectern");
    app.setWindowIcon(QIcon::fromTheme("md-lectern", QIcon(":/md-lectern.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    QCommandLineParser arguments;
    arguments.setApplicationDescription("MD Lectern, a Markdown reader");
    arguments.addHelpOption();
    arguments.addVersionOption();
    arguments.addPositionalArgument("file", "The Markdown file to open.", "[file]");
    arguments.process(app);

    Theme theme;
    TextSize textSize;
    PortalFilePicker picker;
    Backend::Locations locations;
    // An offscreen look presses keys such as T, and must not change what the
    // user's own reader remembers, so it runs without a settings file.
    if (!qEnvironmentVariableIsSet("OMARCHY_LOOK_SCREENSHOT"))
        locations.settingsFile = Backend::defaultSettingsFile();
    Backend backend(&picker, locations);
    backend.setParser(parseMarkdown);
    backend.setPalette(theme.colors());
    QObject::connect(&theme, &Theme::changed, &backend, [&theme, &backend] { backend.setPalette(theme.colors()); });
    QObject::connect(&app, &QGuiApplication::lastWindowClosed, &backend, &Backend::stopDiagrams);
    QObject::connect(&translator, &Translator::changed, &backend, &Backend::retranslate);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("textSize", &textSize);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    // Opened once the window is up, so it shows while the file loads.
    if (!arguments.positionalArguments().isEmpty())
        backend.open(arguments.positionalArguments().constFirst());

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") != 0
                        || !shortcut->property("enabled").toBool())
                        continue;
                    // A Shortcut takes one key in `sequence` or several in `sequences`.
                    QStringList sequences{shortcut->property("sequence").toString()};
                    for (const QVariant &sequence : shortcut->property("sequences").toList())
                        sequences << sequence.toString();
                    if (std::any_of(sequences.cbegin(), sequences.cend(),
                                    [&key](const QString &sequence) { return QKeySequence(sequence) == key; })) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
