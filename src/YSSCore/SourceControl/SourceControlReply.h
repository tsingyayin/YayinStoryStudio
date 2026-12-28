#ifndef YSSCore_SourceControl_SourceControlReply_h
#define YSSCore_SourceControl_SourceControlReply_h
#include "YSSCoreCompileMacro.h"
#include <QtCore/qobject.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlReplyPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlReply : public QObject {
		Q_OBJECT;
	public:
		enum class State {
			Pending = 0,
			Succeeded,
			Failed
		};
		Q_ENUM(State)
	public:
		explicit SourceControlReply(QObject* parent = nullptr);
		virtual ~SourceControlReply() override;
	public:
		State getState() const;
		bool isFinished() const;
		bool isSucceeded() const;
		bool isFailed() const;
		QString getErrorMessage() const;
	signals:
		void finished();
	protected:
		void finishSuccess();
		void finishFailure(const QString& errorMessage);
	private:
		SourceControlReplyPrivate* d;
	};
}
#endif // YSSCore_SourceControl_SourceControlReply_h
