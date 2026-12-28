/**
 * @file bdrules.cpp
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

#include "linden_common.h"

#include "bdrules.h"

#include "bdcommand.h"

#include "llstring.h"

#include <algorithm>

LLUUID BDRules::pick(const std::vector<Thing>& things, const std::string& wanted, const std::string& kind)
{
    if (LLUUID::validate(wanted))
    {
        const LLUUID id(wanted);
        for (const Thing& thing : things)
        {
            if (thing.id == id) return id;
        }
        throw BDError("No " + kind + " here has the UUID " + wanted + ".");
    }
    std::vector<LLUUID> found;
    for (const Thing& thing : things)
    {
        if (thing.name == wanted) found.push_back(thing.id);
    }
    if (found.empty()) throw BDError("No " + kind + " here is called \"" + wanted + "\".");
    if (found.size() == 1) return found.front();
    constexpr size_t MOST = 20;
    std::string ids;
    for (size_t i = 0; i < found.size() && i < MOST; ++i) ids += (i ? ", " : "") + found[i].asString();
    throw BDError(std::to_string(found.size()) + " " + kind + "s are called \"" + wanted + "\". Give the UUID: " + ids + (found.size() > MOST ? ", and more." : "."));
}

std::vector<BDRules::Thing> BDRules::nearest(std::vector<Thing> things, F32 radius, const std::string& part, size_t most)
{
    std::string wanted = part;
    LLStringUtil::toLower(wanted);
    things.erase(std::remove_if(things.begin(), things.end(), [&](const Thing& thing)
    {
        std::string name = thing.name;
        LLStringUtil::toLower(name);
        return thing.distance > radius || name.find(wanted) == std::string::npos;
    }), things.end());
    std::stable_sort(things.begin(), things.end(), [](const Thing& a, const Thing& b) { return a.distance < b.distance; });
    if (things.size() > most) things.resize(most);
    return things;
}

std::optional<std::string> BDRules::mayNotRead(bool script, bool copy, bool modify, bool rlv_stops_it)
{
    if (rlv_stops_it) return "RLV doesn't allow reading it now.";
    if (script && !(copy && modify)) return "Reading a script takes copy and modify permission.";
    if (!copy) return "Reading a notecard takes copy permission.";
    return std::nullopt;
}
