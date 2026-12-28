/**
 * @file bdcommands_objects.cpp
 * @brief Programs: what is nearby, and what is inside it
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

#include "llagent.h"
#include "llassetstorage.h"
#include "lleventcoro.h"
#include "llfilesystem.h"
#include "llnotecard.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "roles_constants.h"
#include "rlvactions.h"
#include "rlvhandler.h"
#include "rlvlocks.h"

#include <sstream>

namespace
{
const BDParam OBJECT{ "object", "string", "The object: its UUID, or its exact name if only one nearby has it.", true };
const BDParam PRIM{ "prim", "string", "One of its linked prims: UUID, link number (1 is the root) or exact name. Left out: the object itself." };

LLSD describe(const LLUUID& id, bool all)
{
    LLSD a;
    const BDObjects::Properties* found = BDObjects::properties(id);
    BDObjects::Properties p = found ? *found : BDObjects::Properties();
    std::string owner, creator;
    if (found)
    {
        const bool group = p.permissions.isGroupOwned();
        const LLUUID owner_id = group ? p.permissions.getGroup() : p.permissions.getOwner();
        owner = BDObjects::personName(owner_id, group);
        if (!owner.empty()) { a["owner"] = owner; a["owner_id"] = owner_id; }
        if (all) creator = BDObjects::personName(p.permissions.getCreator(), false);
    }
    // The names may have taken a while.
    LLViewerObject* object = BDObjects::get(id);
    a["id"] = id;
    if (found) a["name"] = p.name;
    a["distance"] = ll_round(static_cast<F32>((object->getPositionGlobal() - gAgent.getPositionGlobal()).magVec()), 0.1f);
    a["scripted"] = object->flagScripted();
    a["touch"] = object->flagHandleTouch();
    a["takes_money"] = object->flagTakesMoney();
    a["prims"] = static_cast<S32>(1 + object->getChildren().size());
    if (object->isAttachment()) a["attached"] = true;
    if (found && p.sale.isForSale())
    {
        a["for_sale"] = LLSD().with("price", p.sale.getSalePrice()).with("sells", p.sale.getSaleType() == LLSaleInfo::FS_ORIGINAL ? "original" : p.sale.getSaleType() == LLSaleInfo::FS_COPY ? "copy" : "contents");
    }
    if (!object->mHudText.empty() && RlvActions::canShowHoverText(object)) a["hover_text"] = object->mHudText;
    if (!all) return a;

    a["may_change"] = object->permModify() && RlvActions::canEdit(object);
    if (RlvActions::canShowLocation())
    {
        const LLVector3 at = object->getPositionRegion();
        a["position"] = LLSD().with("x", ll_round(at.mV[VX], 0.01f)).with("y", ll_round(at.mV[VY], 0.01f)).with("z", ll_round(at.mV[VZ], 0.01f));
    }
    if (found)
    {
        a["description"] = p.description;
        a["you_may"] = BDObjects::youMay(p.permissions);
        a["next_owner"] = BDObjects::nextOwner(p.permissions);
        if (p.created) a["made"] = LLDate(p.created).asString();
        if (!creator.empty()) { a["creator"] = creator; a["creator_id"] = p.permissions.getCreator(); }
        if (!p.touch.empty()) a["touch_label"] = p.touch;
        if (!p.sit.empty()) a["sit_label"] = p.sit;
    }
    return a;
}

LLSD nearbyObjects(const LLSD& args)
{
    const F32 radius = args.has("radius") ? static_cast<F32>(llclamp(args["radius"].asReal(), 1.0, 256.0)) : 32.f;
    const size_t most = args.has("max") ? llclamp(args["max"].asInteger(), 1, 200) : 50;
    const std::string part = args["name"].asString();

    std::vector<LLUUID> ids;
    // No program needs more names at once than the region gives in a few seconds.
    for (const BDRules::Thing& thing : BDRules::nearest(BDObjects::around(), radius, "", 1000)) ids.push_back(thing.id);
    BDObjects::ask(ids, 6.f);

    LLSD objects = LLSD::emptyArray();
    S32 unnamed = 0, matched = 0;
    for (const LLUUID& id : ids)
    {
        if (!BDObjects::properties(id)) ++unnamed;
    }
    for (const BDRules::Thing& thing : BDRules::nearest(BDObjects::around(), radius, part, 100000))
    {
        LLViewerObject* object = gObjectList.findObject(thing.id);
        const BDObjects::Properties* p = BDObjects::properties(thing.id);
        if (!object || object->isAttachment()) continue;
        if (args["scripted"].asBoolean() && !object->flagScripted()) continue;
        if (args["for_sale"].asBoolean() && !(p && p->sale.isForSale())) continue;
        if (++matched > static_cast<S32>(most)) continue;
        try { objects.append(describe(thing.id, false)); }
        catch (const BDError&) { --matched; } // it went away just now
    }
    LLSD a = LLSD().with("count", static_cast<S32>(objects.size())).with("objects", objects);
    if (matched > static_cast<S32>(objects.size())) a["more"] = matched - static_cast<S32>(objects.size());
    if (unnamed) a["unnamed"] = unnamed;
    return a;
}

LLSD objectInfo(const LLSD& args)
{
    const LLUUID id = BDObjects::find(args["object"].asString(), args["prim"].asString());
    BDObjects::ask({ id }, 10.f, true);
    return describe(id, true);
}

LLSD describeItem(LLViewerObject* prim, const LLViewerInventoryItem* item)
{
    LLSD a;
    const LLPermissions& p = item->getPermissions();
    a["item"] = item->getUUID();
    a["name"] = item->getName();
    a["type"] = BDObjects::typeName(item);
    if (!item->getDescription().empty()) a["description"] = item->getDescription();
    a["you_may"] = BDObjects::youMay(p);
    a["next_owner"] = BDObjects::nextOwner(p);
    // Only the newer way of asking says whether a script is running.
    if (item->getType() == LLAssetType::AT_LSL_TEXT && prim->getRegion() && !prim->getRegion()->getCapability("RequestTaskInventory").empty()) a["running"] = item->getIsRunning();
    return a;
}

LLSD objectContents(const LLSD& args)
{
    const LLUUID id = BDObjects::find(args["object"].asString(), args["prim"].asString());
    const LLUUID root_id = BDObjects::get(id)->getRootEdit()->getID();
    std::vector<LLUUID> prims{ root_id };
    for (LLViewerObject* child : BDObjects::get(root_id)->getChildren())
    {
        if (!child->isAvatar()) prims.push_back(child->getID());
    }
    BDObjects::ask(prims, 10.f);

    auto inside = [](const LLUUID& prim)
    {
        BDObjects::refreshContents(prim);
        LLViewerObject* object = BDObjects::get(prim);
        LLSD list = LLSD::emptyArray();
        for (const auto& item : BDObjects::contents(object)) list.append(describeItem(object, item));
        return list;
    };

    LLSD a;
    const LLSD contents = inside(id);
    LLViewerObject* object = BDObjects::get(id);
    const BDObjects::Properties* p = BDObjects::properties(id);
    if (p) a["object"] = p->name;
    a["object_id"] = root_id;
    a["prim"] = id;
    a["link"] = BDObjects::linkNumber(object);
    if (object->isAttachment()) a["attached"] = true;
    a["may_change"] = object->permModify() && RlvActions::canEdit(object);
    a["anyone_may_add"] = object->flagAllowInventoryAdd();
    a["count"] = static_cast<S32>(contents.size());
    a["contents"] = contents;
    if (prims.size() > 1 && args["prim"].asString().empty())
    {
        LLSD linked = LLSD::emptyArray();
        for (const LLUUID& one : prims)
        {
            if (one == id) continue;
            LLSD entry;
            if (args["all_prims"].asBoolean() && !BDObjects::get(one)->flagInventoryEmpty()) entry["contents"] = inside(one);
            LLViewerObject* child = BDObjects::get(one);
            entry["link"] = BDObjects::linkNumber(child);
            entry["prim"] = one;
            entry["empty"] = child->flagInventoryEmpty();
            if (const BDObjects::Properties* props = BDObjects::properties(one)) entry["name"] = props->name;
            linked.append(entry);
        }
        a["linked_prims"] = linked;
    }
    return a;
}

LLSD readObjectText(const LLSD& args)
{
    const LLUUID id = BDObjects::find(args["object"].asString(), args["prim"].asString());
    BDObjects::refreshContents(id);
    const LLPointer<LLViewerInventoryItem> item = BDObjects::item(id, args["item"].asString());
    const bool script = item->getType() == LLAssetType::AT_LSL_TEXT;
    if (!script && item->getType() != LLAssetType::AT_NOTECARD) throw BDError("\"" + item->getName() + "\" isn't a script or a notecard.");
    LLViewerObject* prim = BDObjects::get(id);
    const LLPermissions& p = item->getPermissions();
    const bool rlv = RlvActions::hasBehaviour(script ? RLV_BHVR_VIEWSCRIPT : RLV_BHVR_VIEWNOTE) || !RlvActions::canEdit(prim)
        || (prim->isAttachment() && gRlvAttachmentLocks.isLockedAttachment(prim->getRootEdit()));
    if (auto no = BDRules::mayNotRead(script, gAgent.allowOperation(PERM_COPY, p, GP_OBJECT_MANIPULATE), gAgent.allowOperation(PERM_MODIFY, p, GP_OBJECT_MANIPULATE), rlv)) throw BDError(*no);

    LLEventMailDrop pump("BDReadObjectText." + LLUUID::generateNewID().asString(), true);
    gAssetStorage->getInvItemAsset(prim->getRegion()->getHost(), gAgent.getID(), gAgent.getSessionID(), p.getOwner(), id, item->getUUID(), item->getAssetUUID(), item->getType(),
        [name = pump.getName()](const LLUUID& asset, LLAssetType::EType, void*, S32 status, LLExtStat)
        {
            LLEventPumps::instance().post(name, LLSD().with("asset", asset).with("status", status));
        }, nullptr, true);
    const LLSD got = llcoro::suspendUntilEventOnWithTimeout(pump, 30.f, LLSD().with("timeout", true));
    if (got.has("timeout")) throw BDError("The text didn't come within 30 seconds. Try again.");
    if (got["status"].asInteger() != LL_ERR_NOERR) throw BDError("The region didn't give the text (error " + got["status"].asString() + ").");

    LLFileSystem file(got["asset"].asUUID(), item->getType());
    std::string text(llmax(0, file.getSize()), '\0');
    if (text.empty() || !file.read(reinterpret_cast<U8*>(text.data()), static_cast<S32>(text.size()))) throw BDError("The text came, but couldn't be read. Try again.");
    LLSD a;
    if (script) text.erase(llmin(text.find('\0'), text.size()));
    else
    {
        LLNotecard notecard;
        std::istringstream stream(text);
        if (!notecard.importStream(stream)) throw BDError("The notecard couldn't be read.");
        text = notecard.getText();
        if (!notecard.getItems().empty()) a["embedded_items"] = static_cast<S32>(notecard.getItems().size());
    }
    a["item"] = item->getUUID();
    a["name"] = item->getName();
    a["type"] = BDObjects::typeName(item);
    a["text"] = text;
    a["said"] = "read \"" + item->getName() + "\"";
    return a;
}
}

std::vector<BDCommand> BDCommands::objects()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, LLSD (*run)(const LLSD&))
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.worldText = true;
        c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    return {
        make("nearby_objects", BDPermission::Read, "The objects around the avatar, nearest first, each with id, name, distance, owner, scripted, touch, takes_money, prims, for_sale and hover_text. `unnamed`: still waiting for these names. The viewer only knows what is within its draw distance.",
             { { "radius", "number", "Meters (default 32, at most 256)." }, { "name", "string", "Part of the name." }, { "scripted", "boolean", "Only those with scripts." }, { "for_sale", "boolean", "Only those for sale." }, { "max", "integer", "At most this many (default 50, at most 200)." } }, nearbyObjects),
        make("object_info", BDPermission::Read, "Everything the region says about one object: as nearby_objects, and description, creator, when it was made, permissions (you_may, next_owner, may_change) and position.", { OBJECT, PRIM }, objectInfo),
        make("object_contents", BDPermission::Read, "What is inside an object, always asked afresh: each with item (its UUID), name, type, description, you_may, next_owner, and running for scripts. A linked object also gives linked_prims.",
             { OBJECT, PRIM, { "all_prims", "boolean", "Also what is inside each linked prim." } }, objectContents),
        make("read_object_text", BDPermission::SeeInventory, "The text of a notecard (takes copy permission) or a script (copy and modify) inside an object.", { OBJECT, { "item", "string", "The item inside: UUID or exact name.", true }, PRIM }, readObjectText),
    };
}
