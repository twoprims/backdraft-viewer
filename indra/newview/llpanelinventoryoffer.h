/**
 * @file llpanelinventoryoffer.h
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

#ifndef LL_LLPANELINVENTORYOFFER_H
#define LL_LLPANELINVENTORYOFFER_H

#include "llinventoryobserver.h"
#include "llpanel.h"
#include "llselectmgr.h"

#include <functional>
#include <list>

class LLButton;
class LLCheckBoxCtrl;
class LLComboBox;

// ============================================================================
// LLAcceptInFolder - one of the destination folders the user has set up
//

struct LLAcceptInFolder
{
    static constexpr size_t MAX_SUBFOLDER_DEPTH = 3;

    LLAcceptInFolder() {}
    explicit LLAcceptInFolder(const LLSD& sdData) : mData(sdData) {}
    LLAcceptInFolder(const LLUUID& idFolder, const std::string& strName, const std::string& strSubFolder)
        : mData(LLSD().with("uuid", idFolder).with("name", strName).with("subfolder", strSubFolder)) {}

    LLUUID      getId() const { return mData["uuid"].asUUID(); }
    std::string getName() const { return mData["name"].asString(); }
    std::string getPath() const { return getPath(getId()); }
    std::string getSubFolder() const { return mData["subfolder"].asString(); }
    const LLSD& toLLSD() const { return mData; }

    // Folder path for display
    static std::string getPath(const LLUUID& idFolder);
    // True if the folder exists, belongs to the user and isn't in the trash
    static bool isUsable(const LLUUID& idFolder);
    // Splits a subfolder path on slashes and drops the empty parts
    static std::list<std::string> splitSubFolder(const std::string& strSubFolder);
    // Fills the list with the default option, 'Received Items' and the given folders
    static void fillComboBox(LLComboBox* pList, const LLSD& sdFolders, const std::string& strDefault);

protected:
    LLSD mData;
};

// ============================================================================
// LLAcceptInSender - who the items come from, for the %sender subfolder
//

struct LLAcceptInSender
{
    LLAcceptInSender() {}
    LLAcceptInSender(const LLUUID& idSender, bool fGroup, const std::string& strFallback = std::string())
        : mId(idSender), mIsGroup(fGroup), mFallbackName(strFallback) {}
    // The owner of an in-world object
    explicit LLAcceptInSender(const LLSelectNode* pNode);

    LLUUID      mId;
    bool        mIsGroup = false;
    std::string mFallbackName; // Used if the name can't be looked up
};

// ============================================================================
// LLPanelInventoryOfferFolder - the 'Accept in' folder picker
//

class LLPanelInventoryOfferFolder : public LLPanel
{
    LOG_CLASS(LLPanelInventoryOfferFolder);
public:
    LLPanelInventoryOfferFolder();
    ~LLPanelInventoryOfferFolder() override;

    bool postBuild() override;

    static LLUUID getFolderFromObject(LLViewerObject* pObj, const std::string& strName = LLStringUtil::null, bool* pfFound = nullptr);

    bool   getAcceptIn() const;
    // The chosen folder, or null for the default
    LLUUID getSelectedFolder() const;
    void   setObjectId(const LLUUID& idObject);
    // Applies the choices that depend on what's being offered
    void   setOfferPayload(const LLSD& sdPayload);

protected:
    void onBrowseFolder();
    void onBrowseFolderCb(const LLSD& sdData);
    void onSelectedFolderChanged();
    void onUpdateSelection();
    void refreshControls();
    void refreshFolders();
    void selectFolder(const LLSD& sdFolder);
    void clearObjectFolder();
    void showObjectFolder(const LLUUID& idObjectFolder);
    void stopObjectLookup();

    LLCheckBoxCtrl* m_pAcceptInCheck = nullptr;
    LLComboBox*     m_pAcceptInList = nullptr;
    LLButton*       m_pBrowseBtn = nullptr;

    bool            m_fRememberCheck = true;  // Off if this offer overrides the user's setting
    LLUUID          m_idObject;
    bool            m_fShowObjectFolder = false;
    LLUUID          m_idObjectFolder;
    LLObjectSelectionHandle m_ObjectSelectionHandle;

    boost::signals2::scoped_connection m_SelectionUpdateConnection;
    boost::signals2::scoped_connection m_FoldersChangedConnection;

    LLHandle<LLFloater> m_BrowseFloaterHandle;
};

// ============================================================================
// LLAcceptInFolderOfferBase - finds or creates the destination folder
//

// Derived classes delete themselves in onDestinationCreated, which is always called exactly once after
// createDestinationFolder (possibly before it returns). The folder is null only if even the base folder is gone.
class LLAcceptInFolderOfferBase
{
public:
    typedef std::function<void(const LLUUID& idDestFolder)> folder_created_cb_t;

protected:
    LLAcceptInFolderOfferBase(const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const std::string& strNewFolder = std::string())
        : m_idBaseFolder(idBaseFolder), m_Sender(sender), m_strNewFolder(strNewFolder) {}
    virtual ~LLAcceptInFolderOfferBase() {}

    void         createDestinationFolder();
    virtual void onDestinationCreated(const LLUUID& idFolder) = 0;

private:
    void onSenderName(std::string strSender);
    void onFolderReady(const LLUUID& idFolder);
    static std::string replaceTokens(std::string strPath, const std::string& strSender);

protected:
    const LLUUID m_idBaseFolder;
private:
    const LLAcceptInSender m_Sender;
    std::string m_strSubFolder;
    std::list<std::string> m_DestPath;
    std::string m_strNewFolder;
};

// ============================================================================
// LLAcceptInFolderTaskOffer - moves something offered by an object to the chosen folder
//

// NOTE: a large folder can span several BulkUpdateInventory messages, but the folder itself is always in the first one
class LLAcceptInFolderTaskOffer : public LLAcceptInFolderOfferBase, public LLInventoryObserver
{
    LOG_CLASS(LLAcceptInFolderTaskOffer);
public:
    // The callback gets the folder everything was moved to
    LLAcceptInFolderTaskOffer(const std::string& strDescription, const LLUUID& idTransaction, const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const folder_created_cb_t& cb = nullptr);

    void changed(U32 mask) override;
protected:
    void done();
    void onDestinationCreated(const LLUUID& idFolder) override;

    uuid_vec_t  m_Objects;
    LLUUID      m_idTransaction;
    std::string m_strDescription;
    folder_created_cb_t m_MovedCallback;
};

// ============================================================================
// LLAcceptInFolderAgentOffer - moves something offered by a resident to the chosen folder
//

class LLAcceptInFolderAgentOffer : public LLAcceptInFolderOfferBase, public LLInventoryFetchItemsObserver
{
    LOG_CLASS(LLAcceptInFolderAgentOffer);
public:
    // The callback gets the folder everything was moved to
    LLAcceptInFolderAgentOffer(const LLUUID& idInvObject, const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const folder_created_cb_t& cb = nullptr);

    // Moves the item once it's in the user's inventory
    void start();
    void changed(U32 mask) override;
    void done() override;
protected:
    void onDestinationCreated(const LLUUID& idFolder) override;

    LLUUID m_idInvObject;
    folder_created_cb_t m_MovedCallback;
};

// ============================================================================
// LLCreateAcceptInFolder - creates the destination folder and hands it to the callback
//

class LLCreateAcceptInFolder : public LLAcceptInFolderOfferBase
{
public:
    // If given, strNewFolder is always created as a new folder inside the destination
    static void create(const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const folder_created_cb_t& cb, const std::string& strNewFolder = std::string());

protected:
    LLCreateAcceptInFolder(const LLUUID& idBaseFolder, const LLAcceptInSender& sender, const folder_created_cb_t& cb, const std::string& strNewFolder);
    void onDestinationCreated(const LLUUID& idFolder) override;

    folder_created_cb_t m_FolderCreatedCallback;
};

#endif // LL_LLPANELINVENTORYOFFER_H
