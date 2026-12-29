/**
 * @file bdpeople.h
 * @brief Finds the person or group that a program means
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

#ifndef BD_PEOPLE_H
#define BD_PEOPLE_H

#include "lluuid.h"

#include <string>
#include <vector>

/// For commands: these wait, and throw a BDError that says what is wrong.
namespace BDPeople
{
    struct Person { LLUUID id; std::string username, display; };

    /// By UUID, or by the whole username ("Pixel Moonbeam", "pixel.moonbeam"). Never a guess.
    LLUUID find(const std::string& wanted);
    /// Second Life's own search, by username and display name.
    std::vector<Person> search(const std::string& words);

    /// One of the avatar's groups, by UUID or exact name.
    LLUUID myGroup(const std::string& wanted);

    /// "pixel.moonbeam", or empty if it isn't known, or RLV hides it.
    std::string name(const LLUUID& id, bool wait = true);
    /// Puts id, name and display there.
    void describe(LLSD& answer, const LLUUID& id, const std::string& prefix = "", bool wait = false);
}

#endif // BD_PEOPLE_H
