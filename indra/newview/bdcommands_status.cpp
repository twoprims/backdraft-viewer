/**
 * @file bdcommands_status.cpp
 * @brief Programs: who is logged in, and what has happened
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

#include "llagent.h"
#include "llagentui.h"
#include "lleventcoro.h"
#include "llslurl.h"
#include "llstatusbar.h"
#include "llversioninfo.h"
#include "llviewerparcelmgr.h"
#include "llviewerregion.h"
#include "llvoavatarself.h"
#include "rlvactions.h"

namespace
{
LLSD status(const BDEvents& events)
{
    LLSD a;
    std::string name;
    LLAgentUI::buildFullname(name);
    a["avatar"] = name;
    a["name"] = name;
    a["online"] = true;
    a["id"] = gAgent.getID();
    a["last_event"] = events.last();
    a["rlv"] = RlvActions::isRlvEnabled();
    a["sitting"] = isAgentAvatarValid() && gAgentAvatarp->isSitting();
    if (gStatusBar) a["balance"] = gStatusBar->getBalance();
    if (RlvActions::canShowLocation())
    {
        if (LLViewerRegion* region = gAgent.getRegion()) a["region"] = region->getName();
        a["parcel"] = LLViewerParcelMgr::getInstance()->getAgentParcelName();
        const LLVector3 at = gAgent.getPositionAgent();
        a["position"] = LLSD().with("x", ll_round(at.mV[VX], 0.1f)).with("y", ll_round(at.mV[VY], 0.1f)).with("z", ll_round(at.mV[VZ], 0.1f));
        LLSLURL slurl;
        LLAgentUI::buildSLURL(slurl);
        a["slurl"] = slurl.getSLURLString();
    }
    a["backdraft"] = LLSD().with("version", LLVersionInfo::instance().getShortVersion()).with("build", std::to_string(LLVersionInfo::instance().getBuild())).with("platform", LLVersionInfo::instance().getBuildPlatform());
    return a;
}
}

std::vector<BDCommand> BDCommands::status(std::shared_ptr<BDEvents> events)
{
    BDCommand c;
    c.name = "status";
    c.permission = BDPermission::Read;
    c.description = "Who is logged in, where they are, their L$ balance, whether RLV is on, and last_event (the newest event number, for `events`).";
    c.run = [events](const LLSD&, const BDContext&) { return ::status(*events); };
    return { c, BDEvents::command([events](const LLSD& args, const BDContext& context) { return events->read(args, context, [](F32 s) { llcoro::suspendUntilTimeout(s); }); }) };
}
