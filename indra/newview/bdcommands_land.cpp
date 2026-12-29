/**
 * @file bdcommands_land.cpp
 * @brief Programs: the land the avatar is on, and its music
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

#include "bdland.h"
#include "bdobjects.h"
#include "bdpeople.h"
#include "bdquestions.h"
#include "bdwait.h"

#include "llagent.h"
#include "llaudioengine.h"
#include "llregionflags.h"
#include "llviewercontrol.h"
#include "llvieweraudio.h"
#include "llviewermedia.h"
#include "llviewerparcelmedia.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "message.h"
#include "rlvactions.h"
#include "roles_constants.h"

namespace
{
std::string timeText(F64 seconds) { return LLDate(seconds).asString(); }

struct Rights
{
    bool identity, group, options, search, landing, media, allowed, banned, own_objects, group_objects, other_objects;
    bool returns() const { return own_objects || group_objects || other_objects; }
};

/// As the viewer's About Land decides them. The region checks again.
Rights rightsOn(const LLParcel* p)
{
    const auto may = [p](U64 power) { return LLViewerParcelMgr::isParcelModifiableByAgent(p, power); };
    const LLViewerRegion* region = gAgent.getRegion();
    Rights r{};
    r.identity = may(GP_LAND_CHANGE_IDENTITY);
    r.group = may(GP_NO_POWERS) && !p->getIsGroupOwned();
    r.options = may(GP_LAND_OPTIONS);
    r.search = may(GP_LAND_FIND_PLACES) && region && !region->getRegionFlag(REGION_FLAGS_BLOCK_PARCEL_SEARCH);
    r.landing = may(GP_LAND_SET_LANDING_POINT);
    r.media = may(GP_LAND_CHANGE_MEDIA);
    r.allowed = may(GP_LAND_MANAGE_ALLOWED) && p->getRegionAllowAccessOverride();
    r.banned = may(GP_LAND_MANAGE_BANNED);
    r.own_objects = may(GP_LAND_RETURN_GROUP_OWNED);
    r.group_objects = may(GP_LAND_RETURN_GROUP_SET);
    r.other_objects = may(GP_LAND_RETURN_NON_GROUP);
    return r;
}

LLSD peopleOf(const LLAccessEntry::map& list)
{
    for (const auto& [id, entry] : list) BDPeople::name(id, false); // asks for them all at once
    bdWaitFor(4.f, [&] { return std::all_of(list.begin(), list.end(), [](const auto& e) { return !BDPeople::name(e.first, false).empty(); }); });
    LLSD people = LLSD::emptyArray();
    for (const auto& [id, entry] : list)
    {
        LLSD a = LLSD::emptyMap();
        BDPeople::describe(a, id); // leaves out who it is where RLV hides that
        if (entry.mTime != 0) a["until"] = timeText(entry.mTime);
        people.append(a);
    }
    return people;
}

LLSD idsOf(const LLAccessEntry::map& list)
{
    LLSD ids = LLSD::emptyArray();
    for (const auto& [id, entry] : list) ids.append(id);
    return ids;
}

/// What the parcel itself says.
LLSD describe(const LLParcel* p)
{
    const LLUUID owner = p->getOwnerID(), group = p->getGroupID();
    const auto has = [p](U32 flag) { return p->getParcelFlag(flag); };
    LLSD general = LLSD().with("name", p->getName()).with("description", p->getDesc()).with("local_id", p->getLocalID()).with("area", p->getArea());
    if (p->isPublic()) general["owner"] = "nobody (public land)";
    else
    {
        const std::string name = BDObjects::personName(owner, p->getIsGroupOwned());
        if (!name.empty()) general["owner"] = name;
        if (!name.empty() || p->getIsGroupOwned()) general["owner_id"] = owner;
        general["owner_is_group"] = p->getIsGroupOwned();
        if (p->getClaimDate() > 0) general["claimed"] = timeText(static_cast<F64>(p->getClaimDate()));
    }
    if (group.notNull())
    {
        general["group_id"] = group;
        const std::string name = BDObjects::personName(group, true);
        if (!name.empty()) general["group"] = name;
    }
    if (has(PF_FOR_SALE)) general["for_sale"] = LLSD().with("price", p->getSalePrice()).with("with_objects", has(PF_SELL_PARCEL_OBJECTS));

    LLSD a = LLSD().with("general", general);
    const LLViewerRegion* region = gAgent.getRegion(); // only now: the names above may have to be waited for
    if (region) a["region"] = LLSD().with("name", region->getName()).with("type", region->getLocalizedSimProductName()).with("rating", region->getSimAccessString())
        .with("land_resale", !region->getRegionFlag(REGION_FLAGS_BLOCK_LAND_RESELL)).with("parcel_changes", region->getRegionFlag(REGION_FLAGS_ALLOW_PARCEL_CHANGES)).with("damage", region->getAllowDamage());
    a["objects"] = LLSD().with("region_total", p->getSimWidePrimCount()).with("region_max", p->getSimWideMaxPrimCapacity()).with("parcel_max", ll_round(p->getMaxPrimCapacity() * p->getParcelPrimBonus()))
        .with("total", p->getPrimCount()).with("owner", p->getOwnerPrimCount()).with("group", p->getGroupPrimCount()).with("others", p->getOtherPrimCount()).with("auto_return", p->getCleanOtherTime());
    LLSD options = LLSD().with("build", has(PF_CREATE_OBJECTS)).with("group_build", has(PF_CREATE_GROUP_OBJECTS) || has(PF_CREATE_OBJECTS))
        .with("object_entry", has(PF_ALLOW_ALL_OBJECT_ENTRY)).with("group_object_entry", has(PF_ALLOW_GROUP_OBJECT_ENTRY) || has(PF_ALLOW_ALL_OBJECT_ENTRY))
        .with("safe", !has(PF_ALLOW_DAMAGE)).with("fly", has(PF_ALLOW_FLY)).with("scripts", has(PF_ALLOW_OTHER_SCRIPTS)).with("group_scripts", has(PF_ALLOW_GROUP_SCRIPTS) || has(PF_ALLOW_OTHER_SCRIPTS))
        .with("no_push", has(PF_RESTRICT_PUSHOBJECT) || p->getRegionPushOverride()).with("see_avatars", p->getSeeAVs()).with("show_in_search", has(PF_SHOW_DIRECTORY))
        .with("category", LLParcel::getCategoryString(p->getCategory())).with("mature", has(PF_MATURE_PUBLISH))
        .with("landing", p->getLandingType() == LLParcel::L_NONE ? "blocked" : p->getLandingType() == LLParcel::L_LANDING_POINT ? "point" : "anywhere");
    if (!p->getUserLocation().isExactlyZero())
    {
        const LLVector3& at = p->getUserLocation();
        options["landing_point"] = LLSD().with("x", ll_round(at.mV[VX], 0.1f)).with("y", ll_round(at.mV[VY], 0.1f)).with("z", ll_round(at.mV[VZ], 0.1f));
    }
    if (p->getSnapshotID().notNull()) options["snapshot"] = p->getSnapshotID();
    a["options"] = options;
    a["media"] = LLSD().with("url", p->getMediaURL()).with("type", p->getMediaType()).with("description", p->getMediaDesc()).with("texture", p->getMediaID())
        .with("width", p->getMediaWidth()).with("height", p->getMediaHeight()).with("auto_scale", p->getMediaAutoScale() != 0).with("loop", p->getMediaLoop() != 0);
    a["sound"] = LLSD().with("music_url", p->getMusicURL()).with("sounds_local", has(PF_SOUND_LOCAL)).with("voice", has(PF_ALLOW_VOICE_CHAT)).with("voice_local", !has(PF_USE_ESTATE_VOICE_CHAN))
        .with("avatar_sounds", p->getAllowAnyAVSounds() ? "everyone" : p->getAllowGroupAVSounds() ? "group" : "none").with("obscure_moap", p->getObscureMOAP());
    LLSD access = LLSD().with("everyone", !p->getRegionAllowAccessOverride() || !has(PF_USE_ACCESS_LIST)).with("group_access", p->getRegionAllowAccessOverride() && has(PF_USE_ACCESS_GROUP))
        .with("payment_info", p->getRegionDenyAnonymousOverride() || has(PF_DENY_ANONYMOUS)).with("age_verified", p->getRegionDenyAgeUnverifiedOverride() || has(PF_DENY_AGEUNVERIFIED))
        .with("estate_decides", !p->getRegionAllowAccessOverride());
    if (has(PF_USE_PASS_LIST)) access["passes"] = LLSD().with("price", p->getPassPrice()).with("hours", p->getPassHours());
    a["access"] = access;

    const Rights r = rightsOn(p);
    LLSD may = LLSD::emptyArray();
    const auto add = [&may](bool yes, const char* what) { if (yes) may.append(what); };
    add(r.identity, "name, description, snapshot, mature");
    add(r.group, "group");
    add(r.options, "build to no_push, see_avatars, avatar_sounds, experiences");
    add(r.search, "category, show_in_search (programs only switch it off)");
    add(r.landing, "landing, landing_point");
    add(r.media, "music, media, sounds_local, voice, voice_local, obscure_moap");
    add(r.allowed, "everyone, group_access, payment_info, age_verified, the allowed list");
    add(r.banned, "the banned list");
    add(r.returns(), "auto_return");
    add(r.own_objects, "returning the owner's objects");
    add(r.group_objects, "returning the group's objects");
    add(r.other_objects, "returning others' objects");
    a["may"] = may;
    return a;
}

void mayShowPlace() { if (!RlvActions::canShowLocation()) throw BDError("RLV hides where the avatar is."); }

LLSD land(const LLSD& args)
{
    mayShowPlace();
    const auto p = BDLand::parcel();
    LLSD a = describe(p.get());
    if (const auto traffic = BDLand::traffic(p->getLocalID())) a["general"]["traffic"] = ll_round(*traffic);
    const BDLand::Lists lists = BDLand::lists(p->getLocalID(), false);
    if (lists.allowed) a["access"]["allowed"] = peopleOf(*lists.allowed);
    if (lists.banned) a["access"]["banned"] = peopleOf(*lists.banned);
    if (lists.allowed_experiences) a["experiences"]["allowed"] = idsOf(*lists.allowed_experiences);
    if (lists.blocked_experiences) a["experiences"]["blocked"] = idsOf(*lists.blocked_experiences);
    if (const auto covenant = BDLand::covenant())
    {
        LLSD& region = a["region"];
        region["estate"] = covenant->estate;
        const std::string owner = covenant->owner.notNull() ? BDPeople::name(covenant->owner) : "";
        if (!owner.empty()) region["estate_owner"] = owner;
        if (covenant->notecard.notNull())
        {
            region["covenant"] = covenant->text;
            if (covenant->changed > 0) region["covenant_changed"] = timeText(covenant->changed);
        }
    }
    if (args["owners"].asBoolean())
    {
        const auto owners = BDLand::owners(p->getLocalID());
        if (!owners) a["objects"]["said"] = "the region didn't list who has objects here: it does so only for those who may return them";
        else
        {
            LLSD list = LLSD::emptyArray();
            for (const BDLand::Owner& o : *owners)
            {
                LLSD one = LLSD().with("group", o.group).with("count", o.count);
                const std::string name = BDObjects::personName(o.id, o.group);
                if (!name.empty()) one["name"] = name;
                if (!name.empty() || o.group || RlvActions::canShowName(RlvActions::SNC_DEFAULT, o.id)) one["id"] = o.id;
                if (o.newest > 0) one["newest"] = timeText(o.newest);
                list.append(one);
            }
            a["objects"]["owners"] = list;
        }
    }
    return a;
}

LLUUID uuidIn(const LLSD& args, const char* name)
{
    const std::string id = args[name].asString();
    if (!LLUUID::validate(id)) throw BDError("`" + std::string(name) + "` takes a UUID.");
    return LLUUID(id);
}

LLSD setLand(const LLSD& args, const BDContext& context)
{
    mayShowPlace();
    if (args.size() == 0) throw BDError("Say what to change.");
    // What can be wrong with the words, before anything is asked
    const auto fits = [&args](const char* name, size_t most) { if (args[name].asString().size() > most) throw BDError("`" + std::string(name) + "` is too long: at most " + std::to_string(most) + " bytes."); };
    fits("name", 63);
    fits("description", 255);
    for (const char* url : { "music_url", "media_url" })
    {
        fits(url, 254);
        const std::string address = args[url].asString();
        if (!address.empty() && address.compare(0, 7, "http://") != 0 && address.compare(0, 8, "https://") != 0) throw BDError("`" + std::string(url) + "` has to start with http:// or https://.");
    }
    fits("media_type", 63);
    fits("media_description", 254);
    for (const char* number : { "media_width", "media_height" }) if (args[number].asInteger() < 0 || args[number].asInteger() > 4096) throw BDError("`" + std::string(number) + "` goes from 0 to 4096.");
    if (args["auto_return"].asInteger() < 0 || args["auto_return"].asInteger() > 9999) throw BDError("`auto_return` goes from 0 to 9999 minutes.");
    const std::string landing = args["landing"].asString(), point = args["landing_point"].asString(), sounds = args["avatar_sounds"].asString();
    if (args.has("landing") && landing != "blocked" && landing != "point" && landing != "anywhere") throw BDError("`landing` is blocked, point or anywhere.");
    if (args.has("landing_point") && point != "here" && point != "clear") throw BDError("`landing_point` is here or clear.");
    if (args.has("avatar_sounds") && sounds != "everyone" && sounds != "group" && sounds != "none") throw BDError("`avatar_sounds` is everyone, group or none.");
    LLParcel::ECategory category = LLParcel::C_NONE;
    if (args.has("category"))
    {
        std::string all;
        bool found = false;
        for (S32 i = LLParcel::C_NONE; i < LLParcel::C_COUNT; ++i)
        {
            if (i == LLParcel::C_LINDEN) continue;
            const std::string& name = LLParcel::getCategoryString(static_cast<LLParcel::ECategory>(i));
            all += (all.empty() ? "" : ", ") + name;
            if (LLStringUtil::compareInsensitive(name, args["category"].asString()) != 0) continue;
            category = static_cast<LLParcel::ECategory>(i);
            found = true;
        }
        if (!found) throw BDError("`category` is one of: " + all + ".");
    }
    const LLUUID snapshot = args.has("snapshot") ? uuidIn(args, "snapshot") : LLUUID::null, texture = args.has("media_texture") ? uuidIn(args, "media_texture") : LLUUID::null;
    const LLUUID group = args.has("group") ? BDPeople::myGroup(args["group"].asString()) : LLUUID::null;

    if (args["auto_return"].asInteger() > 0)
    {
        const auto before = BDLand::parcel();
        const S32 minutes = args["auto_return"].asInteger(), old = before->getCleanOtherTime();
        if (rightsOn(before.get()).returns() && (old == 0 || minutes < old))
        {
            const LLUUID region = before->getRegionID();
            if (auto answer = BDCommands::askPerson(context, "set_land", "A program wants to have other people's objects on " + BDQuestions::quoted(before->getName()) + " returned after " + std::to_string(minutes) + (minutes == 1 ? " minute" : " minutes") + (old ? " instead of " + std::to_string(old) : "") + ".\n\nThat goes for the objects that are there now too (land impact " + std::to_string(before->getOtherPrimCount()) + "). They go back to their owners."))
                return *answer;
            const auto now = BDLand::parcel();
            if (now->getLocalID() != before->getLocalID() || now->getRegionID() != region) throw BDError("The avatar has left that land. Nothing was changed.");
        }
    }

    const auto p = BDLand::parcel();
    const Rights r = rightsOn(p.get());
    std::string refused;
    const auto need = [&](bool may, std::initializer_list<const char*> names)
    {
        if (!may) for (const char* name : names) if (args.has(name)) refused += (refused.empty() ? "" : ", ") + std::string(name);
    };
    need(r.identity, { "name", "description", "snapshot", "mature" });
    need(r.group, { "group" });
    need(r.search, { "category", "show_in_search" });
    need(r.landing, { "landing", "landing_point" });
    need(r.options, { "build", "group_build", "object_entry", "group_object_entry", "safe", "fly", "scripts", "group_scripts", "no_push", "see_avatars", "avatar_sounds" });
    need(r.media, { "music_url", "sounds_local", "voice", "voice_local", "obscure_moap", "media_url", "media_type", "media_description", "media_texture", "media_width", "media_height", "media_auto_scale", "media_loop" });
    need(r.allowed, { "everyone", "group_access", "payment_info", "age_verified" });
    need(r.returns(), { "auto_return" });
    if (!refused.empty()) throw BDError("The avatar may not change this here: " + refused + ". Nothing was changed.");
    if (args["show_in_search"].asBoolean() && !p->getParcelFlag(PF_SHOW_DIRECTORY)) throw BDError("Showing land in search costs L$ every week. Programs never pay: the person can switch it on in About Land.");
    const LLViewerRegion* region = gAgent.getRegion();
    if (region && region->getAllowDamage() && ((args.has("scripts") && !args["scripts"].asBoolean() && p->getParcelFlag(PF_ALLOW_OTHER_SCRIPTS)) || (args.has("group_scripts") && !args["group_scripts"].asBoolean() && p->getParcelFlag(PF_ALLOW_GROUP_SCRIPTS))))
        throw BDError("This region allows damage, so scripts can't be switched off here.");

    LLSD before, wanted;
    p->packMessage(before);
    if (args.has("name")) p->setName(args["name"].asString());
    if (args.has("description")) p->setDesc(args["description"].asString());
    if (args.has("group")) p->setGroupID(group);
    if (args.has("category")) p->setCategory(category);
    if (args.has("snapshot")) p->setSnapshotID(snapshot);
    if (args.has("landing")) p->setLandingType(landing == "blocked" ? LLParcel::L_NONE : landing == "point" ? LLParcel::L_LANDING_POINT : LLParcel::L_DIRECT);
    if (point == "here")
    {
        p->setUserLocation(gAgent.getPositionAgent());
        p->setUserLookAt(gAgent.getAtAxis());
    }
    else if (point == "clear")
    {
        p->setUserLocation(LLVector3::zero);
        p->setUserLookAt(LLVector3::zero);
    }
    const auto flag = [&](const char* name, U32 which, bool inverted = false) { if (args.has(name)) p->setParcelFlag(which, args[name].asBoolean() != inverted); };
    flag("show_in_search", PF_SHOW_DIRECTORY);
    flag("mature", PF_MATURE_PUBLISH);
    flag("build", PF_CREATE_OBJECTS);
    flag("group_build", PF_CREATE_GROUP_OBJECTS);
    flag("object_entry", PF_ALLOW_ALL_OBJECT_ENTRY);
    flag("group_object_entry", PF_ALLOW_GROUP_OBJECT_ENTRY);
    flag("safe", PF_ALLOW_DAMAGE, true);
    flag("fly", PF_ALLOW_FLY);
    flag("scripts", PF_ALLOW_OTHER_SCRIPTS);
    flag("group_scripts", PF_ALLOW_GROUP_SCRIPTS);
    flag("no_push", PF_RESTRICT_PUSHOBJECT);
    flag("sounds_local", PF_SOUND_LOCAL);
    flag("voice", PF_ALLOW_VOICE_CHAT);
    flag("voice_local", PF_USE_ESTATE_VOICE_CHAN, true);
    // What everyone may do, the group may do, as in About Land
    if (p->getParcelFlag(PF_CREATE_OBJECTS)) p->setParcelFlag(PF_CREATE_GROUP_OBJECTS, true);
    if (p->getParcelFlag(PF_ALLOW_ALL_OBJECT_ENTRY)) p->setParcelFlag(PF_ALLOW_GROUP_OBJECT_ENTRY, true);
    if (p->getParcelFlag(PF_ALLOW_OTHER_SCRIPTS)) p->setParcelFlag(PF_ALLOW_GROUP_SCRIPTS, true);
    if (args.has("see_avatars")) p->setSeeAVs(args["see_avatars"].asBoolean());
    if (args.has("avatar_sounds"))
    {
        p->setAllowAnyAVSounds(sounds == "everyone");
        p->setAllowGroupAVSounds(sounds != "none");
    }
    if (args.has("obscure_moap")) p->setObscureMOAP(args["obscure_moap"].asBoolean());
    if (args.has("music_url")) p->setMusicURL(args["music_url"].asString());
    if (args.has("media_url")) p->setMediaURL(args["media_url"].asString());
    if (args.has("media_type")) p->setMediaType(args["media_type"].asString());
    if (args.has("media_description")) p->setMediaDesc(args["media_description"].asString());
    if (args.has("media_texture")) p->setMediaID(texture);
    if (args.has("media_width")) p->setMediaWidth(args["media_width"].asInteger());
    if (args.has("media_height")) p->setMediaHeight(args["media_height"].asInteger());
    if (args.has("media_auto_scale")) p->setMediaAutoScale(args["media_auto_scale"].asBoolean() ? 1 : 0);
    if (args.has("media_loop")) p->setMediaLoop(args["media_loop"].asBoolean() ? 1 : 0);
    flag("everyone", PF_USE_ACCESS_LIST, true);
    flag("group_access", PF_USE_ACCESS_GROUP);
    flag("payment_info", PF_DENY_ANONYMOUS);
    flag("age_verified", PF_DENY_AGEUNVERIFIED);
    if (args.has("everyone") && args["everyone"].asBoolean()) p->setParcelFlag(PF_USE_PASS_LIST, false); // no use for passes then
    if (p->getParcelFlag(PF_USE_ACCESS_LIST))
    {
        if (args["payment_info"].asBoolean() || args["age_verified"].asBoolean()) throw BDError("`payment_info` and `age_verified` only count where everyone may visit. Nothing was changed.");
        p->setParcelFlag(PF_DENY_ANONYMOUS, false);
        p->setParcelFlag(PF_DENY_AGEUNVERIFIED, false);
    }
    p->packMessage(wanted);

    BDCommands::mustBeOn();
    if (LLViewerParcelMgr::getInstance()->getAgentParcelId() != p->getLocalID() || !region || p->getRegionID() != gAgent.getRegion()->getRegionID()) throw BDError("The avatar has left that land. Nothing was changed.");
    LLViewerParcelMgr::getInstance()->sendParcelPropertiesUpdate(p.get());
    if (args.has("auto_return"))
    {
        LLMessageSystem* msg = gMessageSystem;
        msg->newMessageFast(_PREHASH_ParcelSetOtherCleanTime);
        msg->nextBlockFast(_PREHASH_AgentData);
        msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
        msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
        msg->nextBlockFast(_PREHASH_ParcelData);
        msg->addS32Fast(_PREHASH_LocalID, p->getLocalID());
        msg->addS32Fast(_PREHASH_OtherCleanTime, args["auto_return"].asInteger());
        msg->sendReliable(region->getHost());
    }
    llcoro::suspendUntilTimeout(1.5f);
    const auto now = BDLand::parcel();
    if (now->getLocalID() != p->getLocalID()) return LLSD().with("said", "sent it, but the avatar has left that land since").with("unconfirmed", true);
    LLSD after;
    now->packMessage(after);
    LLSD kept = LLSD::emptyArray();
    for (const auto& [key, value] : llsd::inMap(wanted))
    {
        const std::string text = value.isArray() || value.isMap() ? ll_pretty_print_sd(value) : value.asString();
        const auto same = [&](const LLSD& other) { const LLSD& o = other[key]; return (o.isArray() || o.isMap() ? ll_pretty_print_sd(o) : o.asString()) == text; };
        if (!same(before) && !same(after)) kept.append(key);
    }
    if (args.has("auto_return") && now->getCleanOtherTime() != args["auto_return"].asInteger()) kept.append("auto_return");
    LLSD a = describe(now.get());
    if (kept.size() > 0) a["not_as_asked"] = kept;
    return a.with("said", kept.size() > 0 ? "the region didn't take all of it: compare" : "changed the land");
}

LLSD landList(const LLSD& args)
{
    mayShowPlace();
    const std::string which = args["list"].asString();
    const bool people = which == "allowed" || which == "banned", experiences = which == "allowed_experiences" || which == "blocked_experiences";
    if (!people && !experiences) throw BDError("`list` is allowed, banned, allowed_experiences or blocked_experiences.");
    if (args.has("add") == args.has("remove")) throw BDError("Give either `add` or `remove`.");
    const bool adding = args.has("add");
    if (args.has("hours") && (!adding || !people)) throw BDError("`hours` goes with adding a person.");
    const F64 hours = args["hours"].asReal();
    if (args.has("hours") && !(hours > 0 && hours <= 24 * 365)) throw BDError("`hours` goes up to a year.");
    const std::string wanted = args[adding ? "add" : "remove"].asString();
    LLUUID who;
    if (people) who = BDPeople::find(wanted);
    else if (!LLUUID::validate(wanted) || (who = LLUUID(wanted)).isNull()) throw BDError("Experiences are given by UUID.");

    const auto p = BDLand::parcel();
    const Rights r = rightsOn(p.get());
    if (!(which == "allowed" ? r.allowed : which == "banned" ? r.banned : r.options)) throw BDError("The avatar may not change that list here.");
    if (adding && people && who == p->getOwnerID()) throw BDError("The land's owner can't be on its lists.");
    BDLand::Lists lists = BDLand::lists(p->getLocalID(), true);
    std::optional<LLAccessEntry::map>& list = which == "allowed" ? lists.allowed : which == "banned" ? lists.banned : which == "allowed_experiences" ? lists.allowed_experiences : lists.blocked_experiences;
    std::optional<LLAccessEntry::map>& other = which == "allowed" ? lists.banned : which == "banned" ? lists.allowed : which == "allowed_experiences" ? lists.blocked_experiences : lists.allowed_experiences;
    if (!list) throw BDError("The region didn't tell that list, so it can't be changed safely. Try again.");
    if (!adding && !list->count(who)) throw BDError("They aren't on that list.");
    const size_t most = people ? PARCEL_MAX_ACCESS_LIST : PARCEL_MAX_EXPERIENCE_LIST;
    if (adding && !list->count(who) && list->size() >= most) throw BDError("That list is full: " + std::to_string(most) + ".");
    if (adding)
    {
        LLAccessEntry entry;
        entry.mID = who;
        entry.mTime = args.has("hours") ? static_cast<S32>(LLDate::now().secondsSinceEpoch() + hours * 3600.0) : 0;
        entry.mFlags = 0;
        (*list)[who] = entry;
    }
    else list->erase(who);

    BDCommands::mustBeOn();
    LLViewerRegion* region = gAgent.getRegion();
    if (!region || region->getRegionID() != p->getRegionID()) throw BDError("The avatar has left that region. Nothing was changed.");
    const auto send = [&](const std::string& name, const LLAccessEntry::map& entries)
    {
        const U32 flag = name == "allowed" ? AL_ACCESS : name == "banned" ? AL_BAN : name == "allowed_experiences" ? AL_ALLOW_EXPERIENCE : AL_BLOCK_EXPERIENCE;
        LLViewerParcelMgr::sendParcelAccessListUpdate(flag, entries, region, p->getLocalID());
    };
    send(which, *list);
    bool moved = false;
    const std::string opposite = which == "allowed" ? "banned" : which == "banned" ? "allowed" : which == "allowed_experiences" ? "blocked_experiences" : "allowed_experiences";
    if (adding && other && other->count(who) && (opposite == "allowed" ? r.allowed : opposite == "banned" ? r.banned : r.options))
    {
        other->erase(who);
        send(opposite, *other);
        moved = true;
    }
    llcoro::suspendUntilTimeout(1.5f);
    const BDLand::Lists after = BDLand::lists(p->getLocalID(), false);
    const auto& now = which == "allowed" ? after.allowed : which == "banned" ? after.banned : which == "allowed_experiences" ? after.allowed_experiences : after.blocked_experiences;
    const std::string name = people ? BDPeople::name(who) : who.asString();
    LLSD a = LLSD().with("said", std::string(adding ? "added " : "took off ") + (name.empty() ? who.asString() : name) + (moved ? ", and took them off the other list" : ""));
    if (!now || (now->count(who) != 0) != adding || now->size() != list->size()) a["unconfirmed"] = true;
    if (now) a[which] = people ? peopleOf(*now) : idsOf(*now);
    return a;
}

LLSD returnObjects(const LLSD& args, const BDContext& context)
{
    mayShowPlace();
    if (args.has("whose") == args.has("owner")) throw BDError("Give either `whose` or `owner`.");
    const auto p = BDLand::parcel();
    const Rights r = rightsOn(p.get());
    U32 type = RT_LIST;
    LLUUID owner;
    S32 count = 0;
    bool may = false;
    std::string label;
    if (args.has("whose"))
    {
        const std::string whose = args["whose"].asString();
        if (whose == "owner") { type = RT_OWNER; may = r.own_objects; count = p->getOwnerPrimCount(); label = "the owner's objects"; }
        else if (whose == "group") { type = RT_GROUP; may = r.group_objects; count = p->getGroupPrimCount(); label = "the group's objects"; }
        else if (whose == "others") { type = RT_OTHER; may = r.other_objects; count = p->getOtherPrimCount(); label = "everybody else's objects"; }
        else throw BDError("`whose` is owner, group or others.");
    }
    else
    {
        const std::string wanted = args["owner"].asString();
        const auto owners = BDLand::owners(p->getLocalID());
        if (!owners) throw BDError("The region didn't list who has objects here: it does so only for those who may return them.");
        std::vector<BDRules::Thing> things;
        for (const BDLand::Owner& o : *owners) things.push_back({ o.id, BDObjects::personName(o.id, o.group) });
        owner = BDRules::pick(things, wanted, "owner of objects here");
        const BDLand::Owner& o = *std::find_if(owners->begin(), owners->end(), [&](const BDLand::Owner& one) { return one.id == owner; });
        count = o.count;
        may = owner == p->getOwnerID() ? r.own_objects : o.group && owner == p->getGroupID() ? r.group_objects : r.other_objects;
        const std::string name = BDObjects::personName(owner, o.group, false);
        label = "the objects of " + (name.empty() ? "someone" : name == "you" ? name : BDQuestions::quoted(name));
    }
    if (!may) throw BDError("The avatar may not return " + label + " here.");
    if (count == 0) return LLSD().with("said", "there are none of " + label + " here");
    if (auto answer = BDCommands::askPerson(context, "return_land_objects", "A program wants to return " + label + " on " + BDQuestions::quoted(p->getName()) + ": land impact " + std::to_string(count) + ".\n\nThey go back to their owners. Objects that were deeded to a group and can't be transferred are DELETED instead, and that can't be undone."))
        return *answer;
    const auto counted = [type](const LLParcel* parcel) { return type == RT_OWNER ? parcel->getOwnerPrimCount() : type == RT_GROUP ? parcel->getGroupPrimCount() : parcel->getOtherPrimCount(); };
    const auto again = BDLand::parcel(); // the person may have taken a while
    LLViewerRegion* region = gAgent.getRegion();
    if (!region || region->getRegionID() != p->getRegionID() || again->getRegionID() != p->getRegionID() || again->getLocalID() != p->getLocalID()) throw BDError("The avatar has left that land. Nothing was returned.");
    if (type != RT_LIST && counted(again.get()) > count) throw BDError("There are more of them now than the person was asked about. Nothing was returned. Try again.");
    BDCommands::mustBeOn();
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessageFast(_PREHASH_ParcelReturnObjects);
    msg->nextBlockFast(_PREHASH_AgentData);
    msg->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    msg->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    msg->nextBlockFast(_PREHASH_ParcelData);
    msg->addS32Fast(_PREHASH_LocalID, p->getLocalID());
    msg->addU32Fast(_PREHASH_ReturnType, type);
    msg->nextBlock("TaskIDs");
    msg->addUUID("TaskID", LLUUID::null);
    msg->nextBlockFast(_PREHASH_OwnerIDs);
    msg->addUUIDFast(_PREHASH_OwnerID, owner);
    msg->sendReliable(region->getHost());
    LLSD a = LLSD().with("land_impact", count);
    std::optional<S32> left;
    try
    {
        llcoro::suspendUntilTimeout(3.f);
        if (type != RT_LIST)
        {
            const auto after = BDLand::parcel();
            if (after->getLocalID() == p->getLocalID() && after->getRegionID() == p->getRegionID()) left = counted(after.get());
        }
        else if (const auto owners = BDLand::owners(p->getLocalID()))
        {
            const auto it = std::find_if(owners->begin(), owners->end(), [&](const BDLand::Owner& one) { return one.id == owner; });
            left = it == owners->end() ? 0 : it->count;
        }
    }
    catch (const BDError&) {} // it was sent all the same
    if (left) a["left"] = *left;
    if (!left || *left > 0) return a.with("unconfirmed", true).with("said", "asked the region to return " + label + (left ? ", but some are still there" : ", but can't see whether it did"));
    return a.with("said", "returned " + label);
}

LLSD stream()
{
    LLViewerMedia& media = *LLViewerMedia::getInstance();
    static LLCachedControl<F32> volume(gSavedSettings, "AudioLevelMusic", 0.f);
    static LLCachedControl<bool> muted(gSavedSettings, "MuteMusic", false);
    const LLAudioEngine::LLAudioPlayState state = gAudiop ? gAudiop->isInternetStreamPlaying() : LLAudioEngine::AUDIO_STOPPED;
    LLSD a = LLSD().with("music_here", media.hasParcelAudio()).with("can_play", gAudiop != nullptr).with("state", state == LLAudioEngine::AUDIO_PLAYING ? "playing" : state == LLAudioEngine::AUDIO_PAUSED ? "paused" : "stopped")
        .with("volume", ll_round(static_cast<F32>(volume) * 100.f)).with("muted", static_cast<bool>(muted));
    if (media.hasParcelAudio() && RlvActions::canShowLocation()) a["url"] = media.getParcelAudioURL();
    return a;
}

LLSD playStream(const LLSD& args)
{
    if (!args.has("action") && !args.has("volume")) throw BDError("Give `action`, `volume` or both.");
    const std::string action = args["action"].asString();
    if (args.has("action") && action != "play" && action != "stop") throw BDError("`action` is play or stop.");
    const S32 volume = args["volume"].asInteger();
    if (volume < 0 || volume > 100) throw BDError("`volume` goes from 0 to 100.");
    LLViewerMedia& media = *LLViewerMedia::getInstance();
    if (action == "play" && !gAudiop) throw BDError("This viewer plays no sound now.");
    if (action == "play" && !media.hasParcelAudio()) throw BDError("This land has no music.");
    if (args.has("volume")) gSavedSettings.setF32("AudioLevelMusic", volume / 100.f);
    if (action == "stop") LLViewerAudio::getInstance()->stopInternetStreamWithAutoFade();
    else if (action == "play")
    {
        if (gSavedSettings.getBOOL("MediaEnableFilter")) LLViewerParcelMedia::getInstance()->filterAudioUrl(media.getParcelAudioURL()); // may ask the person first
        else LLViewerAudio::getInstance()->startInternetStreamWithAutoFade(media.getParcelAudioURL());
        bdWaitFor(6.f, [] { return gAudiop->isInternetStreamPlaying() == LLAudioEngine::AUDIO_PLAYING; });
    }
    else return stream().with("said", "set the volume");
    LLSD a = stream();
    if (action == "play" && a["state"].asString() != "playing") return a.with("said", "asked for the music, but it doesn't play yet: the viewer may be asking the person").with("unconfirmed", true);
    return a.with("said", action == "play" ? "plays the music" : "stopped the music");
}
}

std::vector<BDCommand> BDCommands::land()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, auto run)
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission != BDPermission::Read;
        c.worldText = true;
        c.queued = c.name != "return_land_objects"; // others needn't wait for the person
        if constexpr (std::is_invocable_v<decltype(run), const LLSD&, const BDContext&>) c.run = run;
        else c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const BDPermission LOOK = BDPermission::Read, MANAGE = BDPermission::Land;
    return {
        make("land", LOOK, "About Land for the parcel the avatar is on: general, region and covenant, objects, options, media, sound, access with its lists, experiences, and `may`: what the avatar may change there.", { { "owners", "boolean", "Also list who has objects there. The region tells only those who may return them." } }, ::land),
        make("set_land", MANAGE, "Changes the parcel the avatar is on. What isn't given stays. If the avatar may not change one of them, nothing changes. Answers the land as the region tells it then; not_as_asked: what the region kept. Selling land and passes, and switching show_in_search on, are left to the person.", {
            { "name", "string", "At most 63 bytes." }, { "description", "string", "At most 255 bytes." }, { "group", "string", "One of the avatar's groups (UUID or exact name); only on its own land." }, { "category", "string", "Its category in search." }, { "show_in_search", "boolean", "Only false." }, { "mature", "boolean", "Moderate content." }, { "snapshot", "string", "The picture in search: a texture's UUID." },
            { "landing", "string", "Where teleports arrive: blocked, point or anywhere." }, { "landing_point", "string", "\"here\" (where the avatar stands) or \"clear\"." },
            { "build", "boolean", "Everyone may build (then the group too)." }, { "group_build", "boolean", "The group may build." }, { "object_entry", "boolean", "Everyone's objects may enter (then the group's too)." }, { "group_object_entry", "boolean", "The group's objects may enter." }, { "safe", "boolean", "No damage." }, { "fly", "boolean", "Flying." }, { "scripts", "boolean", "Everyone's scripts run (then the group's too)." }, { "group_scripts", "boolean", "The group's scripts run." }, { "no_push", "boolean", "No pushing." }, { "see_avatars", "boolean", "Those outside see and hear those here." },
            { "music_url", "string", "The music's address, or \"\"." }, { "sounds_local", "boolean", "Sounds stay inside the parcel." }, { "voice", "boolean", "Voice allowed." }, { "voice_local", "boolean", "Voice stays inside the parcel." }, { "avatar_sounds", "string", "Whose are heard: everyone, group or none." }, { "obscure_moap", "boolean", "Media on objects only plays for those inside." },
            { "media_url", "string", "The media's address, or \"\"." }, { "media_type", "string", "Such as text/html." }, { "media_description", "string", "At most 254 bytes." }, { "media_texture", "string", "The texture it replaces: UUID." }, { "media_width", "integer", "In pixels, 0 for automatic." }, { "media_height", "integer", "In pixels, 0 for automatic." }, { "media_auto_scale", "boolean", "Fit it to the face." }, { "media_loop", "boolean", "Play it again and again." },
            { "everyone", "boolean", "Everyone may visit. Without that, only the allowed list and those group_access lets in." }, { "group_access", "boolean", "The land's group may always visit." }, { "payment_info", "boolean", "Visitors need payment info on file." }, { "age_verified", "boolean", "Visitors have to be adults." }, { "auto_return", "integer", "Minutes until others' objects go back, 0 for never. For a shorter time, a box in Backdraft asks the person first: if the answer says waiting, call it again in the same way." } }, setLand),
        make("land_list", MANAGE, "Adds somebody to one of the parcel's lists, or takes them off. Adding to one takes them off its opposite.", { { "list", "string", "allowed, banned, allowed_experiences or blocked_experiences.", true }, { "add", "string", "Who: UUID or whole username. An experience: its UUID." }, { "remove", "string", "The same, to take off." }, { "hours", "number", "With add, for a person: for this long. Left out: for good." } }, landList),
        make("return_land_objects", MANAGE, "Sends objects on the parcel back to their owners' inventories. What was deeded to a group and can't be transferred is deleted for good. A box in Backdraft asks the person first. If the answer says waiting, call it again in the same way. `left`: the land impact still there.", { { "whose", "string", "All of the owner's, the group's or others': owner, group or others." }, { "owner", "string", "Instead: one owner, by UUID or name, as `land` with owners lists them." } }, returnObjects),
        make("stream", LOOK, "The music of the land the avatar is on: whether there is any, whether it plays, and how loud.", {}, [](const LLSD&) { return stream(); }),
        make("play_stream", MANAGE, "Plays or stops the land's music on this computer, or sets its volume. Playing connects to the music's server, which sees this computer's address.", { { "action", "string", "play or stop." }, { "volume", "integer", "0 to 100. The viewer keeps it." } }, playStream),
    };
}
