/*
 * Copyright (c) 2026 GAS NGEDIT contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef GASANIM_H
#define GASANIM_H

#include <QGraphicsOpacityEffect>
#include <QPointer>
#include <QPropertyAnimation>
#include <QSettings>
#include <QWidget>

namespace Gas {

inline bool animationsEnabled()
{
    return QSettings().value("gas/animations", true).toBool();
}

// A short fade-in for a panel page. The effect is removed when it finishes, so it
// costs nothing afterwards. Only used on plain widgets, never on video or QML views.
inline void fadeIn(QWidget *widget, int milliseconds = 150)
{
    if (!widget || !animationsEnabled() || !widget->isVisible())
        return;
    auto effect = new QGraphicsOpacityEffect(widget);
    effect->setOpacity(0.0);
    widget->setGraphicsEffect(effect);
    auto animation = new QPropertyAnimation(effect, "opacity", effect);
    animation->setDuration(milliseconds);
    animation->setStartValue(0.0);
    animation->setEndValue(1.0);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    QPointer<QWidget> guard(widget);
    QObject::connect(animation, &QPropertyAnimation::finished, widget, [guard]() {
        if (guard)
            guard->setGraphicsEffect(nullptr);
    });
    animation->start();
}

} // namespace Gas

#endif // GASANIM_H
