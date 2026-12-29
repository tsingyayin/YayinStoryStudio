#ifndef YSSCore_SourceControl_SourceControlProvider_h
#define YSSCore_SourceControl_SourceControlProvider_h
#include "YSSCoreCompileMacro.h"
#include "SourceControl/SourceControlAction.h"
#include "SourceControl/SourceControlResourceState.h"
#include <General/PluginModule.h>
#include <General/YSSURI.h>
#include <QtCore/qlist.h>
#include <QtCore/qstring.h>
#include <QtGui/qicon.h>
#define YSSPluginModule_SourceControlProvider "cn.yxgeneral.yss.sourcecontrol_provider"
// Forward declarations
namespace Visindigo::General {
	class Plugin;
}
namespace YSSCore::SourceControl {
	class SourceControl;
	class SourceControlContentReply;
	class SourceControlHistoryReply;
	class SourceControlProviderPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlProvider : public Visindigo::General::PluginModule {
		Q_OBJECT;
		friend class SourceControlProviderPrivate;
		friend class SourceControlManager;
	public:
		SourceControlProvider(const QString& name, const QString& id, Visindigo::General::Plugin* plugin);
		virtual ~SourceControlProvider() override;
	public:
		virtual void onModuleDisable() override;
		virtual QIcon getProviderIcon() const;
	public:
		// 由 SourceControlManager 在活动工作区根变化时调用。
		virtual void onWorkspaceRootChanged(const YSSCore::General::YSSURI& workspaceRoot) = 0;
		// 当前工作区尚无可用仓库时的提示与操作，例如打开上级仓库或原地初始化。
		virtual QString getWorkspaceNotice() const;
		virtual QList<SourceControlAction> getWorkspaceActions() const;
		virtual bool executeWorkspaceAction(const QString& actionID);
	public:
		virtual bool executeAction(SourceControl* sourceControl, const QString& actionID, const QList<SourceControlResourceState>& resources);
		virtual SourceControlContentReply* requestOriginalContent(SourceControl* sourceControl, const YSSCore::General::YSSURI& uri, const QString& revisionID = QString());
		virtual SourceControlHistoryReply* requestHistory(SourceControl* sourceControl, const YSSCore::General::YSSURI& uri, const QString& fromRevisionID = QString(), quint32 maxCount = 100);
	signals:
		void sourceControlAdded(SourceControl* sourceControl);
		void sourceControlRemoved(SourceControl* sourceControl);
		void workspaceNoticeChanged();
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
#endif // YSSCore_SourceControl_SourceControlProvider_h
