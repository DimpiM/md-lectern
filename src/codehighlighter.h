#pragma once

#include <QCache>
#include <QHash>
#include <QMutex>
#include <QString>
#include <QVariantMap>
#include <memory>

namespace KSyntaxHighlighting {
class Repository;
}
class HtmlLineHighlighter;

// Turns the source of a code block into Qt rich text, colored with the Omarchy
// palette rather than a KDE color theme, so code follows the desktop's theme.
//
// Every bit of the source is escaped: the result is safe to hand to a Text item
// as rich text. A language KSyntaxHighlighting doesn't know comes back as plain
// escaped text in the same wrapper.
//
// Threads: one instance may be shared by every thread. Each call takes the
// instance's lock, so calls run one at a time. KSyntaxHighlighting loads its
// definitions lazily and is not safe for concurrent use, so its Repository and
// Definitions never leave this lock. Highlighting several blocks truly in
// parallel needs one CodeHighlighter per thread, each with its own Repository,
// which costs some milliseconds and some memory to build.
class CodeHighlighter {
public:
    // Lines longer than this are escaped but not colored: Qt lays out a text
    // line's formats in quadratic time, so a minified file would freeze the view.
    static constexpr int MaxColoredLineLength = 5000;

    // Colors as Theme::colors gives them: names such as "foreground", "red" or
    // "muted" to a QColor or a "#rrggbb" string.
    explicit CodeHighlighter(const QVariantMap &palette = {});
    ~CodeHighlighter();
    CodeHighlighter(const CodeHighlighter &) = delete;
    CodeHighlighter &operator=(const CodeHighlighter &) = delete;

    // A palette with other colors empties the cache, because every cached
    // result carries the old colors.
    void setPalette(const QVariantMap &palette);

    // `language` is a fence's info string: a name ("C++", "rust"), an alias
    // ("py", "sh") or a file extension. Words after the first are ignored.
    // The result is one <pre> element with a line per source line.
    QString highlight(const QString &source, const QString &language);

    // The name of the syntax definition the language maps to, empty when it
    // maps to none. For tests and for showing the language on a code block.
    QString definitionName(const QString &language);

private:
    struct CacheKey {
        size_t sourceHash;
        qsizetype sourceLength;
        QString language;
        bool operator==(const CacheKey &other) const {
            return sourceHash == other.sourceHash && sourceLength == other.sourceLength && language == other.language;
        }
    };
    friend size_t qHash(const CacheKey &key, size_t seed);

    QString definitionNameLocked(const QString &language);

    QMutex m_mutex;
    std::unique_ptr<KSyntaxHighlighting::Repository> m_repository;
    std::unique_ptr<HtmlLineHighlighter> m_lineHighlighter;
    QHash<QString, QString> m_definitionNames;
    QCache<CacheKey, QString> m_cache;
};
