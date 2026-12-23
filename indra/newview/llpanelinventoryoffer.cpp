/**
 * @file llpanelinventoryoffer.cpp
 * @brief Choosing the folder that accepted, bought or copied items go into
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

#include "llpanelinventoryoffer.h"

#include "llagent.h"
#include "llappviewer.h"
#include "llavatarnamecache.h"
#include "llbutton.h"
#include "llcachename.h"
#include "llcheckboxctrl.h"
#include "llcombobox.h"
#include "llfloaterofferinvfolderbrowse.h"
#include "llfloaterreg.h"
#include "llinventorymodel.h"
#include "lltrans.h"
#include "llviewercontrol.h"
#include "llviewerfoldertype.h"
#include "llviewerobjectlist.h"
#include "llviewerregion.h"
#include "rlvactions.h"
#include "rlvcommon.h"

#include <boost/algorithm/string.hpp>

#include <ctime>
#include <map>

static LLPanelInjector<LLPanelInventoryOfferFolder> t_panel_offer_invfolder("panel_offer_invfolder");

static const std::string UNKNOWN_FOLDER = "unknown";

// ============================================================================
// LLAcceptInFolder
//

std::string LLAcceptInFolder::getPath(const LLUUID& idFolder)
{
    std::string strPath;
    LLUUID idCurrent = idFolder;
    while (const LLViewerInventoryCategory* pFolder = gInventory.getCategory(idCurrent))
    {
        // Leave out the inventory's root folder
        if ( (idCurrent == gInventory.getRootFolderID()) && (!strPath.empty()) )
            break;
        strPath = (strPath.empty()) ? pFolder->getName() : pFolder->getName() + "/" + strPath;
        idCurrent = pFolder->getParentUUID();
    }
    return strPath;
}

bool LLAcceptInFolder::isUsable(const LLUUID& idFolder)
{
    return (idFolder.notNull()) && (gInventory.getCategory(idFolder)) &&
           (gInventory.isObjectDescendentOf(idFolder, gInventory.getRootFolderID())) &&
           (!gInventory.isObjectDescendentOf(idFolder, gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH)));
}

std::list<std::string> LLAcceptInFolder::splitSubFolder(const std::string& strSubFolder)
{
    std::list<std::string> path;
    boost::split(path, strSubFolder, boost::is_any_of("/"));
    for (std::string& strFolder : path)
    {
        LLInventoryObject::correctInventoryName(strFolder);
    }
    path.remove_if([](const std::string& strFolder) { return strFolder.empty(); });
    return path;
}

void LLAcceptInFolder::fillComboBox(LLComboBox* pList, const LLSD& sdFolders, const std::string& strDefault)
{
    pList->clearRows();

    bool fHasFolders = false;
    for (const LLSD& sdFolder : llsd::inArray(sdFolders))
    {
        const LLAcceptInFolder folderInfo(sdFolder);
        if (isUsable(folderInfo.getId()))
        {
            pList->add(folderInfo.getName(), folderInfo.getId());
            fHasFolders = true;
        }
    }
    if (fHasFolders)
    {
        pList->sortByName();
        pList->addSeparator(ADD_TOP);
    }

    const LLUUID idReceivedItems = gInventory.findCategoryUUIDForType(LLFolderType::FT_INBOX);
    if (idReceivedItems.notNull())
    {
        pList->add(LLViewerFolderType::lookupNewCategoryName(LLFolderType::FT_INBOX), idReceivedItems, ADD_TOP);
    }

    pList->add(strDefault, LLUUID::null, ADD_TOP);
}

// ============================================================================
// LLAcceptInSender
//

LLAcceptInSender::LLAcceptInSender(const LLSelectNode* pNode)
{
    if ( (pNode) && (pNode->mValid) )
    {
        mIsGroup = pNode->mPermissions->isGroupOwned();
        mId = (mIsGroup) ? pNode->mPermissions->getGroup() : pNode->mPermissions->getOwner();
    }
}

// ============================================================================
// LLPanelInventoryOfferFolder
//

LLPanelInventoryOfferFolder::LLPanelInventoryOfferFolder()
    : LLPanel()
{
    setXMLFilename("panel_offer_invfolder.xml");
}

LLPanelInventoryOfferFolder::~LLPanelInventoryOfferFolder()
{
    if (LLFloater* pBrowseFloater = m_BrowseFloaterHandle.get())
    {
        pBrowseFloater->closeFloater();
    }
    m_ObjectSelectionHandle = nullptr;
}

bool LLPanelInventoryOfferFolder::postBuild()
{
    m_pAcceptInCheck = getChild<LLCheckBoxCtrl>("chk_acceptin");
    m_pAcceptInCheck->set(gSavedPerAccountSettings.getBOOL("InventoryOfferAcceptIn"));
    m_pAcceptInCheck->setCommitCallback([this](LLUICtrl*, const LLSD&)
        {
            if (m_fRememberCheck)
                gSavedPerAccountSettings.setBOOL("InventoryOfferAcceptIn", m_pAcceptInCheck->get());
            refreshControls();
        });

    m_pAcceptInList = getChild<LLComboBox>("list_folders");
    m_pAcceptInList->setCommitCallback([this](LLUICtrl*, const LLSD&) { onSelectedFolderChanged(); });

    m_pBrowseBtn = getChild<LLButton>("btn_folder_browse");
    m_pBrowseBtn->setCommitCallback([this](LLUICtrl*, const LLSD&) { onBrowseFolder(); });
    getChild<LLButton>("btn_folder_configure")->setCommitCallback([](LLUICtrl*, const LLSD&) { LLFloaterReg::showInstance("offer_invfolder_configure"); });

    // Pick up changes to the folders while we're open
    if (LLControlVariable* pControl = gSavedPerAccountSettings.getControl("InventoryOfferAcceptInOptions"))
    {
        m_FoldersChangedConnection = pControl->getSignal()->connect([this](LLControlVariable*, const LLSD&, const LLSD&) { refreshFolders(); });
    }

    refreshFolders();
    selectFolder(LLUUID(gSavedPerAccountSettings.getString("InventoryOfferAcceptInFolder")));
    refreshControls();
    return true;
}

void LLPanelInventoryOfferFolder::setOfferPayload(const LLSD& sdPayload)
{
    if (sdPayload.has("accept_in"))
    {
        m_fRememberCheck = false;
        m_pAcceptInCheck->set(sdPayload["accept_in"].asBoolean());
    }

    if (sdPayload["from_object_id"].asUUID().notNull())
    {
        m_idObject = sdPayload["from_object_id"].asUUID();
        showObjectFolder(sdPayload["from_object_folder_id"].asUUID());
    }

    refreshControls();
}

void LLPanelInventoryOfferFolder::refreshControls()
{
    const bool fAcceptIn = m_pAcceptInCheck->get();
    m_pAcceptInList->setEnabled(fAcceptIn);
    m_pBrowseBtn->setEnabled(fAcceptIn);
}

void LLPanelInventoryOfferFolder::refreshFolders()
{
    const LLSD sdSelValue = m_pAcceptInList->getSelectedValue();

    LLAcceptInFolder::fillComboBox(m_pAcceptInList, gSavedPerAccountSettings.getLLSD("InventoryOfferAcceptInOptions"), getString("default_text"));

    // Add the folder the offering object came from, if there is one
    if (m_fShowObjectFolder)
    {
        std::string strFolder; LLSD sdFolder;
        if (m_idObjectFolder.isNull())
        {
            strFolder = getString("originating_unknown_text");
            sdFolder = UNKNOWN_FOLDER;
        }
        else if (LLAcceptInFolder::isUsable(m_idObjectFolder))
        {
            strFolder = gInventory.getCategory(m_idObjectFolder)->getName();
            sdFolder = m_idObjectFolder;
        }

        if (sdFolder.isDefined())
        {
            m_pAcceptInList->add("[" + getString("originating_text") + ": " + strFolder + "]", sdFolder, ADD_TOP);
        }
    }

    selectFolder(sdSelValue);
}

void LLPanelInventoryOfferFolder::selectFolder(const LLSD& sdFolder)
{
    if ( (sdFolder.isUndefined()) || (!m_pAcceptInList->selectByValue(sdFolder)) )
    {
        m_pAcceptInList->selectByValue(LLUUID::null);
    }
}

bool LLPanelInventoryOfferFolder::getAcceptIn() const
{
    return m_pAcceptInCheck->get();
}

LLUUID LLPanelInventoryOfferFolder::getSelectedFolder() const
{
    const LLSD sdFolder = m_pAcceptInList->getValue();
    const LLUUID idFolder = ( (getAcceptIn()) && (sdFolder.isUUID()) ) ? sdFolder.asUUID() : LLUUID::null;
    return (LLAcceptInFolder::isUsable(idFolder)) ? idFolder : LLUUID::null;
}

void LLPanelInventoryOfferFolder::onBrowseFolder()
{
    if (LLFloater* pBrowseFloater = m_BrowseFloaterHandle.get())
    {
        pBrowseFloater->setFocus(true);
        return;
    }

    LLFloater* pBrowseFloater = new LLFloaterInventoryOfferFolderBrowse();
    const LLHandle<LLPanel> hPanel = getHandle();
    pBrowseFloater->setCommitCallback([hPanel](LLUICtrl*, const LLSD& sdData)
        {
            if (auto pSelf = static_cast<LLPanelInventoryOfferFolder*>(hPanel.get()))
                pSelf->onBrowseFolderCb(sdData);
        });
    pBrowseFloater->openFloater(LLSD().with("folder_id", getSelectedFolder()));
    m_BrowseFloaterHandle = pBrowseFloater->getHandle();
}

void LLPanelInventoryOfferFolder::onBrowseFolderCb(const LLSD& sdData)
{
    const LLUUID idFolder = sdData["uuid"].asUUID();
    if (!m_pAcceptInList->selectByValue(idFolder))
    {
        // Remember the folder for next time (this also refreshes our list)
        LLSD sdFolders = gSavedPerAccountSettings.getLLSD("InventoryOfferAcceptInOptions");
        sdFolders.append(LLAcceptInFolder(idFolder, sdData["name"].asString(), LLStringUtil::null).toLLSD());
        gSavedPerAccountSettings.setLLSD("InventoryOfferAcceptInOptions", sdFolders);
        selectFolder(idFolder);
    }
    onSelectedFolderChanged();
}

// static
LLUUID LLPanelInventoryOfferFolder::getFolderFromObject(LLViewerObject* pObj, const std::string& strName, bool* pfFound)
{
    if (pfFound)
        *pfFound = false;

    if ( (pObj) && (pObj->permYouOwner()) )
    {
        if (pObj->isAttachment())
        {
            const LLViewerInventoryItem* pItem = gInventory.getItem(pObj->getAttachmentItemID());
            if ( (pItem) && ((strName.empty()) || (pItem->getName() == strName)) )
            {
                if (pfFound)
                    *pfFound = true;
                return pItem->getParentUUID();
            }
        }
        else if (pObj->isSelected())
        {
            LLObjectSelectionHandle hSel = LLSelectMgr::instance().getSelection();
            const LLSelectNode* pSelNode = hSel->findNode(pObj);
            if ( (pSelNode) && (pSelNode->mValid) && ((strName.empty()) || (pSelNode->mName == strName)) )
            {
                if (pfFound)
                    *pfFound = true;
                return pSelNode->mFolderID;
            }
        }
    }
    return LLUUID::null;
}

void LLPanelInventoryOfferFolder::setObjectId(const LLUUID& idObject)
{
    LLViewerObject* pObj = gObjectList.findObject(idObject);
    if (pObj)
        pObj = pObj->getRootEdit();

    bool fFound = false;
    const LLUUID idObjectFolder = getFolderFromObject(pObj, LLStringUtil::null, &fFound);
    const LLUUID idNewObject = (pObj) ? pObj->getID() : idObject;
    if ( (m_idObject == idNewObject) && (m_idObjectFolder == idObjectFolder) )
    {
        return;
    }

    clearObjectFolder();
    m_idObject = idNewObject;
    if ( (fFound) && (idObjectFolder.notNull()) )
    {
        showObjectFolder(idObjectFolder);
    }
}

void LLPanelInventoryOfferFolder::clearObjectFolder()
{
    stopObjectLookup();
    if (m_fShowObjectFolder)
    {
        m_idObjectFolder.setNull();
        m_fShowObjectFolder = false;
        refreshFolders();
        selectFolder(LLUUID(gSavedPerAccountSettings.getString("InventoryOfferAcceptInFolder")));
    }
}

void LLPanelInventoryOfferFolder::showObjectFolder(const LLUUID& idObjectFolder)
{
    m_fShowObjectFolder = gSavedPerAccountSettings.getBOOL("InventoryOfferAcceptInObjectFolder");
    if (m_fShowObjectFolder)
    {
        m_idObjectFolder = idObjectFolder;
        refreshFolders();

        // Don't preselect a folder we don't know or can't use
        if (LLAcceptInFolder::isUsable(m_idObjectFolder))
        {
            selectFolder(m_idObjectFolder);
        }
    }
}

void LLPanelInventoryOfferFolder::onSelectedFolderChanged()
{
    const LLSD sdSelValue = m_pAcceptInList->getSelectedValue();
    if (sdSelValue.asString() != UNKNOWN_FOLDER)
    {
        stopObjectLookup();

        // Remember the choice, unless it's specific to this object
        const LLUUID idFolder = sdSelValue.asUUID();
        if ( (!m_fShowObjectFolder) || (idFolder != m_idObjectFolder) )
        {
            gSavedPerAccountSettings.setString("InventoryOfferAcceptInFolder", (idFolder.notNull()) ? idFolder.asString() : std::string());
        }
    }
    else if (m_ObjectSelectionHandle.isNull())
    {
        // Selecting the object is the only way to find out which folder it came from
        LLViewerObject* pObj = gObjectList.findObject(m_idObject);
        if ( (pObj) && (RlvActions::canEdit(pObj)) )
        {
            m_SelectionUpdateConnection = LLSelectMgr::instance().mUpdateSignal.connect([this]() { onUpdateSelection(); });
            LLSelectMgr::instance().deselectAll();
            m_ObjectSelectionHandle = LLSelectMgr::instance().selectObjectAndFamily(pObj, false, true);
            if (LLSelectNode* pSelNode = (m_ObjectSelectionHandle.notNull()) ? m_ObjectSelectionHandle->getFirstRootNode() : nullptr)
            {
                pSelNode->setTransient(true);
            }
        }
    }
}

void LLPanelInventoryOfferFolder::stopObjectLookup()
{
    m_SelectionUpdateConnection.disconnect();
    m_ObjectSelectionHandle = nullptr;
}

void LLPanelInventoryOfferFolder::onUpdateSelection()
{
    LLSelectNode* pSelNode = (m_ObjectSelectionHandle.notNull()) ? m_ObjectSelectionHandle->getFirstRootNode() : nullptr;
    if ( (!pSelNode) || (!pSelNode->mValid) || (!pSelNode->getObject()) || (pSelNode->getObject()->getID() != m_idObject) )
    {
        return;
    }

    const LLUUID idFolder = pSelNode->mFolderID;
    stopObjectLookup();
    if (idFolder.notNull())
        showObjectFolder(idFolder);
    else
        clearObjectFolder();
}

// ============================================================================
// LLAcceptInFolderOfferBase
//

namespace
{
    typedef std::function<void(const LLUUID&)> folder_ready_cb_t;

    struct PendingFolder
    {
        F64 mStarted = 0.0;
        std::vector<folder_ready_cb_t> mCallbacks;
    };

    // Folders we've asked for but don't have yet, so that several items arriving together share one new subfolder
    std::map<std::pair<LLUUID, std::string>, PendingFolder> sPendingFolders;
    const F64 PENDING_FOLDER_TIMEOUT = 60.0;

    void find_or_create_folder(const LLUUID& idParent, const std::string& strName, const folder_ready_cb_t& cb)
    {
        LLInventoryModel::cat_array_t* pFolders = nullptr;
        LLInventoryModel::item_array_t* pItems = nullptr;
        gInventory.getDirectDescendentsOf(idParent, pFolders, pItems);
        if (pFolders)
        {
            for (const auto& pFolder : *pFolders)
            {
                if (pFolder->getName() == strName)
                {
                    cb(LLUUID(pFolder->getUUID()));
                    return;
                }
            }
        }

        const auto key = std::make_pair(idParent, strName);
        PendingFolder& pending = sPendingFolders[key];
        pending.mCallbacks.push_back(cb);

        const F64 now = LLTimer::getTotalSeconds();
        if ( (pending.mCallbacks.size() > 1) && (now - pending.mStarted < PENDING_FOLDER_TIMEOUT) )
        {
            return;
        }
        pending.mStarted = now;

        gInventory.createNewCategory(idParent, LLFolderType::FT_NONE, strName,
            [key](const LLUUID& idFolder)
            {
                auto itPending = sPendingFolders.find(key);
                if (itPending == sPendingFolders.end())
                    return;

                const std::vector<folder_ready_cb_t> callbacks = std::move(itPending->second.mCallbacks);
                sPendingFolders.erase(itPending);
                for (const folder_ready_cb_t& callback : callbacks)
                    callback(idFolder);
            });
    }

    // Whether RLVa is hiding this resident's name (same rule as the inventory offer popups)
    bool is_name_hidden(const LLUUID& idAgent)
    {
        return (RlvActions::isRlvEnabled()) && (!RlvActions::canShowName(RlvActions::SNC_DEFAULT, idAgent)) && (RlvUtil::isNearbyAgent(idAgent));
    }
}

void LLAcceptInFolderOfferBase::createDestinationFolder()
{
    // NOTE: we can be deleted by the time any of the calls below return

    for (const LLSD& sdFolder : llsd::inArray(gSavedPerAccountSettings.getLLSD("InventoryOfferAcceptInOptions")))
    {
        const LLAcceptInFolder folderInfo(sdFolder);
        if (folderInfo.getId() == m_idBaseFolder)
        {
            m_strSubFolder = folderInfo.getSubFolder();
            break;
        }
    }

    // Things from your own objects don't have a sender
    if ( (!boost::icontains(m_strSubFolder, "%sender")) || (m_Sender.mId == gAgentID) )
    {
        onSenderName(LLStringUtil::null);
    }
    else if (m_Sender.mId.isNull())
    {
        onSenderName(m_Sender.mFallbackName);
    }
    else if (m_Sender.mIsGroup)
    {
        gCacheName->getGroup(m_Sender.mId, [this](const LLUUID&, const std::string& strName, bool) { onSenderName(strName); });
    }
    else
    {
        LLAvatarNameCache::get(m_Sender.mId, [this](const LLUUID& idAgent, const LLAvatarName& avName)
            {
                // Use the account name, since display names can change
                std::string strName = (avName.isValidName()) ? avName.getUserName() : LLCacheName::cleanFullName(m_Sender.mFallbackName);
                if ( (!strName.empty()) && (is_name_hidden(idAgent)) )
                    strName = RlvStrings::getAnonym(strName);
                onSenderName(strName);
            });
    }
}

// static
std::string LLAcceptInFolderOfferBase::replaceTokens(std::string strPath, const std::string& strSender)
{
    const time_t timeNow = time(nullptr);
    const struct tm timeParts = *std::localtime(&timeNow);

    // Longer tokens have to go before the shorter ones they start with
    boost::ireplace_all(strPath, "%yyyy", llformat("%d", 1900 + timeParts.tm_year));
    boost::ireplace_all(strPath, "%yy", llformat("%02d", timeParts.tm_year % 100));
    if (LLStringOps::sMonthList.empty())
        LLStringOps::setupMonthNames(LLTrans::getString("dateTimeMonthNames"));
    if (LLStringOps::sMonthList.size() == 12)
        boost::ireplace_all(strPath, "%mmm", LLStringOps::sMonthList[timeParts.tm_mon]);
    boost::ireplace_all(strPath, "%mm", llformat("%02d", timeParts.tm_mon + 1));
    boost::ireplace_all(strPath, "%date", llformat("%04d-%02d-%02d", 1900 + timeParts.tm_year, timeParts.tm_mon + 1, timeParts.tm_mday));
    boost::ireplace_all(strPath, "%dd", llformat("%02d", timeParts.tm_mday));

    // Names go last so that nothing inside them is taken for a token, and can't add folders of their own
    std::string strRegion = (gAgent.getRegion()) ? gAgent.getRegion()->getName() : LLStringUtil::null;
    LLStringUtil::replaceChar(strRegion, '/', '-');
    boost::ireplace_all(strPath, "%region", strRegion);
    std::string strName = strSender;
    LLStringUtil::replaceChar(strName, '/', '-');
    boost::ireplace_all(strPath, "%sender", strName);
    return strPath;
}

void LLAcceptInFolderOfferBase::onSenderName(std::string strSender)
{
    m_DestPath = LLAcceptInFolder::splitSubFolder(replaceTokens(m_strSubFolder, strSender));
    if (m_DestPath.size() > LLAcceptInFolder::MAX_SUBFOLDER_DEPTH)
    {
        m_DestPath.resize(LLAcceptInFolder::MAX_SUBFOLDER_DEPTH);
    }
    onFolderReady(m_idBaseFolder);
}

void LLAcceptInFolderOfferBase::onFolderReady(const LLUUID& idFolder)
{
    if (!gInventory.getCategory(idFolder))
    {
        // Something went wrong, so fall back to the folder the user picked
        LL_WARNS("Inventory") << "Unable to create the destination folder" << LL_ENDL;
        onDestinationCreated( (gInventory.getCategory(m_idBaseFolder)) ? m_idBaseFolder : LLUUID::null );
        return;
    }

    if (!m_DestPath.empty())
    {
        const std::string strFolder = m_DestPath.front();
        m_DestPath.pop_front();
        find_or_create_folder(idFolder, strFolder, [this](const LLUUID& idNewFolder) { onFolderReady(idNewFolder); });
        return;
    }

    if (!m_strNewFolder.empty())
    {
        const std::string strFolder = m_strNewFolder;
        m_strNewFolder.clear();
        gInventory.createNewCategory(idFolder, LLFolderType::FT_NONE, strFolder, [this](const LLUUID& idNewFolder) { onDestinationCreated(idNewFolder); });
        return;
    }

    onDestinationCreated(idFolder);
}

// ============================================================================
// LLAcceptInFolderTaskOffer
//

static void move_to_folder(const LLUUID& idObject, const LLUUID& idFolder)
{
    if (idFolder.isNull())
    {
        return;
    }

    if (LLViewerInventoryItem* pItem = gInventory.getItem(idObject))
    {
        gInventory.changeItemParent(pItem, idFolder, false);
    }
    else if (LLViewerInventoryCategory* pFolder = gInventory.getCategory(idObject))
    {
        if (pFolder->getParentUUID() != idFolder)
            gInventory.changeCategoryParent(pFolder, idFolder, false);
    }
}

LLAcceptInFolderTaskOffer::LLAcceptInFolderTaskOffer(const std::string& strDescription, const LLUUID& idTransaction, const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const folder_created_cb_t& cb)
    : LLAcceptInFolderOfferBase(idBaseFolder, sender)
    , LLInventoryObserver()
    , m_idTransaction(idTransaction)
    , m_strDescription(strDescription)
    , m_MovedCallback(cb)
{
}

void LLAcceptInFolderTaskOffer::changed(U32 mask)
{
    const auto& idsAdded = gInventory.getAddedIDs();
    if ( (mask & LLInventoryObserver::ADD) && (m_idTransaction.notNull()) && (m_idTransaction == gInventory.getTransactionId()) )
    {
        // BulkUpdateInventory: only move the outermost folder or item, whatever is inside comes along
        uuid_vec_t idsElsewhere;
        for (const LLUUID& idObject : idsAdded)
        {
            const LLInventoryObject* pObject = gInventory.getObject(idObject);
            if (!pObject)
                continue;
            if (pObject->getParentUUID() == m_idBaseFolder)
                m_Objects.push_back(idObject);
            else if (idsAdded.find(pObject->getParentUUID()) == idsAdded.end())
                idsElsewhere.push_back(idObject);
        }
        // It should be in the folder we asked for, but find it if the region put it somewhere else
        if (m_Objects.empty())
            m_Objects = idsElsewhere;
    }
    else if (mask & (LLInventoryObserver::ADD | LLInventoryObserver::UPDATE_CREATE))
    {
        // UpdateCreateInventoryItem doesn't have the transaction, so match by folder and name
        for (const LLUUID& idObject : idsAdded)
        {
            const LLViewerInventoryItem* pItem = gInventory.getItem(idObject);
            if ( (pItem) && (pItem->getParentUUID() == m_idBaseFolder) && (boost::starts_with(m_strDescription, "'" + pItem->getName() + "'")) )
            {
                m_Objects.push_back(idObject);
                break;
            }
        }
    }

    if (!m_Objects.empty())
    {
        done();
    }
}

void LLAcceptInFolderTaskOffer::done()
{
    gInventory.removeObserver(this);

    // Inventory can't be changed while it's notifying its observers
    LLAppViewer::instance()->addOnIdleCallback([this]() { createDestinationFolder(); });
}

void LLAcceptInFolderTaskOffer::onDestinationCreated(const LLUUID& idFolder)
{
    for (const LLUUID& idObject : m_Objects)
    {
        move_to_folder(idObject, idFolder);
    }
    if (m_MovedCallback)
    {
        m_MovedCallback(idFolder);
    }
    delete this;
}

// ============================================================================
// LLAcceptInFolderAgentOffer
//

LLAcceptInFolderAgentOffer::LLAcceptInFolderAgentOffer(const LLUUID& idInvObject, const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const folder_created_cb_t& cb)
    : LLAcceptInFolderOfferBase(idBaseFolder, sender)
    , LLInventoryFetchItemsObserver(idInvObject)
    , m_idInvObject(idInvObject)
    , m_MovedCallback(cb)
{
}

void LLAcceptInFolderAgentOffer::start()
{
    startFetch();
    if (isFinished())
        done();
    else
        gInventory.addObserver(this);
}

void LLAcceptInFolderAgentOffer::changed(U32 mask)
{
    // The base class only looks for items
    if (gInventory.getCategory(m_idInvObject))
        done();
    else
        LLInventoryFetchItemsObserver::changed(mask);
}

void LLAcceptInFolderAgentOffer::done()
{
    gInventory.removeObserver(this);

    // Inventory can't be changed while it's notifying its observers
    LLAppViewer::instance()->addOnIdleCallback([this]() { createDestinationFolder(); });
}

void LLAcceptInFolderAgentOffer::onDestinationCreated(const LLUUID& idFolder)
{
    // Leave it alone if it was thrown away in the meantime
    if (!gInventory.isObjectDescendentOf(m_idInvObject, gInventory.findCategoryUUIDForType(LLFolderType::FT_TRASH)))
    {
        move_to_folder(m_idInvObject, idFolder);
        if (m_MovedCallback)
        {
            m_MovedCallback(idFolder);
        }
    }
    delete this;
}

// ============================================================================
// LLCreateAcceptInFolder
//

LLCreateAcceptInFolder::LLCreateAcceptInFolder(const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const folder_created_cb_t& cb, const std::string& strNewFolder)
    : LLAcceptInFolderOfferBase(idBaseFolder, sender, strNewFolder)
    , m_FolderCreatedCallback(cb)
{
}

// static
void LLCreateAcceptInFolder::create(const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const folder_created_cb_t& cb, const std::string& strNewFolder)
{
    (new LLCreateAcceptInFolder(idBaseFolder, sender, cb, strNewFolder))->createDestinationFolder();
}

void LLCreateAcceptInFolder::onDestinationCreated(const LLUUID& idFolder)
{
    m_FolderCreatedCallback(idFolder);
    delete this;
}
