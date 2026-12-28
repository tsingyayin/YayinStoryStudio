#include "SourceControl/SourceControlContentReply.h"
namespace YSSCore::SourceControl {
	class SourceControlContentReplyPrivate {
		friend class SourceControlContentReply;
	protected:
		QByteArray Content;
	};

	SourceControlContentReply::SourceControlContentReply(QObject* parent) : SourceControlReply(parent), d(new SourceControlContentReplyPrivate()) {
	}

	SourceControlContentReply::~SourceControlContentReply() {
		delete d;
		d = nullptr;
	}

	QByteArray SourceControlContentReply::getContent() const {
		return d->Content;
	}

	void SourceControlContentReply::reportSuccess(const QByteArray& content) {
		if (getState() != State::Pending) {
			return;
		}
		d->Content = content;
		finishSuccess();
	}

	void SourceControlContentReply::reportFailure(const QString& errorMessage) {
		finishFailure(errorMessage);
	}
}
