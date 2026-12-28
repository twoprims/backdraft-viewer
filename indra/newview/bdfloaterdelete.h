/**
 * @file bdfloaterdelete.h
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

#ifndef BD_FLOATERDELETE_H
#define BD_FLOATERDELETE_H

#include "llfloater.h"

/// Its key is the request's number. Closing it, in whatever way, keeps the items.
class BDFloaterDelete : public LLFloater
{
public:
    explicit BDFloaterDelete(const LLSD& key);
    bool postBuild() override;
    void draw() override;
    void onClose(bool app_quitting) override;

private:
    void answer(bool yes);
};

#endif // BD_FLOATERDELETE_H
