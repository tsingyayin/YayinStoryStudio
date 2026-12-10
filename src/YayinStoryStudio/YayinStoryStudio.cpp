#include <QtCore/qdebug.h>
#include <QtCore/qdir.h>
#include <QtCore/qpoint.h>
#include <QtCore/qrect.h>
#include <QtCore/qsize.h>
#include <QtCore/qstandardpaths.h>
#include <QtCore/qstringlist.h>
#include <QtCore/qtimer.h>
#include <QtGui/qbrush.h>
#include <QtGui/qcolor.h>
#include <QtGui/qcursor.h>
#include <QtGui/qevent.h>
#include <QtGui/qguiapplication.h>
#include <QtGui/qimage.h>
#include <QtGui/qpainter.h>
#include <QtGui/qpen.h>
#include <QtGui/qpixmap.h>
#include <QtGui/qscreen.h>
#include <QtWidgets/qlabel.h>
#include <QtWidgets/qwidget.h>
#include <AgentPage/AgentWin.h>
#include <Editor/ColorThemeProvider.h>
#include <Editor/FileServerManager.h>
#include <Editor/FileTemplateManager.h>
#include <Editor/LangServerManager.h>
#include <Editor/ProjectTemplateManager.h>
#include <General/Log.h>
#include <General/PluginManager.h>
#include <General/TranslationHost.h>
#include <General/VIApplication.h>
#include <Utility/BenchmarkTimer.h>
#include <Utility/Console.h>
#include <Utility/ExtTool.h>
#include <Utility/FileOperation.h>
#include <Utility/FileUtility.h>
#include <Utility/SevenZipBinder.h>
#include <Widgets/ConfigWidget.h>
#include <Widgets/LiquidGlassEffect.h>
#include <Widgets/Terminal.h>
#include "Editor/InstallerClient.h"
#include "Editor/MainEditor/FileTypeOpenWith.h"
#include "Editor/MainEditor/MainWin.h"
#include "Editor/MainEditor/ProgramSettingsWidget.h"
#include "Editor/PluginLoadFaultDialog.h"
#include "Editor/ProjectPage/ProjectWin.h"
#include "Editor/YSSCommandHandler.h"
#include "Editor/YSSTranslator.h"
#include "Test/LiquidGlassDragTestWidget.h"
#include "YayinStoryStudio.h"
namespace YSS {
	class MainPrivate {
		friend class Main;
	protected:
		Visindigo::Widgets::ConfigWidget* GeneralConfigWidget = nullptr;
		YSS::Editor::ProgramSettingsWidget* ConfigWidget = nullptr;
		static Main* Instance;
	};
	Main* MainPrivate::Instance = nullptr;

	Main::Main(): Visindigo::General::Plugin("cn.yxgeneral.yayinstorystudio") {
		d = new MainPrivate;
		MainPrivate::Instance = this;
		//setTestEnable();
		setPluginVersion(getPluginAPIVersion()); // YSS uses the same version as Visindigo API version
		setPluginName("Yayin Story Studio");
		setPluginAuthor({ "Tsing Yayin" });
		registerColorScheme(":/resource/cn.yxgeneral.yayinstorystudio/vst/editorTheme.json");
		registerStyleTemplate(":/resource/cn.yxgeneral.yayinstorystudio/vst/yss.vst");
#ifdef Q_OS_ANDROID
		try {
#endif
			VIApp->setGlobalFont(":/resource/cn.yxgeneral.yayinstorystudio/HarmonyOS_Sans_SC_Regular.ttf");
			VIApp->setIconFont(":/resource/cn.yxgeneral.visindigo/Segoe Fluent Icons.ttf");
#ifdef Q_OS_ANDROID
		} catch (...) {
			vgWarningF << "Bundled fonts unavailable on Android; falling back to system font.";
		}
#endif
	}

