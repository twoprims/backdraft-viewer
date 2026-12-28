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

    /// All the words of the query are in the name; or, with * or ?, the whole name fits it. Whatever the capitals.
    bool matches(const std::string& name, const std::string& query);

    /// Why the text of a script or notecard may not be read, if so.
    std::optional<std::string> mayNotRead(bool script, bool copy, bool modify, bool rlv_stops_it);
}

#endif // BD_RULES_H
