/**
 * @file llfloaterofferinvfolderbrowse.h
 * @brief Window for picking an inventory folder
 *
 * Copyright (c) 2017, Kitty Barnett
 *
 * The source code in this file is provided to you under the terms of the
 * GNU Lesser General Public License, version 2.1, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE. Terms of the LGPL can be found in doc/LGPL-licence.txt
 * in this distribution, or online at http://www.gnu.org/licenses/lgpl-2.1.txt
 *
 * By copying, modifying or distributing this software, you acknowledge that
 * you have read and understood your obligations described above, and agree to
 * abide by those obligations.
 *
 * Ported from Catznip (Inventory-OfferToast) and modified for Backdraft, 2026.
 */

#ifndef LL_LLFLOATEROFFERINVFOLDERBROWSE_H
#define LL_LLFLOATEROFFERINVFOLDERBROWSE_H

#include "llfloater.h"

#include <memory>

class LLFilterEditor;
class LLInventoryPanel;
class LLSaveFolderState;

// Commits with { "name": folder name, "uuid": folder id } when a folder is picked
class LLFloaterInventoryOfferFolderBrowse : public LLFloater
{
    LOG_CLASS(LLFloaterInventoryOfferFolderBrowse);
public:
    LLFloaterInventoryOfferFolderBrowse();
    ~LLFloaterInventoryOfferFolderBrowse() override;

    void onOpen(const LLSD& sdKey) override;
    bool postBuild() override;

protected:
    void onCloseAllFolders();
    void onFilterEdit(const std::string& strFilter);
    void onSelect();

    LLFilterEditor*   m_pFilterEditor = nullptr;
    LLInventoryPanel* m_pInvPanel = nullptr;
    std::unique_ptr<LLSaveFolderState> m_pSavedFolderState;
};

#endif // LL_LLFLOATEROFFERINVFOLDERBROWSE_H
