#include "GitCommand.h"
#include <QtCore/qprocess.h>
#include <QtCore/qstandardpaths.h>
#include <memory>

namespace YSS::Git {
	namespace {
		QString gitExecutable() {
			static const QString executable = []() {
				const QString found = QStandardPaths::findExecutable(QStringLiteral("git"));
				return found.isEmpty() ? QStringLiteral("git") : found;
			}();
			return executable;
		}
	}

	bool CommandResult::isSuccess() const {
		return Started && NormalExit && ExitCode == 0;
	}

	QString CommandResult::errorText() const {
		const QString standardError = QString::fromUtf8(StandardError).trimmed();
		if (!standardError.isEmpty()) {
			return standardError;
		}
		if (!ErrorMessage.isEmpty()) {
			return ErrorMessage;
		}
		if (!Started) {
			return QStringLiteral("无法启动 git 进程");
		}
		if (!NormalExit) {
			return QStringLiteral("git 进程异常终止");
		}
		return QStringLiteral("git 退出码 %1").arg(ExitCode);
	}

	void runGit(const QString& repositoryRoot, const QStringList& arguments, QObject* context,
		CommandCallback callback, const QByteArray& standardInput) {
		QProcess* process = new QProcess(context);
		QStringList fullArguments;
		fullArguments << QStringLiteral("-c") << QStringLiteral("core.quotepath=false")
			<< QStringLiteral("--literal-pathspecs")
			<< QStringLiteral("-C") << repositoryRoot
			<< arguments;
		process->setProgram(gitExecutable());
		process->setArguments(fullArguments);
		process->setWorkingDirectory(repositoryRoot);
		QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
		environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
		environment.insert(QStringLiteral("LANG"), QStringLiteral("C"));
		environment.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
		process->setProcessEnvironment(environment);

		auto completed = std::make_shared<bool>(false);
		QObject::connect(process, &QProcess::errorOccurred, process,
			[process, completed, callback](QProcess::ProcessError error) {
				if (error != QProcess::FailedToStart || *completed) {
					return;
				}
				*completed = true;
				CommandResult result;
				result.Started = false;
				result.ErrorMessage = process->errorString();
				callback(result);
				process->deleteLater();
			});
		QObject::connect(process, &QProcess::finished, process,
			[process, completed, callback](int exitCode, QProcess::ExitStatus exitStatus) {
				if (*completed) {
					return;
				}
				*completed = true;
				CommandResult result;
				result.Started = true;
				result.NormalExit = (exitStatus == QProcess::NormalExit);
				result.ExitCode = exitCode;
				result.StandardOutput = process->readAllStandardOutput();
				result.StandardError = process->readAllStandardError();
				callback(result);
				process->deleteLater();
			});
		process->start();
		if (!standardInput.isEmpty()) {
			process->write(standardInput);
		}
		process->closeWriteChannel();
	}
}
