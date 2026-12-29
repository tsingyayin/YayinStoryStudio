#include "GitGraphWidget.h"
#include "GitCommand.h"
#include "GitCommitWidget.h"
#include <Editor/FileServerManager.h>
#include <Editor/VirtualFilePath.h>
#include <General/Log.h>
#include <General/Plugin.h>
#include <General/VIApplication.h>
#include <General/YSSProject.h>
#include <SourceControl/SourceControl.h>
#include <SourceControl/SourceControlManager.h>
#include <SourceControl/SourceControlProvider.h>
#include <SourceControl/SourceControlResourceGroup.h>
#include <SourceControl/SourceControlResourceState.h>
#include <SourceControl/SourceControlStatusItem.h>
#include <Utility/JsonConfig.h>
#include <Widgets/ThemeManager.h>
#include <QtCore/qdir.h>
#include <QtCore/qpointer.h>
#include <QtCore/qset.h>
#include <QtCore/qtimer.h>
#include <QtGui/qclipboard.h>
#include <QtGui/qevent.h>
#include <QtGui/qfontmetrics.h>
#include <QtGui/qpainter.h>
#include <QtGui/qpainterpath.h>
#include <QtWidgets/qapplication.h>
#include <QtWidgets/qboxlayout.h>
#include <QtWidgets/qcheckbox.h>
#include <QtWidgets/qdialog.h>
#include <QtWidgets/qdialogbuttonbox.h>
#include <QtWidgets/qheaderview.h>
#include <QtWidgets/qlabel.h>
#include <QtWidgets/qlineedit.h>
#include <QtWidgets/qmenu.h>
#include <QtWidgets/qmessagebox.h>
#include <QtWidgets/qpushbutton.h>
#include <QtWidgets/qscrollarea.h>
#include <QtWidgets/qscrollbar.h>
#include <QtWidgets/qsplitter.h>
#include <QtWidgets/qtoolbar.h>
#include <QtWidgets/qtreewidget.h>
#include <functional>

namespace YSS::Git {
	namespace {
		const QString GraphLogFormat = QStringLiteral("%x1e%H%x00%P%x00%an%x00%aI%x00%D%x00%B");
		constexpr int DefaultGraphLimit = 1000;
		constexpr int GraphLimitStep = 1000;
		constexpr int LocalOverviewRole = -1;
		constexpr int RemoteOverviewRole = -2;
		const QString LocalOverviewText = QStringLiteral("本地总览");
		const QString RemoteOverviewText = QStringLiteral("远端总览");

		const QColor& laneColor(int lane) {
			static const QList<QColor> colors = {
				QColor(QStringLiteral("#4fc1ff")),
				QColor(QStringLiteral("#73c991")),
				QColor(QStringLiteral("#e2c08d")),
				QColor(QStringLiteral("#c586c0")),
				QColor(QStringLiteral("#d69d85")),
				QColor(QStringLiteral("#f14c4c")),
				QColor(QStringLiteral("#b5cea8")),
				QColor(QStringLiteral("#569cd6")),
				QColor(QStringLiteral("#ffb86c")),
				QColor(QStringLiteral("#8be9fd"))
			};
			return colors.at(qAbs(lane) % colors.size());
		}

		struct RefPill {
			QString Label;
			QColor Color;
		};

		RefPill parseRefPill(const QString& token, const QColor& accent) {
			RefPill pill;
			pill.Color = QColor(QStringLiteral("#b5cea8"));
			const QString trimmed = token.trimmed();
			// VS Code / Copilot 的 Agent Host 会把会话检查点存成 refs/agents/<session>/checkpoints/turn/<n>，
			// 这些不是用户分支，图谱上不显示。
			if (trimmed.startsWith(QStringLiteral("refs/agents/"))) {
				return pill;
			}
			if (trimmed.startsWith(QStringLiteral("HEAD -> "))) {
				QString name = trimmed.mid(QStringLiteral("HEAD -> ").size());
				if (name.startsWith(QStringLiteral("refs/heads/"))) {
					name = name.mid(QStringLiteral("refs/heads/").size());
				}
				pill.Label = QStringLiteral("HEAD → ") + name;
				pill.Color = accent;
			}
			else if (trimmed == QStringLiteral("HEAD")) {
				pill.Label = trimmed;
				pill.Color = accent;
			}
			else if (trimmed.startsWith(QStringLiteral("tag: "))) {
				QString name = trimmed.mid(QStringLiteral("tag: ").size());
				if (name.startsWith(QStringLiteral("refs/tags/"))) {
					name = name.mid(QStringLiteral("refs/tags/").size());
				}
				pill.Label = name;
				pill.Color = QColor(QStringLiteral("#e2c08d"));
			}
			else if (trimmed.startsWith(QStringLiteral("refs/heads/"))) {
				pill.Label = trimmed.mid(QStringLiteral("refs/heads/").size());
				pill.Color = QColor(QStringLiteral("#73c991"));
			}
			else if (trimmed.startsWith(QStringLiteral("refs/remotes/"))) {
				pill.Label = trimmed.mid(QStringLiteral("refs/remotes/").size());
				pill.Color = QColor(QStringLiteral("#4fc1ff"));
			}
			else {
				pill.Label = trimmed;
			}
			return pill;
		}

		QList<GitCommitInfo> parseGraphOutput(const QByteArray& output) {
			QList<GitCommitInfo> commits;
			const QList<QByteArray> records = output.split('\x1e');
			for (const QByteArray& record : records) {
				if (record.isEmpty()) {
					continue;
				}
				const QList<QByteArray> fields = record.split('\0');
				if (fields.size() < 6 || fields.at(0).isEmpty()) {
					continue;
				}
				GitCommitInfo commit;
				commit.Hash = QString::fromUtf8(fields.at(0));
				const QString parentText = QString::fromUtf8(fields.at(1));
				for (const QString& parent : parentText.split(QChar(' '), Qt::SkipEmptyParts)) {
					commit.Parents.append(parent);
				}
				commit.Author = QString::fromUtf8(fields.at(2));
				const QString dateText = QString::fromUtf8(fields.at(3));
				commit.Date = QDateTime::fromString(dateText, Qt::ISODateWithMs);
				if (!commit.Date.isValid()) {
					commit.Date = QDateTime::fromString(dateText, Qt::ISODate);
				}
				const QString decorationText = QString::fromUtf8(fields.at(4));
				for (const QString& token : decorationText.split(QStringLiteral(", "), Qt::SkipEmptyParts)) {
					if (!token.trimmed().isEmpty()) {
						commit.Decorations.append(token.trimmed());
					}
				}
				// 图谱只显示提交消息的第一行，正文留给提交详情页。
				QString message = QString::fromUtf8(fields.at(5));
				message.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
				message.replace(QChar('\r'), QChar('\n'));
				const int lineBreak = message.indexOf(QChar('\n'));
				commit.Subject = (lineBreak >= 0 ? message.left(lineBreak) : message).trimmed();
				commits.append(commit);
			}
			return commits;
		}

		QList<GitBranchInfo> parseBranchesOutput(const QByteArray& output) {
			QList<GitBranchInfo> branches;
			const QList<QByteArray> lines = output.split('\n');
			for (const QByteArray& line : lines) {
				if (line.trimmed().isEmpty()) {
					continue;
				}
				const QList<QByteArray> fields = line.split('\0');
				if (fields.size() < 7) {
					continue;
				}
				const QString symref = QString::fromUtf8(fields.at(5));
				if (!symref.isEmpty()) {
					continue;
				}
				GitBranchInfo branch;
				branch.IsCurrent = (fields.at(0).trimmed() == "*");
				branch.ShortName = QString::fromUtf8(fields.at(1));
				branch.FullName = QString::fromUtf8(fields.at(2));
				branch.ObjectId = QString::fromUtf8(fields.at(3));
				branch.Upstream = QString::fromUtf8(fields.at(4));
				branch.Subject = QString::fromUtf8(fields.at(6)).trimmed();
				branch.IsRemote = branch.FullName.startsWith(QStringLiteral("refs/remotes/"));
				if (branch.ShortName.isEmpty()) {
					continue;
				}
				branches.append(branch);
			}
			return branches;
		}

		QIcon branchIcon(bool current, bool remote) {
			QPixmap pixmap(12, 12);
			pixmap.fill(Qt::transparent);
			QPainter painter(&pixmap);
			painter.setRenderHint(QPainter::Antialiasing, true);
			QColor color = Visindigo::Widgets::ThemeManager::getPaletteAccentColor();
			if (!current) {
				color = remote ? QColor(QStringLiteral("#4fc1ff")) : QColor(QStringLiteral("#73c991"));
			}
			painter.setPen(Qt::NoPen);
			painter.setBrush(color);
			if (current) {
				painter.drawEllipse(QRect(2, 2, 8, 8));
			}
			else {
				painter.drawEllipse(QRect(3, 3, 6, 6));
			}
			painter.end();
			return QIcon(pixmap);
		}

		QIcon actionIcon(const QString& iconName) {
			QColor color = Visindigo::Widgets::ThemeManager::getPaletteTextColor();
			if (!color.isValid()) {
				color = QColor(QStringLiteral("#cccccc"));
			}
			return VIApp->getNamedFontIcon(iconName, 64, { color });
		}

