/**
 * @file bdquestions.h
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

#ifndef BD_QUESTIONS_H
#define BD_QUESTIONS_H

#include "stdtypes.h"

#include <deque>
#include <optional>
#include <string>

/// What the person is asked before a program does something that can't be undone. One box at a time. Nothing here does anything:
/// a yes counts once, for the program that asked, and not for long.
class BDQuestions
{
public:
    static constexpr F64 OPEN_FOR = 300.0;      // then it closes as no
    static constexpr F64 TOO_SOON = 1.0;        // a click this soon was meant for something else
    static constexpr F64 KEPT_FOR = 120.0;      // how long an answer waits for the program to come back for it

    enum class State { Asked, Yes, No, Late };
    struct Question
    {
        S32 number = 0;
        std::string program, command, text;
        F64 asked = 0, shown = 0, ended = 0;
        State state = State::Asked;
    };

    /// The same question again gives the same number, also when it was answered and nobody has heard the answer yet. If a program asks
    /// otherwise for the same command, that takes the old one's place. Throws a BDError if another box is open.
    S32 ask(const std::string& program, const std::string& command, const std::string& text, F64 now);
    /// Nothing while it is open. Otherwise the answer, and then it is forgotten.
    std::optional<State> take(S32 number, F64 now);
    const Question* find(S32 number) const;
    /// The person can see the box since now.
    void shown(S32 number, F64 now);
    bool mayClick(S32 number, F64 now) const;
    /// False if it counted for nothing: too soon, or answered already.
    bool answer(S32 number, bool yes, F64 now);
    void stop();

    /// Somebody else's words, in quotes, fit for one line of a question.
    static std::string quoted(const std::string& name);

private:
    void tick(F64 now);
    std::deque<Question> mQuestions;
    S32 mLast = 0;
};

#endif // BD_QUESTIONS_H
