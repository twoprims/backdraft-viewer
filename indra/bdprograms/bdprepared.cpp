/**
 * @file bdprepared.cpp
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

#include "linden_common.h"

#include "bdprepared.h"

#include "bdcommand.h"

#include "llsdjson.h"
#include "llsdutil.h"
#include "llstring.h"

#include <boost/json.hpp>

#include <cmath>
#include <set>

namespace
{
/// A name of a file in the folder itself, and nothing that leads out of it.
std::string plain(const LLSD& value, const std::string& of)
{
    const std::string name = value.asString();
    const std::string safe = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-";
    if (!value.isString() || name.empty() || name[0] == '.' || name.find_first_not_of(safe) != std::string::npos) throw BDError("upload.json doesn't name a file in its own folder for " + of + ".");
    return name;
}
}

std::vector<BDPrepared::File> BDPrepared::read(const std::string& text)
{
    boost::system::error_code failed;
    const boost::json::value parsed = boost::json::parse(text, failed);
    if (failed || !parsed.is_object()) throw BDError("upload.json can't be read.");
    const LLSD all = LlsdFromJson(parsed);
    if (all["format"].asInteger() != 1) throw BDError("upload.json is in a format that Backdraft doesn't know.");
    const LLSD& list = all["files"];
    if (!list.isArray() || list.size() == 0) throw BDError("upload.json lists no files.");
    if (list.size() > static_cast<size_t>(MOST)) throw BDError("Those are " + std::to_string(list.size()) + " files. At most " + std::to_string(MOST) + " go at once.");

    static const std::set<std::string> KINDS{ "texture", "sound", "animation", "mesh", "material" };
    std::vector<File> files;
    for (const LLSD& one : llsd::inArray(list))
    {
        const std::string of = "file " + std::to_string(files.size() + 1);
        if (!one.isMap()) throw BDError("upload.json says nothing about " + of + ".");
        File f;
        f.name = one["name"].asString();
        f.kind = one["kind"].asString();
        f.refused = one["refused"].asString();
        f.width = one["width"].asInteger();
        f.height = one["height"].asInteger();
        f.told = one;
        for (const char* ours : { "name", "kind", "data", "price_data", "textures", "refused" }) f.told.erase(ours);
        if (f.refused.empty())
        {
            if (!KINDS.count(f.kind)) throw BDError("upload.json gives no kind that Backdraft uploads for " + of + ".");
            f.data = plain(one["data"], of);
            if (f.kind == "texture" && (f.width < 1 || f.height < 1 || f.width > 8192 || f.height > 8192)) throw BDError("upload.json doesn't say how large " + of + " is.");
            if (f.kind == "material")
            {
                for (const LLSD& use : llsd::inArray(one["textures"]))
                {
                    const Use u{ use["file"].isInteger() ? use["file"].asInteger() : -1, use["stand_in"].asString() };
                    if (u.file < 0 || u.file >= static_cast<S32>(files.size()) || (files[u.file].kind != "texture" && files[u.file].refused.empty()) || !LLUUID::validate(u.stand_in)) throw BDError("upload.json doesn't say well which textures " + of + " uses.");
                    if (!files[u.file].refused.empty()) f.refused = "its texture can't be uploaded: " + files[u.file].refused;
                    f.uses.push_back(u);
                }
            }
        }
        files.push_back(std::move(f));
    }
    return files;
}

std::optional<std::pair<S32, S32>> BDPrepared::sizeOf(const std::string& bytes)
{
    // The size comes first of all in a codestream: the marker, 2 bytes of length, 2 of what it needs, then 4 bytes for each number
    if (!looksLike("texture", bytes) || bytes.size() < 24) return std::nullopt;
    const auto number = [&](size_t at)
    {
        S64 n = 0;
        for (size_t i = 0; i < 4; ++i) n = n << 8 | static_cast<unsigned char>(bytes[at + i]);
        return n;
    };
    const S64 width = number(8) - number(16), height = number(12) - number(20);
    if (width < 1 || height < 1 || width > S32_MAX || height > S32_MAX) return std::nullopt;
    return std::make_pair(static_cast<S32>(width), static_cast<S32>(height));
}

LLSD BDPrepared::toPrice(const LLSD& whole)
{
    LLSD asked = whole;
    asked.erase("texture_info");
    if (whole["texture_list"].size() == 0) return asked;
    LLSD empty = LLSD::emptyArray(), sizes = LLSD::emptyArray();
    for (const LLSD& texture : llsd::inArray(whole["texture_list"]))
    {
        const LLSD::Binary& bytes = texture.asBinary();
        const auto size = sizeOf(std::string(bytes.begin(), bytes.begin() + std::min<size_t>(bytes.size(), 64)));
        if (!size) throw BDError("One of its textures isn't as Second Life takes it.");
        empty.append(LLSD(LLSD::Binary()));
        sizes.append(LLSD().with("width", size->first).with("height", size->second));
    }
    asked["texture_list"] = empty;
    asked["texture_info"] = sizes;
    return asked;
}

bool BDPrepared::looksLike(const std::string& kind, const std::string& bytes)
{
    auto begins = [&](const std::string& with) { return bytes.compare(0, with.size(), with) == 0; };
    if (kind == "texture") return begins("\xff\x4f\xff\x51"); // a JPEG 2000 codestream
    if (kind == "sound") return begins("OggS");
    if (kind == "animation") return begins(std::string("\x01\x00\x00\x00", 4)); // version 1.0
    return !bytes.empty();
}

std::string BDPrepared::withTextures(std::string text, const std::map<std::string, LLUUID>& textures)
{
    for (const auto& [stand_in, real] : textures)
    {
        if (real.isNull()) throw BDError("One of its textures has no UUID.");
        size_t at = text.find(stand_in);
        if (stand_in.empty() || at == std::string::npos) throw BDError("Its text doesn't name one of its textures.");
        for (; at != std::string::npos; at = text.find(stand_in, at + UUID_STR_LENGTH - 1)) text.replace(at, stand_in.size(), real.asString());
    }
    return text;
}

std::optional<std::string> BDPrepared::mayNotSend(const LLSD& answer, bool must_say)
{
    if (!answer.has("upload_price"))
    {
        if (must_say) return "Second Life didn't say what it costs, so it wasn't uploaded.";
        return std::nullopt;
    }
    const LLSD& price = answer["upload_price"];
    F64 number = -1;
    const bool known = price.isInteger() || price.isReal() || (price.isString() && LLStringUtil::convertToF64(price.asString(), number));
    if (!price.isString()) number = price.asReal();
    if (known && number == 0.0) return std::nullopt;
    if (known && number > 0.0) return "It costs L$" + (number == std::floor(number) ? std::to_string(static_cast<S64>(number)) : std::to_string(number)) + ". Programs only upload what is free, so it wasn't uploaded.";
    return "Second Life's price for it can't be read, so it wasn't uploaded.";
}

std::optional<std::string> BDPrepared::refusal(const LLSD& answer)
{
    const std::string state = answer["state"].asString();
    if (!answer.has("error") && state != "error" && state != "failure") return std::nullopt;
    const LLSD& error = answer["error"];
    std::string why = error.isMap() ? error["message"].asString() : "";
    if (why.empty()) why = answer["message"].asString();
    if (why.empty() && error.isString()) why = error.asString();
    if (why.empty()) why = "Second Life refused it";
    if (error.isMap() && error["errors"].isArray() && error["errors"].size() > 0)
    {
        const std::string detail = error["errors"][0]["message"].asString();
        if (!detail.empty() && detail != why) why += " (" + detail + ")";
    }
    return why;
}
