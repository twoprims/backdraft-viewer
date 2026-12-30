/**
 * @file bdcommands_inventory.cpp
 * @brief Programs: looking around in the inventory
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

#include "lleventcoro.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "llinventorymodelbackgroundfetch.h"
#include "rlvactions.h"
#include "rlvhandler.h"

#include <sstream>

namespace
{
void mayLook()
{
    if (!gInventory.isInventoryUsable()) throw BDError("The inventory isn't ready yet. Try again in a moment.");
    if (RlvActions::hasBehaviour(RLV_BHVR_SHOWINV)) throw BDError("RLV doesn't allow looking at the inventory now.");
}

std::string pathOf(const LLUUID& id)
{
    std::string path;
    LLUUID at = id;
    for (int depth = 0; depth < 100 && at.notNull(); ++depth)
    {
        const LLInventoryObject* object = gInventory.getObject(at);
        if (!object) break;
        path = "/" + (at == gInventory.getRootFolderID() ? std::string("My Inventory") : object->getName()) + path;
        at = object->getParentUUID();
    }
    return path;
}

/// Waits until the viewer has what is in the folder.
}

void BDCommands::loadInventory(const LLUUID& folder)
{
    const F64 start = LLTimer::getTotalSeconds();
    F64 forced = start;
    while (true)
    {
        LLViewerInventoryCategory* cat = gInventory.getCategory(folder);
        if (!cat) throw BDError("The folder is gone.");
        if (cat->getVersion() != LLViewerInventoryCategory::VERSION_UNKNOWN) return;
        if (LLTimer::getTotalSeconds() - start > 20.0) throw BDError("Second Life didn't send what is in \"" + cat->getName() + "\". Try again.");
        cat->fetch();
        // After an answer that was out of date the viewer has no version for the folder, and fetch() does nothing until its
        // timer of 3 minutes runs out. With no request on its way, ask again anyway.
        if (LLTimer::getTotalSeconds() - forced > 2.0 && cat->getFetching() == LLViewerInventoryCategory::FETCH_NONE)
        {
            forced = LLTimer::getTotalSeconds();
            LLInventoryModelBackgroundFetch::instance().scheduleFolderFetch(folder, true);
        }
        llcoro::suspendUntilTimeout(0.25f);
    }
}

void BDCommands::loadItem(const LLUUID& id)
{
    const F64 start = LLTimer::getTotalSeconds();
    F64 asked = 0.0;
    while (LLTimer::getTotalSeconds() - start < 10.0)
    {
        const LLViewerInventoryItem* item = gInventory.getItem(id);
        if (!item || item->isFinished()) return;
        if (LLTimer::getTotalSeconds() - asked > 3.0)
        {
            item->fetchFromServer();
            asked = LLTimer::getTotalSeconds();
        }
        llcoro::suspendUntilTimeout(0.1f);
    }
}

void BDCommands::loadInventoryTree(const LLUUID& folder)
{
    constexpr size_t MOST = 500;
    std::vector<LLUUID> folders{ folder };
    for (size_t i = 0; i < folders.size(); ++i)
    {
        if (folders.size() > MOST) throw BDError("That folder has more than " + std::to_string(MOST) + " folders in it. Take a part of it.");
        loadInventory(folders[i]);
        LLInventoryModel::cat_array_t* cats = nullptr;
        LLInventoryModel::item_array_t* items = nullptr;
        gInventory.getDirectDescendentsOf(folders[i], cats, items);
        if (cats) for (const auto& cat : *cats) folders.push_back(cat->getUUID());
    }
}

std::string BDCommands::inventoryPath(const LLUUID& id) { return pathOf(id); }
void BDCommands::mayLookInInventory() { mayLook(); }

namespace
{
LLUUID find(const std::string& wanted, bool items_too, bool folders_too)
{
    mayLook();
    const std::string kind = items_too && folders_too ? "item or folder" : items_too ? "item" : "folder";
    if (LLUUID::validate(wanted))
    {
        const LLUUID id(wanted);
        if (!(items_too && gInventory.getItem(id)) && !(folders_too && gInventory.getCategory(id))) throw BDError("No inventory " + kind + " has the UUID " + wanted + ".");
        return id;
    }
    std::vector<std::string> parts;
    std::istringstream stream(wanted);
    for (std::string part; std::getline(stream, part, '/');)
    {
        if (!part.empty()) parts.push_back(part);
    }
    LLUUID at = gInventory.getRootFolderID();
    size_t from = 0;
    if (!parts.empty() && parts[0] == "My Inventory") from = 1;
    else if (!parts.empty() && parts[0] == "Library") { from = 1; at = gInventory.getLibraryRootFolderID(); }
    if (items_too && parts.size() <= from) throw BDError("\"" + wanted + "\" isn't an item. Give its path or its UUID.");
    for (size_t i = from; i < parts.size(); ++i)
    {
        BDCommands::loadInventory(at);
        LLInventoryModel::cat_array_t* cats = nullptr;
        LLInventoryModel::item_array_t* items = nullptr;
        gInventory.getDirectDescendentsOf(at, cats, items);
        std::vector<BDRules::Thing> things;
        const bool last = i + 1 == parts.size();
        if (last && items_too && items) for (const auto& item : *items) things.push_back({ item->getUUID(), item->getName() });
        if ((!last || folders_too) && cats) for (const auto& cat : *cats) things.push_back({ cat->getUUID(), cat->getName() });
        at = BDRules::pick(things, parts[i], last ? kind : "folder");
    }
    return at;
}
}

namespace
{
/// Found, and with everything about it: what a link points to as well.
LLUUID findWhole(const std::string& wanted, bool folders_too)
{
    const LLUUID id = find(wanted, true, folders_too);
    BDCommands::loadItem(id);
    if (const LLViewerInventoryItem* item = gInventory.getItem(id); item && item->getIsLinkType()) BDCommands::loadItem(item->getLinkedUUID());
    return id;
}
}

LLUUID BDCommands::findInventory(const std::string& wanted, bool folder) { return folder ? find(wanted, false, true) : findWhole(wanted, false); }
LLUUID BDCommands::findEntry(const std::string& wanted) { return findWhole(wanted, true); }

namespace
{
LLSD describeFolder(const LLViewerInventoryCategory* cat)
{
    LLSD a = LLSD().with("name", cat->getName()).with("id", cat->getUUID()).with("type", "folder");
    if (cat->getPreferredType() != LLFolderType::FT_NONE) a["system"] = LLFolderType::lookup(cat->getPreferredType());
    LLInventoryModel::cat_array_t* cats = nullptr;
    LLInventoryModel::item_array_t* items = nullptr;
    gInventory.getDirectDescendentsOf(cat->getUUID(), cats, items);
    if (cat->getVersion() != LLViewerInventoryCategory::VERSION_UNKNOWN && cats && items)
    {
        a["folders"] = static_cast<S32>(cats->size());
        a["items"] = static_cast<S32>(items->size());
    }
    return a;
}

LLSD describeItem(const LLViewerInventoryItem* item)
{
    LLSD a = LLSD().with("name", item->getName()).with("id", item->getUUID()).with("type", BDObjects::typeName(item));
    if (item->getIsLinkType())
    {
        const std::string to = pathOf(item->getLinkedUUID());
        if (!to.empty()) a["link_to"] = to;
        return a;
    }
    if (!item->getDescription().empty()) a["description"] = item->getDescription();
    a["you_may"] = BDObjects::youMay(item->getPermissions());
    a["created"] = LLDate(static_cast<F64>(item->getCreationDate())).asString();
    if (get_is_item_worn(item->getUUID())) a["worn"] = true;
    return a;
}

LLSD listFolder(const LLSD& args)
{
    const LLUUID id = BDCommands::findInventory(args["folder"].asString(), true);
    BDCommands::loadInventory(id);
    const size_t most = args.has("max") ? llclamp(args["max"].asInteger(), 1, 1000) : 200;
    LLInventoryModel::cat_array_t* cats = nullptr;
    LLInventoryModel::item_array_t* items = nullptr;
    gInventory.getDirectDescendentsOf(id, cats, items);
    LLSD entries = LLSD::emptyArray();
    size_t all = 0;
    if (cats) for (const auto& cat : *cats) if (++all <= most) entries.append(describeFolder(cat));
    if (items) for (const auto& item : *items) if (++all <= most) entries.append(describeItem(item));
    LLSD a = LLSD().with("path", pathOf(id)).with("id", id).with("entries", entries);
    if (all > most) a["more"] = true;
    return a;
}

class ByName : public LLInventoryCollectFunctor
{
public:
    ByName(const std::string& name, const std::string& type) : mName(name), mType(type) {}
    bool operator()(LLInventoryCategory* cat, LLInventoryItem* item) override
    {
        if (item) return (mType.empty() || mType == BDObjects::typeName(item)) && BDRules::matches(item->getName(), mName);
        return cat && (mType.empty() || mType == "folder") && BDRules::matches(cat->getName(), mName);
    }

private:
    std::string mName, mType;
};

LLSD findItems(const LLSD& args)
{
    mayLook();
    const std::string where = args["folder"].asString();
    const LLUUID in = where.empty() ? gInventory.getRootFolderID() : BDCommands::findInventory(where, true);
    const size_t most = args.has("max") ? llclamp(args["max"].asInteger(), 1, 500) : 50;
    const LLUUID outfit = gInventory.findCategoryUUIDForType(LLFolderType::FT_CURRENT_OUTFIT);
    const LLUUID trash = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);
    auto leftOut = [&](const LLUUID& id)
    {
        if (where.empty() && gInventory.isObjectDescendentOf(id, outfit)) return true;
        return !args["include_trash"].asBoolean() && in != trash && gInventory.isObjectDescendentOf(id, trash) && !gInventory.isObjectDescendentOf(in, trash);
    };
    ByName wanted(args["name"].asString(), args["type"].asString());
    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    gInventory.collectDescendentsIf(in, cats, items, LLInventoryModel::INCLUDE_TRASH, wanted);
    LLSD found = LLSD::emptyArray();
    size_t all = 0;
    for (const auto& cat : cats) if (!leftOut(cat->getUUID()) && ++all <= most) found.append(describeFolder(cat).with("path", pathOf(cat->getUUID())));
    for (const auto& item : items) if (!leftOut(item->getUUID()) && ++all <= most) found.append(describeItem(item).with("path", pathOf(item->getUUID())));
    LLSD a = LLSD().with("found", found);
    if (all > most) a["more"] = true;
    if (!LLInventoryModelBackgroundFetch::instance().inventoryFetchCompleted()) a["still_loading"] = true;
    return a;
}
}

std::vector<BDCommand> BDCommands::inventory()
{
    BDCommand list;
    list.name = "list_folder";
    list.permission = BDPermission::SeeInventory;
    list.description = "What is in an inventory folder: its folders first, then its items, each with name, id and type.";
    list.params = { { "folder", "string", "Its path (\"/My Inventory/Objects\") or UUID. Left out: My Inventory." }, { "max", "integer", "At most this many (default 200, at most 1000)." } };
    list.worldText = true;
    list.run = [](const LLSD& args, const BDContext&) { return listFolder(args); };

    BDCommand find;
    find.name = "find_items";
    find.permission = BDPermission::SeeInventory;
    find.description = "Finds inventory items and folders by name, each with its path. The Trash and Current Outfit are left out unless asked for. `still_loading`: the viewer doesn't have the whole inventory yet, so something may be missing.";
    find.params = { { "name", "string", "Words that must all be in the name, or * and ? wildcards for the whole name.", true },
                    { "type", "string", "Only this type: folder, notecard, script, object, landmark, texture, clothing, body part, animation, gesture, sound, material, settings, calling card or link." },
                    { "folder", "string", "Only inside this folder (path or UUID)." }, { "include_trash", "boolean", "Also what is in the Trash." }, { "max", "integer", "At most this many (default 50, at most 500)." } };
    find.worldText = true;
    find.run = [](const LLSD& args, const BDContext&) { return findItems(args); };
    return { list, find };
}
