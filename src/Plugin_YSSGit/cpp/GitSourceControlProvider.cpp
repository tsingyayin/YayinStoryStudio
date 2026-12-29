#include "GitSourceControlProvider.h"
#include "GitCommand.h"
#include <Editor/FileServerManager.h>
#include <General/Log.h>
#include <General/Plugin.h>
#include <SourceControl/SourceControl.h>
#include <SourceControl/SourceControlAction.h>
#include <SourceControl/SourceControlContentReply.h>
#include <SourceControl/SourceControlDecoration.h>
#include <SourceControl/SourceControlHistoryReply.h>
#include <SourceControl/SourceControlInputBox.h>
#include <SourceControl/SourceControlResourceGroup.h>
#include <SourceControl/SourceControlResourceState.h>
#include <SourceControl/SourceControlRevision.h>
#include <SourceControl/SourceControlStatusItem.h>
#include <QtCore/qdatetime.h>
#include <QtCore/qdir.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qjsonobject.h>
#include <QtCore/qpointer.h>
#include <QtCore/qset.h>
#include <QtCore/qtimer.h>

namespace YSS::Git {
	namespace {
		using ChangeType = YSSCore::SourceControl::SourceControlResourceState::ChangeType;

		const QString ActionRefresh = QStringLiteral("git.refresh");
		const QString ActionSync = QStringLiteral("git.sync");
		const QString ActionPull = QStringLiteral("git.pull");
		const QString ActionPush = QStringLiteral("git.push");
		const QString ActionStage = QStringLiteral("git.stage");
		const QString ActionUnstage = QStringLiteral("git.unstage");
		const QString ActionStageAll = QStringLiteral("git.stageAll");
		const QString ActionUnstageAll = QStringLiteral("git.unstageAll");
		const QString ActionCommit = QStringLiteral("git.commit");

		const QString GroupConflict = QStringLiteral("merge");
		const QString GroupIndex = QStringLiteral("index");
		const QString GroupWorkingTree = QStringLiteral("workingTree");
		const QString GroupUntracked = QStringLiteral("untracked");

		const QString HistoryFormat = QStringLiteral("%x1e%H%x00%P%x00%an%x00%aI%x00%s%x00%B%x00");

		QString normalizeRelativePath(const YSSCore::General::YSSURI& uri, const YSSCore::General::YSSURI& root) {
			QString relative = uri.relativePathTo(root);
			relative.replace(QChar('\\'), QChar('/'));
			return relative;
		}

		bool takePorcelainFields(const QString& line, int fieldCount, QStringList& fields, QString& remainder) {
			fields.clear();
			int position = 0;
			for (int i = 0; i < fieldCount; ++i) {
				const int space = line.indexOf(QChar(' '), position);
				if (space < 0) {
					return false;
				}
				fields.append(line.mid(position, space - position));
				position = space + 1;
			}
			remainder = line.mid(position);
			return true;
		}

		bool changeTypeFromCode(QChar code, ChangeType& type) {
			switch (code.unicode()) {
			case '.':
				return false;
			case 'A':
				type = ChangeType::Added;
				return true;
			case 'M':
				type = ChangeType::Modified;
				return true;
			case 'D':
				type = ChangeType::Deleted;
				return true;
			case 'R':
				type = ChangeType::Renamed;
				return true;
			case 'C':
				type = ChangeType::Copied;
				return true;
			case 'T':
				type = ChangeType::TypeChanged;
				return true;
			default:
				type = ChangeType::Unknown;
				return true;
			}
		}

		YSSCore::SourceControl::SourceControlDecoration makeDecoration(ChangeType type, bool conflicted) {
			YSSCore::SourceControl::SourceControlDecoration decoration;
			if (conflicted) {
				decoration.setBadge(QStringLiteral("!"));
				decoration.setToolTip(QStringLiteral("合并冲突"));
				decoration.setColor(QColor(QStringLiteral("#f14c4c")));
				return decoration;
			}
			switch (type) {
			case ChangeType::Untracked:
				decoration.setBadge(QStringLiteral("U"));
				decoration.setToolTip(QStringLiteral("未跟踪"));
				decoration.setColor(QColor(QStringLiteral("#73c991")));
				break;
			case ChangeType::Added:
				decoration.setBadge(QStringLiteral("A"));
				decoration.setToolTip(QStringLiteral("已添加"));
				decoration.setColor(QColor(QStringLiteral("#73c991")));
				break;
			case ChangeType::Modified:
				decoration.setBadge(QStringLiteral("M"));
				decoration.setToolTip(QStringLiteral("已修改"));
				decoration.setColor(QColor(QStringLiteral("#e2c08d")));
				break;
			case ChangeType::Deleted:
				decoration.setBadge(QStringLiteral("D"));
				decoration.setToolTip(QStringLiteral("已删除"));
				decoration.setColor(QColor(QStringLiteral("#f14c4c")));
				decoration.setStruckThrough(true);
				break;
			case ChangeType::Renamed:
				decoration.setBadge(QStringLiteral("R"));
				decoration.setToolTip(QStringLiteral("已重命名"));
				decoration.setColor(QColor(QStringLiteral("#4fc1ff")));
				break;
			case ChangeType::Copied:
				decoration.setBadge(QStringLiteral("C"));
				decoration.setToolTip(QStringLiteral("已复制"));
				decoration.setColor(QColor(QStringLiteral("#4fc1ff")));
				break;
			case ChangeType::TypeChanged:
				decoration.setBadge(QStringLiteral("T"));
				decoration.setToolTip(QStringLiteral("类型已更改"));
				decoration.setColor(QColor(QStringLiteral("#e2c08d")));
				break;
			default:
				decoration.setBadge(QStringLiteral("M"));
				decoration.setToolTip(QStringLiteral("已更改"));
				decoration.setColor(QColor(QStringLiteral("#e2c08d")));
				break;
			}
			return decoration;
		}

		QList<YSSCore::SourceControl::SourceControlAction> makeResourceActions(const QString& actionID, const QString& label, const QString& toolTip) {
			YSSCore::SourceControl::SourceControlAction action(actionID, label, QIcon(), true);
			action.setToolTip(toolTip);
			return { action };
		}

