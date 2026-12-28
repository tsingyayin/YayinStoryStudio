#ifndef YayinStoryStudio_Editor_MainEditor_SourceControlDiff_h
#define YayinStoryStudio_Editor_MainEditor_SourceControlDiff_h
#include <Editor/CodeDiff.h>
#include <Editor/FileServer.h>
#include <QtCore/qbytearray.h>
#include <QtCore/qhash.h>
#include <QtCore/qstring.h>

#define YSSVirtualFile_SourceControlDiff "YSS.MainEditor.SourceControlDiff"

namespace YSS::Editor {
	struct SourceControlDiffData {
		QByteArray OldData;
		QByteArray NewData;
	};

	// 内存中的待比较内容。虚拟文件路径只携带短键，避免把整份文件塞进路径字符串。
	class SourceControlDiffStore {
	public:
		static QString put(const QByteArray& oldData, const QByteArray& newData);
		static bool take(const QString& id, SourceControlDiffData& out);
	};

	class SourceControlDiffWidget : public YSSCore::Editor::CodeDiff {
		Q_OBJECT;
	public:
		explicit SourceControlDiffWidget(QWidget* parent = nullptr);
		virtual bool onVirtualOpen(const QString& ext, const QString& fileName, const QString& param) override;
	};

	class SourceControlDiffVFS : public YSSCore::Editor::FileServer {
		Q_OBJECT;
	public:
		explicit SourceControlDiffVFS(YSSCore::Editor::EditorPlugin* plugin);
		virtual YSSCore::Editor::FileEditWidget* onCreateFileEditWidget() override;
	};
}
#endif // YayinStoryStudio_Editor_MainEditor_SourceControlDiff_h
