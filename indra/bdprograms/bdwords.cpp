/**
 * @file bdwords.cpp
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

#include "linden_common.h"

#include "bdwords.h"

#include "bdcommand.h"

#include "llstring.h"

#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <sstream>

std::string BDWords::nickname(const std::string& shown)
{
    return shown.size() > 1 && shown.front() == '\'' && shown.back() == '\'' ? shown.substr(1, shown.size() - 2) : shown;
}

std::vector<std::string> BDWords::parts(const std::string& text, size_t most)
{
    std::vector<std::string> all;
    for (size_t at = 0; at < text.size();)
    {
        size_t end = text.size();
        if (end - at > most)
        {
            const size_t blank = text.find_last_of(" \n", at + most - 1);
            end = blank != std::string::npos && blank >= at ? blank + 1 : at + most;
            while (end > at && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end; // inside a character
            if (end == at) end = at + most; // not UTF-8
        }
        all.push_back(text.substr(at, end - at));
        at = end;
    }
    while (all.size() > 1 && all.back().find_first_not_of(" \r\n\t") == std::string::npos) all.pop_back();
    return all;
}

namespace
{
std::vector<std::string> words(std::string text, const std::string& marks = ",")
{
    for (char& c : text)
    {
        if (marks.find(c) != std::string::npos) c = ' ';
    }
    LLStringUtil::toLower(text);
    std::istringstream stream(text);
    std::vector<std::string> all;
    for (std::string word; stream >> word;) all.push_back(word);
    return all;
}

/// A plain number within reason, and nothing else after it but `rest`.
std::optional<F64> number(const std::string& word, std::string* rest = nullptr)
{
    const size_t end = word.find_first_not_of("+-.0123456789");
    const std::string digits = word.substr(0, end);
    if (digits.find_first_of("0123456789") == std::string::npos || digits.size() > 20 || digits.find_first_of("+-", 1) != std::string::npos || digits.find('.') != digits.rfind('.')) return std::nullopt;
    if (rest) *rest = end == std::string::npos ? "" : word.substr(end);
    else if (end != std::string::npos) return std::nullopt;
    const F64 value = std::strtod(digits.c_str(), nullptr);
    if (!std::isfinite(value) || std::abs(value) > 1e6) return std::nullopt;
    return value;
}

std::optional<std::array<F64, 3>> threeOf(const std::string& text)
{
    // With commas there have to be two of them, so that nothing left out goes unnoticed.
    const auto commas = std::count(text.begin(), text.end(), ',');
    const auto parts = words(text, ",<>");
    if ((commas != 0 && commas != 2) || parts.size() != 3 || text.find(",,") != std::string::npos) return std::nullopt;
    std::array<F64, 3> all{};
    for (size_t i = 0; i < 3; ++i)
    {
        const auto n = number(parts[i]);
        if (!n) return std::nullopt;
        all[i] = *n;
    }
    return all;
}
}

std::vector<S32> BDWords::numbers(const std::string& text, S32 first, S32 last, const std::string& what)
{
    const auto parts = words(text);
    if (parts.size() == 1 && parts[0] == "all") return {};
    if (parts.empty() && text.find(',') == std::string::npos) return {};
    std::set<S32> all;
    auto wrong = [&](const std::string& part) { return BDError("\"" + part + "\" isn't the number of a " + what + ". Give numbers such as \"0,2-4\"."); };
    if (parts.empty()) throw wrong(text);
    for (const std::string& part : parts)
    {
        const size_t dash = part.find('-');
        const std::string from = part.substr(0, dash), to = dash == std::string::npos ? from : part.substr(dash + 1);
        for (const std::string& end : { from, to })
        {
            if (end.empty() || end.size() > 5 || end.find_first_not_of("0123456789") != std::string::npos) throw wrong(part);
        }
        const S32 a = std::stoi(from), b = std::stoi(to);
        for (S32 n : { a, b })
        {
            if (n < first || n > last) throw BDError("There is no " + what + " " + std::to_string(n) + ": they are " + std::to_string(first) + " to " + std::to_string(last) + ".");
        }
        for (S32 n = llmin(a, b); n <= llmax(a, b); ++n) all.insert(n);
    }
    return { all.begin(), all.end() };
}

std::array<F64, 3> BDWords::three(const std::string& text, const std::string& what)
{
    if (const auto all = threeOf(text)) return *all;
    throw BDError("`" + what + "` takes three numbers, such as \"128, 64, 23.5\".");
}

std::array<U8, 3> BDWords::color(const std::string& text)
{
    static const std::map<std::string, U32> NAMED{
        { "white", 0xffffff }, { "black", 0x000000 }, { "gray", 0x808080 }, { "grey", 0x808080 }, { "silver", 0xc0c0c0 }, { "red", 0xff0000 }, { "green", 0x008000 }, { "lime", 0x00ff00 },
        { "blue", 0x0000ff }, { "navy", 0x000080 }, { "yellow", 0xffff00 }, { "orange", 0xffa500 }, { "purple", 0x800080 }, { "magenta", 0xff00ff }, { "pink", 0xffc0cb }, { "cyan", 0x00ffff },
        { "teal", 0x008080 }, { "brown", 0xa52a2a }, { "maroon", 0x800000 }, { "olive", 0x808000 }, { "gold", 0xffd700 }, { "beige", 0xf5f5dc } };
    std::string t = text;
    LLStringUtil::trim(t);
    LLStringUtil::toLower(t);
    std::optional<U32> hex;
    if (const auto named = NAMED.find(t); named != NAMED.end()) hex = named->second;
    else
    {
        const std::string digits = !t.empty() && t[0] == '#' ? t.substr(1) : t;
        if (digits.size() == 6 && digits.find_first_not_of("0123456789abcdef") == std::string::npos) hex = static_cast<U32>(std::stoul(digits, nullptr, 16));
    }
    if (hex) return { static_cast<U8>(*hex >> 16), static_cast<U8>(*hex >> 8 & 255), static_cast<U8>(*hex & 255) };
    const auto all = threeOf(t);
    if (!all || std::any_of(all->begin(), all->end(), [](F64 n) { return n < 0 || n > 255; })) throw BDError("\"" + text + "\" isn't a color. Give \"#ff8800\", \"255, 136, 0\" or a plain name such as red.");
    return { static_cast<U8>(std::lround((*all)[0])), static_cast<U8>(std::lround((*all)[1])), static_cast<U8>(std::lround((*all)[2])) };
}

std::string BDWords::colorText(const std::array<U8, 3>& color) { return llformat("#%02x%02x%02x", color[0], color[1], color[2]); }

std::vector<BDWords::Step> BDWords::steps(const std::string& text)
{
    static const std::set<std::string> DIRECTIONS{ "forward", "back", "left", "right", "up", "down", "north", "south", "east", "west", "x", "y", "z" };
    static const std::map<std::string, F64> UNITS{ { "", 1 }, { "m", 1 }, { "cm", 0.01 }, { "mm", 0.001 } };
    const BDError wrong("\"" + text + "\" doesn't say which way and how far. Give for example \"up 0.5\" or \"forward 1 left 25cm\".");
    const auto parts = words(text);
    std::vector<Step> all;
    for (size_t i = 0; i < parts.size();)
    {
        std::string unit;
        const auto meters = i + 1 < parts.size() && DIRECTIONS.count(parts[i]) ? number(parts[i + 1], &unit) : std::nullopt;
        if (!meters) throw wrong;
        all.push_back({ parts[i], *meters });
        i += 2;
        if (unit.empty() && i < parts.size() && UNITS.count(parts[i])) unit = parts[i++];
        if (!UNITS.count(unit)) throw wrong;
        all.back().meters *= UNITS.at(unit);
    }
    if (all.empty()) throw wrong;
    return all;
}

BDWords::Turn BDWords::turn(const std::string& text)
{
    const auto parts = words(text);
    if (parts.size() == 1 && parts[0] == "around") return { 'u', 180 };
    if (parts.size() == 2)
    {
        const auto degrees = number(parts[1]);
        const std::string& way = parts[0];
        if (degrees && way == "left") return { 'u', *degrees };
        if (degrees && way == "right") return { 'u', -*degrees };
        if (degrees && (way == "x" || way == "y" || way == "z")) return { way[0], *degrees };
    }
    throw BDError("\"" + text + "\" doesn't say how to turn. Give \"left 90\", \"right 45\", \"around\" or \"x 15\".");
}

std::string BDWords::username(const std::string& name)
{
    std::string t = name;
    LLStringUtil::trim(t);
    if (!t.empty() && t.back() == ')') // a display name with the username behind it
    {
        const size_t open = t.rfind('(');
        t = open == std::string::npos ? "" : t.substr(open + 1, t.size() - open - 2);
    }
    if (t.empty() || t.front() == '.' || t.back() == '.') return "";
    const auto parts = words(t, ".");
    if (parts.empty() || parts.size() > 2) return "";
    for (const std::string& part : parts)
    {
        if (part.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_'") != std::string::npos) return "";
    }
    return parts.size() == 1 || parts[1] == "resident" ? parts[0] : parts[0] + "." + parts[1];
}

BDWords::Conversation BDWords::conversation(const std::string& key)
{
    if (key == "local") return { key, LLUUID::null };
    const size_t colon = key.find(':');
    const std::string kind = key.substr(0, colon), id = colon == std::string::npos ? "" : key.substr(colon + 1);
    if ((kind != "im" && kind != "group" && kind != "conf") || !LLUUID::validate(id) || LLUUID(id).isNull()) throw BDError("\"" + key + "\" isn't a conversation. Its key is \"local\", or as `conversations` gives it: \"im:UUID\", \"group:UUID\", \"conf:UUID\".");
    return { kind, LLUUID(id) };
}

BDWords::Spot BDWords::spot(const std::string& text)
{
    std::istringstream stream(text);
    std::vector<std::string> parts;
    for (std::string part; stream >> part;) parts.push_back(part);
    Spot spot;
    if (parts.size() >= 3)
    {
        const auto x = number(parts[parts.size() - 3]), y = number(parts[parts.size() - 2]), z = number(parts.back());
        if (x && y && z)
        {
            if (*x < 0.0 || *x > 256.0 || *y < 0.0 || *y > 256.0 || *z < 0.0 || *z > 4096.0) throw BDError("A spot in a region has x and y from 0 to 256, and z from 0 to 4096.");
            spot.has_position = true;
            spot.position = { *x, *y, *z };
            parts.resize(parts.size() - 3);
        }
    }
    for (const std::string& part : parts) spot.region += (spot.region.empty() ? "" : " ") + part;
    if (spot.region.empty()) throw BDError("Give a region's name, with or without x y z: \"Da Boom 128 128 25\".");
    return spot;
}

std::string BDWords::historyRegion(const std::string& title)
{
    std::string region = title;
    const size_t open = region.rfind(" (");
    if (open != std::string::npos && region.back() == ')' && threeOf(region.substr(open + 2, region.size() - open - 3))) region.resize(open);
    const size_t comma = region.rfind(',');
    if (comma != std::string::npos) region.erase(0, comma + 1);
    LLStringUtil::trim(region);
    // Second Life's region names have nothing else in them
    for (const char c : region) if (!LLStringOps::isAlnum(c) && c != ' ' && c != '-' && c != '\'') return "";
    return region;
}

std::optional<F32> BDWords::heading(const std::string& text, F32 now)
{
    static const std::map<std::string, F64> named{
        { "n", 0 }, { "ne", 45 }, { "e", 90 }, { "se", 135 }, { "s", 180 }, { "sw", 225 }, { "w", 270 }, { "nw", 315 },
        { "north", 0 }, { "northeast", 45 }, { "east", 90 }, { "southeast", 135 }, { "south", 180 }, { "southwest", 225 }, { "west", 270 }, { "northwest", 315 } };
    static const std::map<std::string, F64> turns{ { "left", -90 }, { "right", 90 }, { "around", 180 } };
    const auto parts = words(text);
    if (parts.size() != 1) return std::nullopt;
    F64 to = 0;
    if (const auto it = named.find(parts[0]); it != named.end()) to = it->second;
    else if (const auto turn = turns.find(parts[0]); turn != turns.end()) to = now + turn->second;
    else if (const auto n = number(parts[0])) to = *n;
    else return std::nullopt;
    to = std::fmod(to, 360.0);
    return static_cast<F32>(to < 0 ? to + 360.0 : to);
}
