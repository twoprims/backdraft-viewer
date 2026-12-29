/**
 * @file bdcommands_prompts.cpp
 * @brief Programs: answering prompts, and touching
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
#include "bdprompts.h"

#include "llagent.h"
#include "llavatarnamecache.h"
#include "lllslconstants.h"
#include "llnotifications.h"
#include "llscriptruntimeperms.h"
#include "lltoolgrab.h"
#include "lltrans.h"
#include "llviewerobject.h"
#include "llviewerwindow.h"
#include "rlvactions.h"

namespace
{
/// Follows the notifications that wait for an answer, for as long as programs may use the viewer.
class Watch
{
public:
    explicit Watch(BDCommands::AddEvent add) : mAdd(std::move(add))
    {
        if (LLNotificationChannelPtr channel = LLNotifications::instance().getChannel("Visible"))
        {
            mListener = channel->connectChanged([this](const LLSD& what) { changed(what); return false; });
        }
    }

    LLSD pending() const;
    LLSD answer(const LLSD& args, const BDContext& context);

private:
    void changed(const LLSD& what);

    BDPrompts mPrompts;
    BDCommands::AddEvent mAdd;
    LLTempBoundListener mListener;
};

/// A UUID and a name, unless RLV hides who it is. The name only if the viewer has it already.
void addPerson(LLSD& details, const std::string& what, const LLUUID& id)
{
    if (id.isNull() || (id != gAgent.getID() && !RlvActions::canShowName(RlvActions::SNC_DEFAULT, id))) return;
    details[what + "_id"] = id;
    LLAvatarName name;
    if (LLAvatarNameCache::get(id, &name)) details[what + "_name"] = name.getUserName();
}

U32 knownPermissions()
{
    U32 known = 0;
    for (const script_perm_t& one : SCRIPT_PERMISSIONS) known |= one.permbit;
    return known;
}

const U32 DEBIT = SCRIPT_PERMISSIONS[SCRIPT_PERMISSION_DEBIT].permbit;

U32 asks(const LLSD& payload)
{
    return static_cast<U32>(payload[payload.has("questions_asked") ? "questions_asked" : "questions"].asInteger());
}

/// What programs are told about a notification: its kind, or nothing if it isn't one for them.
std::string describe(const LLNotificationPtr& notification, LLSD& details)
{
    const std::string name = notification->getName();
    const LLSD& payload = notification->getPayload();
    const LLSD& words = notification->getSubstitutions();
    details["received"] = notification->getDate().asString();

    if (name == "ScriptDialog" || name == "ScriptDialogGroup")
    {
        details["object_name"] = payload["object_name"];
        details["object_id"] = payload["object_id"];
        details["message"] = words["MESSAGE"];
        addPerson(details, "owner", payload["owner_id"].asUUID());
        LLSD buttons = LLSD::emptyArray();
        bool text_box = false;
        const LLSD form = notification->getForm()->asLLSD();
        for (const LLSD& element : llsd::inArray(form))
        {
            if (element["type"].asString() != "button" || element["index"].asInteger() < 0) continue;
            if (element["name"].asString() == TEXTBOX_MAGIC_TOKEN) text_box = true;
            buttons.append(element["name"].asString());
        }
        details["text_box"] = text_box;
        if (!text_box) details["buttons"] = buttons;
        return "menu";
    }
    if (name == "ScriptQuestion" || name == "ScriptQuestionCaution" || name == "ScriptQuestionExperience")
    {
        details["object_name"] = payload["object_name"];
        details["object_id"] = payload["task_id"];
        if (RlvActions::canShowName(RlvActions::SNC_DEFAULT)) details["owner_name"] = payload["owner_name"];
        LLSD list = LLSD::emptyArray();
        for (const script_perm_t& one : SCRIPT_PERMISSIONS)
        {
            if (asks(payload) & one.permbit) list.append(LLTrans::getString(one.question));
        }
        details["asks"] = list;
        details["asks_debit"] = (asks(payload) & DEBIT) != 0;
        const auto no = BDPrompts::mayNotGrant(asks(payload), knownPermissions(), DEBIT, payload.has("experience"));
        details["can_grant"] = !no;
        if (no) details["why_not"] = *no;
        return "permission";
    }

    const bool from_object = name == "ObjectGiveItem" || name == "OwnObjectGiveItem";
    if (from_object || name == "UserGiveItem" || name == "UserGiveItemLegacy")
    {
        details["offer"] = from_object ? "object_inventory" : "inventory";
        if (from_object) details["object_name"] = words["OBJECTFROMNAME"];
        details["title"] = words["OBJECTNAME"];
        details["type"] = words["OBJECTTYPE"];
    }
    else if (LLStringUtil::startsWith(name, "TeleportOffered"))
    {
        details["offer"] = "teleport";
        details["message"] = words["MESSAGE"];
        if (name != "TeleportOffered" && name != "TeleportOffered_SLUrl") details["can_answer"] = false; // these change what the person may see
    }
    else if (name == "TeleportRequest" || name == "FriendshipOffered" || name == "JoinGroup")
    {
        details["offer"] = name == "TeleportRequest" ? "teleport_request" : name == "JoinGroup" ? "group_invite" : "friendship";
        details["message"] = words["MESSAGE"];
        details["can_answer"] = false;
    }
    else return "";
    addPerson(details, "from", payload["from_id"].asUUID());
    return "offer";
}

LLSD asEvent(const BDPrompts::Prompt& prompt)
{
    LLSD a = prompt.details;
    a["prompt"] = prompt.number;
    a["kind"] = prompt.kind;
    return a;
}

void Watch::changed(const LLSD& what)
{
    const LLUUID id = what["id"].asUUID();
    const LLNotificationPtr notification = LLNotifications::instance().find(id);
    if (what["sigtype"].asString() == "delete" || !notification || !notification->isActive())
    {
        if (S32 number = mPrompts.remove(id)) mAdd("prompt_gone", BDPermission::Prompts, LLSD().with("prompt", number));
        return;
    }
    if (notification->getName() == "GroupNotice")
    {
        if (what["sigtype"].asString() != "add") return; // kept from before
        const LLSD& payload = notification->getPayload();
        LLSD a = LLSD().with("group_id", payload["group_id"]).with("group_name", notification->getSubstitutions()["GROUP"]).with("subject", payload["subject"]).with("text", payload["message"]);
        addPerson(a, "from", payload["sender_id"].asUUID());
        if (!payload["inventory_name"].asString().empty()) a["attachment"] = payload["inventory_name"];
        mAdd("notice", BDPermission::ReadChat, a);
        return;
    }
    LLSD details;
    const std::string kind = describe(notification, details);
    if (!kind.empty() && mPrompts.add(id, kind, details)) mAdd("prompt", BDPermission::Prompts, asEvent(mPrompts.all().back()));
}

LLSD Watch::pending() const
{
    LLSD list = LLSD::emptyArray();
    for (const BDPrompts::Prompt& prompt : mPrompts.all())
    {
        LLSD one = asEvent(prompt);
        // A name that wasn't known when it came may be now.
        for (const char* who : { "owner", "from" })
        {
            const std::string key(who);
            if (one.has(key + "_id") && !one.has(key + "_name")) addPerson(one, key, one[key + "_id"].asUUID());
        }
        list.append(one);
    }
    return LLSD().with("prompts", list);
}

LLSD Watch::answer(const LLSD& args, const BDContext& context)
{
    const S32 number = args["prompt"].asInteger();
    const BDPrompts::Prompt prompt = mPrompts.get(number);
    BDPrompts::checkAnswer(prompt, args);
    if (args.has("folder") && !(prompt.kind == "offer" && prompt.details["type"].isDefined() && args["accept"].asBoolean())) throw BDError("`folder` is for accepting an item.");
    // Finding the folder can take a while, so everything about the prompt is looked at afterwards.
    LLUUID folder;
    if (args.has("folder"))
    {
        if (!context.allowed.count(BDPermission::Change)) throw BDError("Choosing the folder needs \"Change inventory and objects\".");
        folder = BDCommands::findInventory(args["folder"].asString(), true);
    }

    BDCommands::mustBeOn();
    const LLNotificationPtr notification = LLNotifications::instance().find(prompt.id);
    if (!notification || !notification->isActive())
    {
        mPrompts.remove(prompt.id);
        mPrompts.get(number); // says that it's gone
    }
    LLSD response = notification->getResponseTemplate();
    std::string from = prompt.details["object_name"].asString();
    if (prompt.kind == "menu")
    {
        if (args.has("text"))
        {
            const std::string text = args["text"].asString();
            response[TEXTBOX_MAGIC_TOKEN] = text.empty() ? LLSD(true) : LLSD(text); // true: nothing was typed, but it was sent
        }
        else response[args["button"].asString()] = true;
    }
    else if (prompt.kind == "permission")
    {
        const bool grant = args["grant"].asBoolean();
        const LLSD& payload = notification->getPayload();
        if (grant)
        {
            if (auto no = BDPrompts::mayNotGrant(asks(payload) | static_cast<U32>(payload["questions"].asInteger()), knownPermissions(), DEBIT, payload.has("experience"))) throw BDError(*no);
        }
        const bool caution = notification->getName() == "ScriptQuestionCaution";
        response[grant ? (caution ? "Grant" : "Yes") : (caution ? "Deny" : "No")] = true;
    }
    else
    {
        const bool accept = args["accept"].asBoolean();
        from = prompt.details.has("from_name") ? prompt.details["from_name"].asString() : from;
        if (prompt.details["offer"].asString() == "teleport")
        {
            if (accept && !context.allowed.count(BDPermission::Move)) throw BDError("Accepting a teleport needs \"Move and touch things\".");
            if (accept && (!RlvActions::canStand() || !RlvActions::canAcceptTpOffer(notification->getPayload()["from_id"].asUUID()))) throw BDError("RLV doesn't allow this teleport.");
            response[accept ? "Teleport" : "Cancel"] = true;
        }
        else
        {
            response[accept ? (notification->getName() == "UserGiveItemLegacy" ? "Accept" : "Keep") : "Discard"] = true;
            if (folder.notNull())
            {
                response["accept_in"] = true;
                response["accept_in_folder"] = folder;
            }
        }
    }
    notification->respond(response);
    LLNotifications::instance().cancel(notification); // closes its window
    return LLSD().with("prompt", number).with("said", "answered prompt " + std::to_string(number) + (from.empty() ? "" : " from \"" + from + "\""));
}

LLSD touchObject(const LLSD& args)
{
    const LLUUID id = BDObjects::find(args["object"].asString(), args["prim"].asString());
    BDObjects::ask({ id }, 3.f);
    BDCommands::mustBeOn(); // a touch can make a script pay
    LLViewerObject* object = BDObjects::get(id);
    if (!RlvActions::canTouch(object)) throw BDError("RLV doesn't allow touching it.");
    if (!object->flagHandleTouch() && !object->getRootEdit()->flagHandleTouch()) throw BDError("Nothing in it answers a touch.");
    LLPickInfo pick; // the middle of the object, as Area Search does
    send_ObjectGrab_message(object, pick, LLVector3::zero);
    send_ObjectDeGrab_message(object, pick);
    const BDObjects::Properties* p = BDObjects::properties(id);
    return LLSD().with("object_id", id).with("said", p ? "touched \"" + p->name + "\"" : "touched " + id.asString());
}
}

std::vector<BDCommand> BDCommands::prompts(AddEvent add)
{
    auto watch = std::make_shared<Watch>(std::move(add));

    BDCommand pending;
    pending.name = "pending";
    pending.permission = BDPermission::Prompts;
    pending.description = "The prompts on screen that wait for an answer: menu (a script's buttons, or a text box), permission (what a script asks for) and offer (items, teleports). Each has prompt, its number for `answer`. can_answer false: only the person can answer it.";
    pending.run = [watch](const LLSD&, const BDContext&) { return watch->pending(); };

    BDCommand answer;
    answer.name = "answer";
    answer.permission = BDPermission::Prompts;
    answer.changes = true;
    answer.description = "Answers one prompt, and closes it on screen. A menu takes button, a text box text, a permission request grant, an offer accept. A request to take L$ or for an experience can only be refused. A menu's button can make a script pay out L$: ask the person first.";
    answer.params = { { "prompt", "integer", "Its number, from `pending` or a prompt event.", true },
                      { "button", "string", "A menu's button, exactly as it is written." }, { "text", "string", "What to type in a text box." },
                      { "grant", "boolean", "Give a script the permission, or refuse." }, { "accept", "boolean", "Take the offer, or decline." },
                      { "folder", "string", "Where an accepted item goes: a folder's path or UUID." } };
    answer.run = [watch](const LLSD& args, const BDContext& context) { return watch->answer(args, context); };

    BDCommand touch;
    touch.name = "touch_object";
    touch.permission = BDPermission::Move;
    touch.changes = true;
    touch.description = "Touches an object, as a click would, but never pays, buys, opens or sits. A menu it answers with comes as a prompt event. Touching can make a script pay out L$: ask the person first.";
    touch.params = { { "object", "string", "The object: its UUID, or its exact name if only one nearby has it.", true }, { "prim", "string", "One of its linked prims: UUID, link number or exact name." } };
    touch.run = [](const LLSD& args, const BDContext&) { return touchObject(args); };
    return { pending, answer, touch };
}
