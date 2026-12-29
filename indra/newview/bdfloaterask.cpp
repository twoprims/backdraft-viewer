/**
 * @file bdfloaterask.cpp
 * @brief Asks the person before a program does something that can't be undone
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

#include "bdfloaterask.h"

#include "bdcommand.h"
#include "bdcommands.h"
#include "bdquestions.h"

#include "llcoros.h"
#include "lleventcoro.h"
#include "llfloaterreg.h"
#include "lltextbox.h"
#include "lltimer.h"

namespace
{
constexpr F64 ANSWER_WITHIN = 45.0; // a program's own time limit is often a minute

BDQuestions sQuestions;

F64 now() { return LLTimer::getTotalSeconds(); }
}

BDFloaterAsk::BDFloaterAsk(const LLSD& key) : LLFloater(key)
{
    setAutoFocus(false); // a key that is meant for something else must not end up here
}

bool BDFloaterAsk::postBuild()
{
    const BDQuestions::Question* question = sQuestions.find(getKey().asInteger());
    if (!question) return true;
    getChild<LLTextBox>("question")->setText(question->text);
    getChild<LLUICtrl>("yes_btn")->setEnabled(false);
    getChild<LLUICtrl>("yes_btn")->setCommitCallback([this](LLUICtrl*, const LLSD&) { answer(true); });
    getChild<LLUICtrl>("no_btn")->setCommitCallback([this](LLUICtrl*, const LLSD&) { answer(false); });
    setDefaultBtn("no_btn");
    return true;
}

void BDFloaterAsk::draw()
{
    const S32 number = getKey().asInteger();
    const BDQuestions::Question* question = sQuestions.find(number);
    if (!question || question->state != BDQuestions::State::Asked || now() - question->asked >= BDQuestions::OPEN_FOR)
    {
        closeFloater();
        return;
    }
    if (!isMinimized()) sQuestions.shown(number, now());
    getChild<LLUICtrl>("yes_btn")->setEnabled(sQuestions.mayClick(number, now()));
    LLFloater::draw();
}

void BDFloaterAsk::answer(bool yes)
{
    sQuestions.answer(getKey().asInteger(), yes, now());
    closeFloater();
}

void BDFloaterAsk::onClose(bool app_quitting)
{
    sQuestions.answer(getKey().asInteger(), false, now()); // does nothing if it was answered
    LLFloater::onClose(app_quitting);
}

std::optional<LLSD> BDCommands::askPerson(const BDContext& context, const std::string& command, const std::string& text)
{
    mustBeOn();
    const F64 start = now();
    const S32 number = sQuestions.ask(context.program, command, text, start);
    const BDQuestions::Question* question = sQuestions.find(number);
    if (question && question->state == BDQuestions::State::Asked) LLFloaterReg::showInstance("bd_ask", LLSD(number), false);
    LLSD no = LLSD().with("done", false);
    for (;;)
    {
        mustBeOn();
        if (const auto answer = sQuestions.take(number, now()))
        {
            if (*answer == BDQuestions::State::Yes) return std::nullopt;
            return no.with("said", *answer == BDQuestions::State::No ? "asked the person, who said no: nothing was changed" : "asked the person, but got no answer: nothing was changed");
        }
        if (now() - start >= ANSWER_WITHIN || (context.gone && *context.gone)) return no.with("waiting", true).with("said", "asked the person, who hasn't answered yet. Call it again in the same way to go on waiting");
        llcoro::suspendUntilTimeout(0.1f);
    }
}

void BDCommands::stopAsking() { sQuestions.stop(); }
