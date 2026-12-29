#include <QtGui/qevent.h>
#include <QtCore/qcoreapplication.h>
#include <QtCore/qjsonvalue.h>
#include <QtCore/qpointer.h>
#include <QtCore/qset.h>
#include <QtCore/qsharedpointer.h>
#include <QtCore/qtimer.h>
#include <QtWidgets/qapplication.h>
#include <QtWidgets/qboxlayout.h>
#include <QtWidgets/qcombobox.h>
#include <QtWidgets/qdialog.h>
#include <QtWidgets/qdialogbuttonbox.h>
#include <QtWidgets/qfiledialog.h>
#include <QtWidgets/qlabel.h>
#include <QtWidgets/qmessagebox.h>
#include <QtWidgets/qpushbutton.h>
#include <QtWidgets/qsplitter.h>
#include <Editor/EditorPlugin.h>
#include <Editor/CodeDiff.h>
#include <Editor/FileServer.h>
#include <Editor/FileServerManager.h>
#include <Editor/TextEdit.h>
#include <Editor/VirtualFilePath.h>
#include <General/Plugin.h>
#include <General/PluginManager.h>
#include <General/TranslationHost.h>
#include <General/VIApplication.h>
#include <General/YSSLogger.h>
#include <General/YSSProject.h>
#include <General/YSSUnifiedFileSystem.h>
#include <SourceControl/SourceControl.h>
#include <SourceControl/SourceControlManager.h>
#include <Utility/ColorTool.h>
#include <Utility/FileUtility.h>
#include <Utility/JsonConfig.h>
#include <Utility/StringUtility.h>
#include <Widgets/DesktopHacker.h>
#include <Widgets/ThemeManager.h>
#include "Editor/MainEditor/BottomInfoWidget.h"
#include "Editor/MainEditor/DebugServerRouter.h"
#include "Editor/MainEditor/FileEditWidgetArea.h"
#include "Editor/MainEditor/FileTypeOpenWith.h"
#include "Editor/MainEditor/MainWin.h"
#include "Editor/MainEditor/MainWinMenu.h"
#include "Editor/MainEditor/MessageCenter.h"
#include "Editor/MainEditor/private/StackComponents_p.h"
#include "Editor/MainEditor/ResourceBrowser.h"
#include "Editor/MainEditor/SimpleFileDialog.h"
#include "Editor/MainEditor/TreeLayoutWidget.h"
#include "Editor/NewFilePage/NewFileWin.h"
#include "Editor/ProjectPage/ProjectWin.h"

VI_DECLARE_LOGGER(StartupProbe, YSSStartupProbe, YSS);

namespace YSS::Editor {
	MainWin* MainWin::Instance = nullptr;

	// 项目重载会先关掉唯一的主窗口，再异步加载并重建窗口。Qt 默认在最后一个可见窗口
	// 关闭时退出进程，这里临时关掉该行为；新窗口显示（或退回项目页）后恢复原设置。
	static bool ProjectReloadKeepAlive = false;
	static bool ProjectReloadSavedQuitOnLastWindowClosed = true;
	// 重载是异步的，读取一直不返回时必须自己收场，不能让程序停在无窗口状态。
	static constexpr int ProjectReloadTimeoutMS = 30000;

	// 与 Qt 的判定口径保持一致：提示条、弹出菜单不算，隐藏窗口不算，
	// 有 owner 的次要窗口（对话框）也不算。
	static bool HasVisibleTopLevelWindow() {
		const QWidgetList widgets = QApplication::topLevelWidgets();
		for (QWidget* widget : widgets) {
			if (not widget->isVisible()) {
				continue;
			}
			const Qt::WindowType type = widget->windowType();
			if (type == Qt::ToolTip or type == Qt::Popup) {
				continue;
			}
			if (widget->parentWidget() != nullptr) {
				continue;
			}
			return true;
		}
		return false;
	}

	/*
		Qt 只在窗口处理 Close 事件的那一刻判断“最后一个窗口是否已关闭”，
		重新打开 quitOnLastWindowClosed 时不会补判。重载期间这个开关被关掉了，
		所以重载失败、超时以及关窗流程结束后一旦没有窗口，就得自己补一次判断，
		否则进程会留在没有窗口的空转状态。
	*/
	static void QuitIfNoWindowLeft() {
		if (not QApplication::quitOnLastWindowClosed()) {
			return;
		}
		if (HasVisibleTopLevelWindow()) {
			return;
		}
		QCoreApplication::quit();
	}

	// 关窗流程里窗口还没有真正隐藏，必须等这一轮事件处理完再判断。
	static void ScheduleQuitCheckIfNoWindowLeft() {
		QTimer::singleShot(0, qApp, []() { QuitIfNoWindowLeft(); });
	}

	static void SetProjectReloadKeepAlive(bool enable) {
		if (enable) {
			if (ProjectReloadKeepAlive) {
				return;
			}
			ProjectReloadSavedQuitOnLastWindowClosed = QApplication::quitOnLastWindowClosed();
			QApplication::setQuitOnLastWindowClosed(false);
			ProjectReloadKeepAlive = true;
			return;
		}
		if (!ProjectReloadKeepAlive) {
			return;
		}
		QApplication::setQuitOnLastWindowClosed(ProjectReloadSavedQuitOnLastWindowClosed);
		ProjectReloadKeepAlive = false;
		// 重载以失败或超时收场时没有新窗口，这里补一次退出判断。
		ScheduleQuitCheckIfNoWindowLeft();
	}

	/*
		「指定打开方式重新打开」的弹窗。

		只要用户在这里选过一次，这个文件就会有明确的打开方式记录，因此还需要一个
		显式的入口把记录清掉——「重新按默认方式打开」。该按钮在没有记录时置灰，
		避免让人误以为当前打开方式受记录影响。
	*/
	namespace {
	class ReopenWithDialog : public QDialog {
	public:
		enum Choice {
			Canceled,
			UseServer,
			ResetToDefault
		};
	private:
		QComboBox* ServerCombo = nullptr;
		Choice Result = Canceled;
	public:
		ReopenWithDialog(const QString& fileName, const QStringList& items, int currentIndex,
			bool hasPreference, QWidget* parent) : QDialog(parent) {
			setWindowTitle(VITRL("YSS::stackTag.reopenWith"));
			QLabel* label = new QLabel(VITRL("YSS::stackTag.reopenWithDescription").arg(fileName), this);
			label->setWordWrap(true);
			ServerCombo = new QComboBox(this);
			ServerCombo->addItems(items);
			if (currentIndex >= 0 and currentIndex < ServerCombo->count()) {
				ServerCombo->setCurrentIndex(currentIndex);
			}
			QPushButton* resetButton = new QPushButton(VITRL("YSS::stackTag.reopenWithReset"), this);
			resetButton->setEnabled(hasPreference);
			QDialogButtonBox* buttonBox = new QDialogButtonBox(
				QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);

			QHBoxLayout* buttonLayout = new QHBoxLayout();
			buttonLayout->setContentsMargins(0, 0, 0, 0);
			buttonLayout->addWidget(resetButton);
			buttonLayout->addStretch();
			buttonLayout->addWidget(buttonBox);

			QVBoxLayout* layout = new QVBoxLayout(this);
			layout->setContentsMargins(12, 12, 12, 12);
			layout->setSpacing(8);
			layout->addWidget(label);
			layout->addWidget(ServerCombo);
			layout->addLayout(buttonLayout);
			setMinimumWidth(360);

			connect(buttonBox, &QDialogButtonBox::accepted, this, [this]() {
				Result = UseServer;
				accept();
				});
			connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
			connect(resetButton, &QPushButton::clicked, this, [this]() {
				Result = ResetToDefault;
				accept();
				});
		}
		Choice getChoice() const {
			return Result;
		}
		int getSelectedIndex() const {
			return ServerCombo->currentIndex();
		}
	};
	}

	MainWin* MainWin::getInstance() {
		return Instance;
	}

