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

#ifndef GASMETER_H
#define GASMETER_H

#include <QtGlobal>

#ifdef Q_OS_WIN
#ifndef PSAPI_VERSION
#define PSAPI_VERSION 2
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(Q_OS_LINUX)
#include <QFile>
#include <QTextStream>
#include <unistd.h>
#endif

namespace Gas {

// Memory used by this process in megabytes, or 0 when it cannot be read.
inline int processMemoryMB()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        return int(pmc.WorkingSetSize / (1024 * 1024));
    return 0;
#elif defined(Q_OS_LINUX)
    QFile f("/proc/self/statm");
    if (!f.open(QIODevice::ReadOnly))
        return 0;
    const auto parts = QString::fromLatin1(f.readAll()).split(' ');
    if (parts.size() < 2)
        return 0;
    return int(parts[1].toLongLong() * sysconf(_SC_PAGESIZE) / (1024 * 1024));
#else
    return 0;
#endif
}

} // namespace Gas

#endif // GASMETER_H
