/**
 * @file llfloaterofferinvfolderconfig.cpp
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

#include "llviewerprecompiledheaders.h"

#include "llfloaterofferinvfolderconfig.h"

#include "llbutton.h"
#include "llcombobox.h"
#include "llfloaterofferinvfolderbrowse.h"
#include "llinventorymodel.h"
#include "lllineeditor.h"
#include "llnotificationsutil.h"
#include "llscrolllistctrl.h"
#include "llviewercontrol.h"

LLFloaterInventoryOfferFolderConfig::LLFloaterInventoryOfferFolderConfig(const LLSD& sdKey)
    : LLFloater(sdKey)
{
}

LLFloaterInventoryOfferFolderConfig::~LLFloaterInventoryOfferFolderConfig()
{
    if (LLFloater* pBrowseFloater = m_BrowseFloaterHandle.get())
    {
        pBrowseFloater->closeFloater();
    }
}

bool LLFloaterInventoryOfferFolderConfig::postBuild()
{
    m_pFolderList = getChild<LLScrollListCtrl>("list_folders");
    m_pFolderList->setCommitCallback([this](LLUICtrl*, const LLSD&) { onSelectFolder(); });

    getChild<LLButton>("btn_folder_add")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onAddFolder(); });
    m_pFolderRemoveBtn = getChild<LLButton>("btn_folder_remove");
    m_pFolderRemoveBtn->setCommitCallback([this](LLUICtrl*, const LLSD&) { onRemoveFolder(); });
    m_pFolderSaveBtn = getChild<LLButton>("btn_folder_save");
    m_pFolderSaveBtn->setCommitCallback([this](LLUICtrl*, const LLSD&) { onSaveFolder(); });

    m_pEditFolderName = getChild<LLLineEditor>("input_folder_name");
    m_pEditFolderName->setKeystrokeCallback([this](LLLineEditor*, void*) { refreshControls(); }, nullptr);
    m_pEditFolderPath = getChild<LLLineEditor>("input_folder_path");
    m_pEditFolderBrowse = getChild<LLButton>("btn_folder_path_browse");
    m_pEditFolderBrowse->setCommitCallback([this](LLUICtrl*, const LLSD&) { onBrowseFolder(); });
    m_pEditFolderSubfolder = getChild<LLLineEditor>("input_folder_subfolder");
    m_pEditFolderSubfolder->setKeystrokeCallback([this](LLLineEditor*, void*) { refreshControls(); }, nullptr);

    m_pAutoAcceptList = getChild<LLComboBox>("list_autoaccept");
    m_pAutoAcceptList->setCommitCallback([this](LLUICtrl*, const LLSD&) { m_fFolderItemsDirty = true; });

    getChild<LLButton>("btn_save")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onOk(); });
    getChild<LLButton>("btn_cancel")->setCommitCallback([this](LLUICtrl*, const LLSD&) { onCancel(); });

    refreshControls();
    return true;
}

void LLFloaterInventoryOfferFolderConfig::closeFloater(bool app_quitting)
{
    if ( (!app_quitting) && ((m_fFolderItemsDirty) || (isDirty())) )
    {
        const LLHandle<LLFloater> hFloater = getHandle();
        LLNotificationsUtil::add("InventoryOfferFolderConfigSaveChanges", LLSD(), LLSD(),
            [hFloater](const LLSD& sdNotification, const LLSD& sdResponse)
            {
                auto pSelf = static_cast<LLFloaterInventoryOfferFolderConfig*>(hFloater.get());
                if (!pSelf)
                    return;

                switch (LLNotificationsUtil::getSelectedOption(sdNotification, sdResponse))
                {
                    case 0: // Save
                        if ( (!pSelf->isDirty()) || (pSelf->onSaveFolder()) )
                            pSelf->saveAndClose();
                        break;
                    case 1: // Don't save
                        pSelf->onCancel();
                        break;
                    default: // Cancel
                        break;
                }
            });
        return;
    }

    LLFloater::closeFloater(app_quitting);
}

void LLFloaterInventoryOfferFolderConfig::onOpen(const LLSD& sdKey)
{
    // Opening it a second time shouldn't throw away what's being edited
    if ( (m_fFolderItemsDirty) || (isDirty()) )
    {
        return;
    }

    m_sdFolderItems = gSavedPerAccountSettings.getLLSD("InventoryOfferAcceptInOptions");
    endEdit();
    refreshItems(LLUUID::null);
    refreshAutoAccept(LLUUID(gSavedPerAccountSettings.getString("InventoryOfferAutoAcceptFolder")));
    refreshControls();
}

bool LLFloaterInventoryOfferFolderConfig::isDirty() const
{
    return (m_fEditing) &&
           ( (m_idEditFolder != m_EditOriginal.getId()) ||
             (m_pEditFolderName->getText() != m_EditOriginal.getName()) ||
             (m_pEditFolderSubfolder->getText() != m_EditOriginal.getSubFolder()) );
}

void LLFloaterInventoryOfferFolderConfig::beginEdit(const LLAcceptInFolder& folderInfo)
{
    m_fEditing = true;
    m_EditOriginal = folderInfo;
    m_idEditFolder = folderInfo.getId();
    m_pEditFolderName->setText(folderInfo.getName());
    m_pEditFolderPath->setText(folderInfo.getPath());
    m_pEditFolderSubfolder->setText(folderInfo.getSubFolder());

    // The line editors can limit or clean up what they're given, which isn't a change made by the user
    m_EditOriginal = LLAcceptInFolder(m_idEditFolder, m_pEditFolderName->getText(), m_pEditFolderSubfolder->getText());
}

void LLFloaterInventoryOfferFolderConfig::endEdit()
{
    beginEdit(LLAcceptInFolder());
    m_fEditing = false;
}

void LLFloaterInventoryOfferFolderConfig::refreshItems(const LLUUID& idSelect)
{
    m_pFolderList->clearRows();
    for (const LLSD& sdFolder : llsd::inArray(m_sdFolderItems))
    {
        const LLAcceptInFolder folderInfo(sdFolder);

        LLSD sdRow;
        sdRow["id"] = folderInfo.getId();
        sdRow["columns"][0]["column"] = "name";
        sdRow["columns"][0]["value"] = folderInfo.getName();
        sdRow["columns"][1]["column"] = "path";
        sdRow["columns"][1]["value"] = folderInfo.getPath();
        sdRow["columns"][2]["column"] = "subfolder";
        sdRow["columns"][2]["value"] = folderInfo.getSubFolder();
        m_pFolderList->addElement(sdRow);
    }
    m_pFolderList->updateSort();

    if (idSelect.notNull())
    {
        m_pFolderList->selectByID(idSelect);
    }
}

void LLFloaterInventoryOfferFolderConfig::refreshAutoAccept(const LLUUID& idSelect)
{
    LLAcceptInFolder::fillComboBox(m_pAutoAcceptList, m_sdFolderItems, getString("AutoAcceptDefault"));
    if (!m_pAutoAcceptList->selectByValue(idSelect))
    {
        m_pAutoAcceptList->selectByValue(LLUUID::null);
    }
}

void LLFloaterInventoryOfferFolderConfig::refreshControls()
{
    m_pFolderRemoveBtn->setEnabled(m_pFolderList->getNumSelected() > 0);

    m_pEditFolderName->setEnabled(m_fEditing);
    m_pEditFolderPath->setEnabled(false);
    m_pEditFolderBrowse->setEnabled(m_fEditing);
    m_pEditFolderSubfolder->setEnabled(m_fEditing);

    m_pFolderSaveBtn->setEnabled(isDirty());
}

void LLFloaterInventoryOfferFolderConfig::confirmEntry(std::function<void()> fnContinue)
{
    if (!isDirty())
    {
        fnContinue();
        return;
    }

    const LLHandle<LLFloater> hFloater = getHandle();
    LLNotificationsUtil::add("InventoryOfferFolderConfigSaveChangesFolder", LLSD().with("NAME", m_pEditFolderName->getText()), LLSD(),
        [hFloater, fnContinue](const LLSD& sdNotification, const LLSD& sdResponse)
        {
            auto pSelf = static_cast<LLFloaterInventoryOfferFolderConfig*>(hFloater.get());
            if (!pSelf)
                return;

            switch (LLNotificationsUtil::getSelectedOption(sdNotification, sdResponse))
            {
                case 0: // Save
                    if (pSelf->onSaveFolder())
                        fnContinue();
                    break;
                case 1: // Don't save
                    fnContinue();
                    break;
                default: // Cancel
                    break;
            }
        });
}

void LLFloaterInventoryOfferFolderConfig::onAddFolder()
{
    confirmEntry([this]()
        {
            m_pFolderList->deselectAllItems(true);
            beginEdit(LLAcceptInFolder());
            refreshControls();
            m_pEditFolderName->setFocus(true);
        });
}

void LLFloaterInventoryOfferFolderConfig::onRemoveFolder()
{
    const LLUUID idFolder = m_pFolderList->getSelectedValue().asUUID();
    for (LLSD::Integer idxFolder = 0; idxFolder < (LLSD::Integer)m_sdFolderItems.size(); idxFolder++)
    {
        if (LLAcceptInFolder(m_sdFolderItems[idxFolder]).getId() == idFolder)
        {
            m_sdFolderItems.erase(idxFolder);
            m_fFolderItemsDirty = true;
            break;
        }
    }

    endEdit();
    refreshItems(LLUUID::null);
    refreshAutoAccept(m_pAutoAcceptList->getSelectedValue().asUUID());
    refreshControls();
}

void LLFloaterInventoryOfferFolderConfig::onSelectFolder()
{
    const LLUUID idFolder = m_pFolderList->getSelectedValue().asUUID();
    if ( (m_fEditing) && (idFolder.notNull()) && (idFolder == m_EditOriginal.getId()) )
    {
        // Clicking the entry that's already being edited
        return;
    }

    confirmEntry([this, idFolder]()
        {
            endEdit();
            for (const LLSD& sdFolder : llsd::inArray(m_sdFolderItems))
            {
                const LLAcceptInFolder folderInfo(sdFolder);
                if (folderInfo.getId() == idFolder)
                {
                    beginEdit(folderInfo);
                    m_pFolderList->selectByID(idFolder);
                    break;
                }
            }
            refreshControls();
        });
}

void LLFloaterInventoryOfferFolderConfig::onBrowseFolder()
{
    if (LLFloater* pBrowseFloater = m_BrowseFloaterHandle.get())
    {
        pBrowseFloater->setFocus(true);
        return;
    }

    LLFloater* pBrowseFloater = new LLFloaterInventoryOfferFolderBrowse();
    const LLHandle<LLFloater> hFloater = getHandle();
    pBrowseFloater->setCommitCallback([hFloater](LLUICtrl*, const LLSD& sdData)
        {
            if (auto pSelf = static_cast<LLFloaterInventoryOfferFolderConfig*>(hFloater.get()))
                pSelf->onBrowseFolderCb(sdData);
        });
    pBrowseFloater->openFloater(LLSD().with("folder_id", m_idEditFolder));
    m_BrowseFloaterHandle = pBrowseFloater->getHandle();
}

void LLFloaterInventoryOfferFolderConfig::onBrowseFolderCb(const LLSD& sdData)
{
    if (!m_fEditing)
    {
        return;
    }

    m_idEditFolder = sdData["uuid"].asUUID();
    if (m_pEditFolderName->getText().empty())
    {
        m_pEditFolderName->setText(sdData["name"].asString());
    }
    m_pEditFolderPath->setText(LLAcceptInFolder::getPath(m_idEditFolder));
    refreshControls();
}

bool LLFloaterInventoryOfferFolderConfig::onSaveFolder()
{
    if (!m_fEditing)
    {
        return true;
    }

    std::string strError;
    if (m_idEditFolder.isNull())
    {
        strError = "MissingFolder";
    }
    else if (LLAcceptInFolder::splitSubFolder(m_pEditFolderSubfolder->getText()).size() > LLAcceptInFolder::MAX_SUBFOLDER_DEPTH)
    {
        strError = "SubfolderTooDeep";
    }

    // Entries are looked up by folder, so each folder can only be listed once
    LLSD::Integer idxReplace = -1;
    for (LLSD::Integer idxFolder = 0; (strError.empty()) && (idxFolder < (LLSD::Integer)m_sdFolderItems.size()); idxFolder++)
    {
        const LLUUID idFolder = LLAcceptInFolder(m_sdFolderItems[idxFolder]).getId();
        if ( (m_EditOriginal.getId().notNull()) && (idFolder == m_EditOriginal.getId()) )
            idxReplace = idxFolder;
        else if (idFolder == m_idEditFolder)
            strError = "DuplicateFolder";
    }

    if (!strError.empty())
    {
        LLNotificationsUtil::add("GenericAlert", LLSD().with("MESSAGE", getString(strError)));
        return false;
    }

    std::string strName = m_pEditFolderName->getText();
    LLStringUtil::trim(strName);
    if (strName.empty())
    {
        if (const LLViewerInventoryCategory* pFolder = gInventory.getCategory(m_idEditFolder))
            strName = pFolder->getName();
    }

    const LLUUID idOldFolder = m_EditOriginal.getId();
    const LLAcceptInFolder folderInfo(m_idEditFolder, strName, m_pEditFolderSubfolder->getText());
    if (idxReplace >= 0)
        m_sdFolderItems[idxReplace] = folderInfo.toLLSD();
    else
        m_sdFolderItems.append(folderInfo.toLLSD());
    m_fFolderItemsDirty = true;

    // Automatically accepted items follow an entry that was pointed at another folder
    LLUUID idAutoAccept = m_pAutoAcceptList->getSelectedValue().asUUID();
    if ( (idOldFolder.notNull()) && (idAutoAccept == idOldFolder) )
    {
        idAutoAccept = m_idEditFolder;
    }

    beginEdit(folderInfo);
    refreshItems(m_idEditFolder);
    refreshAutoAccept(idAutoAccept);
    refreshControls();
    return true;
}

void LLFloaterInventoryOfferFolderConfig::saveAndClose()
{
    const LLUUID idAutoAccept = m_pAutoAcceptList->getSelectedValue().asUUID();
    gSavedPerAccountSettings.setString("InventoryOfferAutoAcceptFolder", (idAutoAccept.notNull()) ? idAutoAccept.asString() : std::string());
    gSavedPerAccountSettings.setLLSD("InventoryOfferAcceptInOptions", m_sdFolderItems);
    onCancel();
}

void LLFloaterInventoryOfferFolderConfig::onOk()
{
    confirmEntry([this]() { saveAndClose(); });
}

void LLFloaterInventoryOfferFolderConfig::onCancel()
{
    m_fFolderItemsDirty = false;
    endEdit();
    closeFloater();
}
