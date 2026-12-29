/**
 * @file bdquestions.cpp
 * @brief What programs ask the person before something that can't be undone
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

#include "bdquestions.h"

#include "bdcommand.h"

#include "llstring.h"

#include <algorithm>

S32 BDQuestions::ask(const std::string& program, const std::string& command, const std::string& text, F64 now)
{
    tick(now);
    const auto its_own = [&](const Question& one) { return one.program == program && one.command == command; };
    for (const Question& one : mQuestions) if (its_own(one) && one.text == text) return one.number;
    std::erase_if(mQuestions, its_own);
    if (std::any_of(mQuestions.begin(), mQuestions.end(), [](const Question& one) { return one.state == State::Asked; })) throw BDError("The person is being asked something else already. One question at a time: try again when they have answered.");
    Question one;
    one.number = ++mLast;
    one.program = program;
    one.command = command;
    one.text = text;
    one.asked = now;
    mQuestions.push_back(one);
    return mLast;
}

std::optional<BDQuestions::State> BDQuestions::take(S32 number, F64 now)
{
    tick(now);
    const auto it = std::find_if(mQuestions.begin(), mQuestions.end(), [number](const Question& one) { return one.number == number; });
    if (it == mQuestions.end()) return State::Late;
    if (it->state == State::Asked) return std::nullopt;
    const State answer = it->state;
    mQuestions.erase(it);
    return answer;
}

const BDQuestions::Question* BDQuestions::find(S32 number) const
{
    const auto it = std::find_if(mQuestions.begin(), mQuestions.end(), [number](const Question& one) { return one.number == number; });
    return it == mQuestions.end() ? nullptr : &*it;
}

void BDQuestions::shown(S32 number, F64 now)
{
    for (Question& one : mQuestions) if (one.number == number && !one.shown) one.shown = now;
}

bool BDQuestions::mayClick(S32 number, F64 now) const
{
    const Question* one = find(number);
    return one && one->state == State::Asked && one->shown && now - one->shown >= TOO_SOON;
}

bool BDQuestions::answer(S32 number, bool yes, F64 now)
{
    tick(now);
    if (yes && !mayClick(number, now)) return false;
    for (Question& one : mQuestions)
    {
        if (one.number != number || one.state != State::Asked) continue;
        one.state = yes ? State::Yes : State::No;
        one.ended = now;
        return true;
    }
    return false;
}

void BDQuestions::tick(F64 now)
{
    for (Question& one : mQuestions)
    {
        if (one.state != State::Asked || now - one.asked < OPEN_FOR) continue;
        one.state = State::Late;
        one.ended = now;
    }
    std::erase_if(mQuestions, [now](const Question& one) { return one.state != State::Asked && now - one.ended > KEPT_FOR; });
}

void BDQuestions::stop() { mQuestions.clear(); }

std::string BDQuestions::quoted(const std::string& name)
{
    constexpr S32 MOST = 64;
    std::string plain = utf8str_truncate(name, MOST);
    if (plain.size() < name.size()) plain += "...";
    for (char& c : plain)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = ' ';
        else if (c == '"') c = '\'';
    }
    return "\"" + plain + "\"";
}