		QList<YSSCore::SourceControl::SourceControlAction> makeGroupActions(const QString& actionID, const QString& label, const QString& toolTip) {
			YSSCore::SourceControl::SourceControlAction action(actionID, label, QIcon(), true);
			action.setToolTip(toolTip);
			return { action };
		}

		bool isMissingPathError(const CommandResult& result) {
			const QString error = QString::fromUtf8(result.StandardError).toLower();
			return error.contains(QStringLiteral("does not exist in"))
				|| error.contains(QStringLiteral("exists on disk, but not in"))
				|| error.contains(QStringLiteral("not a valid object name"))
				|| error.contains(QStringLiteral("invalid object name"))
				|| error.contains(QStringLiteral("pathspec")) && error.contains(QStringLiteral("did not match"));
		}

		void reportContentFailureLater(YSSCore::SourceControl::SourceControlContentReply* reply, const QString& message) {
			QTimer::singleShot(0, reply, [reply, message]() {
				reply->reportFailure(message);
			});
		}

		void reportContentSuccessLater(YSSCore::SourceControl::SourceControlContentReply* reply, const QByteArray& content) {
			QTimer::singleShot(0, reply, [reply, content]() {
				reply->reportSuccess(content);
			});
		}

		void reportHistoryFailureLater(YSSCore::SourceControl::SourceControlHistoryReply* reply, const QString& message) {
			QTimer::singleShot(0, reply, [reply, message]() {
				reply->reportFailure(message);
			});
		}

		void parseHistoryOutput(const QByteArray& output, const YSSCore::General::YSSURI& repositoryRoot, quint32 maxCount,
			QList<YSSCore::SourceControl::SourceControlRevision>& revisions, bool& hasMore) {
			revisions.clear();
			hasMore = false;
			const QList<QByteArray> records = output.split('\x1e');
			quint64 shown = 0;
			for (const QByteArray& rawRecord : records) {
				if (rawRecord.isEmpty()) {
					continue;
				}
				const QList<QByteArray> fields = rawRecord.split('\0');
				if (fields.size() < 6 || fields.at(0).isEmpty()) {
					continue;
				}
				if (shown >= static_cast<quint64>(maxCount)) {
					hasMore = true;
					break;
				}
				YSSCore::SourceControl::SourceControlRevision revision;
				revision.setRevisionID(QString::fromUtf8(fields.at(0)));
				QStringList parents;
				const QString parentText = QString::fromUtf8(fields.at(1));
				for (const QString& parent : parentText.split(QChar(' '), Qt::SkipEmptyParts)) {
					parents.append(parent);
				}
				revision.setParentRevisionIDs(parents);
				revision.setAuthor(QString::fromUtf8(fields.at(2)));
				const QString dateText = QString::fromUtf8(fields.at(3));
				QDateTime date = QDateTime::fromString(dateText, Qt::ISODateWithMs);
				if (!date.isValid()) {
					date = QDateTime::fromString(dateText, Qt::ISODate);
				}
				revision.setDate(date);
				revision.setSummary(QString::fromUtf8(fields.at(4)));
				QString message = QString::fromUtf8(fields.at(5));
				while (message.endsWith(QChar('\n')) || message.endsWith(QChar('\r'))) {
					message.chop(1);
				}
				revision.setMessage(message);
				QList<YSSCore::General::YSSURI> changedUris;
				for (int i = 7; i < fields.size(); ++i) {
					QByteArray pathBytes = fields.at(i);
					if (i == 7) {
						if (pathBytes.startsWith("\r\n")) {
							pathBytes.remove(0, 2);
						}
						else if (pathBytes.startsWith('\n')) {
							pathBytes.remove(0, 1);
						}
					}
					if (pathBytes.isEmpty()) {
						continue;
					}
					const QString relative = QString::fromUtf8(pathBytes);
					const YSSCore::General::YSSURI changedUri = repositoryRoot.resolve(relative);
					if (changedUri.isValid()) {
						changedUris.append(changedUri);
					}
				}
				revision.setChangedUris(changedUris);
				revisions.append(revision);
				++shown;
			}
		}

	}

	class GitSourceControlProviderPrivate {
		friend class GitSourceControlProvider;
	protected:
		enum class OperationKind {
			Stage,
			StageAll,
			Unstage,
			UnstageAll,
			Commit,
			Sync,
			Pull,
			Push
		};

		struct Operation {
			OperationKind Kind = OperationKind::Stage;
			QStringList Paths;
			QString Message;
			// "同步"先执行拉取，拉取成功后再执行推送。
			bool SyncPullDone = false;
		};

		GitSourceControlProvider* q = nullptr;
		Visindigo::General::Plugin* Plugin = nullptr;
		YSSCore::General::YSSURI WorkspaceRoot;
		YSSCore::General::YSSURI RepositoryRoot;
		QPointer<YSSCore::SourceControl::SourceControl> Control;
		QTimer* RefreshTimer = nullptr;
		QTimer* DraftSaveTimer = nullptr;
		quint64 Generation = 0;
		bool StatusRunning = false;
		bool RefreshPending = false;
		bool OperationRunning = false;
		QList<Operation> Operations;
		bool HasHead = false;
		bool HasStagedChanges = false;
		bool HasUnstagedChanges = false;
		bool ActionsInitialized = false;
		bool LastCanStage = false;
		bool LastCanUnstage = false;
		bool LastCanCommit = false;

