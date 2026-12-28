/**
 * @file bddeletes.h
 * @brief What programs ask to delete from objects, and what the person answered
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

#ifndef BD_DELETES_H
#define BD_DELETES_H

#include "lluuid.h"

#include <deque>
#include <string>
#include <vector>

/// One box at a time. Nothing here deletes anything: it only knows whether that is allowed.
class BDDeletes
{
public:
    static constexpr size_t MOST_ITEMS = 50;
    static constexpr F64 OPEN_FOR = 300.0;      // then it closes as Keep
    static constexpr F64 TOO_SOON = 1.0;        // a click this soon was meant for something else

    enum class State { Asked, Deleting, Deleted, Kept, Late, Failed, Stopped };
    /// `stamp` is anything that differs once the item has changed.
    struct Item { LLUUID id; std::string name, type, backup, stamp; };
    struct Request
    {
        S32 number = 0;
        LLUUID root, prim;
        std::string object_name;
        std::vector<Item> items;
        F64 asked = 0, shown = 0;
        State state = State::Asked;
        std::string said;
        bool sent = false;                      // it was asked for, so it can still happen after it Failed
        bool isOpen() const { return state == State::Asked || state == State::Deleting; }
    };

    /// Asking the same again while its box is open gives the same number. Throws a BDError if another box is open.
    S32 ask(const LLUUID& root, const LLUUID& prim, const std::string& object_name, const std::vector<Item>& items, F64 now);
    /// The person can see the box since now.
    void shown(S32 number, F64 now);
    bool mayClick(S32 number, F64 now) const;
    /// False if it counted for nothing: too soon, or answered already.
    bool answer(S32 number, bool yes, F64 now);
    void tick(F64 now);
    void stop();
    /// Why nothing may be deleted after all, given what is inside now; or empty.
    std::string changed(S32 number, const std::vector<Item>& inside) const;
    void finish(S32 number, bool ok, const std::string& said, bool sent = false);

    const Request& get(S32 number) const;       // throws a BDError
    const Request* open() const;
    /// Throws a BDError while a box about this object is open.
    void refuseChange(const LLUUID& root) const;

private:
    Request* find(S32 number);
    std::deque<Request> mRequests;              // the newest few, so that an answer can still be asked for
    S32 mLast = 0;
};

#endif // BD_DELETES_H
