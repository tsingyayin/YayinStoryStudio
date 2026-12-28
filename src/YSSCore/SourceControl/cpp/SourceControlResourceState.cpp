#include "SourceControl/SourceControlResourceState.h"
namespace YSSCore::SourceControl {
	class SourceControlResourceStatePrivate {
		friend class SourceControlResourceState;
	protected:
		YSSCore::General::YSSURI Uri;
		YSSCore::General::YSSURI OriginalUri;
		SourceControlResourceState::ChangeType ChangeType = SourceControlResourceState::ChangeType::Unknown;
		bool Conflicted = false;
		SourceControlDecoration Decoration;
		QList<SourceControlAction> Actions;
		QString DefaultActionID;
	};

	SourceControlResourceState::SourceControlResourceState() : d(new SourceControlResourceStatePrivate()) {
	}

	SourceControlResourceState::SourceControlResourceState(const YSSCore::General::YSSURI& uri, ChangeType changeType) :
		d(new SourceControlResourceStatePrivate()) {
		d->Uri = uri;
		d->ChangeType = changeType;
	}

	SourceControlResourceState::~SourceControlResourceState() {
		delete d;
		d = nullptr;
	}

	VICopyable_Impl(SourceControlResourceState);
	VIMoveable_Impl(SourceControlResourceState);

	YSSCore::General::YSSURI SourceControlResourceState::getUri() const {
		return d->Uri;
	}

	void SourceControlResourceState::setUri(const YSSCore::General::YSSURI& uri) {
		d->Uri = uri;
	}

	YSSCore::General::YSSURI SourceControlResourceState::getOriginalUri() const {
		return d->OriginalUri;
	}

	void SourceControlResourceState::setOriginalUri(const YSSCore::General::YSSURI& originalUri) {
		d->OriginalUri = originalUri;
	}

	bool SourceControlResourceState::hasOriginalUri() const {
		return d->OriginalUri.isValid();
	}

	SourceControlResourceState::ChangeType SourceControlResourceState::getChangeType() const {
		return d->ChangeType;
	}

	void SourceControlResourceState::setChangeType(ChangeType changeType) {
		d->ChangeType = changeType;
	}

	bool SourceControlResourceState::isConflicted() const {
		return d->Conflicted;
	}

	void SourceControlResourceState::setConflicted(bool conflicted) {
		d->Conflicted = conflicted;
	}

	SourceControlDecoration SourceControlResourceState::getDecoration() const {
		return d->Decoration;
	}

	void SourceControlResourceState::setDecoration(const SourceControlDecoration& decoration) {
		d->Decoration = decoration;
	}

	QList<SourceControlAction> SourceControlResourceState::getActions() const {
		return d->Actions;
	}

	void SourceControlResourceState::setActions(const QList<SourceControlAction>& actions) {
		d->Actions = actions;
	}

	QString SourceControlResourceState::getDefaultActionID() const {
		return d->DefaultActionID;
	}

	void SourceControlResourceState::setDefaultActionID(const QString& actionID) {
		d->DefaultActionID = actionID;
	}
}
