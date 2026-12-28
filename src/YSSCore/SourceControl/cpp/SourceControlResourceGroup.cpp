#include "SourceControl/SourceControlResourceGroup.h"
namespace YSSCore::SourceControl {
	class SourceControlResourceGroupPrivate {
		friend class SourceControlResourceGroup;
	protected:
		QString GroupID;
		QString Label;
		QString ToolTip;
		QList<SourceControlResourceState> ResourceStates;
		QList<SourceControlAction> Actions;
	};

	SourceControlResourceGroup::SourceControlResourceGroup() : d(new SourceControlResourceGroupPrivate()) {
	}

	SourceControlResourceGroup::SourceControlResourceGroup(const QString& groupID, const QString& label) :
		d(new SourceControlResourceGroupPrivate()) {
		d->GroupID = groupID;
		d->Label = label;
	}

	SourceControlResourceGroup::~SourceControlResourceGroup() {
		delete d;
		d = nullptr;
	}

	VICopyable_Impl(SourceControlResourceGroup);
	VIMoveable_Impl(SourceControlResourceGroup);

	QString SourceControlResourceGroup::getGroupID() const {
		return d->GroupID;
	}

	void SourceControlResourceGroup::setGroupID(const QString& groupID) {
		d->GroupID = groupID;
	}

	QString SourceControlResourceGroup::getLabel() const {
		return d->Label;
	}

	void SourceControlResourceGroup::setLabel(const QString& label) {
		d->Label = label;
	}

	QString SourceControlResourceGroup::getToolTip() const {
		return d->ToolTip;
	}

	void SourceControlResourceGroup::setToolTip(const QString& toolTip) {
		d->ToolTip = toolTip;
	}

	QList<SourceControlResourceState> SourceControlResourceGroup::getResourceStates() const {
		return d->ResourceStates;
	}

	void SourceControlResourceGroup::setResourceStates(const QList<SourceControlResourceState>& resourceStates) {
		d->ResourceStates = resourceStates;
	}

	void SourceControlResourceGroup::addResourceState(const SourceControlResourceState& resourceState) {
		d->ResourceStates.append(resourceState);
	}

	QList<SourceControlAction> SourceControlResourceGroup::getActions() const {
		return d->Actions;
	}

	void SourceControlResourceGroup::setActions(const QList<SourceControlAction>& actions) {
		d->Actions = actions;
	}
}
