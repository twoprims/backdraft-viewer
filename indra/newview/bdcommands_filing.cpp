/**
 * @file bdcommands_filing.cpp
 * @brief Programs: changing the inventory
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
#include "bdwait.h"

#include "aoengine.h"
#include "fsfloaterwearablefavorites.h"
#include "fslslbridge.h"
#include "llagent.h"
#include "llaisapi.h"
#include "llappearancemgr.h"
#include "lldatapacker.h"
#include "lleventcoro.h"
#include "llfloaterperms.h"
#include "llfloaterreg.h"
#include "llgesturemgr.h"
#include "llinventorydefines.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "llmultigesture.h"
#include "llnotecard.h"
#include "llviewerassetupload.h"
#include "llviewercontrol.h"
#include "rlvactions.h"
#include "rlvlocks.h"
#include "roles_constants.h"

#include <sstream>

namespace
{
using Item = LLPointer<LLViewerInventoryItem>;

std::string quoted(const std::string& name) { return "\"" + name + "\""; }
F64 now() { return LLTimer::getTotalSeconds(); }

bool within(const LLUUID& id, const LLUUID& folder) { return folder.notNull() && (id == folder || gInventory.isObjectDescendentOf(id, folder)); }
bool within(const LLUUID& id, LLFolderType::EType type) { return within(id, gInventory.findCategoryUUIDForType(type)); }

/// The folders the person has locked in Preferences.
bool locked(const LLUUID& id)
{
    return (within(id, AOEngine::instance().getAOFolder()) && gSavedPerAccountSettings.getBOOL("LockAOFolders"))
        || (within(id, FSLSLBridge::instance().getBridgeFolder()) && gSavedPerAccountSettings.getBOOL("LockBridgeFolder"))
        || (within(id, FSFloaterWearableFavorites::getFavoritesFolder()) && gSavedPerAccountSettings.getBOOL("LockWearableFavoritesFolders"));
}

std::string nameOf(const LLUUID& id)
{
    const LLInventoryObject* object = gInventory.getObject(id);
    if (!object) throw BDError("It is no longer in the inventory.");
    return object->getName();
}

// Ask these again right before each change: everything may be different after a wait.

/// Something of the avatar's own that a program may change.
void mine(const LLUUID& id)
{
    BDCommands::mustBeOn();
    BDCommands::mayLookInInventory();
    const std::string name = nameOf(id);
    if (!gInventory.isObjectDescendentOf(id, gInventory.getRootFolderID())) throw BDError(quoted(name) + " isn't in My Inventory. What is in the Library has to be copied first.");
    if (within(id, LLFolderType::FT_CURRENT_OUTFIT)) throw BDError(quoted(name) + " is in Current Outfit, which belongs to what is worn. Use wear and take_off.");
    if (within(id, LLFolderType::FT_MARKETPLACE_LISTINGS)) throw BDError("Marketplace listings stay as they are.");
    if (locked(id)) throw BDError(quoted(name) + " is in a folder that is locked in Preferences.");
}

LLViewerInventoryItem* myItem(const LLUUID& id)
{
    mine(id);
    LLViewerInventoryItem* item = gInventory.getItem(id);
    if (!item) throw BDError(quoted(nameOf(id)) + " is a folder, not an item.");
    if (!item->isFinished()) throw BDError("Second Life hasn't sent all about " + quoted(item->getName()) + " yet. Try again.");
    return item;
}

/// Nothing leaves its place that is worn, a system folder, locked, or held by RLV.
void removable(const LLUUID& id)
{
    mine(id);
    const LLViewerInventoryCategory* cat = gInventory.getCategory(id);
    if (cat && LLFolderType::lookupIsProtectedType(cat->getPreferredType())) throw BDError(quoted(cat->getName()) + " is a system folder. It stays where it is.");
    if (cat ? get_is_category_and_children_removable(&gInventory, id, true) : get_is_item_removable(&gInventory, id, true)) return;
    throw BDError(quoted(nameOf(id)) + (cat ? " can't leave its place: something in it is worn or protected, or RLV holds it." : " can't leave its place: it is worn or protected, or RLV holds it."));
}

/// Where something may be put.
void mayPutIn(const LLUUID& folder)
{
    mine(folder);
    if (!gInventory.getCategory(folder)) throw BDError("Things only go into folders.");
    for (LLFolderType::EType no : { LLFolderType::FT_MY_OUTFITS, LLFolderType::FT_INBOX, LLFolderType::FT_TRASH })
    {
        if (within(folder, no)) throw BDError("Choose another folder: not in outfits, Received Items or the Trash.");
    }
}

LLUUID destination(const LLSD& args, const char* key)
{
    const LLUUID folder = BDCommands::findInventory(args[key].asString(), true); // nothing given: My Inventory
    mayPutIn(folder);
    BDCommands::loadInventory(folder);
    return folder;
}

bool soon(F64 seconds, const std::function<bool()>& done)
{
    const F64 start = now();
    while (!done())
    {
        if (now() - start > seconds) return false;
        llcoro::suspendUntilTimeout(0.25f);
    }
    return true;
}

/// Starts something that answers with a UUID, and waits for that.
LLUUID made(const std::string& what, const std::function<void(inventory_func_type)>& start)
{
    LLEventMailDrop pump("BDMade." + LLUUID::generateNewID().asString(), true);
    start([name = pump.getName()](const LLUUID& id) { LLEventPumps::instance().post(name, LLSD().with("id", id)); });
    const LLSD answer = llcoro::suspendUntilEventOnWithTimeout(pump, 30.f, LLSD().with("timeout", true));
    if (answer.has("timeout")) throw BDError("Second Life didn't answer in time. It may have " + what + " or not: look before trying again.");
    if (answer["id"].asUUID().isNull()) throw BDError("Second Life hasn't " + what + ".");
    return answer["id"].asUUID();
}

LLSD saved(const std::string& capability, F32 seconds, const std::function<LLResourceUploadInfo::ptr_t(LLBufferedAssetUploadInfo::invnUploadFinish_f, LLBufferedAssetUploadInfo::uploadFailed_f)>& make)
{
    const std::string url = gAgent.getRegionCapability(capability);
    if (url.empty()) throw BDError("This region can't save it.");
    LLEventMailDrop pump("BDSave." + LLUUID::generateNewID().asString(), true);
    const std::string name = pump.getName();
    LLViewerAssetUpload::EnqueueInventoryUpload(url, make(
        [name](LLUUID, LLUUID asset, LLUUID, LLSD response) { LLEventPumps::instance().post(name, response.with("saved", true).with("asset", asset)); },
        [name](LLUUID, LLUUID, LLSD, std::string reason)
        {
            LLEventPumps::instance().post(name, LLSD().with("saved", false).with("reason", reason));
            return false;
        }));
    const LLSD answer = llcoro::suspendUntilEventOnWithTimeout(pump, seconds, LLSD().with("timeout", true));
    if (answer.has("timeout")) throw BDError("Second Life didn't answer in time. It may be saved or not: read it before trying again.");
    if (!answer["saved"].asBoolean()) throw BDError("Not saved: " + answer["reason"].asString());
    return answer;
}

/// Right before the text of an item is replaced.
LLViewerInventoryItem* writable(const LLUUID& id, bool script)
{
    LLViewerInventoryItem* item = myItem(id);
    if (item->getIsLinkType()) throw BDError(quoted(item->getName()) + " is a link. Use the item it points to.");
    if (item->getType() != (script ? LLAssetType::AT_LSL_TEXT : LLAssetType::AT_NOTECARD)) throw BDError(quoted(item->getName()) + (script ? " isn't a script." : " isn't a notecard."));
    if (!gAgent.allowOperation(PERM_MODIFY, item->getPermissions(), GP_OBJECT_MANIPULATE)) throw BDError("You may not modify " + quoted(item->getName()) + ".");
    if (LLFloaterReg::findInstance(script ? "preview_script" : "preview_notecard", LLSD(id))) throw BDError(quoted(item->getName()) + " is open in Backdraft. Its window has to be closed first, or work in it could be lost.");
    return item;
}

LLSD saveScript(const LLUUID& id, const std::string& text, bool mono)
{
    const LLViewerInventoryItem* item = writable(id, true);
    const std::string compile_for = item->getInventorySubType() == SST_LUA ? "luau" : mono ? "mono" : "lsl2";
    const LLSD result = saved("UpdateScriptAgent", 60.f, [&](auto finish, auto failed) { return std::make_shared<LLScriptAssetUpload>(id, compile_for, text, finish, failed); });
    LLSD answer = LLSD().with("compiled", result["compiled"].asBoolean());
    if (!answer["compiled"].asBoolean())
    {
        LLSD errors = LLSD::emptyArray();
        for (const LLSD& error : llsd::inArray(result["errors"])) errors.append(BDRules::compileError(error.asString()));
        answer["errors"] = errors;
    }
    return answer;
}

void saveNotecard(const LLUUID& id, const std::string& text, const std::vector<LLPointer<LLInventoryItem>>& embedded)
{
    writable(id, false);
    if (text.size() > static_cast<size_t>(LLNotecard::MAX_SIZE)) throw BDError("That's too long for a notecard: at most " + std::to_string(static_cast<S32>(LLNotecard::MAX_SIZE)) + " bytes.");
    LLNotecard notecard;
    notecard.setItems(embedded);
    notecard.setText(text);
    std::ostringstream stream;
    notecard.exportStream(stream);
    saved("UpdateNotecardAgentInventory", 30.f, [&](auto finish, auto failed) { return std::make_shared<LLBufferedAssetUploadInfo>(id, LLAssetType::AT_NOTECARD, stream.str(), finish, failed); });
}

/// A link's own UUID becomes that of what it points to.
LLUUID behindLink(const LLUUID& id)
{
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    return item && item->getIsLinkType() ? item->getLinkedUUID() : id;
}

LLSD readText(const LLSD& args)
{
    const LLUUID id = behindLink(BDCommands::findInventory(args["item"].asString(), false));
    const BDObjects::Text text = BDObjects::readInventoryText(id);
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    if (!item) throw BDError("The item is gone.");
    LLSD a = LLSD().with("name", item->getName()).with("id", id).with("path", BDCommands::inventoryPath(id)).with("type", BDObjects::typeName(item)).with("text", text.text)
        .with("modify", gAgent.allowOperation(PERM_MODIFY, item->getPermissions(), GP_OBJECT_MANIPULATE));
    if (!text.embedded.empty()) a["embedded_items"] = static_cast<S32>(text.embedded.size());
    return a;
}

/// The notecard and what is in it.
std::pair<LLUUID, std::vector<LLPointer<LLInventoryItem>>> notecardWith(const LLSD& args)
{
    const LLUUID id = behindLink(BDCommands::findInventory(args["item"].asString(), false));
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    if (!item || item->getType() != LLAssetType::AT_NOTECARD) throw BDError("That isn't a notecard.");
    return { id, BDObjects::readInventoryText(id).embedded };
}

LLSD notecardItems(const LLSD& args)
{
    const auto [id, inside] = notecardWith(args);
    LLSD list = LLSD::emptyArray();
    S32 number = 0;
    for (const auto& one : inside)
    {
        ++number;
        if (one) list.append(LLSD().with("number", number).with("name", one->getName()).with("type", BDObjects::typeName(one)).with("description", one->getDescription()));
    }
    return LLSD().with("id", id).with("items", list);
}

LLSD copyFromNotecard(const LLSD& args)
{
    const auto [id, inside] = notecardWith(args);
    std::set<S32> chosen;
    for (const LLSD& one : llsd::inArray(args["items"]))
    {
        const std::string text = one.asString();
        const S32 number = !text.empty() && text.size() < 6 && text.find_first_not_of("0123456789") == std::string::npos ? std::stoi(text) : 0;
        if (number < 1 || number > static_cast<S32>(inside.size())) throw BDError("`items` takes numbers from notecard_items: 1 to " + std::to_string(inside.size()) + ".");
        chosen.insert(number);
    }
    if (inside.empty()) throw BDError("Nothing is embedded in that notecard.");
    if (!args.has("items")) for (S32 i = 1; i <= static_cast<S32>(inside.size()); ++i) chosen.insert(i);
    const LLUUID given = args.has("to") ? BDCommands::findInventory(args["to"].asString(), true) : LLUUID::null;

    struct Copy { LLPointer<LLInventoryItem> item; LLUUID folder, copy; };
    std::vector<Copy> copies;
    for (const S32 number : chosen)
    {
        const auto& item = inside[number - 1];
        if (!item) throw BDError("Number " + std::to_string(number) + " can't be read.");
        const LLUUID folder = given.notNull() ? given : gInventory.findCategoryUUIDForType(LLFolderType::assetTypeToFolderType(item->getType()));
        BDCommands::mayPutIn(folder);
        BDCommands::loadInventory(folder);
        copies.push_back({ item, folder });
    }
    // What is there now, so that what comes can be told from it
    std::set<LLUUID> known;
    const auto each = [&](const LLUUID& folder, auto&& what)
    {
        LLInventoryModel::cat_array_t* folders = nullptr;
        LLInventoryModel::item_array_t* items = nullptr;
        gInventory.getDirectDescendentsOf(folder, folders, items);
        if (items) for (const auto& one : *items) what(one);
    };
    for (const Copy& c : copies) each(c.folder, [&](const auto& one) { known.insert(one->getUUID()); });
    BDCommands::mustBeOn();
    for (const Copy& c : copies) BDCommands::mayPutIn(c.folder);
    for (const Copy& c : copies) copy_inventory_from_notecard(c.folder, LLUUID::null, id, c.item, 0);
    bdWaitFor(20.f, [&]
    {
        bool all = true;
        for (Copy& c : copies)
        {
            if (c.copy.isNull()) each(c.folder, [&](const auto& one)
            {
                if (c.copy.isNull() && one->getType() == c.item->getType() && one->getName() == c.item->getName() && known.insert(one->getUUID()).second) c.copy = one->getUUID();
            });
            all = all && c.copy.notNull();
        }
        return all;
    });
    LLSD done = LLSD::emptyArray(), missing = LLSD::emptyArray();
    for (const Copy& c : copies)
    {
        if (c.copy.notNull()) done.append(LLSD().with("name", c.item->getName()).with("id", c.copy).with("path", BDCommands::inventoryPath(c.copy)));
        else missing.append(c.item->getName());
    }
    LLSD a = LLSD().with("copied", done).with("said", "copied " + std::to_string(done.size()) + " of " + std::to_string(copies.size()));
    if (missing.size() > 0) a["unconfirmed"] = missing; // asked for, but not seen yet
    return a;
}

LLSD writeText(const LLSD& args, bool script)
{
    const LLUUID id = behindLink(BDCommands::findInventory(args["item"].asString(), false));
    const LLViewerInventoryItem* item = writable(id, script);
    const std::string name = item->getName(), stamp = BDObjects::stamp(item);
    const BDObjects::Text old = BDObjects::readInventoryText(id); // may wait
    const std::string text = args["append"].asBoolean() ? BDRules::added(old.text, args["text"].asString()) : args["text"].asString();
    if (script && text.empty()) throw BDError("The new text is empty.");
    if (!script)
    {
        if (auto no = BDRules::mayNotReplace(text, old.embedded.size())) throw BDError(*no);
    }
    if (text == old.text && !args.has("mono")) return LLSD().with("id", id).with("said", quoted(name) + " already says that");
    item = writable(id, script);
    if (BDObjects::stamp(item) != stamp) throw BDError(quoted(name) + " has just been changed by something else. Read it again first.");
    const std::string backup = BDCommands::backUp("inventory", item, old.text);
    LLSD a = LLSD::emptyMap();
    std::string said = "saved " + quoted(name);
    if (script)
    {
        a = saveScript(id, text, !args.has("mono") || args["mono"].asBoolean());
        said = a["compiled"].asBoolean() ? "saved and compiled " + quoted(name) : "saved " + quoted(name) + ", but it didn't compile";
    }
    else saveNotecard(id, text, old.embedded);
    return a.with("id", id).with("backup", backup).with("said", said);
}

LLSD makeFolder(const LLSD& args)
{
    const std::string name = args["name"].asString();
    BDCommands::checkName(name);
    const LLUUID in = destination(args, "in");
    mayPutIn(in);
    const LLUUID id = made("made the folder", [&](inventory_func_type done) { gInventory.createNewCategory(in, LLFolderType::FT_NONE, name, done); });
    return LLSD().with("id", id).with("path", BDCommands::inventoryPath(id)).with("said", "made the folder " + quoted(name));
}

LLSD rename(const LLSD& args)
{
    const LLUUID id = BDCommands::findEntry(args["item"].asString());
    const std::string name = args["name"].asString();
    BDCommands::checkName(name);
    mine(id);
    const std::string old = nameOf(id);
    if (old == name) return LLSD().with("id", id).with("said", "already called " + quoted(name));
    if (gInventory.getCategory(id))
    {
        if (!get_is_category_renameable(&gInventory, id)) throw BDError(quoted(old) + " can't be renamed: it is a system folder, or protected.");
        rename_category(&gInventory, id, name);
    }
    else
    {
        const LLViewerInventoryItem* item = myItem(id);
        if (item->getIsLinkType()) throw BDError(quoted(old) + " is a link. Rename what it points to.");
        if (item->getType() == LLAssetType::AT_CALLINGCARD || !gAgent.allowOperation(PERM_MODIFY, item->getPermissions(), GP_OBJECT_MANIPULATE)) throw BDError("You may not modify " + quoted(old) + ".");
        update_inventory_item(id, LLSD().with("name", name), nullptr);
    }
    if (!soon(12.0, [&] { return nameOf(id) == name; })) throw BDError("Second Life was asked, but the name doesn't show. Look with list_folder.");
    return LLSD().with("id", id).with("path", BDCommands::inventoryPath(id)).with("said", "renamed " + quoted(old) + " to " + quoted(name));
}

LLSD move(const LLSD& args)
{
    const LLUUID id = BDCommands::findEntry(args["item"].asString()), to = destination(args, "to");
    if (gInventory.getCategory(id)) BDCommands::loadInventoryTree(id); // to see whether something in it is worn
    removable(id);
    mayPutIn(to);
    const std::string name = nameOf(id), folder = quoted(nameOf(to));
    if (gInventory.getObject(id)->getParentUUID() == to) return LLSD().with("id", id).with("said", quoted(name) + " is already in " + folder);
    if (within(to, id)) throw BDError("A folder can't go into itself.");
    if (LLViewerInventoryCategory* cat = gInventory.getCategory(id))
    {
        if (RlvFolderLocks::instance().hasLockedFolder(RLV_LOCK_ANY) && !RlvFolderLocks::instance().canMoveFolder(id, to)) throw BDError("RLV doesn't allow moving it there.");
        gInventory.changeCategoryParent(cat, to, false);
        gInventory.notifyObservers();
    }
    else
    {
        if (RlvFolderLocks::instance().hasLockedFolder(RLV_LOCK_ANY) && !RlvFolderLocks::instance().canMoveItem(id, to)) throw BDError("RLV doesn't allow moving it there.");
        gInventory.changeItemParent(gInventory.getItem(id), to, false);
    }
    const LLInventoryObject* object = gInventory.getObject(id);
    if (!object || object->getParentUUID() != to) throw BDError(quoted(name) + " couldn't be moved.");
    return LLSD().with("id", id).with("path", BDCommands::inventoryPath(id)).with("said", "moved " + quoted(name) + " to " + folder);
}

LLInventoryModel::item_array_t itemsUnder(const LLUUID& folder)
{
    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    gInventory.collectDescendents(folder, cats, items, LLInventoryModel::INCLUDE_TRASH);
    return items;
}

LLSD copyFolder(const LLUUID& id, const LLUUID& to)
{
    BDCommands::loadInventoryTree(id);
    mayPutIn(to);
    LLViewerInventoryCategory* cat = gInventory.getCategory(id);
    if (!cat) throw BDError("The folder is gone.");
    const std::string name = cat->getName();
    if (LLFolderType::lookupIsProtectedType(cat->getPreferredType())) throw BDError(quoted(name) + " is a system folder. Copy what is in it.");
    if (within(to, id)) throw BDError("A folder can't be copied into itself.");
    const auto items = itemsUnder(id);
    std::string no_copy;
    S32 stay = 0;
    for (const auto& item : items)
    {
        if (item->getIsLinkType() || item->getPermissions().allowCopyBy(gAgent.getID())) continue;
        if (++stay <= 5) no_copy += (stay > 1 ? ", " : "") + quoted(item->getName());
    }
    if (stay) throw BDError(std::to_string(stay) + " items in " + quoted(name) + " can't be copied: " + no_copy + (stay > 5 ? " and more." : "."), "some items can't be copied");
    const bool library = gInventory.isObjectDescendentOf(id, gInventory.getLibraryRootFolderID());
    const LLUUID fresh = made("copied the folder", [&](inventory_func_type done)
    {
        if (library && AISAPI::isAvailable()) AISAPI::CopyLibraryCategory(id, to, true, done);
        else copy_inventory_category(&gInventory, cat, to, LLUUID::null, false, done);
    });
    size_t there = 0;
    soon(30.0, [&] { there = itemsUnder(fresh).size(); return there >= items.size(); });
    LLSD a = LLSD().with("id", fresh).with("path", BDCommands::inventoryPath(fresh)).with("items", static_cast<S32>(there));
    if (there < items.size()) return a.with("unfinished", true).with("said", "copied " + quoted(name) + ", but only " + std::to_string(there) + " of its " + std::to_string(items.size()) + " items are there yet");
    return a.with("said", "copied " + quoted(name) + " to " + quoted(nameOf(to)));
}

LLSD copy(const LLSD& args)
{
    const LLUUID id = BDCommands::findEntry(args["item"].asString()), to = destination(args, "to");
    if (gInventory.getCategory(id)) return copyFolder(id, to);
    mayPutIn(to);
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    if (!item) throw BDError("The item is gone.");
    const std::string name = item->getName();
    if (item->getIsLinkType()) throw BDError(quoted(name) + " is a link. Copy what it points to, or use link.");
    if (!item->getPermissions().allowCopyBy(gAgent.getID())) throw BDError(quoted(name) + " can't be copied.");
    const LLUUID fresh = made("copied it", [&](inventory_func_type done) { copy_inventory_item(gAgent.getID(), item->getPermissions().getOwner(), id, to, std::string(), new LLBoostFuncInventoryCallback(done)); });
    return LLSD().with("id", fresh).with("path", BDCommands::inventoryPath(fresh)).with("said", "copied " + quoted(name) + " to " + quoted(nameOf(to)));
}

LLSD makeLink(const LLSD& args)
{
    const LLUUID id = behindLink(BDCommands::findEntry(args["item"].asString())), to = destination(args, "to");
    mayPutIn(to);
    const std::string name = nameOf(id);
    if (!gInventory.isObjectDescendentOf(id, gInventory.getRootFolderID())) throw BDError(quoted(name) + " is in the Library. Copy it first.");
    if (!LLAssetType::lookupCanLink(gInventory.getObject(id)->getType())) throw BDError("Second Life has no links to things like " + quoted(name) + ".");
    const LLUUID fresh = made("made the link", [&](inventory_func_type done) { link_inventory_object(to, id, new LLBoostFuncInventoryCallback(done)); });
    return LLSD().with("id", fresh).with("path", BDCommands::inventoryPath(fresh)).with("said", "linked " + quoted(name) + " in " + quoted(nameOf(to)));
}

LLSD toTrash(const LLSD& args)
{
    const LLUUID id = BDCommands::findEntry(args["item"].asString()), trash = gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH);
    if (trash.isNull()) throw BDError("The Trash wasn't found, so nothing was changed.");
    if (gInventory.getCategory(id)) BDCommands::loadInventoryTree(id); // to see whether something in it is worn
    removable(id);
    const std::string name = nameOf(id);
    if (within(id, trash)) return LLSD().with("id", id).with("said", quoted(name) + " is already in the Trash");
    if (gInventory.getCategory(id)) gInventory.removeCategory(id);
    else
    {
        const LLViewerInventoryItem* item = gInventory.getItem(id);
        if (item->getType() == LLAssetType::AT_GESTURE && !item->getIsLinkType() && LLGestureMgr::instance().isGestureActive(id)) LLGestureMgr::instance().deactivateGesture(id);
        gInventory.removeItem(id);
    }
    gInventory.notifyObservers();
    if (!within(id, trash)) throw BDError(quoted(name) + " couldn't be moved to the Trash.");
    return LLSD().with("id", id).with("said", "moved " + quoted(name) + " to the Trash");
}

LLUUID saveGesture(const LLUUID& id, const std::string& trigger, const std::string& replace_with)
{
    LLMultiGesture gesture;
    gesture.mTrigger = trigger;
    gesture.mReplaceText = replace_with;
    std::vector<char> buffer(gesture.getMaxSerialSize() + 1, '\0');
    LLDataPackerAsciiBuffer packer(buffer.data(), static_cast<S32>(buffer.size() - 1));
    if (!gesture.serialize(packer) || packer.getCurrentSize() > 1000) throw BDError("The gesture is too long.");
    const std::string text(buffer.data());
    return saved("UpdateGestureAgentInventory", 30.f, [&](auto finish, auto failed) { return std::make_shared<LLBufferedAssetUploadInfo>(id, LLAssetType::AT_GESTURE, text, finish, failed); })["asset"].asUUID();
}

LLSD makeItem(const LLSD& args, const BDContext& context)
{
    const std::string type = args["type"].asString(), name = args["name"].asString(), text = args["text"].asString(), trigger = args["trigger"].asString(), replace_with = args["replace_with"].asString();
    const bool script = type == "script", gesture = type == "gesture";
    if (!script && !gesture && type != "notecard") throw BDError("`type` is notecard, script or gesture.");
    BDCommands::checkName(name);
    if (gesture ? args.has("text") || args.has("mono") : args.has("trigger") || args.has("replace_with") || args.has("active")) throw BDError("`trigger`, `replace_with` and `active` are for gestures, `text` and `mono` for the others.");
    if (!script && args.has("mono")) throw BDError("`mono` is for scripts.");
    if (gesture && trigger.empty()) throw BDError("A gesture needs a `trigger`.");
    if (gesture && !replace_with.empty() && (!args.has("active") || args["active"].asBoolean()) && !context.allowed.count(BDPermission::SendChat)) throw BDError("That gesture says something in chat, and this program may not send chat. With `active` false it can still be made.");
    if ((trigger + replace_with).find_first_of("\r\n") != std::string::npos) throw BDError("A gesture's texts are one line each.");
    if (auto no = BDRules::mayNotReplace(text, 0)) throw BDError(*no);
    const LLUUID in = destination(args, "in");
    mayPutIn(in);

    const LLAssetType::EType asset = script ? LLAssetType::AT_LSL_TEXT : gesture ? LLAssetType::AT_GESTURE : LLAssetType::AT_NOTECARD;
    const LLInventoryType::EType kind = script ? LLInventoryType::IT_LSL : gesture ? LLInventoryType::IT_GESTURE : LLInventoryType::IT_NOTECARD;
    const LLUUID id = made("made it", [&](inventory_func_type done)
    {
        create_inventory_item(gAgent.getID(), gAgent.getSessionID(), in, LLTransactionID::tnull, name, "", asset, kind, 0,
            LLFloaterPerms::getNextOwnerPerms(script ? "Scripts" : gesture ? "Gestures" : "Notecards"), new LLBoostFuncInventoryCallback(done));
    });
    LLSD a = LLSD::emptyMap();
    std::string said = "made " + quoted(name);
    std::string problem;
    try
    {
        if (!soon(10.0, [&] { const LLViewerInventoryItem* item = gInventory.getItem(id); return item && item->isFinished(); })) throw BDError("Second Life hasn't sent it yet.");
        if (script && !text.empty())
        {
            a = saveScript(id, text, !args.has("mono") || args["mono"].asBoolean());
            said += a["compiled"].asBoolean() ? " and compiled it" : ", but it didn't compile";
        }
        else if (gesture)
        {
            const LLUUID gesture_asset = saveGesture(id, trigger, replace_with);
            if (!args.has("active") || args["active"].asBoolean())
            {
                BDCommands::mustBeOn();
                LLGestureMgr::instance().activateGestureWithAsset(id, gesture_asset, true, false);
                a["active"] = true;
            }
        }
        else if (!script && !text.empty()) saveNotecard(id, text, {});
    }
    catch (const BDError& e) { problem = e.what(); }
    // The empty item is there now, and the program has to know.
    if (!problem.empty()) throw BDError("Made " + quoted(name) + " (" + id.asString() + "), but what goes into it isn't saved: " + problem, "made it, but what goes into it isn't saved");
    return a.with("id", id).with("path", BDCommands::inventoryPath(id)).with("said", said);
}

LLSD setProperties(const LLSD& args)
{
    const bool next = args.has("next_copy") || args.has("next_modify") || args.has("next_transfer");
    if (!next && !args.has("description") && !args.has("anyone_copy")) throw BDError("Give a description, what the next owner may do, or anyone_copy.");
    const LLUUID id = behindLink(BDCommands::findInventory(args["item"].asString(), false));
    const LLViewerInventoryItem* item = myItem(id);
    const std::string name = item->getName();
    if (!gAgent.allowOperation(PERM_MODIFY, item->getPermissions(), GP_OBJECT_MANIPULATE)) throw BDError("You may not modify " + quoted(name) + ".");
    Item changed = new LLViewerInventoryItem(item);
    if (args.has("description")) BDCommands::describe(changed, args["description"].asString());
    if (next) BDCommands::changeNextOwner(changed, args);
    if (args.has("anyone_copy"))
    {
        LLPermissions perm = changed->getPermissions();
        const bool anyone = args["anyone_copy"].asBoolean();
        const U32 before = perm.getMaskEveryone();
        perm.setEveryoneBits(gAgent.getID(), LLUUID::null, anyone, PERM_COPY);
        if (((perm.getMaskEveryone() & PERM_COPY) != 0) != anyone) throw BDError("Anyone can only copy what you may copy and give away yourself.");
        changed->setPermissions(perm);
        if (perm.getMaskEveryone() != before && item->getType() == LLAssetType::AT_OBJECT) changed->setFlags(changed->getFlags() | LLInventoryItemFlags::II_FLAGS_OBJECT_PERM_OVERWRITE_EVERYONE);
    }
    update_inventory_item(changed.get(), nullptr);
    constexpr U32 SHOWN = PERM_COPY | PERM_MODIFY | PERM_TRANSFER;
    const LLPermissions& wanted = changed->getPermissions();
    const bool done = soon(12.0, [&]
    {
        const LLViewerInventoryItem* is = gInventory.getItem(id);
        return is && is->getDescription() == changed->getDescription() && (is->getPermissions().getMaskNextOwner() & SHOWN) == (wanted.getMaskNextOwner() & SHOWN)
            && (is->getPermissions().getMaskEveryone() & PERM_COPY) == (wanted.getMaskEveryone() & PERM_COPY);
    });
    if (!done) throw BDError("Second Life was asked, but it doesn't show. Look with find_items.");
    return LLSD().with("id", id).with("description", changed->getDescription()).with("next_owner", BDObjects::nextOwner(wanted)).with("anyone_copy", (wanted.getMaskEveryone() & PERM_COPY) != 0)
        .with("said", "changed the properties of " + quoted(name));
}
}

void BDCommands::mayPutIn(const LLUUID& folder) { ::mayPutIn(folder); }

LLUUID BDCommands::newItem(const LLUUID& folder, const std::string& name, const std::string& description, LLAssetType::EType asset, LLInventoryType::EType kind, U32 next_owner)
{
    return made("made it", [&](inventory_func_type done)
    {
        create_inventory_item(gAgent.getID(), gAgent.getSessionID(), folder, LLTransactionID::tnull, name, description, asset, kind, NO_INV_SUBTYPE, next_owner, new LLBoostFuncInventoryCallback(done));
    });
}

LLSD BDCommands::saveItem(const std::string& capability, const LLUUID& item, LLAssetType::EType asset, const std::string& contents)
{
    return saved(capability, 30.f, [&](auto finish, auto failed) { return std::make_shared<LLBufferedAssetUploadInfo>(item, asset, contents, finish, failed); });
}

std::vector<BDCommand> BDCommands::filing()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, auto run)
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission == BDPermission::Change;
        c.worldText = !c.changes;
        if constexpr (std::is_invocable_v<decltype(run), const LLSD&, const BDContext&>) c.run = run;
        else c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const BDPermission CHANGE = BDPermission::Change;
    const BDParam ITEM{ "item", "string", "Its path (\"/My Inventory/Notecards/Rules\") or UUID.", true };
    const char* FOLDER = "a folder's path or UUID.";
    return {
        make("read_text", BDPermission::SeeInventory, "The text of a notecard (takes copy permission) or a script (copy and modify) in the inventory. embedded_items: how many landmarks and the like a notecard holds; each stands in the text as one special character.", { ITEM }, readText),
        make("notecard_items", BDPermission::SeeInventory, "What is embedded in a notecard in the inventory: landmarks, objects and the like, each with its number.", { ITEM }, notecardItems),
        make("copy_from_notecard", CHANGE, "Copies what is embedded in a notecard into the inventory.", { ITEM, { "items", "strings", "Which, by number from notecard_items. Left out: all." }, { "to", "string", "The folder: path or UUID. Left out: the usual one for each kind." } }, copyFromNotecard),
        make("write_notecard", CHANGE, "Replaces a notecard's text. The old text is saved on this computer first (`backup`). Keep the special characters of embedded items.", { ITEM, { "text", "string", "The new text.", true }, { "append", "boolean", "Add the text at the end, on a new line, instead." } }, [](const LLSD& args) { return writeText(args, false); }),
        make("write_script", CHANGE, "Replaces a script's source and compiles it. The old source is saved on this computer first (`backup`). It is saved even when it doesn't compile: see `compiled` and `errors`.", { ITEM, { "text", "string", "The new source.", true }, { "mono", "boolean", "Compile for Mono (true, the default) or LSL2 (false)." } }, [](const LLSD& args) { return writeText(args, true); }),
        make("make_folder", CHANGE, "Makes a new folder.", { { "name", "string", "At most 63 characters.", true }, { "in", "string", "The folder to make it in: path or UUID. Left out: My Inventory." } }, makeFolder),
        make("make_item", CHANGE, "Makes a new notecard with its text, a script with its source (compiled: see `compiled` and `errors`), or a gesture that says something when a word is typed.", {
            { "type", "string", "notecard, script or gesture.", true }, { "name", "string", "At most 63 characters.", true }, { "in", "string", "The folder to make it in: path or UUID. Left out: My Inventory." },
            { "text", "string", "The notecard's text or the script's source. Left out for a script: Second Life's short starting script." }, { "mono", "boolean", "Scripts: for Mono (true, the default) or LSL2 (false)." },
            { "trigger", "string", "Gestures: what typed in chat runs it (\"/hi\")." }, { "replace_with", "string", "Gestures: what is said in its place." }, { "active", "boolean", "Gestures: switched on straight away (default true)." } }, makeItem),
        make("rename", CHANGE, "Renames an item that may be modified, or a folder. System folders keep their names.", { ITEM, { "name", "string", "At most 63 characters.", true } }, [](const LLSD& args) { return rename(args); }),
        make("move", CHANGE, "Moves an item or folder into another folder, also out of the Trash. What is worn, system folders, Current Outfit, the Library and Marketplace listings stay put.", { ITEM, { "to", "string", FOLDER, true } }, move),
        make("copy", CHANGE, "Copies an item or a folder, also from the Library. Everything in a folder has to be copyable.", { ITEM, { "to", "string", FOLDER, true } }, copy),
        make("link", CHANGE, "Puts a link to an item or folder in another folder. A link to a link points at the original.", { ITEM, { "to", "string", FOLDER, true } }, makeLink),
        make("delete", CHANGE, "Moves an item or folder to the Trash. Programs can't empty the Trash, so move takes it back out.", { ITEM }, toTrash),
        make("set_properties", CHANGE, "Changes an item's description, what its next owner may do, and whether anyone may copy it. What is left out stays.", {
            ITEM, { "description", "string", "At most 127 bytes." }, { "next_copy", "boolean", "The next owner may copy it." }, { "next_modify", "boolean", "The next owner may modify it." }, { "next_transfer", "boolean", "The next owner may give it away." }, { "anyone_copy", "boolean", "Anyone may copy it." } }, setProperties),
    };
}