		explicit GitSourceControlProviderPrivate(GitSourceControlProvider* provider, Visindigo::General::Plugin* plugin) :
			q(provider), Plugin(plugin) {
			RefreshTimer = new QTimer(q);
			RefreshTimer->setSingleShot(true);
			RefreshTimer->setInterval(150);
			QObject::connect(RefreshTimer, &QTimer::timeout, q, [this]() {
				RefreshTimer->stop();
				refreshStatus();
			});
			DraftSaveTimer = new QTimer(q);
			DraftSaveTimer->setSingleShot(true);
			DraftSaveTimer->setInterval(300);
			QObject::connect(DraftSaveTimer, &QTimer::timeout, q, [this]() {
				DraftSaveTimer->stop();
				if (Plugin != nullptr) {
					Plugin->savePluginConfig();
				}
			});
			QObject::connect(YSSCore::Editor::FileServerManager::getInstance(),
				&YSSCore::Editor::FileServerManager::fileSaved, q, [this](const YSSCore::General::YSSURI& uri) {
					scheduleRefreshForUri(uri);
				});
			QObject::connect(YSSCore::Editor::FileServerManager::getInstance(),
				&YSSCore::Editor::FileServerManager::fileRenamed, q,
				[this](const YSSCore::General::YSSURI& rawUri, const YSSCore::General::YSSURI& changedUri) {
					scheduleRefreshForUri(rawUri);
					scheduleRefreshForUri(changedUri);
				});
			QObject::connect(YSSCore::Editor::FileServerManager::getInstance(),
				&YSSCore::Editor::FileServerManager::fileClosed, q, [this](const YSSCore::General::YSSURI& uri) {
					scheduleRefreshForUri(uri);
				});
		}

		void scheduleRefreshForUri(const YSSCore::General::YSSURI& uri) {
			if (!Control || !RepositoryRoot.isValid() || !uri.isValid() || !uri.isLocal()) {
				return;
			}
			if (uri.isUnder(RepositoryRoot)) {
				scheduleRefresh();
			}
		}

		void scheduleRefresh() {
			if (!Control) {
				return;
			}
			RefreshTimer->start();
		}

		QString loadCommitDraft(const QString& repositoryPath) const {
			if (Plugin == nullptr || repositoryPath.isEmpty()) {
				return QString();
			}
			const QJsonObject drafts = Plugin->getPluginConfig()->getValue(QStringLiteral("commitDrafts")).toObject();
			return drafts.value(repositoryPath).toString();
		}

		void storeCommitDraft(const QString& repositoryPath, const QString& text) {
			if (Plugin == nullptr || repositoryPath.isEmpty()) {
				return;
			}
			Visindigo::Utility::JsonConfig* config = Plugin->getPluginConfig();
			QJsonObject drafts = config->getValue(QStringLiteral("commitDrafts")).toObject();
			if (text.isEmpty()) {
				drafts.remove(repositoryPath);
			}
			else {
				drafts.insert(repositoryPath, text);
			}
			config->setValue(QStringLiteral("commitDrafts"), QJsonValue(drafts));
		}

		void persistCurrentDraft(bool saveConfig) {
			bool changed = false;
			if (Control && RepositoryRoot.isValid()) {
				storeCommitDraft(RepositoryRoot.getLocalPath(), Control->getInputBox().getText());
				changed = true;
			}
			if (DraftSaveTimer != nullptr && DraftSaveTimer->isActive()) {
				DraftSaveTimer->stop();
				changed = true;
			}
			if (saveConfig && changed && Plugin != nullptr) {
				Plugin->savePluginConfig();
			}
		}

		void cancelPendingWork() {
			++Generation;
			if (RefreshTimer != nullptr) {
				RefreshTimer->stop();
			}
			StatusRunning = false;
			RefreshPending = false;
			OperationRunning = false;
			Operations.clear();
			Control = nullptr;
			HasHead = false;
			HasStagedChanges = false;
			HasUnstagedChanges = false;
			ActionsInitialized = false;
			LastCanStage = false;
			LastCanUnstage = false;
			LastCanCommit = false;
		}

		void shutdown() {
			persistCurrentDraft(true);
			cancelPendingWork();
			WorkspaceRoot = YSSCore::General::YSSURI();
			RepositoryRoot = YSSCore::General::YSSURI();
		}

		void handleWorkspaceRootChanged(const YSSCore::General::YSSURI& workspaceRoot) {
			persistCurrentDraft(true);
			cancelPendingWork();
			q->clearSourceControls();
			WorkspaceRoot = workspaceRoot;
			RepositoryRoot = YSSCore::General::YSSURI();
			if (!workspaceRoot.isValid() || !workspaceRoot.isLocal()) {
				return;
			}
			const QString localPath = workspaceRoot.getLocalPath();
			if (localPath.isEmpty()) {
				return;
			}
			const quint64 generation = Generation;
			QPointer<GitSourceControlProvider> self(q);
			runGit(localPath, { QStringLiteral("rev-parse"), QStringLiteral("--show-toplevel") }, q,
				[self, generation](const CommandResult& result) {
					if (!self || generation != self->d->Generation) {
						return;
					}
					if (!result.isSuccess()) {
						return;
					}
					const QString outputPath = QString::fromUtf8(result.StandardOutput.trimmed());
					if (outputPath.isEmpty()) {
						return;
					}
					QFileInfo rootInfo(outputPath);
					const QString canonicalPath = rootInfo.canonicalFilePath();
					const QString normalizedPath = QDir::fromNativeSeparators(canonicalPath.isEmpty() ? rootInfo.absoluteFilePath() : canonicalPath);
					if (normalizedPath.isEmpty()) {
						return;
					}
					const YSSCore::General::YSSURI repositoryRoot = YSSCore::General::YSSURI::fromLocalPath(normalizedPath);
					if (!repositoryRoot.isValid() || !repositoryRoot.isLocal()) {
						return;
					}
					self->d->attachRepository(repositoryRoot, generation);
				});
		}

