/**
 * @file bdwords.h
 * @brief Reads what programs write for numbers, colors and directions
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

#ifndef BD_WORDS_H
#define BD_WORDS_H

#include "lluuid.h"
#include "stdtypes.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

/// Each throws a BDError that says what it takes.
namespace BDWords
{
    /// "0", "0,2-4": in order, each once. Nothing or "all": empty.
    std::vector<S32> numbers(const std::string& text, S32 first, S32 last, const std::string& what);

    /// "128, 64, 23.5", with commas or spaces, also in < > as scripts write it.
    std::array<F64, 3> three(const std::string& text, const std::string& what);

    /// "#ff8800", "255, 136, 0" or a plain name.
    std::array<U8, 3> color(const std::string& text);
    std::string colorText(const std::array<U8, 3>& color);

    /// "up 0.5", "forward 1 left 25cm", "x -0.1". Directions: forward, back, left, right, up, down, north, south, east, west, x, y, z.
    struct Step { std::string direction; F64 meters; };
    std::vector<Step> steps(const std::string& text);

    /// "left 90", "right 45", "around": axis u, straight up. "x 15": about its own axis x, y or z.
    struct Turn { char axis; F64 degrees; };
    Turn turn(const std::string& text);

    /// "Pixel Moonbeam", "pixel.moonbeam" and "Pix (pixel.moonbeam)" are pixel.moonbeam; "Pixel", "Pixel Resident" are pixel. Empty: it can't be a name.
    std::string username(const std::string& name);

    /// "Schplitz 128 128 25" and "Schplitz" are a region, with a spot in it if it is given.
    struct Spot { std::string region; bool has_position = false; std::array<F64, 3> position{}; };
    Spot spot(const std::string& text);
    /// The region in "Parcel, with commas, Region", as the viewer's teleport history has it. Empty: it doesn't say, or RLV hid it.
    std::string historyRegion(const std::string& title);

    /// Degrees on the compass (0 north, 90 east) for "n", "southwest", "270", "left", "right", "around", from the way the avatar faces now.
    std::optional<F32> heading(const std::string& text, F32 now);

    /// "local", "im:UUID", "group:UUID" or "conf:UUID".
    struct Conversation { std::string kind; LLUUID id; };
    Conversation conversation(const std::string& key);

    /// A nickname as it was given: the viewer hands it out as 'nickname'. Only the outer pair of quotes goes.
    std::string nickname(const std::string& shown);

    /// The text in parts of at most `most` bytes, cut after a space or line break where there is one and never inside a character. Together they are the text, but for blanks at the end.
    std::vector<std::string> parts(const std::string& text, size_t most);
}

#endif // BD_WORDS_H
