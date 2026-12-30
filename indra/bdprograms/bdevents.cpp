/**
 * @file bdevents.cpp
 * @brief What happened in-world, numbered, for programs that follow along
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

#include "bdevents.h"

#include "lldate.h"
#include "lluuid.h"

#include <sstream>

BDEvents::BDEvents() : mRun(LLUUID::generateNewID().asString().substr(0, 8)) {}

void BDEvents::add(const std::string& type, BDPermission permission, LLSD data)
{
    if (!data.isMap()) data = LLSD::emptyMap();
    data["event"] = ++mLast;
    data["type"] = type;
    data["time"] = LLDate::now().asString();
    mEvents.push_back({ mLast, type, permission, data });
    if (mEvents.size() > KEPT) mEvents.pop_front();
}

std::vector<std::string> BDEvents::texts(const std::string& type, S32 after) const
{
    std::vector<std::string> found;
    for (const Event& event : mEvents)
    {
        if (event.number > after && event.type == type) found.push_back(event.data["text"].asString());
    }
    return found;
}

LLSD BDEvents::read(const LLSD& args, const BDContext& context, const std::function<void(F32)>& sleep) const
{
    constexpr F32 STEP = 0.25f;
    S32 after = llmax(0, args["after"].asInteger());
    const size_t most = args.has("max") ? static_cast<size_t>(llclamp(args["max"].asInteger(), 1, 1000)) : 100;
    std::set<std::string> types;
    std::istringstream parts(args["types"].asString());
    for (std::string part; std::getline(parts, part, ',');)
    {
        part.erase(0, part.find_first_not_of(' '));
        part.erase(part.find_last_not_of(' ') + 1);
        if (!part.empty()) types.insert(part);
    }

    const bool restarted = after > mLast || (args.has("run") && args["run"].asString() != mRun);
    if (restarted) after = 0;
    const bool missed = after > 0 && !mEvents.empty() && mEvents.front().number > after + 1;

    LLSD found = LLSD::emptyArray();
    S32 next = after;
    F64 left = llclamp(args["wait"].asReal(), 0.0, LONGEST_WAIT);
    while (true)
    {
        for (const Event& event : mEvents)
        {
            if (event.number <= next) continue;
            if (found.size() >= most) break;
            next = event.number;
            if (context.allowed.count(event.permission) && (types.empty() || types.count(event.type))) found.append(event.data);
        }
        if (found.size() > 0 || left <= 0.0 || *context.gone) break;
        sleep(STEP);
        left -= STEP;
    }

    LLSD answer;
    answer["events"] = found;
    answer["next_after"] = next;
    answer["run"] = mRun;
    if (missed) answer["missed"] = true;
    if (restarted) answer["restarted"] = true;
    return answer;
}

BDCommand BDEvents::command(std::function<LLSD(const LLSD&, const BDContext&)> run)
{
    BDCommand c;
    c.name = "events";
    c.permission = BDPermission::Read;
    c.description = "What happened after event number `after`: prompts that need an answer, prompts that are gone, lines of chat (each with its conversation), group notices, friends who come and go, a new region, and alerts from Second Life itself, as far as the token allows. "
                    "With `wait`, waits up to that many seconds for something new. Pass back the `next_after` and `run` it returns.";
    c.params = { { "after", "integer", "The event number to read after (0: everything kept, up to 500)." },
                 { "wait", "number", "Seconds to wait when there's nothing new yet (0 to 50; default 0)." },
                 { "max", "integer", "At most this many (1 to 1000; default 100)." },
                 { "types", "string", "Only these types, comma-separated (\"chat,prompt,prompt_gone,notice,friend,region,alert\")." },
                 { "run", "string", "The run `after` came from: after a restart, it reads from the start." } };
    c.run = std::move(run);
    c.queued = false;
    c.quiet = true;
    return c;
}
