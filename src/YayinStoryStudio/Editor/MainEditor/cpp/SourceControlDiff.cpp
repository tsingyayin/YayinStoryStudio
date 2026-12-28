#include <General/Log.h>
#include <Utility/JsonConfig.h>
#include "Editor/MainEditor/SourceControlDiff.h"

namespace YSS::Editor {
	namespace {
		QHash<QString, SourceControlDiffData>& pendingDiffs() {
			static QHash<QString, SourceControlDiffData> store;
			return store;
		}

		qulonglong& nextDiffId() {
			static qulonglong id = 0;
			return id;
		}

		QStringList splitLines(const QByteArray& data) {
			QString text = QString::fromUtf8(data);
			if (text.startsWith(QChar(0xFEFF))) {
				text.remove(0, 1);
			}
			text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
			text.replace(QChar('\r'), QChar('\n'));
			QStringList lines = text.split(QChar('\n'));
			if (!lines.isEmpty() && lines.last().isEmpty()) {
				lines.removeLast();
			}
			return lines;
		}
	}

	QString SourceControlDiffStore::put(const QByteArray& oldData, const QByteArray& newData) {
		const QString id = QStringLiteral("scdiff-%1").arg(++nextDiffId());
		pendingDiffs().insert(id, SourceControlDiffData{ oldData, newData });
		return id;
	}

	bool SourceControlDiffStore::take(const QString& id, SourceControlDiffData& out) {
		if (!pendingDiffs().contains(id)) {
			return false;
		}
		out = pendingDiffs().take(id);
		return true;
	}

	SourceControlDiffWidget::SourceControlDiffWidget(QWidget* parent) : YSSCore::Editor::CodeDiff(parent) {
	}

	bool SourceControlDiffWidget::onVirtualOpen(const QString& ext, const QString& fileName, const QString& param) {
		Q_UNUSED(fileName);
		if (ext != QStringLiteral(YSSVirtualFile_SourceControlDiff)) {
			return false;
		}
		Visindigo::Utility::JsonConfig config(param);
		bool ok = false;
		const QString id = config.getValue(QStringLiteral("id"), &ok).toString();
		if (!ok || id.isEmpty()) {
			return false;
		}
		SourceControlDiffData data;
		if (!SourceControlDiffStore::take(id, data)) {
			return false;
		}
		setDiffSource(splitLines(data.OldData), splitLines(data.NewData));
		return true;
	}

	SourceControlDiffVFS::SourceControlDiffVFS(YSSCore::Editor::EditorPlugin* plugin) :
		YSSCore::Editor::FileServer("YSS Built-in Source Control Diff", "cn.yxgeneral.yss_builtin.sourceControlDiffVFS", plugin) {
		setEditorType(YSSCore::Editor::FileServer::BuiltInEditor);
		setSupportedFileExts({ YSSVirtualFile_SourceControlDiff });
		setAsVitrualFileServer(true);
		setListAsTool(false);
		setPreferredOrientation(YSSCore::Editor::FileServer::Horizontal_Wide);
	}

	YSSCore::Editor::FileEditWidget* SourceControlDiffVFS::onCreateFileEditWidget() {
		return new SourceControlDiffWidget();
	}
}
