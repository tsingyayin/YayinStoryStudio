#ifndef Plugin_YSSGit_Plugin_YSSGit_h
#define Plugin_YSSGit_Plugin_YSSGit_h
#include <Editor/EditorPlugin.h>

namespace YSS::Git {
	class Main : public YSSCore::Editor::EditorPlugin {
		Q_OBJECT;
	public:
		Main();
		virtual ~Main();
		virtual void onPluginEnable() override;
		virtual void onPluginDisable() override;
	};
}
#endif // Plugin_YSSGit_Plugin_YSSGit_h