		void attachRepository(const YSSCore::General::YSSURI& repositoryRoot, quint64 generation) {
			if (generation != Generation || Control != nullptr) {
				return;
			}
			RepositoryRoot = repositoryRoot;
			YSSCore::SourceControl::SourceControl* control = q->createSourceControl(
				QStringLiteral("git:") + repositoryRoot.getLocalPath(), repositoryRoot);
			if (control == nullptr) {
				return;
			}
			Control = control;
			const QString folderName = repositoryRoot.getFileName();
			control->setDisplayName(folderName.isEmpty() ? repositoryRoot.getLocalPath() : folderName);
			using Capability = YSSCore::SourceControl::SourceControl::Capability;
			control->setCapabilities(Capability::InputBox | Capability::OriginalContent | Capability::History);
			YSSCore::SourceControl::SourceControlInputBox inputBox;
			inputBox.setLabel(QStringLiteral("提交说明"));
			inputBox.setPlaceholder(QStringLiteral("输入提交说明"));
			inputBox.setVisible(true);
			inputBox.setEnabled(true);
			inputBox.setAcceptActionID(ActionCommit);
			inputBox.setText(loadCommitDraft(repositoryRoot.getLocalPath()));
			control->setInputBox(inputBox);
			QObject::connect(control, &YSSCore::SourceControl::SourceControl::inputBoxChanged, q, [this]() {
				updateActions();
				if (Control && RepositoryRoot.isValid()) {
					storeCommitDraft(RepositoryRoot.getLocalPath(), Control->getInputBox().getText());
					if (DraftSaveTimer != nullptr) {
						DraftSaveTimer->start();
					}
				}
			});
			HasHead = false;
			HasStagedChanges = false;
			HasUnstagedChanges = false;
			ActionsInitialized = false;
			LastCanStage = false;
			LastCanUnstage = false;
			LastCanCommit = false;
			updateActions();
			refreshStatus();
		}

		void updateActions() {
			if (!Control) {
				return;
			}
			const bool canStage = HasUnstagedChanges;
			const bool canUnstage = HasStagedChanges;
			const bool canCommit = HasStagedChanges && !Control->getInputBox().getText().trimmed().isEmpty();
			if (ActionsInitialized && canStage == LastCanStage && canUnstage == LastCanUnstage && canCommit == LastCanCommit) {
				return;
			}
			ActionsInitialized = true;
			LastCanStage = canStage;
			LastCanUnstage = canUnstage;
			LastCanCommit = canCommit;

			QList<YSSCore::SourceControl::SourceControlAction> actions;
			auto addAction = [&actions](const QString& id, const QString& label, const QString& toolTip, bool enabled) {
				YSSCore::SourceControl::SourceControlAction action(id, label, QIcon(), enabled);
				action.setToolTip(toolTip);
				actions.append(action);
			};
			addAction(ActionRefresh, QStringLiteral("刷新"), QStringLiteral("重新读取 Git 状态"), true);
			addAction(ActionSync, QStringLiteral("同步"), QStringLiteral("拉取当前分支的上游更新并推送本地提交（git pull --no-edit，然后 git push）"), true);
			addAction(ActionPull, QStringLiteral("拉取"), QStringLiteral("拉取当前分支的上游更新（git pull --no-edit）"), true);
			addAction(ActionPush, QStringLiteral("推送"), QStringLiteral("推送当前分支到上游（git push）"), true);
			addAction(ActionStageAll, QStringLiteral("准备所有更改"), QStringLiteral("将所有更改编入准备提交区"), canStage);
			addAction(ActionUnstageAll, QStringLiteral("取消准备所有更改"), QStringLiteral("将所有更改移出准备提交区"), canUnstage);
			addAction(ActionCommit, QStringLiteral("提交"), QStringLiteral("提交已准备的更改"), canCommit);
			Control->setActions(actions);
		}

		void refreshStatus() {
			if (!Control) {
				return;
			}
			if (RefreshTimer != nullptr && RefreshTimer->isActive()) {
				RefreshTimer->stop();
			}
			if (StatusRunning) {
				RefreshPending = true;
				return;
			}
			StatusRunning = true;
			const quint64 generation = Generation;
			const QString repositoryPath = RepositoryRoot.getLocalPath();
			QPointer<GitSourceControlProvider> self(q);
			runGit(repositoryPath,
				{ QStringLiteral("status"), QStringLiteral("--porcelain=v2"), QStringLiteral("-z"),
				  QStringLiteral("--branch"), QStringLiteral("--untracked-files=all"), QStringLiteral("--find-renames") },
				q, [self, generation](const CommandResult& result) {
					if (!self || generation != self->d->Generation) {
						return;
					}
					GitSourceControlProviderPrivate* data = self->d;
					data->StatusRunning = false;
					if (!data->Control) {
						return;
					}
					if (result.isSuccess()) {
						data->applyStatusOutput(result.StandardOutput);
					}
					else {
						vgWarningF << "Git plugin: git status failed:" << result.errorText();
					}
					if (data->RefreshPending) {
						data->RefreshPending = false;
						data->refreshStatus();
					}
				});
		}

