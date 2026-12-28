#include "SourceControl/SourceControlAction.h"
namespace YSSCore::SourceControl {
	class SourceControlActionPrivate {
		friend class SourceControlAction;
	protected:
		QString ActionID;
		QString Label;
		QString ToolTip;
		QIcon Icon;
		bool Enabled = true;
	};

	SourceControlAction::SourceControlAction() : d(new SourceControlActionPrivate()) {
	}

	SourceControlAction::SourceControlAction(const QString& actionID, const QString& label, const QIcon& icon, bool enabled) :
		d(new SourceControlActionPrivate()) {
		d->ActionID = actionID;
		d->Label = label;
		d->Icon = icon;
		d->Enabled = enabled;
	}

	SourceControlAction::~SourceControlAction() {
		delete d;
		d = nullptr;
	}

	VICopyable_Impl(SourceControlAction);
	VIMoveable_Impl(SourceControlAction);

	QString SourceControlAction::getActionID() const {
		return d->ActionID;
	}

	void SourceControlAction::setActionID(const QString& actionID) {
		d->ActionID = actionID;
	}

	QString SourceControlAction::getLabel() const {
		return d->Label;
	}

	void SourceControlAction::setLabel(const QString& label) {
		d->Label = label;
	}

	QString SourceControlAction::getToolTip() const {
		return d->ToolTip;
	}

	void SourceControlAction::setToolTip(const QString& toolTip) {
		d->ToolTip = toolTip;
	}

	QIcon SourceControlAction::getIcon() const {
		return d->Icon;
	}

	void SourceControlAction::setIcon(const QIcon& icon) {
		d->Icon = icon;
	}

	bool SourceControlAction::isEnabled() const {
		return d->Enabled;
	}

	void SourceControlAction::setEnabled(bool enabled) {
		d->Enabled = enabled;
	}
}
