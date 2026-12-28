/**
 * @file bdfloaterprograms.cpp
 * @brief Shows what programs do in the viewer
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

#include "bdfloaterprograms.h"

#include "bdprograms.h"

#include "llbutton.h"
#include "llscrolllistctrl.h"
#include "lltextbox.h"

bool BDFloaterPrograms::postBuild()
{
    getChild<LLUICtrl>("pause_btn")->setCommitCallback([](LLUICtrl*, const LLSD&) { BDPrograms::instance().pause(!BDPrograms::instance().isPaused()); });
    getChild<LLUICtrl>("stop_btn")->setCommitCallback([](LLUICtrl*, const LLSD&) { BDPrograms::instance().setEnabled(false); });
    mConnection = BDPrograms::instance().onChange([this] { refreshLines(); });
    refreshLines();
    return true;
}

void BDFloaterPrograms::refreshLines()
{
    BDPrograms& programs = BDPrograms::instance();
    const bool on = programs.state() == BDPrograms::State::On;
    getChild<LLButton>("pause_btn")->setLabel(getString(programs.isPaused() ? "resume" : "pause"));
    getChild<LLUICtrl>("pause_btn")->setEnabled(on);
    getChild<LLUICtrl>("stop_btn")->setEnabled(on);
    getChild<LLTextBox>("state_text")->setText(getString(!on ? "off" : programs.isPaused() ? "paused" : programs.isWorking() ? "working" : "ready"));

    LLScrollListCtrl* list = getChild<LLScrollListCtrl>("lines");
    const auto& lines = programs.lines();
    const std::string last = lines.empty() ? "" : lines.back().time + lines.back().command + lines.back().text;
    if (mShown == lines.size() && last == mLast) return;
    mShown = lines.size();
    mLast = last;
    const bool at_end = list->getScrollPos() + list->getPageLines() >= list->getItemCount();
    const S32 pos = list->getScrollPos();
    list->deleteAllItems();
    for (const BDPrograms::Line& line : lines)
    {
        LLSD row;
        const std::string columns[] = { "time", "program", "command", "text" };
        const std::string values[] = { line.time, line.program, line.command, line.text };
        for (int i = 0; i < 4; ++i)
        {
            row["columns"][i]["column"] = columns[i];
            row["columns"][i]["value"] = values[i];
            if (!line.ok) row["columns"][i]["color"] = LLColor4::orange.getValue();
        }
        list->addElement(row);
    }
    list->setScrollPos(at_end ? list->getItemCount() : pos);
}
