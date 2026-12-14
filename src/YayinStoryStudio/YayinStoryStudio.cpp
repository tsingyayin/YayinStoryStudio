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
#include <Utility/JsonConfig.h>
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
		// 把“通用外观”页里的液态玻璃参数同步到 LiquidGlassMenuHelper。
		// 设置窗口里的改动会即时预览，启动时也会调用一次应用已保存的值。
		void applyLiquidGlassAppearance();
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
			if (node == "Appearance.Theme") {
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
		// 液态玻璃参数改动即时应用到菜单浮层，方便在设置窗口里直接看到效果。
		connect(d->GeneralConfigWidget, &Visindigo::Widgets::ConfigWidget::sliderValueChanged,
			this, [this](const QString& node, int value) {
				if (node.startsWith("Appearance.")) {
					d->applyLiquidGlassAppearance();
				}
			});
		connect(d->GeneralConfigWidget, &Visindigo::Widgets::ConfigWidget::checkBoxChanged,
			this, [this](const QString& node, bool checked) {
				if (node.startsWith("Appearance.")) {
					d->applyLiquidGlassAppearance();
				}
			});
		connect(d->GeneralConfigWidget, &Visindigo::Widgets::ConfigWidget::saved, this, &Visindigo::General::Plugin::reloadPluginConfig);
		d->ConfigWidget = new YSS::Editor::ProgramSettingsWidget(d->GeneralConfigWidget);
		vgDebug << getPluginFolder().filePath("config.json");
		VISTM->setStyleTemplatePriority({ "YSS" });
		VISTM->setColorSchemePriority({ "YSSEditor", "#Default" }); // NOTE: YSS does not have color scheme yet, this is for future us
	}

	void Main::onApplicationInit() {
		// 颜色主题现在位于“通用外观”页。这里直接读设置窗口的配置快照，
		// 它已经带上了新配置项在 CWJson 里声明的默认值。
		Visindigo::Utility::JsonConfig* programConfig =
			d->GeneralConfigWidget ? d->GeneralConfigWidget->getConfig() : nullptr;
		if (programConfig != nullptr) {
			VISTM->changeColorTheme(programConfig->getString("Appearance.Theme"));
		}
		// 主题已经切换完成，此时装上的菜单玻璃会以最终的应用样式为底；
		// 顶栏菜单、控件右键菜单和 QTextEdit 的默认右键菜单都走这里，不用逐个替换 QMenu。
		Visindigo::Widgets::LiquidGlassMenuHelper::install();
		d->applyLiquidGlassAppearance();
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

	void MainPrivate::applyLiquidGlassAppearance() {
		using LGE = Visindigo::Widgets::LiquidGlassEffect;
		Visindigo::Widgets::LiquidGlassMenuHelper* helper =
			Visindigo::Widgets::LiquidGlassMenuHelper::instance();
		if (helper == nullptr || GeneralConfigWidget == nullptr) {
			return;
		}
		Visindigo::Utility::JsonConfig* config = GeneralConfigWidget->getConfig();
		if (config == nullptr) {
			return;
		}
		// 百分比存整数的项在这里换算成 0~1；其它值 LiquidGlassEffect 内部会再做钳制。
		LGE::EffectTypes effects;
		if (config->getBool("Appearance.GlassBlur")) {
			effects |= LGE::EffectType::Blur;
		}
		if (config->getBool("Appearance.GlassDistort")) {
			effects |= LGE::EffectType::NormalDistort;
		}
		if (config->getBool("Appearance.GlassDispersion")) {
			effects |= LGE::EffectType::DispersionDistort;
		}
		if (config->getBool("Appearance.GlassRimLight")) {
			effects |= LGE::EffectType::RimLight;
		}
		if (config->getBool("Appearance.GlassGlobalRim")) {
			effects |= LGE::EffectType::GlobalRim;
		}
		LGE::Appearance appearance;
		appearance.Effects = effects;
		appearance.BorderRadius = int(config->getInt("Appearance.GlassBorderRadius"));
		appearance.BlurRadius = int(config->getInt("Appearance.GlassBlurRadius"));
		appearance.DistortRadius = int(config->getInt("Appearance.GlassDistortRadius"));
		appearance.DistortStrength = double(config->getInt("Appearance.GlassDistortStrength"));
		appearance.Dispersion = config->getInt("Appearance.GlassDispersionStrength") / 100.0;
		appearance.Energy = config->getInt("Appearance.GlassDistortEnergy") / 100.0;
		// 菜单以外的玻璃表面（编辑器里的查找栏、补全列表、悬浮提示等）都跟随这份共享外观。
		// 这段要在菜单 helper 之前生效也无所谓：菜单自己管理参数，不继承共享外观。
		LGE::setDefaultAppearance(appearance);

		helper->setPanelOpacity(config->getInt("Appearance.GlassPanelOpacity") / 100.0);
		helper->setBorderRadius(appearance.BorderRadius);
		helper->setBlurRadius(appearance.BlurRadius);
		helper->setLiquidDistortRadius(appearance.DistortRadius);
		helper->setLiquidDistortStrength(appearance.DistortStrength);
		helper->setLiquidDistortDispersion(appearance.Dispersion);
		helper->setLiquidDistortEnergy(appearance.Energy);
		helper->setEffectTypes(appearance.Effects);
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