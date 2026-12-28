#ifndef YayinStoryStudio_Editor_MainEditor_SourceControlPanel_h
#define YayinStoryStudio_Editor_MainEditor_SourceControlPanel_h
#include <Editor/FileEditWidget.h>
#include <Editor/FileServer.h>

#define YSSVirtualFile_SourceControl "YSS.MainEditor.SourceControl"

namespace YSS::Editor {
	class SourceControlPanelPrivate;

	class SourceControlVFS : public YSSCore::Editor::FileServer {
		Q_OBJECT;
	public:
		explicit SourceControlVFS(YSSCore::Editor::EditorPlugin* plugin);
		virtual YSSCore::Editor::FileEditWidget* onCreateFileEditWidget() override;
	};

	class SourceControlPanel : public YSSCore::Editor::FileEditWidget {
		Q_OBJECT;
	public:
		static SourceControlPanel* getInstance();
	public:
		explicit SourceControlPanel(QWidget* parent = nullptr);
		virtual ~SourceControlPanel() override;
		virtual bool onVirtualOpen(const QString& ext, const QString& fileName, const QString& param) override;
	private:
		SourceControlPanelPrivate* d;
	};
}
#endif // YayinStoryStudio_Editor_MainEditor_SourceControlPanel_h
