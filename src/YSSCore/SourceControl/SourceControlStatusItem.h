#ifndef YSSCore_SourceControl_SourceControlStatusItem_h
#define YSSCore_SourceControl_SourceControlStatusItem_h
#include "YSSCoreCompileMacro.h"
#include <QtCore/qstring.h>
#include <QtGui/qicon.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlStatusItemPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlStatusItem final {
	public:
		SourceControlStatusItem();
		SourceControlStatusItem(const QString& statusItemID, const QString& text, const QString& toolTip = QString(), const QIcon& icon = QIcon(), const QString& actionID = QString());
		VIMoveable(SourceControlStatusItem);
		VICopyable(SourceControlStatusItem);
		~SourceControlStatusItem();
	public:
		QString getStatusItemID() const;
		void setStatusItemID(const QString& statusItemID);
		QString getText() const;
		void setText(const QString& text);
		QString getToolTip() const;
		void setToolTip(const QString& toolTip);
		QIcon getIcon() const;
		void setIcon(const QIcon& icon);
		QString getActionID() const;
		void setActionID(const QString& actionID);
	private:
		SourceControlStatusItemPrivate* d;
	};
}
#endif // YSSCore_SourceControl_SourceControlStatusItem_h
