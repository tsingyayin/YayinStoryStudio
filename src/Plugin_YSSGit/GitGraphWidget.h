#ifndef Plugin_YSSGit_GitGraphWidget_h
#define Plugin_YSSGit_GitGraphWidget_h
#include <Editor/FileEditWidget.h>
#include <Editor/FileServer.h>
#include <General/YSSURI.h>
#include <QtCore/qdatetime.h>
#include <QtCore/qlist.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>
#include <QtWidgets/qwidget.h>

#define YSSVirtualFile_GitGraph "YSS.Git.Graph"

namespace YSS::Git {
	struct GitCommitInfo {
		QString Hash;
		QStringList Parents;
		QString Author;
		QDateTime Date;
		QStringList Decorations;
		QString Subject;
		int Lane = 0;
	};

	struct GitBranchInfo {
		bool IsRemote = false;
		bool IsCurrent = false;
		QString ShortName;
		QString FullName;
		QString ObjectId;
		QString Upstream;
		QString Subject;
	};

	class GitGraphCanvas : public QWidget {
		Q_OBJECT;
	public:
		explicit GitGraphCanvas(QWidget* parent = nullptr);
		void setCommits(const QList<GitCommitInfo>& commits);
		const QList<GitCommitInfo>& getCommits() const;
		int getSelectedRow() const;
		QString getSelectedHash() const;
		void selectRow(int row);
		int commitRowAt(const QPoint& position) const;
		virtual QSize sizeHint() const override;
	signals:
		void selectionChanged(int row);
		void commitActivated(int row);
	protected:
		virtual void paintEvent(QPaintEvent* event) override;
		virtual void mousePressEvent(QMouseEvent* event) override;
		virtual void mouseDoubleClickEvent(QMouseEvent* event) override;
		virtual void wheelEvent(QWheelEvent* event) override;
	private:
		QList<GitCommitInfo> Commits;
		int MaxLane = 1;
		int SelectedRow = -1;
		int RowHeight = 48;
		int LaneWidth = 24;
		int GraphMargin = 14;
	};

	class GitGraphWidgetPrivate;
	class GitGraphWidget : public YSSCore::Editor::FileEditWidget {
		Q_OBJECT;
		friend class GitGraphWidgetPrivate;
	public:
		explicit GitGraphWidget(QWidget* parent = nullptr);
		virtual ~GitGraphWidget() override;
		virtual bool onVirtualOpen(const QString& ext, const QString& fileName, const QString& param) override;
	private:
		GitGraphWidgetPrivate* d;
	};

	class GitGraphFileServer : public YSSCore::Editor::FileServer {
		Q_OBJECT;
	public:
		explicit GitGraphFileServer(YSSCore::Editor::EditorPlugin* plugin);
		virtual YSSCore::Editor::FileEditWidget* onCreateFileEditWidget() override;
	};
}
#endif // Plugin_YSSGit_GitGraphWidget_h
