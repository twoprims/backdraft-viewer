/**
 * @file bdpeople.cpp
 * @brief Finds the person or group that a program means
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

#include "bdpeople.h"

#include "bdcommand.h"
#include "bdrules.h"
#include "bdwords.h"

#include "llagent.h"
#include "llavatarnamecache.h"
#include "llcallingcard.h"
#include "llcorehttputil.h"
#include "lleventcoro.h"
#include "llimview.h"
#include "lluri.h"
#include "llviewerregion.h"
#include "llworld.h"
#include "rlvactions.h"

namespace
{
bool mayName(const LLUUID& id) { return id == gAgent.getID() || RlvActions::canShowName(RlvActions::SNC_DEFAULT, id); }

bool known(const LLUUID& id, LLAvatarName& name, bool wait)
{
    for (int tries = 0; tries < 30; ++tries)
    {
        if (LLAvatarNameCache::get(id, &name)) return true;
        if (!wait) return false;
        llcoro::suspendUntilTimeout(0.1f);
    }
    return false;
}
}

std::string BDPeople::name(const LLUUID& id, bool wait)
{
    LLAvatarName name;
    return id.notNull() && mayName(id) && known(id, name, wait) ? name.getAccountName() : "";
}

void BDPeople::describe(LLSD& answer, const LLUUID& id, const std::string& prefix, bool wait)
{
    LLAvatarName name;
    if (id.isNull() || !mayName(id)) return;
    answer[prefix + "id"] = id;
    if (!known(id, name, wait)) return;
    answer[prefix + "name"] = name.getAccountName();
    answer[prefix + "display"] = name.getDisplayName();
}

std::vector<BDPeople::Person> BDPeople::search(const std::string& words)
{
    std::string url = gAgent.getRegionCapability("AvatarPickerSearch"), text = words;
    if (url.empty()) throw BDError("This region can't search for people.");
    LLStringUtil::trim(text);
    if (text.size() < 3 || text.size() > 63) throw BDError("Give at least 3 letters of the name, and at most 63.");
    std::replace(text.begin(), text.end(), '.', ' ');
    if (url.back() != '/') url += "/";
    url += "?page_size=100&names=" + LLURI::escape(text);
    LLCoreHttpUtil::HttpCoroutineAdapter::ptr_t adapter = std::make_shared<LLCoreHttpUtil::HttpCoroutineAdapter>("BDPeople", LLCore::HttpRequest::DEFAULT_POLICY_ID);
    LLCore::HttpOptions::ptr_t options = std::make_shared<LLCore::HttpOptions>();
    options->setTimeout(30);
    const LLSD answer = adapter->getAndSuspend(std::make_shared<LLCore::HttpRequest>(), url, options);
    if (!LLCoreHttpUtil::HttpCoroutineAdapter::getStatusFromLLSD(answer[LLCoreHttpUtil::HttpCoroutineAdapter::HTTP_RESULTS])) throw BDError("Second Life didn't answer the search. Try again.");
    std::vector<Person> found;
    for (const LLSD& one : llsd::inArray(answer["agents"]))
    {
        LLAvatarName name;
        name.fromLLSD(one);
        found.push_back({ one["id"].asUUID(), name.getAccountName(), name.getDisplayName() });
    }
    return found;
}

LLUUID BDPeople::find(const std::string& wanted)
{
    if (LLUUID::validate(wanted))
    {
        const LLUUID id(wanted);
        if (id.isNull()) throw BDError("That is the null UUID, which is nobody.");
        return id;
    }
    const std::string username = BDWords::username(wanted);
    if (username.empty()) throw BDError("\"" + wanted + "\" can't be a username. Give a UUID, or a name such as \"Pixel Moonbeam\" or \"pixel.moonbeam\".");

    std::set<LLUUID> close{ gAgent.getID() };
    LLAvatarTracker::buddy_map_t friends;
    LLAvatarTracker::instance().copyBuddyList(friends);
    for (const auto& [id, what] : friends) close.insert(id);
    uuid_vec_t nearby;
    LLWorld::getInstance()->getAvatars(&nearby);
    close.insert(nearby.begin(), nearby.end());
    for (const auto& [session, im] : LLIMModel::instance().mId2SessionMap) if (im->isP2PSessionType()) close.insert(im->mOtherParticipantID);
    for (const LLUUID& id : close)
    {
        LLAvatarName name;
        if (mayName(id) && LLAvatarNameCache::get(id, &name) && BDWords::username(name.getAccountName()) == username) return id;
    }
    for (const Person& person : search(wanted.find('(') == std::string::npos ? wanted : username))
    {
        if (BDWords::username(person.username) == username) return person.id;
    }
    throw BDError("Nobody was found with the username \"" + wanted + "\". Display names don't count: find_person searches them too.");
}

LLUUID BDPeople::myGroup(const std::string& wanted)
{
    std::vector<BDRules::Thing> groups;
    for (const LLGroupData& group : gAgent.mGroups) groups.push_back({ group.mID, group.mName });
    return BDRules::pick(groups, wanted, "group of yours");
}
