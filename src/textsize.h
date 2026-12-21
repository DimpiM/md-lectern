#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <optional>

// Follows the desktop's text size live: `[font] base-size` in Omarchy's
// shell.toml, which `omarchy display text size` sets. The user's own file
// wins over the theme's; without either, Omarchy's default of 12 px holds.
class TextSize : public QObject {
    Q_OBJECT
    Q_PROPERTY(int baseSize READ baseSize NOTIFY changed)

public:
    static constexpr int defaultBaseSize = 12;

    // Tests pass their own files; empty means Omarchy's.
    explicit TextSize(const QString &userConfig = {}, const QString &themeConfig = {}, QObject *parent = nullptr);

    int baseSize() const { return m_baseSize; }

    // The base-size in the [font] table of a shell.toml, if it sets one.
    static std::optional<int> readBaseSize(const QString &path);

signals:
    void changed();

private:
    void reload();

    QString m_userConfig;
    QString m_themeConfig;
    int m_baseSize = defaultBaseSize;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
};
