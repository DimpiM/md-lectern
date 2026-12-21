#include "textsize.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <cmath>

namespace {

constexpr int debounceMs = 80;
// Anything outside this is a typo, not a text size.
constexpr int smallestBaseSize = 6;
constexpr int largestBaseSize = 72;

} // namespace

TextSize::TextSize(const QString &userConfig, const QString &themeConfig, QObject *parent)
    : QObject(parent),
      m_userConfig(userConfig.isEmpty() ? QDir::homePath() + "/.config/omarchy/shell.toml" : userConfig),
      m_themeConfig(themeConfig.isEmpty() ? QDir::homePath() + "/.local/state/omarchy/current/theme/shell.toml"
                                          : themeConfig) {
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(debounceMs);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_debounce, qOverload<>(&QTimer::start));
    connect(&m_debounce, &QTimer::timeout, this, &TextSize::reload);
    reload();
}

std::optional<int> TextSize::readBaseSize(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;
    static const QRegularExpression table(R"(^\s*\[([^\]]+)\]\s*(#.*)?$)");
    static const QRegularExpression entry(R"(^\s*base-size\s*=\s*([0-9]+(?:\.[0-9]+)?)\s*(#.*)?$)");
    bool inFont = false;
    while (!file.atEnd()) {
        const QString line = QString::fromUtf8(file.readLine());
        if (const auto match = table.match(line); match.hasMatch()) {
            inFont = match.captured(1).trimmed() == "font";
            continue;
        }
        if (!inFont)
            continue;
        if (const auto match = entry.match(line); match.hasMatch()) {
            const int size = int(std::lround(match.captured(1).toDouble()));
            if (size >= smallestBaseSize && size <= largestBaseSize)
                return size;
        }
    }
    return std::nullopt;
}

void TextSize::reload() {
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);
    // Saving through a rename replaces the file, so watch the folders too and
    // re-arm after every change.
    QStringList candidates;
    for (const QString &file : {m_userConfig, m_themeConfig}) {
        QString ancestor = QFileInfo(file).absolutePath();
        while (!QFileInfo::exists(ancestor) && ancestor != "/")
            ancestor = QFileInfo(ancestor).absolutePath();
        candidates << ancestor << file;
    }
    candidates.removeDuplicates();
    for (const QString &path : std::as_const(candidates))
        if (QFileInfo::exists(path))
            m_watcher.addPath(path);

    const int size = readBaseSize(m_userConfig).value_or(readBaseSize(m_themeConfig).value_or(defaultBaseSize));
    if (size != m_baseSize) {
        m_baseSize = size;
        emit changed();
    }
}
