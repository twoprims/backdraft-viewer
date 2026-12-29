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

#include "lluuid.h"

namespace BDCommands
{
    std::vector<BDCommand> status(std::shared_ptr<BDEvents> events);
    std::vector<BDCommand> objects();
    std::vector<BDCommand> inventory();
    using AddEvent = std::function<void(const std::string& type, BDPermission permission, const LLSD& data)>;
    std::vector<BDCommand> prompts(AddEvent add);

    /// By path or UUID. Throws a BDError.
    LLUUID findInventory(const std::string& wanted, bool folder);
    /// Waits until the viewer knows what is in it. Throws a BDError.
    void loadInventory(const LLUUID& folder);

    /// Before doing anything after a wait: the person may have pressed Stop meanwhile. Throws a BDError.
    void mustBeOn();

    std::vector<BDCommand> changes();
    void stopChanges();
    // For the box that asks the person. Commands must not use these.
    const BDDeletes::Request* deleteRequest(S32 number);
    void deleteShown(S32 number);
    bool deleteMayClick(S32 number);
    void deleteAnswer(S32 number, bool yes);
}

#endif // BD_COMMANDS_H
