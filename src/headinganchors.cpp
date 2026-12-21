#include "headinganchors.h"

namespace {

bool isKeptInSlug(QChar character) {
    return character.isLetterOrNumber() || character.isMark() || character == QLatin1Char('-')
           || character == QLatin1Char('_') || character == QLatin1Char(' ');
}

} // namespace

QString HeadingAnchors::slug(const QString &headingText) {
    QString result;
    result.reserve(headingText.size());
    for (const QChar character : headingText.toLower()) {
        if (character == QLatin1Char(' '))
            result.append(QLatin1Char('-'));
        else if (isKeptInSlug(character))
            result.append(character);
    }
    return result;
}

// Mirrors github-slugger: a taken anchor gets the next free "-N" suffix, and
// the suffixed anchor is taken too, so a later heading literally named
// "Usage 1" does not collide with the second "Usage".
QString HeadingAnchors::claim(const QString &headingText) {
    const QString original = slug(headingText);
    QString anchor = original;
    while (m_occurrences.contains(anchor)) {
        const int count = ++m_occurrences[original];
        anchor = original + QLatin1Char('-') + QString::number(count);
    }
    m_occurrences.insert(anchor, 0);
    return anchor;
}
