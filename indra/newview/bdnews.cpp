/**
 * @file bdnews.cpp
 * @brief Tells programs what happens around the avatar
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

#include "bdnews.h"

#include "bdpeople.h"

#include "llagent.h"
#include "llviewerregion.h"
#include "rlvactions.h"

BDNews::BDNews(BDCommands::AddEvent add) : mAdd(std::move(add)), mOnline(online())
{
    LLAvatarTracker::instance().addObserver(this);
    mRegion = gAgent.addRegionChangedCallback([this]
    {
        const LLViewerRegion* region = gAgent.getRegion();
        if (!region) return;
        LLSD a = LLSD::emptyMap();
        if (RlvActions::canShowLocation() && !region->getName().empty()) a["region"] = region->getName();
        mAdd("region", BDPermission::Read, a);
    });
}

BDNews::~BDNews() { LLAvatarTracker::instance().removeObserver(this); }

std::set<LLUUID> BDNews::online()
{
    LLAvatarTracker::buddy_map_t friends;
    LLAvatarTracker::instance().copyBuddyList(friends);
    std::set<LLUUID> all;
    for (const auto& [id, relationship] : friends) if (LLAvatarTracker::instance().isBuddyOnline(id)) all.insert(id);
    return all;
}

void BDNews::changed(U32 mask)
{
    if (!(mask & (ONLINE | ADD | REMOVE))) return;
    const std::set<LLUUID> now = online();
    const auto tell = [this](const LLUUID& id, bool is)
    {
        if (!RlvActions::canShowName(RlvActions::SNC_DEFAULT, id)) return;
        LLSD a = LLSD().with("id", id).with("online", is);
        BDPeople::describe(a, id);
        mAdd("friend", BDPermission::Read, a);
    };
    for (const LLUUID& id : now) if (!mOnline.count(id)) tell(id, true);
    for (const LLUUID& id : mOnline) if (!now.count(id) && LLAvatarTracker::instance().isBuddy(id)) tell(id, false);
    mOnline = now;
}
