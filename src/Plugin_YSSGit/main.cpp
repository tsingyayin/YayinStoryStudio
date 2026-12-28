#include <General/Plugin.h>
#include "YSSGitCompileMacro.h"
#include "Plugin_YSSGit.h"

extern "C" YSSGitAPI Visindigo::General::Plugin* VisindigoPluginMain() {
	return new YSS::Git::Main();
}
#ifdef Q_OS_ANDROID
extern "C" YSSGitAPI Visindigo::General::Plugin* VisindigoPluginMain_YSSGit() {
	return VisindigoPluginMain();
}
#endif
