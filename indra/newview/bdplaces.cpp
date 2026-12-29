/**
 * @file bdplaces.cpp
 * @brief Asks Second Life about places and regions, for commands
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

#include "bdplaces.h"

#include "bdcommand.h"
#include "bdwait.h"

#include "llagent.h"
#include "llparcel.h"
#include "llqueryflags.h"
#include "llregionhandle.h"
#include "llworldmap.h"
#include "llworldmapmessage.h"
#include "message.h"

namespace
{
struct Search { std::vector<BDPlaces::Found> found; F64 heard = 0; };
std::map<LLUUID, Search*> sSearches; // by query; each lives in the coroutine that waits for it

struct InfoWaiter : LLRemoteParcelInfoObserver
{
    explicit InfoWaiter(const LLUUID& id) : id(id) { LLRemoteParcelInfoProcessor::getInstance()->addObserver(id, this); }
    ~InfoWaiter() override { LLRemoteParcelInfoProcessor::getInstance()->removeObserver(id, this); }
    void processParcelInfo(const LLParcelData& parcel) override
    {
        if (parcel.parcel_id != id) return;
        data = parcel;
        here = true;
    }
    void setParcelID(const LLUUID&) override {}
    void setErrorStatus(S32, const std::string&) override {}
    LLUUID id;
    LLParcelData data;
    bool here = false;
};
}

std::vector<BDPlaces::Found> BDPlaces::search(const std::string& words)
{
    LLUUID query;
    query.generate();
    Search search;
    struct Turn
    {
        Turn(const LLUUID& id, Search* s) : id(id) { sSearches[id] = s; }
        ~Turn() { sSearches.erase(id); }
        LLUUID id;
    } turn(query, &search);

    LLMessageSystem* msg = gMessageSystem;
    msg->newMessage("DirPlacesQuery");
    msg->nextBlock("AgentData");
    msg->addUUID("AgentID", gAgent.getID());
    msg->addUUID("SessionID", gAgent.getSessionID());
    msg->nextBlock("QueryData");
    msg->addUUID("QueryID", query);
    msg->addString("QueryText", words);
    msg->addU32("QueryFlags", DFQ_DWELL_SORT | DFQ_INC_PG | (gAgent.canAccessMature() ? DFQ_INC_MATURE : 0) | (gAgent.canAccessAdult() ? DFQ_INC_ADULT : 0));
    msg->addS8("Category", LLParcel::C_ANY);
    msg->addString("SimName", "");
    msg->addS32("QueryStart", 0);
    gAgent.sendReliableMessage();

    if (!bdWaitFor(15.f, [&] { return search.heard > 0; })) throw BDError("Second Life didn't answer the search. Try again.");
    bdWaitFor(5.f, [&] { return LLTimer::getTotalSeconds() - search.heard > 1.0; }); // more may follow
    return search.found;
}

bool BDPlaces::onFound(LLMessageSystem* msg)
{
    LLUUID query;
    msg->getUUID("QueryData", "QueryID", query);
    const auto it = sSearches.find(query);
    if (it == sSearches.end()) return false;
    it->second->heard = LLTimer::getTotalSeconds();
    for (S32 i = 0; i < msg->getNumberOfBlocks("QueryReplies"); ++i)
    {
        Found one;
        msg->getUUID("QueryReplies", "ParcelID", one.id, i);
        msg->getString("QueryReplies", "Name", one.name, i);
        msg->getF32("QueryReplies", "Dwell", one.traffic, i);
        if (one.id.notNull()) it->second->found.push_back(one);
    }
    return true;
}

LLParcelData BDPlaces::info(const LLUUID& id)
{
    InfoWaiter waiter(id);
    LLRemoteParcelInfoProcessor::getInstance()->sendParcelInfoRequest(id);
    if (!bdWaitFor(15.f, [&] { return waiter.here; })) throw BDError("Second Life doesn't know a place with that id, or didn't answer. find_place gives the ids.");
    return waiter.data;
}

LLVector3d BDPlaces::region(const std::string& name)
{
    // By the map, and not with a callback: there is room for only one, and the person's own teleport may be waiting for it.
    LLWorldMapMessage::getInstance()->sendNamedRegionRequest(name);
    LLSimInfo* sim = nullptr;
    if (!bdWaitFor(12.f, [&] { return (sim = LLWorldMap::getInstance()->simInfoFromName(name)) != nullptr; })) throw BDError("No region is called \"" + name + "\", or Second Life didn't answer.");
    return sim->getGlobalOrigin();
}
