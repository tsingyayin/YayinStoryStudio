#include <QtCore/qfile.h>
#include <QtCore/qfileinfo.h>
#include <QtCore/qpointer.h>
#include <QtCore/qjsondocument.h>
#include <QtGui/qevent.h>
#include <QtGui/qfont.h>
#include <QtGui/qpainter.h>
#include <QtGui/qpixmap.h>
#include <QtGui/qshortcut.h>
#include <QtWidgets/qboxlayout.h>
#include <QtWidgets/qcombobox.h>
#include <QtWidgets/qheaderview.h>
#include <QtWidgets/qlabel.h>
#include <QtWidgets/qlayout.h>
#include <QtWidgets/qmenu.h>
#include <QtWidgets/qplaintextedit.h>
#include <QtWidgets/qpushbutton.h>
#include <QtWidgets/qsplitter.h>
#include <QtWidgets/qstackedwidget.h>
#include <QtWidgets/qtoolbar.h>
#include <QtWidgets/qtoolbutton.h>
#include <QtWidgets/qtreewidget.h>
#include <Editor/FileServerManager.h>
#include <Editor/TextEdit.h>
#include <Editor/VirtualFilePath.h>
#include <General/Log.h>
#include <General/TranslationHost.h>
#include <General/VIApplication.h>
#include <SourceControl/SourceControl.h>
#include <SourceControl/SourceControlAction.h>
#include <SourceControl/SourceControlContentReply.h>
#include <SourceControl/SourceControlDecoration.h>
#include <SourceControl/SourceControlInputBox.h>
#include <SourceControl/SourceControlManager.h>
#include <SourceControl/SourceControlProvider.h>
#include <SourceControl/SourceControlReply.h>
#include <SourceControl/SourceControlResourceGroup.h>
#include <SourceControl/SourceControlResourceState.h>
#include <SourceControl/SourceControlStatusItem.h>
#include <Utility/JsonConfig.h>
#include <Widgets/ThemeManager.h>
#include "Editor/MainEditor/SourceControlDiff.h"
#include "Editor/MainEditor/SourceControlPanel.h"
#include <functional>

namespace YSS::Editor {
	using namespace YSSCore::SourceControl;
	using YSSCore::General::YSSURI;

	namespace {
		SourceControlPanel* Instance = nullptr;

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

		QString changeBadgeLetter(const SourceControlDecoration& decoration,
			SourceControlResourceState::ChangeType changeType) {
			QString badge = decoration.getBadge();
			if (badge.isEmpty()) {
				switch (changeType) {
				case SourceControlResourceState::ChangeType::Untracked:
					badge = QStringLiteral("U");
					break;
				case SourceControlResourceState::ChangeType::Added:
					badge = QStringLiteral("A");
					break;
				case SourceControlResourceState::ChangeType::Modified:
					badge = QStringLiteral("M");
					break;
				case SourceControlResourceState::ChangeType::Deleted:
					badge = QStringLiteral("D");
					break;
				case SourceControlResourceState::ChangeType::Renamed:
					badge = QStringLiteral("R");
					break;
				case SourceControlResourceState::ChangeType::Copied:
					badge = QStringLiteral("C");
					break;
				case SourceControlResourceState::ChangeType::TypeChanged:
					badge = QStringLiteral("T");
					break;
				default:
					break;
				}
			}
			return badge.left(1);
		}

		QColor changeBadgeColor(const SourceControlDecoration& decoration,
			SourceControlResourceState::ChangeType changeType) {
			QColor color = decoration.getColor();
			if (color.isValid()) {
				return color;
			}
			switch (changeType) {
			case SourceControlResourceState::ChangeType::Untracked:
			case SourceControlResourceState::ChangeType::Added:
				return QColor(QStringLiteral("#73c991"));
			case SourceControlResourceState::ChangeType::Deleted:
				return QColor(QStringLiteral("#f14c4c"));
			case SourceControlResourceState::ChangeType::Renamed:
			case SourceControlResourceState::ChangeType::Copied:
				return QColor(QStringLiteral("#4fc1ff"));
			default:
				return QColor(QStringLiteral("#e2c08d"));
			}
		}

		void clearLayout(QLayout* layout) {
			if (layout == nullptr) {
				return;
			}
			while (QLayoutItem* item = layout->takeAt(0)) {
				if (QWidget* widget = item->widget()) {
					widget->deleteLater();
				}
				if (QLayout* child = item->layout()) {
					clearLayout(child);
				}
				delete item;
			}
		}

		QString actionIconName(const QString& actionID, bool conflicted) {
			if (actionID == QStringLiteral("git.refresh")) {
				return QStringLiteral("Refresh");
			}
			if (actionID == QStringLiteral("git.sync")) {
				return QStringLiteral("Sync");
			}
			if (actionID == QStringLiteral("git.pull")) {
				return QStringLiteral("Download");
			}
			if (actionID == QStringLiteral("git.push")) {
				return QStringLiteral("Upload");
			}
			if (actionID == QStringLiteral("git.stage")) {
				return conflicted ? QStringLiteral("Accept") : QStringLiteral("Add");
			}
			if (actionID == QStringLiteral("git.stageAll")) {
				return QStringLiteral("Add");
			}
			if (actionID == QStringLiteral("git.unstage") || actionID == QStringLiteral("git.unstageAll")) {
				return QStringLiteral("Remove");
			}
			if (actionID == QStringLiteral("git.settings")) {
				return QStringLiteral("Settings");
			}
			return QString();
		}

		void addToolBarSpacer(QToolBar* toolbar, int width) {
			auto* spacer = new QWidget(toolbar);
			spacer->setFixedWidth(width);
			spacer->setAttribute(Qt::WA_TransparentForMouseEvents);
			toolbar->addWidget(spacer);
		}

