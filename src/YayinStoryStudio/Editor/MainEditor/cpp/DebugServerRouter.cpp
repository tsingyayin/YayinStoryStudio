#include <QtWidgets/qmessagebox.h>
#include <General/Log.h>
#include <General/TranslationHost.h>
#include <General/YSSProject.h>
#include "Editor/MainEditor/DebugServerRouter.h"
#include "Editor/MainEditor/MainWin.h"

namespace YSS::Editor {
	class DebugServerRouterPrivate {
		friend class DebugServerRouter;
	protected:
		static DebugServerRouter* Instance;
		YSSCore::Editor::DebugServer* CurrentServer = nullptr;
		bool lastDebugStart = false;
		bool notSelectedLogged = false;
		bool notSelectedPopupShown = false;
		bool notFoundLogged = false;
		bool notFoundPopupShown = false;

		// showWarning 仅在用户主动触发调试/构建动作时为 true。菜单刷新等被动查询只静默返回 nullptr，
		// 避免在未配置调试服务器的项目打开时连续弹出大量相同提示。
		YSSCore::Editor::DebugServer* getCurrentServer(bool showWarning = false) {
			if (not CurrentServer) {
				QString debugServerID = YSSCore::General::YSSProject::getCurrentProject()->getProjectDebugServerID();
				if (debugServerID.isEmpty()) {
					if (not notSelectedLogged) {
						vgWarningF << "No debug server set for current project!";
						notSelectedLogged = true;
					}
					if (showWarning && not notSelectedPopupShown) {
						QMessageBox::warning(YSS::Editor::MainWin::getInstance(),
							VITRL("YSS::editor.debug.notSelected.title"), VITRL("YSS::editor.debug.notSelected.message"));
						notSelectedPopupShown = true;
					}
					return nullptr;
				}
				CurrentServer = YSSDSM->getDebugServer(debugServerID);
				if (CurrentServer) {
					notFoundLogged = false;
					notFoundPopupShown = false;
					notSelectedLogged = false;
					notSelectedPopupShown = false;
					QObject::connect(CurrentServer, &YSSCore::Editor::DebugServer::actionStarted,
						Instance, &DebugServerRouter::actionStarted);
					QObject::connect(CurrentServer, &YSSCore::Editor::DebugServer::actionPercent,
						Instance, &DebugServerRouter::actionPercent);
					QObject::connect(CurrentServer, &YSSCore::Editor::DebugServer::actionMessage,
						Instance, &DebugServerRouter::actionMessage);
					QObject::connect(CurrentServer, &YSSCore::Editor::DebugServer::actionFinished,
						Instance, &DebugServerRouter::actionFinished);
					QObject::connect(CurrentServer, &YSSCore::Editor::DebugServer::targetStdOutput,
						Instance, &DebugServerRouter::targetStdOutput);
					QObject::connect(CurrentServer, &YSSCore::Editor::DebugServer::targetStdError,
						Instance, &DebugServerRouter::targetStdError);
					QObject::connect(CurrentServer, &YSSCore::Editor::DebugServer::breakpointChanged,
						Instance, &DebugServerRouter::breakpointChanged);
					QObject::connect(CurrentServer, &YSSCore::Editor::DebugServer::breakpointHited,
						Instance, &DebugServerRouter::breakpointHited);
					QObject::connect(CurrentServer, &QObject::destroyed, Instance, [this]() {
						CurrentServer = nullptr;
						Instance->debugServerChanged();
						});
					Instance->debugServerChanged();
				}
				else {
					if (not notFoundLogged) {
						vgErrorF << "Debug server" << debugServerID << "not found!";
						notFoundLogged = true;
					}
					if (showWarning && not notFoundPopupShown) {
						QMessageBox::warning(YSS::Editor::MainWin::getInstance(),
							VITRL("YSS::editor.debug.notFound.title"), VITRL("YSS::editor.debug.notFound.message").arg(debugServerID));
						notFoundPopupShown = true;
					}
				}
			}
			return CurrentServer;
		}

		YSSCore::Editor::DebugServer* getCurrentServerForFeature(
			YSSCore::Editor::DebugServer::SupportedDebugFeature feature, bool showWarning = false) {
			YSSCore::Editor::DebugServer* server = getCurrentServer(showWarning);
			if (server == nullptr || (server->getSupportedFeatures() & feature) == 0) {
				return nullptr;
			}
			return server;
		}
	};

	DebugServerRouter* DebugServerRouterPrivate::Instance = nullptr;

