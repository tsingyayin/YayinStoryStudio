#include "SourceControl/SourceControlRevision.h"
namespace YSSCore::SourceControl {
	class SourceControlRevisionPrivate {
		friend class SourceControlRevision;
	protected:
		QString RevisionID;
		QStringList ParentRevisionIDs;
		QString Author;
		QDateTime Date;
		QString Summary;
		QString Message;
		QList<YSSCore::General::YSSURI> ChangedUris;
	};

	SourceControlRevision::SourceControlRevision() : d(new SourceControlRevisionPrivate()) {
	}

	SourceControlRevision::~SourceControlRevision() {
		delete d;
		d = nullptr;
	}

	VICopyable_Impl(SourceControlRevision);
	VIMoveable_Impl(SourceControlRevision);

	QString SourceControlRevision::getRevisionID() const {
		return d->RevisionID;
	}

	void SourceControlRevision::setRevisionID(const QString& revisionID) {
		d->RevisionID = revisionID;
	}

	QStringList SourceControlRevision::getParentRevisionIDs() const {
		return d->ParentRevisionIDs;
	}

	void SourceControlRevision::setParentRevisionIDs(const QStringList& parentRevisionIDs) {
		d->ParentRevisionIDs = parentRevisionIDs;
	}

	QString SourceControlRevision::getAuthor() const {
		return d->Author;
	}

	void SourceControlRevision::setAuthor(const QString& author) {
		d->Author = author;
	}

	QDateTime SourceControlRevision::getDate() const {
		return d->Date;
	}

	void SourceControlRevision::setDate(const QDateTime& date) {
		d->Date = date;
	}

	QString SourceControlRevision::getSummary() const {
		return d->Summary;
	}

	void SourceControlRevision::setSummary(const QString& summary) {
		d->Summary = summary;
	}

	QString SourceControlRevision::getMessage() const {
		return d->Message;
	}

	void SourceControlRevision::setMessage(const QString& message) {
		d->Message = message;
	}

	QList<YSSCore::General::YSSURI> SourceControlRevision::getChangedUris() const {
		return d->ChangedUris;
	}

	void SourceControlRevision::setChangedUris(const QList<YSSCore::General::YSSURI>& changedUris) {
		d->ChangedUris = changedUris;
	}
}
