/**
 * @file llfloaterofferinvfolderconfig.h
 * @brief Window for setting up the 'Accept in' folders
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

#ifndef LL_LLFLOATEROFFERINVFOLDERCONFIG_H
#define LL_LLFLOATEROFFERINVFOLDERCONFIG_H

#include "llfloater.h"
#include "llpanelinventoryoffer.h"

class LLButton;
class LLComboBox;
class LLLineEditor;
class LLScrollListCtrl;

class LLFloaterInventoryOfferFolderConfig : public LLFloater
{
    LOG_CLASS(LLFloaterInventoryOfferFolderConfig);
public:
    LLFloaterInventoryOfferFolderConfig(const LLSD& sdKey);
    ~LLFloaterInventoryOfferFolderConfig() override;

    void closeFloater(bool app_quitting = false) override;
    bool isDirty() const override;
    void onOpen(const LLSD& sdKey) override;
    bool postBuild() override;

protected:
    void onAddFolder();
    void onRemoveFolder();
    void onSelectFolder();
    void onBrowseFolder();
    void onBrowseFolderCb(const LLSD& sdData);
    bool onSaveFolder();
    void onOk();
    void onCancel();

    // Asks whether to save the entry being edited, then calls the function unless the user cancels (or saving fails)
    void confirmEntry(std::function<void()> fnContinue);
    void saveAndClose();

    void beginEdit(const LLAcceptInFolder& folderInfo);
    void endEdit();
    void refreshControls();
    void refreshItems(const LLUUID& idSelect);
    void refreshAutoAccept(const LLUUID& idSelect);

    bool m_fFolderItemsDirty = false;
    LLSD m_sdFolderItems;

    LLScrollListCtrl* m_pFolderList = nullptr;
    LLButton*         m_pFolderRemoveBtn = nullptr;
    LLButton*         m_pFolderSaveBtn = nullptr;
    LLComboBox*       m_pAutoAcceptList = nullptr;

    // The entry being edited, as it was when editing started (the folder id is null for a new entry)
    bool             m_fEditing = false;
    LLAcceptInFolder m_EditOriginal;
    LLUUID           m_idEditFolder;
    LLLineEditor*    m_pEditFolderName = nullptr;
    LLLineEditor*    m_pEditFolderPath = nullptr;
    LLButton*        m_pEditFolderBrowse = nullptr;
    LLLineEditor*    m_pEditFolderSubfolder = nullptr;

    LLHandle<LLFloater> m_BrowseFloaterHandle;
};

#endif // LL_LLFLOATEROFFERINVFOLDERCONFIG_H