		QAction* addSpacedToolBarAction(QToolBar* toolbar, const QString& iconName, const QString& text) {
			if (!toolbar->actions().isEmpty()) {
				auto* spacer = new QWidget(toolbar);
				spacer->setFixedWidth(2);
				spacer->setAttribute(Qt::WA_TransparentForMouseEvents);
				toolbar->addWidget(spacer);
			}
			return toolbar->addAction(actionIcon(iconName), text);
		}

		class ResponsiveHeaderWidget final : public QWidget {
		public:
			explicit ResponsiveHeaderWidget(QWidget* parent = nullptr) : QWidget(parent) {}
			std::function<void(int)> onResize;
		protected:
			virtual void resizeEvent(QResizeEvent* event) override {
				QWidget::resizeEvent(event);
				if (onResize) {
					onResize(event->size().width());
				}
			}
		};

		struct NewBranchRequest {
			QString Name;
			bool Checkout = true;
		};

		bool askNewBranch(GitGraphWidget* parent, const QString& baseText, NewBranchRequest& out) {
			QDialog dialog(parent);
			dialog.setWindowTitle(QStringLiteral("新建分支"));
			auto* layout = new QVBoxLayout(&dialog);
			layout->setSpacing(8);
			auto* info = new QLabel(QStringLiteral("分支起点：%1").arg(baseText), &dialog);
			layout->addWidget(info);
			auto* nameEdit = new QLineEdit(&dialog);
			nameEdit->setPlaceholderText(QStringLiteral("分支名称"));
			layout->addWidget(nameEdit);
			auto* checkoutBox = new QCheckBox(QStringLiteral("创建后切换到新分支"), &dialog);
			checkoutBox->setChecked(true);
			layout->addWidget(checkoutBox);
			auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
			layout->addWidget(buttons);
			QPushButton* okButton = buttons->button(QDialogButtonBox::Ok);
			okButton->setEnabled(false);
			QObject::connect(nameEdit, &QLineEdit::textChanged, &dialog, [okButton](const QString& text) {
				const QString trimmed = text.trimmed();
				okButton->setEnabled(!trimmed.isEmpty() && !trimmed.startsWith(QChar('-')));
			});
			QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
			QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
			nameEdit->setFocus();
			if (dialog.exec() != QDialog::Accepted) {
				return false;
			}
			out.Name = nameEdit->text().trimmed();
			out.Checkout = checkoutBox->isChecked();
			return !out.Name.isEmpty() && !out.Name.startsWith(QChar('-'));
		}
	}

	GitGraphCanvas::GitGraphCanvas(QWidget* parent) : QWidget(parent) {
		setMinimumHeight(200);
		setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		setMouseTracking(false);
	}

	void GitGraphCanvas::setCommits(const QList<GitCommitInfo>& commits) {
		Commits = commits;
		MaxLane = 1;
		SelectedRow = -1;
		if (!Commits.isEmpty()) {
			QStringList active;
			for (GitCommitInfo& commit : Commits) {
				QList<int> matches;
				for (int lane = 0; lane < active.size(); ++lane) {
					if (active.at(lane) == commit.Hash) {
						matches.append(lane);
					}
				}
				int primary = -1;
				if (matches.isEmpty()) {
					for (int lane = 0; lane < active.size(); ++lane) {
						if (active.at(lane).isEmpty()) {
							primary = lane;
							break;
						}
					}
					if (primary < 0) {
						primary = active.size();
						active.append(QString());
					}
					active[primary] = commit.Hash;
				}
				else {
					primary = matches.first();
					for (int k = 1; k < matches.size(); ++k) {
						active[matches.at(k)].clear();
					}
				}
				commit.Lane = primary;
				MaxLane = qMax(MaxLane, primary + 1);
				if (commit.Parents.isEmpty()) {
					active[primary].clear();
				}
				else {
					const QString firstParent = commit.Parents.first();
					active[primary] = firstParent;
					for (int p = 1; p < commit.Parents.size(); ++p) {
						const QString parent = commit.Parents.at(p);
						if (parent == firstParent) {
							continue;
						}
						int lane = -1;
						for (int j = 0; j < active.size(); ++j) {
							if (active.at(j) == parent) {
								lane = j;
								break;
							}
						}
						if (lane < 0) {
							for (int j = 0; j < active.size(); ++j) {
								if (active.at(j).isEmpty()) {
									lane = j;
									break;
								}
							}
						}
						if (lane < 0) {
							lane = active.size();
							active.append(QString());
						}
						active[lane] = parent;
						MaxLane = qMax(MaxLane, lane + 1);
					}
				}
			}
		}
		// 显式给画布设置内容高度，确保 QScrollArea 的滚动范围始终与提交数一致。
		setMinimumHeight(Commits.isEmpty() ? 200 : Commits.size() * RowHeight + 12);
		updateGeometry();
		update();
	}

	const QList<GitCommitInfo>& GitGraphCanvas::getCommits() const {
		return Commits;
	}

	int GitGraphCanvas::getSelectedRow() const {
		return SelectedRow;
	}

	QString GitGraphCanvas::getSelectedHash() const {
		if (SelectedRow < 0 || SelectedRow >= Commits.size()) {
			return QString();
		}
		return Commits.at(SelectedRow).Hash;
	}

	void GitGraphCanvas::selectRow(int row) {
		if (row < 0 || row >= Commits.size()) {
			row = -1;
		}
		if (SelectedRow != row) {
			SelectedRow = row;
			update();
			emit selectionChanged(SelectedRow);
		}
	}

	int GitGraphCanvas::commitRowAt(const QPoint& position) const {
		if (position.y() < 0) {
			return -1;
		}
		const int row = position.y() / RowHeight;
		return row >= 0 && row < Commits.size() ? row : -1;
	}

	QSize GitGraphCanvas::sizeHint() const {
		const int rows = Commits.isEmpty() ? 5 : Commits.size();
		return QSize(760, rows * RowHeight + 12);
	}

