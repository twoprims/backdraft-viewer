/**
 * @file bdland.cpp
 * @brief Asks the region about the land the avatar is on, for commands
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

#include "bdland.h"

#include "bdcommand.h"
#include "bdwait.h"

#include "llagent.h"
#include "llassetstorage.h"
#include "llexperiencecache.h"
#include "llfilesystem.h"
#include "llfloaterreg.h"
#include "llnotecard.h"
#include "llviewerassetstorage.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llworld.h"
#include "message.h"

namespace
{
constexpr S32 SEQUENCE = -73000, NUMBERS = 1000; // from there down. The viewer's own requests use other numbers
S32 sSequence = SEQUENCE;

/// A new number for each request, so that a late answer isn't taken for the next one.
S32 nextSequence() { return sSequence = sSequence <= SEQUENCE - NUMBERS ? SEQUENCE - 1 : sSequence - 1; }
bool ours(S32 sequence) { return sequence < SEQUENCE && sequence >= SEQUENCE - NUMBERS; }

/// Lets one command at a time wait for an answer. Each value lives in the coroutine that waits for it.
template <typename T> struct Wait
{
    Wait(T*& slot, T* value, const char* what) : slot(slot)
    {
        if (!bdWaitFor(30.f, [&] { return !slot; })) throw BDError(std::string("Another program is asking about ") + what + ". Try again.");
        slot = value;
    }
    ~Wait() { slot = nullptr; }
    T*& slot;
};

struct ParcelAnswer { S32 sequence = 0; std::unique_ptr<LLParcel> parcel; };
struct ListsAnswer { S32 id = 0, sequence = 0; LLParcel scratch; U32 heard = 0; F64 last = 0; };
struct TrafficAnswer { S32 id = 0; std::optional<F32> traffic; };
struct OwnersAnswer { std::vector<BDLand::Owner> owners; F64 last = 0; };
struct CovenantAnswer { BDLand::Covenant covenant; bool here = false; };
ParcelAnswer* sParcel = nullptr;
ListsAnswer* sLists = nullptr;
TrafficAnswer* sTraffic = nullptr;
OwnersAnswer* sOwners = nullptr;
CovenantAnswer* sCovenant = nullptr;

bool aboutLandIsOpen() { return LLFloaterReg::instanceVisible("about_land"); }

LLViewerRegion& here()
{
    LLViewerRegion* region = gAgent.getRegion();
    if (!region) throw BDError("The avatar isn't in a region now.");
    return *region;
}

/// Starts a message with who asks.
LLMessageSystem* begin(const char* name)
{
    LLMessageSystem* msg = gMessageSystem;
    msg->newMessage(name);
    msg->nextBlock("AgentData");
    msg->addUUID("AgentID", gAgent.getID());
    msg->addUUID("SessionID", gAgent.getSessionID());
    return msg;
}

BDLand::Lists readLists(S32 parcel)
{
    ListsAnswer answer;
    answer.id = parcel;
    const Wait<ListsAnswer> wait(sLists, &answer, "the land's lists");
    const bool experiences = here().isCapabilityAvailable("RegionExperiences");
    const U32 all = AL_ACCESS | AL_BAN | (experiences ? AL_ALLOW_EXPERIENCE | AL_BLOCK_EXPERIENCE : 0);
    LLMessageSystem* msg = begin("ParcelAccessListRequest");
    msg->nextBlock("Data");
    msg->addS32("SequenceID", answer.sequence = nextSequence());
    msg->addU32("Flags", all);
    msg->addS32("LocalID", parcel);
    msg->sendReliable(here().getHost());
    bdWaitFor(8.f, [&] { return (answer.heard & all) == all; });
    bdWaitFor(6.f, [&] { return LLTimer::getTotalSeconds() - answer.last > 1.0; }); // a long list comes in parts
    BDLand::Lists lists;
    if (answer.heard & AL_ACCESS) lists.allowed = answer.scratch.mAccessList;
    if (answer.heard & AL_BAN) lists.banned = answer.scratch.mBanList;
    if (answer.heard & AL_ALLOW_EXPERIENCE) lists.allowed_experiences = answer.scratch.getExperienceKeysByType(EXPERIENCE_KEY_TYPE_ALLOWED);
    if (answer.heard & AL_BLOCK_EXPERIENCE) lists.blocked_experiences = answer.scratch.getExperienceKeysByType(EXPERIENCE_KEY_TYPE_BLOCKED);
    return lists;
}

bool same(const std::optional<LLAccessEntry::map>& a, const std::optional<LLAccessEntry::map>& b)
{
    if (!a || !b) return !a && !b;
    return a->size() == b->size() && std::equal(a->begin(), a->end(), b->begin(), [](const auto& x, const auto& y) { return x.first == y.first && x.second.mTime == y.second.mTime; });
}
}

std::unique_ptr<LLParcel> BDLand::parcel()
{
    const LLParcel* agent_parcel = LLViewerParcelMgr::getInstance()->getAgentParcel();
    here();
    if (!agent_parcel || agent_parcel->getLocalID() <= 0) throw BDError("The region hasn't said which parcel this is yet. Ask again in a moment.");
    ParcelAnswer answer;
    const Wait<ParcelAnswer> wait(sParcel, &answer, "the land");
    const LLVector3 at = gAgent.getPositionAgent();
    const F32 west = floorf(at.mV[VX] / 4.f) * 4.f, south = floorf(at.mV[VY] / 4.f) * 4.f;
    LLMessageSystem* msg = begin("ParcelPropertiesRequest");
    msg->nextBlock("ParcelData");
    msg->addS32("SequenceID", answer.sequence = nextSequence());
    msg->addF32("West", west);
    msg->addF32("South", south);
    msg->addF32("East", west + 4.f);
    msg->addF32("North", south + 4.f);
    msg->addBOOL("SnapSelection", false);
    msg->sendReliable(here().getHost());
    if (!bdWaitFor(12.f, [&] { return answer.parcel != nullptr; })) throw BDError("The region didn't answer about the land. Try again.");
    return std::move(answer.parcel);
}

BDLand::Lists BDLand::lists(S32 parcel, bool sure)
{
    Lists first = readLists(parcel);
    for (int tries = 0; sure && tries < 4; ++tries)
    {
        Lists second = readLists(parcel);
        if (same(first.allowed, second.allowed) && same(first.banned, second.banned) && same(first.allowed_experiences, second.allowed_experiences) && same(first.blocked_experiences, second.blocked_experiences)) return second;
        first = std::move(second);
        if (tries == 3) throw BDError("The region's answers about the lists differ each time, so nothing was changed. Try again.");
    }
    return first;
}

std::optional<F32> BDLand::traffic(S32 parcel)
{
    TrafficAnswer answer;
    answer.id = parcel;
    const Wait<TrafficAnswer> wait(sTraffic, &answer, "the land's traffic");
    LLMessageSystem* msg = begin("ParcelDwellRequest");
    msg->nextBlock("Data");
    msg->addS32("LocalID", parcel);
    msg->addUUID("ParcelID", LLUUID::null); // filled in on the other side
    msg->sendReliable(here().getHost());
    bdWaitFor(6.f, [&] { return answer.traffic.has_value(); });
    return answer.traffic;
}

std::optional<std::vector<BDLand::Owner>> BDLand::owners(S32 parcel)
{
    if (aboutLandIsOpen()) throw BDError("About Land is open in the viewer, and its list of owners would get mixed up with this one. Try again when it is closed.");
    OwnersAnswer answer;
    const Wait<OwnersAnswer> wait(sOwners, &answer, "who has objects here");
    LLMessageSystem* msg = begin("ParcelObjectOwnersRequest");
    msg->nextBlock("ParcelData");
    msg->addS32("LocalID", parcel);
    msg->sendReliable(here().getHost());
    if (!bdWaitFor(10.f, [&] { return answer.last > 0; })) return std::nullopt;
    bdWaitFor(5.f, [&] { return LLTimer::getTotalSeconds() - answer.last > 1.0; });
    return answer.owners;
}

std::optional<BDLand::Covenant> BDLand::covenant()
{
    CovenantAnswer answer;
    {
        const Wait<CovenantAnswer> wait(sCovenant, &answer, "the covenant");
        begin("EstateCovenantRequest")->sendReliable(here().getHost());
        if (!bdWaitFor(8.f, [&] { return answer.here; })) return std::nullopt;
    }
    if (answer.covenant.notecard.isNull()) return answer.covenant;
    struct Text { std::string text; bool done = false; };
    const auto text = std::make_shared<Text>(); // the answer may come when nobody waits any more
    gAssetStorage->getEstateAsset(gAgent.getRegionHost(), gAgent.getID(), gAgent.getSessionID(), answer.covenant.notecard, LLAssetType::AT_NOTECARD, ET_Covenant,
        [](const LLUUID& id, LLAssetType::EType type, void* data, S32 status, LLExtStat)
        {
            const std::unique_ptr<std::shared_ptr<Text>> to(static_cast<std::shared_ptr<Text>*>(data));
            (*to)->done = true;
            if (status != 0) return;
            LLFileSystem file(id, type, LLFileSystem::READ);
            std::string raw(file.getSize(), '\0');
            if (raw.empty() || !file.read(reinterpret_cast<U8*>(raw.data()), static_cast<S32>(raw.size()))) return;
            LLNotecard notecard(LLNotecard::MAX_SIZE);
            std::istringstream stream(raw);
            if (notecard.importStream(stream)) (*to)->text = notecard.getText();
        }, new std::shared_ptr<Text>(text), true);
    bdWaitFor(10.f, [&] { return text->done; });
    answer.covenant.text = text->text;
    return answer.covenant;
}

bool BDLand::onParcel(LLMessageSystem* msg)
{
    S32 sequence = 0;
    msg->getS32("ParcelData", "SequenceID", sequence);
    if (!ours(sequence)) return false;
    const LLViewerRegion* region = LLWorld::getInstance()->getRegion(msg->getSender());
    if (!sParcel || sParcel->sequence != sequence || !region || region != gAgent.getRegion()) return true;

    S32 id = 0, claimed = 0, claim_price = 0, rent_price = 0, area = 0, region_max = 0, region_total = 0, most = 0, owner_count = 0, group_count = 0, other_count = 0, selected = 0, clean = 0;
    LLUUID owner;
    bool by_group = false, push = false, anonymous = false, age = false, access = true, environment = true;
    U8 status = 0;
    U32 auction = 0, extended = 0;
    F32 bonus = 1.f;
    msg->getS32("ParcelData", "LocalID", id);
    msg->getUUID("ParcelData", "OwnerID", owner);
    msg->getBOOL("ParcelData", "IsGroupOwned", by_group);
    msg->getU32("ParcelData", "AuctionID", auction);
    msg->getS32("ParcelData", "ClaimDate", claimed);
    msg->getS32("ParcelData", "ClaimPrice", claim_price);
    msg->getS32("ParcelData", "RentPrice", rent_price);
    msg->getS32("ParcelData", "Area", area);
    msg->getU8("ParcelData", "Status", status);
    msg->getS32("ParcelData", "SimWideMaxPrims", region_max);
    msg->getS32("ParcelData", "SimWideTotalPrims", region_total);
    msg->getS32("ParcelData", "MaxPrims", most);
    msg->getS32("ParcelData", "OwnerPrims", owner_count);
    msg->getS32("ParcelData", "GroupPrims", group_count);
    msg->getS32("ParcelData", "OtherPrims", other_count);
    msg->getS32("ParcelData", "SelectedPrims", selected);
    msg->getF32("ParcelData", "ParcelPrimBonus", bonus);
    msg->getBOOL("ParcelData", "RegionPushOverride", push);
    msg->getBOOL("ParcelData", "RegionDenyAnonymous", anonymous);
    msg->getS32("ParcelData", "OtherCleanTime", clean);
    if (msg->getNumberOfBlocks("AgeVerificationBlock")) msg->getBOOL("AgeVerificationBlock", "RegionDenyAgeUnverified", age);
    if (msg->getNumberOfBlocks("RegionAllowAccessBlock")) msg->getBOOL("RegionAllowAccessBlock", "RegionAllowAccessOverride", access);
    if (msg->getNumberOfBlocks("ParcelExtendedFlags")) msg->getU32("ParcelExtendedFlags", "Flags", extended);
    if (msg->getNumberOfBlocks("ParcelEnvironmentBlock")) msg->getBOOL("ParcelEnvironmentBlock", "RegionAllowEnvironmentOverride", environment);

    auto parcel = std::make_unique<LLParcel>();
    parcel->init(owner, false, false, false, claimed, claim_price, rent_price, area, other_count, bonus, by_group);
    parcel->setRegionID(region->getRegionID());
    parcel->setLocalID(id);
    parcel->setAuctionID(auction);
    parcel->setOwnershipStatus(static_cast<LLParcel::EOwnershipStatus>(status));
    parcel->setSimWideMaxPrimCapacity(region_max);
    parcel->setSimWidePrimCount(region_total);
    parcel->setMaxPrimCapacity(most);
    parcel->setOwnerPrimCount(owner_count);
    parcel->setGroupPrimCount(group_count);
    parcel->setOtherPrimCount(other_count);
    parcel->setSelectedPrimCount(selected);
    parcel->setParcelPrimBonus(bonus);
    parcel->setCleanOtherTime(clean);
    parcel->setRegionPushOverride(push);
    parcel->setRegionDenyAnonymousOverride(anonymous);
    parcel->setRegionDenyAgeUnverifiedOverride(age);
    parcel->setRegionAllowAccessOverride(access);
    parcel->setRegionAllowEnvironmentOverride(environment);
    parcel->setObscureMOAP(extended != 0);
    parcel->unpackMessage(msg);
    sParcel->parcel = std::move(parcel);
    return true;
}

bool BDLand::onLists(LLMessageSystem* msg)
{
    S32 id = 0, sequence = 0;
    msg->getS32("Data", "SequenceID", sequence);
    U32 flags = 0;
    msg->getS32("Data", "LocalID", id);
    msg->getU32("Data", "Flags", flags);
    if (!sLists || sLists->id != id || msg->getSender() != gAgent.getRegionHost()) return ours(sequence);
    if (ours(sequence) && sequence != sLists->sequence) return true;
    LLParcel& to = sLists->scratch;
    if (flags & AL_ACCESS) to.unpackAccessEntries(msg, &to.mAccessList);
    else if (flags & AL_BAN) to.unpackAccessEntries(msg, &to.mBanList);
    else if (flags & AL_ALLOW_EXPERIENCE) to.unpackExperienceEntries(msg, EXPERIENCE_KEY_TYPE_ALLOWED);
    else if (flags & AL_BLOCK_EXPERIENCE) to.unpackExperienceEntries(msg, EXPERIENCE_KEY_TYPE_BLOCKED);
    sLists->heard |= flags;
    sLists->last = LLTimer::getTotalSeconds();
    return ours(sequence);
}

void BDLand::onTraffic(S32 parcel, F32 traffic) { if (sTraffic && sTraffic->id == parcel) sTraffic->traffic = traffic; }

bool BDLand::onOwners(LLMessageSystem* msg)
{
    if (!sOwners) return false;
    for (S32 i = 0; i < msg->getNumberOfBlocks("Data"); ++i)
    {
        Owner one;
        msg->getUUID("Data", "OwnerID", one.id, i);
        msg->getBOOL("Data", "IsGroupOwned", one.group, i);
        msg->getS32("Data", "Count", one.count, i);
        if (msg->has("DataExtended")) msg->getU32("DataExtended", "TimeStamp", one.newest, i);
        if (one.id.notNull()) sOwners->owners.push_back(one);
    }
    sOwners->last = LLTimer::getTotalSeconds();
    return !aboutLandIsOpen(); // opened meanwhile: the answer doesn't say who asked, so both get it
}

void BDLand::onCovenant(const std::string& estate, const LLUUID& owner, const LLUUID& notecard, U32 changed)
{
    if (!sCovenant) return;
    sCovenant->covenant = { estate, "", owner, notecard, changed };
    sCovenant->here = true;
}
