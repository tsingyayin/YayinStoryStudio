#include "SourceControl/SourceControlDecoration.h"
namespace YSSCore::SourceControl {
	class SourceControlDecorationPrivate {
		friend class SourceControlDecoration;
	protected:
		QString Badge;
		QString ToolTip;
		QColor Color;
		QIcon Icon;
		bool Faded = false;
		bool StruckThrough = false;
	};

	SourceControlDecoration::SourceControlDecoration() : d(new SourceControlDecorationPrivate()) {
	}

	SourceControlDecoration::~SourceControlDecoration() {
		delete d;
		d = nullptr;
	}

	VICopyable_Impl(SourceControlDecoration);
	VIMoveable_Impl(SourceControlDecoration);

	QString SourceControlDecoration::getBadge() const {
		return d->Badge;
	}

	void SourceControlDecoration::setBadge(const QString& badge) {
		d->Badge = badge;
	}

	QString SourceControlDecoration::getToolTip() const {
		return d->ToolTip;
	}

	void SourceControlDecoration::setToolTip(const QString& toolTip) {
		d->ToolTip = toolTip;
	}

	QColor SourceControlDecoration::getColor() const {
		return d->Color;
	}

	void SourceControlDecoration::setColor(const QColor& color) {
		d->Color = color;
	}

	QIcon SourceControlDecoration::getIcon() const {
		return d->Icon;
	}

	void SourceControlDecoration::setIcon(const QIcon& icon) {
		d->Icon = icon;
	}

	bool SourceControlDecoration::isFaded() const {
		return d->Faded;
	}

	void SourceControlDecoration::setFaded(bool faded) {
		d->Faded = faded;
	}

	bool SourceControlDecoration::isStruckThrough() const {
		return d->StruckThrough;
	}

	void SourceControlDecoration::setStruckThrough(bool struckThrough) {
		d->StruckThrough = struckThrough;
	}

	bool SourceControlDecoration::isEmpty() const {
		return d->Badge.isEmpty() && d->ToolTip.isEmpty() && !d->Color.isValid()
			&& d->Icon.isNull() && !d->Faded && !d->StruckThrough;
	}
}
