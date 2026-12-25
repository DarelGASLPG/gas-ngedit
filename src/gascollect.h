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

#ifndef GASCOLLECT_H
#define GASCOLLECT_H

#include <QString>
#include <QStringList>

class QWidget;

namespace Gas {

// Menyalin proyek beserta semua medianya ke satu folder, dengan path relatif,
// supaya folder itu bisa dipindah ke komputer lain tanpa file hilang.
void collectProject(QWidget *parent);

// Mengubah path pustaka yang relatif (hasil "Kumpulkan proyek") menjadi absolut
// terhadap folder proyek yang sedang dibuka.
QStringList resolveLibraryPaths(const QStringList &paths, const QString &projectFile);

} // namespace Gas

#endif // GASCOLLECT_H
