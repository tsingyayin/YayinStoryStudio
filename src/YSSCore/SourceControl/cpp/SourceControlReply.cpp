#include "SourceControl/SourceControlReply.h"
namespace YSSCore::SourceControl {
	class SourceControlReplyPrivate {
		friend class SourceControlReply;
	protected:
		SourceControlReply::State State = SourceControlReply::State::Pending;
		QString ErrorMessage;
	};

	SourceControlReply::SourceControlReply(QObject* parent) : QObject(parent), d(new SourceControlReplyPrivate()) {
	}

	SourceControlReply::~SourceControlReply() {
		delete d;
		d = nullptr;
	}

	SourceControlReply::State SourceControlReply::getState() const {
		return d->State;
	}

	bool SourceControlReply::isFinished() const {
		return d->State != State::Pending;
	}

	bool SourceControlReply::isSucceeded() const {
		return d->State == State::Succeeded;
	}

	bool SourceControlReply::isFailed() const {
		return d->State == State::Failed;
	}

	QString SourceControlReply::getErrorMessage() const {
		return d->ErrorMessage;
	}

	void SourceControlReply::finishSuccess() {
		if (d->State != State::Pending) {
			return;
		}
		d->State = State::Succeeded;
		emit finished();
	}

	void SourceControlReply::finishFailure(const QString& errorMessage) {
		if (d->State != State::Pending) {
			return;
		}
		d->State = State::Failed;
		d->ErrorMessage = errorMessage;
		emit finished();
	}
}
