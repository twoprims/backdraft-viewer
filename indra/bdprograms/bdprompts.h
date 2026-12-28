/**
 * @file bdprompts.h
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

#ifndef BD_PROMPTS_H
#define BD_PROMPTS_H

#include "llsd.h"
#include "lluuid.h"

#include <deque>
#include <optional>
#include <string>
#include <vector>

/// A number belongs to one prompt and is never used again, so an answer can't go to another one.
class BDPrompts
{
public:
    static constexpr size_t MOST = 100;                         // the oldest is forgotten, though it stays on screen
    struct Prompt { S32 number; LLUUID id; std::string kind; LLSD details; };

    S32 add(const LLUUID& id, const std::string& kind, const LLSD& details);    // 0: it was there already
    S32 remove(const LLUUID& id);                               // its number, or 0
    const Prompt& get(S32 number) const;                        // throws a BDError if it's gone
    const std::deque<Prompt>& all() const { return mPrompts; }

    /// Why this permission request may only be refused, if so. `asks` are its bits, and `known` those the viewer knows.
    static std::optional<std::string> mayNotGrant(U32 asks, U32 known, U32 debit, bool experience);
    /// The one answer that is given fits this kind. Throws a BDError otherwise.
    static void checkAnswer(const Prompt& prompt, const LLSD& args);

private:
    std::deque<Prompt> mPrompts;
    S32 mLast = 0;
};

#endif // BD_PROMPTS_H
