#ifndef Plugin_YSSGit_GitCommand_h
#define Plugin_YSSGit_GitCommand_h
#include <QtCore/qbytearray.h>
#include <QtCore/qobject.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <functional>

namespace YSS::Git {
	struct CommandResult {
		bool Started = false;
		bool NormalExit = false;
		int ExitCode = -1;
		QByteArray StandardOutput;
		QByteArray StandardError;
		QString ErrorMessage;

		bool isSuccess() const;
		QString errorText() const;
	};

	using CommandCallback = std::function<void(const CommandResult&)>;

	// Asynchronous git invocation; the process is owned by context and cancelled with it.
	void runGit(const QString& repositoryRoot, const QStringList& arguments, QObject* context,
		CommandCallback callback, const QByteArray& standardInput = QByteArray());
}
#endif // Plugin_YSSGit_GitCommand_h
