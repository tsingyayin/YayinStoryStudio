#ifndef YSSCore_Editor_SourceControlResourceGroup_h
#define YSSCore_Editor_SourceControlResourceGroup_h
#include "YSSCoreCompileMacro.h"
#include "Editor/SourceControlAction.h"
#include "Editor/SourceControlResourceState.h"
#include <QtCore/qlist.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::Editor {
	class SourceControlResourceGroupPrivate;
}
// Main
namespace YSSCore::Editor {
	class YSSCoreAPI SourceControlResourceGroup final {
	public:
		SourceControlResourceGroup();
		SourceControlResourceGroup(const QString& groupID, const QString& label);
		VIMoveable(SourceControlResourceGroup);
		VICopyable(SourceControlResourceGroup);
		~SourceControlResourceGroup();
	public:
		QString getGroupID() const;
		void setGroupID(const QString& groupID);
		QString getLabel() const;
		void setLabel(const QString& label);
		QString getToolTip() const;
		void setToolTip(const QString& toolTip);
		QList<SourceControlResourceState> getResourceStates() const;
		void setResourceStates(const QList<SourceControlResourceState>& resourceStates);
		void addResourceState(const SourceControlResourceState& resourceState);
		QList<SourceControlAction> getActions() const;
		void setActions(const QList<SourceControlAction>& actions);
	private:
		SourceControlResourceGroupPrivate* d;
	};
}
#endif // YSSCore_Editor_SourceControlResourceGroup_h
