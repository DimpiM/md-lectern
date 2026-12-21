#pragma once

#include <QByteArray>
#include <QQuickItem>
#include <QString>

// Finding items in a real window. What a Repeater, ListView or Loader makes
// isn't a QObject child of the window, so findChild never finds it; these
// walk the items instead.
namespace QuickItems {

inline QQuickItem *named(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = named(child, name))
            return found;
    }
    return nullptr;
}

// Every visible item below this one whose QML type name starts with the prefix.
inline int countVisible(QQuickItem *from, const QByteArray &typePrefix) {
    int count = 0;
    for (auto *child : from->childItems()) {
        if (QByteArray(child->metaObject()->className()).startsWith(typePrefix) && child->isVisible())
            ++count;
        count += countVisible(child, typePrefix);
    }
    return count;
}

} // namespace QuickItems
