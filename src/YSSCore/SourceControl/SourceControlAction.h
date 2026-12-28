#ifndef YSSCore_SourceControl_SourceControlAction_h
#define YSSCore_SourceControl_SourceControlAction_h
#include "YSSCoreCompileMacro.h"
#include <QtCore/qstring.h>
#include <QtGui/qicon.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlActionPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlAction final {
	public:
		SourceControlAction();
		SourceControlAction(const QString& actionID, const QString& label, const QIcon& icon = QIcon(), bool enabled = true);
		VIMoveable(SourceControlAction);
		VICopyable(SourceControlAction);
		~SourceControlAction();
	public:
		QString getActionID() const;
		void setActionID(const QString& actionID);
		QString getLabel() const;
		void setLabel(const QString& label);
		QString getToolTip() const;
		void setToolTip(const QString& toolTip);
		QIcon getIcon() const;
		void setIcon(const QIcon& icon);
		bool isEnabled() const;
		void setEnabled(bool enabled);
	private:
		SourceControlActionPrivate* d;
	};
}
#endif // YSSCore_SourceControl_SourceControlAction_h