	void Main::onPluginEnable() {
#ifndef Q_OS_ANDROID
		releaseInstaller();
		YSS::Editor::InstallerClient* installerClient = new YSS::Editor::InstallerClient();
		connect(installerClient, &YSS::Editor::InstallerClient::installerRequestProgramClose, this, []() {
			qApp->quit();
			});
		connect(installerClient, &YSS::Editor::InstallerClient::connected, this, []() {
			vgDebug << "Connected to installer.";
			});
		YSS::Editor::InstallerClient::getInstance()->connectToInstaller();
#endif
		auto LangID = Visindigo::General::Translator::stringToLangID(getPluginConfig()->getString("Settings.General.Language"));
		VITRH->setLangID(LangID);
		VISTM->setAnimationDuration(500);
		YSSCore::Editor::FileServerManager::getInstance();
		YSSCore::Editor::ProjectTemplateManager::getInstance();
		YSSCore::Editor::FileTemplateManager::getInstance();
		YSSCore::Editor::LangServerManager::getInstance();
#ifndef Q_OS_ANDROID
		Visindigo::Utility::ExtTool::registerFileExtMetaInfo("vst", "Visindigo StyleSheet Template",
			Visindigo::Utility::FileUtility::getProgramPath() + "/YayinStoryStudio.exe,0");
		Visindigo::Utility::ExtTool::registerFileExtMetaInfo("vpl", "Visindigo Plugin Library",
			Visindigo::Utility::FileUtility::getProgramPath() + "/YayinStoryStudio.exe,1");
		Visindigo::Utility::ExtTool::registerFileExtMetaInfo("yssp", "YayinStoryStudio Project",
			Visindigo::Utility::FileUtility::getProgramPath() + "/YayinStoryStudio.exe,2");
#endif
		
		registerPluginModule(new YSS::Editor::YSSCommandHandler(this));
		registerPluginModule(new YSS::Editor::YSSTranslator(this));
		d->GeneralConfigWidget = new Visindigo::Widgets::ConfigWidget();
		Visindigo::Utility::FileOperation::Errorable<QString> cwJsonResult = Visindigo::Utility::FileOperation::readAll(":/resource/cn.yxgeneral.yayinstorystudio/configWidget/programConfig.json");
		if (cwJsonResult) {
			d->GeneralConfigWidget->loadCWJson(cwJsonResult.value());
		}
		else {
			vgErrorF << "Failed to read program config widget json, error: " << Visindigo::Utility::FileOperation::errorCodeName(cwJsonResult.error());
		}
		d->GeneralConfigWidget->setTargetConfig(getPluginFolder().filePath("config.json"));
		connect(d->GeneralConfigWidget, &Visindigo::Widgets::ConfigWidget::comboBoxIndexChanged, this, [](const QString& node, int index, QString data) {
			vgDebug << node;
			if (node == "General.Theme") {
				VISTM->changeColorTheme(data);
			}
			else if (node == "General.UpdateChannel") {
				const QString metaCachePath = VIApp->getMainPlugin()->getPluginFolder().filePath("meta_cache");
				Visindigo::Utility::FileOperation::ErrorCode deleteResult = Visindigo::Utility::FileOperation::deleteFile(metaCachePath);
				if (deleteResult != Visindigo::Utility::FileOperation::Success && deleteResult != Visindigo::Utility::FileOperation::FileNotFound) {
					vgErrorF << "Failed to delete project meta cache: " << metaCachePath
						<< ", error: " << Visindigo::Utility::FileOperation::errorCodeName(deleteResult);
				}
			}
			});
		connect(d->GeneralConfigWidget, &Visindigo::Widgets::ConfigWidget::saved, this, &Visindigo::General::Plugin::reloadPluginConfig);
		d->ConfigWidget = new YSS::Editor::ProgramSettingsWidget(d->GeneralConfigWidget);
		vgDebug << getPluginFolder().filePath("config.json");
		VISTM->setStyleTemplatePriority({ "YSS" });
		VISTM->setColorSchemePriority({ "YSSEditor", "#Default" }); // NOTE: YSS does not have color scheme yet, this is for future us
	}

