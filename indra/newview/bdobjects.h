/**
 * @file bdobjects.h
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

#ifndef BD_OBJECTS_H
#define BD_OBJECTS_H

#include "bdcommand.h"
#include "bdrules.h"

#include "llinventory.h"
#include "llpermissions.h"
#include "llsaleinfo.h"
#include "llviewerinventory.h"

class LLMessageSystem;
class LLViewerObject;

/// Everything that waits here can come back to a world where the object is gone: keep UUIDs, not pointers.
namespace BDObjects
{
    /// What the region says about an object when asked.
    struct Properties
    {
        std::string name, description, touch, sit;
        LLPermissions permissions;
        LLSaleInfo sale;
        S32 created = 0;
        F64 heard = 0;
    };

    void onProperties(LLMessageSystem* msg);
    void forget();
    /// Asks the region about these, without selecting them on screen, and waits for the answers. What was heard lately isn't asked again.
    void ask(const std::vector<LLUUID>& ids, F32 seconds, bool again = false);
    const Properties* properties(const LLUUID& id);

    /// Root objects in the world, and what this avatar wears.
    std::vector<BDRules::Thing> around();
    /// The object, or with `prim` (UUID, link number or exact name) one of its linked prims. Throws a BDError.
    LLUUID find(const std::string& object, const std::string& prim = "");
    /// Throws a BDError if it's gone.
    LLViewerObject* get(const LLUUID& id);
    S32 linkNumber(LLViewerObject* prim);

    /// Asks the region what is inside now, however fresh the viewer's own copy looks. Throws a BDError.
    void refreshContents(const LLUUID& prim);
    std::vector<LLPointer<LLViewerInventoryItem>> contents(LLViewerObject* prim);
    /// By UUID or exact name, among what refreshContents brought.
    LLPointer<LLViewerInventoryItem> item(const LLUUID& prim, const std::string& wanted);

    struct Text { std::string text; std::vector<LLPointer<LLInventoryItem>> embedded; };
    struct MayNotRead : BDError { using BDError::BDError; };
    /// The text of a script or notecard inside. Throws MayNotRead if the avatar may not, or another BDError if it didn't work.
    Text readText(const LLUUID& prim, const LLUUID& item);
    /// The same for something in the inventory.
    Text readInventoryText(const LLUUID& item);
    /// Differs once the item has changed.
    std::string stamp(const LLInventoryItem* item);

    /// The avatar's, group's or "you"; empty if unknown or if RLV hides it.
    std::string personName(const LLUUID& id, bool group, bool wait = true);
    /// Asks for the names of all their owners at once, so that personName knows them.
    void askOwnerNames(const std::vector<LLUUID>& objects, F32 seconds);
    std::string typeName(const LLInventoryItem* item);
    LLSD youMay(const LLPermissions& permissions);
    LLSD nextOwner(const LLPermissions& permissions);
}

#endif // BD_OBJECTS_H
