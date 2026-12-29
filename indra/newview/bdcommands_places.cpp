/**
 * @file bdcommands_places.cpp
 * @brief Programs: places: where the avatar is, was, or could go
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

#include "bdobjects.h"
#include "bdpeople.h"
#include "bdplaces.h"
#include "bdrules.h"
#include "bdwait.h"
#include "bdwords.h"

#include "llagent.h"
#include "llagentui.h"
#include "llfoldertype.h"
#include "llinventorymodel.h"
#include "llparcel.h"
#include "llslurl.h"
#include "llstartup.h"
#include "llteleporthistorystorage.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "rlvactions.h"

namespace
{
LLSD positionOf(const LLVector3& at) { return LLSD().with("x", ll_round(at.mV[VX], 0.1f)).with("y", ll_round(at.mV[VY], 0.1f)).with("z", ll_round(at.mV[VZ], 0.1f)); }

LLVector3 inRegion(const LLVector3d& at)
{
    return LLVector3(static_cast<F32>(fmod(at.mdV[VX], REGION_WIDTH_METERS)), static_cast<F32>(fmod(at.mdV[VY], REGION_WIDTH_METERS)), static_cast<F32>(at.mdV[VZ]));
}

void mayShowPlace() { if (!RlvActions::canShowLocation()) throw BDError("RLV hides where the avatar is."); }

LLSD findPlace(const LLSD& args)
{
    const S32 most = args.has("max") ? args["max"].asInteger() : 20;
    if (most < 1 || most > 100) throw BDError("`max` goes from 1 to 100.");
    std::string words = args["name"].asString();
    LLStringUtil::trim(words);
    if (words.size() < 3 || words.size() > 100) throw BDError("Give at least 3 letters of the name, and at most 100.");
    std::vector<BDPlaces::Found> found = BDPlaces::search(words);
    const auto rank = [&](const BDPlaces::Found& p) { return LLStringUtil::compareInsensitive(p.name, words) == 0 ? 0 : BDRules::matches(p.name, words) ? 1 : 2; };
    std::stable_sort(found.begin(), found.end(), [&](const BDPlaces::Found& a, const BDPlaces::Found& b)
    {
        const int first = rank(a), second = rank(b);
        return first != second ? first < second : a.traffic > b.traffic;
    });
    LLSD list = LLSD::emptyArray();
    for (const BDPlaces::Found& p : found)
    {
        if (list.size() == static_cast<size_t>(most)) break;
        list.append(LLSD().with("id", p.id).with("name", p.name).with("traffic", ll_round(p.traffic)));
    }
    return LLSD().with("places", list).with("more", found.size() > static_cast<size_t>(most));
}

LLSD place(const LLSD& args)
{
    const std::string wanted = args["place"].asString();
    if (!LLUUID::validate(wanted) || LLUUID(wanted).isNull()) throw BDError("`place` takes an id from find_place.");
    const LLParcelData p = BDPlaces::info(LLUUID(wanted));
    const LLVector3 at = inRegion(LLVector3d(p.global_x, p.global_y, p.global_z));
    LLSD a = LLSD().with("id", p.parcel_id).with("name", p.name).with("region", p.sim_name).with("position", positionOf(at)).with("slurl", LLSLURL(p.sim_name, at).getSLURLString())
        .with("area", p.actual_area).with("traffic", ll_round(p.dwell)).with("rating", p.flags & 0x2 ? "adult" : p.flags & 0x1 ? "moderate" : "general").with("description", p.desc);
    const std::string owner = BDPeople::name(p.owner_id);
    if (!owner.empty()) a["owner"] = owner;
    if (p.owner_id == gAgent.getID() || RlvActions::canShowName(RlvActions::SNC_DEFAULT, p.owner_id)) a["owner_id"] = p.owner_id;
    return a;
}

LLSD places(const LLSD& args)
{
    mayShowPlace();
    const S32 most = args.has("max") ? args["max"].asInteger() : 50;
    if (most < 1 || most > 200) throw BDError("`max` goes from 1 to 200.");
    const auto& all = LLTeleportHistoryStorage::instance().getItems();
    LLSD list = LLSD::emptyArray();
    for (auto it = all.rbegin(); it != all.rend() && list.size() < static_cast<size_t>(most); ++it)
    {
        const LLVector3 at = inRegion(it->mGlobalPos);
        const std::string region = BDWords::historyRegion(it->mTitle);
        LLSD a = LLSD().with("label", it->mTitle).with("position", positionOf(at)).with("arrived", it->mDate.asString());
        if (!region.empty())
        {
            a["region"] = region;
            a["slurl"] = LLSLURL(region, at).getSLURLString();
        }
        list.append(a);
    }
    return LLSD().with("places", list).with("more", all.size() > static_cast<size_t>(most));
}

LLSD parcel()
{
    mayShowPlace();
    const LLViewerRegion* region = gAgent.getRegion();
    if (!region) throw BDError("The avatar isn't in a region now.");
    LLSLURL slurl;
    LLAgentUI::buildSLURL(slurl);
    LLSD a = LLSD().with("region", region->getName()).with("rating", region->getSimAccessString()).with("position", positionOf(gAgent.getPositionAgent())).with("slurl", slurl.getSLURLString());
    LLParcel* p = LLViewerParcelMgr::getInstance()->getAgentParcel();
    if (!p || p->getLocalID() <= 0) return a.with("said", "the region hasn't said which parcel this is yet: ask again in a moment");
    const LLUUID owner = p->getOwnerID(), group = p->getGroupID();
    const bool by_group = p->getIsGroupOwned();
    a["parcel"] = p->getName();
    a["description"] = p->getDesc();
    a["area"] = p->getArea();
    a["owner_id"] = owner;
    a["owner_is_group"] = by_group;
    if (group.notNull()) a["group_id"] = group;
    const std::string owner_name = BDObjects::personName(owner, by_group), group_name = group.notNull() ? BDObjects::personName(group, true) : "";
    if (owner_name.empty()) { if (!by_group) a.erase("owner_id"); } // RLV may hide who it is
    else a["owner"] = owner_name;
    if (!group_name.empty()) a["group"] = group_name;
    return a;
}

LLSD setHome()
{
    gAgent.setStartPosition(START_LOCATION_ID_HOME);
    const bool there = bdWaitFor(8.f, []
    {
        LLVector3d home;
        return gAgent.getHomePosGlobal(&home) && (home - gAgent.getPositionGlobal()).magVec() < 5.0;
    });
    if (!there) return LLSD().with("said", "asked for it, but Second Life hasn't confirmed it: it refuses on land the avatar may not use").with("unconfirmed", true);
    return LLSD().with("said", "this spot is the avatar's home");
}

LLSD makeLandmark(const LLSD& args)
{
    mayShowPlace();
    BDCommands::mayLookInInventory();
    LLUUID folder = gInventory.findCategoryUUIDForType(LLFolderType::FT_LANDMARK);
    if (args.has("in")) folder = BDCommands::findInventory(args["in"].asString(), true);
    BDCommands::mayPutIn(folder);
    std::string name = args["name"].asString(), description;
    if (name.empty())
    {
        LLAgentUI::buildLocationString(name, LLAgentUI::LOCATION_FORMAT_LANDMARK);
        LLInventoryObject::correctInventoryName(name);
    }
    BDCommands::checkName(name);
    LLAgentUI::buildLocationString(description, LLAgentUI::LOCATION_FORMAT_FULL);
    BDCommands::mustBeOn();
    const LLUUID id = BDCommands::newItem(folder, name, description, LLAssetType::AT_LANDMARK, LLInventoryType::IT_LANDMARK, PERM_ALL);
    return LLSD().with("id", id).with("path", BDCommands::inventoryPath(id)).with("said", "made the landmark \"" + name + "\"");
}
}

std::vector<BDCommand> BDCommands::places()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, LLSD (*run)(const LLSD&))
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission != BDPermission::Read;
        c.worldText = !c.changes;
        c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const BDPermission READ = BDPermission::Read;
    return {
        make("find_place", READ, "Looks places up in Second Life's search by name: the same name first, then the most visited.", { { "name", "string", "Words in the name, at least 3 letters.", true }, { "max", "integer", "At most this many (1 to 100; default 20)." } }, findPlace),
        make("place", READ, "A place from find_place: region, landing point, owner, size, traffic, rating and description.", { { "place", "string", "Its id from find_place.", true } }, place),
        make("places", READ, "Where the avatar has been, newest first, as the viewer's teleport history has it. teleport takes the SLURLs.", { { "max", "integer", "At most this many (1 to 200; default 50)." } }, ::places),
        make("parcel", READ, "Where the avatar is: the region and its rating, position, and the parcel's name, description, size, owner and group.", {}, [](const LLSD&) { return parcel(); }),
        make("set_home", BDPermission::Move, "Makes where the avatar stands its home. Second Life only allows it on some land.", {}, [](const LLSD&) { return setHome(); }),
        make("make_landmark", BDPermission::Change, "Makes a landmark for where the avatar stands.", { { "name", "string", "At most 63 characters (default: the parcel and region)." }, { "in", "string", "A folder's path or UUID (default: Landmarks)." } }, makeLandmark),
    };
}
