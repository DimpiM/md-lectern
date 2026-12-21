#include "codehighlighter.h"

#include <KSyntaxHighlighting/AbstractHighlighter>
#include <KSyntaxHighlighting/Definition>
#include <KSyntaxHighlighting/Format>
#include <KSyntaxHighlighting/Repository>
#include <KSyntaxHighlighting/State>
#include <KSyntaxHighlighting/Theme>
#include <QColor>
#include <QMutexLocker>
#include <QRegularExpression>
#include <array>

using KSyntaxHighlighting::Theme;

namespace {

// Measured in characters of rich text: enough for every code block of a long
// document, while a pathological one can't keep growing the memory.
constexpr qsizetype CacheCapacityChars = 8 * 1024 * 1024;

// How much of the foreground a comment keeps against the background.
constexpr double CommentForegroundShare = 0.6;

constexpr int StyleCount = Theme::Others + 1;
using StyleTags = std::array<QString, StyleCount>;

const QString PreOpen = QStringLiteral("<pre style=\"margin:0\">");
const QString PreClose = QStringLiteral("</pre>");
const QString SpanClose = QStringLiteral("</span>");

// Fence names KSyntaxHighlighting knows neither as a name, an alternative name
// nor a file extension, but people write anyway.
const QHash<QString, QString> &languageAliases() {
    static const QHash<QString, QString> aliases{
        {"shell", "Bash"},  {"sh", "Bash"},        {"golang", "Go"},
        {"node", "JavaScript"}, {"yml", "YAML"},   {"py3", "Python"},
        {"python3", "Python"}, {"c#", "C#"},       {"csharp", "C#"},
        {"docker", "Dockerfile"}, {"make", "Makefile"}, {"ps1", "PowerShell"},
        {"ts", "TypeScript"}, {"patch", "Diff"},   {"ini", "INI Files"},
    };
    return aliases;
}

// Each style takes the first palette color the theme has. Named keys come from
// Theme::colors; colorN are the raw terminal colors some palettes give instead.
const std::array<QStringList, StyleCount> &styleColorKeys() {
    static const QStringList keyword{"magenta", "color5"};
    static const QStringList function{"blue", "color4"};
    static const QStringList type{"yellow", "color3"};
    static const QStringList string{"green", "color2"};
    static const QStringList special{"cyan", "color6"};
    static const QStringList number{"orange", "color11", "yellow", "color3"};
    static const QStringList alarm{"red", "color1"};
    static const QStringList marker{"accent", "blue", "color4"};
    static const std::array<QStringList, StyleCount> keys = [] {
        std::array<QStringList, StyleCount> keys;
        keys[Theme::Keyword] = keyword;
        keys[Theme::ControlFlow] = keyword;
        keys[Theme::Import] = keyword;
        keys[Theme::Function] = function;
        keys[Theme::Extension] = function;
        keys[Theme::Information] = function;
        keys[Theme::Variable] = special;
        keys[Theme::BuiltIn] = special;
        keys[Theme::SpecialChar] = special;
        keys[Theme::SpecialString] = special;
        keys[Theme::DataType] = type;
        keys[Theme::Attribute] = type;
        keys[Theme::Warning] = type;
        keys[Theme::Char] = string;
        keys[Theme::String] = string;
        keys[Theme::VerbatimString] = string;
        keys[Theme::DecVal] = number;
        keys[Theme::BaseN] = number;
        keys[Theme::Float] = number;
        keys[Theme::Constant] = number;
        keys[Theme::Preprocessor] = number;
        keys[Theme::Alert] = alarm;
        keys[Theme::Error] = alarm;
        keys[Theme::CommentVar] = marker;
        keys[Theme::RegionMarker] = marker;
        return keys;
    }();
    return keys;
}

bool isCommentStyle(int style) {
    return style == Theme::Comment || style == Theme::Documentation || style == Theme::Annotation;
}

QColor paletteColor(const QVariantMap &palette, const QString &key) {
    const QVariant value = palette.value(key);
    if (value.typeId() == QMetaType::QColor)
        return value.value<QColor>();
    return QColor::fromString(value.toString());
}

QColor firstPaletteColor(const QVariantMap &palette, const QStringList &keys) {
    for (const QString &key : keys) {
        const QColor color = paletteColor(palette, key);
        if (color.isValid())
            return color;
    }
    return {};
}

// Comments recede: the foreground mixed into the background. The theme's own
// "muted" is often a surface color and unreadable as text on the background.
QColor commentColor(const QVariantMap &palette) {
    const QColor foreground = firstPaletteColor(palette, {"foreground", "color7"});
    const QColor background = firstPaletteColor(palette, {"background", "color0"});
    if (!foreground.isValid() || !background.isValid())
        return firstPaletteColor(palette, {"muted", "color8"});
    auto mix = [](double front, double back) {
        return CommentForegroundShare * front + (1 - CommentForegroundShare) * back;
    };
    return QColor::fromRgbF(mix(foreground.redF(), background.redF()), mix(foreground.greenF(), background.greenF()),
                            mix(foreground.blueF(), background.blueF()));
}

// The opening <span> per style, empty for a style drawn in the text color.
StyleTags styleTags(const QVariantMap &palette) {
    StyleTags tags;
    for (int style = 0; style < StyleCount; ++style) {
        const bool comment = isCommentStyle(style);
        const QColor color = comment ? commentColor(palette) : firstPaletteColor(palette, styleColorKeys()[style]);
        QStringList declarations;
        if (color.isValid())
            declarations << QStringLiteral("color:%1").arg(color.name());
        if (comment)
            declarations << QStringLiteral("font-style:italic");
        if (!declarations.isEmpty())
            tags[style] = QStringLiteral("<span style=\"%1\">").arg(declarations.join(';'));
    }
    return tags;
}

void appendEscaped(QString &out, QStringView text) {
    for (const QChar c : text) {
        switch (c.unicode()) {
        case '<':
            out += QLatin1String("&lt;");
            break;
        case '>':
            out += QLatin1String("&gt;");
            break;
        case '&':
            out += QLatin1String("&amp;");
            break;
        case '"':
            out += QLatin1String("&quot;");
            break;
        default:
            out += c;
        }
    }
}

// The first word of a fence's info string, without the braces and dot of
// Pandoc's "{.python}", lower case.
QString normalizedLanguage(const QString &info) {
    static const QRegularExpression separator(QStringLiteral("[\\s,{}]+"));
    const QStringList words = info.split(separator, Qt::SkipEmptyParts);
    if (words.isEmpty())
        return {};
    QString word = words.first().toLower();
    if (word.startsWith('.'))
        word.remove(0, 1);
    return word;
}

} // namespace

