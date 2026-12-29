/**
 * @file bdplaces.h
 * @brief Asks Second Life about places and regions, for commands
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

#ifndef BD_PLACES_H
#define BD_PLACES_H

#include "llremoteparcelrequest.h"
#include "lluuid.h"
#include "v3dmath.h"

#include <string>
#include <vector>

class LLMessageSystem;

/// Each waits, and throws a BDError when it gets no answer.
namespace BDPlaces
{
    struct Found { LLUUID id; std::string name; F32 traffic = 0.f; };
    /// In search, by name. At most the first hundred or so.
    std::vector<Found> search(const std::string& words);
    /// By the id that search gives.
    LLParcelData info(const LLUUID& id);
    /// The south-west corner of a region.
    LLVector3d region(const std::string& name);

    /// From the viewer's message handler. True: a program had asked, so nobody else needs it.
    bool onFound(LLMessageSystem* msg);
}

#endif // BD_PLACES_H
