/**
 * @file bdfloaterdelete.cpp
 * @brief Asks the person whether a program may delete from an object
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

#include "bdfloaterdelete.h"

#include "bdcommands.h"
#include "bddeletes.h"

#include "llagent.h"
#include "llbutton.h"
#include "llscrolllistctrl.h"
#include "lltextbox.h"
#include "llviewerobject.h"
#include "llviewerobjectlist.h"

BDFloaterDelete::BDFloaterDelete(const LLSD& key) : LLFloater(key)
{
    setAutoFocus(false); // a key that is meant for something else must not end up here
}

bool BDFloaterDelete::postBuild()
{
    const BDDeletes::Request* request = BDCommands::deleteRequest(getKey().asInteger());
    if (!request) return true;
    LLStringUtil::format_map_t args;
    args["COUNT"] = std::to_string(request->items.size());
    args["OBJECT"] = request->object_name;
    args["WHERE"] = "";
    if (LLViewerObject* object = gObjectList.findObject(request->prim))
    {
        LLStringUtil::format_map_t where;
        where["METERS"] = std::to_string(ll_round(static_cast<F32>((object->getPositionGlobal() - gAgent.getPositionGlobal()).magVec())));
        args["WHERE"] = " " + getString(object->isAttachment() ? "worn" : object->permYouOwner() ? "yours" : "not_yours", where);
    }
    const bool one = request->items.size() == 1;
    getChild<LLTextBox>("question")->setText(getString(one ? "question_one" : "question", args));
    getChild<LLButton>("delete_btn")->setLabel(getString(one ? "delete_one" : "delete", args));
    getChild<LLUICtrl>("delete_btn")->setEnabled(false);
    getChild<LLUICtrl>("delete_btn")->setCommitCallback([this](LLUICtrl*, const LLSD&) { answer(true); });
    getChild<LLUICtrl>("keep_btn")->setCommitCallback([this](LLUICtrl*, const LLSD&) { answer(false); });
    setDefaultBtn("keep_btn");

    LLScrollListCtrl* list = getChild<LLScrollListCtrl>("items");
    for (const BDDeletes::Item& item : request->items)
    {
        LLSD row;
        const std::string columns[] = { "name", "type", "backup" };
        const std::string values[] = { item.name, item.type, item.backup };
        for (int i = 0; i < 3; ++i)
        {
            row["columns"][i]["column"] = columns[i];
            row["columns"][i]["value"] = values[i];
        }
        list->addElement(row);
    }
    return true;
}

void BDFloaterDelete::draw()
{
    const S32 number = getKey().asInteger();
    const BDDeletes::Request* request = BDCommands::deleteRequest(number);
    if (!request || request->state != BDDeletes::State::Asked)
    {
        closeFloater();
        return;
    }
    if (!isMinimized()) BDCommands::deleteShown(number);
    getChild<LLUICtrl>("delete_btn")->setEnabled(BDCommands::deleteMayClick(number));
    LLFloater::draw();
}

void BDFloaterDelete::answer(bool yes)
{
    BDCommands::deleteAnswer(getKey().asInteger(), yes);
    closeFloater();
}

void BDFloaterDelete::onClose(bool app_quitting)
{
    BDCommands::deleteAnswer(getKey().asInteger(), false); // does nothing if it was answered
    LLFloater::onClose(app_quitting);
}
