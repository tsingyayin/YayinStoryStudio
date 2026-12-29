#ifndef Plugin_YSSGit_GitSourceControlProvider_h
#define Plugin_YSSGit_GitSourceControlProvider_h
#include <SourceControl/SourceControlProvider.h>

namespace YSS::Git {
	class GitSourceControlProviderPrivate;

	class GitSourceControlProvider final : public YSSCore::SourceControl::SourceControlProvider {
		Q_OBJECT;
		friend class GitSourceControlProviderPrivate;
	public:
		explicit GitSourceControlProvider(Visindigo::General::Plugin* plugin);
		virtual ~GitSourceControlProvider() override;
	public:
		virtual void onModuleDisable() override;
		virtual void onWorkspaceRootChanged(const YSSCore::General::YSSURI& workspaceRoot) override;
		virtual QString getWorkspaceNotice() const override;
		virtual QList<YSSCore::SourceControl::SourceControlAction> getWorkspaceActions() const override;
		virtual bool executeWorkspaceAction(const QString& actionID) override;
		virtual bool executeAction(YSSCore::SourceControl::SourceControl* sourceControl, const QString& actionID,
			const QList<YSSCore::SourceControl::SourceControlResourceState>& resources) override;
		virtual YSSCore::SourceControl::SourceControlContentReply* requestOriginalContent(
			YSSCore::SourceControl::SourceControl* sourceControl, const YSSCore::General::YSSURI& uri,
			const QString& revisionID = QString()) override;
		virtual YSSCore::SourceControl::SourceControlHistoryReply* requestHistory(
			YSSCore::SourceControl::SourceControl* sourceControl, const YSSCore::General::YSSURI& uri,
			const QString& fromRevisionID = QString(), quint32 maxCount = 100) override;
	private:
		GitSourceControlProviderPrivate* d;
	};
}
#endif // Plugin_YSSGit_GitSourceControlProvider_h
