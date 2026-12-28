#include "SourceControl/SourceControlInputBox.h"
namespace YSSCore::SourceControl {
	class SourceControlInputBoxPrivate {
		friend class SourceControlInputBox;
	protected:
		QString Label;
		QString Placeholder;
		QString Text;
		bool Visible = false;
		bool Enabled = true;
		QString AcceptActionID;
	};

	SourceControlInputBox::SourceControlInputBox() : d(new SourceControlInputBoxPrivate()) {
	}

	SourceControlInputBox::~SourceControlInputBox() {
		delete d;
		d = nullptr;
	}

	VICopyable_Impl(SourceControlInputBox);
	VIMoveable_Impl(SourceControlInputBox);

	QString SourceControlInputBox::getLabel() const {
		return d->Label;
	}

	void SourceControlInputBox::setLabel(const QString& label) {
		d->Label = label;
	}

	QString SourceControlInputBox::getPlaceholder() const {
		return d->Placeholder;
	}

	void SourceControlInputBox::setPlaceholder(const QString& placeholder) {
		d->Placeholder = placeholder;
	}

	QString SourceControlInputBox::getText() const {
		return d->Text;
	}

	void SourceControlInputBox::setText(const QString& text) {
		d->Text = text;
	}

	bool SourceControlInputBox::isVisible() const {
		return d->Visible;
	}

	void SourceControlInputBox::setVisible(bool visible) {
		d->Visible = visible;
	}

	bool SourceControlInputBox::isEnabled() const {
		return d->Enabled;
	}

	void SourceControlInputBox::setEnabled(bool enabled) {
		d->Enabled = enabled;
	}

	QString SourceControlInputBox::getAcceptActionID() const {
		return d->AcceptActionID;
	}

	void SourceControlInputBox::setAcceptActionID(const QString& actionID) {
		d->AcceptActionID = actionID;
	}
}
