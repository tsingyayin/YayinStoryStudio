#ifndef YSSCore_Editor_SourceControlHistoryReply_h
#define YSSCore_Editor_SourceControlHistoryReply_h
#include "YSSCoreCompileMacro.h"
#include "Editor/SourceControlReply.h"
#include "Editor/SourceControlRevision.h"
#include <QtCore/qlist.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::Editor {
	class SourceControlHistoryReplyPrivate;
}
// Main
namespace YSSCore::Editor {
	class YSSCoreAPI SourceControlHistoryReply : public SourceControlReply {
		Q_OBJECT;
	public:
		explicit SourceControlHistoryReply(QObject* parent = nullptr);
		virtual ~SourceControlHistoryReply() override;
	public:
		QList<SourceControlRevision> getRevisions() const;
		bool hasMore() const;
		// 由提供者在历史读取完成后调用，二者都会使 finished() 发出且只应调用一次。
		void reportSuccess(const QList<SourceControlRevision>& revisions, bool hasMore = false);
		void reportFailure(const QString& errorMessage);
	private:
		SourceControlHistoryReplyPrivate* d;
	};
}
#endif // YSSCore_Editor_SourceControlHistoryReply_h
