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

#ifndef GASBEATS_H
#define GASBEATS_H

#include <QList>
#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Gas {

// Cari ketukan (onset) pada audio mono 16-bit. Mengembalikan waktu dalam detik.
// sensitivity 1..10: makin besar, makin banyak ketukan yang ditandai.
inline QList<double> findBeats(const short *samples, qsizetype count, int rate, int sensitivity)
{
    QList<double> result;
    const int hop = qMax(1, rate / 25); // 40 ms
    const int frames = int(count / hop);
    if (frames < 16)
        return result;
    std::vector<double> level(frames), flux(frames, 0.0);
    for (int f = 0; f < frames; ++f) {
        double sum = 0;
        for (int i = 0; i < hop; ++i) {
            const double v = samples[qsizetype(f) * hop + i] / 32768.0;
            sum += v * v;
        }
        level[f] = std::log(1.0 + 1000.0 * std::sqrt(sum / hop));
    }
    for (int f = 1; f < frames; ++f)
        flux[f] = std::max(0.0, level[f] - level[f - 1]);
    // Ambang bergerak: rata-rata sekitar 0,5 detik di kiri dan kanan.
    const int span = 12;
    const double k = 2.2 - 0.15 * qBound(1, sensitivity, 10);
    const int minGap = qMax(1, int(0.28 * rate / hop));
    int last = -minGap;
    for (int f = 2; f < frames - 1; ++f) {
        double mean = 0;
        int n = 0;
        for (int j = qMax(0, f - span); j <= qMin(frames - 1, f + span); ++j, ++n)
            mean += flux[j];
        mean /= n;
        const bool peak = flux[f] >= flux[f - 1] && flux[f] > flux[f + 1];
        if (peak && flux[f] > k * mean + 0.05 && level[f] > 0.3) {
            if (f - last >= minGap) {
                result << f * double(hop) / rate;
                last = f;
            } else if (!result.isEmpty() && flux[f] > flux[last]) {
                // Dalam jarak terlalu dekat: pertahankan yang lebih kuat.
                result.last() = f * double(hop) / rate;
                last = f;
            }
        }
        if (result.size() >= 800)
            break;
    }
    return result;
}

} // namespace Gas

#endif // GASBEATS_H
