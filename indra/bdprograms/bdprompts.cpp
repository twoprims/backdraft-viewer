/**
 * @file bdprompts.cpp
 * @brief Numbers for the prompts that wait for an answer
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

#include "linden_common.h"

#include "bdprompts.h"

#include "bdcommand.h"

#include "llsdutil.h"

#include <algorithm>

S32 BDPrompts::add(const LLUUID& id, const std::string& kind, const LLSD& details)
{
    for (const Prompt& prompt : mPrompts)
    {
        if (prompt.id == id) return 0;
    }
    mPrompts.push_back({ ++mLast, id, kind, details });
    if (mPrompts.size() > MOST) mPrompts.pop_front();
    return mLast;
}

S32 BDPrompts::remove(const LLUUID& id)
{
    auto it = std::find_if(mPrompts.begin(), mPrompts.end(), [&](const Prompt& prompt) { return prompt.id == id; });
    if (it == mPrompts.end()) return 0;
    const S32 number = it->number;
    mPrompts.erase(it);
    return number;
}

const BDPrompts::Prompt& BDPrompts::get(S32 number) const
{
    for (const Prompt& prompt : mPrompts)
    {
        if (prompt.number == number) return prompt;
    }
    const std::string which = std::to_string(number);
    if (number > 0 && number <= mLast) throw BDError("Prompt " + which + " is gone: it was answered, closed or replaced. `pending` lists what is waiting.");
    throw BDError("There is no prompt " + which + ". `pending` lists what is waiting.");
}

std::optional<std::string> BDPrompts::mayNotGrant(U32 asks, U32 known, U32 debit, bool experience)
{
    if (asks & debit) return "It asks to take L$. Programs can only refuse that.";
    if (experience) return "It asks for a whole experience. Programs can only refuse that.";
    if (!asks || (asks & ~known)) return "It asks for something Backdraft doesn't know. Programs can only refuse that.";
    return std::nullopt;
}

void BDPrompts::checkAnswer(const Prompt& prompt, const LLSD& args)
{
    constexpr size_t LONGEST = 254;
    if (prompt.details.has("can_answer") && !prompt.details["can_answer"].asBoolean()) throw BDError("Only the person can answer this one, in Backdraft.");
    const std::string wanted = prompt.kind == "permission" ? "grant" : prompt.kind == "offer" ? "accept" : prompt.details["text_box"].asBoolean() ? "text" : "button";
    for (const char* one : { "grant", "accept", "text", "button" })
    {
        if (args.has(one) != (wanted == one)) throw BDError("This prompt takes `" + wanted + "`.");
    }
    if (wanted == "text" && args["text"].asString().size() > LONGEST) throw BDError("The text is too long: Second Life takes " + std::to_string(LONGEST) + " bytes.");
    if (wanted != "button") return;
    const std::string button = args["button"].asString();
    std::string all;
    for (const LLSD& one : llsd::inArray(prompt.details["buttons"]))
    {
        if (one.asString() == button)
        {
            if (button.compare(0, 12, "Client_Side_") == 0) throw BDError("That button has the name of one of Backdraft's own. Only the person can press it.");
            return;
        }
        all += (all.empty() ? "\"" : ", \"") + one.asString() + "\"";
    }
    throw BDError("The menu has no button \"" + button + "\". It has: " + all + ".", "The menu has no such button.");
}
