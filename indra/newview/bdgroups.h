/**
 * @file bdgroups.h
 * @brief Asks Second Life about groups, for commands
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

#ifndef BD_GROUPS_H
#define BD_GROUPS_H

#include "llgroupmgr.h"

#include <memory>

class LLMessageSystem;
class LLOfferInfo;

/// What waits also throws a BDError when Second Life doesn't answer.
namespace BDGroups
{
    /// Asks anew and waits. Don't keep the pointer across a wait.
    LLGroupMgrGroupData* fetch(const LLUUID& group, LLGroupChange what, F32 seconds = 20.f);

    struct Found { LLUUID id; std::string name; S32 members = 0; };
    std::vector<Found> search(const std::string& words, size_t most, bool* more);

    struct Listed { LLUUID id, group; std::string subject, from; U32 time = 0; bool attachment = false; S32 type = 0; };
    /// Newest first.
    std::vector<Listed> notices(const LLUUID& group);

    struct Notice
    {
        Listed listed;
        LLUUID from;
        std::string text, item;
        std::shared_ptr<LLOfferInfo> offer; // the attachment, if any
    };
    /// One that `notices` gave.
    Notice notice(const LLUUID& id);

    void forget();

    // From the viewer's message handlers. True: a program had asked, so nobody else needs it.
    bool onFound(LLMessageSystem* msg);
    void onNoticeList(const LLUUID& group, LLMessageSystem* msg);
    /// Takes the offer when it answers true.
    bool onNotice(const LLUUID& group, const LLUUID& from, const std::string& from_name, const std::string& subject, const std::string& text, const std::string& item, LLOfferInfo* offer);
}

#endif // BD_GROUPS_H
