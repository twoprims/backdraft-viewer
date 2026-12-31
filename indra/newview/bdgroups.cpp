/**
 * @file bdgroups.cpp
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

#include "llviewerprecompiledheaders.h"

#include "bdgroups.h"

#include "bdcommand.h"
#include "bdrules.h"
#include "bdwait.h"

#include "llagent.h"
#include "llcachename.h"
#include "lleventcoro.h"
#include "llqueryflags.h"
#include "llviewermessage.h"
#include "message.h"

namespace
{
struct Search { std::vector<BDGroups::Found> found; F64 heard = 0; };
std::map<LLUUID, Search*> sSearches; // by query; each lives in the coroutine that waits for it
std::map<LLUUID, F64> sListHeard;    // by group
std::map<LLUUID, BDGroups::Listed> sListed;
BDGroups::Notice* sWanted = nullptr; // lives in the coroutine that waits for it
bool sNoticeHere = false;

struct Watcher : LLGroupMgrObserver
{
    Watcher(const LLUUID& group, LLGroupChange what) : LLGroupMgrObserver(group), mWhat(what) { LLGroupMgr::getInstance()->addObserver(this); }
    ~Watcher() override { LLGroupMgr::getInstance()->removeObserver(this); }
    void changed(LLGroupChange gc) override { seen = seen || gc == mWhat || gc == GC_ALL; }
    bool seen = false;
private:
    LLGroupChange mWhat;
};
}

LLGroupMgrGroupData* BDGroups::fetch(const LLUUID& group, LLGroupChange what, F32 seconds)
{
    LLGroupMgr& groups = *LLGroupMgr::getInstance();
    Watcher watcher(group, what);
    F64 asked = 0;
    const bool there = bdWaitFor(seconds, [&]
    {
        const F64 now = LLTimer::getTotalSeconds();
        if (now - asked > 5.0) // one request may be dropped while another is on its way
        {
            asked = now;
            if (what == GC_PROPERTIES) groups.sendGroupPropertiesRequest(group);
            else if (what == GC_ROLE_DATA) groups.sendGroupRoleDataRequest(group);
            else if (what == GC_TITLES) groups.sendGroupTitlesRequest(group);
            else if (gAgent.getRegionCapability("GroupMemberData").empty()) groups.sendGroupMembersRequest(group);
            else groups.sendCapGroupMembersRequest(group);
        }
        LLGroupMgrGroupData* data = groups.getGroupData(group);
        if (!watcher.seen || !data) return false;
        return what == GC_PROPERTIES ? data->isGroupPropertiesDataComplete() : what == GC_ROLE_DATA ? data->isRoleDataComplete() : what == GC_TITLES || data->isMemberDataComplete();
    });
    LLGroupMgrGroupData* data = groups.getGroupData(group);
    if (!there || !data) throw BDError("Second Life didn't answer about that group. Try again.");
    return data;
}

std::vector<BDGroups::Found> BDGroups::search(const std::string& words, size_t most, bool* more)
{
    LLUUID query;
    query.generate();
    Search search;
    struct Listed
    {
        Listed(const LLUUID& id, Search* s) : id(id) { sSearches[id] = s; }
        ~Listed() { sSearches.erase(id); }
        LLUUID id;
    } listed(query, &search);

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessage("DirFindQuery");
    msg->nextBlock("AgentData");
    msg->addUUID("AgentID", gAgent.getID());
    msg->addUUID("SessionID", gAgent.getSessionID());
    msg->nextBlock("QueryData");
    msg->addUUID("QueryID", query);
    msg->addString("QueryText", words);
    msg->addU32("QueryFlags", DFQ_GROUPS | DFQ_INC_PG | (gAgent.canAccessMature() ? DFQ_INC_MATURE : 0) | (gAgent.canAccessAdult() ? DFQ_INC_ADULT : 0));
    msg->addS32("QueryStart", 0);
    gAgent.sendReliableMessage();

    if (!bdWaitFor(15.f, [&] { return search.heard > 0; })) throw BDError("Second Life didn't answer the search. Try again.");
    bdWaitFor(5.f, [&] { return LLTimer::getTotalSeconds() - search.heard > 1.0; }); // more may follow
    *more = search.found.size() > most;
    if (*more) search.found.resize(most);
    return search.found;
}

bool BDGroups::onFound(LLMessageSystem* msg)
{
    LLUUID query;
    msg->getUUIDFast(_PREHASH_QueryData, _PREHASH_QueryID, query);
    const auto it = sSearches.find(query);
    if (it == sSearches.end()) return false;
    it->second->heard = LLTimer::getTotalSeconds();
    for (S32 i = 0; i < msg->getNumberOfBlocksFast(_PREHASH_QueryReplies); ++i)
    {
        Found one;
        msg->getUUIDFast(_PREHASH_QueryReplies, _PREHASH_GroupID, one.id, i);
        msg->getStringFast(_PREHASH_QueryReplies, _PREHASH_GroupName, one.name, i);
        msg->getS32Fast(_PREHASH_QueryReplies, _PREHASH_Members, one.members, i);
        if (one.id.notNull()) it->second->found.push_back(one);
    }
    return true;
}

std::vector<BDGroups::Listed> BDGroups::notices(const LLUUID& group)
{
    const F64 asked = LLTimer::getTotalSeconds();
    sListHeard[group] = 0;
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessage("GroupNoticesListRequest");
    msg->nextBlock("AgentData");
    msg->addUUID("AgentID", gAgent.getID());
    msg->addUUID("SessionID", gAgent.getSessionID());
    msg->nextBlock("Data");
    msg->addUUID("GroupID", group);
    gAgent.sendReliableMessage();
    if (!bdWaitFor(15.f, [&] { return sListHeard[group] >= asked; })) throw BDError("Second Life didn't answer about the notices. Try again.");
    bdWaitFor(4.f, [&] { return LLTimer::getTotalSeconds() - sListHeard[group] > 0.7; }); // more may follow
    std::vector<Listed> list;
    for (const auto& [id, one] : sListed) if (one.group == group) list.push_back(one);
    std::sort(list.begin(), list.end(), [](const Listed& a, const Listed& b) { return a.time > b.time; });
    return list;
}

void BDGroups::onNoticeList(const LLUUID& group, LLMessageSystem* msg)
{
    const auto heard = sListHeard.find(group);
    if (heard == sListHeard.end()) return; // no program asked about this group
    heard->second = LLTimer::getTotalSeconds();
    for (S32 i = 0; i < msg->getNumberOfBlocks("Data"); ++i)
    {
        Listed one;
        U8 type = 0;
        one.group = group;
        msg->getUUID("Data", "NoticeID", one.id, i);
        if (one.id.isNull()) continue;
        msg->getString("Data", "Subject", one.subject, i);
        msg->getString("Data", "FromName", one.from, i);
        msg->getBOOL("Data", "HasAttachment", one.attachment, i);
        msg->getU8("Data", "AssetType", type, i);
        msg->getU32("Data", "Timestamp", one.time, i);
        one.type = type;
        one.from = LLCacheName::buildUsername(one.from);
        sListed[one.id] = one;
    }
}

BDGroups::Notice BDGroups::notice(const LLUUID& id)
{
    const auto it = sListed.find(id);
    if (it == sListed.end()) throw BDError("No such notice is known. Ask group_notices first.");
    Notice wanted;
    wanted.listed = it->second;
    if (!bdWaitFor(20.f, [] { return !sWanted; })) throw BDError("Another notice is being read. Try again.");
    struct Turn { Turn(Notice* n) { sWanted = n; sNoticeHere = false; } ~Turn() { sWanted = nullptr; } } turn(&wanted);
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessage("GroupNoticeRequest");
    msg->nextBlock("AgentData");
    msg->addUUID("AgentID", gAgent.getID());
    msg->addUUID("SessionID", gAgent.getSessionID());
    msg->nextBlock("Data");
    msg->addUUID("GroupNoticeID", id);
    gAgent.sendReliableMessage();
    if (!bdWaitFor(15.f, [] { return sNoticeHere; })) throw BDError("Second Life didn't answer about that notice. Try again.");
    return wanted;
}

bool BDGroups::onNotice(const LLUUID& group, const LLUUID& from, const std::string& from_name, const std::string& subject, const std::string& text, const std::string& item, LLOfferInfo* offer)
{
    // The answer doesn't name the notice, so this goes by the group, the subject and, if it is named, who sent it
    if (!sWanted || sNoticeHere) return false;
    const bool same_group = sWanted->listed.group == group, same_subject = sWanted->listed.subject == subject, same_sender = BDRules::sameSender(sWanted->listed.from, from_name);
    if (!same_group || !same_subject || !same_sender)
    {
        LL_WARNS("Programs") << "Another notice than the one asked for: group " << same_group << ", subject " << same_subject << ", sender " << same_sender << LL_ENDL;
        return false;
    }
    sWanted->from = from;
    sWanted->text = text;
    sWanted->item = item;
    sWanted->offer.reset(offer);
    sNoticeHere = true;
    return true;
}

void BDGroups::forget()
{
    sListed.clear();
    sListHeard.clear();
}
