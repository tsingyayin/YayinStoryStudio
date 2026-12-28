#include "SourceControl/SourceControlStatusItem.h"
namespace YSSCore::SourceControl {
	class SourceControlStatusItemPrivate {
		friend class SourceControlStatusItem;
	protected:
		QString StatusItemID;
		QString Text;
		QString ToolTip;
		QIcon Icon;
		QString ActionID;
	};

	SourceControlStatusItem::SourceControlStatusItem() : d(new SourceControlStatusItemPrivate()) {
	}

	SourceControlStatusItem::SourceControlStatusItem(const QString& statusItemID, const QString& text, const QString& toolTip, const QIcon& icon, const QString& actionID) :
		d(new SourceControlStatusItemPrivate()) {
		d->StatusItemID = statusItemID;
		d->Text = text;
		d->ToolTip = toolTip;
		d->Icon = icon;
		d->ActionID = actionID;
	}

	SourceControlStatusItem::~SourceControlStatusItem() {
		delete d;
		d = nullptr;
	}

	VICopyable_Impl(SourceControlStatusItem);
	VIMoveable_Impl(SourceControlStatusItem);

	QString SourceControlStatusItem::getStatusItemID() const {
		return d->StatusItemID;
	}

	void SourceControlStatusItem::setStatusItemID(const QString& statusItemID) {
		d->StatusItemID = statusItemID;
	}

	QString SourceControlStatusItem::getText() const {
		return d->Text;
	}

	void SourceControlStatusItem::setText(const QString& text) {
		d->Text = text;
	}

	QString SourceControlStatusItem::getToolTip() const {
		return d->ToolTip;
	}

	void SourceControlStatusItem::setToolTip(const QString& toolTip) {
		d->ToolTip = toolTip;
	}

	QIcon SourceControlStatusItem::getIcon() const {
		return d->Icon;
	}

	void SourceControlStatusItem::setIcon(const QIcon& icon) {
		d->Icon = icon;
	}

	QString SourceControlStatusItem::getActionID() const {
		return d->ActionID;
	}

	void SourceControlStatusItem::setActionID(const QString& actionID) {
		d->ActionID = actionID;
	}
}