// Writes each line as escaped text wrapped in the palette's spans. KSyntax-
// Highlighting reports formats per line; the state carries strings and comments
// that span lines over to the next.
class HtmlLineHighlighter : public KSyntaxHighlighting::AbstractHighlighter {
public:
    void setStyleTags(const StyleTags &tags) { m_tags = tags; }
    const StyleTags &styleTags() const { return m_tags; }

    QString render(QStringView source, const KSyntaxHighlighting::Definition &definition) {
        m_out.clear();
        m_out.reserve(source.size() * 2 + PreOpen.size() + PreClose.size());
        m_out += PreOpen;
        if (definition.isValid())
            setDefinition(definition);
        KSyntaxHighlighting::State state;
        bool firstLine = true;
        for (QStringView line : lines(source)) {
            if (!firstLine)
                m_out += '\n';
            firstLine = false;
            if (line.endsWith(u'\r'))
                line.chop(1);
            m_line = line;
            m_written = 0;
            // A long line is still scanned, so a string or comment it opens or
            // closes carries on to the lines after it; only its colors are dropped.
            m_colorLine = line.size() <= CodeHighlighter::MaxColoredLineLength;
            if (definition.isValid())
                state = highlightLine(line, state);
            appendEscaped(m_out, line.mid(m_written));
        }
        m_out += PreClose;
        return std::move(m_out);
    }

protected:
    void applyFormat(int offset, int length, const KSyntaxHighlighting::Format &format) override {
        if (!m_colorLine || length <= 0 || offset < m_written)
            return;
        const QString &tag = m_tags[format.textStyle()];
        if (tag.isEmpty())
            return;
        appendEscaped(m_out, m_line.sliced(m_written, offset - m_written));
        m_out += tag;
        appendEscaped(m_out, m_line.sliced(offset, length));
        m_out += SpanClose;
        m_written = offset + length;
    }

private:
    // A final newline ends the last line rather than starting an empty one.
    static QList<QStringView> lines(QStringView source) {
        if (source.endsWith(u'\n'))
            source.chop(1);
        return source.split(u'\n');
    }

    StyleTags m_tags;
    QString m_out;
    QStringView m_line;
    qsizetype m_written = 0;
    bool m_colorLine = true;
};

size_t qHash(const CodeHighlighter::CacheKey &key, size_t seed) {
    return qHashMulti(seed, key.sourceHash, key.sourceLength, key.language);
}

CodeHighlighter::CodeHighlighter(const QVariantMap &palette)
    : m_repository(std::make_unique<KSyntaxHighlighting::Repository>()),
      m_lineHighlighter(std::make_unique<HtmlLineHighlighter>()), m_cache(CacheCapacityChars) {
    // The Repository's own theme is never used for colors, but a highlighter
    // without a valid theme may skip formats.
    m_lineHighlighter->setTheme(m_repository->defaultTheme());
    m_lineHighlighter->setStyleTags(styleTags(palette));
}

CodeHighlighter::~CodeHighlighter() = default;

void CodeHighlighter::setPalette(const QVariantMap &palette) {
    const StyleTags tags = styleTags(palette);
    QMutexLocker locker(&m_mutex);
    if (tags == m_lineHighlighter->styleTags())
        return;
    m_lineHighlighter->setStyleTags(tags);
    m_cache.clear();
}

QString CodeHighlighter::highlight(const QString &source, const QString &language) {
    QMutexLocker locker(&m_mutex);
    const QString definition = definitionNameLocked(language);
    const CacheKey key{qHash(source), source.size(), definition};
    if (const QString *cached = m_cache.object(key))
        return *cached;
    const QString html =
        m_lineHighlighter->render(source, definition.isEmpty() ? KSyntaxHighlighting::Definition()
                                                               : m_repository->definitionForName(definition));
    m_cache.insert(key, new QString(html), qMax<qsizetype>(1, html.size()));
    return html;
}

QString CodeHighlighter::definitionName(const QString &language) {
    QMutexLocker locker(&m_mutex);
    return definitionNameLocked(language);
}

QString CodeHighlighter::definitionNameLocked(const QString &language) {
    const QString normalized = normalizedLanguage(language);
    if (normalized.isEmpty())
        return {};
    if (const auto it = m_definitionNames.constFind(normalized); it != m_definitionNames.constEnd())
        return *it;

    KSyntaxHighlighting::Definition definition = m_repository->definitionForName(languageAliases().value(normalized, normalized));
    if (!definition.isValid())
        definition = m_repository->definitionForFileName(QStringLiteral("file.") + normalized);
    if (!definition.isValid())
        definition = m_repository->definitionForFileName(normalized);
    const QString name = definition.isValid() ? definition.name() : QString();
    m_definitionNames.insert(normalized, name);
    return name;
}
