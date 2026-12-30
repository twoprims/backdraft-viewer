/**
 * @file bdaccess.cpp
 * @brief Who may use the viewer: tokens, permissions and where a request comes from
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

#include "bdaccess.h"

#include "llstring.h"

#include <boost/json.hpp>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <algorithm>
#include <sstream>

namespace BDAccess
{
const std::vector<Name>& names()
{
    static const std::vector<Name> all{
        { BDPermission::Read, "read", "Read what's nearby" },
        { BDPermission::ReadChat, "read_chat", "Read chat" },
        { BDPermission::SendChat, "send_chat", "Send chat" },
        { BDPermission::Prompts, "prompts", "Answer prompts" },
        { BDPermission::Move, "move", "Move and touch things" },
        { BDPermission::SeeInventory, "inventory_read", "See inventory" },
        { BDPermission::Change, "inventory", "Change inventory and objects" },
        { BDPermission::Upload, "upload", "Upload" },
        { BDPermission::Social, "social", "People and groups" },
        { BDPermission::Land, "land", "Manage land" },
    };
    return all;
}

std::string toText(const BDPermissions& permissions)
{
    std::string text;
    for (const Name& name : names())
    {
        if (permissions.count(name.permission)) text += (text.empty() ? "" : ",") + name.id;
    }
    return text;
}

BDPermissions fromText(const std::string& text)
{
    BDPermissions found;
    std::istringstream parts(text);
    for (std::string part; std::getline(parts, part, ',');)
    {
        part.erase(0, part.find_first_not_of(' '));
        part.erase(part.find_last_not_of(' ') + 1);
        for (const Name& name : names())
        {
            // "inventory" is its name for programs, "change" what the code calls it
            if (name.id == part || (part == "change" && name.permission == BDPermission::Change)) found.insert(name.permission);
        }
    }
    return found;
}

std::string newToken()
{
    unsigned char bytes[32];
    if (RAND_bytes(bytes, sizeof(bytes)) != 1) return "";
    static const char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string token = "bd_";
    U32 bits = 0;
    int have = 0;
    for (unsigned char byte : bytes)
    {
        bits = (bits << 8) | byte;
        for (have += 8; have >= 6; have -= 6) token += LETTERS[(bits >> (have - 6)) & 63];
    }
    token += LETTERS[(bits << (6 - have)) & 63];
    OPENSSL_cleanse(bytes, sizeof(bytes));
    return token;
}

std::string fingerprint(const std::string& token)
{
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int size = 0;
    if (EVP_Digest(token.data(), token.size(), hash, &size, EVP_sha256(), nullptr) != 1) return "";
    std::string text;
    for (unsigned int i = 0; i < size; ++i)
    {
        text += "0123456789abcdef"[hash[i] >> 4];
        text += "0123456789abcdef"[hash[i] & 15];
    }
    return text;
}

const std::vector<std::string>& commands()
{
    static const std::vector<std::string> all{
        "status", "events", "nearby_objects", "object_info", "object_contents", "read_object_text", "write_object_text", "set_script_running", "reset_script",
        "set_object_item_properties", "copy_to_object", "copy_from_object", "delete_from_object", "list_folder", "find_items", "pending", "answer", "touch_object",
        "read_text", "write_notecard", "write_script", "make_folder", "make_item", "rename", "move", "copy", "link", "delete", "set_properties", "wearing", "wear", "take_off",
        "object_parts", "set_object_faces", "move_object", "edit_object", "make_box", "rez_object", "take_object", "delete_object", "return_object", "link_objects", "unlink_object", "sit_on_object",
        "upload",
        "conversations", "read_chat", "chat_members", "say", "send", "send_im", "send_group", "typing", "start_conference", "join_group_chat", "close_conversation",
        "nearby", "friends", "find_person", "profile", "outfit", "blocked", "give", "offer_teleport", "request_teleport", "offer_friendship", "end_friendship", "friend_rights", "block", "block_object", "unblock",
        "update_profile", "save_pick", "delete_pick",
        "groups", "find_group", "group_info", "group_members", "group_roles", "group_notices", "read_notice", "take_notice_attachment", "send_notice", "group_options", "set_group_tag",
        "leave_group", "invite_to_group", "join_group", "set_charter", "save_role", "delete_role",
        "teleport", "stand", "face", "walk", "gestures", "run_gesture", "set_gesture", "play_animation", "stop_animation",
        "find_place", "place", "places", "parcel", "set_home", "make_landmark",
        "land", "set_land", "land_list", "return_land_objects", "stream", "play_stream",
        "hud_parts", "touch_hud", "view_hud_face", "view_texture", "view_object_texture", "notecard_items", "copy_from_notecard", "reorder_layer",
        "contact_sets", "edit_contact_set", "contact_set_people", "nickname", "rlv",
    };
    return all;
}

bool mayExist(const std::string& command)
{
    return std::find(commands().begin(), commands().end(), command) != commands().end();
}

std::string logLine(const std::string& text)
{
    constexpr size_t LONGEST = 300;
    std::string line = text;
    if (line.size() > LONGEST)
    {
        size_t cut = LONGEST;
        while (cut > 0 && (static_cast<unsigned char>(line[cut]) & 0xC0) == 0x80) --cut; // not inside a character
        line = line.substr(0, cut) + "...";
    }
    for (char& c : line)
    {
        if (static_cast<unsigned char>(c) < ' ' || c == '\x7F') c = ' ';
    }
    return line;
}

std::string failBody(const std::string& error)
{
    return boost::json::serialize(boost::json::object{ { "ok", false }, { "error", error } });
}

std::optional<BDResponse> refuse(const BDRequest& request, const std::string& wanted, U16 port)
{
    auto header = [&](const char* name) { auto it = request.headers.find(name); return it == request.headers.end() ? std::string() : it->second; };

    // A web page can reach this computer through a name of its own, but that name is then the host.
    std::string host = header("host");
    LLStringUtil::toLower(host);
    const std::string at = ":" + std::to_string(port);
    if (host != "127.0.0.1" + at && host != "localhost" + at)
        return BDResponse{ 403, failBody("Only programs on this computer may use Backdraft (Host must be 127.0.0.1" + at + ")."), {} };
    if (request.headers.count("origin"))
        return BDResponse{ 403, failBody("Web pages can't use Backdraft."), {} };

    std::string token = header("authorization"), scheme = token.substr(0, 7);
    LLStringUtil::toLower(scheme);
    token = scheme == "bearer " ? token.substr(7) : "";
    const std::string print = fingerprint(token);
    if (token.empty() || wanted.empty() || print.size() != wanted.size() || CRYPTO_memcmp(print.data(), wanted.data(), print.size()) != 0)
    {
        return BDResponse{ 401, failBody(token.empty() ? "A token is needed: Authorization: Bearer <the token from Preferences>."
                                                       : "That token isn't valid for the avatar that is logged in."),
                           { { "WWW-Authenticate", "Bearer realm=\"Backdraft\"" } } };
    }
    return {};
}
}