	void Main::onApplicationInit() {
		VISTM->changeColorTheme(getPluginConfig()->getString("Settings.General.Theme"));
		// 主题已经切换完成，此时装上的菜单玻璃会以最终的应用样式为底；
		// 顶栏菜单、控件右键菜单和 QTextEdit 的默认右键菜单都走这里，不用逐个替换 QMenu。
		Visindigo::Widgets::LiquidGlassMenuHelper::install();
		// 所有插件的 FileServer 都已注册完成，现在才能把用户保存的打开方式顺序应用回去。
		YSS::Editor::FileTypeOpenWith::applySavedOrders();
		const QMap<QString, Visindigo::General::PluginManager::LoadPluginResult> loadResults = VIPLM->getAllPluginLoadResults();
		if (YSS::Editor::PluginLoadFaultDialog::hasLoadFault(loadResults)) {
			YSS::Editor::PluginLoadFaultDialog dialog(loadResults);
			if (dialog.exec() != QDialog::Accepted) {
				// onApplicationInit() runs before the event loop starts, so quit() has no effect here.
				// Defer the quit until the event loop is running to shut down gracefully.
				QTimer::singleShot(0, qApp, []() { QCoreApplication::quit(); });
				return;
			}
		}
		YSS::ProjectPage::ProjectWin* projectWin = new YSS::ProjectPage::ProjectWin();
		projectWin->show();
	}

	void Main::onPluginDisable() {
		savePluginConfig();
		Visindigo::Widgets::LiquidGlassMenuHelper::uninstall();
	}

	void Main::onTest() {
		YSS::Test::LiquidGlassDragTestWidget* dragTest = new YSS::Test::LiquidGlassDragTestWidget();
		dragTest->show();
		Visindigo::AgentPage::AgentWin* agentWin = new Visindigo::AgentPage::AgentWin();
		agentWin->show();
	}

	void Main::releaseInstaller(){
		QString installerPath = QStandardPaths::writableLocation(QStandardPaths::HomeLocation) + 
		"/AppData/Local/TsingYayin/YayinStoryStudio/Installer/YSSInstaller.exe";
		bool needToRelease = false;
		if (not Visindigo::Utility::FileUtility::isFileExist(installerPath)) {
			vgDebug << "Installer not found at:" << installerPath;
			vgDebug << "Releasing installer...";
			needToRelease = true;
		}
		else {
			vgDebug << "Installer found at:" << installerPath;
			QDateTime installerLastModified = Visindigo::Utility::FileUtility::getFileModifyTime(installerPath);
			QDateTime currentInstallerLastModified = 
				Visindigo::Utility::FileUtility::getFileModifyTime(Visindigo::Utility::FileUtility::getProgramPath() + "/YSSInstaller.exe");
			if (installerLastModified < currentInstallerLastModified) {
				vgDebug << "Installer is outdated, releasing new version...";
				needToRelease = true;
			}
			else {
				vgDebug << "Installer is up to date.";
			}
		}
		if (needToRelease) {
			YSS::Editor::InstallerClient::releaseInstaller();
		}
	}
	QWidget* Main::getConfigWidget() {
		return d->ConfigWidget;
	}

	void Main::showConfigWidget(int page) {
		if (d->ConfigWidget == nullptr) {
			return;
		}
		if (page >= 0) {
			d->ConfigWidget->showPage(page);
		}
		d->ConfigWidget->setWindowModality(Qt::ApplicationModal);
		d->ConfigWidget->show();
		d->ConfigWidget->raise();
		d->ConfigWidget->activateWindow();
	}

	Main::~Main() {
		delete d;
	}

	Main* Main::getInstance() {
		return MainPrivate::Instance;
	}

	TestDragWidget::TestDragWidget(QWidget* parent) :QWidget(parent) {
		DragArea = new Visindigo::Widgets::DragWidget(this);
		Label1 = new QLabel("Test1", this);
		Label2 = new QLabel("Test2", this);
		Label3 = new QLabel("Test3", this);
		Label4 = new QLabel("Test4", this);
		DragArea->addWidget(Label1);
		DragArea->addWidget(Label2);
		DragArea->addWidget(Label3);
		DragArea->addWidget(Label4);
		this->setStyleSheet(R"(
	QWidget{
		border: 1px solid white;
	}
)");
	}
	void TestDragWidget::resizeEvent(QResizeEvent* event) {
		DragArea->setGeometry(0, 0, width(), height());
	}
}