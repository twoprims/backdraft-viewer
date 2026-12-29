/**
 * @file bdcommands_moving.cpp
 * @brief Programs: moving the avatar, gestures and animations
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

#include "bdobjects.h"
#include "bdpeople.h"
#include "bdplaces.h"
#include "bdrules.h"
#include "bdwait.h"
#include "bdwords.h"

#include "llagent.h"
#include "llanimationstates.h"
#include "llgesturemgr.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "llmultigesture.h"
#include "llslurl.h"
#include "llviewercontrol.h"
#include "llviewernetwork.h"
#include "llviewerobjectlist.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llvoavatarself.h"
#include "llworld.h"
#include "rlvactions.h"
#include "rlvhandler.h"

namespace
{
std::string inQuotes(const std::string& text) { return "\"" + text + "\""; }
bool sitting() { return isAgentAvatarValid() && gAgentAvatarp->isSitting(); }

LLSD teleported(const std::function<void()>& start)
{
    BDCommands::mustBeOn();
    if (gAgent.getTeleportState() != LLAgent::TELEPORT_NONE) throw BDError("The avatar is teleporting already.");
    enum class Now { Going, There, Failed };
    const auto now = std::make_shared<Now>(Now::Going);
    LLViewerParcelMgr& parcels = LLViewerParcelMgr::instance();
    const boost::signals2::scoped_connection there(parcels.setTeleportFinishedCallback([now](const LLVector3d&, const bool&) { *now = Now::There; }));
    const boost::signals2::scoped_connection failed(parcels.setTeleportFailedCallback([now] { *now = Now::Failed; }));
    const LLVector3d before = gAgent.getPositionGlobal();
    start();
    F64 going = LLTimer::getTotalSeconds();
    const bool ended = bdWaitFor(90.f, [&]
    {
        const F64 time = LLTimer::getTotalSeconds();
        if (gAgent.getTeleportState() != LLAgent::TELEPORT_NONE) going = time;
        return *now != Now::Going || time - going > 8.0;
    });
    if (*now == Now::Going && ended && (gAgent.getPositionGlobal() - before).magVec() > 3.0) *now = Now::There; // the viewer didn't say so
    if (*now == Now::Failed || (*now == Now::Going && ended)) throw BDError("The teleport didn't work. The viewer usually says why on screen.");
    if (*now == Now::Going) return LLSD().with("said", "still teleporting: `status` tells where the avatar is").with("unconfirmed", true);
    if (!RlvActions::canShowLocation()) return LLSD().with("said", "arrived");
    bdWaitFor(5.f, [] { return gAgent.getRegion() && !gAgent.getRegion()->getName().empty(); });
    const std::string region = gAgent.getRegion() ? gAgent.getRegion()->getName() : "";
    const LLVector3 at = gAgent.getPositionAgent();
    return LLSD().with("region", region).with("position", LLSD().with("x", ll_round(at.mV[VX], 0.1f)).with("y", ll_round(at.mV[VY], 0.1f)).with("z", ll_round(at.mV[VZ], 0.1f))).with("said", "arrived in " + region);
}

LLSD toPlace(const LLVector3d& to)
{
    return teleported([to]
    {
        if (RlvActions::isRlvEnabled() && !(RlvActions::isLocalTp(to) ? RlvActions::canTeleportToLocal(to) : RlvActions::canTeleportToLocation())) throw BDError("RLV doesn't allow that teleport.");
        gAgent.teleportViaLocation(to);
    });
}

LLSD toLandmark(const LLUUID& item_id)
{
    const LLViewerInventoryItem* item = gInventory.getItem(item_id);
    if (!item || item->getType() != LLAssetType::AT_LANDMARK) throw BDError("That isn't a landmark.");
    const LLUUID landmark = item->getAssetUUID();
    if (landmark.isNull()) throw BDError("That landmark is empty.");
    return teleported([landmark]
    {
        if (RlvActions::hasBehaviour(RLV_BHVR_TPLM) || (sitting() && !RlvActions::canStand())) throw BDError("RLV doesn't allow that teleport.");
        gAgent.teleportViaLandmark(landmark);
    });
}

/// Outside the Trash, with exactly this name.
std::vector<LLUUID> landmarksNamed(const std::string& name)
{
    std::vector<LLUUID> ids;
    if (!gInventory.isInventoryUsable() || RlvActions::hasBehaviour(RLV_BHVR_SHOWINV)) return ids;
    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    LLIsType landmarks(LLAssetType::AT_LANDMARK);
    gInventory.collectDescendentsIf(gInventory.getRootFolderID(), cats, items, LLInventoryModel::EXCLUDE_TRASH, landmarks);
    for (const auto& item : items) if (!item->getIsLinkType() && LLStringUtil::compareInsensitive(item->getName(), name) == 0) ids.push_back(item->getUUID());
    return ids;
}

LLSD teleport(const LLSD& args)
{
    std::string to = args["to"].asString();
    LLStringUtil::trim(to);
    if (LLStringUtil::compareInsensitive(to, "home") == 0)
    {
        return teleported([]
        {
            if ((RlvActions::hasBehaviour(RLV_BHVR_TPLM) && RlvActions::hasBehaviour(RLV_BHVR_TPLOC)) || (sitting() && !RlvActions::canStand())) throw BDError("RLV doesn't allow that teleport.");
            gAgent.teleportHome();
        });
    }
    if (LLUUID::validate(to))
    {
        const LLUUID id(to);
        if (gInventory.getItem(id)) return toLandmark(BDCommands::findInventory(to, false));
        const LLParcelData place = BDPlaces::info(id);
        return toPlace(LLVector3d(place.global_x, place.global_y, place.global_z));
    }
    if (!to.empty() && to[0] == '/') return toLandmark(BDCommands::findInventory(to, false));
    BDWords::Spot spot;
    if (to.find("://") != std::string::npos)
    {
        const LLSLURL slurl(to);
        if (slurl.getType() != LLSLURL::LOCATION) throw BDError("That link doesn't lead to a place in Second Life.");
        if (slurl.getGrid() != LLGridManager::getInstance()->getGrid()) throw BDError("That link is for another grid.");
        const LLVector3 at = slurl.getPosition();
        spot.region = slurl.getRegion();
        spot.has_position = true;
        spot.position = { at.mV[VX], at.mV[VY], at.mV[VZ] };
    }
    else
    {
        const std::vector<LLUUID> landmarks = landmarksNamed(to);
        if (landmarks.size() == 1) return toLandmark(landmarks[0]);
        if (landmarks.size() > 1)
        {
            std::string ids;
            for (const LLUUID& id : landmarks) ids += (ids.empty() ? "" : ", ") + id.asString();
            throw BDError("Several landmarks have that name. Give the UUID of one: " + ids + ".");
        }
        spot = BDWords::spot(to);
        if (!spot.has_position) spot.position = { 128.0, 128.0, 0.0 };
    }
    return toPlace(BDPlaces::region(spot.region) + LLVector3d(spot.position[0], spot.position[1], spot.position[2]));
}

LLSD stand()
{
    if (!sitting()) return LLSD().with("said", "isn't sitting");
    if (!RlvActions::canStand()) throw BDError("RLV doesn't allow standing up.");
    gAgent.standUp();
    if (!bdWaitFor(5.f, [] { return !sitting(); })) throw BDError("The avatar still sits.");
    return LLSD().with("said", "stood up");
}

F32 facing()
{
    const LLVector3 at = gAgent.getAtAxis();
    const F32 degrees = atan2f(at.mV[VX], at.mV[VY]) * RAD_TO_DEG;
    return degrees < 0.f ? degrees + 360.f : degrees;
}

/// Somebody the viewer sees near the avatar. Null: nobody.
LLUUID personNear(const std::string& wanted, LLVector3d& at)
{
    if (!RlvActions::canShowNearbyAgents()) throw BDError("RLV hides who is nearby.");
    uuid_vec_t ids;
    std::vector<LLVector3d> positions;
    LLWorld::getInstance()->getAvatars(&ids, &positions, gAgent.getPositionGlobal());
    const std::string username = LLUUID::validate(wanted) ? "" : BDWords::username(wanted);
    for (size_t i = 0; i < ids.size() && i < positions.size(); ++i)
    {
        if (ids[i] == gAgent.getID() || (username.empty() ? ids[i].asString() != LLUUID(wanted).asString() : BDPeople::name(ids[i], false) != username)) continue;
        at = positions[i];
        return ids[i];
    }
    return LLUUID::null;
}

LLSD face(const LLSD& args)
{
    if (args.has("direction"))
    {
        const std::string wanted = args["direction"].asString();
        LLVector3 to;
        LLVector3d person;
        if (const auto heading = BDWords::heading(wanted, facing())) to.set(sinf(*heading * DEG_TO_RAD), cosf(*heading * DEG_TO_RAD), 0.f);
        else if (personNear(wanted, person).notNull())
        {
            to.set(person - gAgent.getPositionGlobal());
            to.mV[VZ] = 0.f;
        }
        else throw BDError("Nobody nearby has that username, and it isn't a direction. Give n, ne, e and so on, degrees, left, right, around, or somebody nearby.");
        if (sitting()) throw BDError("The avatar sits. Use `stand` first.");
        if (to.normalize() < 0.01f) throw BDError("They are at the same spot.");
        gAgent.stopAutoPilot(true);
        gAgent.resetAxes(to);
    }
    const F32 heading = facing();
    static const char* const NAMES[] = { "north", "northeast", "east", "southeast", "south", "southwest", "west", "northwest" };
    const std::string name = NAMES[static_cast<int>((heading + 22.5f) / 45.f) % 8];
    return LLSD().with("degrees", ll_round(heading)).with("compass", name).with("said", "faces " + name);
}

S32 sWalk = 0; // the newest one

LLSD walk(const LLSD& args)
{
    std::string to = args["to"].asString();
    LLStringUtil::trim(to);
    if (LLStringUtil::compareInsensitive(to, "stop") == 0)
    {
        const bool walking = gAgent.getAutoPilot();
        ++sWalk;
        gAgent.stopAutoPilot(true);
        return LLSD().with("said", walking ? "stopped" : "wasn't walking");
    }
    if (!gAgent.getRegion()) throw BDError("The avatar isn't in a region now.");
    LLVector3d target;
    F32 short_of = 0.5f;
    std::istringstream numbers(to);
    F64 x = 0, y = 0;
    std::string rest;
    if (numbers >> x >> y && !(numbers >> rest))
    {
        const F64 width = gAgent.getRegion()->getWidth();
        if (!(x >= 0 && x <= width && y >= 0 && y <= width)) throw BDError("That spot isn't in this region: x and y go from 0 to 256.");
        target = gAgent.getRegion()->getOriginGlobal() + LLVector3d(x, y, gAgent.getPositionAgent().mV[VZ]);
    }
    else if (RlvActions::canShowNearbyAgents() && personNear(to, target).notNull()) short_of = 2.f;
    else
    {
        target = BDObjects::get(BDObjects::find(to))->getPositionGlobal();
        short_of = 1.5f;
    }
    if (sitting()) throw BDError("The avatar sits. Use `stand` first.");

    const auto left = [&]
    {
        LLVector3d way = target - gAgent.getPositionGlobal();
        way.mdV[VZ] = 0.0;
        return static_cast<F32>(way.magVec());
    };
    const S32 mine = ++sWalk;
    const LLVector3d from = gAgent.getPositionGlobal();
    BDCommands::mustBeOn();
    std::string why;
    if (left() > short_of)
    {
        gAgent.startAutoPilotGlobal(target, "", nullptr, nullptr, nullptr, short_of, 0.03f, false);
        struct Stopper { S32 mine; ~Stopper() { if (sWalk == mine) gAgent.stopAutoPilot(true); } } stopper{ mine }; // also when the person switches programs off
        const F64 start = LLTimer::getTotalSeconds();
        F32 nearest = left();
        F64 nearer = start;
        while (why.empty() && left() > short_of)
        {
            llcoro::suspendUntilTimeout(0.2f);
            BDCommands::mustBeOn();
            const F64 now = LLTimer::getTotalSeconds();
            if (left() < nearest - 0.1f)
            {
                nearest = left();
                nearer = now;
            }
            if (sWalk != mine) why = "another walk or a stop took its place";
            else if (left() <= short_of) break;
            else if (!gAgent.getAutoPilot()) why = "the viewer ended the walk: the person took over, or something is in the way";
            else if (now - nearer > 2.0) why = "something is in the way";
            else if (now - start > 180.0) why = "it took too long";
        }
    }
    const bool arrived = left() <= short_of + 0.5f;
    LLSD a = LLSD().with("arrived", arrived).with("walked", ll_round(static_cast<F32>((gAgent.getPositionGlobal() - from).magVec()), 0.1f)).with("left", ll_round(left(), 0.1f)).with("said", arrived ? "walked there" : "stopped short");
    if (!arrived && !why.empty()) a["why"] = why;
    return a;
}

std::string gestureName(const LLUUID& id, const LLMultiGesture* gesture)
{
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    return item ? item->getName() : gesture ? gesture->mName : "";
}

LLSD gestures()
{
    LLSD list = LLSD::emptyArray();
    for (const auto& [id, gesture] : LLGestureMgr::instance().getActiveGestures())
    {
        LLSD a = LLSD().with("item_id", id).with("name", gestureName(id, gesture));
        if (gesture) a["trigger"] = gesture->getTrigger();
        else a["loading"] = true;
        list.append(a);
    }
    return LLSD().with("gestures", list);
}

LLSD runGesture(const LLSD& args, const BDContext& context)
{
    const std::string wanted = args["gesture"].asString();
    std::vector<BDRules::Thing> named, triggered;
    for (const auto& [id, gesture] : LLGestureMgr::instance().getActiveGestures())
    {
        if (!gesture) continue;
        named.push_back({ id, gestureName(id, gesture) });
        if (!wanted.empty() && LLStringUtil::compareInsensitive(gesture->getTrigger(), wanted) == 0) triggered.push_back(named.back());
    }
    const LLUUID id = triggered.size() == 1 ? triggered[0].id : BDRules::pick(named, wanted, "active gesture");
    static LLCachedControl<bool> enabled(gSavedPerAccountSettings, "FSGesturesEnabled", true);
    if (!enabled) throw BDError("Gestures are switched off in the viewer.");
    LLMultiGesture* gesture = LLGestureMgr::instance().getActiveGestures().find(id)->second;
    for (LLGestureStep* step : gesture->mSteps)
    {
        if (step->getType() == STEP_CHAT && !context.allowed.count(BDPermission::SendChat)) throw BDError("That gesture says something in chat, and this program may not send chat.");
    }
    LLGestureMgr::instance().playGesture(id);
    return LLSD().with("said", "ran " + inQuotes(gestureName(id, gesture)));
}

LLSD setGesture(const LLSD& args, const BDContext& context)
{
    const LLUUID id = gInventory.getLinkedItemID(BDCommands::findInventory(args["gesture"].asString(), false));
    const LLViewerInventoryItem* item = gInventory.getItem(id);
    if (!item || item->getType() != LLAssetType::AT_GESTURE) throw BDError("That isn't a gesture.");
    const std::string name = item->getName();
    LLGestureMgr& all = LLGestureMgr::instance();
    BDCommands::mustBeOn();
    if (!args["on"].asBoolean())
    {
        if (!all.isGestureActive(id)) return LLSD().with("said", inQuotes(name) + " is off already");
        all.deactivateGesture(id);
        return LLSD().with("said", "switched " + inQuotes(name) + " off");
    }
    const bool was_on = all.isGestureActive(id);
    if (!was_on) all.activateGesture(id);
    const auto loaded = [&]
    {
        const auto it = all.getActiveGestures().find(id);
        return it == all.getActiveGestures().end() ? nullptr : it->second;
    };
    if (!bdWaitFor(15.f, [&] { return loaded() != nullptr; })) throw BDError(inQuotes(name) + " didn't load. Look at `gestures`.");
    const LLMultiGesture* gesture = loaded();
    if (!was_on && !context.allowed.count(BDPermission::SendChat) && (!gesture->mReplaceText.empty() || std::any_of(gesture->mSteps.begin(), gesture->mSteps.end(), [](LLGestureStep* step) { return step->getType() == STEP_CHAT; })))
    {
        all.deactivateGesture(id);
        throw BDError("That gesture says something in chat, and this program may not send chat, so it stays off.");
    }
    return LLSD().with("trigger", gesture->getTrigger()).with("said", "switched " + inQuotes(name) + " on");
}

LLUUID animation(const std::string& wanted)
{
    if (!LLUUID::validate(wanted) && wanted.find('/') == std::string::npos)
    {
        std::string name = wanted;
        LLStringUtil::toLower(name);
        const LLUUID id = gAnimLibrary.stringToAnimState(name, false);
        if (id.isNull()) throw BDError("No built-in animation is called " + inQuotes(wanted) + ". Give one such as dance1, or an animation's path or UUID.");
        return id;
    }
    if (LLUUID::validate(wanted) && !gInventory.getItem(LLUUID(wanted)))
    {
        if (LLUUID(wanted).isNull()) throw BDError("That is the null UUID, which is no animation.");
        return LLUUID(wanted);
    }
    const LLViewerInventoryItem* item = gInventory.getItem(BDCommands::findInventory(wanted, false));
    if (!item || item->getType() != LLAssetType::AT_ANIMATION) throw BDError("That isn't an animation.");
    return item->getAssetUUID();
}

LLSD animate(const LLSD& args, bool start)
{
    const std::string wanted = args["animation"].asString();
    const LLUUID id = animation(wanted);
    BDCommands::mustBeOn();
    if (!isAgentAvatarValid()) throw BDError("The avatar isn't there yet. Try again in a moment.");
    if (!start) gAgentAvatarp->stopMotion(id);
    gAgent.sendAnimationRequest(id, start ? ANIM_REQUEST_START : ANIM_REQUEST_STOP);
    return LLSD().with("said", (start ? "plays " : "stopped ") + inQuotes(wanted));
}
}

std::vector<BDCommand> BDCommands::moving()
{
    using Run = std::function<LLSD(const LLSD&, const BDContext&)>;
    auto make = [](const char* name, const char* description, std::vector<BDParam> params, Run run)
    {
        BDCommand c;
        c.name = name;
        c.permission = BDPermission::Move;
        c.description = description;
        c.params = std::move(params);
        c.changes = true;
        c.worldText = false;
        c.run = std::move(run);
        return c;
    };
    auto plain = [](LLSD (*run)(const LLSD&)) -> Run { return [run](const LLSD& args, const BDContext&) { return run(args); }; };
    BDCommand gesture_list = make("gestures", "The active gestures, with the word in chat that runs each.", {}, [](const LLSD&, const BDContext&) { return gestures(); });
    gesture_list.permission = BDPermission::Read;
    gesture_list.changes = false;
    gesture_list.worldText = true;
    BDCommand walking = make("walk", "Walks the avatar in a straight line, and answers when the walk ends. It finds no way around things: it stops where it gets no nearer.", {
        { "to", "string", "\"x y\" in this region, somebody nearby (UUID or username; stops 2 m short), a nearby object (UUID or exact name; 1.5 m short), or \"stop\".", true } }, plain(walk));
    walking.queued = false; // so that "stop" gets through
    const BDParam ANIMATION{ "animation", "string", "A built-in one (\"dance1\"), or one in the inventory by path or UUID, or an animation's own UUID.", true };
    return {
        make("teleport", "Teleports the avatar, and answers when it arrives.", { { "to", "string", "A SLURL, a region (\"Da Boom\" or \"Da Boom 128 128 25\"), \"home\", a landmark (exact name, path or UUID; it comes before a region of that name), or an id from find_place.", true } }, plain(teleport)),
        make("stand", "Stands up, if the avatar sits.", {}, [](const LLSD&, const BDContext&) { return stand(); }),
        make("face", "Turns the avatar, or says which way it faces.", { { "direction", "string", "n, ne, e and so on, degrees (90 is east), left, right, around, or somebody nearby (UUID or username). Without it: only says." } }, plain(face)),
        walking, gesture_list,
        make("run_gesture", "Runs an active gesture: its animations and sounds play for everybody near. One that says something needs the permission to send chat too.", { { "gesture", "string", "Its exact name, or the word that runs it (\"/wave\").", true } }, runGesture),
        make("set_gesture", "Switches a gesture in the inventory on or off. Second Life remembers.", { { "gesture", "string", "Its path or UUID.", true }, { "on", "boolean", "On (true) or off (false).", true } }, setGesture),
        make("play_animation", "Plays an animation on the avatar, for everybody near. An animation overrider it wears may win over it.", { ANIMATION }, [](const LLSD& args, const BDContext&) { return animate(args, true); }),
        make("stop_animation", "Stops an animation.", { ANIMATION }, [](const LLSD& args, const BDContext&) { return animate(args, false); }),
    };
}
