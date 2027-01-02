#ifndef YSSCore_SourceControl_SourceControlManager_h
#define YSSCore_SourceControl_SourceControlManager_h
#include "YSSCoreCompileMacro.h"
#include "SourceControl/SourceControlDecoration.h"
#include "SourceControl/SourceControlResourceState.h"
#include <General/YSSURI.h>
#include <QtCore/qlist.h>
#include <QtCore/qobject.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControl;
	class SourceControlContentReply;
	class SourceControlHistoryReply;
	class SourceControlProvider;
	class SourceControlManagerPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlManager : public QObject {
		Q_OBJECT;
		friend class SourceControlManagerPrivate;
		friend class SourceControlProvider;
	private:
		SourceControlManager();
	public:
		virtual ~SourceControlManager() override;
		static SourceControlManager* getInstance();
	public:
		void registerProvider(SourceControlProvider* provider);
		void unregisterProvider(SourceControlProvider* provider);
		QList<SourceControlProvider*> getProviders() const;
		SourceControlProvider* getProvider(const QString& providerID) const;
	public:
		void setWorkspaceRoot(const YSSCore::General::YSSURI& workspaceRoot);
		YSSCore::General::YSSURI getWorkspaceRoot() const;
	public:
		QList<SourceControl*> getSourceControls() const;
		SourceControl* getSourceControl(const QString& sourceControlID) const;
		QList<SourceControl*> getSourceControlsForUri(const YSSCore::General::YSSURI& uri) const;
		SourceControl* getSourceControlForUri(const YSSCore::General::YSSURI& uri) const;
		QList<SourceControlResourceState> getResourceStatesForUri(const YSSCore::General::YSSURI& uri) const;
		SourceControlDecoration getDecorationForUri(const YSSCore::General::YSSURI& uri) const;
		// 汇总 uri 自身及其所有子项的装饰，供目录节点反映内部文件的更改。
		SourceControlDecoration getAggregatedDecorationForUri(const YSSCore::General::YSSURI& uri) const;
	public:
		bool executeAction(SourceControl* sourceControl, const QString& actionID, const QList<SourceControlResourceState>& resources = QList<SourceControlResourceState>());
		SourceControlContentReply* requestOriginalContent(const YSSCore::General::YSSURI& uri, const QString& revisionID = QString());
		SourceControlHistoryReply* requestHistory(const YSSCore::General::YSSURI& uri, const QString& fromRevisionID = QString(), quint32 maxCount = 100);
	signals:
		void providerRegistered(SourceControlProvider* provider);
		void providerUnregistered(SourceControlProvider* provider);
		void workspaceRootChanged(const YSSCore::General::YSSURI& workspaceRoot);
		void sourceControlAdded(SourceControl* sourceControl);
		void sourceControlRemoved(SourceControl* sourceControl);
		void sourceControlChanged(SourceControl* sourceControl);
		void sourceControlRepositoryStatusChanged(SourceControl* sourceControl);
		void providerWorkspaceNoticeChanged(SourceControlProvider* provider);
	private:
		SourceControlManagerPrivate* d;
	};
}
// Helper macro
#define YSSSCM YSSCore::SourceControl::SourceControlManager::getInstance()
#endif // YSSCore_SourceControl_SourceControlManager_h
