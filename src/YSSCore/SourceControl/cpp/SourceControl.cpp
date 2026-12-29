#include "SourceControl/SourceControl.h"
#include "SourceControl/SourceControlContentReply.h"
#include "SourceControl/SourceControlHistoryReply.h"
#include "SourceControl/SourceControlProvider.h"
namespace YSSCore::SourceControl {
	class SourceControlPrivate {
		friend class SourceControl;
		friend class SourceControlManager;
		friend class SourceControlProvider;
	protected:
		SourceControlProvider* Provider = nullptr;
		QString SourceControlID;
		YSSCore::General::YSSURI RootUri;
		QString DisplayName;
		SourceControl::Capabilities Capabilities = SourceControl::Capability::Unknown;
		QList<SourceControlResourceGroup> ResourceGroups;
		QList<SourceControlAction> Actions;
		QList<SourceControlStatusItem> StatusItems;
		QString CurrentBranch;
		qint32 AheadCount = 0;
		qint32 BehindCount = 0;
		qint32 ModifiedFileCount = 0;
		SourceControlInputBox InputBox;
	};

	SourceControl::SourceControl(SourceControlProvider* provider, const QString& id, const YSSCore::General::YSSURI& rootUri, QObject* parent) :
		QObject(parent), d(new SourceControlPrivate()) {
		d->Provider = provider;
		d->SourceControlID = id;
		d->RootUri = rootUri;
		d->DisplayName = rootUri.getFileName();
	}

	SourceControl::~SourceControl() {
		delete d;
		d = nullptr;
	}

	SourceControlProvider* SourceControl::getProvider() const {
		return d->Provider;
	}

	QString SourceControl::getSourceControlID() const {
		return d->SourceControlID;
	}

	YSSCore::General::YSSURI SourceControl::getRootUri() const {
		return d->RootUri;
	}

	QString SourceControl::getDisplayName() const {
		return d->DisplayName;
	}

	void SourceControl::setDisplayName(const QString& displayName) {
		if (d->DisplayName == displayName) {
			return;
		}
		d->DisplayName = displayName;
		emit displayNameChanged(displayName);
	}

	SourceControl::Capabilities SourceControl::getCapabilities() const {
		return d->Capabilities;
	}

	void SourceControl::setCapabilities(Capabilities capabilities) {
		if (d->Capabilities == capabilities) {
			return;
		}
		d->Capabilities = capabilities;
		emit capabilitiesChanged(capabilities);
	}

	QList<SourceControlResourceGroup> SourceControl::getResourceGroups() const {
		return d->ResourceGroups;
	}

	SourceControlResourceGroup SourceControl::getResourceGroup(const QString& groupID) const {
		for (const SourceControlResourceGroup& group : d->ResourceGroups) {
			if (group.getGroupID() == groupID) {
				return group;
			}
		}
		return SourceControlResourceGroup();
	}

	bool SourceControl::hasResourceGroup(const QString& groupID) const {
		for (const SourceControlResourceGroup& group : d->ResourceGroups) {
			if (group.getGroupID() == groupID) {
				return true;
			}
		}
		return false;
	}

	void SourceControl::setResourceGroups(const QList<SourceControlResourceGroup>& resourceGroups) {
		d->ResourceGroups = resourceGroups;
		emit resourceGroupsChanged();
	}

	QList<SourceControlAction> SourceControl::getActions() const {
		return d->Actions;
	}

	void SourceControl::setActions(const QList<SourceControlAction>& actions) {
		d->Actions = actions;
		emit actionsChanged();
	}

	QList<SourceControlStatusItem> SourceControl::getStatusItems() const {
		return d->StatusItems;
	}

	void SourceControl::setStatusItems(const QList<SourceControlStatusItem>& statusItems) {
		d->StatusItems = statusItems;
		emit statusItemsChanged();
	}

	QString SourceControl::getCurrentBranch() const {
		return d->CurrentBranch;
	}

	void SourceControl::setCurrentBranch(const QString& currentBranch) {
		if (d->CurrentBranch == currentBranch) {
			return;
		}
		d->CurrentBranch = currentBranch;
		emit repositoryStatusChanged();
	}

	qint32 SourceControl::getAheadCount() const {
		return d->AheadCount;
	}

	void SourceControl::setAheadCount(qint32 aheadCount) {
		if (aheadCount < 0) {
			aheadCount = 0;
		}
		if (d->AheadCount == aheadCount) {
			return;
		}
		d->AheadCount = aheadCount;
		emit repositoryStatusChanged();
	}

	qint32 SourceControl::getBehindCount() const {
		return d->BehindCount;
	}

	void SourceControl::setBehindCount(qint32 behindCount) {
		if (behindCount < 0) {
			behindCount = 0;
		}
		if (d->BehindCount == behindCount) {
			return;
		}
		d->BehindCount = behindCount;
		emit repositoryStatusChanged();
	}

	qint32 SourceControl::getModifiedFileCount() const {
		return d->ModifiedFileCount;
	}

	void SourceControl::setModifiedFileCount(qint32 modifiedFileCount) {
		if (modifiedFileCount < 0) {
			modifiedFileCount = 0;
		}
		if (d->ModifiedFileCount == modifiedFileCount) {
			return;
		}
		d->ModifiedFileCount = modifiedFileCount;
		emit repositoryStatusChanged();
	}

	void SourceControl::setRepositoryStatus(const QString& currentBranch, qint32 aheadCount, qint32 behindCount, qint32 modifiedFileCount) {
		if (aheadCount < 0) {
			aheadCount = 0;
		}
		if (behindCount < 0) {
			behindCount = 0;
		}
		if (modifiedFileCount < 0) {
			modifiedFileCount = 0;
		}
		if (d->CurrentBranch == currentBranch && d->AheadCount == aheadCount
			&& d->BehindCount == behindCount && d->ModifiedFileCount == modifiedFileCount) {
			return;
		}
		d->CurrentBranch = currentBranch;
		d->AheadCount = aheadCount;
		d->BehindCount = behindCount;
		d->ModifiedFileCount = modifiedFileCount;
		emit repositoryStatusChanged();
	}

	SourceControlInputBox SourceControl::getInputBox() const {
		return d->InputBox;
	}

	void SourceControl::setInputBox(const SourceControlInputBox& inputBox) {
		d->InputBox = inputBox;
		emit inputBoxChanged();
	}

	void SourceControl::setInputBoxText(const QString& text) {
		if (d->InputBox.getText() == text) {
			return;
		}
		d->InputBox.setText(text);
		emit inputBoxChanged();
	}

	bool SourceControl::executeAction(const QString& actionID, const QList<SourceControlResourceState>& resources) {
		if (d->Provider == nullptr) {
			return false;
		}
		return d->Provider->executeAction(this, actionID, resources);
	}

	SourceControlContentReply* SourceControl::requestOriginalContent(const YSSCore::General::YSSURI& uri, const QString& revisionID) {
		if (d->Provider == nullptr) {
			return nullptr;
		}
		return d->Provider->requestOriginalContent(this, uri, revisionID);
	}

	SourceControlHistoryReply* SourceControl::requestHistory(const YSSCore::General::YSSURI& uri, const QString& fromRevisionID, quint32 maxCount) {
		if (d->Provider == nullptr) {
			return nullptr;
		}
		return d->Provider->requestHistory(this, uri, fromRevisionID, maxCount);
	}
}
