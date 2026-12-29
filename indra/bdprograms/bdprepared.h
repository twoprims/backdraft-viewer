/**
 * @file bdprepared.h
 * @brief A folder of files made ready to upload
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

#ifndef BD_PREPARED_H
#define BD_PREPARED_H

#include "llsd.h"
#include "lluuid.h"

#include <map>
#include <optional>
#include <string>
#include <vector>

/// Another program makes the files ready and lists them in upload.json, in the order they have to go. What is sent for each is in a
/// file beside it. Each function throws a BDError that says what is wrong.
namespace BDPrepared
{
    /// A material's texture: which file it is, and the UUID that stands in for it in the material's text.
    struct Use { S32 file = 0; std::string stand_in; };

    struct File
    {
        std::string name, kind;                 // texture, sound, animation, mesh or material
        std::string data;                       // the name of a file in the folder
        std::string refused;                    // why it can't be uploaded
        S32 width = 0, height = 0;
        std::vector<Use> uses;
        LLSD told;                              // what else was said about it, for the answer
    };

    constexpr S32 MOST = 500;

    std::vector<File> read(const std::string& json);

    /// How large a JPEG 2000 picture says it is itself.
    std::optional<std::pair<S32, S32>> sizeOf(const std::string& bytes);

    /// What to ask a mesh's price with, made from what will be sent: all of it, with the textures' sizes instead of the textures.
    LLSD toPrice(const LLSD& whole);

    /// Whether the bytes begin as that kind has to.
    bool looksLike(const std::string& kind, const std::string& bytes);

    /// A material's text with the textures' real UUIDs.
    std::string withTextures(std::string text, const std::map<std::string, LLUUID>& textures);

    /// Why this can't be sent, by what Second Life answered about the price. Only what is certainly free may go.
    std::optional<std::string> mayNotSend(const LLSD& answer, bool must_say);

    /// Second Life's own words for why not, if it refused.
    std::optional<std::string> refusal(const LLSD& answer);
}

#endif // BD_PREPARED_H
