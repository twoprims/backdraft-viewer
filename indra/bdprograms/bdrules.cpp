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

#include <set>
#include <regex>
#include <algorithm>
#include <cmath>
#include <sstream>

bool BDRules::sameSender(const std::string& listed, const std::string& answered)
{
    const auto plain = [](std::string name)
    {
        LLStringUtil::toLower(name);
        if (const auto space = name.find(' '); space != std::string::npos) name[space] = '.';
        if (const auto end = name.rfind(".resident"); end != std::string::npos && end + 9 == name.size()) name.erase(end);
        return name;
    };
    return LLUUID::validate(answered) || plain(listed) == plain(answered);
}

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

bool BDRules::matches(const std::string& text, const std::string& query)
{
    std::string name = text, wanted = query;
    LLStringUtil::toLower(name);
    LLStringUtil::toLower(wanted);
    if (wanted.find_first_of("*?") == std::string::npos)
    {
        std::istringstream words(wanted);
        bool any = false;
        for (std::string word; words >> word; any = true)
        {
            if (name.find(word) == std::string::npos) return false;
        }
        return any;
    }
    // On a mismatch, only the last star has to take one more character.
    size_t n = 0, w = 0, star = std::string::npos, from = 0;
    while (n < name.size())
    {
        if (w < wanted.size() && wanted[w] == '*') { star = w++; from = n; }
        else if (w < wanted.size() && (wanted[w] == '?' || wanted[w] == name[n])) { ++w; ++n; }
        else if (star != std::string::npos) { w = star + 1; n = ++from; }
        else return false;
    }
    while (w < wanted.size() && wanted[w] == '*') ++w;
    return w == wanted.size();
}

std::optional<std::string> BDRules::mayNotRead(bool script, bool copy, bool modify, bool rlv_stops_it)
{
    if (rlv_stops_it) return "RLV doesn't allow reading it now.";
    if (script && !(copy && modify)) return "Reading a script takes copy and modify permission.";
    if (!copy) return "Reading a notecard takes copy permission.";
    return std::nullopt;
}

bool BDRules::moves(const std::string& name, bool may_copy, bool may_move, bool allow_move)
{
    if (may_copy) return false;
    if (!may_move) throw BDError("\"" + name + "\" can't be copied, and it can't be moved either.");
    if (!allow_move) throw BDError("\"" + name + "\" can't be copied, so it would move and leave where it is now. Use allow_move if that is meant.");
    return true;
}

std::optional<std::string> BDRules::mayNotGive(const Next& wanted, const Next& yours)
{
    const char* over = wanted.copy && !yours.copy ? "copy" : wanted.modify && !yours.modify ? "modify" : wanted.transfer && !yours.transfer ? "transfer" : nullptr;
    if (over) return std::string("The next owner can't get ") + over + ": the item doesn't allow it.";
    if (!wanted.copy && !wanted.transfer) return "What the next owner can't copy has to stay transferable.";
    return std::nullopt;
}

std::optional<std::string> BDRules::mayNotReplace(const std::string& new_text, size_t embedded)
{
    // Each stands in the text as one character, from U+100000 on.
    std::set<size_t> found;
    for (size_t i = 0; i + 3 < new_text.size(); ++i)
    {
        if (static_cast<unsigned char>(new_text[i]) != 0xF4) continue;
        const size_t index = ((new_text[i + 1] & 0x3F) << 12 | (new_text[i + 2] & 0x3F) << 6 | (new_text[i + 3] & 0x3F));
        if (index >= embedded) return "The new text has the character of an embedded item that isn't in the notecard.";
        found.insert(index);
    }
    if (found.size() == embedded) return std::nullopt;
    return "The notecard holds " + std::to_string(embedded) + " embedded items, and the new text leaves out " + std::to_string(embedded - found.size()) + ". Keep their characters from read_object_text.";
}

std::string BDRules::compileError(const std::string& as_sent)
{
    const std::string raw = as_sent.substr(0, as_sent.find_last_not_of(" \r\n\t") + 1);
    static const std::regex LSL(R"(\((\d{1,8}), (\d{1,8})\) : ([^:]+) : ([\s\S]+))"), LUA(R"([^:]*:(\d{1,8}):\s*([\s\S]*))");
    std::smatch m;
    if (std::regex_match(raw, m, LSL))
    {
        return "line " + std::to_string(std::stoi(m[1]) + 1) + ", column " + std::to_string(std::stoi(m[2]) + 1) + ": " + (m[3] == "ERROR" ? "" : m[3].str() + ": ") + m[4].str();
    }
    if (std::regex_match(raw, m, LUA)) return "line " + m[1].str() + ": " + m[2].str();
    return raw;
}

