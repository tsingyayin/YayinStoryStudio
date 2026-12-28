#include "SourceControl/SourceControlHistoryReply.h"
namespace YSSCore::SourceControl {
	class SourceControlHistoryReplyPrivate {
		friend class SourceControlHistoryReply;
	protected:
		QList<SourceControlRevision> Revisions;
		bool HasMore = false;
	};

	SourceControlHistoryReply::SourceControlHistoryReply(QObject* parent) : SourceControlReply(parent), d(new SourceControlHistoryReplyPrivate()) {
	}

	SourceControlHistoryReply::~SourceControlHistoryReply() {
		delete d;
		d = nullptr;
	}

	QList<SourceControlRevision> SourceControlHistoryReply::getRevisions() const {
		return d->Revisions;
	}

	bool SourceControlHistoryReply::hasMore() const {
		return d->HasMore;
	}

	void SourceControlHistoryReply::reportSuccess(const QList<SourceControlRevision>& revisions, bool hasMore) {
		if (getState() != State::Pending) {
			return;
		}
		d->Revisions = revisions;
		d->HasMore = hasMore;
		finishSuccess();
	}

	void SourceControlHistoryReply::reportFailure(const QString& errorMessage) {
		finishFailure(errorMessage);
	}
}