	MainWin::MainWin() :QFrame() {
		StartupProbeTimer.start();
		YSSStartupProbe->debug() << "MainWin construction started";
		Instance = this;
		this->setWindowIcon(QIcon(":/resource/cn.yxgeneral.yayinstorystudio/icon.png"));
		this->setWindowTitle(YSSCore::General::YSSProject::getCurrentProject()->getProjectName()+" - Yayin Story Studio");
		this->setMinimumSize(800, 600);

		MainLayout = new QVBoxLayout(this);
		MainLayout->setContentsMargins(0, 0, 0, 0);
		MainLayout->setSpacing(0);

		Menu = new MainWinMenu(this);
		this->setMenuShortcutTips();
		MainLayout->addWidget(Menu);

		CentralWidget = new QWidget(this);
		MainLayout->addWidget(CentralWidget);

		Layout = new QHBoxLayout(CentralWidget);
		Layout->setContentsMargins(10, 0, 10, 0);
		
		TreeLayout = new TreeLayoutWidget(CentralWidget);
		TreeLayout->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
		Layout->addWidget(TreeLayout);

		BottomFrame = new BottomInfoWidget(this);
		BottomFrame->setFixedHeight(30);
		BottomFrame->setGitInfoEnable(false);
		MainLayout->addWidget(BottomFrame);
		auto updateSourceControlInfo = [this]() { updateSourceControlStatus(); };
		connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::providerRegistered, this, updateSourceControlInfo);
		connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::providerUnregistered, this, updateSourceControlInfo);
		connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::workspaceRootChanged, this, updateSourceControlInfo);
		connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::sourceControlAdded, this, updateSourceControlInfo);
		connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::sourceControlRemoved, this, updateSourceControlInfo);
		connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::sourceControlRepositoryStatusChanged, this, updateSourceControlInfo);
		connect(MessageCenter::getInstance(), &MessageCenter::messageCountChanged, this, [this]() {
			BottomFrame->displayFileMessageCount(MessageCenter::getInstance()->getMessageCount());
			});
		// 当前编辑器由文件服务管理器统一维护，界面层只跟随它的信号刷新。
		connect(YSSFSM, &YSSCore::Editor::FileServerManager::currentFileEditWidgetChangedNotTool,
			MessageCenter::getInstance(), &MessageCenter::onCurrentFileEditWidgetChanged);
		connect(YSSFSM, &YSSCore::Editor::FileServerManager::currentFileEditWidgetChanged, this,
			[](YSSCore::Editor::FileEditWidget* widget) {
				// 当前文件要在资源浏览器里跟着选中（虚拟文件不在资源浏览器里，跳过）。
				if (widget == nullptr || widget->getUri().isVirtual()) {
					return;
				}
				if (auto browser = ResourceBrowser::getInstance()) {
					browser->setCurrentSelected(widget->getUri());
				}
			});
		connect(YSSFSM, &YSSCore::Editor::FileServerManager::currentFileEditWidgetChangedNotTool, this,
			[this](YSSCore::Editor::FileEditWidget* widget) {
				if (widget == nullptr) {
					BottomFrame->setEditorInfoEnable(false);
					return;
				}
				auto textEdit = qobject_cast<YSSCore::Editor::TextEdit*>(widget);
				if (textEdit) {
					BottomFrame->displayEditorInfo(textEdit->getTextCursor());
					BottomFrame->setEditorInfoEnable(true);
				}
				else {
					BottomFrame->setEditorInfoEnable(false);
				}
			});
		// 项目侧另存一份"最后一个非工具焦点文件"，供插件（如调试器）读取。
		// 只跟随 FileServerManager 的 NotTool 语义，不改变原有 FocusedFile 的写入规则。
		connect(YSSFSM, &YSSCore::Editor::FileServerManager::currentFileEditWidgetChangedNotTool, this,
			[](YSSCore::Editor::FileEditWidget* widget) {
				if (YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject()) {
					project->setFocusedFileNotTool(widget ? widget->getUri() : YSSCore::General::YSSURI());
				}
			});
		connect(YSSFSM, &YSSCore::Editor::FileServerManager::fileOpened, this, &MainWin::onFileEditOpened);

		initTreeLayout();
		YSSStartupProbe->debug() << "initTreeLayout finished, elapsed(ms):" << StartupProbeTimer.elapsed();

		connect(YSSDSR, &DebugServerRouter::actionStarted, this, [this](YSSCore::Editor::DebugServer::DebugAction action) {
			BottomFrame->displayDebugInfo(action, QString());
			});
		connect(YSSDSR, &DebugServerRouter::actionPercent, this, [this](YSSCore::Editor::DebugServer::DebugAction action, qint32 finished, qint32 total) {
			BottomFrame->displayDebugProgress(action, finished, total);
			});
		connect(YSSDSR, &DebugServerRouter::actionMessage, this, [this](YSSCore::Editor::DebugServer::DebugAction action, const QString& message) {
			BottomFrame->displayDebugInfo(action, message);
			});
		connect(YSSDSR, &DebugServerRouter::actionFinished, this, [this](YSSCore::Editor::DebugServer::DebugAction action, bool success) {
			BottomFrame->clearDebugInfo();
			BottomFrame->clearDebugProgress();
			});

		setColorfulEnable(true);
		onThemeChanged();

		qint64 width = VIApp->getMainPlugin()->getPluginConfig()->getInt("Window.Editor.Width");
		qint64 height = VIApp->getMainPlugin()->getPluginConfig()->getInt("Window.Editor.Height");
		this->resize(width, height);
		if (VIApp->getMainPlugin()->getPluginConfig()->getBool("Window.Editor.Maximized")) {
			this->showMaximized();
		}

		connect(YSSFSM, &YSSCore::Editor::FileServerManager::fileClosed, this, [this](const YSSCore::General::YSSURI& uri) {
			unwatchFileForExternalChange(uri);
			if (auto* current = FileEditWidgetArea::getCurrentFocusedWidget(); current && current->getUri() == uri) {
				FileEditWidgetArea::setCurrentFocusedWidget(FileEditWidgetArea::getCurrentArea(), nullptr);
			}
			// FileServerManager 对"最后一个非工具焦点编辑器"的关闭是静默清除的，
			// 项目侧记录需要在这里同步清掉。
			if (YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject()) {
				if (project->getFocusedFileNotTool() == uri) {
					project->setFocusedFileNotTool(YSSCore::General::YSSURI());
				}
			}
			});
		connect(YSSFSM, &YSSCore::Editor::FileServerManager::fileRenamed, this,
			[this](const YSSCore::General::YSSURI& rawUri, const YSSCore::General::YSSURI& changedUri) {
				// 改名后旧路径不再存在，监听要跟着换到新身份上。
				unwatchFileForExternalChange(rawUri);
				watchFileForExternalChange(changedUri);
				if (YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject()) {
					if (project->getFocusedFileNotTool() == rawUri) {
						project->setFocusedFileNotTool(changedUri);
					}
				}
			});
		// 外部改动监视：1 秒内没有新的改动才集中询问，避免一次保存触发一串提示。
		ExternalChangeTimer = new QTimer(this);
		ExternalChangeTimer->setSingleShot(true);
		ExternalChangeTimer->setInterval(1000);
		connect(ExternalChangeTimer, &QTimer::timeout, this, &MainWin::processExternalChangeQueue);
		connect(YSSCore::General::YSSUnifiedFileSystem::getInstance(),
			&YSSCore::General::YSSUnifiedFileSystem::fileChanged, this, &MainWin::onWatchedFileChanged);
		// 项目文件从窗口存在开始就一直被监视，直到窗口关闭。
		watchFileForExternalChange(YSSCore::General::YSSProject::getCurrentProject()->getProjectPath());
		connect(YSSFSM, &YSSCore::Editor::FileServerManager::focusOnFile, this,
			[](const YSSCore::General::YSSURI& uri, qint32 lineNumber, qint32 column) {
				// 文件可能被拖到任意区域，因此按 URI 找到持有它的区域再切换。
				for (FileEditWidgetArea* area : FileEditWidgetArea::getAllAreas()) {
					if (area->containsWidget(uri)) {
						area->setCurrentWidget(uri, lineNumber, column);
						return;
					}
				}
			});
		this->CentralWidget->resize(this->width(), this->height() - Menu->height());

		RenameDlg = new RenameDialog();
		RenameDlg->hide();
		
		connect(RenameDlg, &RenameDialog::renameConfirmed, this,
			[this](const YSSCore::General::YSSURI& oldUri, const YSSCore::General::YSSURI& newUri, bool isDirectory) {
				YSSCore::Editor::FileEditWidget* editor = isDirectory ? nullptr : YSSFSM->getFileEditWidget(oldUri);
				if (!isDirectory && editor == nullptr) {
					yWarningF << "Rename requested for a file that is not open:" << oldUri.toString();
					return;
				}
				if (YSSFSM->getFileEditWidget(newUri) != nullptr) {
					// 目标路径已经有一个编辑器打开着，改名后两个编辑器会抢同一个索引。
					QMessageBox::warning(this, VITRL("YSS::editor.renameDialog.title"),
						VITRL("YSS::editor.renameDialog.warning.exists"), QMessageBox::Ok);
					return;
				}
				// 重命名交给统一文件系统，本机与 SSH 走同一套逻辑；编辑器只负责跟着换 URI。
				YSSCore::General::YSSFileSystemReply* reply =
					YSSCore::General::YSSUnifiedFileSystem::getInstance()->rename(oldUri, newUri);
				if (reply == nullptr) {
					QMessageBox::warning(this, VITRL("YSS::editor.renameDialog.title"),
						VITRL("YSS::editor.renameDialog.warning.failed").arg(newUri.toString()), QMessageBox::Ok);
					return;
				}
				QPointer<YSSCore::Editor::FileEditWidget> guard(editor);
				connect(reply, &YSSCore::General::YSSFileSystemReply::succeeded, this,
					[this, guard, oldUri, newUri, isDirectory]() {
						if (isDirectory) {
							// 目录改名：把该目录下所有已打开的编辑器一起搬到新位置。
							const QList<YSSCore::Editor::FileEditWidget*> widgets = YSSFSM->getAllFileEditWidgets();
							for (YSSCore::Editor::FileEditWidget* widget : widgets) {
								const QString relative = widget->getUri().relativePathTo(oldUri);
								if (relative.isEmpty()) {
									continue;
								}
								if (!widget->applyRename(newUri.resolve(relative))) {
									yWarningF << "Editor could not follow the renamed directory:"
										<< widget->getUri().toString();
								}
							}
						}
						// 请求期间编辑器可能已经被关掉。
						else if (!guard.isNull() && guard->getUri() != newUri
							&& not guard->applyRename(newUri)) {
							yWarningF << "The file was renamed but its editor could not follow:" << newUri.toString();
						}
						if (auto browser = ResourceBrowser::getInstance()) {
							browser->refresh();
						}
					});
				connect(reply, &YSSCore::General::YSSFileSystemReply::failed, this,
					[this, oldUri, newUri](const YSSCore::General::YSSFileError& error) {
						yWarningF << "Failed to rename" << oldUri.toString() << "to" << newUri.toString()
							<< error.toString();
						if (error.getType() == YSSCore::General::YSSFileError::ErrorType::AlreadyExists) {
							QMessageBox::warning(this, VITRL("YSS::editor.renameDialog.title"),
								VITRL("YSS::editor.renameDialog.warning.exists"), QMessageBox::Ok);
						}
						else {
							QMessageBox::warning(this, VITRL("YSS::editor.renameDialog.title"),
								VITRL("YSS::editor.renameDialog.warning.failed").arg(newUri.toString()), QMessageBox::Ok);
						}
					});
			});

		// 资源浏览器通常是后打开的虚拟文件；已经有实例时在这里补上连接，构造顺序反过来时由它自己连。
		if (auto browser = ResourceBrowser::getInstance()) {
			connect(browser, &ResourceBrowser::renameRequested, this, &MainWin::showRenameDialog,
				Qt::UniqueConnection);
		}

		connect(BottomFrame, &BottomInfoWidget::requestStatistic, this, [this]() {
			auto currentEditWidget = YSSFSM->getCurrentFocusedFileEditWidgetNotTool();
			if (not currentEditWidget) {
				return;
			}
			auto textEdit = qobject_cast<YSSCore::Editor::TextEdit*>(currentEditWidget);
			QMessageBox box(this);
			box.setIcon(QMessageBox::NoIcon); // 不显示程序 Logo
			if (textEdit) {
				const QString fileName = QFileInfo(currentEditWidget->getFilePath()).fileName();
				box.setWindowTitle(VITRL("YSS::editor.bottomInfoWidget.statistic.titleWithName").arg(fileName));
				auto stat = Visindigo::Utility::StringUtility::getStatistic(textEdit->getPlainText());
				QString message;
				message += VITRL("YSS::editor.bottomInfoWidget.statistic.wordCount").arg(stat.WordCount) + "\n";
				message += VITRL("YSS::editor.bottomInfoWidget.statistic.charCountIncludeWhitespace").arg(stat.CharCountIncludeWhitespace) + "\n";
				message += VITRL("YSS::editor.bottomInfoWidget.statistic.charCountExcludeWhitespace").arg(stat.CharCountExcludeWhitespace) + "\n";
				message += VITRL("YSS::editor.bottomInfoWidget.statistic.cjkvCharCount").arg(stat.CJKVCharCount) + "\n";
				message += VITRL("YSS::editor.bottomInfoWidget.statistic.nonCJKVCharCount").arg(stat.NonCJKVCharCount) + "\n";
				message += VITRL("YSS::editor.bottomInfoWidget.statistic.paragraphCount").arg(stat.ParagraphCount);
				box.setText(message);
			}
			else {
				box.setWindowTitle(VITRL("YSS::editor.bottomInfoWidget.statistic.title"));
				box.setText(VITRL("YSS::editor.bottomInfoWidget.statistic.noEditor"));
			}
			box.exec();
			});


		YSSCore::SourceControl::SourceControlManager::getInstance()->setWorkspaceRoot(
			YSSCore::General::YSSProject::getCurrentProject()->getProjectFolder());
		for (Visindigo::General::Plugin* plugin : VIPLM->getEnabledPlugins()) {
			if (plugin->getPluginExtensionID() == YSSPluginTypeID) {
				YSSCore::Editor::EditorPlugin* editorPlugin = dynamic_cast<YSSCore::Editor::EditorPlugin*>(plugin);
				if (editorPlugin) {
					QElapsedTimer pluginTimer;
					pluginTimer.start();
					editorPlugin->onProjectOpen(YSSCore::General::YSSProject::getCurrentProject());
					YSSStartupProbe->debug() << "onProjectOpen finished, plugin:"
						<< plugin->getPluginID() << "elapsed(ms):" << pluginTimer.elapsed()
						<< "total(ms):" << StartupProbeTimer.elapsed();
				}
			}
		}
		YSSStartupProbe->debug() << "synchronous project initialization finished, elapsed(ms):"
			<< StartupProbeTimer.elapsed();

		YSSCore::General::YSSProject::getCurrentProject()->refreshLastModifyTime();
		YSSCore::General::YSSProject::getCurrentProject()->saveProject();
		YSSCore::General::YSSProject* currentProject = YSSCore::General::YSSProject::getCurrentProject();
		QMap<QString, QList<YSSCore::General::YSSURI>> openedFilesInArea = currentProject->getEditorOpenedFilesInArea();
		const YSSCore::General::YSSURI focusedFile = currentProject->getFocusedFile();
		const QString focusedAreaID = currentProject->getFileAreaID(focusedFile);
		// The focused file may live in a non-main area (e.g. a split window).
		// 只有确实能定位到所在区域时才启动恢复保护；目标文件可能是异步读取的真实文件，
		// 要等它真正打开后 isRestoreOpen 分支才能把页签和焦点切回去。
		if (focusedFile.isValid() and FileEditWidgetArea::getAreaByID(focusedAreaID)) {
			RestoreFocusInProgress = true;
			RestoreFocusUri = focusedFile;
			RestoreFocusAreaID = focusedAreaID;
			for (const auto& files : openedFilesInArea) {
				for (const YSSCore::General::YSSURI& fileUri : files) {
					PendingRestoreOpenKeys.insert(fileUri.toString());
				}
			}
		}
		QMap<QString, QList<YSSCore::General::YSSURI>> stillOKFilesInArea;
		for (auto areaID : openedFilesInArea.keys()) {
			QList<YSSCore::General::YSSURI> stillOKFiles;
			for (const YSSCore::General::YSSURI& fileUri : openedFilesInArea[areaID]) {
				bool okToOpen = FileTypeOpenWith::openFile(fileUri);
				YSSStartupProbe->debug() << "restore file request:" << fileUri.toString()
					<< "accepted:" << okToOpen << "elapsed(ms):" << StartupProbeTimer.elapsed();
				if (okToOpen) {
					stillOKFiles.append(fileUri);
				}
				else {
					PendingRestoreOpenKeys.remove(fileUri.toString());
				}
			}
			if (not stillOKFiles.isEmpty()) {
				stillOKFilesInArea[areaID] = stillOKFiles;
			}
		}
		currentProject->setEditorOpenedFilesInArea(stillOKFilesInArea);
		if (RestoreFocusInProgress) {
			if (RestoreFocusApplied) {
				restoreFocusedWidget();
			}
			if (PendingRestoreOpenKeys.isEmpty()) {
				finishRestoreFocus();
			}
		}
		saveProject();
		YSSStartupProbe->debug() << "MainWin construction finished, elapsed(ms):"
			<< StartupProbeTimer.elapsed();
	}

	MainWin::~MainWin() {
		// RenameDlg 没有父对象，deleteLater 依赖事件循环继续运行；进程退出路径上循环随时会停，
		// 所以这里同步销毁，保证它一定被释放。
		delete RenameDlg;
		RenameDlg = nullptr;
		// 项目重载时旧窗口的 deleteLater 可能晚于新窗口创建，只有确实指向自己时才清空。
		if (Instance == this) {
			Instance = nullptr;
		}
	}

	// 在树形布局中查找直接包含 \a area 的布局，并把该区域在其中的下标写入 \a index。
	static TreeLayoutWidget* FindLayoutOfArea(TreeLayoutWidget* layout, FileEditWidgetArea* area, int& index) {
		for (int i = 0; i < layout->getChildCount(); i++) {
			if (layout->getFileEditAreaAt(i) == area) {
				index = i;
				return layout;
			}
			if (TreeLayoutWidget* childLayout = layout->getLayoutAt(i)) {
				if (TreeLayoutWidget* found = FindLayoutOfArea(childLayout, area, index)) {
					return found;
				}
			}
		}
		return nullptr;
	}

	static bool hasLayoutArea(const Visindigo::Utility::JsonConfig& layoutConfig) {
		for (const auto& child : layoutConfig.getArray("children")) {
			if (child.getString("type") == "layout") {
				if (hasLayoutArea(child)) {
					return true;
				}
			}
			else {
				return true;
			}
		}
		return false;
	}

	// 在主区域的左侧或下侧就地创建一个新的副区域并返回它，创建失败时返回 nullptr。
	static FileEditWidgetArea* CreateSubAreaBesideMainArea() {
		FileEditWidgetArea* mainArea = FileEditWidgetArea::getMainArea();
		if (not mainArea) {
			return nullptr;
		}
		for (TreeLayoutWidget* topLevel : TreeLayoutWidget::getAllTopLevelLayouts()) {
			int index = -1;
			TreeLayoutWidget* host = FindLayoutOfArea(topLevel, mainArea, index);
			if (not host) {
				continue;
			}
			// 包裹主区域的新子布局方向与父布局相反：父布局为竖直方向时新布局为水平方向，
			// 新区域落在主区域左侧；父布局为水平方向时新区域落在主区域下侧。
			bool newFirst = (host->getOrientation() == Qt::Vertical);
			TreeLayoutWidget* newLayout = host->replaceFileEditAt(index, nullptr, newFirst);
			if (not newLayout) {
				continue;
			}
			return newLayout->getFileEditAreaAt(newFirst ? 0 : 1);
		}
		return nullptr;
	}

	// 按首选方向给副区域打分；分数越高越合适，-1 表示该区域不符合首选方向。
	static int scoreAreaForPreferredOrientation(FileEditWidgetArea* area,
		YSSCore::Editor::FileServer::PreferredOrientation preferred, bool geometryReady) {
		if (not geometryReady or area->width() <= 0 or area->height() <= 0) {
			return 0;
		}
		const double w = area->width();
		const double h = area->height();
		const bool tall = h > w;
		const bool wide = w > h;
		switch (preferred) {
		case YSSCore::Editor::FileServer::PreferredOrientation::Any:
			return 0;
		case YSSCore::Editor::FileServer::PreferredOrientation::Vertical:
			return tall ? 2 : -1;
		case YSSCore::Editor::FileServer::PreferredOrientation::Vertical_Wide:
			if (not tall) {
				return -1;
			}
			return (h / w < 2.0) ? 2 : 1;
		case YSSCore::Editor::FileServer::PreferredOrientation::Vertical_Narrow:
			if (not tall) {
				return -1;
			}
			return (h / w > 2.0) ? 2 : 1;
		case YSSCore::Editor::FileServer::PreferredOrientation::Horizontal:
			return wide ? 2 : -1;
		case YSSCore::Editor::FileServer::PreferredOrientation::Horizontal_Wide:
			if (not wide) {
				return -1;
			}
			return (w / h < 2.0) ? 2 : 1;
		case YSSCore::Editor::FileServer::PreferredOrientation::Horizontal_Narrow:
			if (not wide) {
				return -1;
			}
			return (w / h > 2.0) ? 2 : 1;
		default:
			return 0;
		}
	}

	YSS::Editor::FileEditWidgetArea* MainWin::selectFileEditWidgetAreaForNewFile(YSSCore::Editor::FileEditWidget* widget) {
		const YSSCore::General::YSSURI fileUri = widget->getUri();
		const QString filePath = widget->getFilePath();
		YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject();
		// 项目中已记录了此文件所在的区域（例如上次退出时未关闭的文件），直接回到原区域。
		if (project) {
			QString recordedAreaID = project->getFileAreaID(fileUri);
			if (not recordedAreaID.isEmpty()) {
				if (FileEditWidgetArea* recordedArea = FileEditWidgetArea::getAreaByID(recordedAreaID)) {
					yDebug << "File opened in recorded area: " << recordedAreaID << " file: " << filePath;
					return recordedArea;
				}
			}
		}

		FileEditWidgetArea* mainArea = FileEditWidgetArea::getMainArea();
		yDebug << "Main area id" << (mainArea ? mainArea->getAreaID() : QString("none"));
		YSSCore::Editor::FileServer* sourceServer = YSSFSM->getFileEditWidgetSourceServer(widget);

		// 不作为工具的文件永远直接安排在主区域，且不考虑用户当前聚焦在哪个区域。
		if (not sourceServer or not sourceServer->isListAsTool()) {
			if (mainArea) {
				yDebug << "File opened as document, arrange in main area: " << filePath;
				return mainArea;
			}
		}
		else {
			// 作为工具的文件永远不安排在主区域，而是从副区域中选择一个与首选方向最匹配的区域。
			using PreferredOrientation = YSSCore::Editor::FileServer::PreferredOrientation;
			PreferredOrientation preferred = sourceServer->getPreferredOrientation();
			// 界面尚未真正显示时，各区域还没有可用的宽高，无法判断方向。此时一律按“任意区域”
			// 处理，避免程序启动、去恢复默认布局时误判长宽比而多创建一个副区域。
			bool geometryReady = this->isVisible();

			FileEditWidgetArea* best = nullptr;
			int bestScore = -1;
			for (FileEditWidgetArea* area : FileEditWidgetArea::getAllAreas()) {
				if (area == mainArea) {
					continue; // 工具永远不安排在主区域。
				}
				int score = scoreAreaForPreferredOrientation(area, preferred, geometryReady);
				if (score < 0) {
					continue;
				}
				if (score > bestScore) {
					best = area;
					bestScore = score;
				}
				else if (score == bestScore and area == FileEditWidgetArea::getCurrentArea()) {
					// 同等条件下优先使用用户最后聚焦的那个副区域。
					best = area;
				}
			}
			if (best) {
				yDebug << "Tool file arranged in area: " << best->getAreaID() << " file: " << filePath;
				return best;
			}
			// 不存在合适的副区域，在主区域的左侧或下侧创建一个新的副区域来安排它。
			if (FileEditWidgetArea* newArea = CreateSubAreaBesideMainArea()) {
				yDebug << "Tool file arranged in new area: " << newArea->getAreaID() << " file: " << filePath;
				return newArea;
			}
		}

		// 兜底：最后聚焦的区域 -> 编号最小且不是主区域的区域 -> 主区域。
		yDebug << "Fallback area for file: " << filePath;
		if (FileEditWidgetArea* currentArea = FileEditWidgetArea::getCurrentArea()) {
			return currentArea;
		}
		for (FileEditWidgetArea* area : FileEditWidgetArea::getAllAreas()) {
			if (area != mainArea) {
				return area;
			}
		}
		return mainArea;
	}

	void MainWin::onFileEditOpened(const YSSCore::General::YSSURI& uri) {
		YSSStartupProbe->debug() << "file opened:" << uri.toString()
			<< "elapsed(ms):" << StartupProbeTimer.elapsed();
		watchFileForExternalChange(uri);
		auto widget = YSSFSM->getFileEditWidget(uri);
		if (not widget) {
			return;
		}

		if (auto sourceServer = YSSFSM->getFileEditWidgetSourceServer(widget)) {
			if (sourceServer->isListAsTool()) {
				Menu->syncPluginToolMenu();
			}
		}
		const bool isRestoreOpen = PendingRestoreOpenKeys.remove(uri.toString());
		FileEditWidgetArea* area = nullptr;
		for (auto candidate : FileEditWidgetArea::getAllAreas()) {
			if (candidate->containsWidget(uri)) {
				area = candidate;
				break;
			}
		}
		if (area == nullptr) {
			area = selectFileEditWidgetAreaForNewFile(widget);
		}
		if (area == nullptr) {
			return;
		}
		area->addWidget(widget);
		if (isRestoreOpen) {
			handleRestoredFileOpened(area, widget, uri);
			if (RestoreFocusInProgress and PendingRestoreOpenKeys.isEmpty()) {
				finishRestoreFocus();
			}
		}
		else {
			if (RestoreFocusInProgress) {
				// 恢复期间用户或插件主动打开了文件：以这次操作为准，后续恢复文件不再改焦点。
				RestoreFocusAborted = true;
				RestoreFocusApplied = false;
				RestoreFocusUri = YSSCore::General::YSSURI();
			}
			FileEditWidgetArea::setCurrentFocusedWidget(area, widget);
		}
	}

	void MainWin::handleRestoredFileOpened(FileEditWidgetArea* area, YSSCore::Editor::FileEditWidget* widget, const YSSCore::General::YSSURI& uri) {
		if (not RestoreFocusInProgress) {
			FileEditWidgetArea::setCurrentFocusedWidget(area, widget);
			return;
		}
		if (RestoreFocusAborted) {
			return;
		}
		if (uri == RestoreFocusUri) {
			RestoreFocusApplied = true;
			restoreFocusedWidget();
			return;
		}
		if (RestoreFocusApplied) {
			// 目标文件已经恢复并聚焦；后来完成的恢复文件只补上页签，不能抢走当前页签和焦点。
			restoreFocusedWidget();
			return;
		}
		// 目标文件还在异步读取：先记下最后成功恢复的文件，作为目标打不开时的兜底。
		LastRestoreOpenedUri = uri;
		LastRestoreOpenedAreaID = area->getAreaID();
	}

	void MainWin::restoreFocusedWidget() {
		if (not RestoreFocusUri.isValid()) {
			return;
		}
		YSSCore::Editor::FileEditWidget* widget = YSSFSM->getFileEditWidget(RestoreFocusUri);
		FileEditWidgetArea* area = FileEditWidgetArea::getAreaByID(RestoreFocusAreaID);
		if (not widget or not area) {
			return;
		}
		if (area->getCurrentWidget() != widget) {
			area->setCurrentWidget(widget);
		}
		FileEditWidgetArea::setCurrentFocusedWidget(area, widget);
		// 切换其它区域的页签也会改写项目里的 FocusedFile，这里把它恢复成真正的目标。
		if (YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject()) {
			project->setFocusedFile(RestoreFocusUri);
		}
	}

	void MainWin::finishRestoreFocus() {
		if (RestoreFocusInProgress and not RestoreFocusAborted
			and not RestoreFocusApplied and LastRestoreOpenedUri.isValid()) {
			// 上次聚焦的文件没能打开：退回到最后成功恢复的文件。
			if (auto* widget = YSSFSM->getFileEditWidget(LastRestoreOpenedUri)) {
				if (FileEditWidgetArea* area = FileEditWidgetArea::getAreaByID(LastRestoreOpenedAreaID)) {
					area->setCurrentWidget(widget);
					FileEditWidgetArea::setCurrentFocusedWidget(area, widget);
				}
			}
		}
		RestoreFocusInProgress = false;
		RestoreFocusApplied = false;
		RestoreFocusAborted = false;
		RestoreFocusUri = YSSCore::General::YSSURI();
		RestoreFocusAreaID.clear();
		PendingRestoreOpenKeys.clear();
		LastRestoreOpenedUri = YSSCore::General::YSSURI();
		LastRestoreOpenedAreaID.clear();
	}

	// 只有本机普通文件才登记外部改动监视。远端后端目前不支持文件监听，
	// 虚拟文件与资源也没有"外部改动"这个概念，一律静默跳过。
	void MainWin::watchFileForExternalChange(const YSSCore::General::YSSURI& uri) {
		if (ClosingDown || !uri.isValid() || !uri.isLocal()) {
			return;
		}
		const QString key = uri.toString();
		if (WatchedFiles.contains(key)) {
			return;
		}
		YSSCore::General::YSSFileError error;
		if (!YSSCore::General::YSSUnifiedFileSystem::getInstance()->watchFile(uri, &error)) {
			yWarningF << "Failed to watch file" << key << error.toString();
			return;
		}
		WatchedFiles.insert(key, uri);
	}

	void MainWin::unwatchFileForExternalChange(const YSSCore::General::YSSURI& uri) {
		const QString key = uri.toString();
		if (!WatchedFiles.contains(key)) {
			return;
		}
		WatchedFiles.remove(key);
		YSSCore::General::YSSUnifiedFileSystem::getInstance()->unwatchFile(uri);
	}

	void MainWin::unwatchAllFilesForExternalChange() {
		const QList<YSSCore::General::YSSURI> uris = WatchedFiles.values();
		WatchedFiles.clear();
		for (const YSSCore::General::YSSURI& uri : uris) {
			YSSCore::General::YSSUnifiedFileSystem::getInstance()->unwatchFile(uri);
		}
	}

	// 程序在前台时 activeWindow 是当前活动窗口；弹窗期间它是弹窗本身，同样算前台。
	static bool IsApplicationActive() {
		return QApplication::activeWindow() != nullptr;
	}

	static bool IsProjectFile(const YSSCore::General::YSSURI& uri) {
		YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject();
		return project != nullptr && project->getProjectPath().isValid()
			&& project->getProjectPath() == uri;
	}

	void MainWin::onWatchedFileChanged(const YSSCore::General::YSSURI& uri) {
		// 已经决定重载项目时，关窗过程不需要再打扰用户。
		if (ReloadProjectAfterClose) {
			return;
		}
		if (!WatchedFiles.contains(uri.toString())) {
			return;
		}
		enqueueExternalChange(uri);
	}

	void MainWin::enqueueExternalChange(const YSSCore::General::YSSURI& uri) {
		const bool isProject = IsProjectFile(uri);
		if (!isProject && YSSFSM->getFileEditWidget(uri) == nullptr) {
			// 没有对应的编辑器（例如刚关掉这一页），不必打扰用户。
			return;
		}
		// 同一个身份已经在队列里时把旧的那条顶掉：新事件说明文件刚刚又变了一次，
		// 应当按最新一次的时间重新排队，原来的位置不再保留。文件插在项目之前，
		// 项目永远排在队尾——先问完所有文件，最后才问项目。
		ChangedExternalList.removeAll(uri);
		if (isProject) {
			ChangedExternalList.append(uri);
		}
		else {
			int insertAt = ChangedExternalList.size();
			if (insertAt > 0 && IsProjectFile(ChangedExternalList.last())) {
				insertAt -= 1;
			}
			ChangedExternalList.insert(insertAt, uri);
		}

		// 正在询问项目时又来了文件改动：关掉项目弹窗，把文件排到前面重新问。
		if (!isProject && !ProjectReloadDialog.isNull()) {
			ProjectReloadDialogPreempting = true;
			ProjectReloadDialog->reject();
		}

		if (!IsApplicationActive()) {
			// 程序不在前台时不打扰用户，等重新获得焦点再开始计时。
			ExternalPromptWaitingForActivation = true;
			return;
		}
		ExternalPromptWaitingForActivation = false;
		if (ExternalChangeTimer != nullptr) {
			ExternalChangeTimer->start();
		}
	}

	void MainWin::processExternalChangeQueue() {
		if (ExternalPromptRunning || ChangedExternalList.isEmpty()) {
			return;
		}
		ExternalPromptRunning = true;
		while (!ChangedExternalList.isEmpty()) {
			const YSSCore::General::YSSURI uri = ChangedExternalList.first();
			if (IsProjectFile(uri)) {
				if (ChangedExternalList.size() > 1) {
					// 项目永远最后问：还有文件就先让文件走。
					ChangedExternalList.removeFirst();
					ChangedExternalList.append(uri);
					continue;
				}
				ChangedExternalList.removeFirst();
				// 询问是异步的，结束时会复位 ExternalPromptRunning。
				promptReloadProject(uri);
				return;
			}
			ChangedExternalList.removeFirst();
			if (YSSCore::Editor::FileEditWidget* widget = YSSFSM->getFileEditWidget(uri)) {
				// 文件直接走编辑器自己的重新加载逻辑；有未保存修改时它会自带确认弹窗。
				widget->reloadFile();
			}
		}
		ExternalPromptRunning = false;
		// reloadFile() 的模态弹窗期间可能又进了新改动，那一轮定时器已经被消耗掉了，
		// 这里补一次，保证它们不会被漏掉。
		if (!ChangedExternalList.isEmpty()) {
			ExternalChangeTimer->start();
		}
	}

	void MainWin::promptReloadProject(const YSSCore::General::YSSURI& uri) {
		QMessageBox* box = new QMessageBox(this);
		box->setIcon(QMessageBox::Question);
		box->setWindowTitle(VITRL("YSS::editor.externalChange.project.title"));
		box->setText(VITRL("YSS::editor.externalChange.project.message")
			.arg(QFileInfo(uri.getLocalPath()).fileName()));
		box->setInformativeText(VITRL("YSS::editor.externalChange.project.informative"));
		box->setStandardButtons(QMessageBox::Yes | QMessageBox::No);
		box->setDefaultButton(QMessageBox::No);
		box->setAttribute(Qt::WA_DeleteOnClose);
		ProjectReloadDialog = box;
		connect(box, &QMessageBox::finished, this, [this, box, uri](int result) {
			if (ProjectReloadDialog == box) {
				ProjectReloadDialog = nullptr;
			}
			const bool preempted = ProjectReloadDialogPreempting;
			ProjectReloadDialogPreempting = false;
			if (preempted) {
				// 用户还没回答就被更紧急的文件改动顶掉：项目重新排回队尾。
				if (!ChangedExternalList.contains(uri)) {
					ChangedExternalList.append(uri);
				}
				ExternalPromptRunning = false;
				processExternalChangeQueue();
				return;
			}
			ExternalPromptRunning = false;
			if (result == QMessageBox::Yes) {
				startProjectReload(uri);
				return;
			}
			if (!ChangedExternalList.isEmpty()) {
				ExternalChangeTimer->start();
			}
			});
		box->open();
	}

	/*
		用户确认丢弃当前项目内容、重新从磁盘读取：先按正常关闭流程关掉编辑器窗口
		（仍然逐个询问文件是否保存），窗口销毁后再用同一路径重建项目并重开窗口。
	*/
	void MainWin::startProjectReload(const YSSCore::General::YSSURI& uri) {
		ReloadProjectUri = uri;
		ReloadProjectAfterClose = true;
		CloseForBack = false;
		if (ExternalChangeTimer != nullptr) {
			ExternalChangeTimer->stop();
		}
		ChangedExternalList.clear();
		ExternalPromptWaitingForActivation = false;
		// 窗口关掉之后要靠异步加载重建，期间必须阻止"最后一个窗口关闭即退出"。
		SetProjectReloadKeepAlive(true);
		this->close();
	}

	void MainWin::showRenameDialog(const YSSCore::General::YSSURI& uri, bool isDirectory) {
		if (RenameDlg == nullptr) {
			return;
		}
		RenameDlg->setContext(uri, QString(), isDirectory);
		RenameDlg->show();
		RenameDlg->raise();
		RenameDlg->activateWindow();
	}

	void MainWin::saveCurrentFocusedFile() {
		if (YSSCore::Editor::FileEditWidget* notTool = YSSFSM->getCurrentFocusedFileEditWidgetNotTool()) {
			notTool->saveFile();
		}
		else if (YSSCore::Editor::FileEditWidget* current = FileEditWidgetArea::getCurrentFocusedWidget()) {
			current->saveFile();
		}
		else {
			yDebugF << "No file to save";
		}
	}

	void MainWin::saveCurrentFocusedFileAs(QString rawFilePath) {
		if (rawFilePath.isEmpty()) {
			if (YSSCore::Editor::FileEditWidget* notTool = YSSFSM->getCurrentFocusedFileEditWidgetNotTool()) {
				rawFilePath = notTool->getFilePath();
			}
		}
		if (rawFilePath.isEmpty()) {
			yDebugF << "No file to save as";
			return;
		}
		if (YSSCore::Editor::VirtualFilePath::isVirtualFilePath(rawFilePath)) {
			yDebugF << "Cannot save virtual file as";
			return;
		}

		QString ext = QFileInfo(rawFilePath).suffix();
		QString newfilePath = QFileDialog::getSaveFileName(this,
			VITRL("YSS::menu.file.saveAs"), rawFilePath, "(*." + ext + ")");
		if (newfilePath.isEmpty()) {
			return;
		}
		auto editor = YSSFSM->getFileEditWidget(newfilePath);
		if (editor) {
			if (editor->isFileChanged()) {
				QMessageBox::warning(this, VITRL("YSS::editor.saveAsConflict.title"), VITRL("YSS::editor.saveAsConflict.message").arg(newfilePath));
				return;
			}
			editor->closeFile();
			// 编辑器没有真的关掉时不能再往下走：saveFile() 会拒绝写到已被占用的 URI。
			if (YSSFSM->getFileEditWidget(newfilePath) != nullptr) {
				QMessageBox::warning(this, VITRL("YSS::editor.saveAsConflict.title"), VITRL("YSS::editor.saveAsConflict.message").arg(newfilePath));
				return;
			}
		}
		editor = YSSFSM->getFileEditWidget(rawFilePath);
		if (editor) {
			editor->saveFile(YSSCore::General::YSSURI::fromLocalPath(newfilePath));
			if (auto browser = ResourceBrowser::getInstance()) {
				browser->refresh();
			}
		}
	}

	void MainWin::openFileDialog(const QString& startPath) {
		YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject();
		QDir CurrentDir;
		if (not startPath.isEmpty()) {
			CurrentDir.setPath(startPath);
		}
		else if (project) {
			CurrentDir.setPath(project->getProjectFolder().getLocalPath());
		}
		else {
			CurrentDir.setPath(QDir::currentPath());
		}
		QString filePath = QFileDialog::getOpenFileName(
			nullptr,
			VITRL("YSS::menu.file.open"),
			CurrentDir.absolutePath(),
			"All Files (*)");
		if (not filePath.isEmpty()) {
			FileTypeOpenWith::openFile(YSSCore::General::YSSURI::fromLocalPath(filePath));
		}
	}

	void MainWin::openNewFileWindow(const YSSCore::General::YSSURI& startUri) {
		YSSCore::General::YSSURI folder = startUri;
		if (not folder.isValid()) {
			folder = YSSCore::General::YSSProject::getCurrentProject()->getProjectFolder();
		}
		else if (folder.isFile()) {
			// 选中了一个文件时，新文件建在它所在的目录里。
			folder = folder.parent();
		}
		YSS::NewFilePage::NewFileWin* newFileWin = new YSS::NewFilePage::NewFileWin(folder);
		newFileWin->setAttribute(Qt::WA_DeleteOnClose);
		newFileWin->setWindowModality(Qt::ApplicationModal);
		newFileWin->setWindowFlags(newFileWin->windowFlags() & ~Qt::WindowMinMaxButtonsHint);
		connect(newFileWin, &YSS::NewFilePage::NewFileWin::filePrepared, this,
			[](const YSSCore::General::YSSURI& uri) {
				// 文件刚刚由新建窗口写好，直接交给文件服务管理器打开。
				FileTypeOpenWith::openFile(uri);
			});
		newFileWin->show();
	}

	void MainWin::help() {
		Visindigo::Utility::FileUtility::openBrowser("http://prts.site");
	}

	// 只负责提交保存请求，不等写盘结束；需要等结果时用 hasPendingSaves()/waitForPendingSaves()。
	void MainWin::saveAllFiles(bool silent) {
		for (auto* widget : YSSFSM->getAllFileEditWidgets()) {
			if (widget->isFileChanged()) {
				widget->saveFile(YSSCore::General::YSSURI(), false, silent);
			}
		}
	}

	void MainWin::backToHome() {
		CloseForBack = true;
		this->close();
	}

	bool MainWin::hasPendingSaves() const {
		for (const auto* widget : YSSFSM->getAllFileEditWidgets()) {
			if (widget->isSaving()) {
				return true;
			}
		}
		// 项目配置本身也是异步写盘的，关窗同样要等它写完。
		const YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject();
		if (project != nullptr and project->isSaving()) {
			return true;
		}
		return false;
	}

	void MainWin::waitForPendingSaves() {
		if (CloseAwaitingSaves) {
			return;
		}
		CloseAwaitingSaves = true;
		CloseSaveFailed = false;
		CloseSaveFailedUri.clear();
		// 只关心本次等待期间提交的写入失败，所以用一个临时上下文对象挂这些连接，结束后整体断开。
		QObject* watcher = new QObject(this);
		for (auto* widget : YSSFSM->getAllFileEditWidgets()) {
			connect(widget, &YSSCore::Editor::FileEditWidget::fileSaveFailed, watcher,
				[this](const YSSCore::General::YSSURI& uri) {
					CloseSaveFailed = true;
					CloseSaveFailedUri = uri.toString();
					yWarningF << "Failed to save" << CloseSaveFailedUri << "while closing";
				});
		}
		if (YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject()) {
			connect(project, &YSSCore::General::YSSProject::projectSaveFailed, watcher, [this, project]() {
				CloseSaveFailed = true;
				CloseSaveFailedUri = project->getProjectPath().toString();
				yWarningF << "Failed to save project" << CloseSaveFailedUri << "while closing";
				});
		}
		QTimer* timer = new QTimer(this);
		timer->setInterval(50);
		connect(timer, &QTimer::timeout, this, [this, timer, watcher]() {
			if (CloseSaveFailed) {
				timer->stop();
				timer->deleteLater();
				delete watcher;
				CloseAwaitingSaves = false;
				CloseApproved = false;
				CloseForBack = false;
				ReloadProjectAfterClose = false;
				SetProjectReloadKeepAlive(false);
				QMessageBox::warning(this, VITRL("YSS::editor.fileOperation.failed.title"),
					VITRL("YSS::editor.fileOperation.failed.message").arg(CloseSaveFailedUri));
				return;
			}
			if (hasPendingSaves()) {
				return;
			}
			timer->stop();
			timer->deleteLater();
			delete watcher;
			CloseAwaitingSaves = false;
			CloseApproved = true;
			QMetaObject::invokeMethod(this, [this]() { this->close(); }, Qt::QueuedConnection);
		});
		timer->start();
	}

	void MainWin::setMenuShortcutTips() {
		static QMap<QString, QString> currentTips = {
			{"edit::undo", "Ctrl+Z"},
			{"edit::redo", "Ctrl+Y"},
			{"edit::cut", "Ctrl+X"},
			{"edit::copy", "Ctrl+C"},
			{"edit::paste", "Ctrl+V"},
			{"edit::selectAll", "Ctrl+A"},
			{"edit::findAndReplace", "Ctrl+F"},
		};
		Menu->setShortcutTips(currentTips);
	}

	FileEditWidgetArea* MainWin::getLastFocusedFileEditArea() const {
		return FileEditWidgetArea::getCurrentArea();
	}

	void MainWin::initTreeLayout() {
		bool restored = false;
		if (YSSCore::General::YSSProject::getCurrentProject()->hasTreeLayoutConfig()) {
			auto treeConfig = YSSCore::General::YSSProject::getCurrentProject()->getTreeLayoutConfig();
			auto defaultConfig = treeConfig.getObject("default");
			if (hasLayoutArea(defaultConfig)) {
				TreeLayout->recoverFromJson(defaultConfig);
				for (auto key : treeConfig.keys("extra")) {
					auto extraConfig = treeConfig.getObject("extra." + key);
					if (not hasLayoutArea(extraConfig)) {
						continue;
					}
					auto treeLayout = new TreeLayoutWidget();
					treeLayout->recoverFromJson(extraConfig);
					treeLayout->show();
				}
				restored = true;
			}
		}
		if (not restored) {
			TreeLayout->setOrientation(Qt::Horizontal);
			FileEditWidgetArea* resourceArea = TreeLayout->createFileEditAreaFirst();
			FileEditWidgetArea::setCurrentFocusedWidget(resourceArea, resourceArea ? resourceArea->getCurrentWidget() : nullptr);
			Menu->view_pluginTools(YSSFSM->getFileServerById("cn.yxgeneral.yss_builtin.resourceBrowserVFS"), true);
			Menu->view_pluginTools(YSSFSM->getFileServerById("cn.yxgeneral.yss_builtin.sourceControlVFS"), true);
			FileEditWidgetArea* messageArea = new FileEditWidgetArea();
			TreeLayoutWidget* rightLayout = TreeLayout->replaceFileEditAt(1, messageArea, false);
			FileEditWidgetArea::setCurrentFocusedWidget(messageArea, messageArea->getCurrentWidget());
			Menu->view_pluginTools(YSSFSM->getFileServerById("cn.yxgeneral.yss_builtin.messageViewerVFS"), true);
			TreeLayout->setChildRatios({ 2, 5 });
			if (rightLayout) {
				rightLayout->setChildRatios({ 3, 1 });
			}
			FileEditWidgetArea* mainArea = FileEditWidgetArea::getMainArea();
			FileEditWidgetArea::setCurrentFocusedWidget(mainArea, mainArea ? mainArea->getCurrentWidget() : nullptr);
			if (mainArea) {
				mainArea->setFocus();
			}
		}
		// 确保主区域始终是编号最小的那个区域（恢复布局时创建顺序与编号顺序未必一致）。
		FileEditWidgetArea* smallestArea = nullptr;
		int smallestID = 0;
		for (FileEditWidgetArea* area : FileEditWidgetArea::getAllAreas()) {
			bool ok = false;
			int id = area->getAreaID().toInt(&ok);
			if (not ok) {
				continue;
			}
			if (not smallestArea or id < smallestID) {
				smallestArea = area;
				smallestID = id;
			}
		}
		if (smallestArea) {
			FileEditWidgetArea::changeMainArea(smallestArea);
		}
	}

	void MainWin::onFileEditWidgetAreaCreated(FileEditWidgetArea* area) {
		connect(area, &FileEditWidgetArea::areaFocusd, this, &MainWin::onFileEditWidgetAreaFocusIn);
		connect(area, &FileEditWidgetArea::currentFileChanged, this, [this, area](const YSSCore::General::YSSURI&) {
			// 后台区域换文件不算“当前文件”变了，只有当前聚焦的那个区域才跟。
			if (area != FileEditWidgetArea::getCurrentArea()) {
				return;
			}
			FileEditWidgetArea::setCurrentFocusedWidget(area, area->getCurrentWidget());
			});
		connect(area, &FileEditWidgetArea::textEditCursorPositionChanged, this, [this](const YSSCore::General::YSSURI& uri, const QTextCursor& cursor) {
			BottomFrame->displayEditorInfo(cursor);
			});
		connect(area, &FileEditWidgetArea::renameRequested, this, [this](const YSSCore::General::YSSURI& uri) {
			this->showRenameDialog(uri, false);
			});
		connect(area, &FileEditWidgetArea::saveAsRequested, this, [this](const YSSCore::General::YSSURI& uri) {
			saveCurrentFocusedFileAs(uri.getLocalPath());
			});
		connect(area, &FileEditWidgetArea::areaClosed, this, [this, area](const QString& areaID) {
			if (YSSCore::General::YSSProject::getCurrentProject()) {
				YSSCore::General::YSSProject::getCurrentProject()->removeEditorOpenedFilesInArea(areaID);
			}
			});
	}

	void MainWin::onGlobalCurrentChanged(FileEditWidgetArea* area) {
		// 编辑器本身的数据与信号由 FileServerManager 维护，这里只广播区域变化。
		emit currentFileEditWidgetAreaChanged(area);
	}

	void MainWin::onFileEditWidgetAreaFocusIn(const QString& areaID) {
		if (areaID.isEmpty()) {
			return;
		}
		vgDebug << "FileEditWidgetArea focus in:" << areaID;
		FileEditWidgetArea* area = FileEditWidgetArea::getAreaByID(areaID);
		FileEditWidgetArea::setCurrentFocusedWidget(area, area ? area->getCurrentWidget() : nullptr);
	}

	void MainWin::onThemeChanged() {
		//this->applyVIStyleTemplate("YSS::MainWin");
	}

	void MainWin::updateSourceControlStatus() {
		const QList<YSSCore::SourceControl::SourceControl*> controls = YSSSCM->getSourceControls();
		if (controls.isEmpty()) {
			BottomFrame->setGitInfoEnable(false);
			return;
		}
		YSSCore::SourceControl::SourceControl* control = YSSSCM->getSourceControlForUri(YSSSCM->getWorkspaceRoot());
		if (control == nullptr) {
			control = controls.first();
		}
		BottomFrame->displayGitInfo(control->getBehindCount(), control->getAheadCount(),
			control->getModifiedFileCount(), QStringList(), control->getCurrentBranch());
		BottomFrame->setGitInfoEnable(true);
	}

	void MainWin::showEvent(QShowEvent* event) {
		//yDebugF << CentralWidget->width() << CentralWidget->height();
		//yDebugF << this->width() << this->height();
		//Visindigo::Widgets::DesktopHacker::getInstance()->suspendQWidget(this);
	}

	void MainWin::changeEvent(QEvent* event) {
		QFrame::changeEvent(event);
		if (event->type() != QEvent::ActivationChange) {
			return;
		}
		if (ExternalPromptWaitingForActivation && !ChangedExternalList.isEmpty()
			&& IsApplicationActive() && ExternalChangeTimer != nullptr) {
			ExternalPromptWaitingForActivation = false;
			ExternalChangeTimer->start();
		}
	}

	// 重载只有一次结果：成功就重建编辑器窗口，失败或超时则提示并退回项目页面。
	namespace {
	struct ProjectReloadContext {
		YSSCore::General::YSSProject* Project = nullptr;
		YSSCore::General::YSSURI Uri;
		bool Settled = false;
	};
	}

	static void finishProjectReload(const QSharedPointer<ProjectReloadContext>& context, bool loaded) {
		if (context->Settled) {
			return;
		}
		context->Settled = true;
		if (loaded) {
			YSSCore::General::YSSProject::setCurrentProject(context->Project);
			YSS::Editor::MainWin* win = new YSS::Editor::MainWin();
			win->show();
			SetProjectReloadKeepAlive(false);
			return;
		}
		QMessageBox::critical(nullptr,
			VITRL("YSS::editor.externalChange.reopenFailed.title"),
			VITRL("YSS::editor.externalChange.reopenFailed.message").arg(context->Uri.toString()));
		context->Project->deleteLater();
		YSS::ProjectPage::ProjectWin* win = new YSS::ProjectPage::ProjectWin();
		win->show();
		SetProjectReloadKeepAlive(false);
	}

	/*
		项目按磁盘内容重载：窗口已经关掉、旧项目也已销毁，这里重新建一个项目并直接
		打开编辑器窗口。加载失败或超时都退回项目页面，避免留下一个没有任何内容的空窗口。
	*/
	static void ReopenProjectAfterReload(const YSSCore::General::YSSURI& uri) {
		QSharedPointer<ProjectReloadContext> context = QSharedPointer<ProjectReloadContext>::create();
		context->Project = new YSSCore::General::YSSProject();
		context->Uri = uri;
		YSSCore::General::YSSProject* project = context->Project;
		QObject::connect(project, &YSSCore::General::YSSProject::projectLoaded, project,
			[context]() {
				finishProjectReload(context, true);
			});
		QObject::connect(project, &YSSCore::General::YSSProject::projectLoadFailed, project,
			[context](YSSCore::General::YSSProject::LoadError error) {
				yErrorF << "Failed to reload project" << context->Uri.toString()
					<< "error:" << static_cast<int>(error);
				finishProjectReload(context, false);
			});
		// 读取可能一直不返回（远端文件系统断线、请求被取消等）。此时既没有新窗口，
		// 也不会恢复“最后窗口关闭即退出”，程序就会停在无窗口状态，所以必须超时收场。
		QTimer::singleShot(ProjectReloadTimeoutMS, project, [context]() {
			if (context->Settled) {
				return;
			}
			yErrorF << "Timed out reloading project" << context->Uri.toString();
			finishProjectReload(context, false);
			});
		project->loadProject(uri);
	}

	void MainWin::closeEvent(QCloseEvent* event) {
		yDebugF << "MainWin Close Event";
		if (CloseAwaitingSaves) {
			// 正在等异步写入结束，期间的重复关闭请求一律忽略。
			event->ignore();
			return;
		}
		YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject();
		if (not CloseApproved) {
			for (Visindigo::General::Plugin* plugin : VIPLM->getLoadedPlugins()) {
				if (plugin->getPluginExtensionID() == YSSPluginTypeID) {
					YSSCore::Editor::EditorPlugin* editorPlugin = dynamic_cast<YSSCore::Editor::EditorPlugin*>(plugin);
					if (editorPlugin) {
						bool okToClose = editorPlugin->onProjectAboutToClose(YSSCore::General::YSSProject::getCurrentProject());
						if (not okToClose) {
							event->ignore();
							CloseForBack = false;
							ReloadProjectAfterClose = false;
							SetProjectReloadKeepAlive(false);
							return;
						}
					}
				}
			}

			// 重载项目时磁盘上的项目文件才是要读的那一份，再写一次会把它覆盖掉。
			if (not ReloadProjectAfterClose) {
				QMessageBox::StandardButton result = QMessageBox::question(this, VITRL("YSS::project.saveQuestion.title"),
					VITRL("YSS::project.saveQuestion.text").arg(project->getProjectName()),
					QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
					QMessageBox::Yes);
				if (result == QMessageBox::Cancel) {
					event->ignore();
					CloseForBack = false;
					ReloadProjectAfterClose = false;
					return;
				}
				else if (result == QMessageBox::Yes) {
					saveProject();
				}
			}
		}

		if (hasPendingSaves()) {
			// 项目和文件都是异步写盘的，必须等写完再销毁窗口，否则进程可能先退出。
			event->ignore();
			waitForPendingSaves();
			return;
		}

		// 用户已经确认关闭，此后不再需要为这个项目打开任何文件。还没读完的打开请求要在这里
		// 作废，否则它们读完后仍会创建编辑器，而那时已经没有区域能接管这些控件了。
		ClosingDown = true;
		YSSFSM->clearPendingOpens();

		for (TreeLayoutWidget* layout : TreeLayoutWidget::getAllTopLevelLayouts()) {
			if (not layout->closeAllFilesWithConfirm()) {
				event->ignore();
				if (hasPendingSaves()) {
					// 逐个关闭时用户选择了保存：保留当前的关闭意图，等写完后再关一次。
					waitForPendingSaves();
				}
				else {
					CloseApproved = false;
					CloseForBack = false;
					ReloadProjectAfterClose = false;
					ClosingDown = false;
					SetProjectReloadKeepAlive(false);
				}
				return;
			}
		}

		for (Visindigo::General::Plugin* plugin : VIPLM->getLoadedPlugins()) {
			if (plugin->getPluginExtensionID() == YSSPluginTypeID) {
				YSSCore::Editor::EditorPlugin* editorPlugin = dynamic_cast<YSSCore::Editor::EditorPlugin*>(plugin);
				if (editorPlugin) {
					editorPlugin->onProjectClose(YSSCore::General::YSSProject::getCurrentProject());
				}
			}
		}
		for (auto layout : TreeLayoutWidget::getAllTopLevelLayouts()) {
			if (not layout->close()) {
				event->ignore();
				CloseForBack = false;
				ReloadProjectAfterClose = false;
				ClosingDown = false;
				SetProjectReloadKeepAlive(false);
				return;
			}
		}
		// 本窗口的编辑器都关掉了，而消息中心会活到下一个项目，必须让它忘掉这些编辑器。
		MessageCenter::getInstance()->onCurrentFileEditWidgetChanged(nullptr);
		unwatchAllFilesForExternalChange();
		if (ExternalChangeTimer != nullptr) {
			ExternalChangeTimer->stop();
		}
		ChangedExternalList.clear();
		Instance = nullptr;
		const bool reopenProject = ReloadProjectAfterClose;
		const YSSCore::General::YSSURI reopenProjectUri = ReloadProjectUri;
		YSSCore::SourceControl::SourceControlManager::getInstance()->setWorkspaceRoot(YSSCore::General::YSSURI());
		delete YSSCore::General::YSSProject::getCurrentProject();
		if (reopenProject) {
			// 等窗口连同它持有的 FileEditWidgetArea 真正销毁后再重建，否则新旧两套区域
			// 会同时占用相同的区域 ID，恢复出来的布局和文件列表会错位。
			QObject::connect(this, &QObject::destroyed, [reopenProjectUri]() {
				QTimer::singleShot(0, [reopenProjectUri]() { ReopenProjectAfterReload(reopenProjectUri); });
				});
			this->deleteLater();
			return;
		}
		this->deleteLater();
		// Qt 只在窗口处理 Close 事件时判定一次，销毁窗口不会触发；等窗口真正隐藏后
		// 自己确认一次，避免关掉最后窗口却留在后台。
		ScheduleQuitCheckIfNoWindowLeft();
		if (CloseForBack) {
			YSS::ProjectPage::ProjectWin* win = new YSS::ProjectPage::ProjectWin();
			win->show();
		}
	}

	void MainWin::hideEvent(QHideEvent* event) {
	}

	void MainWin::resizeEvent(QResizeEvent* event) {
		QFrame::resizeEvent(event);
		this->CentralWidget->resize(this->width(), this->height() - Menu->height() - BottomFrame->height());
	}

	void MainWin::saveProject(bool silent) {
		saveAllFiles(silent);
		FileEditWidgetArea::compressAreaID();
		auto layouts = TreeLayoutWidget::getAllTopLevelLayouts();
		Visindigo::Utility::JsonConfig treeConfig;
		treeConfig.setObject("default", TreeLayout->saveToJson());
		for (auto layout : layouts) {
			if (layout != TreeLayout) {
				treeConfig.setObject("extra.s_" + layout->getTopLayoutID(), layout->saveToJson());
			}
		}
		YSSCore::General::YSSProject::getCurrentProject()->setTreeLayoutConfig(treeConfig);

		if (RestoreFocusInProgress and RestoreFocusUri.isValid()) {
			// 恢复尚未完成（上次聚焦的文件还在异步读取）：当前焦点可能还是空的或临时的，
			// 不能拿它覆盖项目里记录的焦点文件。
			YSSCore::General::YSSProject::getCurrentProject()->setFocusedFile(RestoreFocusUri);
		}
		else {
			// FocusedFileNotTool 由构造时连接的非工具焦点信号持续同步，这里不再重复写入；
			// 下面这条保持 FocusedFile 原有的保存语义。
			YSSCore::Editor::FileEditWidget* focusedNotTool = YSSFSM->getCurrentFocusedFileEditWidgetNotTool();
			YSSCore::General::YSSProject::getCurrentProject()->setFocusedFile(
				focusedNotTool ? focusedNotTool->getUri() : YSSCore::General::YSSURI());
		}
		Visindigo::Utility::JsonConfig* config = VIApp->getMainPlugin()->getPluginConfig();
		if (this->isMaximized()) {
			config->setBool("Window.Editor.Maximized", true);
		}
		else {
			config->setInt("Window.Editor.Width", this->width());
			config->setInt("Window.Editor.Height", this->height());
			config->setBool("Window.Editor.Maximized", false);
		}
		VIApp->getMainPlugin()->savePluginConfig();
		YSSCore::General::YSSProject::getCurrentProject()->saveProject();
	}

	// 新旧两侧各自独立登记；另一侧已登记时立即打开比较器并清空两侧登记。
	void MainWin::setCompareFileAsOld(const YSSCore::General::YSSURI& uri) {
		if (!uri.isValid() || uri.isVirtual()) {
			return;
		}
		CompareOldUri = uri;
		HasCompareOld = true;
		launchComparisonIfReady();
	}

	/*
		让用户为这个文件指定打开方式。

		候选按"文件类型和打开方式"里设定的顺序排列，第一项标注为默认项。用户选中任何一项
		都会把它显式记录为该文件的打开方式（包括正好等于默认项的情况）；想回到"跟随文件类型
		默认顺序"要用弹窗里的「重新按默认方式打开」，它会清除记录。

		选定之后需要换掉当前的编辑器实现，因此先关闭旧编辑器，等它的 fileClosed 到达
		再用选定的 FileServer 重新打开。关闭过程中用户可能取消（包括拒绝保存），
		这时要丢掉挂起的请求。
	*/
	void MainWin::reopenFileWithFileServer(const YSSCore::General::YSSURI& uri) {
		if (!uri.isValid() || uri.isVirtual() || uri.isDir()) {
			return;
		}
		const QString ext = uri.getFileExt();
		if (YSSFSM->getFileServersForFileExt(ext).size() < 2) {
			return;
		}
		QStringList orderedIds = FileTypeOpenWith::getEffectiveOrder(ext);
		if (orderedIds.isEmpty()) {
			for (YSSCore::Editor::FileServer* server : YSSFSM->getFileServersForFileExt(ext)) {
				orderedIds.append(server->getModuleID());
			}
		}
		// 预选当前实际在用的打开方式；文件没打开时退回项目里记录的偏好。
		QString currentId;
		if (YSSCore::Editor::FileEditWidget* widget = YSSFSM->getFileEditWidget(uri)) {
			if (YSSCore::Editor::FileServer* server = YSSFSM->getFileEditWidgetSourceServer(widget)) {
				currentId = server->getModuleID();
			}
		}
		if (currentId.isEmpty()) {
			if (YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject()) {
				currentId = project->getFilePreferredFileServer(uri);
			}
		}
		QStringList items;
		for (int i = 0; i < orderedIds.size(); i++) {
			YSSCore::Editor::FileServer* server = YSSFSM->getFileServerById(orderedIds[i]);
			QString name = server != nullptr ? server->getModuleNameI18N() : QString();
			if (name.isEmpty()) {
				name = orderedIds[i];
			}
			items.append(name);
		}
		int currentIndex = orderedIds.indexOf(currentId);
		if (currentIndex < 0) {
			currentIndex = 0;
		}
		YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject();
		const bool hasPreference = project != nullptr && project->isFileHasPreferredFileServer(uri);

		ReopenWithDialog dialog(uri.getFileName(), items, currentIndex, hasPreference, this);
		if (dialog.exec() != QDialog::Accepted) {
			return;
		}
		if (dialog.getChoice() == ReopenWithDialog::ResetToDefault) {
			if (project != nullptr) {
				project->removeFilePreferredFileServer(uri);
			}
			reopenFileWithServer(uri, QString());
			return;
		}
		const int chosenIndex = dialog.getSelectedIndex();
		if (chosenIndex < 0 || chosenIndex >= orderedIds.size()) {
			return;
		}
		const QString chosenId = orderedIds.at(chosenIndex);
		if (project != nullptr) {
			project->setFilePreferredFileServer(uri, chosenId);
		}
		reopenFileWithServer(uri, chosenId);
	}

	/*
		用指定 FileServer 重新打开文件，\a serverId 为空表示按文件类型的默认顺序。
		当前没有打开时直接打开；已经打开时先关闭，等 fileClosed 到达再打开。
	*/
	void MainWin::reopenFileWithServer(const YSSCore::General::YSSURI& uri, const QString& serverId) {
		YSSCore::Editor::FileEditWidget* editor = YSSFSM->getFileEditWidget(uri);
		if (editor == nullptr) {
			FileTypeOpenWith::openFile(uri, serverId);
			return;
		}
		dropPendingReopenWith();
		ReopenWithUri = uri;
		ReopenWithServerId = serverId;
		ReopenWithClosedConn = connect(YSSFSM, &YSSCore::Editor::FileServerManager::fileClosed, this,
			[this](const YSSCore::General::YSSURI& closedUri) {
				if (!(closedUri == ReopenWithUri)) {
					return;
				}
				const YSSCore::General::YSSURI target = ReopenWithUri;
				const QString pendingServerId = ReopenWithServerId;
				dropPendingReopenWith();
				FileTypeOpenWith::openFile(target, pendingServerId);
			});
		// 关闭流程里的保存可能失败，失败后编辑器会留在原处、也不会再发出 fileClosed。
		ReopenWithSaveFailedConn = connect(editor, &YSSCore::Editor::FileEditWidget::fileSaveFailed, this,
			[this](const YSSCore::General::YSSURI& failedUri) {
				if (failedUri == ReopenWithUri) {
					dropPendingReopenWith();
				}
			});
		editor->closeFile();
		// 用户放弃了这次关闭：编辑器还在，也没有在等保存，直接丢掉请求。
		if (YSSFSM->getFileEditWidget(uri) == editor && !editor->isSaving()) {
			dropPendingReopenWith();
		}
	}

	void MainWin::dropPendingReopenWith() {
		if (ReopenWithClosedConn) {
			disconnect(ReopenWithClosedConn);
			ReopenWithClosedConn = QMetaObject::Connection();
		}
		if (ReopenWithSaveFailedConn) {
			disconnect(ReopenWithSaveFailedConn);
			ReopenWithSaveFailedConn = QMetaObject::Connection();
		}
		ReopenWithUri = YSSCore::General::YSSURI();
		ReopenWithServerId.clear();
	}

	void MainWin::setCompareFileAsNew(const YSSCore::General::YSSURI& uri) {
		if (!uri.isValid() || uri.isVirtual()) {
			return;
		}
		CompareNewUri = uri;
		HasCompareNew = true;
		launchComparisonIfReady();
	}

	void MainWin::launchComparisonIfReady() {
		if (!HasCompareOld || !HasCompareNew) {
			return;
		}
		const YSSCore::General::YSSURI oldUri = CompareOldUri;
		const YSSCore::General::YSSURI newUri = CompareNewUri;
		CompareOldUri = YSSCore::General::YSSURI();
		CompareNewUri = YSSCore::General::YSSURI();
		HasCompareOld = false;
		HasCompareNew = false;

		const QString fileName = QStringLiteral("%1 ↔ %2")
			.arg(oldUri.getFileName(), newUri.getFileName());
		Visindigo::Utility::JsonConfig params;
		params.setValue(QStringLiteral("old_uri"), QJsonValue(oldUri.toString()));
		params.setValue(QStringLiteral("new_uri"), QJsonValue(newUri.toString()));
		YSSCore::Editor::VirtualFilePath path(
			QStringLiteral(YSSVirtualFile_CodeDiff), fileName, params);
		if (!YSSFSM->openFile(path.toString())) {
			vgWarningF << "Failed to open code diff for" << oldUri.toString() << "and" << newUri.toString();
		}
	}
}