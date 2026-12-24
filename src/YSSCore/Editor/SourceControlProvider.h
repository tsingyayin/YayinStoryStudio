#ifndef YSSCore_Editor_SourceControlProvider_h
#define YSSCore_Editor_SourceControlProvider_h
#include "YSSCoreCompileMacro.h"
#include "Editor/SourceControlResourceState.h"
#include <General/PluginModule.h>
#include <General/YSSURI.h>
#include <QtCore/qlist.h>
#include <QtCore/qstring.h>
#include <QtGui/qicon.h>
// Forward declarations
namespace YSSCore::Editor {
	class EditorPlugin;
	class SourceControl;
	class SourceControlContentReply;
	class SourceControlHistoryReply;
	class SourceControlProviderPrivate;
}
// Main
namespace YSSCore::Editor {
	class YSSCoreAPI SourceControlProvider : public Visindigo::General::PluginModule {
		Q_OBJECT;
		friend class SourceControlProviderPrivate;
		friend class SourceControlManager;
	public:
		SourceControlProvider(const QString& name, const QString& id, EditorPlugin* plugin);
		virtual ~SourceControlProvider() override;
	public:
		virtual QIcon getProviderIcon() const;
	public:
		// 由 SourceControlManager 在活动工作区根变化时调用。
		virtual void onWorkspaceRootChanged(const YSSCore::General::YSSURI& workspaceRoot) = 0;
	public:
		virtual bool executeAction(SourceControl* sourceControl, const QString& actionID, const QList<SourceControlResourceState>& resources);
		virtual SourceControlContentReply* requestOriginalContent(SourceControl* sourceControl, const YSSCore::General::YSSURI& uri, const QString& revisionID = QString());
		virtual SourceControlHistoryReply* requestHistory(SourceControl* sourceControl, const YSSCore::General::YSSURI& uri, const QString& fromRevisionID = QString(), quint32 maxCount = 100);
	signals:
		void sourceControlAdded(SourceControl* sourceControl);
		void sourceControlRemoved(SourceControl* sourceControl);
	protected:
		// 创建的 SourceControl 以本 Provider 为父对象并归其所有。
		SourceControl* createSourceControl(const QString& sourceControlID, const YSSCore::General::YSSURI& sourceControlRootUri);
		void removeSourceControl(SourceControl* sourceControl);
		void clearSourceControls();
		QList<SourceControl*> getOwnedSourceControls() const;
	private:
		SourceControlProviderPrivate* d;
	};
}
#endif // YSSCore_Editor_SourceControlProvider_h
