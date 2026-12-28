#ifndef YSSCore_SourceControl_SourceControlHistoryReply_h
#define YSSCore_SourceControl_SourceControlHistoryReply_h
#include "YSSCoreCompileMacro.h"
#include "SourceControl/SourceControlReply.h"
#include "SourceControl/SourceControlRevision.h"
#include <QtCore/qlist.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlHistoryReplyPrivate;
}
// Main
namespace YSSCore::SourceControl {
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
#endif // YSSCore_SourceControl_SourceControlHistoryReply_h