		void applyStatusOutput(const QByteArray& output) {
			if (!Control) {
				return;
			}
			QList<YSSCore::SourceControl::SourceControlResourceState> conflictStates;
			QList<YSSCore::SourceControl::SourceControlResourceState> indexStates;
			QList<YSSCore::SourceControl::SourceControlResourceState> workingStates;
			QList<YSSCore::SourceControl::SourceControlResourceState> untrackedStates;

			const QList<YSSCore::SourceControl::SourceControlAction> stageActions =
				makeResourceActions(ActionStage, QStringLiteral("准备更改"), QStringLiteral("将更改编入准备提交区"));
			const QList<YSSCore::SourceControl::SourceControlAction> conflictActions =
				makeResourceActions(ActionStage, QStringLiteral("标记为已解决"), QStringLiteral("将冲突标记为已解决并编入准备提交区"));
			const QList<YSSCore::SourceControl::SourceControlAction> unstageActions =
				makeResourceActions(ActionUnstage, QStringLiteral("取消准备"), QStringLiteral("将更改移出准备提交区"));

			auto appendState = [this](QList<YSSCore::SourceControl::SourceControlResourceState>& states,
				const QString& path, const QString& originalPath, ChangeType type, bool conflicted,
				const QList<YSSCore::SourceControl::SourceControlAction>& actions) {
					if (path.isEmpty()) {
						return;
					}
					const YSSCore::General::YSSURI uri = RepositoryRoot.resolve(path);
					if (!uri.isValid()) {
						return;
					}
					YSSCore::SourceControl::SourceControlResourceState state(uri, type);
					if (!originalPath.isEmpty()) {
						const YSSCore::General::YSSURI originalUri = RepositoryRoot.resolve(originalPath);
						if (originalUri.isValid()) {
							state.setOriginalUri(originalUri);
						}
					}
					state.setConflicted(conflicted);
					state.setDecoration(makeDecoration(type, conflicted));
					state.setActions(actions);
					states.append(state);
				};

			QString headOid;
			QString headName;
			QString upstream;
			int ahead = 0;
			int behind = 0;
			bool initial = false;
			bool detached = false;

			const QList<QByteArray> tokens = output.split('\0');
			for (int i = 0; i < tokens.size(); ++i) {
				const QByteArray& token = tokens.at(i);
				if (token.isEmpty()) {
					continue;
				}
				if (token.startsWith('#')) {
					QString line = QString::fromUtf8(token);
					if (line.startsWith(QChar('\n'))) {
						line.remove(0, 1);
					}
					while (line.endsWith(QChar('\r'))) {
						line.chop(1);
					}
					if (line.startsWith(QStringLiteral("# branch.oid "))) {
						headOid = line.mid(QStringLiteral("# branch.oid ").size());
						initial = (headOid == QStringLiteral("(initial)"));
					}
					else if (line.startsWith(QStringLiteral("# branch.head "))) {
						headName = line.mid(QStringLiteral("# branch.head ").size());
						detached = (headName == QStringLiteral("(detached)"));
					}
					else if (line.startsWith(QStringLiteral("# branch.upstream "))) {
						upstream = line.mid(QStringLiteral("# branch.upstream ").size());
					}
					else if (line.startsWith(QStringLiteral("# branch.ab "))) {
						const QString ab = line.mid(QStringLiteral("# branch.ab ").size());
						for (const QString& part : ab.split(QChar(' '), Qt::SkipEmptyParts)) {
							if (part.startsWith(QChar('+'))) {
								ahead = part.mid(1).toInt();
							}
							else if (part.startsWith(QChar('-'))) {
								behind = part.mid(1).toInt();
							}
						}
					}
					continue;
				}
				if (token.startsWith("1 ")) {
					const QString line = QString::fromUtf8(token);
					QStringList fields;
					QString path;
					if (!takePorcelainFields(line, 8, fields, path) || fields.size() < 8 || fields.at(1).size() < 2) {
						continue;
					}
					const QChar x = fields.at(1).at(0);
					const QChar y = fields.at(1).at(1);
					ChangeType type = ChangeType::Unknown;
					if (changeTypeFromCode(x, type)) {
						appendState(indexStates, path, QString(), type, false, unstageActions);
					}
					if (changeTypeFromCode(y, type)) {
						appendState(workingStates, path, QString(), type, false, stageActions);
					}
					continue;
				}
				if (token.startsWith("2 ")) {
					const QString line = QString::fromUtf8(token);
					QStringList fields;
					QString path;
					if (!takePorcelainFields(line, 9, fields, path) || fields.size() < 9 || fields.at(1).size() < 2) {
						continue;
					}
					QString originalPath;
					if (i + 1 < tokens.size()) {
						originalPath = QString::fromUtf8(tokens.at(++i));
					}
					const QChar x = fields.at(1).at(0);
					const QChar y = fields.at(1).at(1);
					ChangeType type = ChangeType::Unknown;
					if (changeTypeFromCode(x, type)) {
						appendState(indexStates, path, originalPath, type, false, unstageActions);
					}
					if (changeTypeFromCode(y, type)) {
						appendState(workingStates, path, originalPath, type, false, stageActions);
					}
					continue;
				}
				if (token.startsWith("u ")) {
					const QString line = QString::fromUtf8(token);
					QStringList fields;
					QString path;
					if (!takePorcelainFields(line, 10, fields, path) || fields.size() < 10) {
						continue;
					}
					appendState(conflictStates, path, QString(), ChangeType::Unknown, true, conflictActions);
					continue;
				}
				if (token.startsWith("? ")) {
					const QString path = QString::fromUtf8(token.mid(2));
					appendState(untrackedStates, path, QString(), ChangeType::Untracked, false, stageActions);
					continue;
				}
			}

			QList<YSSCore::SourceControl::SourceControlResourceGroup> groups;
			auto makeGroup = [](const QString& id, const QString& label, const QString& toolTip,
				const QList<YSSCore::SourceControl::SourceControlResourceState>& states,
				const QList<YSSCore::SourceControl::SourceControlAction>& actions) {
					YSSCore::SourceControl::SourceControlResourceGroup group(id, label);
					group.setToolTip(toolTip);
					group.setResourceStates(states);
					group.setActions(actions);
					return group;
				};
			if (!conflictStates.isEmpty()) {
				groups.append(makeGroup(GroupConflict, QStringLiteral("合并冲突"),
					QStringLiteral("需要解决冲突的文件"), conflictStates, {}));
			}
			if (!indexStates.isEmpty()) {
				const QList<YSSCore::SourceControl::SourceControlAction> groupActions =
					makeGroupActions(ActionUnstageAll, QStringLiteral("全部取消准备"), QStringLiteral("将所有已准备的更改移出准备提交区"));
				groups.append(makeGroup(GroupIndex, QStringLiteral("已准备的更改"),
					QStringLiteral("已编入准备提交区的更改"), indexStates, groupActions));
			}
			if (!workingStates.isEmpty()) {
				const QList<YSSCore::SourceControl::SourceControlAction> groupActions =
					makeGroupActions(ActionStageAll, QStringLiteral("全部准备"), QStringLiteral("将所有未准备的更改编入准备提交区"));
				groups.append(makeGroup(GroupWorkingTree, QStringLiteral("未准备的更改"),
					QStringLiteral("工作区中尚未编入准备提交区的更改"), workingStates, groupActions));
			}
			if (!untrackedStates.isEmpty()) {
				const QList<YSSCore::SourceControl::SourceControlAction> groupActions =
					makeGroupActions(ActionStageAll, QStringLiteral("全部准备"), QStringLiteral("将所有未跟踪的文件编入准备提交区"));
				groups.append(makeGroup(GroupUntracked, QStringLiteral("未跟踪的文件"),
					QStringLiteral("尚未被 Git 跟踪的文件"), untrackedStates, groupActions));
			}

			HasHead = !headOid.isEmpty() && !initial;
			HasStagedChanges = !indexStates.isEmpty();
			HasUnstagedChanges = !workingStates.isEmpty() || !untrackedStates.isEmpty() || !conflictStates.isEmpty();
			Control->setResourceGroups(groups);
			updateActions();

			QList<YSSCore::SourceControl::SourceControlStatusItem> statusItems;
			QString branchText;
			QString branchToolTip;
			if (detached) {
				const QString shortOid = headOid.left(7);
				branchText = shortOid.isEmpty() ? QStringLiteral("HEAD") : shortOid;
				branchToolTip = QStringLiteral("分离的 HEAD：%1").arg(shortOid.isEmpty() ? headOid : shortOid);
			}
			else if (!headName.isEmpty()) {
				branchText = headName;
				branchToolTip = initial
					? QStringLiteral("当前分支：%1（尚无提交）").arg(headName)
					: QStringLiteral("当前分支：%1").arg(headName);
			}
			if (!branchText.isEmpty()) {
				statusItems.append(YSSCore::SourceControl::SourceControlStatusItem(
					QStringLiteral("git.branch"), branchText, branchToolTip));
			}
			if (!upstream.isEmpty() && (ahead > 0 || behind > 0)) {
				QStringList parts;
				if (ahead > 0) {
					parts.append(QStringLiteral("↑%1").arg(ahead));
				}
				if (behind > 0) {
					parts.append(QStringLiteral("↓%1").arg(behind));
				}
				QStringList tooltipParts;
				if (ahead > 0) {
					tooltipParts.append(QStringLiteral("领先 %1 个提交").arg(ahead));
				}
				if (behind > 0) {
					tooltipParts.append(QStringLiteral("落后 %1 个提交").arg(behind));
				}
				const QString toolTip = QStringLiteral("相比 %1：%2").arg(upstream, tooltipParts.join(QStringLiteral("，")));
				statusItems.append(YSSCore::SourceControl::SourceControlStatusItem(
					QStringLiteral("git.upstream"), parts.join(QChar(' ')), toolTip));
			}
			Control->setStatusItems(statusItems);
		}

