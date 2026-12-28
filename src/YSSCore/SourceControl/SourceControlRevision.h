#ifndef YSSCore_SourceControl_SourceControlRevision_h
#define YSSCore_SourceControl_SourceControlRevision_h
#include "YSSCoreCompileMacro.h"
#include <General/YSSURI.h>
#include <QtCore/qdatetime.h>
#include <QtCore/qlist.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlRevisionPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlRevision final {
	public:
		SourceControlRevision();
		VIMoveable(SourceControlRevision);
		VICopyable(SourceControlRevision);
		~SourceControlRevision();
	public:
		QString getRevisionID() const;
		void setRevisionID(const QString& revisionID);
		QStringList getParentRevisionIDs() const;
		void setParentRevisionIDs(const QStringList& parentRevisionIDs);
		QString getAuthor() const;
		void setAuthor(const QString& author);
		QDateTime getDate() const;
		void setDate(const QDateTime& date);
		QString getSummary() const;
		void setSummary(const QString& summary);
		QString getMessage() const;
		void setMessage(const QString& message);
		QList<YSSCore::General::YSSURI> getChangedUris() const;
		void setChangedUris(const QList<YSSCore::General::YSSURI>& changedUris);
	private:
		SourceControlRevisionPrivate* d;
	};
}
#endif // YSSCore_SourceControl_SourceControlRevision_h
