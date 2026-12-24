#ifndef YSSCore_Editor_SourceControlResourceState_h
#define YSSCore_Editor_SourceControlResourceState_h
#include "YSSCoreCompileMacro.h"
#include "Editor/SourceControlAction.h"
#include "Editor/SourceControlDecoration.h"
#include <General/YSSURI.h>
#include <QtCore/qlist.h>
#include <QtCore/qobjectdefs.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::Editor {
	class SourceControlResourceStatePrivate;
}
// Main
namespace YSSCore::Editor {
	class YSSCoreAPI SourceControlResourceState final {
		Q_GADGET;
	public:
		enum class ChangeType {
			Unknown = 0,
			Untracked,
			Added,
			Modified,
			Deleted,
			Renamed,
			Copied,
			TypeChanged
		};
		Q_ENUM(ChangeType)
	public:
		SourceControlResourceState();
		SourceControlResourceState(const YSSCore::General::YSSURI& uri, ChangeType changeType = ChangeType::Unknown);
		VIMoveable(SourceControlResourceState);
		VICopyable(SourceControlResourceState);
		~SourceControlResourceState();
	public:
		YSSCore::General::YSSURI getUri() const;
		void setUri(const YSSCore::General::YSSURI& uri);
		YSSCore::General::YSSURI getOriginalUri() const;
		void setOriginalUri(const YSSCore::General::YSSURI& originalUri);
		bool hasOriginalUri() const;
		ChangeType getChangeType() const;
		void setChangeType(ChangeType changeType);
		bool isConflicted() const;
		void setConflicted(bool conflicted);
		SourceControlDecoration getDecoration() const;
		void setDecoration(const SourceControlDecoration& decoration);
		QList<SourceControlAction> getActions() const;
		void setActions(const QList<SourceControlAction>& actions);
		QString getDefaultActionID() const;
		void setDefaultActionID(const QString& actionID);
	private:
		SourceControlResourceStatePrivate* d;
	};
}
#endif // YSSCore_Editor_SourceControlResourceState_h
