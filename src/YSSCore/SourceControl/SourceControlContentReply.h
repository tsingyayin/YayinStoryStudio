#ifndef YSSCore_SourceControl_SourceControlContentReply_h
#define YSSCore_SourceControl_SourceControlContentReply_h
#include "YSSCoreCompileMacro.h"
#include "SourceControl/SourceControlReply.h"
#include <QtCore/qbytearray.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlContentReplyPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlContentReply : public SourceControlReply {
		Q_OBJECT;
	public:
		explicit SourceControlContentReply(QObject* parent = nullptr);
		virtual ~SourceControlContentReply() override;
	public:
		QByteArray getContent() const;
		// 由提供者在读取完成后调用，二者都会使 finished() 发出且只应调用一次。
		void reportSuccess(const QByteArray& content);
		void reportFailure(const QString& errorMessage);
	private:
		SourceControlContentReplyPrivate* d;
	};
}
#endif // YSSCore_SourceControl_SourceControlContentReply_h
