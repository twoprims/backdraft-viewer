/**
 * @file llfloaterofferinvfolderbrowse.cpp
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

#include "llviewerprecompiledheaders.h"

#include "llfloaterofferinvfolderbrowse.h"

#include "llbutton.h"
#include "llfiltereditor.h"
#include "llfolderview.h"
#include "llinventorybridge.h"
#include "llinventorypanel.h"
#include "llnotificationsutil.h"
#include "llpanelinventoryoffer.h"

LLFloaterInventoryOfferFolderBrowse::LLFloaterInventoryOfferFolderBrowse()
    : LLFloater(LLSD())
{
    buildFromFile("floater_offer_invfolder_browse.xml");
}

LLFloaterInventoryOfferFolderBrowse::~LLFloaterInventoryOfferFolderBrowse()
{
}

bool LLFloaterInventoryOfferFolderBrowse::postBuild()
{
    m_pFilterEditor = getChild<LLFilterEditor>("inv_filter_editor");
    m_pFilterEditor->setCommitCallback([this](LLUICtrl*, const LLSD& sdValue) { onFilterEdit(sdValue.asString()); });

    // Folders only
    m_pInvPanel = getChild<LLInventoryPanel>("inv_panel");
    m_pInvPanel->setFilterTypes(0x1ULL << LLInventoryType::IT_CATEGORY);
    m_pInvPanel->setShowFolderState(LLInventoryFilter::SHOW_NON_EMPTY_FOLDERS);
    m_pInvPanel->getFilter().setFilterCategoryTypes(m_pInvPanel->getFilter().getFilterCategoryTypes() | (1ULL << LLFolderType::FT_INBOX));
    m_pInvPanel->getFilter().markDefault();

    m_pSavedFolderState = std::make_unique<LLSaveFolderState>();
    m_pSavedFolderState->setApply(false);

    getChild<LLButton>("btn_select")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onSelect(); });
    getChild<LLButton>("btn_cancel")->setCommitCallback([this](LLUICtrl*, const LLSD&) { closeFloater(); });
    getChild<LLButton>("btn_closeall")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onCloseAllFolders(); });

    return true;
}

void LLFloaterInventoryOfferFolderBrowse::onOpen(const LLSD& sdKey)
{
    const LLUUID idFolder = sdKey["folder_id"].asUUID();
    if (idFolder.notNull())
    {
        m_pInvPanel->setSelection(idFolder, TAKE_FOCUS_NO);
    }
}

void LLFloaterInventoryOfferFolderBrowse::onCloseAllFolders()
{
    m_pInvPanel->closeAllFolders();
}

void LLFloaterInventoryOfferFolderBrowse::onFilterEdit(const std::string& strFilter)
{
    LLFolderView* pRootFolder = m_pInvPanel->getRootFolder();
    if (!pRootFolder)
    {
        return;
    }

    if (!strFilter.empty())
    {
        // Remember which folders are open, unless a filter is already applied
        if (!m_pInvPanel->getFilter().isNotDefault())
        {
            m_pSavedFolderState->setApply(false);
            pRootFolder->applyFunctorRecursively(*m_pSavedFolderState);
        }
    }
    else
    {
        if (m_pInvPanel->getFilterSubString().empty())
        {
            // The old and new filter are both empty, nothing to do
            return;
        }

        m_pSavedFolderState->setApply(true);
        pRootFolder->applyFunctorRecursively(*m_pSavedFolderState);

        // Make sure the current selection is still visible
        LLOpenFoldersWithSelection f;
        pRootFolder->applyFunctorRecursively(f);
        pRootFolder->scrollToShowSelection();
    }
    m_pInvPanel->setFilterSubString(strFilter);
}

void LLFloaterInventoryOfferFolderBrowse::onSelect()
{
    const LLInvFVBridge* pBridge = nullptr;
    if (LLFolderView* pRootFolder = m_pInvPanel->getRootFolder())
    {
        const LLFolderView::selected_items_t& selItems = pRootFolder->getSelectedItems();
        if (!selItems.empty())
        {
            pBridge = dynamic_cast<const LLInvFVBridge*>(selItems.front()->getViewModelItem());
        }
    }

    // Nothing picked, or a folder that can't hold new items (the library, the trash)
    if ( (!pBridge) || (!LLAcceptInFolder::isUsable(pBridge->getUUID())) )
    {
        LLNotificationsUtil::add("GenericAlert", LLSD().with("MESSAGE", getString("UnusableFolder")));
        return;
    }

    if (mCommitSignal)
    {
        (*mCommitSignal)(this, LLSD().with("name", pBridge->getName()).with("uuid", pBridge->getUUID()));
    }
    closeFloater();
}
