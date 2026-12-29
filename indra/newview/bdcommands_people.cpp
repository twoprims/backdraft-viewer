/**
 * @file bdcommands_people.cpp
 * @brief Programs: people nearby, friends, giving and blocking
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
#include "bdquestions.h"
#include "bdrules.h"

#include "llagent.h"
#include "llavataractions.h"
#include "llavatarpropertiesprocessor.h"
#include "llcallingcard.h"
#include "lleventcoro.h"
#include "llgiveinventory.h"
#include "llinstantmessage.h"
#include "llinventoryfunctions.h"
#include "llinventorymodel.h"
#include "llmutelist.h"
#include "llslurl.h"
#include "lltrans.h"
#include "llviewermessage.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "llvoavatar.h"
#include "llworld.h"
#include "rlvactions.h"

void send_lures(const LLSD& notification, const LLSD& response);

namespace
{
std::string quoted(const std::string& text) { return "\"" + text + "\""; }

LLSD nearby()
{
    if (!RlvActions::canShowNearbyAgents()) throw BDError("RLV hides who is nearby.");
    uuid_vec_t ids;
    std::vector<LLVector3d> positions;
    const LLVector3d here = gAgent.getPositionGlobal();
    LLWorld::getInstance()->getAvatars(&ids, &positions, here);
    std::multimap<F64, LLSD> sorted;
    for (size_t i = 0; i < ids.size() && i < positions.size(); ++i)
    {
        if (ids[i] == gAgent.getID()) continue;
        const F64 distance = (positions[i] - here).magVec();
        LLSD a = LLSD().with("distance", ll_round(static_cast<F32>(distance), 0.1f)).with("hears", BDRules::hears(static_cast<F32>(distance)));
        a["height_known"] = gObjectList.findObject(ids[i]) != nullptr;
        BDPeople::describe(a, ids[i]);
        const LLViewerRegion* region = LLWorld::getInstance()->getRegionFromPosGlobal(positions[i]);
        if (region && region != gAgent.getRegion() && RlvActions::canShowLocation()) a["region"] = region->getName();
        sorted.emplace(distance, a);
    }
    LLSD people = LLSD::emptyArray();
    for (const auto& [distance, a] : sorted) people.append(a);
    return LLSD().with("people", people);
}

LLSD rightsOf(S32 rights)
{
    return LLSD().with("online", (rights & LLRelationship::GRANT_ONLINE_STATUS) != 0).with("map", (rights & LLRelationship::GRANT_MAP_LOCATION) != 0).with("modify", (rights & LLRelationship::GRANT_MODIFY_OBJECTS) != 0);
}

LLSD friends()
{
    LLAvatarTracker::buddy_map_t all;
    LLAvatarTracker::instance().copyBuddyList(all);
    LLSD online = LLSD::emptyArray(), offline = LLSD::emptyArray();
    for (const auto& [id, buddy] : all)
    {
        if (!buddy) continue;
        LLSD a;
        BDPeople::describe(a, id);
        if (!a.isDefined()) continue;
        a["online"] = buddy->isOnline();
        a["they_may"] = rightsOf(buddy->getRightsGrantedTo());
        a["you_may"] = rightsOf(buddy->getRightsGrantedFrom());
        (buddy->isOnline() ? online : offline).append(a);
    }
    for (const LLSD& a : llsd::inArray(offline)) online.append(a);
    return LLSD().with("friends", online);
}

LLSD findPerson(const LLSD& args)
{
    const S32 most = args.has("max") ? args["max"].asInteger() : 100;
    if (most < 1 || most > 100) throw BDError("`max` goes from 1 to 100.");
    LLSD people = LLSD::emptyArray();
    const auto found = BDPeople::search(args["name"].asString());
    for (const BDPeople::Person& person : found)
    {
        if (people.size() == static_cast<size_t>(most)) break;
        people.append(LLSD().with("id", person.id).with("name", person.username).with("display", person.display));
    }
    return LLSD().with("people", people).with("more", found.size() > people.size() || found.size() >= 100);
}

LLSD outfit(const LLSD& args)
{
    const LLUUID who = BDPeople::find(args["who"].asString());
    if (who != gAgent.getID() && (!RlvActions::canShowName(RlvActions::SNC_DEFAULT, who) || !RlvActions::canShowNearbyAgents())) throw BDError("RLV hides that.");
    std::vector<std::pair<LLUUID, std::string>> worn; // with its point
    std::vector<LLUUID> ids;
    {
        LLViewerObject* object = gObjectList.findObject(who);
        LLVOAvatar* avatar = object ? object->asAvatar() : nullptr;
        if (!avatar || avatar->isDead()) throw BDError("They aren't here, or too far away for the viewer to see them.");
        for (const auto& [number, point] : avatar->mAttachmentPoints)
        {
            if (!point || point->getIsHUDAttachment()) continue;
            for (const auto& object : point->mAttachedObjects)
            {
                if (!object || object->isDead()) continue;
                worn.emplace_back(object->getID(), LLTrans::getString(point->getName()));
                ids.push_back(object->getID());
            }
        }
    }
    BDObjects::ask(ids, 5.f);
    LLSD list = LLSD::emptyArray();
    for (const auto& [id, point] : worn)
    {
        LLSD a = LLSD().with("object_id", id).with("point", point).with("name", LLSD());
        if (const BDObjects::Properties* p = BDObjects::properties(id))
        {
            a["name"] = p->name;
            a["description"] = p->description;
            const LLUUID maker = p->permissions.getCreator();
            const std::string creator = BDPeople::name(maker, false);
            if (maker == gAgent.getID() || RlvActions::canShowName(RlvActions::SNC_DEFAULT, maker)) a["creator_id"] = maker;
            if (!creator.empty()) a["creator"] = creator;
        }
        const LLViewerObject* object = gObjectList.findObject(id);
        if (object) a["touchable"] = object->flagHandleTouch();
        list.append(a);
    }
    LLSD answer;
    BDPeople::describe(answer, who);
    return answer.with("attachments", list);
}

LLSD blocked()
{
    LLSD list = LLSD::emptyArray();
    for (const LLMute& mute : LLMuteList::instance().getMutes())
    {
        const char* kind = mute.mType == LLMute::AGENT ? "person" : mute.mType == LLMute::OBJECT ? "object" : mute.mType == LLMute::GROUP ? "group" : "name";
        list.append(LLSD().with("id", mute.mID).with("name", mute.mName).with("kind", kind));
    }
    return LLSD().with("blocked", list);
}

/// Somebody else, whose name is known and may be shown. Programs are still on.
struct Other { LLUUID id; std::string name; };
Other other(const LLSD& wanted)
{
    const LLUUID id = BDPeople::find(wanted.asString());
    if (id == gAgent.getID()) throw BDError("That is the avatar itself.");
    const std::string name = BDPeople::name(id);
    if (name.empty()) throw BDError("Second Life doesn't know who that is, or RLV hides it.");
    BDCommands::mustBeOn();
    return { id, name };
}

const LLRelationship* friendly(const Other& who)
{
    const LLRelationship* buddy = LLAvatarTracker::instance().getBuddyInfo(who.id);
    if (!buddy) throw BDError(who.name + " isn't a friend.");
    return buddy;
}

/// What the program wrote itself goes to somebody, as with send_im.
std::string message(const LLSD& args, const BDContext& context, const std::string& otherwise)
{
    if (args.has("message") && !context.allowed.count(BDPermission::SendChat)) throw BDError("This program may not send chat, so leave `message` out.");
    const std::string text = args.has("message") ? args["message"].asString() : otherwise;
    if (text.size() > 400) throw BDError("The message is too long: at most 400 bytes.");
    return text;
}

void mayWriteTo(const Other& who)
{
    if (!RlvActions::canStartIM(who.id) || !RlvActions::canSendIM(who.id)) throw BDError("RLV doesn't allow messages to them.");
}

LLSD give(const LLSD& args)
{
    BDCommands::mayLookInInventory();
    const LLUUID id = BDCommands::findEntry(args["item"].asString());
    const bool folder = gInventory.getCategory(id) != nullptr;
    if (folder) BDCommands::loadInventoryTree(id);
    const Other to = other(args["to"]);
    if (!RlvActions::canGiveInventory(to.id)) throw BDError("RLV doesn't allow giving things to them.");
    if (!gInventory.isObjectDescendentOf(id, gInventory.getRootFolderID())) throw BDError("Only things in My Inventory can be given.");
    for (const auto type : { LLFolderType::FT_TRASH, LLFolderType::FT_MARKETPLACE_LISTINGS, LLFolderType::FT_CURRENT_OUTFIT })
    {
        const LLUUID special = gInventory.findCategoryUUIDForType(type);
        if (special.notNull() && (id == special || gInventory.isObjectDescendentOf(id, special))) throw BDError("Things in the Trash, Marketplace Listings and Current Outfit can't be given.");
    }
    const std::string sent = " to " + to.name + ". They still have to accept it.";
    if (!folder)
    {
        const LLViewerInventoryItem* item = gInventory.getItem(id);
        if (!item) throw BDError("It is gone from the inventory.");
        const std::string name = item->getName();
        if (item->getIsLinkType()) throw BDError(quoted(name) + " is a link. Give the thing itself.");
        if (!item->getPermissions().allowOperationBy(PERM_TRANSFER, gAgent.getID())) throw BDError(quoted(name) + " is no-transfer.");
        if (!LLGiveInventory::isInventoryGiveAcceptable(item)) throw BDError(quoted(name) + " is worn. Take it off first.");
        if (BDRules::moves(name, item->getPermissions().allowCopyBy(gAgent.getID()), true, args["allow_move"].asBoolean()))
        {
            // What the viewer does after its own question about no-copy things
            const LLSD notification = LLSD().with("payload", LLSD().with("agent_id", to.id).with("items", llsd::array(id))).with("form", llsd::array(LLSD().with("type", "button").with("name", "Yes").with("index", 0)));
            LLGiveInventory::handleCopyProtectedItem(notification, LLSD().with("Yes", true));
            if (gInventory.getItem(id)) throw BDError("The viewer didn't give " + quoted(name) + ".");
            return LLSD().with("said", "offered " + quoted(name) + sent + " It was no-copy, so it left the inventory.");
        }
        if (!LLGiveInventory::doGiveInventoryItem(to.id, item)) throw BDError("The viewer didn't give " + quoted(name) + ".");
        return LLSD().with("said", "offered " + quoted(name) + sent);
    }
    const LLViewerInventoryCategory* cat = gInventory.getCategory(id);
    if (!cat) throw BDError("It is gone from the inventory.");
    const std::string name = cat->getName();
    if (LLFolderType::lookupIsProtectedType(cat->getPreferredType())) throw BDError(quoted(name) + " is a system folder.");
    LLInventoryModel::cat_array_t cats;
    LLInventoryModel::item_array_t items;
    gInventory.collectDescendents(id, cats, items, LLInventoryModel::EXCLUDE_TRASH);
    if (items.empty() && cats.empty()) throw BDError(quoted(name) + " is empty.");
    if (static_cast<S32>(items.size() + cats.size()) > LLWorld::getInstance()->getMaxInventoryItemsTransfer()) throw BDError("Too many things for one folder: at most " + std::to_string(LLWorld::getInstance()->getMaxInventoryItemsTransfer()) + ".");
    for (const auto& item : items)
    {
        const std::string which = quoted(item->getName()) + " in it ";
        if (item->getIsLinkType()) throw BDError(which + "is a link, which can't be given.");
        if (!item->getPermissions().allowOperationBy(PERM_TRANSFER, gAgent.getID())) throw BDError(which + "is no-transfer.");
        if (!item->getPermissions().allowCopyBy(gAgent.getID())) throw BDError(which + "is no-copy. Give it by itself, with allow_move.");
        if (get_is_item_worn(item->getUUID())) throw BDError(which + "is worn.");
    }
    if (!LLGiveInventory::doGiveInventoryCategory(to.id, cat)) throw BDError("The viewer didn't give " + quoted(name) + ".");
    return LLSD().with("said", "offered the folder " + quoted(name) + " with " + std::to_string(items.size()) + " items" + sent);
}

LLSD offerTeleport(const LLSD& args, const BDContext& context)
{
    const Other to = other(args["to"]);
    if (!LLAvatarActions::canOfferTeleport(to.id)) throw BDError("The viewer can't offer them a teleport: RLV doesn't allow it, or they are a friend who is offline.");
    mayWriteTo(to);
    const LLViewerRegion* region = gAgent.getRegion();
    if (!region) throw BDError("The avatar isn't in a region now.");
    const std::string text = message(args, context, RlvActions::canShowLocation() ? "Join me in " + region->getName() + "!" : "Join me!");
    send_lures(LLSD().with("payload", LLSD().with("ids", llsd::array(to.id))), LLSD().with("message", text));
    return LLSD().with("said", "offered " + to.name + " a teleport here");
}

LLSD requestTeleport(const LLSD& args, const BDContext& context)
{
    const Other from = other(args["from"]);
    mayWriteTo(from);
    if (!LLAvatarActions::canRequestTeleport(from.id)) throw BDError("The viewer can't ask them for a teleport: they are a friend who is offline.");
    send_improved_im(from.id, from.name, message(args, context, "May I come to you?"), IM_ONLINE, IM_TELEPORT_REQUEST);
    return LLSD().with("said", "asked " + from.name + " for a teleport. If they say yes, their offer comes as a prompt.");
}

LLSD offerFriendship(const LLSD& args, const BDContext& context)
{
    const Other who = other(args["who"]);
    if (LLAvatarTracker::instance().getBuddyInfo(who.id)) throw BDError(who.name + " is a friend already.");
    mayWriteTo(who);
    send_improved_im(who.id, who.name, message(args, context, "Would you be my friend?"), IM_ONLINE, IM_FRIENDSHIP_OFFERED, gInventory.findCategoryUUIDForType(LLFolderType::FT_CALLINGCARD));
    return LLSD().with("said", "offered " + who.name + " friendship. `friends` shows them once they accept.");
}

LLSD endFriendship(const LLSD& args)
{
    const Other who = other(args["who"]);
    friendly(who);
    LLAvatarTracker::instance().terminateBuddy(who.id);
    LLAvatarTracker::instance().notifyObservers();
    return LLSD().with("unconfirmed", true).with("said", "asked Second Life to end the friendship with " + who.name);
}

LLSD friendRights(const LLSD& args, const BDContext& context)
{
    const Other who = other(args["who"]);
    if (args["modify"].asBoolean() && !(friendly(who)->getRightsGrantedTo() & LLRelationship::GRANT_MODIFY_OBJECTS))
    {
        if (auto answer = BDCommands::askPerson(context, "friend_rights", "A program wants to let " + BDQuestions::quoted(who.name) + " edit your objects.\n\nThey could then change, delete or take ANY object you have anywhere in Second Life. Be VERY careful with this."))
            return *answer;
    }
    const S32 before = friendly(who)->getRightsGrantedTo();
    S32 rights = before;
    for (const auto& [name, right] : { std::pair<const char*, S32>{ "online", LLRelationship::GRANT_ONLINE_STATUS }, { "map", LLRelationship::GRANT_MAP_LOCATION }, { "modify", LLRelationship::GRANT_MODIFY_OBJECTS } })
    {
        if (args.has(name)) rights = args[name].asBoolean() ? rights | right : rights & ~right;
    }
    if ((rights & LLRelationship::GRANT_MAP_LOCATION) && !(rights & LLRelationship::GRANT_ONLINE_STATUS)) throw BDError("Who may find the avatar on the map also has to see it online.");
    if (rights == before) return LLSD().with("name", who.name).with("they_may", rightsOf(before)).with("said", "nothing to change");
    LLAvatarPropertiesProcessor::getInstance()->sendFriendRights(who.id, rights);
    for (int i = 0; i < 40; ++i)
    {
        llcoro::suspendUntilTimeout(0.25f);
        const LLRelationship* buddy = LLAvatarTracker::instance().getBuddyInfo(who.id);
        if (!buddy) throw BDError(who.name + " is no longer a friend.");
        if (buddy->getRightsGrantedTo() == rights) return LLSD().with("name", who.name).with("they_may", rightsOf(rights)).with("said", "changed what " + who.name + " may do");
    }
    throw BDError("Second Life hasn't confirmed it. Look at `friends` in a moment.");
}

LLSD blockIt(const LLMute& mute)
{
    if (LLMuteList::instance().isMuted(mute.mID)) return LLSD().with("said", mute.mName + " is blocked already");
    if (!LLMuteList::instance().add(mute)) throw BDError("The viewer can't block that.");
    return LLSD().with("id", mute.mID).with("name", mute.mName).with("said", "blocked " + mute.mName);
}

LLSD block(const LLSD& args)
{
    const Other who = other(args["who"]);
    return blockIt(LLMute(who.id, who.name, LLMute::AGENT));
}

LLSD blockObject(const LLSD& args)
{
    const std::string wanted = args["object"].asString();
    LLUUID id;
    std::string name = args["name"].asString();
    if (LLUUID::validate(wanted)) id = LLUUID(wanted); // it may have spoken from far away
    else id = BDObjects::find(wanted);
    if (id.isNull()) throw BDError("That is the null UUID, which is no object.");
    if (gObjectList.findObject(id))
    {
        BDObjects::ask({ id }, 5.f);
        if (const BDObjects::Properties* p = BDObjects::properties(id); p && name.empty()) name = p->name;
    }
    if (name.empty()) throw BDError("The viewer doesn't see that object, so give its `name` for the block list too.");
    BDCommands::mustBeOn();
    if (const LLViewerObject* object = gObjectList.findObject(id); object && object->isAvatar()) throw BDError("That is a person. Use `block`.");
    return blockIt(LLMute(id, name, LLMute::OBJECT));
}

LLSD unblock(const LLSD& args)
{
    const std::string wanted = args["who"].asString();
    std::vector<LLMute> found;
    for (const LLMute& mute : LLMuteList::instance().getMutes())
    {
        if (LLUUID::validate(wanted) ? mute.mID == LLUUID(wanted) : LLStringUtil::compareInsensitive(mute.mName, wanted) == 0) found.push_back(mute);
    }
    if (found.empty()) throw BDError(quoted(wanted) + " isn't on the block list. `blocked` lists it.");
    if (found.size() > 1) throw BDError("More than one on the block list is called " + quoted(wanted) + ". Give the UUID.");
    if (!LLMuteList::instance().remove(found[0])) throw BDError("The viewer couldn't take it off the block list.");
    return LLSD().with("said", "unblocked " + found[0].mName);
}
}

std::vector<BDCommand> BDCommands::people()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, auto run)
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission == BDPermission::Social;
        c.worldText = !c.changes;
        if constexpr (std::is_invocable_v<decltype(run), const LLSD&, const BDContext&>) c.run = run;
        else c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const BDPermission READ = BDPermission::Read, SOCIAL = BDPermission::Social;
    const BDParam WHO{ "who", "string", "Their UUID or whole username: \"Pixel Moonbeam\", \"pixel.moonbeam\".", true }, FRIEND{ "who", "string", "The friend's UUID or whole username.", true };
    return {
        make("nearby", READ, "People the viewer sees here and in the regions around, nearest first. hears: how quietly the avatar can speak and still be heard (whisper, talk, shout, no). height_known: false when the distance is rough.", {}, [](const LLSD&) { return nearby(); }),
        make("friends", READ, "The avatar's friends, online ones first, with what they may do and what the avatar may do with their things.", {}, [](const LLSD&) { return ::friends(); }),
        make("find_person", READ, "Looks people up in Second Life by username or display name.", { { "name", "string", "A name or a part of one, at least 3 letters.", true }, { "max", "integer", "At most this many (1 to 100; default 100)." } }, findPerson),
        make("outfit", READ, "What someone in view is wearing, as the region shows it to everyone. HUDs and clothing layers don't show. A name of null: Second Life hasn't answered for that one yet.", { WHO }, outfit),
        make("blocked", READ, "The avatar's block list: people, objects, groups and names.", {}, [](const LLSD&) { return blocked(); }),
        make("give", SOCIAL, "Offers someone an item or a folder from the inventory. It can't be taken back once they accept.", {
            { "item", "string", "The item or folder: its path or UUID.", true }, { "to", "string", "Their UUID or whole username.", true }, { "allow_move", "boolean", "Allow a no-copy item, which leaves the inventory." } }, give),
        make("offer_teleport", SOCIAL, "Offers someone a teleport to where the avatar is.", { { "to", "string", "Their UUID or whole username.", true }, { "message", "string", "A message with it. Takes the permission to send chat." } }, offerTeleport),
        make("request_teleport", SOCIAL, "Asks someone for a teleport to where they are.", { { "from", "string", "Their UUID or whole username.", true }, { "message", "string", "A message with it. Takes the permission to send chat." } }, requestTeleport),
        make("offer_friendship", SOCIAL, "Offers someone friendship.", { WHO, { "message", "string", "A message with it. Takes the permission to send chat." } }, offerFriendship),
        make("end_friendship", SOCIAL, "Ends a friendship. They are told, and only a new offer brings it back.", { FRIEND }, endFriendship),
        make("friend_rights", SOCIAL, "Changes what a friend may do. What isn't given stays as it is.", { FRIEND, { "online", "boolean", "May see when the avatar is online." }, { "map", "boolean", "May find the avatar on the map." }, { "modify", "boolean", "May edit, delete and take the avatar's objects. A box in Backdraft asks the person before this is given: if the answer says waiting, call it again in the same way." } }, friendRights),
        make("block", SOCIAL, "Blocks someone: their chat, IMs and offers don't show.", { WHO }, block),
        make("block_object", SOCIAL, "Blocks an object: its chat and dialogs don't show.", { { "object", "string", "Its UUID, or the exact name of one nearby.", true }, { "name", "string", "Its name for the block list, when it isn't nearby." } }, blockObject),
        make("unblock", SOCIAL, "Takes someone or something off the block list.", { { "who", "string", "Its UUID, or its name as `blocked` shows it.", true } }, unblock),
    };
}
