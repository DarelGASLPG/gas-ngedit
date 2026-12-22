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

#ifndef GASUNDO_H
#define GASUNDO_H

#include "commands/timelinecommands.h"

namespace Gas {

// A track removed automatically because its last clip was removed. Undo and
// redo step through it together with the clip command that caused it, so a
// track can only come back together with its media.
class AutoRemoveTrackCommand : public Timeline::RemoveTrackCommand
{
public:
    using Timeline::RemoveTrackCommand::RemoveTrackCommand;
};

} // namespace Gas

#endif // GASUNDO_H
