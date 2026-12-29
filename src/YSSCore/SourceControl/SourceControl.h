#ifndef YSSCore_SourceControl_SourceControl_h
#define YSSCore_SourceControl_SourceControl_h
#include "YSSCoreCompileMacro.h"
#include "SourceControl/SourceControlAction.h"
#include "SourceControl/SourceControlInputBox.h"
#include "SourceControl/SourceControlResourceGroup.h"
#include "SourceControl/SourceControlStatusItem.h"
#include <General/YSSURI.h>
#include <QtCore/qlist.h>
#include <QtCore/qobject.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlProvider;
	class SourceControlContentReply;
	class SourceControlHistoryReply;
	class SourceControlPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControl : public QObject {
		Q_OBJECT;
		friend class SourceControlPrivate;
		friend class SourceControlManager;
		friend class SourceControlProvider;
	public:
		enum class Capability : quint32 {
			Unknown = 0,
			InputBox = VFlagU32(0),
			OriginalContent = VFlagU32(1),
			History = VFlagU32(2)
		};
		Q_ENUM(Capability)
		Q_DECLARE_FLAGS(Capabilities, Capability)
		Q_FLAG(Capabilities)
	public:
		virtual ~SourceControl() override;
	public:
		SourceControlProvider* getProvider() const;
		QString getSourceControlID() const;
		YSSCore::General::YSSURI getRootUri() const;
		QString getDisplayName() const;
		void setDisplayName(const QString& displayName);
		Capabilities getCapabilities() const;
		void setCapabilities(Capabilities capabilities);
	public:
		QList<SourceControlResourceGroup> getResourceGroups() const;
		SourceControlResourceGroup getResourceGroup(const QString& groupID) const;
		bool hasResourceGroup(const QString& groupID) const;
		void setResourceGroups(const QList<SourceControlResourceGroup>& resourceGroups);
	public:
		QList<SourceControlAction> getActions() const;
		void setActions(const QList<SourceControlAction>& actions);
	public:
		QList<SourceControlStatusItem> getStatusItems() const;
		void setStatusItems(const QList<SourceControlStatusItem>& statusItems);
	public:
		// 当前分支的显示名称；分离 HEAD 时由提供者给出短修订号。
		QString getCurrentBranch() const;
		void setCurrentBranch(const QString& currentBranch);
		// 相对上游的领先/落后提交数。
		qint32 getAheadCount() const;
		void setAheadCount(qint32 aheadCount);
		qint32 getBehindCount() const;
		void setBehindCount(qint32 behindCount);
		// 工作区与准备区中去重后的更改文件数量。
		qint32 getModifiedFileCount() const;
		void setModifiedFileCount(qint32 modifiedFileCount);
		// 一次性更新仓库状态摘要，任意字段变化时发出 repositoryStatusChanged。
		void setRepositoryStatus(const QString& currentBranch, qint32 aheadCount, qint32 behindCount, qint32 modifiedFileCount);
	public:
		SourceControlInputBox getInputBox() const;
		void setInputBox(const SourceControlInputBox& inputBox);
		void setInputBoxText(const QString& text);
	public:
		// 动作 ID 在本 SourceControl 内唯一；resources 为触发动作时选中的条目，可为空。
		bool executeAction(const QString& actionID, const QList<SourceControlResourceState>& resources = QList<SourceControlResourceState>());
		// revisionID 为空时由提供者决定“原始版本”的含义；不支持时返回 nullptr。
		SourceControlContentReply* requestOriginalContent(const YSSCore::General::YSSURI& uri, const QString& revisionID = QString());
		SourceControlHistoryReply* requestHistory(const YSSCore::General::YSSURI& uri, const QString& fromRevisionID = QString(), quint32 maxCount = 100);
	signals:
		void displayNameChanged(const QString& displayName);
		void capabilitiesChanged(YSSCore::SourceControl::SourceControl::Capabilities capabilities);
		void resourceGroupsChanged();
		void actionsChanged();
		void statusItemsChanged();
		void repositoryStatusChanged();
		void inputBoxChanged();
	private:
		explicit SourceControl(SourceControlProvider* provider, const QString& id, const YSSCore::General::YSSURI& rootUri, QObject* parent = nullptr);
	private:
		SourceControlPrivate* d;
	};
	Q_DECLARE_OPERATORS_FOR_FLAGS(SourceControl::Capabilities)
}
#endif // YSSCore_SourceControl_SourceControl_h
