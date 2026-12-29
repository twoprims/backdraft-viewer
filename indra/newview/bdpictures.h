/**
 * @file bdpictures.h
 * @brief Textures as pictures for programs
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

#ifndef BD_PICTURES_H
#define BD_PICTURES_H

#include "llsd.h"

class LLViewerInventoryItem;

namespace BDPictures
{
    /// Whoever can't save a texture from the viewer gets it no larger than this: to look at, not to keep.
    constexpr S32 TO_LOOK_AT = 256;

    /// Whether the viewer would let the person save it.
    bool maySave(const LLViewerInventoryItem* item);
    /// width, height, size and image (a PNG). `wanted`: at most this many pixels on the longer side, 0 for as many as may be.
    /// Waits, so only for commands. Throws a BDError.
    LLSD picture(const LLUUID& texture, S32 wanted, bool may_save);
}

#endif // BD_PICTURES_H
