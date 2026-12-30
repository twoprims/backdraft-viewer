/**
 * @file bdcommands_wearing.cpp
 * @brief Programs: what the avatar wears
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

#include "fslslbridge.h"
#include "llagentwearables.h"
#include "llappearancemgr.h"
#include "lleventcoro.h"
#include "llinventorybridge.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "llnotifications.h"
#include "llviewerjointattachment.h"
#include "llviewerobject.h"
#include "llvoavatarself.h"
#include "rlvactions.h"
#include "rlvcommon.h"
#include "rlvlocks.h"

namespace
{
constexpr F64 CONFIRM = 20.0;

std::string quoted(const std::string& name) { return "\"" + name + "\""; }

void ready()
{
    BDCommands::mustBeOn();
    BDCommands::mayLookInInventory();
    if (!isAgentAvatarValid() || !gAgentWearables.areWearablesLoaded()) throw BDError("The avatar isn't there yet. Try again in a moment.");
}

struct Worn { LLUUID id; std::string name, where, kind; S32 layer = 0, layers = 0; LLUUID object; };

std::vector<Worn> allWorn()
{
    std::vector<Worn> all;
    for (S32 i = 0; i < LLWearableType::WT_COUNT; ++i)
    {
        const auto type = static_cast<LLWearableType::EType>(i);
        const S32 count = static_cast<S32>(gAgentWearables.getWearableCount(type));
        for (S32 layer = 0; layer < count; ++layer) // the last is on top
        {
            const LLUUID id = gAgentWearables.getWearableItemID(type, layer);
            const LLViewerInventoryItem* item = gInventory.getItem(id);
            const bool body = LLWearableType::getInstance()->getAssetType(type) == LLAssetType::AT_BODYPART;
            all.push_back({ id, item ? item->getName() : "", LLWearableType::getInstance()->getTypeName(type), body ? "body part" : "clothing", count - layer, count });
        }
    }
    for (const auto& [number, point] : gAgentAvatarp->mAttachmentPoints)
    {
        if (!point) continue;
        for (const auto& object : point->mAttachedObjects)
        {
            if (!object) continue;
            const LLUUID id = object->getAttachmentItemID();
            const LLViewerInventoryItem* item = gInventory.getItem(id);
            all.push_back({ id, item ? item->getName() : object->getAttachmentItemName(), (point->getIsHUDAttachment() ? "HUD " : "") + point->getName(), object->isTempAttachment() ? "temporary" : point->getIsHUDAttachment() ? "hud" : "object", 0, 0, object->getID() });
        }
    }
    return all;
}

std::vector<BDRules::Thing> things()
{
    std::vector<BDRules::Thing> all;
    for (const Worn& one : allWorn()) all.push_back({ one.id, one.name });
    return all;
}

bool isWorn(const LLUUID& id)
{
    const auto all = things();
    return std::any_of(all.begin(), all.end(), [&](const BDRules::Thing& one) { return one.id == id; });
}

LLSD names(const std::vector<BDRules::Thing>& things)
{
    LLSD list = LLSD::emptyArray();
    for (const BDRules::Thing& thing : things) list.append(LLSD().with("name", thing.name).with("id", thing.id));
    return list;
}

/// Outfits change bit by bit. Done when nothing has changed for a while, and `begun` says it has started.
void settle(F64 seconds, const std::function<bool()>& begun)
{
    const F64 start = LLTimer::getTotalSeconds();
    F64 since = start;
    auto last = things();
    while (LLTimer::getTotalSeconds() - start < seconds)
    {
        llcoro::suspendUntilTimeout(0.5f);
        if (!isAgentAvatarValid()) throw BDError("The avatar is gone.");
        const auto is = things();
        const F64 now = LLTimer::getTotalSeconds();
        if (is.size() != last.size() || !BDRules::missing(is, last).empty()) since = now;
        last = is;
        if (begun() && now - since > 2.5) return;
    }
}

LLSD changedFrom(const std::vector<BDRules::Thing>& before)
{
    const auto after = things();
    return LLSD().with("came_on", names(BDRules::missing(after, before))).with("came_off", names(BDRules::missing(before, after)));
}

LLSD wearing(const LLSD&)
{
    ready();
    LLSD list = LLSD::emptyArray();
    S32 attached = 0;
    for (const Worn& one : allWorn())
    {
        if (one.layers == 0) ++attached;
        LLSD a = LLSD().with("where", one.where).with("kind", one.kind).with("name", one.name).with("id", one.id);
        if (gInventory.getItem(one.id))
        {
            a["path"] = BDCommands::inventoryPath(one.id);
            if (RlvActions::isRlvEnabled() && !rlvPredCanRemoveItem(one.id)) a["locked"] = true;
        }
        if (one.object.notNull()) a["object_id"] = one.object;
        if (one.layers > 1) a.with("layer", one.layer).with("layers", one.layers);
        list.append(a);
    }
    return LLSD().with("worn", list).with("attachments_left", llmax(0, gAgentAvatarp->getMaxAttachments() - attached));
}

LLSD wearFolder(const LLUUID& id, bool replace)
{
    BDCommands::loadInventoryTree(id);
    ready();
    LLViewerInventoryCategory* cat = gInventory.getCategory(id);
    if (!cat) throw BDError("The folder is gone.");
    const std::string name = cat->getName();
    LLAppearanceMgr& appearance = LLAppearanceMgr::instance();
    if (appearance.isOutfitLocked() || gAgentWearables.isCOFChangeInProgress()) throw BDError("The outfit is still changing. Try again in a moment.");
    if (replace ? !appearance.getCanReplaceCOF(id) : !LLAppearanceMgr::getCanAddToCOF(id)) throw BDError("There is nothing in " + quoted(name) + " to put on.");
    const auto before = things();
    appearance.wearInventoryCategory(cat, false, !replace);
    settle(45.0, [&] { const auto is = things(); return !BDRules::missing(is, before).empty() || !BDRules::missing(before, is).empty(); });
    const LLSD a = changedFrom(before);
    if (a["came_on"].size() + a["came_off"].size() == 0) throw BDError("Second Life was asked, but what is worn hasn't changed. RLV may not allow it.");
    return LLSD(a).with("said", (replace ? "changed into " : "put on ") + quoted(name));
}

LLSD wear(const LLSD& args)
{
    const std::string mode = args.has("mode") ? args["mode"].asString() : "add";
    if (mode != "add" && mode != "wear" && mode != "replace_outfit") throw BDError("`mode` is add, wear or replace_outfit.");
    LLUUID id = BDCommands::findEntry(args["item"].asString());
    if (const LLViewerInventoryItem* link = gInventory.getItem(id); link && link->getIsLinkType()) id = link->getLinkedUUID();
    ready();
    const LLInventoryObject* object = gInventory.getObject(id);
    if (!object) throw BDError("What the link points to isn't there.");
    const std::string name = object->getName();
    if (!gInventory.isObjectDescendentOf(id, gInventory.getRootFolderID())) throw BDError(quoted(name) + " is in the Library. Copy it first.");
    if (gInventory.isObjectDescendentOf(id, gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH))) throw BDError(quoted(name) + " is in the Trash.");

    if (gInventory.getCategory(id))
    {
        if (args.has("point")) throw BDError("`point` is for one object.");
        if (mode == "wear") throw BDError("With a folder, `mode` is add or replace_outfit.");
        return wearFolder(id, mode == "replace_outfit");
    }
    if (mode == "replace_outfit") throw BDError("replace_outfit takes a folder.");
    LLViewerInventoryItem* item = gInventory.getItem(id);
    const LLAssetType::EType type = item->getType();
    const bool attaches = type == LLAssetType::AT_OBJECT, replace = mode == "wear";
    if (!attaches && type != LLAssetType::AT_CLOTHING && type != LLAssetType::AT_BODYPART) throw BDError(quoted(name) + " can't be worn.");
    if (!item->isFinished()) throw BDError("Second Life hasn't sent all about " + quoted(name) + " yet. Try again.");
    if (isWorn(id)) return LLSD().with("id", id).with("said", quoted(name) + " is already worn");
    if (!rlvPredCanWearItem(item, type == LLAssetType::AT_BODYPART || replace ? RLV_WEAR_REPLACE : RLV_WEAR_ADD) && RlvActions::isRlvEnabled()) throw BDError("RLV doesn't allow wearing " + quoted(name) + " now.");

    LLViewerJointAttachment* point = nullptr;
    if (args.has("point"))
    {
        if (!attaches) throw BDError("`point` is for objects.");
        std::map<S32, std::string> points;
        for (const auto& [number, one] : gAgentAvatarp->mAttachmentPoints) if (one) points[number] = one->getName();
        const S32 number = BDRules::point(points, args["point"].asString());
        if (!number)
        {
            std::string all;
            for (const auto& [n, called] : points) all += (all.empty() ? "" : ", ") + called + " (" + std::to_string(n) + ")";
            throw BDError("No attachment point is called \"" + args["point"].asString() + "\". There are: " + all + ".");
        }
        point = gAgentAvatarp->mAttachmentPoints[number];
        if (RlvActions::isRlvEnabled() && !(gRlvAttachmentLocks.canAttach(point) & (replace ? RLV_WEAR_REPLACE : RLV_WEAR_ADD))) throw BDError("RLV doesn't allow attaching to that point now.");
    }
    if (attaches && !gAgentAvatarp->canAttachMoreObjects()) throw BDError("Nothing more can be attached: " + std::to_string(gAgentAvatarp->getMaxAttachments()) + " is the most. Something has to come off first.");
    if (type == LLAssetType::AT_CLOTHING && !replace && !gAgentWearables.canAddWearable(item->getWearableType())) throw BDError("No more clothing fits on that layer. Something has to come off first, or use mode wear.");

    const auto before = things();
    if (attaches)
    {
        S32 number = 0;
        for (const auto& [n, one] : gAgentAvatarp->mAttachmentPoints) if (point && one == point) number = n;
        // What the viewer's own "Attach To" does, with yes to its question: the program has already said which it wants.
        const LLSD payload = LLSD().with("item_id", id).with("attachment_point", number).with("is_add", !replace);
        LLNotifications::instance().forceResponse(LLNotification::Params("ReplaceAttachment").payload(payload), 0);
    }
    else LLAppearanceMgr::instance().wearItemsOnAvatar({ id }, true, replace, new LLUpdateAppearanceOnDestroy());
    settle(CONFIRM, [&] { return isWorn(id); });
    if (!isWorn(id)) throw BDError("Second Life was asked, but " + quoted(name) + " isn't on after 20 seconds. Look with wearing before trying again.");
    LLSD a = changedFrom(before).with("id", id).with("said", "put on " + quoted(name));
    for (const Worn& one : allWorn()) if (one.id == id) a["where"] = one.where;
    return a;
}

LLSD takeOff(const LLSD& args)
{
    LLUUID id = BDCommands::findEntry(args["item"].asString());
    if (const LLViewerInventoryItem* link = gInventory.getItem(id); link && link->getIsLinkType()) id = link->getLinkedUUID();
    const bool folder = gInventory.getCategory(id) != nullptr;
    if (folder) BDCommands::loadInventoryTree(id);
    ready();
    const LLInventoryObject* object = gInventory.getObject(id);
    if (!object) throw BDError("What the link points to isn't there.");
    const std::string name = object->getName();
    const auto before = things();
    if (folder)
    {
        if (!LLAppearanceMgr::getCanRemoveFromCOF(id)) return LLSD().with("id", id).with("said", "nothing from " + quoted(name) + " is worn that can come off");
        LLAppearanceMgr::instance().takeOffOutfit(id);
    }
    else
    {
        const LLViewerInventoryItem* item = gInventory.getItem(id);
        if (!isWorn(id)) return LLSD().with("id", id).with("said", quoted(name) + " isn't worn");
        if (item->getType() == LLAssetType::AT_BODYPART) throw BDError("A body part can't come off. Wear another in its place.");
        if (RlvActions::isRlvEnabled() && !rlvPredCanRemoveItem(id)) throw BDError("RLV holds " + quoted(name) + " on.");
        if (FSLSLBridge::instance().canUseBridge() && FSLSLBridge::instance().getBridge()->getUUID() == id) throw BDError("That is Backdraft's own bridge. It stays on.");
        LLAppearanceMgr::instance().removeItemsFromAvatar({ id });
    }
    settle(CONFIRM, [&] { return folder ? !BDRules::missing(before, things()).empty() : !isWorn(id); });
    const LLSD a = changedFrom(before);
    if (folder ? a["came_off"].size() == 0 : isWorn(id)) throw BDError("Second Life was asked, but " + quoted(name) + " is still on after 20 seconds. Look with wearing.");
    return LLSD(a).with("id", id).with("said", "took off " + quoted(name));
}

LLSD reorderLayer(const LLSD& args)
{
    ready();
    const LLUUID id = gInventory.getLinkedItemID(BDCommands::findInventory(args["item"].asString(), false));
    const auto find = [&]
    {
        for (const Worn& one : allWorn()) if (one.id == id) return one;
        throw BDError("It isn't worn.");
    };
    const Worn is = find();
    if (is.kind != "clothing") throw BDError("Only clothing has layers.");
    const S32 to = BDRules::moved(args["move"].asString(), is.layer - 1, is.layers);
    if (to == is.layer - 1) return LLSD().with("id", id).with("layer", is.layer).with("layers", is.layers).with("said", quoted(is.name) + " is there already");
    const LLWearableType::EType type = gInventory.getItem(id) ? gInventory.getItem(id)->getWearableType() : LLWearableType::WT_INVALID;
    if (type == LLWearableType::WT_INVALID) throw BDError("The item is gone.");
    if (RlvActions::isRlvEnabled() && gRlvWearableLocks.hasLockedWearable(type)) throw BDError("RLV holds something on that layer.");
    LLViewerInventoryItem* link = nullptr;
    LLInventoryModel::item_array_t links = gInventory.collectLinksTo(id);
    for (const auto& one : links) if (gInventory.isObjectDescendentOf(one->getUUID(), LLAppearanceMgr::instance().getCOF())) link = one;
    // The viewer counts from the skin outwards
    if (!link || !LLAppearanceMgr::instance().reorderWearable(link, static_cast<U32>(is.layers - 1 - to))) throw BDError("The viewer didn't move it.");
    const Worn now = find();
    return LLSD().with("id", id).with("layer", now.layer).with("layers", now.layers).with("said", "moved " + quoted(is.name));
}
}

std::vector<BDCommand> BDCommands::wearing()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, LLSD (*run)(const LLSD&))
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission == BDPermission::Change;
        c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const BDParam ITEM{ "item", "string", "Its path or UUID. A link counts as what it points to.", true };
    return {
        make("wearing", BDPermission::SeeInventory, "What the avatar wears: body parts, clothing by layer (1 is on top), attachments by point, HUDs and temporary attachments. object_id: an attachment itself, for object_contents and the like (they take `id` too). locked: RLV holds it on.", {}, ::wearing),
        make("wear", BDPermission::Change, "Puts on clothing, a body part or an object, or everything in a folder. Body parts always replace their kind. `came_on` and `came_off` say what changed.", {
            ITEM, { "mode", "string", "add (the default): beside what is worn. wear: in place of what is on the same layer or point. replace_outfit: a folder in place of the whole outfit, HUDs too; body parts stay unless the folder has others." },
            { "point", "string", "One object: the attachment point instead of its own, by name (\"left hand\", \"HUD top left\") or number." } }, wear),
        make("take_off", BDPermission::Change, "Takes off clothing or an attachment, or everything worn from a folder. Body parts stay, and what RLV holds on.", { ITEM }, takeOff),
        make("reorder_layer", BDPermission::Change, "Moves worn clothing (a tattoo, a shirt) up or down among what is worn on the same layer. The top one is drawn over the others. `wearing` tells layer and layers.", { ITEM, { "move", "string", "up, down, top, bottom, or its new place from the top (1).", true } }, reorderLayer),
    };
}