		QByteArray readWorkingContent(const YSSURI& uri) {
			if (!uri.isValid() || !uri.isLocal()) {
				return QByteArray();
			}

			if (YSSCore::Editor::FileEditWidget* widget = YSSFSM->getFileEditWidget(uri)) {
				if (auto* textEdit = qobject_cast<YSSCore::Editor::TextEdit*>(widget)) {
					return textEdit->getPlainText().toUtf8();
				}
			}
			QFile file(uri.getLocalPath());
			if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
				return QByteArray();
			}
			return file.readAll();
		}
	}

	class SourceControlPanelPrivate {
		friend class SourceControlPanel;
	public:
		SourceControlPanel* q = nullptr;
		QComboBox* RepoCombo = nullptr;
		QWidget* StatusItemsWidget = nullptr;
		QHBoxLayout* StatusItemsLayout = nullptr;
		QToolBar* ControlToolBar = nullptr;
		QWidget* HeaderWidget = nullptr;
		QHBoxLayout* HeaderFirstRowLayout = nullptr;
		QHBoxLayout* HeaderSecondRowLayout = nullptr;
		bool HeaderWide = true;
		bool UpdatingHeaderLayout = false;
		QSplitter* ContentSplitter = nullptr;
		QWidget* CommitWidget = nullptr;
		QPlainTextEdit* CommitEdit = nullptr;
		QPushButton* CommitButton = nullptr;
		QToolButton* TreeViewButton = nullptr;
		QStackedWidget* ChangesStack = nullptr;
		QTreeWidget* ChangeTree = nullptr;
		QLabel* EmptyLabel = nullptr;
		QLabel* NoControlLabel = nullptr;
		QWidget* WorkspacePromptWidget = nullptr;
		QLabel* WorkspacePromptLabel = nullptr;
		QHBoxLayout* WorkspacePromptButtonsLayout = nullptr;
		QPointer<SourceControl> CurrentControl;
		QString SelectedControlID;
		QString CachedTreeSignature;
		QHash<QTreeWidgetItem*, SourceControlResourceState> StateItems;
		QHash<QTreeWidgetItem*, QString> GroupItems;
		bool TreeViewMode = true;
		bool SyncingText = false;
		bool UpdatingUi = false;

		void initUi();
		void refreshUi();
		void populateRepoCombo(const QList<SourceControl*>& controls);
		bool updateWorkspacePrompt();
		void updateStatusItems();
		void updateControlActions();
		void updateCommitBox();
		void updateTreeViewButton();
		void updateHeaderLayout(int availableWidth);
		void rebuildChangesTree();
		QTreeWidgetItem* ensureDirectoryItem(QTreeWidgetItem* groupItem,
			QHash<QString, QTreeWidgetItem*>& dirItems, const QString& directoryPath);
		QTreeWidgetItem* createStateItem(QTreeWidgetItem* parentItem, const SourceControlResourceState& state,
			const QString& displayText);
		QString treeSignature() const;
		void executeStateAction(const SourceControlResourceState& state, const QString& actionID);
		void executeGroupAction(const QString& groupID, const QString& actionID);
		void openDiffForState(const SourceControlResourceState& state);
		void openDiffWindow(const QString& title, const QByteArray& oldData, const QByteArray& newData);
		struct ButtonSpec {
			QString ActionID;
			QString Label;
			QString ToolTip;
			QString IconName;
			bool IconOnly = false;
		};
		QWidget* makeButtonsWidget(const QList<ButtonSpec>& buttons,
			const std::function<void(const QString&, const QString&)>& onClick);
	};

	void SourceControlPanelPrivate::initUi() {
		q->setContentsMargins(0, 0, 0, 0);
		auto* rootLayout = new QVBoxLayout(q);
		rootLayout->setContentsMargins(0, 0, 0, 0);
		rootLayout->setSpacing(0);

		auto* header = new ResponsiveHeaderWidget(q);
		HeaderWidget = header;
		header->onResize = [this](int width) { updateHeaderLayout(width); };
		auto* headerRootLayout = new QVBoxLayout(header);
		headerRootLayout->setContentsMargins(0, 0, 0, 0);
		headerRootLayout->setSpacing(0);
		HeaderFirstRowLayout = new QHBoxLayout();
		HeaderFirstRowLayout->setContentsMargins(0, 0, 0, 0);
		HeaderFirstRowLayout->setSpacing(4);
		HeaderSecondRowLayout = new QHBoxLayout();
		HeaderSecondRowLayout->setContentsMargins(0, 0, 0, 0);
		HeaderSecondRowLayout->setSpacing(4);
		HeaderSecondRowLayout->addStretch(1);
		headerRootLayout->addLayout(HeaderFirstRowLayout);
		headerRootLayout->addLayout(HeaderSecondRowLayout);
		RepoCombo = new QComboBox(header);
		RepoCombo->setMinimumContentsLength(10);
		RepoCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		HeaderFirstRowLayout->addWidget(RepoCombo);
		StatusItemsWidget = new QWidget(header);
		StatusItemsLayout = new QHBoxLayout(StatusItemsWidget);
		StatusItemsLayout->setContentsMargins(0, 0, 0, 0);
		StatusItemsLayout->setSpacing(8);
		HeaderFirstRowLayout->addWidget(StatusItemsWidget);
		ControlToolBar = new QToolBar(header);
		ControlToolBar->setToolButtonStyle(Qt::ToolButtonIconOnly);
		ControlToolBar->setIconSize(QSize(20, 20));
		ControlToolBar->setContentsMargins(0, 0, 0, 0);
		ControlToolBar->setStyleSheet(QStringLiteral(
			"QToolBar { border: none; background: transparent; padding: 0px; }"
			"QToolBar QToolButton { min-width: 36px; min-height: 36px; padding: 0px; margin: 0px; }"));
		HeaderFirstRowLayout->addWidget(ControlToolBar);
		HeaderFirstRowLayout->addStretch(1);
		TreeViewButton = new QToolButton(header);
		TreeViewButton->setAutoRaise(true);
		TreeViewButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
		TreeViewButton->setIconSize(QSize(20, 20));
		TreeViewButton->setFixedSize(QSize(36, 36));
		TreeViewButton->setToolTip(VITRL("YSS::editor.sourceControl.treeViewTooltip"));
		TreeViewButton->setAccessibleName(VITRL("YSS::editor.sourceControl.treeView"));
		HeaderFirstRowLayout->addWidget(TreeViewButton);
		rootLayout->addWidget(header);
		updateTreeViewButton();

		ContentSplitter = new QSplitter(Qt::Vertical, q);
		ContentSplitter->setChildrenCollapsible(false);
		ContentSplitter->setHandleWidth(4);
		CommitWidget = new QWidget(ContentSplitter);
		auto* commitLayout = new QHBoxLayout(CommitWidget);
		commitLayout->setContentsMargins(8, 4, 8, 6);
		commitLayout->setSpacing(6);
		CommitEdit = new QPlainTextEdit(CommitWidget);
		CommitEdit->setMinimumHeight(48);
		CommitEdit->setTabChangesFocus(true);
		CommitEdit->setPlaceholderText(VITRL("YSS::editor.sourceControl.commitPlaceholder"));
		commitLayout->addWidget(CommitEdit, 1);
		CommitButton = new QPushButton(CommitWidget);
		CommitButton->setMinimumWidth(72);
		commitLayout->addWidget(CommitButton);
		ContentSplitter->addWidget(CommitWidget);

		ChangesStack = new QStackedWidget(ContentSplitter);
		EmptyLabel = new QLabel(ChangesStack);
		EmptyLabel->setAlignment(Qt::AlignCenter);
		EmptyLabel->setWordWrap(true);
		EmptyLabel->setText(VITRL("YSS::editor.sourceControl.noChanges"));
		ChangesStack->addWidget(EmptyLabel);
		ChangeTree = new QTreeWidget(ChangesStack);
		ChangeTree->setColumnCount(3);
		ChangeTree->setHeaderHidden(true);
		ChangeTree->setRootIsDecorated(true);
		ChangeTree->setIndentation(14);
		ChangeTree->setUniformRowHeights(true);
		ChangeTree->setSelectionMode(QAbstractItemView::SingleSelection);
		ChangeTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
		ChangeTree->setContextMenuPolicy(Qt::CustomContextMenu);
		ChangeTree->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		// 平铺模式省略中间路径，尽量保留文件名的尾部。
		ChangeTree->setTextElideMode(Qt::ElideMiddle);
		ChangeTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
		ChangeTree->header()->setSectionResizeMode(1, QHeaderView::Fixed);
		ChangeTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
		ChangeTree->setColumnWidth(1, 24);
		ChangeTree->header()->setStretchLastSection(false);
		ChangesStack->addWidget(ChangeTree);
		ContentSplitter->addWidget(ChangesStack);
		ContentSplitter->setStretchFactor(0, 0);
		ContentSplitter->setStretchFactor(1, 1);
		ContentSplitter->setSizes({ 100, 400 });
		rootLayout->addWidget(ContentSplitter, 1);

		NoControlLabel = new QLabel(q);
		NoControlLabel->setAlignment(Qt::AlignCenter);
		NoControlLabel->setWordWrap(true);
		NoControlLabel->setText(VITRL("YSS::editor.sourceControl.noProvider"));
		rootLayout->addWidget(NoControlLabel, 1);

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

		QObject::connect(RepoCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), q, [this](int index) {
			if (UpdatingUi || index < 0) {
				return;
			}
			const QString id = RepoCombo->itemData(index).toString();
			for (SourceControl* control : YSSSCM->getSourceControls()) {
				if (control->getSourceControlID() == id) {
					CurrentControl = control;
					SelectedControlID = id;
					break;
				}
			}
			refreshUi();
		});
		QObject::connect(CommitEdit, &QPlainTextEdit::textChanged, q, [this]() {
			if (SyncingText || !CurrentControl) {
				return;
			}
			if (CurrentControl->getInputBox().getText() != CommitEdit->toPlainText()) {
				CurrentControl->setInputBoxText(CommitEdit->toPlainText());
			}
		});
		QObject::connect(CommitButton, &QPushButton::clicked, q, [this]() {
			if (!CurrentControl) {
				return;
			}
			const QString acceptAction = CurrentControl->getInputBox().getAcceptActionID();
			if (!acceptAction.isEmpty()) {
				CurrentControl->executeAction(acceptAction);
			}
		});
		auto* commitShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Return), CommitEdit);
		QObject::connect(commitShortcut, &QShortcut::activated, q, [this]() {
			if (CommitButton->isEnabled() && !SyncingText) {
				CommitButton->click();
			}
		});
		QObject::connect(TreeViewButton, &QToolButton::clicked, q, [this]() {
			TreeViewMode = !TreeViewMode;
			updateTreeViewButton();
			CachedTreeSignature = treeSignature();
			rebuildChangesTree();
		});
		QObject::connect(ChangeTree, &QTreeWidget::itemDoubleClicked, q, [this](QTreeWidgetItem* item, int) {
			if (StateItems.contains(item)) {
				openDiffForState(StateItems.value(item));
			}
			else if (item != nullptr) {
				item->setExpanded(!item->isExpanded());
			}
		});
		QObject::connect(ChangeTree, &QTreeWidget::customContextMenuRequested, q, [this](const QPoint& pos) {
			QTreeWidgetItem* item = ChangeTree->itemAt(pos);
			if (item == nullptr) {
				return;
			}
			QMenu menu(ChangeTree);
			if (StateItems.contains(item)) {
				const SourceControlResourceState state = StateItems.value(item);
				QAction* diffAction = menu.addAction(VITRL("YSS::editor.sourceControl.viewDiff"));
				QObject::connect(diffAction, &QAction::triggered, q, [this, state]() { openDiffForState(state); });
				QAction* openAction = menu.addAction(VITRL("YSS::editor.sourceControl.openFile"));
				QObject::connect(openAction, &QAction::triggered, q, [state]() {
					if (state.getUri().isValid()) {
						YSSFSM->openFile(state.getUri());
					}
				});
				menu.addSeparator();
				for (const SourceControlAction& action : state.getActions()) {
					QAction* stateAction = menu.addAction(action.getLabel());
					stateAction->setToolTip(action.getToolTip());
					stateAction->setEnabled(action.isEnabled());
					QObject::connect(stateAction, &QAction::triggered, q, [this, state, action]() {
						executeStateAction(state, action.getActionID());
					});
				}
			}
			else if (GroupItems.contains(item)) {
				const QString groupID = GroupItems.value(item);
				if (CurrentControl) {
					const SourceControlResourceGroup group = CurrentControl->getResourceGroup(groupID);
					for (const SourceControlAction& action : group.getActions()) {
						QAction* groupAction = menu.addAction(action.getLabel());
						groupAction->setToolTip(action.getToolTip());
						groupAction->setEnabled(action.isEnabled());
						QObject::connect(groupAction, &QAction::triggered, q, [this, groupID, action]() {
							executeGroupAction(groupID, action.getActionID());
						});
					}
				}
			}
			if (!menu.isEmpty()) {
				menu.exec(ChangeTree->viewport()->mapToGlobal(pos));
			}
		});

		QObject::connect(YSSSCM, &SourceControlManager::providerRegistered, q, [this](SourceControlProvider*) { refreshUi(); });
		QObject::connect(YSSSCM, &SourceControlManager::providerUnregistered, q, [this](SourceControlProvider*) { refreshUi(); });
		QObject::connect(YSSSCM, &SourceControlManager::workspaceRootChanged, q, [this](const YSSURI&) { refreshUi(); });
		QObject::connect(YSSSCM, &SourceControlManager::sourceControlAdded, q, [this](SourceControl*) { refreshUi(); });
		QObject::connect(YSSSCM, &SourceControlManager::sourceControlRemoved, q, [this](SourceControl*) { refreshUi(); });
		QObject::connect(YSSSCM, &SourceControlManager::sourceControlChanged, q, [this](SourceControl*) { refreshUi(); });
		QObject::connect(YSSSCM, &SourceControlManager::providerWorkspaceNoticeChanged, q, [this](SourceControlProvider*) { refreshUi(); });
		QObject::connect(VISTM, &Visindigo::Widgets::ThemeManager::programThemeChanged, q, [this](const QString&) { refreshUi(); });
	}

	void SourceControlPanelPrivate::populateRepoCombo(const QList<SourceControl*>& controls) {
		UpdatingUi = true;
		const QString previous = RepoCombo->currentData().toString();
		RepoCombo->clear();
		for (SourceControl* control : controls) {
			RepoCombo->addItem(control->getDisplayName(), control->getSourceControlID());
			RepoCombo->setItemData(RepoCombo->count() - 1, control->getRootUri().toString(), Qt::ToolTipRole);
		}
		QString desired = SelectedControlID;
		if (CurrentControl && controls.contains(CurrentControl.data())) {
			desired = CurrentControl->getSourceControlID();
		}
		if (desired.isEmpty() && !previous.isEmpty()) {
			desired = previous;
		}
		int index = RepoCombo->findData(desired);
		if (index < 0 && RepoCombo->count() > 0) {
			index = 0;
			// 上一轮选中的控件被移除后，回到第一个可用的控件。
			if (CurrentControl && !controls.contains(CurrentControl.data())) {
				CurrentControl = nullptr;
			}
		}
		RepoCombo->setCurrentIndex(index);
		if (index >= 0) {
			SelectedControlID = RepoCombo->itemData(index).toString();
		}
		UpdatingUi = false;
	}

	bool SourceControlPanelPrivate::updateWorkspacePrompt() {
		clearLayout(WorkspacePromptButtonsLayout);
		if (!WorkspacePromptWidget || !WorkspacePromptLabel) {
			return false;
		}
		SourceControlProvider* promptProvider = nullptr;
		QString notice;
		QList<SourceControlAction> actions;
		for (SourceControlProvider* provider : YSSSCM->getProviders()) {
			const QString candidateNotice = provider->getWorkspaceNotice();
			const QList<SourceControlAction> candidateActions = provider->getWorkspaceActions();
			if (!candidateNotice.isEmpty() || !candidateActions.isEmpty()) {
				promptProvider = provider;
				notice = candidateNotice;
				actions = candidateActions;
				break;
			}
		}
		if (promptProvider == nullptr) {
			WorkspacePromptWidget->setVisible(false);
			return false;
		}
		WorkspacePromptLabel->setText(notice);
		WorkspacePromptButtonsLayout->addStretch(1);
		for (const SourceControlAction& action : actions) {
			auto* button = new QPushButton(action.getLabel(), WorkspacePromptWidget);
			button->setToolTip(action.getToolTip());
			button->setEnabled(action.isEnabled());
			if (!action.getIcon().isNull()) {
				button->setIcon(action.getIcon());
			}
			const QString actionID = action.getActionID();
			QPointer<SourceControlProvider> providerPtr(promptProvider);
			QObject::connect(button, &QPushButton::clicked, q, [providerPtr, actionID]() {
				if (providerPtr) {
					providerPtr->executeWorkspaceAction(actionID);
				}
			});
			WorkspacePromptButtonsLayout->addWidget(button);
		}
		WorkspacePromptButtonsLayout->addStretch(1);
		WorkspacePromptWidget->setVisible(true);
		return true;
	}

	void SourceControlPanelPrivate::updateStatusItems() {
		clearLayout(StatusItemsLayout);
		if (!CurrentControl) {
			return;
		}
		bool firstItem = true;
		auto addStatusLabel = [this, &firstItem](const QString& text, const QString& toolTip) {
			if (text.isEmpty()) {
				return;
			}
			auto* label = new QLabel(text, StatusItemsWidget);
			label->setToolTip(toolTip);
			if (firstItem) {
				QFont font = label->font();
				font.setBold(true);
				label->setFont(font);
				label->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(VISTM->getPaletteAccentColor().name()));
				firstItem = false;
			}
			StatusItemsLayout->addWidget(label);
		};
		const QString currentBranch = CurrentControl->getCurrentBranch();
		if (!currentBranch.isEmpty()) {
			addStatusLabel(currentBranch,
				VITRL("YSS::editor.bottomInfoWidget.sourceControl.branchTooltip").arg(currentBranch));
		}
		const qint32 ahead = CurrentControl->getAheadCount();
		const qint32 behind = CurrentControl->getBehindCount();
		if (ahead > 0 || behind > 0) {
			QStringList parts;
			if (ahead > 0) {
				parts.append(QStringLiteral("↑%1").arg(ahead));
			}
			if (behind > 0) {
				parts.append(QStringLiteral("↓%1").arg(behind));
			}
			addStatusLabel(parts.join(QChar(' ')),
				VITRL("YSS::editor.bottomInfoWidget.sourceControl.syncTooltip").arg(ahead).arg(behind));
		}
		const QList<SourceControlStatusItem> items = CurrentControl->getStatusItems();
		for (const SourceControlStatusItem& item : items) {
			addStatusLabel(item.getText(), item.getToolTip());
		}
	}

	void SourceControlPanelPrivate::updateTreeViewButton() {
		const QColor color = VISTM->getPaletteTextColor();
		const QString iconName = TreeViewMode ? QStringLiteral("TreeFolderFolder") : QStringLiteral("List");
		TreeViewButton->setIcon(VIApp->getNamedFontIcon(iconName, 64, { color }));
	}

	void SourceControlPanelPrivate::updateHeaderLayout(int availableWidth) {
		if (UpdatingHeaderLayout || HeaderWidget == nullptr || HeaderFirstRowLayout == nullptr
			|| HeaderSecondRowLayout == nullptr || ControlToolBar == nullptr || availableWidth <= 0) {
			return;
		}
		const int spacing = HeaderFirstRowLayout->spacing();
		const int neededWidth = RepoCombo->sizeHint().width() + StatusItemsWidget->sizeHint().width()
			+ ControlToolBar->sizeHint().width() + TreeViewButton->width() + spacing * 5;
		const bool shouldBeWide = availableWidth >= neededWidth;
		if (shouldBeWide == HeaderWide) {
			return;
		}
		UpdatingHeaderLayout = true;
		if (shouldBeWide) {
			HeaderSecondRowLayout->removeWidget(ControlToolBar);
			HeaderFirstRowLayout->insertWidget(2, ControlToolBar);
		}
		else {
			HeaderFirstRowLayout->removeWidget(ControlToolBar);
			HeaderSecondRowLayout->insertWidget(0, ControlToolBar);
		}
		HeaderWide = shouldBeWide;
		UpdatingHeaderLayout = false;
		if (HeaderWidget != nullptr) {
			HeaderWidget->updateGeometry();
		}
	}

	void SourceControlPanelPrivate::updateControlActions() {
		ControlToolBar->clear();
		if (!CurrentControl) {
			return;
		}
		const QColor iconColor = VISTM->getPaletteTextColor();
		for (const SourceControlAction& action : CurrentControl->getActions()) {
			const QString acceptAction = CurrentControl->getInputBox().getAcceptActionID();
			if (action.getActionID() == acceptAction) {
				continue; // 提交动作固定在提交说明输入框旁显示。
			}
			const QString actionID = action.getActionID();
			if (!ControlToolBar->actions().isEmpty()) {
				addToolBarSpacer(ControlToolBar, 2);
			}
			QAction* toolAction = ControlToolBar->addAction(action.getLabel());
			toolAction->setToolTip(action.getToolTip());
			toolAction->setEnabled(action.isEnabled());
			if (!action.getIcon().isNull()) {
				toolAction->setIcon(action.getIcon());
			}
			else {
				const QString iconName = actionIconName(actionID, false);
				if (!iconName.isEmpty()) {
					toolAction->setIcon(VIApp->getNamedFontIcon(iconName, 64, { iconColor }));
				}
			}
			QObject::connect(toolAction, &QAction::triggered, q, [this, actionID]() {
				if (CurrentControl) {
					CurrentControl->executeAction(actionID);
				}
			});
		}
	}

	void SourceControlPanelPrivate::updateCommitBox() {
		if (!CurrentControl) {
			return;
		}
		const SourceControlInputBox inputBox = CurrentControl->getInputBox();
		const bool visible = inputBox.isVisible();
		CommitWidget->setVisible(visible);
		if (!visible) {
			return;
		}
		const QString text = inputBox.getText();
		if (CommitEdit->toPlainText() != text) {
			SyncingText = true;
			CommitEdit->setPlainText(text);
			SyncingText = false;
		}
		CommitEdit->setEnabled(inputBox.isEnabled());
		const QString placeholder = inputBox.getPlaceholder().isEmpty()
			? VITRL("YSS::editor.sourceControl.commitPlaceholder") : inputBox.getPlaceholder();
		CommitEdit->setPlaceholderText(placeholder);
		QString label = VITRL("YSS::editor.sourceControl.commit");
		QString toolTip = VITRL("YSS::editor.sourceControl.commit");
		bool enabled = inputBox.isEnabled() && !text.trimmed().isEmpty();
		const QString acceptAction = inputBox.getAcceptActionID();
		if (!acceptAction.isEmpty()) {
			bool found = false;
			for (const SourceControlAction& action : CurrentControl->getActions()) {
				if (action.getActionID() == acceptAction) {
					label = action.getLabel();
					toolTip = action.getToolTip();
					enabled = action.isEnabled();
					found = true;
					break;
				}
			}
			if (!found) {
				enabled = inputBox.isEnabled() && !text.trimmed().isEmpty();
			}
		}
		else {
			enabled = false;
		}
		CommitButton->setText(label);
		CommitButton->setToolTip(toolTip);
		CommitButton->setEnabled(enabled);
	}

	QString SourceControlPanelPrivate::treeSignature() const {
		QStringList parts;
		if (!CurrentControl) {
			return QString();
		}
		parts << VISTM->getPaletteTextColor().name() << (TreeViewMode ? QStringLiteral("tree") : QStringLiteral("flat"));
		for (const SourceControlResourceGroup& group : CurrentControl->getResourceGroups()) {
			parts << group.getGroupID() << group.getLabel() << group.getToolTip();
			for (const SourceControlAction& action : group.getActions()) {
				parts << action.getActionID() << action.getLabel() << QString::number(action.isEnabled());
			}
			for (const SourceControlResourceState& state : group.getResourceStates()) {
				const SourceControlDecoration decoration = state.getDecoration();
				parts << state.getUri().toString() << state.getOriginalUri().toString()
					<< QString::number(static_cast<int>(state.getChangeType()))
					<< QString::number(state.isConflicted())
					<< decoration.getBadge() << decoration.getToolTip()
					<< decoration.getColor().name() << QString::number(decoration.isStruckThrough())
					<< QString::number(decoration.isFaded()) << QString::number(decoration.getIcon().isNull());
				for (const SourceControlAction& action : state.getActions()) {
					parts << action.getActionID() << action.getLabel() << QString::number(action.isEnabled());
				}
			}
		}
		return parts.join(QChar(0x1F));
	}

	QWidget* SourceControlPanelPrivate::makeButtonsWidget(const QList<ButtonSpec>& buttons,
		const std::function<void(const QString&, const QString&)>& onClick) {
		auto* container = new QWidget(ChangeTree);
		auto* layout = new QHBoxLayout(container);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(2);
		layout->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		const QColor iconColor = VISTM->getPaletteTextColor();
		for (const ButtonSpec& entry : buttons) {
			const QString actionID = entry.ActionID;
			const QString label = entry.Label;
			const QString toolTip = entry.ToolTip.isEmpty() ? label : entry.ToolTip;
			auto* button = new QToolButton(container);
			button->setAutoRaise(true);
			button->setCursor(Qt::PointingHandCursor);
			button->setFocusPolicy(Qt::NoFocus);
			button->setToolTip(toolTip);
			button->setAccessibleName(label);
			button->setAccessibleDescription(toolTip);
			if (entry.IconOnly) {
				button->setIcon(VIApp->getNamedFontIcon(entry.IconName, 64, { iconColor }));
				button->setIconSize(QSize(16, 16));
				button->setFixedSize(QSize(28, 28));
				button->setToolButtonStyle(Qt::ToolButtonIconOnly);
			}
			else {
				button->setText(label);
				button->setToolButtonStyle(Qt::ToolButtonTextOnly);
				QFont font = button->font();
				if (font.pointSizeF() > 0) {
					font.setPointSizeF(qMax(7.0, font.pointSizeF() - 1.0));
				}
				button->setFont(font);
			}
			QObject::connect(button, &QToolButton::clicked, container, [onClick, actionID, label]() {
				onClick(actionID, label);
			});
			layout->addWidget(button);
		}
		return container;
	}

	void SourceControlPanelPrivate::executeStateAction(const SourceControlResourceState& state, const QString& actionID) {
		if (CurrentControl) {
			CurrentControl->executeAction(actionID, { state });
		}
	}

	void SourceControlPanelPrivate::executeGroupAction(const QString& groupID, const QString& actionID) {
		if (!CurrentControl) {
			return;
		}
		const SourceControlResourceGroup group = CurrentControl->getResourceGroup(groupID);
		CurrentControl->executeAction(actionID, group.getResourceStates());
	}

	QTreeWidgetItem* SourceControlPanelPrivate::ensureDirectoryItem(QTreeWidgetItem* groupItem,
		QHash<QString, QTreeWidgetItem*>& dirItems, const QString& directoryPath) {
		if (directoryPath.isEmpty()) {
			return groupItem;
		}
		const auto found = dirItems.constFind(directoryPath);
		if (found != dirItems.constEnd()) {
			return found.value();
		}
		const int slash = directoryPath.lastIndexOf(QChar('/'));
		const QString parentPath = slash >= 0 ? directoryPath.left(slash) : QString();
		const QString name = slash >= 0 ? directoryPath.mid(slash + 1) : directoryPath;
		QTreeWidgetItem* parentItem = ensureDirectoryItem(groupItem, dirItems, parentPath);
		auto* dirItem = new QTreeWidgetItem(parentItem, { name });
		dirItem->setFlags(Qt::ItemIsEnabled);
		dirItem->setToolTip(0, directoryPath);
		dirItems.insert(directoryPath, dirItem);
		return dirItem;
	}

	QTreeWidgetItem* SourceControlPanelPrivate::createStateItem(QTreeWidgetItem* parentItem,
		const SourceControlResourceState& state, const QString& displayText) {
		auto* stateItem = new QTreeWidgetItem(parentItem);
		stateItem->setText(0, displayText);
		const SourceControlDecoration decoration = state.getDecoration();
		const QString badgeLetter = changeBadgeLetter(decoration, state.getChangeType());
		if (!badgeLetter.isEmpty()) {
			stateItem->setText(1, badgeLetter);
			stateItem->setForeground(1, changeBadgeColor(decoration, state.getChangeType()));
			stateItem->setTextAlignment(1, Qt::AlignCenter);
			QFont badgeFont = stateItem->font(1);
			badgeFont.setBold(true);
			stateItem->setFont(1, badgeFont);
			if (!decoration.getToolTip().isEmpty()) {
				stateItem->setToolTip(1, decoration.getToolTip());
			}
		}
		QString toolTip = state.getUri().toString();
		if (state.hasOriginalUri()) {
			toolTip = QStringLiteral("%1\n%2").arg(state.getOriginalUri().toString(), toolTip);
		}
		if (!decoration.getToolTip().isEmpty()) {
			toolTip = QStringLiteral("%1\n%2").arg(decoration.getToolTip(), toolTip);
		}
		stateItem->setToolTip(0, toolTip);
		QFont stateFont = stateItem->font(0);
		if (decoration.isStruckThrough()) {
			stateFont.setStrikeOut(true);
		}
		if (decoration.isFaded()) {
			stateFont.setItalic(true);
		}
		stateItem->setFont(0, stateFont);
		StateItems.insert(stateItem, state);

		QList<ButtonSpec> buttons;
		for (const SourceControlAction& action : state.getActions()) {
			if (action.isEnabled()) {
				const QString iconName = actionIconName(action.getActionID(), state.isConflicted());
				buttons.append({ action.getActionID(), action.getLabel(), action.getToolTip(), iconName, !iconName.isEmpty() });
			}
		}
		const QString diffLabel = VITRL("YSS::editor.sourceControl.diffShort");
		buttons.append({ QStringLiteral("__diff__"), diffLabel, diffLabel, QStringLiteral("Switch"), true });
		ChangeTree->setItemWidget(stateItem, 2, makeButtonsWidget(buttons,
			[this, state](const QString& actionID, const QString&) {
				if (actionID == QStringLiteral("__diff__")) {
					openDiffForState(state);
				}
				else {
					executeStateAction(state, actionID);
				}
			}));
		return stateItem;
	}

	void SourceControlPanelPrivate::rebuildChangesTree() {
		ChangeTree->clear();
		StateItems.clear();
		GroupItems.clear();
		if (!CurrentControl) {
			ChangesStack->setCurrentIndex(0);
			TreeViewButton->setEnabled(false);
			return;
		}
		const auto groups = CurrentControl->getResourceGroups();
		if (groups.isEmpty()) {
			ChangesStack->setCurrentIndex(0);
			TreeViewButton->setEnabled(false);
			return;
		}
		ChangesStack->setCurrentIndex(1);
		TreeViewButton->setEnabled(true);
		const YSSURI root = CurrentControl->getRootUri();
		for (const SourceControlResourceGroup& group : groups) {
			auto* groupItem = new QTreeWidgetItem(ChangeTree);
			groupItem->setText(0, QStringLiteral("%1 (%2)").arg(group.getLabel()).arg(group.getResourceStates().size()));
			groupItem->setToolTip(0, group.getToolTip());
			groupItem->setFlags(Qt::ItemIsEnabled);
			QFont groupFont = groupItem->font(0);
			groupFont.setBold(true);
			groupItem->setFont(0, groupFont);
			GroupItems.insert(groupItem, group.getGroupID());

			const QList<SourceControlAction> groupActions = group.getActions();
			if (!groupActions.isEmpty()) {
				QList<ButtonSpec> buttons;
				for (const SourceControlAction& action : groupActions) {
					if (action.isEnabled()) {
						const QString iconName = actionIconName(action.getActionID(), false);
						buttons.append({ action.getActionID(), action.getLabel(), action.getToolTip(), iconName, !iconName.isEmpty() });
					}
				}
				if (!buttons.isEmpty()) {
					const QString groupID = group.getGroupID();
					ChangeTree->setItemWidget(groupItem, 2, makeButtonsWidget(buttons,
						[this, groupID](const QString& actionID, const QString&) {
							executeGroupAction(groupID, actionID);
						}));
				}
			}

			QHash<QString, QTreeWidgetItem*> dirItems;
			for (const SourceControlResourceState& state : group.getResourceStates()) {
				QString relative = state.getUri().relativePathTo(root);
				if (relative.isEmpty()) {
					relative = state.getUri().getFileName();
				}
				relative.replace(QChar('\\'), QChar('/'));
				QString originalRelative;
				if (state.hasOriginalUri()) {
					originalRelative = state.getOriginalUri().relativePathTo(root);
					originalRelative.replace(QChar('\\'), QChar('/'));
				}
				if (!TreeViewMode) {
					QString display = relative;
					if (!originalRelative.isEmpty()) {
						display = QStringLiteral("%1 → %2").arg(originalRelative, relative);
					}
					createStateItem(groupItem, state, display);
					continue;
				}
				const int slash = relative.lastIndexOf(QChar('/'));
				const QString directoryPath = slash >= 0 ? relative.left(slash) : QString();
				const QString fileName = slash >= 0 ? relative.mid(slash + 1) : relative;
				QTreeWidgetItem* parentItem = ensureDirectoryItem(groupItem, dirItems, directoryPath);
				QString display = fileName;
				if (!originalRelative.isEmpty()) {
					display = QStringLiteral("%1 ← %2").arg(fileName, originalRelative);
				}
				createStateItem(parentItem, state, display);
			}
			for (QTreeWidgetItem* dirItem : dirItems) {
				dirItem->setExpanded(true);
			}
			groupItem->setExpanded(true);
		}
	}

	void SourceControlPanelPrivate::refreshUi() {
		if (UpdatingUi) {
			return;
		}
		const QList<SourceControl*> controls = YSSSCM->getSourceControls();
		if (controls.isEmpty()) {
			CurrentControl = nullptr;
			SelectedControlID.clear();
			CachedTreeSignature.clear();
			StateItems.clear();
			GroupItems.clear();
			ChangeTree->clear();
			ControlToolBar->clear();
			clearLayout(StatusItemsLayout);
			UpdatingUi = true;
			RepoCombo->clear();
			UpdatingUi = false;
			RepoCombo->setVisible(false);
			StatusItemsWidget->setVisible(false);
			ControlToolBar->setVisible(false);
			ContentSplitter->setVisible(false);
			CommitWidget->setVisible(false);
			ChangesStack->setVisible(false);
			TreeViewButton->setVisible(false);
			const bool hasPrompt = updateWorkspacePrompt();
			NoControlLabel->setVisible(!hasPrompt);
			return;
		}
		WorkspacePromptWidget->setVisible(false);
		NoControlLabel->setVisible(false);
		RepoCombo->setVisible(true);
		StatusItemsWidget->setVisible(true);
		ControlToolBar->setVisible(true);
		ContentSplitter->setVisible(true);
		ChangesStack->setVisible(true);
		TreeViewButton->setVisible(true);

		SelectedControlID = RepoCombo->currentData().toString();
		if (!CurrentControl || !controls.contains(CurrentControl.data())) {
			CurrentControl = nullptr;
			if (!SelectedControlID.isEmpty()) {
				for (SourceControl* control : controls) {
					if (control->getSourceControlID() == SelectedControlID) {
						CurrentControl = control;
						break;
					}
				}
			}
			if (!CurrentControl) {
				CurrentControl = controls.first();
			}
		}
		populateRepoCombo(controls);
		if (RepoCombo->currentIndex() >= 0) {
			const QString id = RepoCombo->currentData().toString();
			for (SourceControl* control : controls) {
				if (control->getSourceControlID() == id) {
					CurrentControl = control;
					break;
				}
			}
		}
		SelectedControlID = CurrentControl ? CurrentControl->getSourceControlID() : QString();
		updateStatusItems();
		updateControlActions();
		updateTreeViewButton();
		updateCommitBox();
		if (HeaderWidget != nullptr) {
			updateHeaderLayout(HeaderWidget->width());
		}
		const QString signature = treeSignature();
		if (signature != CachedTreeSignature) {
			CachedTreeSignature = signature;
			rebuildChangesTree();
		}
	}

	void SourceControlPanelPrivate::openDiffForState(const SourceControlResourceState& state) {
		if (!CurrentControl || !state.getUri().isValid()) {
			return;
		}
		const YSSURI uri = state.getUri();
		const YSSURI root = CurrentControl->getRootUri();
		QString relative = uri.relativePathTo(root);
		if (relative.isEmpty()) {
			relative = uri.getFileName();
		}
		relative.replace(QChar('\\'), QChar('/'));
		QString title = relative;
		const QString decorationTip = state.getDecoration().getToolTip();
		if (!decorationTip.isEmpty()) {
			title = QStringLiteral("%1 (%2)").arg(relative, decorationTip);
		}
		const QByteArray newData = readWorkingContent(uri);
		SourceControlContentReply* reply = CurrentControl->requestOriginalContent(uri);
		if (reply == nullptr) {
			openDiffWindow(title, QByteArray(), newData);
			return;
		}
		QPointer<SourceControlContentReply> guard(reply);
		auto finish = [this, guard, title, newData]() {
			if (!guard) {
				return;
			}
			if (guard->isSucceeded()) {
				openDiffWindow(title, guard->getContent(), newData);
			}
			else {
				vgWarningF << "Source control: failed to read original content for diff:" << guard->getErrorMessage();
			}
			guard->deleteLater();
		};
		QObject::connect(reply, &SourceControlReply::finished, q, finish);
		if (reply->isFinished()) {
			finish();
		}
	}

	void SourceControlPanelPrivate::openDiffWindow(const QString& title, const QByteArray& oldData, const QByteArray& newData) {
		const QString id = SourceControlDiffStore::put(oldData, newData);
		Visindigo::Utility::JsonConfig params;
		params.setValue(QStringLiteral("id"), QJsonValue(id));
		YSSCore::Editor::VirtualFilePath path(QStringLiteral(YSSVirtualFile_SourceControlDiff), title, params);
		if (!YSSFSM->openFile(path.toString())) {
			vgWarningF << "Source control: failed to open diff window for" << title;
		}
	}

	SourceControlVFS::SourceControlVFS(YSSCore::Editor::EditorPlugin* plugin) :
		YSSCore::Editor::FileServer("YSS Built-in Source Control", "cn.yxgeneral.yss_builtin.sourceControlVFS", plugin) {
		setEditorType(YSSCore::Editor::FileServer::BuiltInEditor);
		setSupportedFileExts({ YSSVirtualFile_SourceControl });
		setAsVitrualFileServer(true);
		setPreferredOrientation(YSSCore::Editor::FileServer::Vertical_Narrow);
		setListAsTool(true);
		setToolNickname("i18n:YSS::editor.sourceControl.title");
	}

	YSSCore::Editor::FileEditWidget* SourceControlVFS::onCreateFileEditWidget() {
		return new SourceControlPanel();
	}

	SourceControlPanel::SourceControlPanel(QWidget* parent) : YSSCore::Editor::FileEditWidget(parent), d(new SourceControlPanelPrivate()) {
		Instance = this;
		d->q = this;
		d->initUi();
		d->refreshUi();
	}

	SourceControlPanel::~SourceControlPanel() {
		Instance = nullptr;
		delete d;
		d = nullptr;
	}

	SourceControlPanel* SourceControlPanel::getInstance() {
		return Instance;
	}

	bool SourceControlPanel::onVirtualOpen(const QString& ext, const QString& fileName, const QString& param) {
		Q_UNUSED(fileName);
		Q_UNUSED(param);
		if (ext == QStringLiteral(YSSVirtualFile_SourceControl)) {
			d->refreshUi();
			return true;
		}
		return false;
	}
}
