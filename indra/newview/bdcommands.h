/**
 * @file bdcommands.h
 * @brief The commands programs can use, in groups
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

#ifndef BD_COMMANDS_H
#define BD_COMMANDS_H

#include "bddeletes.h"
#include "bdevents.h"

#include "llassettype.h"
#include "llinventorytype.h"
#include "lluuid.h"

#include <optional>

class LLChat;
class LLViewerInventoryItem;
class LLViewerObject;

namespace BDCommands
{
    using AddEvent = std::function<void(const std::string& type, BDPermission permission, const LLSD& data)>;
    std::vector<BDCommand> status(std::shared_ptr<BDEvents> events);
    std::vector<BDCommand> chat();
    /// Every line of local chat and of IMs, while programs may use the viewer. It is kept for read_chat, and becomes an event.
    void heard(const LLChat& chat, const AddEvent& add);
    void heardIM(const LLSD& message, const AddEvent& add);
    void forgetChat();
    std::vector<BDCommand> people();
    std::vector<BDCommand> profiles();
    std::vector<BDCommand> groups();
    std::vector<BDCommand> moving();
    std::vector<BDCommand> places();
    std::vector<BDCommand> huds();
    std::vector<BDCommand> land();
    std::vector<BDCommand> sets();
    std::vector<BDCommand> objects();
    std::vector<BDCommand> building();
    std::vector<BDCommand> inventory();
    std::vector<BDCommand> filing();
    std::vector<BDCommand> wearing();
    std::vector<BDCommand> prompts(AddEvent add);

    /// By path or UUID. Throws a BDError.
    LLUUID findInventory(const std::string& wanted, bool folder);
    /// An item or a folder, whichever is there.
    LLUUID findEntry(const std::string& wanted);
    std::string inventoryPath(const LLUUID& id);
    void mayLookInInventory();
    /// Waits until the viewer knows what is in it. Throws a BDError.
    void loadInventory(const LLUUID& folder);
    /// The same for the folders in it too.
    void loadInventoryTree(const LLUUID& folder);
    /// After a login the viewer knows items from its cache, without everything about them. Asks for the rest and waits a while for it.
    void loadItem(const LLUUID& item);

    /// Before doing anything after a wait: the person may have pressed Stop meanwhile. Throws a BDError.
    void mustBeOn();

    /// Before what can't be undone: asks the person in a box in the viewer. Nothing: they said yes, just now. Otherwise the answer
    /// for the program, and nothing may be done. It waits, so look again afterwards at everything that the question was about.
    std::optional<LLSD> askPerson(const BDContext& context, const std::string& command, const std::string& text);
    void stopAsking();

    // For what is in the inventory and in objects alike. Each throws a BDError if it can't be.
    void checkName(const std::string& name);
    void describe(LLViewerInventoryItem* item, const std::string& description);
    /// By next_copy, next_modify and next_transfer. What isn't given stays.
    void changeNextOwner(LLViewerInventoryItem* item, const LLSD& args);
    /// Saves the text on this computer. Returns the file, which is there afterwards.
    std::string backUp(const std::string& where, const LLViewerInventoryItem* item, const std::string& text);

    /// Right before doing something to an object: not while the person is asked about deleting from it, nor when RLV holds it. Throws a BDError.
    LLViewerObject* mayWorkOn(const LLUUID& prim);
    /// Whether a program may put things in this folder. Throws a BDError.
    void mayPutIn(const LLUUID& folder);

    /// Makes an empty item and waits for it: its UUID. Throws a BDError.
    LLUUID newItem(const LLUUID& folder, const std::string& name, const std::string& description, LLAssetType::EType asset, LLInventoryType::EType kind, U32 next_owner);
    /// Saves an item's contents: Second Life's answer, with `asset`. Throws a BDError.
    LLSD saveItem(const std::string& capability, const LLUUID& item, LLAssetType::EType asset, const std::string& contents);

    std::vector<BDCommand> uploading();
    std::vector<BDCommand> changes();
    void stopChanges();
    // For the box that asks the person. Commands must not use these.
    const BDDeletes::Request* deleteRequest(S32 number);
    void deleteShown(S32 number);
    bool deleteMayClick(S32 number);
    void deleteAnswer(S32 number, bool yes);
}

#endif // BD_COMMANDS_H
