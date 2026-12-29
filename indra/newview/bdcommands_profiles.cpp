/**
 * @file bdcommands_profiles.cpp
 * @brief Programs: profiles and picks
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

#include "llviewerprecompiledheaders.h"

#include "bdcommands.h"

#include "bdpeople.h"
#include "bdquestions.h"
#include "bdrules.h"

#include "llagent.h"
#include "llagentpicksinfo.h"
#include "llavatarpropertiesprocessor.h"
#include "llcorehttputil.h"
#include "lleventcoro.h"
#include "llinventorymodel.h"
#include "llparcel.h"
#include "llviewerinventory.h"
#include "llviewerparcelmgr.h"
#include "rlvactions.h"

namespace
{
using Adapter = LLCoreHttpUtil::HttpCoroutineAdapter;

LLSD call(const LLUUID& who, const LLSD* change)
{
    const std::string url = gAgent.getRegionCapability("AgentProfile");
    if (url.empty()) throw BDError("This region doesn't offer profiles now. Try again in a moment.");
    Adapter::ptr_t adapter = std::make_shared<Adapter>("BDProfiles", LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCore::HttpOptions::ptr_t options = std::make_shared<LLCore::HttpOptions>();
    options->setFollowRedirects(true);
    options->setTimeout(30);
    const LLCore::HttpRequest::ptr_t request = std::make_shared<LLCore::HttpRequest>();
    const std::string address = url + "/" + who.asString();
    const LLSD answer = change ? adapter->putAndSuspend(request, address, *change, options) : adapter->getAndSuspend(request, address, options);
    if (!Adapter::getStatusFromLLSD(answer[Adapter::HTTP_RESULTS])) throw BDError(change ? "Second Life didn't save the profile." : "Second Life didn't answer about that profile.");
    if (!change && answer["id"].asUUID() != who) throw BDError("Second Life has no profile for them.");
    return answer;
}

LLSD read(const LLUUID& who) { return call(who, nullptr); }

LLSD orNull(const LLUUID& id) { return id.isNull() ? LLSD() : LLSD(id); }

LLSD profile(const LLSD& args)
{
    const LLUUID who = args.has("who") ? BDPeople::find(args["who"].asString()) : gAgent.getID();
    if (who != gAgent.getID() && !RlvActions::canShowName(RlvActions::SNC_DEFAULT, who)) throw BDError("RLV hides who that is.");
    const LLSD p = read(who);
    LLSD a;
    BDPeople::describe(a, who, "", true);
    if (!p["hide_age"].asBoolean()) a["born"] = p["member_since"].asDate().toHTTPDateString("%Y-%m-%d");
    if (p["partner_id"].asUUID().notNull()) BDPeople::describe(a, p["partner_id"].asUUID(), "partner_", true);
    a["about"] = p["sl_about_text"];
    a["first_life"] = p["fl_about_text"];
    a["image"] = orNull(p["sl_image_id"].asUUID());
    a["first_life_image"] = orNull(p["fl_image_id"].asUUID());
    if (who == gAgent.getID()) a["in_search"] = p["allow_publish"].asBoolean();
    LLSD groups = LLSD::emptyArray(), picks = LLSD::emptyArray();
    for (const LLSD& g : llsd::inArray(p["groups"])) groups.append(LLSD().with("id", g["id"]).with("name", g["name"]));
    for (const LLSD& k : llsd::inArray(p["picks"])) picks.append(LLSD().with("id", k["id"]).with("name", k["name"]));
    return a.with("groups", groups).with("picks", picks);
}

/// The asset of a picture that everybody may see and copy, or null for "none".
LLUUID picture(const LLSD& wanted)
{
    if (LLStringUtil::compareInsensitive(wanted.asString(), "none") == 0) return LLUUID::null;
    BDCommands::mayLookInInventory();
    const LLUUID id = BDCommands::findInventory(wanted.asString(), false);
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    if (!item || item->getActualType() != LLAssetType::AT_TEXTURE) throw BDError("A picture has to be a texture or snapshot in the inventory.");
    if (!item->checkPermissionsSet(PERM_ITEM_UNRESTRICTED)) throw BDError("\"" + item->getName() + "\" has to be full permission for a profile.");
    if (item->getAssetUUID().isNull()) throw BDError("The viewer doesn't know that picture's UUID.");
    return item->getAssetUUID();
}

LLSD updateProfile(const LLSD& args)
{
    LLSD change;
    for (const auto& [name, field] : { std::pair<const char*, const char*>{ "about", "sl_about_text" }, { "first_life", "fl_about_text" } })
    {
        if (!args.has(name)) continue;
        if (args[name].asString().size() > 65000) throw BDError(std::string("`") + name + "` is too long: at most 65000 bytes.");
        change[field] = args[name];
    }
    if (args.has("image")) change["sl_image_id"] = picture(args["image"]);
    if (args.has("first_life_image")) change["fl_image_id"] = picture(args["first_life_image"]);
    if (args.has("in_search")) change["allow_publish"] = args["in_search"].asBoolean();
    if (!change.isDefined()) throw BDError("Say what to change.");
    const LLSD old = read(gAgent.getID());
    LLSD before;
    for (const auto& [name, field] : { std::pair<const char*, const char*>{ "about", "sl_about_text" }, { "first_life", "fl_about_text" }, { "image", "sl_image_id" }, { "first_life_image", "fl_image_id" }, { "in_search", "allow_publish" } })
        if (change.has(field)) before[name] = old[field];
    BDCommands::mustBeOn();
    call(gAgent.getID(), &change);
    const LLSD now = read(gAgent.getID());
    std::string wrong;
    for (const auto& [field, value] : llsd::inMap(change))
    {
        const bool same = value.isUUID() ? now[field].asUUID() == value.asUUID() : value.isBoolean() ? now[field].asBoolean() == value.asBoolean() : now[field].asString() == value.asString();
        if (!same) wrong += (wrong.empty() ? "" : ", ") + field;
    }
    if (!wrong.empty()) throw BDError("Saved, but Second Life shows something else for: " + wrong + ". It may need a moment. Look at `profile`.");
    return LLSD().with("before", before).with("said", "changed the profile");
}

struct PickWaiter : LLAvatarPropertiesObserver
{
    PickWaiter() { LLAvatarPropertiesProcessor::getInstance()->addObserver(gAgent.getID(), this); }
    ~PickWaiter() override { LLAvatarPropertiesProcessor::getInstance()->removeObserver(gAgent.getID(), this); }
    void processProperties(void* data, EAvatarProcessorType type) override
    {
        if (type != APT_PICK_INFO || !data) return;
        const LLPickData& got = *static_cast<const LLPickData*>(data);
        if (got.pick_id == wanted) pick = got;
    }
    LLUUID wanted;
    std::optional<LLPickData> pick;
};

LLPickData readPick(const LLUUID& id)
{
    PickWaiter waiter;
    waiter.wanted = id;
    LLAvatarPropertiesProcessor::getInstance()->sendPickInfoRequest(gAgent.getID(), id);
    for (int i = 0; i < 60 && !waiter.pick; ++i) llcoro::suspendUntilTimeout(0.25f);
    if (!waiter.pick) throw BDError("Second Life didn't answer about that pick.");
    return *waiter.pick;
}

LLUUID findPick(const std::string& wanted, size_t* how_many = nullptr)
{
    std::vector<BDRules::Thing> picks;
    const LLSD p = read(gAgent.getID());
    for (const LLSD& k : llsd::inArray(p["picks"])) picks.push_back({ k["id"].asUUID(), k["name"].asString() });
    if (how_many) *how_many = picks.size();
    return wanted.empty() ? LLUUID::null : BDRules::pick(picks, wanted, "pick in the avatar's profile");
}

LLSD savePick(const LLSD& args)
{
    if (args["name"].asString().size() > 63) throw BDError("The name is too long: at most 63 bytes.");
    if (args["description"].asString().size() > 1023) throw BDError("The description is too long: at most 1023 bytes.");
    size_t how_many = 0;
    const bool is_new = !args.has("pick");
    if (!is_new && args["pick"].asString().empty()) throw BDError("`pick` is empty. Leave it out to make a new one.");
    const LLUUID id = findPick(args["pick"].asString(), &how_many);
    LLPickData pick;
    LLSD before;
    if (is_new)
    {
        if (static_cast<S32>(how_many) >= LLAgentPicksInfo::getMaxNumberOfPicks()) throw BDError("The profile is full: " + std::to_string(how_many) + " picks.");
        if (!RlvActions::canShowLocation()) throw BDError("RLV hides where the avatar is.");
        const LLParcel* parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
        pick.pick_id.generate();
        pick.name = parcel ? parcel->getName().substr(0, 63) : "";
        pick.desc = parcel ? utf8str_truncate(parcel->getDesc(), 1023) : "";
        pick.snapshot_id = parcel ? parcel->getSnapshotID() : LLUUID::null;
        pick.pos_global = gAgent.getPositionGlobal();
    }
    else
    {
        pick = readPick(id);
        before = LLSD().with("name", pick.name).with("description", pick.desc).with("snapshot", orNull(pick.snapshot_id));
    }
    if (args.has("name")) pick.name = args["name"].asString();
    if (args.has("description")) pick.desc = args["description"].asString();
    if (args.has("snapshot")) pick.snapshot_id = picture(args["snapshot"]);
    if (pick.name.empty()) throw BDError("The pick needs a name.");
    pick.agent_id = gAgent.getID();
    pick.creator_id = gAgent.getID();
    pick.session_id = gAgent.getSessionID();
    pick.top_pick = false;
    pick.sort_order = 0;
    pick.enabled = true;
    BDCommands::mustBeOn();
    LLAvatarPropertiesProcessor::getInstance()->sendPickInfoUpdate(&pick);
    llcoro::suspendUntilTimeout(1.f);
    const LLPickData now = readPick(pick.pick_id);
    if (now.name != pick.name || now.desc != pick.desc || now.snapshot_id != pick.snapshot_id) throw BDError("Sent, but Second Life shows something else. Look at `profile` in a moment.");
    LLSD a = LLSD().with("pick", pick.pick_id).with("name", pick.name).with("said", is_new ? "made the pick" : "changed the pick");
    if (!is_new) a["before"] = before;
    return a;
}

LLSD deletePick(const LLSD& args, const BDContext& context)
{
    const LLUUID id = findPick(args["pick"].asString());
    if (id.isNull()) throw BDError("Say which pick.");
    const LLPickData old = readPick(id);
    if (auto answer = BDCommands::askPerson(context, "delete_pick", "A program wants to delete the pick " + BDQuestions::quoted(old.name) + " from your profile.\n\nIt can't be brought back."))
        return *answer;
    BDCommands::mustBeOn();
    LLAvatarPropertiesProcessor::getInstance()->sendPickDelete(id);
    for (int i = 0; i < 5; ++i)
    {
        llcoro::suspendUntilTimeout(1.f);
        const LLSD p = read(gAgent.getID());
        bool there = false;
        for (const LLSD& k : llsd::inArray(p["picks"])) there = there || k["id"].asUUID() == id;
        if (!there) return LLSD().with("before", LLSD().with("name", old.name).with("description", old.desc).with("snapshot", orNull(old.snapshot_id))).with("said", "deleted the pick");
    }
    throw BDError("Second Life still shows the pick. Look at `profile` in a moment.");
}
}

std::vector<BDCommand> BDCommands::profiles()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, auto run)
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission == BDPermission::Social;
        c.worldText = true; // a pick's old text may come from the land
        c.queued = c.name != "delete_pick"; // others needn't wait for the person
        if constexpr (std::is_invocable_v<decltype(run), const LLSD&, const BDContext&>) c.run = run;
        else c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const char* PICTURE = "A full-permission texture or snapshot in the inventory (path or UUID), or \"none\".";
    return {
        make("profile", BDPermission::Read, "Someone's profile: about, first life, partner, pictures (texture UUIDs), groups and picks.", { { "who", "string", "Their UUID or whole username (default: the avatar itself)." } }, profile),
        make("update_profile", BDPermission::Social, "Changes the avatar's own profile, which everybody can read. Only what is given changes.", {
            { "about", "string", "The About text." }, { "first_life", "string", "The First Life text." }, { "image", "string", PICTURE }, { "first_life_image", "string", PICTURE }, { "in_search", "boolean", "Show the profile in search." } }, updateProfile),
        make("save_pick", BDPermission::Social, "Makes a pick of the place where the avatar is, or changes one, whose place stays.", {
            { "pick", "string", "The pick to change, by name or UUID. Without it, a new one." }, { "name", "string", "Its name (a new one: the parcel's)." }, { "description", "string", "Its text (a new one: the parcel's)." }, { "snapshot", "string", PICTURE } }, savePick),
        make("delete_pick", BDPermission::Social, "Deletes a pick from the avatar's own profile. It can't be brought back. A box in Backdraft asks the person first. If the answer says waiting, call it again in the same way.", { { "pick", "string", "Its name or UUID.", true } }, deletePick),
    };
}