		void enqueueOperation(const Operation& operation) {
			Operations.append(operation);
			startNextOperation();
		}

		void startNextOperation() {
			if (OperationRunning || Operations.isEmpty() || !Control) {
				return;
			}
			const Operation operation = Operations.takeFirst();
			if (!RepositoryRoot.isValid()) {
				Operations.clear();
				return;
			}
			OperationRunning = true;
			const quint64 generation = Generation;
			QStringList arguments;
			QByteArray input;
			switch (operation.Kind) {
			case OperationKind::Stage:
				arguments << QStringLiteral("add") << QStringLiteral("-A") << QStringLiteral("--") << operation.Paths;
				break;
			case OperationKind::StageAll:
				arguments << QStringLiteral("add") << QStringLiteral("-A");
				break;
			case OperationKind::Unstage:
				if (HasHead) {
					arguments << QStringLiteral("reset") << QStringLiteral("-q") << QStringLiteral("HEAD")
						<< QStringLiteral("--") << operation.Paths;
				}
				else {
					arguments << QStringLiteral("rm") << QStringLiteral("--cached") << QStringLiteral("-q")
						<< QStringLiteral("--ignore-unmatch") << QStringLiteral("-r")
						<< QStringLiteral("--") << operation.Paths;
				}
				break;
			case OperationKind::UnstageAll:
				if (HasHead) {
					arguments << QStringLiteral("reset") << QStringLiteral("-q") << QStringLiteral("HEAD");
				}
				else {
					arguments << QStringLiteral("rm") << QStringLiteral("--cached") << QStringLiteral("-q")
						<< QStringLiteral("--ignore-unmatch") << QStringLiteral("-r")
						<< QStringLiteral("--") << QStringLiteral(".");
				}
				break;
			case OperationKind::Commit:
				arguments << QStringLiteral("commit") << QStringLiteral("-F") << QStringLiteral("-");
				input = operation.Message.toUtf8();
				break;
			case OperationKind::Sync:
				if (operation.SyncPullDone) {
					arguments << QStringLiteral("push");
				}
				else {
					arguments << QStringLiteral("pull") << QStringLiteral("--no-edit");
				}
				break;
			case OperationKind::Pull:
				arguments << QStringLiteral("pull") << QStringLiteral("--no-edit");
				break;
			case OperationKind::Push:
				arguments << QStringLiteral("push");
				break;
			}
			const QString repositoryPath = RepositoryRoot.getLocalPath();
			QPointer<GitSourceControlProvider> self(q);
			runGit(repositoryPath, arguments, q,
				[self, generation, operation](const CommandResult& result) {
					if (!self || generation != self->d->Generation) {
						return;
					}
					GitSourceControlProviderPrivate* data = self->d;
					data->OperationRunning = false;
					if (!result.isSuccess()) {
						vgWarningF << "Git plugin:" << data->operationName(operation.Kind)
							<< "failed:" << result.errorText();
					}
					else if (operation.Kind == OperationKind::Commit) {
						data->HasHead = true;
						if (data->Control) {
							data->Control->setInputBoxText(QString());
						}
					}
					else if (operation.Kind == OperationKind::Sync && !operation.SyncPullDone) {
						Operation pushOperation = operation;
						pushOperation.SyncPullDone = true;
						data->Operations.prepend(pushOperation);
					}
					if (!data->Control) {
						data->Operations.clear();
						return;
					}
					if (!data->Operations.isEmpty()) {
						data->startNextOperation();
					}
					else {
						data->refreshStatus();
					}
				}, input);
		}

