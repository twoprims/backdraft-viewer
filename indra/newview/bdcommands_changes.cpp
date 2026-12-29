/**
 * @file bdcommands_changes.cpp
 * @brief Programs: changing what is inside objects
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

#include "bddeletes.h"
#include "bdfloaterdelete.h"
#include "bdobjects.h"
#include "bdprograms.h"

#include "llagent.h"
#include "llcoros.h"
#include "lldate.h"
#include "lldir.h"
#include "lleventcoro.h"
#include "llexperiencecache.h"
#include "llfile.h"
#include "llfloaterreg.h"
#include "llfoldertype.h"
#include "llinventorydefines.h"
#include "llinventorymodel.h"
#include "llnotecard.h"
#include "lltooldraganddrop.h"
#include "llviewerassetupload.h"
#include "llviewerobject.h"
#include "llviewerregion.h"
#include "message.h"
#include "rlvactions.h"
#include "rlvhandler.h"
#include "rlvlocks.h"
#include "roles_constants.h"

#include <sstream>

namespace
{
using Item = LLPointer<LLViewerInventoryItem>;

constexpr F64 CONFIRM = 12.0;       // how long a change may take to show up
constexpr F64 ANSWER_WITHIN = 45.0; // a program's own time limit is often a minute

std::shared_ptr<BDDeletes> sDeletes;

BDDeletes& deletes()
{
    if (!sDeletes) sDeletes = std::make_shared<BDDeletes>();
    return *sDeletes;
}

F64 now() { return LLTimer::getTotalSeconds(); }

/// Ask this again right before each change: everything may be different after a wait. `add`: only to put something in.
LLViewerObject* changeable(const LLUUID& id, bool add = false)
{
    LLViewerObject* prim = BDCommands::mayWorkOn(id);
    if (!prim->permModify() && !(add && prim->flagAllowInventoryAdd())) throw BDError("You may not modify this object.");
    return prim;
}

LLUUID target(const LLSD& args, bool add = false)
{
    const LLUUID id = BDObjects::find(args["object"].asString(), args["prim"].asString());
    changeable(id, add);
    BDObjects::ask({ id }, 5.f);
    BDObjects::refreshContents(id);
    return id;
}

std::string objectName(const LLUUID& id)
{
    const BDObjects::Properties* p = BDObjects::properties(id);
    return p && !p->name.empty() ? p->name : id.asString();
}

std::string quoted(const std::string& name) { return "\"" + name + "\""; }

Item inside(const LLUUID& prim, const LLUUID& item)
{
    for (const Item& one : BDObjects::contents(BDObjects::get(prim)))
    {
        if (one->getUUID() == item) return one;
    }
    return nullptr;
}

bool isScript(const LLInventoryItem* item) { return item->getType() == LLAssetType::AT_LSL_TEXT; }

/// Looks inside until `done` says so. False after 12 seconds.
bool confirmed(const LLUUID& prim, const std::function<bool()>& done)
{
    const F64 start = now();
    do
    {
        llcoro::suspendUntilTimeout(0.5f);
        BDObjects::refreshContents(prim);
        if (done()) return true;
    } while (now() - start < CONFIRM);
    return false;
}

LLSD uploaded(const std::string& url, F32 seconds, const std::function<LLResourceUploadInfo::ptr_t(LLBufferedAssetUploadInfo::taskUploadFinish_f, LLBufferedAssetUploadInfo::uploadFailed_f)>& make)
{
    if (url.empty()) throw BDError("This region can't save it.");
    LLEventMailDrop pump("BDUpload." + LLUUID::generateNewID().asString(), true);
    const std::string name = pump.getName();
    LLViewerAssetUpload::EnqueueInventoryUpload(url, make(
        [name](LLUUID, LLUUID, LLUUID, LLSD response) { LLEventPumps::instance().post(name, response.with("saved", true)); },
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

/// A script that is saved without its experience loses it.
LLUUID experienceOf(const LLUUID& prim, const LLUUID& item)
{
    if (BDObjects::get(prim)->getRegion()->getCapability("GetMetadata").empty()) return LLUUID::null;
    LLEventMailDrop pump("BDExperience." + LLUUID::generateNewID().asString(), true);
    LLExperienceCache::instance().fetchAssociatedExperience(prim, item, [name = pump.getName()](const LLSD& experience) { LLEventPumps::instance().post(name, experience.isMap() ? experience : LLSD::emptyMap()); });
    const LLSD answer = llcoro::suspendUntilEventOnWithTimeout(pump, 15.f, LLSD().with("timeout", true));
    if (answer.has("timeout")) throw BDError("Second Life didn't say whether the script is in an experience, so nothing was changed. Try again.");
    if (answer.has("error") && answer["error"].asInteger() != -1) throw BDError("Second Life couldn't say whether the script is in an experience, so nothing was changed. Try again."); // -1: it is in none
    return answer[LLExperienceCache::EXPERIENCE_ID].asUUID();
}

LLSD writeObjectText(const LLSD& args)
{
    const LLUUID prim = target(args);
    Item item = BDObjects::item(prim, args["item"].asString());
    const LLUUID id = item->getUUID();
    const std::string name = item->getName(), object = objectName(prim), new_text = args["text"].asString();
    const bool script = isScript(item);
    const std::string stamp = BDObjects::stamp(item);
    const BDObjects::Text old = BDObjects::readText(prim, id); // checks that it is a script or notecard, and RLV
    if (!gAgent.allowOperation(PERM_MODIFY, item->getPermissions(), GP_OBJECT_MANIPULATE)) throw BDError("You may not modify " + quoted(name) + ".");
    if (!script && (args.has("mono") || args.has("running"))) throw BDError("`mono` and `running` are for scripts.");
    if (new_text.empty()) throw BDError("The new text is empty.");
    if (!script)
    {
        if (auto no = BDRules::mayNotReplace(new_text, old.embedded.size())) throw BDError(*no);
    }
    if (old.text == new_text && !args.has("mono") && !args.has("running")) return LLSD().with("item", id).with("said", quoted(name) + " already says that");
    const LLSD key = LLSD().with("taskid", prim).with("itemid", id);
    auto mayWrite = [&]
    {
        LLViewerObject* object = changeable(prim);
        if (LLFloaterReg::findInstance(script ? "preview_scriptedit" : "preview_notecard", key)) throw BDError(quoted(name) + " is open in Backdraft. Its window has to be closed first, or work in it could be lost.");
        const Item is = inside(prim, id);
        if (!is || BDObjects::stamp(is) != stamp) throw BDError(quoted(name) + " has just been changed by something else. Read it again first.");
        return object;
    };
    mayWrite();

    LLSD answer;
    std::string backup, said;
    if (script)
    {
        const LLViewerObject* object = BDObjects::get(prim);
        if (!args.has("running") && object->getRegion()->getCapability("RequestTaskInventory").empty()) throw BDError("This region doesn't say whether the script is running. Give `running`.");
        const bool running = args.has("running") ? args["running"].asBoolean() : item->getIsRunning();
        const bool lua = item->getInventorySubType() == SST_LUA;
        if (lua && args.has("mono")) throw BDError("`mono` is for LSL scripts.");
        std::string compile_for = item->getRuntime();
        if (args.has("mono")) compile_for = args["mono"].asBoolean() ? "mono" : "lsl2";
        else if (compile_for.empty()) compile_for = lua ? "luau" : "mono";
        else if (compile_for == "luau" && !lua) compile_for = "lsl-luau";
        const LLUUID experience = experienceOf(prim, id);
        backup = BDCommands::backUp(objectName(prim), item, old.text);
        BDObjects::refreshContents(prim); // so that mayWrite sees what somebody else has just saved
        const std::string url = mayWrite()->getRegion()->getCapability("UpdateScriptTask");
        const LLSD result = uploaded(url, 60.f, [&](auto finish, auto failed) { return std::make_shared<LLScriptAssetUpload>(prim, id, compile_for, running, experience, new_text, finish, failed); });
        const bool compiled = result["compiled"].asBoolean();
        answer["compiled"] = compiled;
        answer["running"] = running && compiled;
        if (!compiled)
        {
            LLSD errors = LLSD::emptyArray();
            for (const LLSD& error : llsd::inArray(result["errors"])) errors.append(BDRules::compileError(error.asString()));
            answer["errors"] = errors;
        }
        said = compiled ? "saved and compiled " + quoted(name) : "saved " + quoted(name) + ", but it didn't compile";
    }
    else
    {
        LLNotecard notecard;
        notecard.setItems(old.embedded);
        notecard.setText(new_text);
        std::ostringstream stream;
        notecard.exportStream(stream);
        if (new_text.size() > static_cast<size_t>(LLNotecard::MAX_SIZE)) throw BDError("That's too long for a notecard: at most " + std::to_string(static_cast<S32>(LLNotecard::MAX_SIZE)) + " bytes.");
        backup = BDCommands::backUp(object, item, old.text);
        BDObjects::refreshContents(prim);
        const std::string url = mayWrite()->getRegion()->getCapability("UpdateNotecardTaskInventory");
        uploaded(url, 30.f, [&](auto finish, auto failed) { return std::make_shared<LLBufferedAssetUploadInfo>(prim, id, LLAssetType::AT_NOTECARD, stream.str(), finish, failed); });
        said = "saved " + quoted(name);
    }
    answer["item"] = id;
    answer["backup"] = backup;
    answer["said"] = said + " in " + quoted(object);
    return answer;
}

void sendAboutScript(LLViewerObject* prim, const LLUUID& item, const char* message, const bool* running)
{
    gMessageSystem->newMessageFast(message);
    gMessageSystem->nextBlockFast(_PREHASH_AgentData);
    gMessageSystem->addUUIDFast(_PREHASH_AgentID, gAgent.getID());
    gMessageSystem->addUUIDFast(_PREHASH_SessionID, gAgent.getSessionID());
    gMessageSystem->nextBlockFast(_PREHASH_Script);
    gMessageSystem->addUUIDFast(_PREHASH_ObjectID, prim->getID());
    gMessageSystem->addUUIDFast(_PREHASH_ItemID, item);
    if (running) gMessageSystem->addBOOLFast(_PREHASH_Running, *running);
    gMessageSystem->sendReliable(prim->getRegion()->getHost());
}

Item scriptIn(const LLUUID& prim, const LLSD& args)
{
    Item item = BDObjects::item(prim, args["item"].asString());
    if (!isScript(item)) throw BDError(quoted(item->getName()) + " isn't a script.");
    return item;
}

LLSD setScriptRunning(const LLSD& args)
{
    const LLUUID prim = target(args);
    const Item item = scriptIn(prim, args);
    const bool running = args["running"].asBoolean();
    LLViewerObject* object = changeable(prim);
    const bool can_tell = !object->getRegion()->getCapability("RequestTaskInventory").empty();
    sendAboutScript(object, item->getUUID(), _PREHASH_SetScriptRunning, &running);
    LLSD a = LLSD().with("item", item->getUUID()).with("running", running);
    if (!can_tell) a["unconfirmed"] = true;
    else if (!confirmed(prim, [&] { const Item is = inside(prim, item->getUUID()); return is && is->getIsRunning() == running; }))
    {
        throw BDError("Second Life was asked, but " + quoted(item->getName()) + (running ? " still isn't running. A script that didn't compile can't run, and some land allows no scripts." : " is still running."));
    }
    return a.with("said", (running ? "started " : "stopped ") + quoted(item->getName()) + " in " + quoted(objectName(prim)));
}

LLSD resetScript(const LLSD& args)
{
    const LLUUID prim = target(args);
    const Item item = scriptIn(prim, args);
    sendAboutScript(changeable(prim), item->getUUID(), _PREHASH_ScriptReset, nullptr);
    return LLSD().with("item", item->getUUID()).with("said", "asked for a reset of " + quoted(item->getName()) + " in " + quoted(objectName(prim)));
}

LLSD setItemProperties(const LLSD& args)
{
    const LLUUID prim = target(args);
    const Item item = BDObjects::item(prim, args["item"].asString());
    const LLUUID id = item->getUUID();
    const bool texts = args.has("name") || args.has("description"), next = args.has("next_copy") || args.has("next_modify") || args.has("next_transfer");
    if (!texts && !next) throw BDError("Give a name, a description, or what the next owner may do.");
    Item changed = new LLViewerInventoryItem(item.get());
    const LLPermissions& perm = item->getPermissions();
    if (texts)
    {
        if (!gAgent.allowOperation(PERM_MODIFY, perm, GP_OBJECT_MANIPULATE)) throw BDError("You may not modify " + quoted(item->getName()) + ".");
        if (args.has("name"))
        {
            BDCommands::checkName(args["name"].asString());
            changed->rename(args["name"].asString());
        }
        if (args.has("description")) BDCommands::describe(changed, args["description"].asString());
    }
    if (next) BDCommands::changeNextOwner(changed, args);
    changeable(prim)->updateInventory(changed, TASK_INVENTORY_ITEM_KEY, false);

    constexpr U32 SHOWN = PERM_COPY | PERM_MODIFY | PERM_TRANSFER;
    Item is;
    const bool done = confirmed(prim, [&]
    {
        is = inside(prim, id);
        return is && is->getName() == changed->getName() && is->getDescription() == changed->getDescription() && (is->getPermissions().getMaskNextOwner() & SHOWN) == (changed->getPermissions().getMaskNextOwner() & SHOWN);
    });
    if (!done) throw BDError("Second Life was asked, but it doesn't show" + std::string(is ? ": it is now " + quoted(is->getName()) : "") + ". Look with object_contents.");
    return LLSD().with("item", id).with("name", is->getName()).with("description", is->getDescription()).with("next_owner", BDObjects::nextOwner(is->getPermissions()))
        .with("said", "changed the properties of " + quoted(item->getName()) + " in " + quoted(objectName(prim)));
}

LLSD copyToObject(const LLSD& args)
{
    const LLUUID item_id = BDCommands::findInventory(args["item"].asString(), false);
    const LLUUID prim = target(args, true);
    std::set<LLUUID> before;
    for (const Item& one : BDObjects::contents(BDObjects::get(prim))) before.insert(one->getUUID());

    LLViewerObject* object = changeable(prim, true);
    LLViewerInventoryItem* item = gInventory.getItem(item_id);
    if (!item) throw BDError("The inventory item is gone.");
    const std::string name = item->getName();
    const LLAssetType::EType type = item->getType();
    if (item->getIsLinkType()) throw BDError(quoted(name) + " is a link. Use the item it points to.");
    if (!item->isFinished()) throw BDError("Second Life hasn't sent all about " + quoted(name) + " yet. Try again.");
    if (args.has("running") && !isScript(item)) throw BDError("`running` is for scripts.");
    const bool moves = BDRules::moves(name, item->getPermissions().allowCopyBy(gAgent.getID()), true, args["allow_move"].asBoolean());
    if (!LLToolDragAndDrop::isInventoryDropAcceptable(object, item)) throw BDError("The object doesn't take " + quoted(name) + ". Calling cards and worn things can't go in, attachments only take what has full permissions, and what isn't yours has to be transferable.");
    Item fresh = new LLViewerInventoryItem(item);
    if (isScript(item)) object->saveScript(fresh, !args.has("running") || args["running"].asBoolean(), true, LLUUID::null);
    else
    {
        fresh->setCreationDate(time_corrected());
        object->updateInventory(fresh, TASK_INVENTORY_ITEM_KEY, true);
    }

    Item is;
    const bool done = confirmed(prim, [&]
    {
        for (const Item& one : BDObjects::contents(BDObjects::get(prim)))
        {
            // Second Life adds a number when the name is taken.
            if (!before.count(one->getUUID()) && one->getType() == type && one->getName().compare(0, llmin<size_t>(name.size(), 50), name, 0, 50) == 0) is = one;
        }
        return is.notNull();
    });
    if (!done) throw BDError("Second Life was asked, but " + quoted(name) + " isn't inside after 12 seconds. Look with object_contents before trying again.");
    if (moves)
    {
        // The region has it now, so the viewer's own copy goes.
        gInventory.deleteObject(item_id);
        gInventory.notifyObservers();
    }
    return LLSD().with("item", is->getUUID()).with("name", is->getName()).with("moved", moves).with("said", (moves ? "moved " : "copied ") + quoted(name) + " into " + quoted(objectName(prim)) + (is->getName() == name ? "" : " as " + quoted(is->getName())));
}

LLSD copyFromObject(const LLSD& args)
{
    const LLUUID prim = target(args);
    const Item item = BDObjects::item(prim, args["item"].asString());
    const std::string name = item->getName();
    const LLUUID folder = args.has("folder") ? BDCommands::findInventory(args["folder"].asString(), true) : gInventory.findCategoryUUIDForType(LLFolderType::assetTypeToFolderType(item->getType()));
    for (LLFolderType::EType no : { LLFolderType::FT_CURRENT_OUTFIT, LLFolderType::FT_MY_OUTFITS, LLFolderType::FT_MARKETPLACE_LISTINGS, LLFolderType::FT_TRASH })
    {
        const LLUUID special = gInventory.findCategoryUUIDForType(no);
        if (special.notNull() && (folder == special || gInventory.isObjectDescendentOf(folder, special))) throw BDError("Choose another folder: not in outfits, Marketplace Listings or the Trash.");
    }
    if (folder.isNull() || !gInventory.isObjectDescendentOf(folder, gInventory.getRootFolderID())) throw BDError("The folder has to be in My Inventory.");
    BDCommands::loadInventory(folder);
    auto itemsIn = [&]
    {
        LLInventoryModel::cat_array_t* cats = nullptr;
        LLInventoryModel::item_array_t* items = nullptr;
        gInventory.getDirectDescendentsOf(folder, cats, items);
        return items ? *items : LLInventoryModel::item_array_t();
    };

    LLViewerObject* object = changeable(prim);
    if (!inside(prim, item->getUUID())) throw BDError(quoted(name) + " is no longer inside.");
    const LLPermissions& p = item->getPermissions();
    const bool copies = p.allowCopyBy(gAgent.getID(), gAgent.getGroupID()) && p.allowTransferTo(gAgent.getID());
    const bool moves = BDRules::moves(name, copies, object->permYouOwner() && !object->isAttachment(), args["allow_move"].asBoolean());
    std::set<LLUUID> before;
    for (const auto& one : itemsIn()) before.insert(one->getUUID());
    object->moveInventory(folder, item->getUUID());

    const F64 start = now();
    while (now() - start < CONFIRM)
    {
        llcoro::suspendUntilTimeout(0.25f);
        for (const auto& one : itemsIn())
        {
            if (before.count(one->getUUID()) || one->getType() != item->getType() || one->getName() != name) continue;
            return LLSD().with("item", one->getUUID()).with("name", name).with("folder", folder).with("moved", moves)
                .with("said", (moves ? "moved " : "copied ") + quoted(name) + " out of " + quoted(objectName(prim)));
        }
    }
    throw BDError("Second Life was asked, but " + quoted(name) + " isn't in the folder after 12 seconds. Look with list_folder before trying again.");
}

}

LLViewerObject* BDCommands::mayWorkOn(const LLUUID& id)
{
    mustBeOn();
    LLViewerObject* prim = BDObjects::get(id);
    LLViewerObject* root = prim->getRootEdit();
    deletes().refuseChange(root->getID());
    if (!RlvActions::canEdit(prim) || (prim->isAttachment() && gRlvAttachmentLocks.isLockedAttachment(root))) throw BDError("RLV doesn't allow changing this object.");
    return prim;
}

std::string BDCommands::backUp(const std::string& object, const LLViewerInventoryItem* item, const std::string& text)
{
    const LLDate date = LLDate::now();
    std::string folder = gDirUtilp->getExpandedFilename(LL_PATH_PER_SL_ACCOUNT, "program_backups");
    LLFile::mkdir(folder);
    folder = gDirUtilp->add(folder, date.toLocalDateString("%Y-%m-%d"));
    LLFile::mkdir(folder);
    const std::string name = gDirUtilp->add(folder, BDRules::backupName(date.toLocalDateString("%H%M%S"), object, item->getName(), item->getUUID(), isScript(item)));
    std::string file = name;
    for (int i = 2; LLFile::exists(file) && i < 100; ++i) file = name.substr(0, name.size() - 4) + " " + std::to_string(i) + name.substr(name.size() - 4);
    bool ok = !LLFile::exists(file);
    if (ok)
    {
        llofstream out(file.c_str(), std::ios::out | std::ios::binary);
        out << text;
        out.close();
        llstat info;
        ok = !out.fail() && LLFile::stat(file, &info) == 0 && static_cast<size_t>(info.st_size) == text.size();
    }
    if (!ok) throw BDError("The old text couldn't be backed up on this computer, so nothing was changed.");
    return file;
}

void BDCommands::checkName(const std::string& wanted)
{
    std::string name = wanted;
    LLInventoryObject::correctInventoryName(name);
    if (name.empty() || name != wanted) throw BDError("Second Life doesn't take that name: at most 63 characters, no |, and no spaces around it.");
}

void BDCommands::describe(LLViewerInventoryItem* item, const std::string& description)
{
    if (description.size() > 127) throw BDError("The description is too long: at most 127 bytes.");
    item->setDescription(description);
    if (item->getDescription() != description) throw BDError("Second Life doesn't take that description: it can't have | or line breaks.");
}

void BDCommands::changeNextOwner(LLViewerInventoryItem* item, const LLSD& args)
{
    LLPermissions perm = item->getPermissions();
    const U32 before = perm.getMaskNextOwner();
    if (perm.getOwner() != gAgent.getID()) throw BDError("Only for what you own.");
    if (item->getType() == LLAssetType::AT_LANDMARK || item->getType() == LLAssetType::AT_CALLINGCARD) throw BDError("The next owner's permissions of a landmark or calling card can't change.");
    auto wanted = [&](const char* key, U32 bit) { return args.has(key) ? args[key].asBoolean() : (before & bit) != 0; };
    const BDRules::Next give{ wanted("next_copy", PERM_COPY), wanted("next_modify", PERM_MODIFY), wanted("next_transfer", PERM_TRANSFER) };
    const U32 yours = perm.getMaskBase() & perm.getMaskOwner();
    if (!(yours & PERM_TRANSFER)) throw BDError("You may not give " + quoted(item->getName()) + " away, so it has no next owner.");
    if (auto no = BDRules::mayNotGive(give, { (yours & PERM_COPY) != 0, (yours & PERM_MODIFY) != 0, true })) throw BDError(*no);
    const LLUUID me = gAgent.getID(), group = gAgent.getGroupID();
    // Transfer first and last: one of copy and transfer has to be there all the time.
    perm.setNextOwnerBits(me, group, true, PERM_TRANSFER);
    perm.setNextOwnerBits(me, group, give.copy, PERM_COPY);
    perm.setNextOwnerBits(me, group, give.modify, PERM_MODIFY);
    perm.setNextOwnerBits(me, group, give.transfer, PERM_TRANSFER);
    const U32 mask = perm.getMaskNextOwner();
    if (((mask & PERM_COPY) != 0) != give.copy || ((mask & PERM_MODIFY) != 0) != give.modify || ((mask & PERM_TRANSFER) != 0) != give.transfer) throw BDError("Those permissions can't be set on " + quoted(item->getName()) + ".");
    item->setPermissions(perm);
    // Objects only take the new permissions on when they are rezzed.
    if (mask != before && item->getType() == LLAssetType::AT_OBJECT) item->setFlags(item->getFlags() | LLInventoryItemFlags::II_FLAGS_OBJECT_SLAM_PERM);
}

namespace
{
std::vector<BDDeletes::Item> stamped(const LLUUID& prim)
{
    std::vector<BDDeletes::Item> all;
    for (const Item& one : BDObjects::contents(BDObjects::get(prim))) all.push_back({ one->getUUID(), one->getName(), BDObjects::typeName(one), "", BDObjects::stamp(one) });
    return all;
}

/// Waits for the person, and does what they said. It goes on when the program has long gone.
void deleteWhenAnswered(S32 number, const std::string& program)
{
    using State = BDDeletes::State;
    const std::shared_ptr<BDDeletes> book = sDeletes;
    const BDDeletes::Request request = book->get(number);
    while (book->get(number).state == State::Asked)
    {
        llcoro::suspendUntilTimeout(0.1f);
        book->tick(now());
    }
    const std::string what = std::to_string(request.items.size()) + (request.items.size() == 1 ? " item" : " items") + " in " + quoted(request.object_name);
    bool ok = false, sent = false;
    std::string said;
    switch (book->get(number).state)
    {
    case State::Kept: said = "the person kept " + what; break;
    case State::Late: said = "nobody answered, so nothing was deleted: " + what; break;
    case State::Deleting:
        try
        {
            BDObjects::refreshContents(request.prim);
            const std::string changed = book->changed(number, stamped(request.prim));
            if (!changed.empty()) throw BDError("nothing was deleted: " + changed);
            LLViewerObject* prim = BDObjects::get(request.prim);
            if (book->get(number).state != State::Deleting) throw BDError("nothing was deleted: programs were switched off");
            if (!prim->permModify() || !RlvActions::canEdit(prim) || (prim->isAttachment() && gRlvAttachmentLocks.isLockedAttachment(prim->getRootEdit()))) throw BDError("nothing was deleted: the object can't be changed any more");
            for (const auto& item : request.items) prim->removeInventory(item.id);
            sent = true;
            size_t left = 0;
            confirmed(request.prim, [&]
            {
                left = 0;
                for (const auto& item : request.items) left += inside(request.prim, item.id).notNull();
                return !left;
            });
            if (left) throw BDError(std::to_string(left) + " of " + what + " are still there. Look with object_contents");
            ok = true;
            said = "deleted " + what;
        }
        catch (const BDError& e) { said = e.what(); }
        book->finish(number, ok, said, sent);
        break;
    default: return; // switched off or logged out
    }
    if (BDPrograms::instanceExists() && book == sDeletes) BDPrograms::instance().log(program, "delete_from_object", ok, said);
}

LLSD deleteFromObject(const LLSD& args, const BDContext& context)
{
    S32 number = 0;
    if (args.has("request"))
    {
        if (args.size() > 1) throw BDError("With `request`, leave out the rest.");
        number = args["request"].asInteger();
    }
    else
    {
        if (!args.has("object") || !args.has("items")) throw BDError("`object` and `items` are needed, or `request`.");
        const LLUUID prim = BDObjects::find(args["object"].asString(), args["prim"].asString());
        BDObjects::ask({ prim }, 5.f);
        BDObjects::refreshContents(prim);
        std::vector<BDDeletes::Item> items;
        std::vector<Item> found; // the same ones: the viewer's list can be empty for a moment after a wait
        for (const LLSD& one : llsd::inArray(args["items"]))
        {
            if (!LLUUID::validate(one.asString())) throw BDError("Name the items to delete by UUID, from object_contents.");
            const Item item = inside(prim, one.asUUID());
            if (!item) throw BDError("Nothing inside has the UUID " + one.asString() + ".");
            if (std::any_of(items.begin(), items.end(), [&](const auto& other) { return other.id == item->getUUID(); })) continue;
            items.push_back({ item->getUUID(), item->getName(), BDObjects::typeName(item), "can't be backed up", BDObjects::stamp(item) });
            found.push_back(item);
        }
        if (items.size() > BDDeletes::MOST_ITEMS) deletes().ask(prim, prim, "", items, now()); // says that it is too many
        // The same question again, or another box: known before anything is backed up a second time.
        const BDDeletes::Request* open = deletes().open();
        const std::string name = objectName(prim);
        if (open) number = deletes().ask(BDObjects::get(prim)->getRootEdit()->getID(), prim, name, items, now());
        else
        {
            changeable(prim);
            for (size_t i = 0; i < items.size(); ++i)
            {
                BDDeletes::Item& item = items[i];
                if (item.type != "script" && item.type != "notecard") continue;
                BDObjects::Text text;
                bool read = false, may = true;
                for (int tries = 0; !read && may && tries < 2; ++tries)
                {
                    if (tries)
                    {
                        BDObjects::refreshContents(prim);
                        if (!inside(prim, item.id)) throw BDError("\"" + item.name + "\" is no longer inside. Look again first.");
                    }
                    try { text = BDObjects::readText(prim, item.id); read = true; }
                    catch (const BDObjects::MayNotRead&) { may = false; }
                    catch (const BDError&) {}
                }
                if (!read) // the box says so
                {
                    if (may) item.backup = "couldn't be read";
                    continue;
                }
                BDCommands::backUp(name, found[i], text.text);
                item.backup = text.embedded.empty() ? "backed up" : "only its text is backed up";
            }
            const bool nothing_open = !deletes().open();
            number = deletes().ask(changeable(prim)->getRootEdit()->getID(), prim, name, items, now());
            if (nothing_open)
            {
                BDPrograms::instance().log(context.program, "delete_from_object", true, "asks to delete " + std::to_string(items.size()) + " from " + quoted(name) + " (request " + std::to_string(number) + ")");
                LLFloaterReg::showInstance("bd_delete", LLSD(number), false);
                LLCoros::instance().launch("BDDelete", [number, program = context.program] { deleteWhenAnswered(number, program); });
            }
        }
    }

    const std::shared_ptr<BDDeletes> book = sDeletes;
    if (!book) throw BDError("There is no delete request " + std::to_string(number) + ".");
    const F64 start = now();
    while (book->get(number).isOpen() && now() - start < ANSWER_WITHIN) llcoro::suspendUntilTimeout(0.1f);
    const BDDeletes::Request& request = book->get(number);
    LLSD a = LLSD().with("request", number).with("deleted", request.state == BDDeletes::State::Deleted);
    switch (request.state)
    {
    case BDDeletes::State::Asked:
    case BDDeletes::State::Deleting: a["waiting"] = true; a["why"] = "The person hasn't answered yet. Call this again with only `request`."; break;
    case BDDeletes::State::Kept: a["why"] = "The person chose to keep them."; break;
    case BDDeletes::State::Late: a["why"] = "Nobody answered within 5 minutes, so nothing was deleted."; break;
    case BDDeletes::State::Stopped: a["why"] = "Programs were switched off, or the avatar logged out."; break;
    case BDDeletes::State::Failed: a["why"] = request.said; if (request.sent) a["sent"] = true; break;
    case BDDeletes::State::Deleted: break;
    }
    return a;
}
}

const BDDeletes::Request* BDCommands::deleteRequest(S32 number)
{
    try { return sDeletes ? &sDeletes->get(number) : nullptr; }
    catch (const BDError&) { return nullptr; }
}

void BDCommands::deleteShown(S32 number) { if (sDeletes) sDeletes->shown(number, now()); }
bool BDCommands::deleteMayClick(S32 number) { return sDeletes && sDeletes->mayClick(number, now()); }
void BDCommands::deleteAnswer(S32 number, bool yes) { if (sDeletes) sDeletes->answer(number, yes, now()); }

void BDCommands::mustBeOn()
{
    if (BDPrograms::instance().state() != BDPrograms::State::On) throw BDError("Programs may not use Backdraft any more.");
}

void BDCommands::stopChanges()
{
    stopAsking();
    if (sDeletes) sDeletes->stop();
    sDeletes.reset();
}

std::vector<BDCommand> BDCommands::changes()
{
    const BDParam object{ "object", "string", "The object: its UUID, or its exact name if only one nearby has it.", true };
    const BDParam prim{ "prim", "string", "One of its linked prims: UUID, link number (1 is the root) or exact name. Left out: the object itself." };
    const BDParam item{ "item", "string", "The item inside: UUID or exact name.", true };
    auto make = [](const char* name, const char* description, std::vector<BDParam> params, LLSD (*run)(const LLSD&))
    {
        BDCommand c;
        c.name = name;
        c.permission = BDPermission::Change;
        c.changes = true;
        c.description = description;
        c.params = std::move(params);
        c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };

    BDCommand remove = make("delete_from_object", "Asks the person to let you delete items from inside an object. A box opens in Backdraft, and only they can answer it. There is no Trash: this can't be undone, so ask only for what they want gone. If the answer says waiting, call it again with only `request`. Nothing is deleted if any of the items changed meanwhile. If it answers deleted false with sent true, the delete was asked for and may still happen: look with object_contents.",
        { { "object", "string", "The object: its UUID, or its exact name if only one nearby has it." }, prim, { "items", "strings", "The UUIDs of the items inside, at most 50." }, { "request", "integer", "To go on waiting for an earlier answer: its number, and nothing else." } }, nullptr);
    remove.run = deleteFromObject;
    remove.whilePaused = [](const LLSD& args) { return args.has("request"); };
    remove.queued = false; // others needn't wait for the person
    remove.quiet = true;   // the box's own story is logged when it ends

    return {
        make("write_object_text", "Replaces the text of a notecard or script inside an object. You must be allowed to copy and modify it. The old text is first saved on this computer: `backup`. A script answers compiled and errors with their lines; it is saved even when it doesn't compile, and then it doesn't run. It starts afresh, and stays stopped if it was. In a notecard, keep the special characters that stand for embedded items.",
             { object, item, { "text", "string", "All of the new text.", true }, prim, { "running", "boolean", "For a script. Left out: as it was." }, { "mono", "boolean", "Compile an LSL script for Mono, or for LSL2. Left out: as it was." } }, writeObjectText),
        make("set_script_running", "Starts or stops a script inside an object, and checks that it did.", { object, item, { "running", "boolean", "true to start it, false to stop it.", true }, prim }, setScriptRunning),
        make("reset_script", "Resets a script inside an object: it loses what it remembers and starts again. Second Life doesn't confirm this.", { object, item, prim }, resetScript),
        make("set_object_item_properties", "Changes the name, the description, or what the next owner may do with an item inside an object. What you leave out stays.",
             { object, item, { "name", "string", "At most 63 characters." }, { "description", "string", "At most 127 characters." }, { "next_copy", "boolean", "The next owner may copy it." }, { "next_modify", "boolean", "The next owner may modify it." }, { "next_transfer", "boolean", "The next owner may give it away." }, prim }, setItemProperties),
        make("copy_to_object", "Copies an inventory item into an object, and checks that it is there. The answer has its new UUID, and its name: Second Life adds a number if the name is taken. A script starts running unless running is false.",
             { object, { "item", "string", "The inventory item: its path or UUID.", true }, prim, { "running", "boolean", "For a script: false to put it in stopped." }, { "allow_move", "boolean", "Move what can't be copied: it leaves the inventory." } }, copyToObject),
        make("copy_from_object", "Copies an item from inside an object to the inventory, and checks that it arrived.",
             { object, item, prim, { "folder", "string", "Where to: a folder's path or UUID. Left out: the usual folder for its type." }, { "allow_move", "boolean", "Move what can't be copied: it leaves the object." } }, copyFromObject),
        remove,
    };
}
