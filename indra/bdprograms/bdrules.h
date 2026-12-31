/**
 * @file bdrules.h
 * @brief What programs may read, and which object they mean
 *
 * $LicenseInfo:firstyear=2026&license=viewerlgpl$
 * Backdraft Viewer Source Code
 * Copyright (C) 2026, primfire
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 * $/LicenseInfo$
 */

#ifndef BD_RULES_H
#define BD_RULES_H

#include "lluuid.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

namespace BDRules
{
    struct Thing { LLUUID id; std::string name; F32 distance = 0.f; };

    /// The one that is meant: by UUID, or by its exact name if only one has it. Throws a BDError otherwise.
    LLUUID pick(const std::vector<Thing>& things, const std::string& wanted, const std::string& kind);

    /// The nearest first, within the radius, with this in the name (whatever the capitals).
    std::vector<Thing> nearest(std::vector<Thing> things, F32 radius, const std::string& part, size_t most);

    /// How quietly the avatar can speak and still be heard this far away: whisper, talk, shout or no.
    std::string hears(F32 distance);

    /// All the words of the query are in the name; or, with * or ?, the whole name fits it. Whatever the capitals.
    bool matches(const std::string& name, const std::string& query);

    /// Why the text of a script or notecard may not be read, if so.
    std::optional<std::string> mayNotRead(bool script, bool copy, bool modify, bool rlv_stops_it);

    /// Whether it is copied, or moved because it can't be copied. Throws a BDError if neither may happen.
    bool moves(const std::string& name, bool may_copy, bool may_move, bool allow_move);

    struct Next { bool copy, modify, transfer; };
    /// Why the next owner can't be given exactly this, if so. `yours` is what the item allows at most.
    std::optional<std::string> mayNotGive(const Next& wanted, const Next& yours);

    /// Why this text would lose or invent things embedded in the notecard, which holds this many.
    std::optional<std::string> mayNotReplace(const std::string& new_text, size_t embedded);

    /// "(2, 4) : ERROR : Syntax error" counts from 0. This gives "line 3, column 5: Syntax error".
    std::string compileError(const std::string& raw);

    /// Whether this alert says why an object couldn't be rezzed or made.
    bool refusesRez(const std::string& alert);

    /// Whether the sender in an answer can be the one of the list. An answer may give "First Last", the username, or only
    /// a UUID in place of the name, which says nothing against it.
    bool sameSender(const std::string& listed, const std::string& answered);

    /// Safe on every system, whatever the names hold. `time` is HHMMSS.
    std::string backupName(const std::string& time, const std::string& object, const std::string& item, const LLUUID& id, bool script);

    /// The number of the attachment point that is meant by a name ("left hand", "HUD top left") or number. 0 if there is none.
    S32 point(const std::map<S32, std::string>& points, const std::string& wanted);

    /// The text with more at the end, on a line of its own.
    std::string added(const std::string& text, const std::string& more);

    /// Where it goes in a list of `count`, from the first at 0, by "up", "down", "top", "bottom" or its new number from 1. Throws a BDError.
    S32 moved(const std::string& move, S32 now, S32 count);

    /// How a texture lies on a face, as Second Life keeps it. The angle in radians.
    struct Laid { F64 repeat_s = 1, repeat_t = 1, offset_s = 0, offset_t = 0, angle = 0; };
    /// From the place on the face (0 to 1) to the place in the picture, which may lie in a repeat of it.
    std::pair<F64, F64> toPicture(const Laid& laid, F64 s, F64 t);
    /// Back again, for a place in the picture from 0 to 1: of its repeats the one nearest the middle of the face. None: the face doesn't show it.
    std::optional<std::pair<F64, F64>> toFace(const Laid& laid, F64 u, F64 v);

    /// What is in the first and not in the second.
    std::vector<Thing> missing(const std::vector<Thing>& from, const std::vector<Thing>& in);
}

#endif // BD_RULES_H
