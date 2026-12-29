/**
 * @file bdland.h
 * @brief Asks the region about the land the avatar is on, for commands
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

#ifndef BD_LAND_H
#define BD_LAND_H

#include "llparcel.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

class LLMessageSystem;

/// Asks without selecting anything on screen. What waits must run in a command.
namespace BDLand
{
    /// The parcel the avatar is on, asked anew: a copy of its own. Throws a BDError.
    std::unique_ptr<LLParcel> parcel();

    /// Each is missing if the region didn't tell it.
    struct Lists { std::optional<LLAccessEntry::map> allowed, banned, allowed_experiences, blocked_experiences; };
    /// `sure`: asks until two answers in a row agree, because what is sent back replaces the whole list. Throws a BDError.
    Lists lists(S32 parcel, bool sure);
    std::optional<F32> traffic(S32 parcel);

    struct Owner { LLUUID id; bool group = false; S32 count = 0; U32 newest = 0; };
    std::optional<std::vector<Owner>> owners(S32 parcel);

    struct Covenant { std::string estate, text; LLUUID owner, notecard; U32 changed = 0; };
    std::optional<Covenant> covenant();

    // From the viewer's message handlers. True: a program had asked, so nobody else needs it.
    bool onParcel(LLMessageSystem* msg);
    bool onLists(LLMessageSystem* msg);
    void onTraffic(S32 parcel, F32 traffic);
    bool onOwners(LLMessageSystem* msg);
    void onCovenant(const std::string& estate, const LLUUID& owner, const LLUUID& notecard, U32 changed);
}

#endif // BD_LAND_H
