/**
 * @file bdobjects.cpp
 * @brief Finds objects in-world and reads their contents, for programs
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

#include "bdobjects.h"

#include "bdcommand.h"

#include "llagent.h"
#include "llassetstorage.h"
#include "llavatarnamecache.h"
#include "llcachename.h"
#include "lleventcoro.h"
#include "llfilesystem.h"
#include "llinventorymodel.h"
#include "llnotecard.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llvoavatarself.h"
#include "llvoinventorylistener.h"
#include "message.h"
#include "rlvactions.h"
#include "rlvhandler.h"
#include "rlvlocks.h"
#include "roles_constants.h"

#include <map>
#include <sstream>

namespace
{
std::map<LLUUID, BDObjects::Properties> sProperties;

constexpr F64 FRESH = 120.0;
constexpr size_t PER_MESSAGE = 50, KEPT = 5000;

/// Being interested is what makes the viewer drop its old copy when it asks again.
class Interest : public LLVOInventoryListener
{
public:
    explicit Interest(LLViewerObject* object) { registerVOInventoryListener(object, nullptr); }
    void inventoryChanged(LLViewerObject*, LLInventoryObject::object_list_t*, S32, void*) override {}
};

void sendSelection(const std::vector<LLUUID>& ids, bool select)
{
    std::map<LLViewerRegion*, std::vector<U32>> regions;
    for (const LLUUID& id : ids)
    {
        LLViewerObject* object = gObjectList.findObject(id);
        // Something the person has selected stays selected.
        if (object && object->getRegion() && (select || !object->isSelected())) regions[object->getRegion()].push_back(object->getLocalID());
    }
    for (const auto& [region, locals] : regions)
    {
        for (size_t from = 0; from < locals.size(); from += PER_MESSAGE)
        {
            gMessageSystem->newMessageFast(select ? _PREHASH_ObjectSelect : _PREHASH_ObjectDeselect);
            gMessageSystem->nextBlockFast(_PREHASH_AgentData);
            gMessageSystem->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
            gMessageSystem->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
            for (size_t i = from; i < llmin(from + PER_MESSAGE, locals.size()); ++i)
            {
                gMessageSystem->nextBlockFast(_PREHASH_ObjectData);
                gMessageSystem->addU32Fast(_PREHASH_ObjectLocalID, locals[i]);
            }
            gMessageSystem->sendReliable(region->getHost());
        }
    }
}

bool isUsable(LLViewerObject* object)
{
    return object && !object->isDead() && object->getRegion() && object->getPCode() == LL_PCODE_VOLUME && (!object->isAttachment() || object->permYouOwner());
}
}

void BDObjects::forget() { sProperties.clear(); }

void BDObjects::onProperties(LLMessageSystem* msg)
{
    if (sProperties.size() > KEPT) sProperties.clear();
    const S32 count = msg->getNumberOfBlocksFast(_PREHASH_ObjectData);
    for (S32 i = 0; i < count; ++i)
    {
        LLUUID id, creator, owner, group, last;
        U32 base, own, grp, everyone, next;
        U64 created;
        msg->getUUIDFast(_PREHASH_ObjectData, _PREHASH_ObjectID, id, i);
        if (id.isNull()) continue;
        msg->getUUIDFast(_PREHASH_ObjectData, _PREHASH_CreatorID, creator, i);
        msg->getUUIDFast(_PREHASH_ObjectData, _PREHASH_OwnerID, owner, i);
        msg->getUUIDFast(_PREHASH_ObjectData, _PREHASH_GroupID, group, i);
        msg->getUUIDFast(_PREHASH_ObjectData, _PREHASH_LastOwnerID, last, i);
        msg->getU64Fast(_PREHASH_ObjectData, _PREHASH_CreationDate, created, i);
        msg->getU32Fast(_PREHASH_ObjectData, _PREHASH_BaseMask, base, i);
        msg->getU32Fast(_PREHASH_ObjectData, _PREHASH_OwnerMask, own, i);
        msg->getU32Fast(_PREHASH_ObjectData, _PREHASH_GroupMask, grp, i);
        msg->getU32Fast(_PREHASH_ObjectData, _PREHASH_EveryoneMask, everyone, i);
        msg->getU32Fast(_PREHASH_ObjectData, _PREHASH_NextOwnerMask, next, i);
        Properties& p = sProperties[id];
        p.permissions.init(creator, owner, last, group);
        p.permissions.initMasks(base, own, everyone, grp, next);
        p.sale.unpackMultiMessage(msg, _PREHASH_ObjectData, i);
        p.created = static_cast<S32>(created / 1000000);
        msg->getStringFast(_PREHASH_ObjectData, _PREHASH_Name, p.name, i);
        msg->getStringFast(_PREHASH_ObjectData, _PREHASH_Description, p.description, i);
        msg->getStringFast(_PREHASH_ObjectData, _PREHASH_TouchName, p.touch, i);
        msg->getStringFast(_PREHASH_ObjectData, _PREHASH_SitName, p.sit, i);
        p.heard = LLTimer::getTotalSeconds();
    }
}

const BDObjects::Properties* BDObjects::properties(const LLUUID& id)
{
    auto it = sProperties.find(id);
    return it == sProperties.end() ? nullptr : &it->second;
}

void BDObjects::ask(const std::vector<LLUUID>& ids, F32 seconds, bool again)
{
    const F64 asked = LLTimer::getTotalSeconds();
    const F64 since = again ? asked : asked - FRESH;
    auto waiting = [&]
    {
        std::vector<LLUUID> left;
        for (const LLUUID& id : ids)
        {
            const Properties* p = properties(id);
            if ((!p || p->heard < since) && gObjectList.findObject(id)) left.push_back(id);
        }
        return left;
    };
    std::vector<LLUUID> left = waiting();
    if (left.empty()) return;
    sendSelection(left, true);
    sendSelection(left, false);
    while (!left.empty() && LLTimer::getTotalSeconds() - asked < seconds)
    {
        llcoro::suspendUntilTimeout(0.1f);
        left = waiting();
    }
}

LLViewerObject* BDObjects::get(const LLUUID& id)
{
    LLViewerObject* object = gObjectList.findObject(id);
    if (!isUsable(object)) throw BDError("The object is gone, or too far away for the viewer to see it.");
    return object;
}

std::vector<BDRules::Thing> BDObjects::around()
{
    std::vector<BDRules::Thing> things;
    const LLVector3d here = gAgent.getPositionGlobal();
    for (S32 i = 0; i < gObjectList.getNumObjects(); ++i)
    {
        LLViewerObject* object = gObjectList.getObject(i);
        if (!isUsable(object) || object->getRootEdit() != object) continue;
        const Properties* p = properties(object->getID());
        things.push_back({ object->getID(), p ? p->name : "", static_cast<F32>((object->getPositionGlobal() - here).magVec()) });
    }
    return things;
}

LLUUID BDObjects::find(const std::string& object, const std::string& prim)
{
    LLUUID id;
    if (LLUUID::validate(object))
    {
        id.set(object);
        // What the avatar wears may be given by its inventory item too.
        if (!gObjectList.findObject(id) && isAgentAvatarValid())
        {
            if (const LLViewerObject* worn = gAgentAvatarp->getWornAttachment(id)) id = worn->getID();
        }
        if (!isUsable(gObjectList.findObject(id))) throw BDError("No object here has the UUID " + object + ".");
    }
    else
    {
        std::vector<LLUUID> ids;
        for (const BDRules::Thing& thing : around()) ids.push_back(thing.id);
        ask(ids, 10.f);
        id = BDRules::pick(around(), object, "object");
    }
    if (prim.empty()) return id;

    LLViewerObject* root = get(id)->getRootEdit();
    const LLUUID root_id = root->getID();
    std::vector<LLUUID> prims{ root_id };
    for (LLViewerObject* child : root->getChildren())
    {
        if (!child->isAvatar()) prims.push_back(child->getID());
    }
    S32 number = 0;
    if (prim.size() <= 4 && prim.find_first_not_of("0123456789") == std::string::npos && LLStringUtil::convertToS32(prim, number))
    {
        if (number < (prims.size() > 1 ? 1 : 0) || number > static_cast<S32>(prims.size())) throw BDError("It has no link number " + prim + ".");
        return prims[number ? number - 1 : 0];
    }
    if (!LLUUID::validate(prim)) ask(prims, 10.f);
    std::vector<BDRules::Thing> things;
    for (const LLUUID& one : prims)
    {
        const Properties* p = properties(one);
        things.push_back({ one, p ? p->name : "" });
    }
    return BDRules::pick(things, prim, "linked prim");
}

S32 BDObjects::linkNumber(LLViewerObject* prim)
{
    LLViewerObject* root = prim->getRootEdit();
    S32 number = 1;
    if (prim == root) return root->getChildren().empty() ? 0 : 1;
    for (LLViewerObject* child : root->getChildren())
    {
        if (child->isAvatar()) continue;
        ++number;
        if (child == prim) return number;
    }
    return 0;
}

void BDObjects::refreshContents(const LLUUID& prim)
{
    constexpr F64 LONGEST = 30.0;
    const F64 start = LLTimer::getTotalSeconds();
    auto settle = [&]
    {
        while (get(prim)->isInventoryPending())
        {
            if (LLTimer::getTotalSeconds() - start > LONGEST) throw BDError("The region didn't say what is inside. Try again.");
            llcoro::suspendUntilTimeout(0.1f);
        }
    };
    settle(); // an answer already on its way may be from before the last change
    Interest interest(get(prim));
    get(prim)->dirtyInventory();
    get(prim)->requestInventory();
    settle();
    if (!get(prim)->getInventoryRoot()) throw BDError("The region didn't say what is inside. Try again.");
}

std::vector<LLPointer<LLViewerInventoryItem>> BDObjects::contents(LLViewerObject* prim)
{
    LLInventoryObject::object_list_t objects;
    prim->getInventoryContents(objects);
    std::vector<LLPointer<LLViewerInventoryItem>> items;
    for (const auto& object : objects)
    {
        if (auto* item = dynamic_cast<LLViewerInventoryItem*>(object.get())) items.emplace_back(item);
    }
    return items;
}

LLPointer<LLViewerInventoryItem> BDObjects::item(const LLUUID& prim, const std::string& wanted)
{
    std::vector<BDRules::Thing> things;
    const auto items = contents(get(prim));
    for (const auto& one : items) things.push_back({ one->getUUID(), one->getName() });
    const LLUUID id = BDRules::pick(things, wanted, "item");
    for (const auto& one : items)
    {
        if (one->getUUID() == id) return one;
    }
    return nullptr;
}

namespace
{
BDObjects::Text fetchText(const LLHost& host, const LLUUID& owner, const LLUUID& task, const LLUUID& item, const LLUUID& asset_id, LLAssetType::EType type)
{
    LLEventMailDrop pump("BDReadText." + LLUUID::generateNewID().asString(), true);
    gAssetStorage->getInvItemAsset(host, gAgent.getID(), gAgent.getSessionID(), owner, task, item, asset_id, type,
        [name = pump.getName()](const LLUUID& asset, LLAssetType::EType, void*, S32 status, LLExtStat)
        {
            LLEventPumps::instance().post(name, LLSD().with("asset", asset).with("status", status));
        }, nullptr, true);
    const LLSD got = llcoro::suspendUntilEventOnWithTimeout(pump, 30.f, LLSD().with("timeout", true));
    if (got.has("timeout")) throw BDError("The text didn't come within 30 seconds. Try again.");
    if (got["status"].asInteger() != LL_ERR_NOERR) throw BDError("Second Life didn't give the text (error " + got["status"].asString() + ").");

    LLFileSystem file(got["asset"].asUUID(), type);
    BDObjects::Text a;
    a.text.assign(llmax(0, file.getSize()), '\0');
    if (a.text.empty() || !file.read(reinterpret_cast<U8*>(a.text.data()), static_cast<S32>(a.text.size()))) throw BDError("The text came, but couldn't be read. Try again.");
    if (type == LLAssetType::AT_LSL_TEXT) a.text.erase(llmin(a.text.find('\0'), a.text.size()));
    else
    {
        LLNotecard notecard;
        std::istringstream stream(a.text);
        if (!notecard.importStream(stream)) throw BDError("The notecard couldn't be read.");
        a.text = notecard.getText();
        a.embedded = notecard.getItems();
    }
    return a;
}

/// Whether it is a script. Throws if it is neither that nor a notecard, or if it may not be read.
bool mayRead(const LLViewerInventoryItem* item, bool rlv_stops_it)
{
    const bool script = item->getType() == LLAssetType::AT_LSL_TEXT;
    if (!script && item->getType() != LLAssetType::AT_NOTECARD) throw BDError("\"" + item->getName() + "\" isn't a script or a notecard.");
    const LLPermissions& p = item->getPermissions();
    const bool rlv = rlv_stops_it || RlvActions::hasBehaviour(script ? RLV_BHVR_VIEWSCRIPT : RLV_BHVR_VIEWNOTE);
    if (auto no = BDRules::mayNotRead(script, gAgent.allowOperation(PERM_COPY, p, GP_OBJECT_MANIPULATE), gAgent.allowOperation(PERM_MODIFY, p, GP_OBJECT_MANIPULATE), rlv)) throw BDObjects::MayNotRead(*no);
    return script;
}
}

BDObjects::Text BDObjects::readText(const LLUUID& prim_id, const LLUUID& item_id)
{
    const LLPointer<LLViewerInventoryItem> item = BDObjects::item(prim_id, item_id.asString());
    LLViewerObject* prim = get(prim_id);
    mayRead(item, !RlvActions::canEdit(prim) || (prim->isAttachment() && gRlvAttachmentLocks.isLockedAttachment(prim->getRootEdit())));
    return fetchText(prim->getRegion()->getHost(), item->getPermissions().getOwner(), prim_id, item_id, item->getAssetUUID(), item->getType());
}

BDObjects::Text BDObjects::readInventoryText(const LLUUID& item_id)
{
    const LLViewerInventoryItem* item = gInventory.getItem(item_id);
    if (!item) throw BDError("The item is gone.");
    const bool script = mayRead(item, false);
    if (!script && item->getAssetUUID().isNull()) return {}; // a new notecard that nobody has written in
    return fetchText(LLHost(), item->getPermissions().getOwner(), LLUUID::null, item_id, item->getAssetUUID(), item->getType());
}

std::string BDObjects::stamp(const LLInventoryItem* item)
{
    return item->getAssetUUID().asString() + std::to_string(item->getType()) + "/" + std::to_string(item->getCreationDate()) + "/" + std::to_string(item->getPermissions().getMaskNextOwner()) + "/" + item->getName() + "/" + item->getDescription();
}

std::string BDObjects::personName(const LLUUID& id, bool group, bool wait)
{
    if (id.isNull()) return "";
    if (id == gAgent.getID()) return "you";
    if (!group && !RlvActions::canShowName(RlvActions::SNC_DEFAULT, id)) return "";
    for (int tries = 0; tries < 20; ++tries)
    {
        std::string name;
        LLAvatarName avatar;
        if (group ? gCacheName->getGroupName(id, name) : LLAvatarNameCache::get(id, &avatar)) return group ? name : avatar.getUserName();
        if (!wait) break;
        llcoro::suspendUntilTimeout(0.1f);
    }
    return "";
}

void BDObjects::askOwnerNames(const std::vector<LLUUID>& objects, F32 seconds)
{
    std::map<LLUUID, bool> owners; // and whether it's a group
    for (const LLUUID& id : objects)
    {
        const Properties* p = properties(id);
        if (!p) continue;
        const bool group = p->permissions.isGroupOwned();
        const LLUUID owner = group ? p->permissions.getGroup() : p->permissions.getOwner();
        if (owner.notNull() && owner != gAgent.getID()) owners[owner] = group;
    }
    const F64 start = LLTimer::getTotalSeconds();
    while (true)
    {
        // Looking for a name also asks for it.
        for (auto it = owners.begin(); it != owners.end();)
        {
            std::string name;
            LLAvatarName avatar;
            it = (it->second ? gCacheName->getGroupName(it->first, name) : LLAvatarNameCache::get(it->first, &avatar)) ? owners.erase(it) : std::next(it);
        }
        if (owners.empty() || LLTimer::getTotalSeconds() - start > seconds) return;
        llcoro::suspendUntilTimeout(0.1f);
    }
}

std::string BDObjects::typeName(const LLInventoryItem* item)
{
    if (item->getIsLinkType()) return "link";
    switch (item->getType())
    {
    case LLAssetType::AT_LSL_TEXT:
    case LLAssetType::AT_LSL_BYTECODE: return "script";
    case LLAssetType::AT_NOTECARD: return "notecard";
    case LLAssetType::AT_CALLINGCARD: return "calling card";
    case LLAssetType::AT_BODYPART: return "body part";
    case LLAssetType::AT_CLOTHING: return "clothing";
    case LLAssetType::AT_OBJECT: return "object";
    case LLAssetType::AT_TEXTURE: return "texture";
    case LLAssetType::AT_SOUND: return "sound";
    case LLAssetType::AT_LANDMARK: return "landmark";
    case LLAssetType::AT_ANIMATION: return "animation";
    case LLAssetType::AT_GESTURE: return "gesture";
    case LLAssetType::AT_SETTINGS: return "settings";
    case LLAssetType::AT_MATERIAL: return "material";
    default: return "other";
    }
}

LLSD BDObjects::youMay(const LLPermissions& permissions)
{
    LLSD may = LLSD::emptyArray();
    if (gAgent.allowOperation(PERM_COPY, permissions, GP_OBJECT_MANIPULATE)) may.append("copy");
    if (gAgent.allowOperation(PERM_MODIFY, permissions, GP_OBJECT_MANIPULATE)) may.append("modify");
    if (gAgent.allowOperation(PERM_TRANSFER, permissions, GP_OBJECT_MANIPULATE)) may.append("transfer");
    return may;
}

LLSD BDObjects::nextOwner(const LLPermissions& permissions)
{
    LLSD may = LLSD::emptyArray();
    const U32 mask = permissions.getMaskNextOwner();
    if (mask & PERM_COPY) may.append("copy");
    if (mask & PERM_MODIFY) may.append("modify");
    if (mask & PERM_TRANSFER) may.append("transfer");
    return may;
}
