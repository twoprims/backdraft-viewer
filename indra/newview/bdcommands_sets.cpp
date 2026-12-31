/**
 * @file bdcommands_sets.cpp
 * @brief Programs: contact sets, nicknames and RLV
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
#include "bdwait.h"
#include "bdwords.h"

#include "lggcontactsets.h"
#include "llinventorymodel.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"
#include "rlvactions.h"
#include "rlvhandler.h"

namespace
{
const BDParam SET{ "set", "string", "The set's exact name.", true };

LLSD person(const LLUUID& id)
{
    LLSD a = LLSD::emptyMap();
    BDPeople::describe(a, id); // leaves out who it is where RLV hides that
    const std::string nickname = BDWords::nickname(LGGContactSets::getInstance()->getPseudonym(id));
    if (!nickname.empty() && nickname != CS_PSEUDONYM && !a["name"].asString().empty()) a["nickname"] = nickname; // not where RLV hides names
    return a;
}

std::string colorText(const LLColor4& color)
{
    const LLColor4U c(color);
    return BDWords::colorText({ c.mV[VRED], c.mV[VGREEN], c.mV[VBLUE] });
}

LLSD describe(const std::string& name)
{
    const LGGContactSets::ContactSet* set = LGGContactSets::getInstance()->getContactSet(name);
    if (!set) throw BDError("The set is gone.");
    LLSD people = LLSD::emptyArray();
    for (const LLUUID& id : set->mFriends) people.append(person(id));
    return LLSD().with("name", set->mName).with("color", colorText(set->mColor)).with("notices", set->mNotify).with("people", people);
}

std::string known(const LLSD& args)
{
    const std::string name = args["set"].asString();
    if (!LGGContactSets::getInstance()->isValidSet(name)) throw BDError("There is no contact set with that name. `contact_sets` lists them.");
    return name;
}

void checkSetName(const std::string& name)
{
    std::string trimmed = name;
    LLStringUtil::trim(trimmed);
    if (trimmed != name || name.empty() || name.size() > 63) throw BDError("A set's name has 1 to 63 bytes, without spaces around it.");
    if (LGGContactSets::getInstance()->isInternalSetName(name)) throw BDError("The viewer keeps that name for itself.");
}

LLSD contactSets()
{
    const LGGContactSets* sets = LGGContactSets::getInstance();
    std::set<LLUUID> all;
    const auto names = sets->getAllContactSets();
    for (const std::string& name : names) if (const auto* set = sets->getContactSet(name)) all.insert(set->mFriends.begin(), set->mFriends.end());
    const uuid_vec_t named = sets->getListOfPseudonymAvs();
    all.insert(named.begin(), named.end());
    for (const LLUUID& id : all) BDPeople::name(id, false); // asks for them all at once
    bdWaitFor(4.f, [&] { return std::all_of(all.begin(), all.end(), [](const LLUUID& id) { return !BDPeople::name(id, false).empty(); }); });
    LLSD list = LLSD::emptyArray(), nicknames = LLSD::emptyArray();
    for (const std::string& name : names) if (sets->isValidSet(name)) list.append(describe(name));
    for (const LLUUID& id : named)
    {
        const LLSD one = person(id);
        if (one.has("nickname")) nicknames.append(one);
    }
    return LLSD().with("sets", list).with("nicknames", nicknames);
}

LLSD editSet(const LLSD& args)
{
    LGGContactSets* sets = LGGContactSets::getInstance();
    std::string name = args["set"].asString();
    const bool is = sets->isValidSet(name), remove = args["delete"].asBoolean();
    if (remove && args.size() > 2) throw BDError("`delete` goes alone.");
    if (remove)
    {
        known(args);
        const LLSD was = describe(name); // so that it can be made again
        sets->removeSet(name);
        return LLSD().with("was", was).with("said", "deleted the set \"" + name + "\". Nobody was unfriended");
    }
    if (is && args.size() < 2) throw BDError("Say what to change.");
    const std::string new_name = args["new_name"].asString();
    if (args.has("new_name"))
    {
        if (!is) throw BDError("There is no contact set with that name. `contact_sets` lists them.");
        checkSetName(new_name);
        if (new_name != name && sets->isValidSet(new_name)) throw BDError("There is already a set with that name.");
    }
    LLColor4 color;
    if (args.has("color"))
    {
        const auto rgb = BDWords::color(args["color"].asString());
        color = LLColor4(LLColor4U(rgb[0], rgb[1], rgb[2], 255));
    }
    if (!is)
    {
        checkSetName(name);
        sets->addSet(name);
    }
    if (args.has("new_name") && new_name != name)
    {
        if (!sets->renameSet(name, new_name)) throw BDError("The viewer didn't rename it.");
        name = new_name;
    }
    if (args.has("color")) sets->setSetColor(name, color);
    if (args.has("notices")) sets->setNotifyForSet(name, args["notices"].asBoolean());
    return describe(name).with("said", is ? "changed the set" : "made the set \"" + name + "\"");
}

LLSD setPeople(const LLSD& args)
{
    if (args["add"].size() == 0 && args["remove"].size() == 0) throw BDError("Give `add`, `remove` or both.");
    known(args);
    uuid_vec_t add, remove;
    for (const LLSD& who : llsd::inArray(args["add"])) add.push_back(BDPeople::find(who.asString()));
    for (const LLSD& who : llsd::inArray(args["remove"])) remove.push_back(BDPeople::find(who.asString()));
    for (const LLUUID& id : add) if (std::find(remove.begin(), remove.end(), id) != remove.end()) throw BDError("Somebody is in both `add` and `remove`.");
    const std::string name = known(args); // finding them may have taken a while
    BDCommands::mustBeOn();
    LGGContactSets* sets = LGGContactSets::getInstance();
    for (const LLUUID& id : remove) sets->removeFriendFromSet(id, name);
    if (!add.empty()) sets->addToSet(add, name);
    return describe(name).with("said", "changed who is in it");
}

LLSD nickname(const LLSD& args)
{
    std::string nickname = args["nickname"].asString();
    LLStringUtil::trim(nickname);
    if (nickname.size() > 63) throw BDError("A nickname has at most 63 bytes.");
    if (nickname == CS_PSEUDONYM) throw BDError("The viewer keeps that one for itself.");
    const LLUUID id = BDPeople::find(args["who"].asString());
    BDCommands::mustBeOn();
    LGGContactSets* sets = LGGContactSets::getInstance();
    if (nickname.empty())
    {
        if (!sets->hasPseudonym(id) || BDWords::nickname(sets->getPseudonym(id)) == CS_PSEUDONYM) // the latter only hides the display name
            return LLSD().with("id", id).with("said", "they have no nickname");
        sets->clearPseudonym(id);
    }
    else
    {
        // The way its own window does it: as if the person had typed it and pressed OK
        const LLSD asked = LLSD().with("payload", LLSD().with("id", id)).with("form", llsd::array(LLSD().with("type", "button").with("name", "Yes").with("index", 0)));
        LGGContactSets::handleSetAvatarPseudonymCallback(asked, LLSD().with("message", nickname).with("Yes", true));
        if (BDWords::nickname(sets->getPseudonym(id)) != nickname) throw BDError("The viewer didn't keep the nickname.");
    }
    return person(id).with("said", nickname.empty() ? "took the nickname away" : "gave the nickname \"" + nickname + "\"");
}

LLSD rlv()
{
    LLSD a = LLSD().with("on", RlvActions::isRlvEnabled());
    if (!RlvActions::isRlvEnabled()) return a;
    LLSD holders = LLSD::emptyArray();
    std::vector<LLUUID> ids;
    for (const auto& [id, object] : gRlvHandler.getObjectMap()) if (gObjectList.findObject(id)) ids.push_back(id);
    BDObjects::ask(ids, 4.f);
    for (const auto& [id, object] : gRlvHandler.getObjectMap())
    {
        LLSD rules = LLSD::emptyArray();
        for (const RlvCommand& rule : object.getCommandList()) rules.append(rule.asString());
        LLSD one = LLSD().with("id", id).with("rules", rules);
        LLViewerObject* holder = gObjectList.findObject(id);
        const LLViewerObject* root = holder ? holder->getRootEdit() : nullptr;
        if (root && root->isAttachment())
        {
            one["worn"] = true;
            if (const LLViewerInventoryItem* item = gInventory.getItem(root->getAttachmentItemID())) one["name"] = item->getName();
        }
        if (!one.has("name")) if (const BDObjects::Properties* p = BDObjects::properties(id)) one["name"] = p->name;
        holders.append(one);
    }
    a["holders"] = holders;
    return a;
}
}

std::vector<BDCommand> BDCommands::sets()
{
    auto make = [](const char* name, BDPermission permission, const char* description, std::vector<BDParam> params, LLSD (*run)(const LLSD&))
    {
        BDCommand c;
        c.name = name;
        c.permission = permission;
        c.description = description;
        c.params = std::move(params);
        c.changes = permission != BDPermission::Read;
        c.worldText = true;
        c.run = [run](const LLSD& args, const BDContext&) { return run(args); };
        return c;
    };
    const BDPermission LOOK = BDPermission::Read, SOCIAL = BDPermission::Social;
    return {
        make("contact_sets", LOOK, "The person's contact sets: name, color, notices and people. And everybody with a nickname. Both are kept on this computer.", {}, [](const LLSD&) { return contactSets(); }),
        make("edit_contact_set", SOCIAL, "Makes a contact set, or changes or deletes one.", { { "set", "string", "Its name. A new one makes a set.", true }, { "new_name", "string", "Renames it." }, { "color", "string", "For its people's names: #RRGGBB." }, { "notices", "boolean", "Say when they come and go." }, { "delete", "boolean", "Deletes the set, not the friendships. `was` in the answer says what was in it." } }, editSet),
        make("contact_set_people", SOCIAL, "Puts people in a contact set, or takes them out.", { SET, { "add", "strings", "UUIDs or whole usernames." }, { "remove", "strings", "UUIDs or whole usernames." } }, setPeople),
        make("nickname", SOCIAL, "Gives somebody a nickname that this viewer shows in place of their name. Nobody else sees it.", { { "who", "string", "UUID or whole username.", true }, { "nickname", "string", "Left out: takes it away." } }, nickname),
        make("rlv", LOOK, "Whether RLV is on, and which objects hold which rules on the avatar.", {}, [](const LLSD&) { return rlv(); }),
    };
}