		bool executeAction(YSSCore::SourceControl::SourceControl* sourceControl, const QString& actionID,
			const QList<YSSCore::SourceControl::SourceControlResourceState>& resources) {
			if (!Control || sourceControl == nullptr || sourceControl != Control) {
				return false;
			}
			if (actionID == ActionRefresh) {
				scheduleRefresh();
				return true;
			}
			if (actionID == ActionSync || actionID == ActionPull || actionID == ActionPush) {
				Operation operation;
				if (actionID == ActionSync) {
					operation.Kind = OperationKind::Sync;
				}
				else if (actionID == ActionPull) {
					operation.Kind = OperationKind::Pull;
				}
				else {
					operation.Kind = OperationKind::Push;
				}
				enqueueOperation(operation);
				return true;
			}
			if (actionID == ActionStageAll) {
				if (!HasUnstagedChanges) {
					return false;
				}
				Operation operation;
				operation.Kind = OperationKind::StageAll;
				enqueueOperation(operation);
				return true;
			}
			if (actionID == ActionUnstageAll) {
				if (!HasStagedChanges) {
					return false;
				}
				Operation operation;
				operation.Kind = OperationKind::UnstageAll;
				enqueueOperation(operation);
				return true;
			}
			if (actionID == ActionStage || actionID == ActionUnstage) {
				QStringList paths;
				QSet<QString> seen;
				for (const YSSCore::SourceControl::SourceControlResourceState& state : resources) {
					auto appendUri = [this, &paths, &seen](const YSSCore::General::YSSURI& uri) {
						if (!uri.isValid() || !uri.isLocal() || !uri.isUnder(RepositoryRoot)) {
							return;
						}
						const QString relative = normalizeRelativePath(uri, RepositoryRoot);
						if (!relative.isEmpty() && !seen.contains(relative)) {
							seen.insert(relative);
							paths.append(relative);
						}
					};
					appendUri(state.getUri());
					if (state.getChangeType() == ChangeType::Renamed && state.hasOriginalUri()) {
						appendUri(state.getOriginalUri());
					}
				}
				if (paths.isEmpty()) {
					return false;
				}
				Operation operation;
				operation.Kind = (actionID == ActionStage) ? OperationKind::Stage : OperationKind::Unstage;
				operation.Paths = paths;
				enqueueOperation(operation);
				return true;
			}
			if (actionID == ActionCommit) {
				const QString message = Control->getInputBox().getText();
				if (!HasStagedChanges || message.trimmed().isEmpty()) {
					return false;
				}
				Operation operation;
				operation.Kind = OperationKind::Commit;
				operation.Message = message;
				enqueueOperation(operation);
				return true;
			}
			return false;
		}

		YSSCore::SourceControl::SourceControlContentReply* requestOriginalContent(
			YSSCore::SourceControl::SourceControl* sourceControl, const YSSCore::General::YSSURI& uri,
			const QString& revisionID) {
			if (!Control || sourceControl == nullptr || sourceControl != Control) {
				return nullptr;
			}
			YSSCore::SourceControl::SourceControlContentReply* reply =
				new YSSCore::SourceControl::SourceControlContentReply(sourceControl);
			if (!uri.isValid() || !uri.isLocal() || !RepositoryRoot.isValid() || !uri.isUnder(RepositoryRoot)
				|| uri == RepositoryRoot) {
				reportContentFailureLater(reply, QStringLiteral("无法读取该路径的原始版本内容"));
				return reply;
			}
			const QString relative = normalizeRelativePath(uri, RepositoryRoot);
			if (relative.isEmpty()) {
				reportContentFailureLater(reply, QStringLiteral("无法读取该路径的原始版本内容"));
				return reply;
			}

			bool treatAsNew = false;
			QString originalRelative;
			for (const YSSCore::SourceControl::SourceControlResourceGroup& group : Control->getResourceGroups()) {
				for (const YSSCore::SourceControl::SourceControlResourceState& state : group.getResourceStates()) {
					if (state.getUri() != uri) {
						continue;
					}
					const ChangeType type = state.getChangeType();
					if (type == ChangeType::Untracked || type == ChangeType::Added) {
						treatAsNew = true;
					}
					if ((type == ChangeType::Renamed || type == ChangeType::Copied)
						&& state.hasOriginalUri() && originalRelative.isEmpty()) {
						const QString candidate = normalizeRelativePath(state.getOriginalUri(), RepositoryRoot);
						if (!candidate.isEmpty()) {
							originalRelative = candidate;
						}
					}
				}
			}

			const QString revision = revisionID.trimmed();
			const QString repositoryPath = RepositoryRoot.getLocalPath();
			if (revision.isEmpty()) {
				if (!HasHead || treatAsNew) {
					reportContentSuccessLater(reply, QByteArray());
					return reply;
				}
				QStringList candidates;
				if (!originalRelative.isEmpty() && originalRelative != relative) {
					candidates.append(originalRelative);
				}
				candidates.append(relative);
				runContentLookup(reply, repositoryPath, QStringLiteral("HEAD"), candidates, 0, true);
				return reply;
			}
			QStringList candidates;
			candidates.append(relative);
			if (!originalRelative.isEmpty() && originalRelative != relative) {
				candidates.append(originalRelative);
			}
			runContentLookup(reply, repositoryPath, revision, candidates, 0, false);
			return reply;
		}

		void runContentLookup(YSSCore::SourceControl::SourceControlContentReply* reply, const QString& repositoryPath,
			const QString& revision, const QStringList& paths, int index, bool emptyIfMissing) {
			QPointer<YSSCore::SourceControl::SourceControlContentReply> guard(reply);
			QPointer<GitSourceControlProvider> self(q);
			const QString spec = revision + QChar(':') + paths.at(index);
			runGit(repositoryPath, { QStringLiteral("cat-file"), QStringLiteral("blob"), spec }, q,
				[self, guard, repositoryPath, revision, paths, index, emptyIfMissing](const CommandResult& result) {
					if (!guard) {
						return;
					}
					if (result.isSuccess()) {
						guard->reportSuccess(result.StandardOutput);
						return;
					}
					const bool missing = isMissingPathError(result);
					if (missing && index + 1 < paths.size()) {
						if (self) {
							self->d->runContentLookup(guard, repositoryPath, revision, paths, index + 1, emptyIfMissing);
						}
						return;
					}
					if (missing && emptyIfMissing) {
						guard->reportSuccess(QByteArray());
						return;
					}
					guard->reportFailure(result.errorText());
				});
		}