	DebugServerRouter::DebugServerRouter() {
		d = new DebugServerRouterPrivate();
		DebugServerRouterPrivate::Instance = this;
		connect(YSSDSM, &YSSCore::Editor::DebugServerManager::projectDebugServerChanged, this, [this](const QString& serverID) {
			if (d->CurrentServer) {
				disconnect(d->CurrentServer, nullptr, this, nullptr);
			}
			d->CurrentServer = nullptr; // auto re-get in d->getCurrentServer()
			d->notSelectedLogged = false;
			d->notSelectedPopupShown = false;
			d->notFoundLogged = false;
			d->notFoundPopupShown = false;
			});
		connect(this, &DebugServerRouter::actionStarted, this, [this](YSSCore::Editor::DebugServer::DebugAction action) {
			vgInfoF << "Debug action started:" << getActionString(action);
			});
		connect(this, &DebugServerRouter::actionFinished, this, [this](YSSCore::Editor::DebugServer::DebugAction action, bool success) {
			vgInfoF << "Debug action finished:" << getActionString(action) << "Success:" << success;
			});
		connect(this, &DebugServerRouter::actionMessage, this, [this](YSSCore::Editor::DebugServer::DebugAction action, const QString& message) {
			vgInfoF << "Debug action message:" << getActionString(action) << message;
			});
		connect(this, &DebugServerRouter::actionPercent, this, [this](YSSCore::Editor::DebugServer::DebugAction action, qint32 finished, qint32 total) {
			vgInfoF << "Debug action percent:" << getActionString(action) << "Finished:" << finished << "Total:"
				<< total << "Percent:" << (total > 0 ? QString::number((double)finished / total * 100, 'f', 2) + "%" : "N/A");
			});

		connect(this, &DebugServerRouter::targetStdOutput, this, [this](const QString& message) {
			vgInfoF << "Debug target std output:" << message;
			});
		connect(this, &DebugServerRouter::targetStdError, this, [this](const QString& message) {
			vgErrorF << "Debug target std error:" << message;
			});
	}

	DebugServerRouter* DebugServerRouter::getInstance() {
		if (not DebugServerRouterPrivate::Instance) {
			DebugServerRouterPrivate::Instance = new DebugServerRouter();
		}
		return DebugServerRouterPrivate::Instance;
	}

	DebugServerRouter::~DebugServerRouter() {
		delete d;
	}

	QString DebugServerRouter::getActionString(YSSCore::Editor::DebugServer::DebugAction action) {
		return YSSCore::Editor::DebugServer::getActionString(action);
	}

	bool DebugServerRouter::testDebugFeature(YSSCore::Editor::DebugServer::SupportedDebugFeature feature) {
		auto server = d->getCurrentServer();
		if (server) {
			return (server->getSupportedFeatures() & feature) != 0;
		}
		return false;
	}

	bool DebugServerRouter::build(bool rebuild) {
		auto server = d->getCurrentServerForFeature(
			rebuild ? YSSCore::Editor::DebugServer::Rebuild : YSSCore::Editor::DebugServer::Build, true);
		if (not server) {
			return false;
		}
		server->onBuild(rebuild);
		return true;
	}

	bool DebugServerRouter::clean(bool includeTarget) {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::Clean, true);
		if (not server) {
			return false;
		}
		server->onClean(includeTarget);
		return true;
	}

	bool DebugServerRouter::run(bool debug) {
		auto server = d->getCurrentServerForFeature(
			debug ? YSSCore::Editor::DebugServer::DebugRun : YSSCore::Editor::DebugServer::Run, true);
		if (not server) {
			return false;
		}
		d->lastDebugStart = debug;
		server->onRun(debug);
		return true;
	}

	bool DebugServerRouter::stepInto() {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::StepInto, true);
		if (not server) {
			return false;
		}
		server->onStepInto();
		return true;
	}

	bool DebugServerRouter::stepOver() {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::StepOver, true);
		if (not server) {
			return false;
		}
		server->onStepOver();
		return true;
	}

	bool DebugServerRouter::suspend() {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::Suspend, true);
		if (not server) {
			return false;
		}
		server->onSuspend();
		return true;
	}

	bool DebugServerRouter::contiune() {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::Continue, true);
		if (not server) {
			return false;
		}
		server->onContinue();
		return true;
	}

	bool DebugServerRouter::stop() {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::Stop, true);
		if (not server) {
			return false;
		}
		server->onStop();
		return true;
	}

	bool DebugServerRouter::restart() {
		auto server = d->getCurrentServerForFeature(
			d->lastDebugStart ? YSSCore::Editor::DebugServer::DebugRun : YSSCore::Editor::DebugServer::Run, true);
		if (not server) {
			return false;
		}
		server->onStop();
		server->onRun(d->lastDebugStart);
		return true;
	}

	bool DebugServerRouter::setBreakpoint(const QString& filePath, qint32 lineNumber, bool enabled) {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::Breakpoint, true);
		if (not server) {
			return false;
		}
		server->setBreakpoint(filePath, lineNumber, enabled);
		return true;
	}

	QMap<QString, QList<qint32>> DebugServerRouter::getBreakpoints() {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::Breakpoint);
		if (not server) {
			return {};
		}
		return server->getBreakpoints();
	}

	bool DebugServerRouter::setBreakpoints(const QMap<QString, QList<qint32>>& breakpoints) {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::Breakpoint, true);
		if (not server) {
			return false;
		}
		server->setBreakpoints(breakpoints);
		return true;
	}

	bool DebugServerRouter::writeTargetStdInput(const QString& message) {
		auto server = d->getCurrentServerForFeature(YSSCore::Editor::DebugServer::TargetStdInput, true);
		if (not server) {
			return false;
		}
		server->writeTargetStdInput(message);
		return true;
	}
}