bool BDRules::refusesRez(const std::string& alert)
{
    static const std::regex NO(R"(\b(can't|can not|cannot|could not|couldn't|don't allow|not currently allowed|unable|failed|insufficient)\b)", std::regex::icase),
        DOING(R"(\b(rez|create|place|build)\b)", std::regex::icase), OBJECT(R"(\bobjects?\b)", std::regex::icase);
    return std::regex_search(alert, NO) && std::regex_search(alert, DOING) && std::regex_search(alert, OBJECT);
}

std::string BDRules::backupName(const std::string& time, const std::string& object, const std::string& item, const LLUUID& id, bool script)
{
    auto safe = [](const std::string& name)
    {
        std::string s = name.empty() ? "unnamed" : name.substr(0, 48);
        for (char& c : s)
        {
            if (!(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && !(c >= '0' && c <= '9') && c != ' ' && c != '-' && c != '.') c = '_';
        }
        return s;
    };
    return time + " " + safe(object) + " - " + safe(item) + " " + id.asString().substr(0, 8) + (script ? ".lsl" : ".txt");
}

S32 BDRules::point(const std::map<S32, std::string>& points, const std::string& wanted)
{
    auto plain = [](std::string name)
    {
        std::replace(name.begin(), name.end(), '_', ' ');
        LLStringUtil::trim(name);
        LLStringUtil::toLower(name);
        return name;
    };
    std::string name = plain(wanted);
    if (!name.empty() && name.size() < 4 && std::all_of(name.begin(), name.end(), [](char c) { return c >= '0' && c <= '9'; }))
    {
        const S32 number = std::stoi(name);
        return points.count(number) ? number : 0;
    }
    if (name.compare(0, 4, "hud ") == 0) name = name.substr(4);
    for (const auto& [number, called] : points)
    {
        if (plain(called) == name) return number;
    }
    return 0;
}

std::string BDRules::added(const std::string& text, const std::string& more)
{
    return text + (text.empty() || text.back() == '\n' ? "" : "\n") + more;
}

std::vector<BDRules::Thing> BDRules::missing(const std::vector<Thing>& from, const std::vector<Thing>& in)
{
    std::vector<Thing> gone;
    for (const Thing& thing : from)
    {
        if (std::none_of(in.begin(), in.end(), [&](const Thing& other) { return other.id == thing.id; })) gone.push_back(thing);
    }
    return gone;
}

std::string BDRules::hears(F32 distance) { return distance <= 10.f ? "whisper" : distance <= 20.f ? "talk" : distance <= 100.f ? "shout" : "no"; }

S32 BDRules::moved(const std::string& move, S32 now, S32 count)
{
    std::string word = move;
    LLStringUtil::toLower(word);
    if (word == "up") return std::max(now - 1, 0);
    if (word == "down") return std::min(now + 1, count - 1);
    if (word == "top") return 0;
    if (word == "bottom") return count - 1;
    const bool number = !word.empty() && word.size() < 6 && word.find_first_not_of("0123456789") == std::string::npos;
    const S32 place = number ? std::stoi(word) : 0;
    if (place < 1 || place > count) throw BDError("Say up, down, top, bottom or a place from 1 to " + std::to_string(count) + ".");
    return place - 1;
}

std::pair<F64, F64> BDRules::toPicture(const Laid& laid, F64 s, F64 t)
{
    // About the middle: turned, then repeated, then moved, as the viewer draws it
    s -= 0.5;
    t -= 0.5;
    const F64 c = std::cos(laid.angle), n = std::sin(laid.angle);
    return { (s * c + t * n) * laid.repeat_s + laid.offset_s + 0.5, (t * c - s * n) * laid.repeat_t + laid.offset_t + 0.5 };
}

std::optional<std::pair<F64, F64>> BDRules::toFace(const Laid& laid, F64 u, F64 v)
{
    if (std::abs(laid.repeat_s) < 1e-6 || std::abs(laid.repeat_t) < 1e-6) return std::nullopt;
    const F64 c = std::cos(laid.angle), n = std::sin(laid.angle), a = u - 0.5 - laid.offset_s, b = v - 0.5 - laid.offset_t;
    // Half the diagonal of the face reaches this far in repeats
    const F64 far_s = std::min(std::abs(laid.repeat_s), 100.0) * 0.7072, far_t = std::min(std::abs(laid.repeat_t), 100.0) * 0.7072;
    std::optional<std::pair<F64, F64>> best;
    F64 nearest = 0;
    for (F64 i = std::ceil(-far_s - a); i <= far_s - a; ++i)
    {
        for (F64 j = std::ceil(-far_t - b); j <= far_t - b; ++j)
        {
            const F64 x = (a + i) / laid.repeat_s, y = (b + j) / laid.repeat_t;
            const F64 s = x * c - y * n, t = x * n + y * c, away = s * s + t * t;
            if (std::abs(s) > 0.5 + 1e-9 || std::abs(t) > 0.5 + 1e-9 || (best && away >= nearest)) continue;
            best = { std::clamp(s + 0.5, 0.0, 1.0), std::clamp(t + 0.5, 0.0, 1.0) };
            nearest = away;
        }
    }
    return best;
}
