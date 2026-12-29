/**
 * @file bdnews.h
 * @brief Tells programs what happens around the avatar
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

#ifndef BD_NEWS_H
#define BD_NEWS_H

#include "bdcommands.h"

#include "llcallingcard.h"

#include <set>

/// Friends who come and go, and new regions, for as long as it lives. Chat, prompts and notices are told elsewhere.
class BDNews : public LLFriendObserver
{
public:
    explicit BDNews(BDCommands::AddEvent add);
    ~BDNews() override;
    void changed(U32 mask) override;

private:
    static std::set<LLUUID> online();

    BDCommands::AddEvent mAdd;
    std::set<LLUUID> mOnline;
    boost::signals2::scoped_connection mRegion;
};

#endif // BD_NEWS_H