		YSSCore::SourceControl::SourceControlHistoryReply* requestHistory(
			YSSCore::SourceControl::SourceControl* sourceControl, const YSSCore::General::YSSURI& uri,
			const QString& fromRevisionID, quint32 maxCount) {
			if (!Control || sourceControl == nullptr || sourceControl != Control) {
				return nullptr;
			}
			YSSCore::SourceControl::SourceControlHistoryReply* reply =
				new YSSCore::SourceControl::SourceControlHistoryReply(sourceControl);
			if (maxCount == 0) {
				reportHistoryFailureLater(reply, QStringLiteral("maxCount 必须大于 0"));
				return reply;
			}
			if (!uri.isValid() || !uri.isLocal() || !RepositoryRoot.isValid() || !uri.isUnder(RepositoryRoot)) {
				reportHistoryFailureLater(reply, QStringLiteral("无法读取该路径的历史记录"));
				return reply;
			}
			const QString fromRevision = fromRevisionID.trimmed();
			if (fromRevision.startsWith(QChar('-'))) {
				reportHistoryFailureLater(reply, QStringLiteral("无效的起始修订标识"));
				return reply;
			}
			const bool isRepositoryRoot = (uri == RepositoryRoot);
			QString relative;
			if (!isRepositoryRoot) {
				relative = normalizeRelativePath(uri, RepositoryRoot);
				if (relative.isEmpty()) {
					reportHistoryFailureLater(reply, QStringLiteral("无法读取该路径的历史记录"));
					return reply;
				}
			}

			const bool follow = !isRepositoryRoot && !QFileInfo(uri.getLocalPath()).isDir();
			const QStringList arguments = buildHistoryArguments(isRepositoryRoot, follow, relative, fromRevision, maxCount);
			const YSSCore::General::YSSURI repositoryRoot = RepositoryRoot;
			const QString repositoryPath = repositoryRoot.getLocalPath();
			QPointer<YSSCore::SourceControl::SourceControlHistoryReply> guard(reply);
			runGit(repositoryPath, arguments, q, [guard, repositoryRoot, maxCount](const CommandResult& result) {
				if (!guard) {
					return;
				}
				if (!result.isSuccess()) {
					guard->reportFailure(result.errorText());
					return;
				}
				QList<YSSCore::SourceControl::SourceControlRevision> revisions;
				bool hasMore = false;
				parseHistoryOutput(result.StandardOutput, repositoryRoot, maxCount, revisions, hasMore);
				guard->reportSuccess(revisions, hasMore);
			});
			return reply;
		}

		QStringList buildHistoryArguments(bool isRepositoryRoot, bool follow, const QString& relative,
			const QString& fromRevision, quint32 maxCount) const {
			QStringList arguments;
			arguments << QStringLiteral("log") << QStringLiteral("-z")
				<< QStringLiteral("--format=") + HistoryFormat
				<< QStringLiteral("--name-only")
				<< QStringLiteral("--max-count=") + QString::number(static_cast<qulonglong>(maxCount) + 1ULL);
			if (follow) {
				arguments << QStringLiteral("--follow");
			}
			if (!fromRevision.isEmpty()) {
				arguments << fromRevision + QStringLiteral("^@");
			}
			if (!isRepositoryRoot) {
				arguments << QStringLiteral("--") << relative;
			}
			return arguments;
		}

		static QString operationName(OperationKind kind) {
			switch (kind) {
			case OperationKind::Stage:
				return QStringLiteral("stage");
			case OperationKind::StageAll:
				return QStringLiteral("stageAll");
			case OperationKind::Unstage:
				return QStringLiteral("unstage");
			case OperationKind::UnstageAll:
				return QStringLiteral("unstageAll");
			case OperationKind::Commit:
				return QStringLiteral("commit");
			case OperationKind::Sync:
				return QStringLiteral("sync");
			case OperationKind::Pull:
				return QStringLiteral("pull");
			case OperationKind::Push:
				return QStringLiteral("push");
			}
			return QStringLiteral("operation");
		}
	};

	GitSourceControlProvider::GitSourceControlProvider(Visindigo::General::Plugin* plugin) :
		YSSCore::SourceControl::SourceControlProvider(QStringLiteral("Git"), QStringLiteral("cn.yxgeneral.sourcecontrol.provider.git"), plugin),
		d(new GitSourceControlProviderPrivate(this, plugin)) {
	}

	GitSourceControlProvider::~GitSourceControlProvider() {
		if (d != nullptr) {
			if (d->RefreshTimer != nullptr) {
				d->RefreshTimer->stop();
			}
			if (d->DraftSaveTimer != nullptr) {
				d->DraftSaveTimer->stop();
			}
			delete d;
			d = nullptr;
		}
	}

	void GitSourceControlProvider::onModuleDisable() {
		if (d != nullptr) {
			d->shutdown();
		}
		YSSCore::SourceControl::SourceControlProvider::onModuleDisable();
	}

	void GitSourceControlProvider::onWorkspaceRootChanged(const YSSCore::General::YSSURI& workspaceRoot) {
		if (d != nullptr) {
			d->handleWorkspaceRootChanged(workspaceRoot);
		}
	}

	bool GitSourceControlProvider::executeAction(YSSCore::SourceControl::SourceControl* sourceControl, const QString& actionID,
		const QList<YSSCore::SourceControl::SourceControlResourceState>& resources) {
		return d != nullptr && d->executeAction(sourceControl, actionID, resources);
	}

	YSSCore::SourceControl::SourceControlContentReply* GitSourceControlProvider::requestOriginalContent(
		YSSCore::SourceControl::SourceControl* sourceControl, const YSSCore::General::YSSURI& uri,
		const QString& revisionID) {
		return d == nullptr ? nullptr : d->requestOriginalContent(sourceControl, uri, revisionID);
	}

	YSSCore::SourceControl::SourceControlHistoryReply* GitSourceControlProvider::requestHistory(
		YSSCore::SourceControl::SourceControl* sourceControl, const YSSCore::General::YSSURI& uri,
		const QString& fromRevisionID, quint32 maxCount) {
		return d == nullptr ? nullptr : d->requestHistory(sourceControl, uri, fromRevisionID, maxCount);
	}
}
