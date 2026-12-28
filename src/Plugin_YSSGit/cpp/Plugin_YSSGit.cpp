#include "Plugin_YSSGit.h"
#include "GitGraphWidget.h"
#include "GitSourceControlProvider.h"

namespace YSS::Git {
	Main::Main() : YSSCore::Editor::EditorPlugin("cn.yxgeneral.yayinstorystudio.plugin.yssgit") {
		setPluginVersion(Compiled_VIAPI_Version);
		setPluginName("YSS Git");
		setPluginAuthor({ "Tsing Yayin" });
		setPluginDescription("Git source control provider for Yayin Story Studio");
	}

	Main::~Main() {}

	void Main::onPluginEnable() {
		registerSourceControlProvider(new GitSourceControlProvider(this));
		registerFileServer(new GitGraphFileServer(this));
	}

	void Main::onPluginDisable() {}
}