	void GitGraphCanvas::paintEvent(QPaintEvent* event) {
		Q_UNUSED(event);
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing, true);
		QColor background = palette().color(QPalette::Base);
		if (!background.isValid()) {
			background = QColor(30, 30, 30);
		}
		painter.fillRect(rect(), background);
		QColor textColor = Visindigo::Widgets::ThemeManager::getPaletteTextColor();
		if (!textColor.isValid()) {
			textColor = palette().color(QPalette::Text);
		}
		const QColor accent = Visindigo::Widgets::ThemeManager::getPaletteAccentColor();
		if (Commits.isEmpty()) {
			QColor muted = textColor;
			muted.setAlpha(150);
			painter.setPen(muted);
			painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("尚无提交"));
			return;
		}

		QHash<QString, int> rowOf;
		for (int i = 0; i < Commits.size(); ++i) {
			rowOf.insert(Commits.at(i).Hash, i);
		}
		auto laneX = [this](int lane) {
			return static_cast<qreal>(GraphMargin + lane * LaneWidth + LaneWidth / 2);
		};
		const qreal rowHeight = RowHeight;

		for (int i = 0; i < Commits.size(); ++i) {
			const GitCommitInfo& commit = Commits.at(i);
			const qreal x1 = laneX(commit.Lane);
			const qreal y1 = i * rowHeight + rowHeight / 2.0;
			for (const QString& parent : commit.Parents) {
				const auto it = rowOf.constFind(parent);
				if (it == rowOf.constEnd() || it.value() <= i) {
					continue;
				}
				const int parentRow = it.value();
				const qreal x2 = laneX(Commits.at(parentRow).Lane);
				const qreal y2 = parentRow * rowHeight + rowHeight / 2.0;
				QPen pen(laneColor(commit.Lane), 2.0);
				pen.setCapStyle(Qt::RoundCap);
				painter.setPen(pen);
				painter.setBrush(Qt::NoBrush);
				if (qAbs(x1 - x2) < 0.5) {
					painter.drawLine(QPointF(x1, y1), QPointF(x2, y2));
				}
				else {
					QPainterPath path;
					path.moveTo(x1, y1);
					const qreal midY = (y1 + y2) / 2.0;
					path.cubicTo(x1, midY, x2, midY, x2, y2);
					painter.drawPath(path);
				}
			}
		}

		if (SelectedRow >= 0 && SelectedRow < Commits.size()) {
			QColor selection = accent;
			selection.setAlpha(48);
			painter.setPen(Qt::NoPen);
			painter.setBrush(selection);
			painter.drawRoundedRect(QRectF(4, SelectedRow * rowHeight + 2, width() - 8, rowHeight - 4), 5, 5);
		}

		const int graphWidth = GraphMargin + qMin(MaxLane, 10) * LaneWidth + 8;
		const int infoLeft = graphWidth + 8;
		const int right = width() - 12;
		QFont subjectFont = font();
		QFont metaFont = font();
		if (metaFont.pointSizeF() > 0) {
			metaFont.setPointSizeF(qMax(7.5, metaFont.pointSizeF() - 1.0));
		}
		QFont pillFont = metaFont;
		if (pillFont.pointSizeF() > 0) {
			pillFont.setPointSizeF(qMax(7.0, pillFont.pointSizeF() - 0.5));
		}
		const QFontMetrics subjectMetrics(subjectFont);
		const QFontMetrics metaMetrics(metaFont);
		const QFontMetrics pillMetrics(pillFont);

		for (int i = 0; i < Commits.size(); ++i) {
			const GitCommitInfo& commit = Commits.at(i);
			const int y = i * RowHeight;
			const qreal cx = laneX(commit.Lane);
			const qreal cy = y + rowHeight / 2.0;
			painter.setPen(QPen(background, 2.0));
			painter.setBrush(laneColor(commit.Lane));
			const bool isMerge = commit.Parents.size() > 1;
			const qreal radius = isMerge ? 8.0 : 6.2;
			painter.drawEllipse(QPointF(cx, cy), radius, radius);
			if (isMerge) {
				painter.setPen(Qt::NoPen);
				painter.setBrush(background);
				painter.drawEllipse(QPointF(cx, cy), 2.6, 2.6);
			}

			int pillX = infoLeft;
			const int pillHeight = 17;
			const int pillTop = y + 5;
			for (const QString& token : commit.Decorations) {
				const RefPill pill = parseRefPill(token, accent);
				if (pill.Label.isEmpty()) {
					continue;
				}
				const int pillWidth = pillMetrics.horizontalAdvance(pill.Label) + 12;
				if (pillX + pillWidth > right - 48) {
					break;
				}
				QColor fill = pill.Color;
				fill.setAlpha(42);
				QColor outline = pill.Color;
				outline.setAlpha(150);
				painter.setPen(QPen(outline, 1.0));
				painter.setBrush(fill);
				painter.drawRoundedRect(QRectF(pillX, pillTop, pillWidth, pillHeight), 4, 4);
				painter.setFont(pillFont);
				painter.setPen(pill.Color);
				painter.drawText(QRect(pillX, pillTop, pillWidth, pillHeight), Qt::AlignCenter, pill.Label);
				pillX += pillWidth + 4;
			}
			int subjectX = pillX > infoLeft ? pillX + 2 : infoLeft;
			if (subjectX > right - 48) {
				subjectX = infoLeft;
			}
			painter.setFont(subjectFont);
			painter.setPen(textColor);
			const int subjectWidth = qMax(20, right - subjectX);
			const QString subject = subjectMetrics.elidedText(commit.Subject, Qt::ElideRight, subjectWidth);
			painter.drawText(QRect(subjectX, y + 3, subjectWidth, 20), Qt::AlignVCenter | Qt::AlignLeft, subject);

			QColor metaColor = textColor;
			metaColor.setAlpha(155);
			painter.setFont(metaFont);
			painter.setPen(metaColor);
			QStringList metaParts;
			if (!commit.Author.isEmpty()) {
				metaParts.append(commit.Author);
			}
			if (commit.Date.isValid()) {
				metaParts.append(commit.Date.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")));
			}
			metaParts.append(commit.Hash.left(7));
			const QString metaText = metaMetrics.elidedText(metaParts.join(QStringLiteral("  ·  ")), Qt::ElideRight,
				qMax(20, right - infoLeft));
			painter.drawText(QRect(infoLeft, y + 23, qMax(20, right - infoLeft), 18),
				Qt::AlignVCenter | Qt::AlignLeft, metaText);
		}
	}

	void GitGraphCanvas::mousePressEvent(QMouseEvent* event) {
		const int row = commitRowAt(event->position().toPoint());
		selectRow(row);
		QWidget::mousePressEvent(event);
	}

	void GitGraphCanvas::mouseDoubleClickEvent(QMouseEvent* event) {
		const int row = commitRowAt(event->position().toPoint());
		if (row >= 0) {
			selectRow(row);
			emit commitActivated(row);
		}
		QWidget::mouseDoubleClickEvent(event);
	}

	void GitGraphCanvas::wheelEvent(QWheelEvent* event) {
		if (auto* area = qobject_cast<QScrollArea*>(parentWidget())) {
			QScrollBar* bar = area->verticalScrollBar();
			int delta = event->pixelDelta().y();
			if (delta == 0) {
				// 标准滚轮一格 120，对应约三行提交。
				delta = event->angleDelta().y() * 3 * RowHeight / 120;
			}
			if (delta != 0 && bar->maximum() > bar->minimum()) {
				bar->setValue(bar->value() - delta);
				event->accept();
				return;
			}
		}
		QWidget::wheelEvent(event);
	}

	class GitGraphWidgetPrivate {
		friend class GitGraphWidget;
	public:
		enum class GraphView {
			Branch,
			LocalOverview,
			RemoteOverview
		};

		GitGraphWidget* q = nullptr;
		QToolBar* ToolBar = nullptr;
		QAction* ActionRefresh = nullptr;
		QAction* ActionNewBranch = nullptr;
		QAction* ActionSwitchBranch = nullptr;
		QAction* ActionMergeBranch = nullptr;
		QAction* ActionDeleteBranch = nullptr;
		QAction* ActionSync = nullptr;
		QAction* ActionPull = nullptr;
		QAction* ActionPush = nullptr;
		QAction* ActionLoadMore = nullptr;
		QLabel* RepoLabel = nullptr;
		QLabel* CurrentBranchLabel = nullptr;
		QLabel* CountLabel = nullptr;
		QTreeWidget* BranchTree = nullptr;
		QScrollArea* GraphScroll = nullptr;
		QSplitter* ContentSplitter = nullptr;
		GitGraphCanvas* Canvas = nullptr;
		QLabel* MessageLabel = nullptr;
		QWidget* WorkspacePromptWidget = nullptr;
		QLabel* WorkspacePromptLabel = nullptr;
		QHBoxLayout* WorkspacePromptButtonsLayout = nullptr;
		QTimer* ControlRefreshTimer = nullptr;
		QWidget* TopBar = nullptr;
		QHBoxLayout* TopFirstRowLayout = nullptr;
		QHBoxLayout* TopSecondRowLayout = nullptr;
		bool TopBarWide = true;
		bool UpdatingTopLayout = false;
		YSSCore::General::YSSURI RepositoryRoot;
		QList<GitCommitInfo> Commits;
		QList<GitBranchInfo> Branches;
		QString CurrentBranch;
		QString CurrentBranchFullName;
		// 图谱当前绘制范围：单个分支、本地分支总览或远端分支总览。
		GraphView ViewedMode = GraphView::Branch;
		// 单分支模式下绘制的分支引用；为空表示使用当前 HEAD。
		QString ViewedBranch;
		QString LastControlSignature;
		int BranchCommitCount = -1;
		int RepoCommitCount = -1;
		bool Busy = false;
		bool LoadingMessage = false;
		QString PendingMessage;
		bool PendingError = false;
		bool HasMoreCommits = false;
		quint64 Generation = 0;
		quint64 GraphGeneration = 0;
		quint64 BranchGeneration = 0;
		quint64 CountGeneration = 0;
		int GraphLimit = DefaultGraphLimit;

		void initUi();
		void connectSignals();
		void updateRepositoryContext();
		void clearPromptButtons();
		void updateWorkspacePrompt();
		void reloadAll();
		void reloadGraph();
		void reloadCounts();
		void reloadBranches();
		void applyGraph(const QList<GitCommitInfo>& commits, bool hasMore);
		void applyBranches(const QList<GitBranchInfo>& branches);
		void updateBranchTree();
		void updateHeader();
		void updateTopBarLayout(int availableWidth);
		void updateActionStates();
		void showMessage(const QString& message, bool error);
		bool selectedBranch(GitBranchInfo& out) const;
		QString controlSignature() const;
		void refreshSourceControlStatus();
		void runOperation(const QString& label, const QStringList& arguments, const QString& successMessage, bool resetView = false);
		void completeOperation(const QString& successMessage, bool resetView);
		void failOperation(const QString& label, const CommandResult& result);
		void onSync();
		void onNewBranch();
		void createBranchAt(const QString& base, const QString& baseText);
		void onSwitchBranch();
		void switchToBranch(const GitBranchInfo& branch);
		void onMergeBranch();
		void onDeleteBranch();
		void checkoutRemoteBranch(const GitBranchInfo& branch);
		void showBranchMenu(const QPoint& pos);
		void showGraphMenu(const QPoint& pos);
		void openCommitPage(int row);
	};

	void GitGraphWidgetPrivate::initUi() {
		q->setContentsMargins(0, 0, 0, 0);
		q->setMinimumWidth(300);
		auto* rootLayout = new QVBoxLayout(q);
		rootLayout->setContentsMargins(0, 0, 0, 0);
		rootLayout->setSpacing(0);

		auto* topBar = new ResponsiveHeaderWidget(q);
		TopBar = topBar;
		topBar->onResize = [this](int width) { updateTopBarLayout(width); };
		auto* topRootLayout = new QVBoxLayout(topBar);
		topRootLayout->setContentsMargins(0, 0, 0, 0);
		topRootLayout->setSpacing(0);
		TopFirstRowLayout = new QHBoxLayout();
		TopFirstRowLayout->setContentsMargins(0, 0, 0, 0);
		TopFirstRowLayout->setSpacing(8);
		TopSecondRowLayout = new QHBoxLayout();
		TopSecondRowLayout->setContentsMargins(0, 0, 0, 0);
		TopSecondRowLayout->setSpacing(8);
		TopSecondRowLayout->addStretch(1);
		topRootLayout->addLayout(TopFirstRowLayout);
		topRootLayout->addLayout(TopSecondRowLayout);
		ToolBar = new QToolBar(topBar);
		ToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
		ToolBar->setIconSize(QSize(20, 20));
		ToolBar->setContentsMargins(0, 0, 0, 0);
		ToolBar->setStyleSheet(QStringLiteral(
			"QToolBar { border: none; background: transparent; padding: 0px; }"
			"QToolBar QToolButton { min-width: 36px; min-height: 36px; padding: 0px; margin: 0px; }"));
		ActionRefresh = addSpacedToolBarAction(ToolBar, QStringLiteral("Refresh"), QStringLiteral("刷新"));
		ActionRefresh->setToolTip(QStringLiteral("重新读取分支、提交图谱与工作区状态"));
		ActionNewBranch = addSpacedToolBarAction(ToolBar, QStringLiteral("Add"), QStringLiteral("新建分支"));
		ActionNewBranch->setToolTip(QStringLiteral("在当前选中的提交或分支上创建新分支"));
		ActionSwitchBranch = addSpacedToolBarAction(ToolBar, QStringLiteral("Switch"), QStringLiteral("切换分支"));
		ActionSwitchBranch->setToolTip(QStringLiteral("切换到左侧选中的本地分支"));
		ActionMergeBranch = addSpacedToolBarAction(ToolBar, QStringLiteral("Flow"), QStringLiteral("合并到当前分支"));
		ActionMergeBranch->setToolTip(QStringLiteral("将左侧选中的本地分支合并到当前分支"));
		ActionDeleteBranch = addSpacedToolBarAction(ToolBar, QStringLiteral("Delete"), QStringLiteral("删除分支"));
		ActionDeleteBranch->setToolTip(QStringLiteral("删除左侧选中的本地分支（仅限已合并的安全删除）"));
		ActionLoadMore = addSpacedToolBarAction(ToolBar, QStringLiteral("ChevronDown"), QStringLiteral("加载更多"));
		ActionLoadMore->setToolTip(QStringLiteral("增加显示的提交数量上限"));
		ActionSync = addSpacedToolBarAction(ToolBar, QStringLiteral("Sync"), QStringLiteral("同步"));
		ActionSync->setToolTip(QStringLiteral("拉取当前分支的上游更新并推送本地提交（git pull --no-edit，然后 git push）"));
		ActionPull = addSpacedToolBarAction(ToolBar, QStringLiteral("Download"), QStringLiteral("拉取"));
		ActionPull->setToolTip(QStringLiteral("拉取当前分支的上游更新（git pull --no-edit）"));
		ActionPush = addSpacedToolBarAction(ToolBar, QStringLiteral("Upload"), QStringLiteral("推送"));
		ActionPush->setToolTip(QStringLiteral("推送当前分支到上游（git push）"));
		TopFirstRowLayout->addWidget(ToolBar);
		RepoLabel = new QLabel(topBar);
		QFont repoFont = RepoLabel->font();
		repoFont.setBold(true);
		RepoLabel->setFont(repoFont);
		TopFirstRowLayout->addWidget(RepoLabel);
		CurrentBranchLabel = new QLabel(topBar);
		CurrentBranchLabel->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(
			Visindigo::Widgets::ThemeManager::getPaletteAccentColor().name()));
		TopFirstRowLayout->addWidget(CurrentBranchLabel);
		TopFirstRowLayout->addStretch(1);
		CountLabel = new QLabel(topBar);
		TopFirstRowLayout->addWidget(CountLabel);
		rootLayout->addWidget(topBar);

		WorkspacePromptWidget = new QWidget(q);
		auto* promptLayout = new QVBoxLayout(WorkspacePromptWidget);
		promptLayout->setContentsMargins(24, 24, 24, 24);
		promptLayout->setSpacing(12);
		promptLayout->addStretch(1);
		WorkspacePromptLabel = new QLabel(WorkspacePromptWidget);
		WorkspacePromptLabel->setAlignment(Qt::AlignCenter);
		WorkspacePromptLabel->setWordWrap(true);
		WorkspacePromptLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
		promptLayout->addWidget(WorkspacePromptLabel);
		WorkspacePromptButtonsLayout = new QHBoxLayout();
		WorkspacePromptButtonsLayout->setSpacing(8);
		promptLayout->addLayout(WorkspacePromptButtonsLayout);
		promptLayout->addStretch(1);
		WorkspacePromptWidget->setVisible(false);
		rootLayout->addWidget(WorkspacePromptWidget, 1);

		auto* splitter = new QSplitter(Qt::Horizontal, q);
		ContentSplitter = splitter;
		auto* branchPanel = new QWidget(splitter);
		auto* branchLayout = new QVBoxLayout(branchPanel);
		branchLayout->setContentsMargins(4, 4, 4, 4);
		branchLayout->setSpacing(4);
		auto* branchTitle = new QLabel(QStringLiteral("分支"), branchPanel);
		QFont titleFont = branchTitle->font();
		titleFont.setBold(true);
		branchTitle->setFont(titleFont);
		branchLayout->addWidget(branchTitle);
		BranchTree = new QTreeWidget(branchPanel);
		BranchTree->setHeaderHidden(true);
		BranchTree->header()->setStretchLastSection(true);
		BranchTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
		BranchTree->setColumnWidth(0, 230);
		BranchTree->setUniformRowHeights(true);
		BranchTree->setTextElideMode(Qt::ElideMiddle);
		BranchTree->setRootIsDecorated(true);
		BranchTree->setSelectionMode(QAbstractItemView::SingleSelection);
		BranchTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
		BranchTree->setContextMenuPolicy(Qt::CustomContextMenu);
		branchLayout->addWidget(BranchTree, 1);
		branchPanel->setMinimumWidth(220);
		splitter->addWidget(branchPanel);

		GraphScroll = new QScrollArea(splitter);
		GraphScroll->setWidgetResizable(true);
		GraphScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		GraphScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		GraphScroll->verticalScrollBar()->setSingleStep(48);
		Canvas = new GitGraphCanvas(GraphScroll);
		GraphScroll->setWidget(Canvas);
		Canvas->setContextMenuPolicy(Qt::CustomContextMenu);
		splitter->addWidget(GraphScroll);
		splitter->setStretchFactor(0, 0);
		splitter->setStretchFactor(1, 1);
		splitter->setSizes({ 250, 520 });
		rootLayout->addWidget(splitter, 1);

		MessageLabel = new QLabel(q);
		MessageLabel->setWordWrap(true);
		MessageLabel->setContentsMargins(8, 3, 8, 4);
		MessageLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
		MessageLabel->setMinimumHeight(22);
		rootLayout->addWidget(MessageLabel);

		ControlRefreshTimer = new QTimer(q);
		ControlRefreshTimer->setSingleShot(true);
		ControlRefreshTimer->setInterval(300);
	}

	void GitGraphWidgetPrivate::connectSignals() {
		QObject::connect(ActionRefresh, &QAction::triggered, q, [this]() { reloadAll(); });
		QObject::connect(ActionNewBranch, &QAction::triggered, q, [this]() { onNewBranch(); });
		QObject::connect(ActionSwitchBranch, &QAction::triggered, q, [this]() { onSwitchBranch(); });
		QObject::connect(ActionMergeBranch, &QAction::triggered, q, [this]() { onMergeBranch(); });
		QObject::connect(ActionDeleteBranch, &QAction::triggered, q, [this]() { onDeleteBranch(); });
		QObject::connect(ActionLoadMore, &QAction::triggered, q, [this]() {
			GraphLimit += GraphLimitStep;
			reloadGraph();
		});
		QObject::connect(ActionSync, &QAction::triggered, q, [this]() { onSync(); });
		QObject::connect(ActionPull, &QAction::triggered, q, [this]() {
			runOperation(QStringLiteral("拉取"), { QStringLiteral("pull"), QStringLiteral("--no-edit") },
				QStringLiteral("拉取完成"));
		});
		QObject::connect(ActionPush, &QAction::triggered, q, [this]() {
			runOperation(QStringLiteral("推送"), { QStringLiteral("push") }, QStringLiteral("推送完成"));
		});
		QObject::connect(BranchTree, &QTreeWidget::itemClicked, q, [this](QTreeWidgetItem* item, int) {
			if (item == nullptr || !item->data(0, Qt::UserRole).isValid()) {
				return;
			}
			const int index = item->data(0, Qt::UserRole).toInt();
			if (index == LocalOverviewRole) {
				if (ViewedMode == GraphView::LocalOverview) {
					return;
				}
				ViewedMode = GraphView::LocalOverview;
				ViewedBranch.clear();
				updateHeader();
				reloadGraph();
				return;
			}
			if (index == RemoteOverviewRole) {
				if (ViewedMode == GraphView::RemoteOverview) {
					return;
				}
				ViewedMode = GraphView::RemoteOverview;
				ViewedBranch.clear();
				updateHeader();
				reloadGraph();
				return;
			}
			if (index < 0 || index >= Branches.size()) {
				return;
			}
			const GitBranchInfo& branch = Branches.at(index);
			if (ViewedMode == GraphView::Branch && ViewedBranch == branch.FullName) {
				return;
			}
			ViewedMode = GraphView::Branch;
			ViewedBranch = branch.FullName;
			updateHeader();
			reloadGraph();
		});
		QObject::connect(BranchTree, &QTreeWidget::itemDoubleClicked, q, [this](QTreeWidgetItem* item, int) {
			if (item == nullptr || !item->data(0, Qt::UserRole).isValid()) {
				return;
			}
			const int index = item->data(0, Qt::UserRole).toInt();
			if (index >= 0 && index < Branches.size() && !Busy) {
				const GitBranchInfo branch = Branches.at(index);
				if (branch.IsRemote) {
					checkoutRemoteBranch(branch);
				}
				else {
					switchToBranch(branch);
				}
			}
		});
		QObject::connect(BranchTree, &QTreeWidget::customContextMenuRequested, q, [this](const QPoint& pos) {
			showBranchMenu(pos);
		});
		QObject::connect(Canvas, &GitGraphCanvas::commitActivated, q, [this](int row) { openCommitPage(row); });
		QObject::connect(Canvas, &QWidget::customContextMenuRequested, q, [this](const QPoint& pos) {
			showGraphMenu(pos);
		});
		QObject::connect(ControlRefreshTimer, &QTimer::timeout, q, [this]() { reloadAll(); });

		QObject::connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::workspaceRootChanged, q,
			[this](const YSSCore::General::YSSURI&) { updateRepositoryContext(); });
		QObject::connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::providerRegistered, q,
			[this](YSSCore::SourceControl::SourceControlProvider*) { updateRepositoryContext(); });
		QObject::connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::providerUnregistered, q,
			[this](YSSCore::SourceControl::SourceControlProvider*) { updateRepositoryContext(); });
		QObject::connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::sourceControlAdded, q,
			[this](YSSCore::SourceControl::SourceControl*) { updateRepositoryContext(); });
		QObject::connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::sourceControlRemoved, q,
			[this](YSSCore::SourceControl::SourceControl*) { updateRepositoryContext(); });
		QObject::connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::providerWorkspaceNoticeChanged, q,
			[this](YSSCore::SourceControl::SourceControlProvider*) { updateRepositoryContext(); });
		QObject::connect(YSSSCM, &YSSCore::SourceControl::SourceControlManager::sourceControlChanged, q,
			[this](YSSCore::SourceControl::SourceControl* control) {
				if (control == nullptr || control->getRootUri() != RepositoryRoot || Busy) {
					return;
				}
				const QString signature = controlSignature();
				if (signature != LastControlSignature) {
					LastControlSignature = signature;
					if (ControlRefreshTimer != nullptr) {
						ControlRefreshTimer->start();
					}
				}
			});
	}

	QString GitGraphWidgetPrivate::controlSignature() const {
		QStringList parts;
		for (YSSCore::SourceControl::SourceControl* control : YSSSCM->getSourceControls()) {
			if (control->getRootUri() != RepositoryRoot) {
				continue;
			}
			parts << control->getCurrentBranch()
				<< QString::number(control->getAheadCount())
				<< QString::number(control->getBehindCount())
				<< QString::number(control->getModifiedFileCount());
			for (const auto& item : control->getStatusItems()) {
				parts << item.getStatusItemID() << item.getText();
			}
			for (const auto& group : control->getResourceGroups()) {
				parts << group.getGroupID();
				for (const auto& state : group.getResourceStates()) {
					parts << state.getUri().toString() << QString::number(static_cast<int>(state.getChangeType()));
				}
			}
		}
		return parts.join(QChar(0x1F));
	}

	void GitGraphWidgetPrivate::updateRepositoryContext() {
		YSSCore::General::YSSURI workspace = YSSSCM->getWorkspaceRoot();
		if (!workspace.isValid()) {
			if (YSSCore::General::YSSProject* project = YSSCore::General::YSSProject::getCurrentProject()) {
				workspace = project->getProjectFolder();
			}
		}
		YSSCore::General::YSSURI newRoot;
		if (workspace.isValid()) {
			if (YSSCore::SourceControl::SourceControl* control = YSSSCM->getSourceControlForUri(workspace)) {
				if (control->getRootUri().isLocal()) {
					newRoot = control->getRootUri();
				}
			}
		}
		if (newRoot != RepositoryRoot) {
			++Generation;
			RepositoryRoot = newRoot;
			Busy = false;
			Commits.clear();
			Branches.clear();
			CurrentBranch.clear();
			CurrentBranchFullName.clear();
			ViewedMode = GraphView::Branch;
			ViewedBranch.clear();
			BranchCommitCount = -1;
			RepoCommitCount = -1;
			LastControlSignature.clear();
			LoadingMessage = false;
			PendingMessage.clear();
			PendingError = false;
			Canvas->setCommits({});
			BranchTree->clear();
			if (RepositoryRoot.isValid()) {
				reloadAll();
			}
			else {
				updateHeader();
				updateActionStates();
			}
		}
		updateWorkspacePrompt();
	}

	void GitGraphWidgetPrivate::clearPromptButtons() {
		if (WorkspacePromptButtonsLayout == nullptr) {
			return;
		}
		while (QLayoutItem* item = WorkspacePromptButtonsLayout->takeAt(0)) {
			if (QWidget* widget = item->widget()) {
				widget->deleteLater();
			}
			delete item;
		}
	}

	void GitGraphWidgetPrivate::updateWorkspacePrompt() {
		clearPromptButtons();
		YSSCore::SourceControl::SourceControlProvider* promptProvider = nullptr;
		QString notice;
		QList<YSSCore::SourceControl::SourceControlAction> actions;
		if (!RepositoryRoot.isValid()) {
			for (YSSCore::SourceControl::SourceControlProvider* provider : YSSSCM->getProviders()) {
				const QString candidateNotice = provider->getWorkspaceNotice();
				const QList<YSSCore::SourceControl::SourceControlAction> candidateActions = provider->getWorkspaceActions();
				if (!candidateNotice.isEmpty() || !candidateActions.isEmpty()) {
					promptProvider = provider;
					notice = candidateNotice;
					actions = candidateActions;
					break;
				}
			}
		}
		if (!RepositoryRoot.isValid() && promptProvider != nullptr) {
			WorkspacePromptLabel->setText(notice);
			WorkspacePromptButtonsLayout->addStretch(1);
			for (const YSSCore::SourceControl::SourceControlAction& action : actions) {
				auto* button = new QPushButton(action.getLabel(), WorkspacePromptWidget);
				button->setToolTip(action.getToolTip());
				button->setEnabled(action.isEnabled());
				if (!action.getIcon().isNull()) {
					button->setIcon(action.getIcon());
				}
				const QString actionID = action.getActionID();
				QPointer<YSSCore::SourceControl::SourceControlProvider> providerPtr(promptProvider);
				QObject::connect(button, &QPushButton::clicked, q, [providerPtr, actionID]() {
					if (providerPtr) {
						providerPtr->executeWorkspaceAction(actionID);
					}
				});
				WorkspacePromptButtonsLayout->addWidget(button);
			}
			WorkspacePromptButtonsLayout->addStretch(1);
			WorkspacePromptWidget->setVisible(true);
			ContentSplitter->setVisible(false);
			MessageLabel->setVisible(false);
			return;
		}
		WorkspacePromptWidget->setVisible(false);
		ContentSplitter->setVisible(true);
		MessageLabel->setVisible(true);
		if (!RepositoryRoot.isValid()) {
			showMessage(QStringLiteral("当前工作区不是 Git 仓库"), true);
		}
	}

	void GitGraphWidgetPrivate::reloadAll() {
		if (!RepositoryRoot.isValid()) {
			return;
		}
		reloadBranches();
		reloadGraph();
	}

	void GitGraphWidgetPrivate::reloadBranches() {
		if (!RepositoryRoot.isValid()) {
			return;
		}
		const quint64 generation = Generation;
		const quint64 branchGeneration = ++BranchGeneration;
		const QString rootPath = RepositoryRoot.getLocalPath();
		QPointer<GitGraphWidget> self(q);
		runGit(rootPath,
			{ QStringLiteral("for-each-ref"),
			  QStringLiteral("--format=%(HEAD)%00%(refname:short)%00%(refname)%00%(objectname)%00%(upstream:short)%00%(symref)%00%(subject)"),
			  QStringLiteral("refs/heads"), QStringLiteral("refs/remotes") },
			q, [self, generation, branchGeneration](const CommandResult& result) {
				if (!self || generation != self->d->Generation || branchGeneration != self->d->BranchGeneration) {
					return;
				}
				if (!result.isSuccess()) {
					self->d->Branches.clear();
					self->d->updateBranchTree();
					self->d->updateHeader();
					return;
				}
				self->d->applyBranches(parseBranchesOutput(result.StandardOutput));
			});
	}

	void GitGraphWidgetPrivate::reloadGraph() {
		if (!RepositoryRoot.isValid()) {
			return;
		}
		if (!LoadingMessage) {
			showMessage(QStringLiteral("正在读取仓库…"), false);
			LoadingMessage = true;
		}
		const quint64 generation = Generation;
		const quint64 graphGeneration = ++GraphGeneration;
		const QString rootPath = RepositoryRoot.getLocalPath();
		const int limit = GraphLimit;
		const int queryLimit = limit + 1;
		reloadCounts();
		QPointer<GitGraphWidget> self(q);
		QStringList arguments;
		arguments << QStringLiteral("log");
		if (ViewedMode == GraphView::Branch) {
			const QString ref = ViewedBranch.isEmpty() ? QStringLiteral("HEAD") : ViewedBranch;
			arguments << ref;
		}
		else if (ViewedMode == GraphView::LocalOverview) {
			arguments << QStringLiteral("--branches") << QStringLiteral("--tags") << QStringLiteral("HEAD");
		}
		else {
			arguments << QStringLiteral("--remotes");
		}
		arguments << QStringLiteral("--topo-order") << QStringLiteral("--date-order")
			<< QStringLiteral("--decorate=full") << QStringLiteral("-z")
			<< QStringLiteral("--max-count=%1").arg(queryLimit)
			<< QStringLiteral("--format=") + GraphLogFormat;
		// 单分支模式只沿选中的分支遍历；总览模式沿用以前的整类引用遍历。
		// 不要使用 --all，否则会把 refs/agents 等工具内部引用纳入历史。
		runGit(rootPath, arguments,
			q, [self, generation, graphGeneration, limit](const CommandResult& result) {
				if (!self || generation != self->d->Generation || graphGeneration != self->d->GraphGeneration) {
					return;
				}
				if (!result.isSuccess()) {
					const QString error = QString::fromUtf8(result.StandardError);
					if (error.contains(QStringLiteral("does not have any commits yet"), Qt::CaseInsensitive)
						|| error.contains(QStringLiteral("bad default revision"), Qt::CaseInsensitive)
						|| error.contains(QStringLiteral("unknown revision"), Qt::CaseInsensitive)
						|| error.contains(QStringLiteral("ambiguous argument 'HEAD'"), Qt::CaseInsensitive)) {
						self->d->applyGraph({}, false);
						return;
					}
					self->d->LoadingMessage = false;
					self->d->showMessage(QStringLiteral("读取提交图谱失败：%1").arg(result.errorText()), true);
					self->d->applyGraph({}, false);
					return;
				}
				self->d->LoadingMessage = false;
				QList<GitCommitInfo> commits = parseGraphOutput(result.StandardOutput);
				const bool hasMore = commits.size() > limit;
				if (hasMore) {
					commits = commits.mid(0, limit);
				}
				self->d->applyGraph(commits, hasMore);
			});
	}

	void GitGraphWidgetPrivate::reloadCounts() {
		if (!RepositoryRoot.isValid()) {
			return;
		}
		const quint64 generation = Generation;
		const quint64 countGeneration = ++CountGeneration;
		const QString rootPath = RepositoryRoot.getLocalPath();
		QStringList countArguments;
		countArguments << QStringLiteral("rev-list") << QStringLiteral("--count");
		if (ViewedMode == GraphView::Branch) {
			countArguments << (ViewedBranch.isEmpty() ? QStringLiteral("HEAD") : ViewedBranch);
		}
		else if (ViewedMode == GraphView::LocalOverview) {
			countArguments << QStringLiteral("--branches") << QStringLiteral("--tags") << QStringLiteral("HEAD");
		}
		else {
			countArguments << QStringLiteral("--remotes");
		}
		BranchCommitCount = -1;
		RepoCommitCount = -1;
		updateHeader();
		QPointer<GitGraphWidget> self(q);
		runGit(rootPath, countArguments, q,
			[self, generation, countGeneration](const CommandResult& result) {
				if (!self || generation != self->d->Generation || countGeneration != self->d->CountGeneration) {
					return;
				}
				if (result.isSuccess()) {
					bool ok = false;
					const int count = QString::fromUtf8(result.StandardOutput).trimmed().toInt(&ok);
					if (ok) {
						self->d->BranchCommitCount = count;
					}
				}
				else if (self->d->Commits.isEmpty()) {
					self->d->BranchCommitCount = 0;
				}
				self->d->updateHeader();
			});
		// 全仓库统计沿用图谱的提交范围，避免把 refs/agents 等内部引用计入。
		runGit(rootPath,
			{ QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("--branches"),
			  QStringLiteral("--remotes"), QStringLiteral("--tags"), QStringLiteral("HEAD") },
			q, [self, generation, countGeneration](const CommandResult& result) {
				if (!self || generation != self->d->Generation || countGeneration != self->d->CountGeneration) {
					return;
				}
				if (result.isSuccess()) {
					bool ok = false;
					const int count = QString::fromUtf8(result.StandardOutput).trimmed().toInt(&ok);
					if (ok) {
						self->d->RepoCommitCount = count;
					}
				}
				else if (self->d->Commits.isEmpty()) {
					self->d->RepoCommitCount = 0;
				}
				self->d->updateHeader();
			});
	}

	void GitGraphWidgetPrivate::applyGraph(const QList<GitCommitInfo>& commits, bool hasMore) {
		Commits = commits;
		HasMoreCommits = hasMore;
		Canvas->setCommits(Commits);
		updateHeader();
		updateActionStates();
		if (!PendingMessage.isEmpty()) {
			showMessage(PendingMessage, PendingError);
			PendingMessage.clear();
			PendingError = false;
		}
		else if (MessageLabel->text().startsWith(QStringLiteral("正在读取"))) {
			MessageLabel->clear();
		}
	}

	void GitGraphWidgetPrivate::applyBranches(const QList<GitBranchInfo>& branches) {
		Branches = branches;
		CurrentBranch.clear();
		CurrentBranchFullName.clear();
		for (const GitBranchInfo& branch : Branches) {
			if (branch.IsCurrent) {
				CurrentBranch = branch.ShortName;
				CurrentBranchFullName = branch.FullName;
				break;
			}
		}
		const QString previousViewed = ViewedBranch;
		const GraphView previousMode = ViewedMode;
		if (ViewedMode == GraphView::Branch) {
			bool viewedStillExists = false;
			for (const GitBranchInfo& branch : Branches) {
				if (branch.FullName == ViewedBranch) {
					viewedStillExists = true;
					break;
				}
			}
			if (!viewedStillExists) {
				ViewedBranch = CurrentBranchFullName;
			}
		}
		updateBranchTree();
		updateHeader();
		updateActionStates();
		// 之前查看的分支被删除后，图谱需要切回当前分支重新绘制。
		if (previousMode == GraphView::Branch && !previousViewed.isEmpty()
			&& (previousViewed != ViewedBranch || ViewedMode != GraphView::Branch)) {
			reloadGraph();
		}
	}

	void GitGraphWidgetPrivate::updateBranchTree() {
		QString selectedName;
		if (QTreeWidgetItem* current = BranchTree->currentItem()) {
			if (current->data(0, Qt::UserRole).isValid()) {
				const int index = current->data(0, Qt::UserRole).toInt();
				if (index >= 0 && index < Branches.size()) {
					selectedName = Branches.at(index).FullName;
				}
			}
		}
		BranchTree->clear();
		QTreeWidgetItem* localRoot = new QTreeWidgetItem(BranchTree, { QStringLiteral("本地分支") });
		localRoot->setFlags(Qt::ItemIsEnabled);
		QFont localFont = localRoot->font(0);
		localFont.setBold(true);
		localRoot->setFont(0, localFont);
		QTreeWidgetItem* remoteRoot = new QTreeWidgetItem(BranchTree, { QStringLiteral("远端分支") });
		remoteRoot->setFlags(Qt::ItemIsEnabled);
		remoteRoot->setFont(0, localFont);
		auto* localOverviewItem = new QTreeWidgetItem(localRoot, { LocalOverviewText });
		localOverviewItem->setData(0, Qt::UserRole, LocalOverviewRole);
		localOverviewItem->setToolTip(0, QStringLiteral("查看所有本地分支的提交图谱"));
		auto* remoteOverviewItem = new QTreeWidgetItem(remoteRoot, { RemoteOverviewText });
		remoteOverviewItem->setData(0, Qt::UserRole, RemoteOverviewRole);
		remoteOverviewItem->setToolTip(0, QStringLiteral("查看所有远端分支的提交图谱"));
		QTreeWidgetItem* restoreItem = nullptr;
		QTreeWidgetItem* currentItem = nullptr;
		if (ViewedMode == GraphView::LocalOverview) {
			restoreItem = localOverviewItem;
		}
		else if (ViewedMode == GraphView::RemoteOverview) {
			restoreItem = remoteOverviewItem;
		}
		for (int i = 0; i < Branches.size(); ++i) {
			const GitBranchInfo& branch = Branches.at(i);
			QTreeWidgetItem* parent = branch.IsRemote ? remoteRoot : localRoot;
			auto* item = new QTreeWidgetItem(parent, { branch.ShortName });
			item->setData(0, Qt::UserRole, i);
			item->setIcon(0, branchIcon(branch.IsCurrent, branch.IsRemote));
			QFont font = item->font(0);
			font.setBold(branch.IsCurrent);
			item->setFont(0, font);
			QString tip = branch.IsRemote ? QStringLiteral("远端分支：%1") : QStringLiteral("本地分支：%1");
			tip = tip.arg(branch.ShortName);
			if (!branch.Upstream.isEmpty()) {
				tip += QStringLiteral("\n上游：%1").arg(branch.Upstream);
			}
			if (!branch.Subject.isEmpty()) {
				tip += QStringLiteral("\n最新提交：%1").arg(branch.Subject);
			}
			item->setToolTip(0, tip);
			if (ViewedMode == GraphView::Branch && branch.FullName == selectedName) {
				restoreItem = item;
			}
			if (branch.IsCurrent) {
				currentItem = item;
			}
		}
		localRoot->setExpanded(true);
		remoteRoot->setExpanded(true);
		if (restoreItem != nullptr) {
			BranchTree->setCurrentItem(restoreItem);
		}
		else if (ViewedMode == GraphView::Branch && currentItem != nullptr) {
			BranchTree->setCurrentItem(currentItem);
		}
	}

	void GitGraphWidgetPrivate::updateTopBarLayout(int availableWidth) {
		if (UpdatingTopLayout || TopBar == nullptr || TopFirstRowLayout == nullptr
			|| TopSecondRowLayout == nullptr || ToolBar == nullptr || availableWidth <= 0) {
			return;
		}
		const int spacing = TopFirstRowLayout->spacing();
		const int neededWidth = ToolBar->sizeHint().width() + RepoLabel->sizeHint().width()
			+ CurrentBranchLabel->sizeHint().width() + CountLabel->sizeHint().width() + spacing * 4;
		const bool shouldBeWide = availableWidth >= neededWidth;
		if (shouldBeWide == TopBarWide) {
			return;
		}
		UpdatingTopLayout = true;
		if (shouldBeWide) {
			TopSecondRowLayout->removeWidget(ToolBar);
			TopFirstRowLayout->insertWidget(0, ToolBar);
		}
		else {
			TopFirstRowLayout->removeWidget(ToolBar);
			TopSecondRowLayout->insertWidget(0, ToolBar);
		}
		TopBarWide = shouldBeWide;
		UpdatingTopLayout = false;
		if (TopBar != nullptr) {
			TopBar->updateGeometry();
		}
	}

	void GitGraphWidgetPrivate::updateHeader() {
		if (!RepositoryRoot.isValid()) {
			RepoLabel->setText(QStringLiteral("Git"));
			CurrentBranchLabel->clear();
			CountLabel->clear();
			if (TopBar != nullptr) {
				updateTopBarLayout(TopBar->width());
			}
			return;
		}
		const QString name = RepositoryRoot.getFileName();
		RepoLabel->setText(name.isEmpty() ? RepositoryRoot.getLocalPath() : name);
		RepoLabel->setToolTip(RepositoryRoot.getLocalPath());
		CurrentBranchLabel->setText(!CurrentBranch.isEmpty()
			? QStringLiteral("当前分支：%1").arg(CurrentBranch)
			: (Commits.isEmpty() ? QStringLiteral("尚无提交") : QStringLiteral("分离 HEAD")));
		const bool viewingOtherBranch = ViewedMode == GraphView::Branch
			&& !ViewedBranch.isEmpty() && ViewedBranch != CurrentBranchFullName;
		QString viewedName = ViewedBranch;
		if (viewedName.startsWith(QStringLiteral("refs/heads/"))) {
			viewedName = viewedName.mid(QStringLiteral("refs/heads/").size());
		}
		else if (viewedName.startsWith(QStringLiteral("refs/remotes/"))) {
			viewedName = viewedName.mid(QStringLiteral("refs/remotes/").size());
		}
		else if (viewedName.startsWith(QStringLiteral("refs/tags/"))) {
			viewedName = viewedName.mid(QStringLiteral("refs/tags/").size());
		}
		const QString branchCount = BranchCommitCount >= 0 ? QString::number(BranchCommitCount) : QStringLiteral("…");
		const QString repoCount = RepoCommitCount >= 0 ? QString::number(RepoCommitCount) : QStringLiteral("…");
		QString branchPart;
		if (ViewedMode == GraphView::LocalOverview) {
			branchPart = QStringLiteral("本地总览：%1 个提交").arg(branchCount);
		}
		else if (ViewedMode == GraphView::RemoteOverview) {
			branchPart = QStringLiteral("远端总览：%1 个提交").arg(branchCount);
		}
		else if (viewingOtherBranch) {
			branchPart = QStringLiteral("查看分支 %1：%2 个提交").arg(viewedName, branchCount);
		}
		else {
			branchPart = QStringLiteral("当前分支：%1 个提交").arg(branchCount);
		}
		CountLabel->setText(QStringLiteral("%1  ·  全仓库：%2 个提交").arg(branchPart, repoCount));
		QString countToolTip = QStringLiteral("当前视图范围的提交总数，以及全仓库（所有本地分支、远端分支与标签）可达的提交总数");
		if (HasMoreCommits) {
			countToolTip += QStringLiteral("\n图谱当前显示 %1 个提交，可点击“加载更多”查看更早的提交").arg(Commits.size());
		}
		CountLabel->setToolTip(countToolTip);
		CountLabel->setMaximumWidth(520);
		if (TopBar != nullptr) {
			updateTopBarLayout(TopBar->width());
		}
	}

	void GitGraphWidgetPrivate::updateActionStates() {
		const bool ready = RepositoryRoot.isValid() && !Busy;
		ActionRefresh->setEnabled(ready);
		ActionSync->setEnabled(ready);
		ActionPull->setEnabled(ready);
		ActionPush->setEnabled(ready);
		ActionLoadMore->setEnabled(ready && HasMoreCommits);
		ActionNewBranch->setEnabled(ready);
		ActionSwitchBranch->setEnabled(ready);
		ActionMergeBranch->setEnabled(ready);
		ActionDeleteBranch->setEnabled(ready);
		BranchTree->setEnabled(ready);
	}

	void GitGraphWidgetPrivate::showMessage(const QString& message, bool error) {
		MessageLabel->setText(message);
		MessageLabel->setToolTip(message);
		MessageLabel->setStyleSheet(error
			? QStringLiteral("QLabel { color: #f14c4c; }")
			: QStringLiteral("QLabel { color: %1; }").arg(Visindigo::Widgets::ThemeManager::getPaletteTextColor().name()));
	}

	bool GitGraphWidgetPrivate::selectedBranch(GitBranchInfo& out) const {
		QTreeWidgetItem* item = BranchTree->currentItem();
		if (item == nullptr || !item->data(0, Qt::UserRole).isValid()) {
			return false;
		}
		const int index = item->data(0, Qt::UserRole).toInt();
		if (index < 0 || index >= Branches.size()) {
			return false;
		}
		out = Branches.at(index);
		return true;
	}

	void GitGraphWidgetPrivate::refreshSourceControlStatus() {
		for (YSSCore::SourceControl::SourceControl* control : YSSSCM->getSourceControls()) {
			if (control->getRootUri() == RepositoryRoot) {
				control->executeAction(QStringLiteral("git.refresh"));
				break;
			}
		}
	}

	void GitGraphWidgetPrivate::runOperation(const QString& label, const QStringList& arguments,
		const QString& successMessage, bool resetView) {
		if (Busy || !RepositoryRoot.isValid()) {
			return;
		}
		Busy = true;
		LoadingMessage = false;
		updateActionStates();
		showMessage(QStringLiteral("正在%1…").arg(label), false);
		const quint64 generation = Generation;
		const QString rootPath = RepositoryRoot.getLocalPath();
		QPointer<GitGraphWidget> self(q);
		runGit(rootPath, arguments, q,
			[self, generation, label, successMessage, resetView](const CommandResult& result) {
				if (!self || generation != self->d->Generation) {
					return;
				}
				if (result.isSuccess()) {
					self->d->completeOperation(successMessage, resetView);
				}
				else {
					self->d->failOperation(label, result);
				}
			});
	}

	void GitGraphWidgetPrivate::completeOperation(const QString& successMessage, bool resetView) {
		Busy = false;
		updateActionStates();
		if (resetView) {
			ViewedMode = GraphView::Branch;
			ViewedBranch.clear();
		}
		PendingMessage = successMessage;
		PendingError = false;
		refreshSourceControlStatus();
		reloadAll();
	}

	void GitGraphWidgetPrivate::failOperation(const QString& label, const CommandResult& result) {
		Busy = false;
		updateActionStates();
		QString error = result.errorText();
		const QString output = QString::fromUtf8(result.StandardOutput).trimmed();
		if (!output.isEmpty()) {
			error = output + QStringLiteral("\n") + error;
		}
		PendingMessage = QStringLiteral("%1失败：%2").arg(label, error);
		PendingError = true;
		vgWarningF << "Git graph:" << label << "failed:" << result.errorText();
		refreshSourceControlStatus();
		reloadAll();
	}

	void GitGraphWidgetPrivate::onSync() {
		if (Busy || !RepositoryRoot.isValid()) {
			return;
		}
		Busy = true;
		LoadingMessage = false;
		updateActionStates();
		showMessage(QStringLiteral("正在同步…"), false);
		const quint64 generation = Generation;
		const QString rootPath = RepositoryRoot.getLocalPath();
		QPointer<GitGraphWidget> self(q);
		runGit(rootPath, { QStringLiteral("pull"), QStringLiteral("--no-edit") }, q,
			[self, generation, rootPath](const CommandResult& pullResult) {
				if (!self || generation != self->d->Generation) {
					return;
				}
				if (!pullResult.isSuccess()) {
					self->d->failOperation(QStringLiteral("同步"), pullResult);
					return;
				}
				self->d->showMessage(QStringLiteral("正在推送…"), false);
				runGit(rootPath, { QStringLiteral("push") }, self.data(), [self, generation](const CommandResult& pushResult) {
					if (!self || generation != self->d->Generation) {
						return;
					}
					if (!pushResult.isSuccess()) {
						self->d->failOperation(QStringLiteral("同步"), pushResult);
						return;
					}
					self->d->completeOperation(QStringLiteral("同步完成"), false);
				});
			});
	}

	void GitGraphWidgetPrivate::onNewBranch() {
		QString base;
		QString baseText;
		if (Canvas->getSelectedRow() >= 0 && Canvas->getSelectedRow() < Commits.size()) {
			const GitCommitInfo& commit = Commits.at(Canvas->getSelectedRow());
			base = commit.Hash;
			baseText = QStringLiteral("%1 %2").arg(commit.Hash.left(7), commit.Subject);
		}
		else {
			GitBranchInfo branch;
			if (selectedBranch(branch)) {
				base = branch.ShortName;
				baseText = branch.ShortName;
			}
			else if (!CurrentBranch.isEmpty()) {
				base = CurrentBranch;
				baseText = CurrentBranch;
			}
			else {
				baseText = QStringLiteral("HEAD");
			}
		}
		createBranchAt(base, baseText);
	}

	void GitGraphWidgetPrivate::createBranchAt(const QString& base, const QString& baseText) {
		NewBranchRequest request;
		if (!askNewBranch(q, baseText, request)) {
			return;
		}
		QStringList arguments;
		if (request.Checkout) {
			arguments << QStringLiteral("checkout") << QStringLiteral("-b") << request.Name;
			if (!base.isEmpty()) {
				arguments << base;
			}
		}
		else {
			arguments << QStringLiteral("branch") << request.Name;
			if (!base.isEmpty()) {
				arguments << base;
			}
		}
		runOperation(QStringLiteral("新建分支"), arguments,
			QStringLiteral("已创建分支 %1").arg(request.Name), request.Checkout);
	}

	void GitGraphWidgetPrivate::onSwitchBranch() {
		GitBranchInfo branch;
		if (!selectedBranch(branch)) {
			showMessage(QStringLiteral("请先在左侧分支列表中选择一个本地分支"), true);
			return;
		}
		if (branch.IsRemote) {
			checkoutRemoteBranch(branch);
			return;
		}
		switchToBranch(branch);
	}

	void GitGraphWidgetPrivate::switchToBranch(const GitBranchInfo& branch) {
		if (branch.IsCurrent) {
			showMessage(QStringLiteral("已经位于分支 %1").arg(branch.ShortName), false);
			return;
		}
		runOperation(QStringLiteral("切换分支"), { QStringLiteral("checkout"), branch.ShortName },
			QStringLiteral("已切换到分支 %1").arg(branch.ShortName), true);
	}

	void GitGraphWidgetPrivate::checkoutRemoteBranch(const GitBranchInfo& branch) {
		if (branch.ShortName.contains(QStringLiteral("/HEAD"))) {
			showMessage(QStringLiteral("不能检出远端默认分支的符号引用"), true);
			return;
		}
		runOperation(QStringLiteral("检出远端分支"), { QStringLiteral("checkout"), QStringLiteral("--track"), branch.ShortName },
			QStringLiteral("已检出远端分支 %1").arg(branch.ShortName), true);
	}

	void GitGraphWidgetPrivate::onMergeBranch() {
		GitBranchInfo branch;
		if (!selectedBranch(branch) || branch.IsRemote) {
			showMessage(QStringLiteral("请先在左侧选择一个本地分支"), true);
			return;
		}
		if (branch.IsCurrent) {
			showMessage(QStringLiteral("不能将当前分支合并到自身"), true);
			return;
		}
		const QString target = CurrentBranch.isEmpty() ? QStringLiteral("当前 HEAD") : CurrentBranch;
		if (QMessageBox::question(q, QStringLiteral("合并分支"),
			QStringLiteral("将分支“%1”合并到%2？").arg(branch.ShortName, target),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
			return;
		}
		runOperation(QStringLiteral("合并分支"), { QStringLiteral("merge"), QStringLiteral("--no-edit"), branch.ShortName },
			QStringLiteral("已合并分支 %1").arg(branch.ShortName), true);
	}

	void GitGraphWidgetPrivate::onDeleteBranch() {
		GitBranchInfo branch;
		if (!selectedBranch(branch) || branch.IsRemote) {
			showMessage(QStringLiteral("请先在左侧选择一个本地分支"), true);
			return;
		}
		if (branch.IsCurrent) {
			showMessage(QStringLiteral("不能删除当前所在的分支"), true);
			return;
		}
		if (QMessageBox::question(q, QStringLiteral("删除分支"),
			QStringLiteral("确定要删除本地分支“%1”吗？").arg(branch.ShortName),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
			return;
		}
		runOperation(QStringLiteral("删除分支"), { QStringLiteral("branch"), QStringLiteral("-d"), branch.ShortName },
			QStringLiteral("已删除分支 %1").arg(branch.ShortName), true);
	}

	void GitGraphWidgetPrivate::showBranchMenu(const QPoint& pos) {
		QTreeWidgetItem* item = BranchTree->itemAt(pos);
		if (item == nullptr || !item->data(0, Qt::UserRole).isValid()) {
			return;
		}
		if (item->data(0, Qt::UserRole).toInt() < 0) {
			return;
		}
		BranchTree->setCurrentItem(item);
		GitBranchInfo branch;
		if (!selectedBranch(branch)) {
			return;
		}
		QMenu menu(BranchTree);
		if (branch.IsRemote) {
			QAction* checkout = menu.addAction(QStringLiteral("检出为本地分支"));
			QObject::connect(checkout, &QAction::triggered, q, [this, branch]() { checkoutRemoteBranch(branch); });
			QAction* create = menu.addAction(QStringLiteral("从该分支新建分支..."));
			QObject::connect(create, &QAction::triggered, q, [this, branch]() { createBranchAt(branch.ShortName, branch.ShortName); });
		}
		else {
			QAction* switchAction = menu.addAction(QStringLiteral("切换到该分支"));
			switchAction->setEnabled(!branch.IsCurrent);
			QObject::connect(switchAction, &QAction::triggered, q, [this, branch]() { switchToBranch(branch); });
			QAction* mergeAction = menu.addAction(QStringLiteral("合并到当前分支"));
			mergeAction->setEnabled(!branch.IsCurrent);
			QObject::connect(mergeAction, &QAction::triggered, q, [this]() { onMergeBranch(); });
			QAction* create = menu.addAction(QStringLiteral("从该分支新建分支..."));
			QObject::connect(create, &QAction::triggered, q, [this, branch]() { createBranchAt(branch.ShortName, branch.ShortName); });
			menu.addSeparator();
			QAction* deleteAction = menu.addAction(QStringLiteral("删除分支"));
			deleteAction->setEnabled(!branch.IsCurrent);
			QObject::connect(deleteAction, &QAction::triggered, q, [this]() { onDeleteBranch(); });
		}
		menu.exec(BranchTree->viewport()->mapToGlobal(pos));
	}

	void GitGraphWidgetPrivate::showGraphMenu(const QPoint& pos) {
		const int row = Canvas->commitRowAt(pos);
		if (row < 0 || row >= Commits.size()) {
			return;
		}
		Canvas->selectRow(row);
		const GitCommitInfo commit = Commits.at(row);
		QMenu menu(Canvas);
		QAction* newBranch = menu.addAction(QStringLiteral("从此提交新建分支..."));
		QObject::connect(newBranch, &QAction::triggered, q, [this, commit]() {
			createBranchAt(commit.Hash, QStringLiteral("%1 %2").arg(commit.Hash.left(7), commit.Subject));
		});
		QAction* details = menu.addAction(QStringLiteral("查看提交详情"));
		QObject::connect(details, &QAction::triggered, q, [this, row]() { openCommitPage(row); });
		menu.addSeparator();
		QAction* copyHash = menu.addAction(QStringLiteral("复制提交哈希"));
		QObject::connect(copyHash, &QAction::triggered, q, [commit]() {
			QApplication::clipboard()->setText(commit.Hash);
		});
		menu.exec(Canvas->mapToGlobal(pos));
	}

	void GitGraphWidgetPrivate::openCommitPage(int row) {
		if (row < 0 || row >= Commits.size()) {
			return;
		}
		const GitCommitInfo& commit = Commits.at(row);
		Visindigo::Utility::JsonConfig params;
		params.setValue(QStringLiteral("repo"), QJsonValue(RepositoryRoot.getLocalPath()));
		params.setValue(QStringLiteral("hash"), QJsonValue(commit.Hash));
		const QString title = QStringLiteral("提交 %1").arg(commit.Hash.left(7));
		YSSCore::Editor::VirtualFilePath path(QStringLiteral(YSSVirtualFile_GitCommit), title, params);
		if (!YSSFSM->openFile(path.toString())) {
			vgWarningF << "Git graph: failed to open commit page for" << commit.Hash;
		}
	}

	GitGraphWidget::GitGraphWidget(QWidget* parent) : YSSCore::Editor::FileEditWidget(parent), d(new GitGraphWidgetPrivate()) {
		d->q = this;
		d->initUi();
		d->connectSignals();
		d->updateRepositoryContext();
	}

	GitGraphWidget::~GitGraphWidget() {
		delete d;
		d = nullptr;
	}

	bool GitGraphWidget::onVirtualOpen(const QString& ext, const QString& fileName, const QString& param) {
		Q_UNUSED(fileName);
		Q_UNUSED(param);
		if (ext != QStringLiteral(YSSVirtualFile_GitGraph)) {
			return false;
		}
		d->updateRepositoryContext();
		return true;
	}

	GitGraphFileServer::GitGraphFileServer(YSSCore::Editor::EditorPlugin* plugin) :
		YSSCore::Editor::FileServer("YSS Git Graph", "cn.yxgeneral.yayinstorystudio.plugin.yssgit.graphVFS", plugin) {
		setEditorType(YSSCore::Editor::FileServer::BuiltInEditor);
		setSupportedFileExts({ YSSVirtualFile_GitGraph });
		setAsVitrualFileServer(true);
		setPreferredOrientation(YSSCore::Editor::FileServer::Horizontal_Wide);
		setListAsTool(true);
		setToolNickname(QStringLiteral("Git 分支图谱"));
	}

	YSSCore::Editor::FileEditWidget* GitGraphFileServer::onCreateFileEditWidget() {
		return new GitGraphWidget();
	}
}
