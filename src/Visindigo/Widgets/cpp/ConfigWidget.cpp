#include <QtCore/qfile.h>
#include <QtGui/qcolor.h>
#include <QtWidgets/qboxlayout.h>
#include <QtWidgets/qcheckbox.h>
#include <QtWidgets/qcolordialog.h>
#include <QtWidgets/qcombobox.h>
#include <QtWidgets/qfiledialog.h>
#include <QtWidgets/qframe.h>
#include <QtWidgets/qlabel.h>
#include <QtWidgets/qlineedit.h>
#include <QtWidgets/qmessagebox.h>
#include <QtWidgets/qpushbutton.h>
#include <QtWidgets/qradiobutton.h>
#include <QtWidgets/qscrollarea.h>
#include <QtWidgets/qslider.h>
#include <QtWidgets/qtextedit.h>
#include <QtWidgets/qtoolbutton.h>
#include "General/Log.h"
#include "General/Placeholder.h"
#include "General/TranslationHost.h"
#include "General/VIApplication.h"
#include "Utility/FileOperation.h"
#include "Utility/JsonConfig.h"
#include "Widgets/ConfigWidget.h"
#include "Widgets/MultiLabel.h"
#include "Widgets/private/ConfigWidget_p.h"
#include "Widgets/ThemeManager.h"

namespace Visindigo::__Private__ {
	namespace {
		// 设置卡片的度量，参照 Windows 11 设置页（WinUI3 SettingsCard）
		const int CardHorizontalPadding = 16;   // 卡片左右内边距
		const int CardVerticalPadding = 12;     // 卡片上下内边距
		const int CardColumnSpacing = 24;       // 左栏文字与右栏控件之间的空隙
		const int CardTextSpacing = 4;          // 标题与描述之间
		const int CardTextMinimumWidth = 220;   // 文字列至少保留的宽度

		// 右栏控件的宽度区间：既不会缩成一小条，也不会平铺满整行
		const int ComboBoxMinWidth = 240;
		const int ComboBoxMaxWidth = 360;
		const int LineEditMinWidth = 300;
		const int LineEditMaxWidth = 460;
		const int TextEditMinWidth = 320;
		const int TextEditMaxWidth = 560;
		// 滑块容器由滑块本身和右侧数值标签组成
		const int SliderWidth = 280;
		const int SliderValueLabelWidth = 56;
		// 下拉框按"可见字符数"估算宽度，避免长条目把控件撑满整行
		const int PrefabricatedContentsLength = 26;
		// 输入框右侧选择按钮的宽度加上内部留白
		const int LineEditButtonPadding = 40;
	}

	ConfigWidgetPrivate::ConfigWidgetPrivate(Visindigo::Widgets::ConfigWidget* self) {
		this->self = self;
		self->installEventFilter(this);
		this->Layout = new QVBoxLayout(self);
		ScrollArea = new QScrollArea(self);
		ScrollArea->setWidgetResizable(true);
		ScrollArea->setFrameShape(QFrame::NoFrame);
		ScrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		ScrollArea->viewport()->setAutoFillBackground(false);
		ContentWidget = new QWidget(ScrollArea);
		ContentLayout = new QVBoxLayout(ContentWidget);
		ContentLayout->setContentsMargins(0, 0, 0, 0);
		ContentLayout->setSpacing(0);
		ContentLayout->setAlignment(Qt::AlignTop);
		ScrollArea->setWidget(ContentWidget);
		Layout->addWidget(ScrollArea);
		ButtonWidget = new QWidget(self);
		ResetButton = new QPushButton(VITRL("Visindigo::general.reset"), ButtonWidget);
		SaveButton = new QPushButton(VITRL("Visindigo::general.save"), ButtonWidget);
		connect(ResetButton, &QPushButton::clicked, self, [this]() {
			this->resetConfig();
			emit this->self->reseted();
			});
		connect(SaveButton, &QPushButton::clicked, self, [this]() {
			this->saveConfig();
			emit this->self->saved();
			if (this->saveNeedRestart) {
				QMessageBox::information(this->self, VITRL("Visindigo::widgets.configWidget.restartRequired"),
					VITRL("Visindigo::widgets.configWidget.restartRequiredDesc"));
			}
			});
		ButtonLayout = new QHBoxLayout(ButtonWidget);
		ButtonLayout->addSpacerItem(new QSpacerItem(0, 0, QSizePolicy::Expanding, QSizePolicy::Minimum));
		ButtonLayout->addWidget(ResetButton);
		ButtonLayout->addWidget(SaveButton);
		Layout->addWidget(ButtonWidget);
	}

	ConfigWidgetPrivate::~ConfigWidgetPrivate() {
		// 不要在这里自动保存：控件里的配置是加载时的快照，退出时写回去会把其他代码
		// 在这之后写进同一份配置的内容（例如插件运行时写入的节点）覆盖掉。
		// 落盘只由保存按钮（以及显式调用 ConfigWidget::saveConfig）触发。
	}

	void ConfigWidgetPrivate::loadCWJson(const QString& json) {
		Visindigo::Utility::JsonConfig cwJson;
		QJsonParseError error = cwJson.parse(json);
		if (error.error != QJsonParseError::NoError) {
			return;
		}
		TargetConfigPath = VIPlaceholder(cwJson.getString("target"));
		TargetConfigNode = cwJson.getString("targetNode");
		if (!SettingsWidget.isEmpty()) {
			for (QWidget* w : SettingsWidget) {
				ContentLayout->removeWidget(w);
				w->deleteLater();
			}
		}
		SettingsWidget.clear();
		ComboBoxDefault.clear();
		RadioButtonDefault.clear();
		LineEditDefault.clear();
		TextEditDefault.clear();
		ColorDialogDefault.clear();
		SliderDefault.clear();
		CheckBoxDefault.clear();
		FileButtons.clear();
		// 旧控件已经销毁，按裸指针索引的首选宽度也必须一起丢弃，否则会残留
		// 已释放控件的条目，且新控件复用同一地址时可能读到过期宽度。
		ControlPreferredWidth.clear();
		QList<Visindigo::Utility::JsonConfig> widget = cwJson.getArray("widget");
		SettingsWidget = spawnWidget(widget);
		for (QWidget* w : SettingsWidget) {
			w->setParent(ContentWidget);
			ContentLayout->addWidget(w);
		}

		// 按内容给窗口一个舒服的初始宽度（左栏文字 + 两栏间距 + 右栏控件 + 卡片留白）。
		// 最小宽度留得更小：面板缩窄时卡片会自动从左右布局切换成上下布局（见 MultiLabel）。
		int widestControl = 0;
		for (int width : ControlPreferredWidth) {
			widestControl = qMax(widestControl, width);
		}
		if (widestControl > 0) {
			const int comfortable = widestControl + CardColumnSpacing + CardTextMinimumWidth + CardHorizontalPadding * 2 + 24;
			self->setMinimumWidth(qBound(360, comfortable * 3 / 5, 900));
			if (self->width() < comfortable) {
				self->resize(comfortable, qMax(self->height(), 480));
			}
		}
		IndependentMode = cwJson.getBool("independent");
		saveNeedRestart = cwJson.getBool("saveNeedRestart");
		if (not IndependentMode) {
			ButtonWidget->setVisible(false);
		}
		else {
			ButtonWidget->setVisible(true);
		}
		self->setWindowTitle(VI18N(cwJson.getString("windowTitle")));
		self->setWindowIcon(QIcon(cwJson.getString("windowIcon")));
		this->initConfig();
	}

	void ConfigWidgetPrivate::initConfig() {
		Config = Visindigo::Utility::JsonConfig();
		Visindigo::Utility::FileOperation::Errorable<QString> configResult = Visindigo::Utility::FileOperation::readAll(TargetConfigPath);
		if (not configResult) {
			// 还没有配置文件属于正常情况，此时使用默认配置
			if (configResult.error() != Visindigo::Utility::FileOperation::FileNotFound) {
				vgErrorF << "Failed to read config: " << TargetConfigPath
					<< ", error: " << Visindigo::Utility::FileOperation::errorCodeName(configResult.error());
			}
		}
		else if (not configResult.value().isEmpty()) {
			Config.parse(configResult.value());
		}
		if (not TargetConfigNode.isEmpty()) {
			vgDebugF << "Loading config from" << TargetConfigPath << "node:" << TargetConfigNode;
			Config = Visindigo::Utility::JsonConfig(Config.getObject(TargetConfigNode));
		}
		spawnConfig();
		syncConfig();
	}

	void ConfigWidgetPrivate::syncConfig() {
		for (QComboBox* obj : ComboBoxDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				continue;
			}
			QString data = Config.getString(obj->objectName());
			for (int i = 0; i < obj->count(); i++) {
				if (obj->itemData(i) == data) {
					obj->setCurrentIndex(i);
					break;
				}
			}
		}
		for (QRadioButton* obj : RadioButtonDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				continue;
			}
			bool selected = Config.getBool(obj->objectName());
			if (obj->isChecked() == selected) {
				continue;
			}
			else {
				obj->toggle();
			}
		}
		for (QLineEdit* obj : LineEditDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				continue;
			}
			QString data = Config.getString(obj->objectName());
			obj->setText(data);
		}
		for (QTextEdit* obj : TextEditDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				continue;
			}
			QString data = Config.getString(obj->objectName());
			obj->setText(data);
		}
		for (QSlider* obj : SliderDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				continue;
			}
			obj->setValue(int(Config.getInt(obj->objectName())));
		}
		for (QCheckBox* obj : CheckBoxDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				continue;
			}
			obj->setChecked(Config.getBool(obj->objectName()));
		}
	}

	void ConfigWidgetPrivate::resetConfig() {
		Config.clear();
		spawnConfig();
		syncConfig();
	}

	void ConfigWidgetPrivate::spawnConfig() {
		for (QComboBox* obj : ComboBoxDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				Config.setString(obj->objectName(), ComboBoxDefault[obj]);
			}
		}
		for (QRadioButton* obj : RadioButtonDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				Config.setBool(obj->objectName(), RadioButtonDefault[obj]);
			}
		}
		for (QLineEdit* obj : LineEditDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				Config.setString(obj->objectName(), LineEditDefault[obj]);
			}
		}
		for (QTextEdit* obj : TextEditDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				Config.setString(obj->objectName(), TextEditDefault[obj]);
			}
		}
		for (QSlider* obj : SliderDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				Config.setInt(obj->objectName(), SliderDefault[obj]);
			}
		}
		for (QCheckBox* obj : CheckBoxDefault.keys()) {
			if (not Config.contains(obj->objectName())) {
				Config.setBool(obj->objectName(), CheckBoxDefault[obj]);
			}
		}
	}

	void ConfigWidgetPrivate::saveConfig() {
		if (TargetConfigPath.isEmpty()) {
			return;
		}
		Visindigo::Utility::JsonConfig onDisk;
		Visindigo::Utility::FileOperation::Errorable<QString> rawResult = Visindigo::Utility::FileOperation::readAll(TargetConfigPath);
		if (not rawResult) {
			// 文件不存在时视为空配置继续写入，其余情况为了不覆盖读取失败的文件而直接返回
			if (rawResult.error() != Visindigo::Utility::FileOperation::FileNotFound) {
				vgErrorF << "Failed to read config: " << TargetConfigPath
					<< ", error: " << Visindigo::Utility::FileOperation::errorCodeName(rawResult.error());
				return;
			}
		}
		else if (not rawResult.value().isEmpty()) {
			onDisk.parse(rawResult.value());
		}

		auto writeManagedNodes = [this](Visindigo::Utility::JsonConfig& target) {
			for (QComboBox* obj : ComboBoxDefault.keys()) {
				target.setString(obj->objectName(), Config.getString(obj->objectName()));
			}
			for (QRadioButton* obj : RadioButtonDefault.keys()) {
				target.setBool(obj->objectName(), Config.getBool(obj->objectName()));
			}
			for (QLineEdit* obj : LineEditDefault.keys()) {
				target.setString(obj->objectName(), Config.getString(obj->objectName()));
			}
			for (QTextEdit* obj : TextEditDefault.keys()) {
				target.setString(obj->objectName(), Config.getString(obj->objectName()));
			}
			for (QSlider* obj : SliderDefault.keys()) {
				target.setInt(obj->objectName(), Config.getInt(obj->objectName()));
			}
			for (QCheckBox* obj : CheckBoxDefault.keys()) {
				target.setBool(obj->objectName(), Config.getBool(obj->objectName()));
			}
			};

		if (TargetConfigNode.isEmpty()) {
			writeManagedNodes(onDisk);
		}
		else {
			vgDebugF << "Saving config to" << TargetConfigPath << "node:" << TargetConfigNode;
			Visindigo::Utility::JsonConfig nodeConfig = onDisk.getObject(TargetConfigNode);
			writeManagedNodes(nodeConfig);
			onDisk.setObject(TargetConfigNode, nodeConfig);
		}

		QString config = onDisk.toString();
		if (config.isEmpty()) {
			return;
		}
		Visindigo::Utility::FileOperation::ErrorCode saveResult = Visindigo::Utility::FileOperation::saveAll(TargetConfigPath, config);
		if (saveResult != Visindigo::Utility::FileOperation::Success) {
			vgErrorF << "Failed to save config: " << TargetConfigPath
				<< ", error: " << Visindigo::Utility::FileOperation::errorCodeName(saveResult);
		}
	}

	bool ConfigWidgetPrivate::eventFilter(QObject* watched, QEvent* event) {
		if (event->type() == QEvent::PaletteChange){
			this->onPaletteChanged();
		}
		return QObject::eventFilter(watched, event);
	}
	QList<QWidget*> ConfigWidgetPrivate::spawnWidget(QList<Visindigo::Utility::JsonConfig>& config) {
		QList<QWidget*> rtn;
		for (Visindigo::Utility::JsonConfig widget : config) {
			QWidget* w = widgetSpawner(widget);
			if (w != nullptr) {
				rtn.append(w);
			}
		}
		return rtn;
	}

	QWidget* ConfigWidgetPrivate::widgetSpawner(Visindigo::Utility::JsonConfig& config, const QString& parentPath) {
		QString type = config.getString("type");
		QString node = config.getString("node");
		if (parentPath != "") {
			node = parentPath + "." + node;
		}
		QFrame* self = new QFrame();

		QVBoxLayout* Layout = new QVBoxLayout(self);
		self->setLayout(Layout);
		Layout->setContentsMargins(0, 0, 0, 0);
		if (type != "Frame") {
			Visindigo::Widgets::MultiLabel* MultiLabel = new Visindigo::Widgets::MultiLabel(self);
			Layout->addWidget(MultiLabel);
			MultiLabel->setTitle(VI18N(config.getString("title")));
			MultiLabel->setDescription(VI18N(config.getString("text")));
			QString iconPath = config.getString("icon");
			if (!iconPath.isEmpty()) {
				MultiLabel->setPixmapPath(iconPath);
			}
			MultiLabel->setAlignment(Qt::AlignLeft);
			// 卡片留白与两栏间距：右侧控件靠右、与文字之间留出明显的空隙
			MultiLabel->setContentsMargins(CardHorizontalPadding, CardVerticalPadding, CardHorizontalPadding, CardVerticalPadding);
			MultiLabel->setContentSpacing(CardColumnSpacing, CardTextSpacing);
			MultiLabel->setTextColumnMinimumWidth(CardTextMinimumWidth);
			//MultiLabel->setFixedHeight(80);
			if (config.contains("data")) {
				Visindigo::Utility::JsonConfig selfConfig = config.getObject("data");
				QWidget* target = widgetRouter(type, node, selfConfig, config.getBool("readOnly"));
				if (target != nullptr) {
					// 宽度交给 MultiLabel 按首选宽度与可用空间协商，不再写死
					target->setParent(MultiLabel);
					MultiLabel->setCustomWidgetPreferredWidth(controlPreferredWidth(target));
					MultiLabel->addCustomWidget(target);
				}
				else {
					self->deleteLater();
					return nullptr;
				}
			}
		}
		else {
			QLabel* Label = new QLabel(self);
			Label->setText(VI18N(config.getString("title")));
			QString iconPath = config.getString("icon");
			if (!iconPath.isEmpty()) {
				Label->setPixmap(QPixmap(iconPath).scaled(32, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation));
			}
			Layout->addWidget(Label);
		}

		if (config.contains("children")) {
			QStringList keys = config.keys("children");
			QList<Visindigo::Utility::JsonConfig> childrenConfig = config.getArray("children");
			for (Visindigo::Utility::JsonConfig child : childrenConfig) {
				QWidget* childWidget = widgetSpawner(child, node);
				childWidget->setParent(self);
				Layout->addWidget(childWidget);
			}
		}
		return self;
	}

	QWidget* ConfigWidgetPrivate::widgetRouter(const QString& type, const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		QWidget* rtn = nullptr;
		//vgDebugF << node << type;
		if (type == "Frame") {
			rtn = widget_QFrame(node, config, readOnly);
		}
		else if (type == "ComboBox") {
			rtn = widget_ComboBox(node, config, readOnly);
		}
		else if (type == "RadioButton") {
			rtn = widget_RadioButton(node, config, readOnly);
		}
		else if (type == "LineEdit") {
			rtn = widget_LineEdit(node, config, readOnly);
		}
		else if (type == "TextEdit") {
			rtn = widget_TextEdit(node, config, readOnly);
		}
		else if (type == "ColorDialog") {
			// Design of colordialog is not acceptable yet, so disabled for now
			//rtn = widget_ColorDialog(node, config, readOnly);
		}
		else if (type == "Slider") {
			rtn = widget_Slider(node, config, readOnly);
		}
		else if (type == "CheckBox") {
			rtn = widget_CheckBox(node, config, readOnly);
		}
		return rtn;
	}

	QWidget* ConfigWidgetPrivate::widget_QFrame(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		// TODO: implement a shrink-expand frame
		return nullptr;
	}

	int ConfigWidgetPrivate::controlPreferredWidth(QWidget* widget) const {
		if (widget == nullptr) {
			return 0;
		}
		const int recorded = ControlPreferredWidth.value(widget, 0);
		if (recorded > 0) {
			return recorded;
		}
		if (auto radio = qobject_cast<QRadioButton*>(widget)) {
			// 单选按钮的文字本身就是它的全部内容，按内容给宽，不额外放大
			return radio->sizeHint().width();
		}
		return qBound(ComboBoxMinWidth, widget->sizeHint().width(), LineEditMaxWidth);
	}

	int ConfigWidgetPrivate::lineEditContainerPreferredWidth(QLineEdit* lineEdit, QComboBox* comboBox) const {
		if (lineEdit == nullptr) {
			return LineEditMinWidth;
		}
		const int comboWidth = comboBox != nullptr ? comboBox->sizeHint().width() : 0;
		const int contentWidth = qMax(lineEdit->sizeHint().width(), comboWidth);
		return qBound(LineEditMinWidth, contentWidth + LineEditButtonPadding, LineEditMaxWidth);
	}

	QWidget* ConfigWidgetPrivate::widget_ComboBox(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		QComboBox* ComboBox = new QComboBox();
		ComboBox->setObjectName(node);
		connect(ComboBox, &QComboBox::currentIndexChanged, this, &ConfigWidgetPrivate::onComboBoxIndexChanged);
		QList<Visindigo::Utility::JsonConfig> items = config.getArray("comboBox");
		for (Visindigo::Utility::JsonConfig item : items) {
			QString combo_data = item.getString("data");
			QString combo_key = VI18N(item.getString("key"));
			ComboBox->addItem(combo_key, combo_data);
		}
		QString defaultValue = config.getString("default");
		ComboBoxDefault.insert(ComboBox, defaultValue);
		if (readOnly) {
			ComboBox->setEnabled(false);
		}
		// 按最长条目给宽，但限制在一个像样的区间里
		ControlPreferredWidth.insert(ComboBox, qBound(ComboBoxMinWidth, ComboBox->sizeHint().width() + 24, ComboBoxMaxWidth));
		return ComboBox;
	}

	QWidget* ConfigWidgetPrivate::widget_RadioButton(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		QRadioButton* RadioButton = new QRadioButton();
		RadioButton->setObjectName(node);
		connect(RadioButton, &QRadioButton::toggled, this, &ConfigWidgetPrivate::onRadioButtonChanged);
		bool defaultValue = config.getBool("default");
		RadioButtonDefault.insert(RadioButton, defaultValue);
		if (readOnly) {
			RadioButton->setEnabled(false);
		}
		// 单选按钮不需要占满右栏，留出文字所需的宽度即可
		ControlPreferredWidth.insert(RadioButton, RadioButton->sizeHint().width());
		return RadioButton;
	}

	QWidget* ConfigWidgetPrivate::widget_LineEdit(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		QFrame* container = new QFrame();
		QLineEdit* LineEdit = new QLineEdit(container);
		LineEdit->setObjectName(node);
		QString defaultValue = config.getString("default");
		LineEdit->setText(VIPlaceholder(defaultValue));
		LineEditDefault.insert(LineEdit, VIPlaceholder(defaultValue));

		QGridLayout* layout = new QGridLayout(container);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(0);
		layout->addWidget(LineEdit, 0, 0);

		QToolButton* selectButton = new QToolButton(container);
		FileButtons.append(selectButton);
		selectButton->setIcon(VIApp->getFontIcon("\uE721", 64, { VISTM->getPaletteTextColor() }));
		selectButton->setToolTip(VITRL("Visindigo::general.preview"));
		selectButton->setFixedSize(30, 30);
		selectButton->setIconSize(QSize(22, 22));
		selectButton->hide();
		layout->addWidget(selectButton, 0, 1);

		QComboBox* comboBox = new QComboBox(container);
		// 横跨两列：没有选择按钮时也能占满整行宽度，减少预置项文字被裁掉
		layout->addWidget(comboBox, 1, 0, 1, 2);
		// 预置项可能是很长的路径，这里按可见字符数估算宽度，避免把整行撑开
		comboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		comboBox->setMinimumContentsLength(PrefabricatedContentsLength);
		comboBox->addItem(VITRL("Visindigo::widgets.configWidget.freeInput"), QString());
		auto items = config.getArray("prefabricated");
		if (items.size() != 0) {
			for (Visindigo::Utility::JsonConfig item : items) {
				QString combo_data = item.getString("data");
				QString combo_key = VI18N(item.getString("key"));
				comboBox->addItem(combo_key, combo_data);
			}
		}
		else {
			comboBox->hide();
		}
		LineEditPrefabricatedComboBox.insert(LineEdit, comboBox);
		connect(comboBox, &QComboBox::currentIndexChanged, [=](int index) {
			vgDebug << "ComboBox index changed:" << index << comboBox->itemData(index).toString();
			// 选项文字可能被省略，悬停时给出完整取值
			comboBox->setToolTip(comboBox->itemData(index).toString());
			if (index <= 0) {
				return;
			}
			QString item = comboBox->itemData(index).toString();
			LineEdit->setText(item);
			});

		if (readOnly) {
			selectButton->setEnabled(false);
			LineEdit->setEnabled(false);
			comboBox->setEnabled(false);
		}
		
		connect(LineEdit, &QLineEdit::textChanged, this, &ConfigWidgetPrivate::onLineEditTextChanged);
		if (config.contains("isFolder") || config.contains("isFile")) {
			selectButton->show();
			if (config.contains("isFolder")) {
				connect(selectButton, &QAbstractButton::clicked, [=]() {
					QString folder = QFileDialog::getExistingDirectory(container,
						VITRL("Visindigo::general.selectFolder"),
						VIPlaceholder(defaultValue),
						QFileDialog::ShowDirsOnly
						);
					if (!folder.isEmpty()) {
						LineEdit->setText(folder);
					}
					});
			}
			else {
				connect(selectButton, &QAbstractButton::clicked, [=]() {
					QString file = QFileDialog::getOpenFileName(container,
						VITRL("Visindigo::general.selectFile"),
						VIPlaceholder(defaultValue)
						);
					if (!file.isEmpty()) {
						LineEdit->setText(file);
					}
					});
			}
		}
		// 宽度取"输入框"与"预置下拉"里更宽的那个，再留出选择按钮的位置
		ControlPreferredWidth.insert(container, lineEditContainerPreferredWidth(LineEdit, comboBox));
		return container;
	}

	QWidget* ConfigWidgetPrivate::widget_TextEdit(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		QTextEdit* TextEdit = new QTextEdit();
		TextEdit->setObjectName(node);
		QString defaultValue = config.getString("default");
		connect(TextEdit, &QTextEdit::textChanged, this, &ConfigWidgetPrivate::onTextEditTextChanged);
		TextEditDefault.insert(TextEdit, defaultValue);
		TextEdit->setText(defaultValue);
		if (readOnly) {
			TextEdit->setEnabled(false);
		}
		// 多行文本按三行左右的高度与较宽的栏位呈现，太小就不好用了
		TextEdit->setMinimumHeight(TextEdit->fontMetrics().lineSpacing() * 3 + 16);
		ControlPreferredWidth.insert(TextEdit, qBound(TextEditMinWidth, TextEdit->sizeHint().width(), TextEditMaxWidth));
		return TextEdit;
	}

	QWidget* ConfigWidgetPrivate::widget_Slider(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		QFrame* container = new QFrame();
		QSlider* slider = new QSlider(Qt::Horizontal, container);
		slider->setObjectName(node);
		int minimum = int(config.getInt("min"));
		int maximum = int(config.getInt("max"));
		if (maximum <= minimum) {
			maximum = minimum + 100;
		}
		slider->setRange(minimum, maximum);
		const int step = int(config.getInt("step"));
		if (step > 1) {
			slider->setSingleStep(step);
			slider->setPageStep(step);
			slider->setTickInterval(step);
		}
		const QString suffix = config.getString("suffix");
		QLabel* valueLabel = new QLabel(container);
		valueLabel->setFixedWidth(SliderValueLabelWidth);
		valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
		QHBoxLayout* layout = new QHBoxLayout(container);
		layout->setContentsMargins(0, 0, 0, 0);
		layout->setSpacing(8);
		layout->addWidget(slider, 1);
		layout->addWidget(valueLabel, 0);
		// 数值标签跟着滑块走，配置里只存整数，suffix 仅用于显示
		connect(slider, &QSlider::valueChanged, valueLabel, [valueLabel, suffix](int value) {
			valueLabel->setText(QString::number(value) + suffix);
			});
		connect(slider, &QSlider::valueChanged, this, &ConfigWidgetPrivate::onSliderValueChanged);
		const int defaultValue = int(config.getInt("default"));
		SliderDefault.insert(slider, defaultValue);
		slider->setValue(defaultValue);
		valueLabel->setText(QString::number(slider->value()) + suffix);
		if (readOnly) {
			slider->setEnabled(false);
		}
		ControlPreferredWidth.insert(container, SliderWidth);
		return container;
	}

	QWidget* ConfigWidgetPrivate::widget_CheckBox(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		QCheckBox* checkBox = new QCheckBox();
		checkBox->setObjectName(node);
		connect(checkBox, &QCheckBox::toggled, this, &ConfigWidgetPrivate::onCheckBoxChanged);
		bool defaultValue = config.getBool("default");
		CheckBoxDefault.insert(checkBox, defaultValue);
		checkBox->setChecked(defaultValue);
		if (readOnly) {
			checkBox->setEnabled(false);
		}
		ControlPreferredWidth.insert(checkBox, checkBox->sizeHint().width());
		return checkBox;
	}

	QWidget* ConfigWidgetPrivate::widget_ColorDialog(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly) {
		QPushButton* ColorButton = new QPushButton();
		ColorButton->setObjectName(node);
		QString defaultValue = config.getString("default");
		QColor defaultColor(defaultValue);
		ColorButton->setStyleSheet(QString("QPushButton#%1{background-color: %1}").
			arg(ColorButton->objectName()).arg(defaultColor.name(QColor::HexArgb)));
		ColorButton->setText(defaultValue);
		connect(ColorButton, &QPushButton::clicked, [=]() {
			QColor clr = QColorDialog::getColor(defaultColor, self);
			if (clr.isValid()) {
				ColorButton->setStyleSheet(QString("QPushButton#%1{background-color: %1}").
					arg(ColorButton->objectName()).arg(clr.name(QColor::HexArgb)));
				onColorChanged(clr);
			}
			});
		if (readOnly) {
			ColorButton->setEnabled(false);
		}
		return ColorButton;
	}

	void ConfigWidgetPrivate::onPaletteChanged() {
		for (QToolButton* btn : FileButtons) {
			btn->setIcon(VIApp->getFontIcon("\uE721", 64, {VISTM->getPaletteTextColor()}));
		}
	}

	void ConfigWidgetPrivate::onComboBoxIndexChanged(int index) {
		QObject* obj = sender();
		QString node = obj->objectName();
		QComboBox* comboBox = static_cast<QComboBox*>(obj);
		QString data = comboBox->itemData(index).toString();
		Config.setString(node, data);
		emit self->comboBoxIndexChanged(node, index, data);
	}

	void ConfigWidgetPrivate::onRadioButtonChanged(bool checked) {
		QObject* obj = sender();
		QString node = obj->objectName();
		Config.setBool(node, checked);
		emit self->radioButtonChanged(node, checked);
	}

	void ConfigWidgetPrivate::onLineEditTextChanged(QString str) {
		QObject* obj = sender();
		QString node = obj->objectName();
		Config.setString(node, str);
		QComboBox* comboBox = LineEditPrefabricatedComboBox.value(static_cast<QLineEdit*>(obj), nullptr);
		if (comboBox) {
			int index = comboBox->findData(str);
			if (index != -1) {
				if (index != comboBox->currentIndex()) {
					comboBox->setCurrentIndex(index);
				}
			}
			else {
				comboBox->setCurrentIndex(0);
			}
		}
		emit self->lineEditTextChanged(node, str);
	}

	void ConfigWidgetPrivate::onTextEditTextChanged() {
		QObject* obj = sender();
		QString node = obj->objectName();
		QTextEdit* textEdit = static_cast<QTextEdit*>(obj);
		QString str = textEdit->toPlainText();
		Config.setString(node, str);
		emit self->textEditTextChanged(node, str);
	}

	void ConfigWidgetPrivate::onColorChanged(const QColor& clr) {
		QObject* obj = sender();
		QString node = obj->objectName();
		Config.setString(node, clr.name(QColor::HexArgb));
		emit self->colorChanged(node, clr);
	}

	void ConfigWidgetPrivate::onSliderValueChanged(int value) {
		QObject* obj = sender();
		QString node = obj->objectName();
		Config.setInt(node, value);
		emit self->sliderValueChanged(node, value);
	}

	void ConfigWidgetPrivate::onCheckBoxChanged(bool checked) {
		QObject* obj = sender();
		QString node = obj->objectName();
		Config.setBool(node, checked);
		emit self->checkBoxChanged(node, checked);
	}
}

namespace Visindigo::Widgets {
	/*!
		\class Visindigo::Widgets::ConfigWidget
		\brief 此类从CWJson创建配置窗口.
		\since Visindigo 0.13.0
		\inmodule Visindigo

		此类提供一种便捷的配置文件操作窗口创建方式，使用一种被约定为“CWJSON”的Json格式来描述配置窗口的内容。并且
		允许窗口和一个配置文件相绑定，将结果同步到配置文件中。

		CWJson的顶层格式如下：
		\badcode
			{
				"target": "$(ProgramPath)/resource/test_config.json",
				"targetType": "json",
				“targetNode": "someConfig.node",
				"widget":[]
			}
		\endcode
		其中，target为目标配置文件的路径，targetType为目标配置文件的类型，widget为窗口的内容。
		target键不存在的时候，则不和任何特定文件绑定，只在内存中保存配置数据。调用
		saveConfig()不产生任何效果，可以自行调用getConfig()将其另行处理。

		当targetNode被设置的时候，则只读取target中targetNode节点的数据进行初始化，并且只将targetNode节点的数据进行保存，其他节点的数据不受影响。

		这对于一份文件存储多个不同模块的配置时非常有用，可以让不同模块的配置窗口只关心自己对应的节点，而不需要担心其他节点的数据被覆盖。

		在有targetNode设置的情况下，存储数据时会先读取整个文件的数据，更新targetNode节点的数据后再写回文件，
		这个操作在单线程情况下是安全的（无论有多少个ConfigWidget准备写入这个Config文件），但
		多线程时可能会出现竞争条件，导致数据丢失或损坏，因此在多线程环境下使用时需要注意。

		\note 当前，targetType仅支持json格式，目前有支持YAML的计划，但具体实现时间未定。

		对于widget来说，其基本格式如下，我们以一个ComboBox类型的配置为例：
		\badcode
			{
				"node": "Theme",
				"type": "ComboBox",
				"icon": "",
				"title": "i18n:YSS::config.theme.title",
				"text": "i18n:YSS::config.theme.text",
				“readOnly": false,
				"data": {
					"comboBox": [
						{
							"data": "theme_dark",
							"key": "i18n:YSS::config.theme.dark"
						},
						{
							"data": "theme_light",
							"key": "i18n:YSS::config.theme.light"
						}
					],
					"default": "theme_dark"
				},
				"children": []
			}
		\endcode
		其中，node是要绑定到的配置项节点，子一级节点会自动继承父一级节点的名称。
		type是要创建的控件类型，icon是控件的图标，title是控件的标题，text是控件的描述。
		data是控件的具体数据，children是控件的子控件。

		对于type，当前支持的类型为ComboBox、RadioButton、LineEdit、TextEdit、Slider、
		CheckBox和Frame。其中Frame是专门用来作为容器的控件，没有输入功能。因此Frame没有data项目。

		\note 实际上，内部逻辑是，只有检测到data项目时，再根据不同的type来初始化数据控件。因此当type不为
		Frame且漏写data时，其效果如同使用Frame，即没有输入功能，仅作为容器使用。

		title和text支持YSS翻译系统，当其以“i18n:”开头时，会自动进行翻译，具体参见 Visindigo::General::TranslationHost

		不同的控件类型有不同的data格式，ComboBox的格式已经在上面给出，RadioButton的格式如下：
		\badcode
			"data": {
				"default": true
			}
		\endcode
		即只提供默认是否选中即可。而LineEdit的格式如下：
		\badcode
			"data": {
				"default": "test"
				"check": {
					"min": 1,
					"max": 10,
					"regex": "^[a-zA-Z0-9]+$"
				}
			}
		\endcode
		其中，check为检查项，min和max为最小和最大长度，regex为正则表达式。
		\note 目前，LineEdit的检查项仅支持最小和最大长度，正则表达式的检查项未实现。

		Slider的data格式如下，配置里保存的是整数，suffix仅用于数值标签的显示：
		\badcode
			"data": {
				"min": 0,
				"max": 100,
				"step": 5,
				"suffix": "%",
				"default": 55
			}
		\endcode
		CheckBox的格式与RadioButton相同，同样只提供默认是否选中即可。
	*/

	/*!
		\fn Visindigo::Widgets::ConfigWidget::reseted()
		\since Visindigo 0.13.0
		已重置的信号，这个信号只有在独立模式下，单击重置按钮并
		完成重置操作后才会发出。直接调用resetConfig()函数不会发出此信号。
	*/

	/*!
		\fn Visindigo::Widgets::ConfigWidget::saved()
		\since Visindigo 0.13.0
		已保存的信号，这个信号只有在独立模式下，单击保存按钮并
		完成保存操作后才会发出。直接调用saveConfig()函数不会发出此信号。
	*/

	/*!
		\fn Visindigo::Widgets::ConfigWidget::radioButtonChanged(const QString& node, bool checked)
		\since Visindigo 0.13.0
		\a node 配置项节点
		\a checked 当前选中状态
		当某个RadioButton的选中状态发生改变时发出此信号，node参数为该RadioButton绑定的配置项节点，checked参数为当前的选中状态。
	*/

	/*!
		\fn Visindigo::Widgets::ConfigWidget::comboBoxIndexChanged(const QString& node, int index, QString data)
		\since Visindigo 0.13.0
		\a node 配置项节点
		\a index 当前选中项的索引
		\a data 当前选中项的数据
		当某个ComboBox的选中项发生改变时发出此信号，node参数为该ComboBox绑定的配置项节点，index参数为当前选中项的索引，data参数为当前选中项的数据。
	*/

	/*!
		\fn Visindigo::Widgets::ConfigWidget::lineEditTextChanged(const QString& node, const QString& text)
		\since Visindigo 0.13.0
		\a node 配置项节点
		\a text 当前文本内容
		当某个LineEdit的文本内容发生改变时发出此信号，node参数为该LineEdit绑定的配置项节点，text参数为当前的文本内容。
	*/

	/*!
		\fn Visindigo::Widgets::ConfigWidget::textEditTextChanged(const QString& node, const QString& text)
		\since Visindigo 0.13.0
		\a node 配置项节点
		\a text 当前文本内容
		当某个TextEdit的文本内容发生改变时发出此信号，node参数为该TextEdit绑定的配置项节点，text参数为当前的文本内容。
	*/

	/*!
		\fn Visindigo::Widgets::ConfigWidget::colorChanged(const QString& node, const QColor& clr)
		\since Visindigo 0.13.0
		\a node 配置项节点
		\a clr 当前颜色
		当某个ColorDialog的颜色发生改变时发出此信号，node参数为该ColorDialog绑定的配置项节点，clr参数为当前的颜色。
	*/

	/*!
		\a parent 父窗口
		\since Visindigo 0.13.0
		类的构造函数
	*/
	ConfigWidget::ConfigWidget(QWidget* parent) :QFrame(parent) {
		d = new Visindigo::__Private__::ConfigWidgetPrivate(this);
	}

	/*!
		\since Visindigo 0.13.0
		析构函数
	*/
	ConfigWidget::~ConfigWidget() {
		delete d;
	}

	/*!
		\since Visindigo 0.13.0
		\a json 为CWJson的内容
		加载CWJson
	*/
	void ConfigWidget::loadCWJson(const QString& json) {
		d->loadCWJson(json);
	}

	/*!
		\since Visindigo 0.13.0
		手动设置目标配置文件路径和节点信息。
		\a path 目标配置文件路径，可以使用VIPlaceholder中的占位符。
		\a node 目标配置节点，如果不为空，则只读取和保存该节点的数据
		\a fileType 目标配置文件类型，目前仅支持json，可以不填或填入"json"。

		注意CWJson是只读的且只读一次，除非重新调用loadCWJson，否则
		调用此函数后CWJson中关于target和targetNode的设置将不再生效，但也不会被改写。
	*/
	void ConfigWidget::setTargetConfig(const QString& path, const QString& node, const QString& fileType) {
		d->TargetConfigPath = VIPlaceholder(path);
		if (not node.isEmpty()) {
			d->TargetConfigNode = node;
		}
		d->initConfig();
	}

	/*!
		\since Visindigo 0.13.0
		return 当下的配置数据，返回一个JsonConfig对象的指针，可以直接对其进行读写操作来获取或修改配置数据。
		return 的JsonConfig指针在此类的生命周期内始终有效，直到此类被销毁为止。
	*/
	Visindigo::Utility::JsonConfig* ConfigWidget::getConfig() {
		return &d->Config;
	}

	/*!
		\since Visindigo 0.13.0
		重置配置数据为默认值，默认值在CWJson中进行设置。
	*/
	void ConfigWidget::resetConfig() {
		d->resetConfig();
	}

	/*!
		\since Visindigo 0.13.0
		将当前配置数据同步到窗口中，更新窗口的显示状态。
	*/
	void ConfigWidget::syncConfig() {
		d->syncConfig();
	}

	/*!
		\since Visindigo 0.13.0
		将当前配置数据保存到目标配置文件中。

		如果目标文件路径未设置，则此函数不执行任何操作。
	*/
	void ConfigWidget::saveConfig() {
		d->saveConfig();
	}

	/*!
		\since Visindigo 0.13.0
		\a node 配置项节点
		\a text 要设置的文本内容
		手动设置某个LineEdit的文本内容。
	*/
	void ConfigWidget::setLineEditText(const QString& node, const QString& text) {
		for (QLineEdit* obj : d->LineEditDefault.keys()) {
			if (obj->objectName() == node) {
				obj->setText(text);
				return;
			}
		}
	}

	/*!
		\since Visindigo 0.16.0
		\a node 配置项节点
		\a items 要设置的选项列表，格式为QList<QPair<QString, QString>>

		手动设置某个LineEdit的预设选项列表。
	*/
	void ConfigWidget::setLineEditPrefabricatedItems(const QString& node, const QList<QPair<QString, QString>>& items) {
		for (QLineEdit* obj : d->LineEditDefault.keys()) {
			if (obj->objectName() == node) {
				QComboBox* comboBox = d->LineEditPrefabricatedComboBox.value(obj, nullptr);
				if (comboBox) {
					comboBox->clear();
					comboBox->addItem(VITRL("Visindigo::widgets.configWidget.freeInput"), QString());
					for (const QPair<QString, QString>& item : items) {
						comboBox->addItem(VI18N(item.first), item.second);
					}
					// 下拉框要反映输入框当前的值，否则已经等于某个预置项时还会停在"自由填写"上。
					// 这里 setCurrentIndex 触发的是同一个 setText(相同文本不会发信号)，不会反向改坏输入框。
					const int index = comboBox->findData(obj->text());
					comboBox->setCurrentIndex(index < 0 ? 0 : index);
					comboBox->setToolTip(comboBox->itemData(comboBox->currentIndex()).toString());
					comboBox->setVisible(not items.isEmpty());
					// 选项在运行时才确定，宽度也要跟着重算
					QWidget* container = obj->parentWidget();
					if (container != nullptr) {
						const int preferred = d->lineEditContainerPreferredWidth(obj, comboBox);
						d->ControlPreferredWidth[container] = preferred;
						if (auto label = dynamic_cast<Visindigo::Widgets::MultiLabel*>(container->parentWidget())) {
							label->setCustomWidgetPreferredWidth(preferred);
						}
					}
				}
				return;
			}
		}
	}

	/*!
		\since Visindigo 0.13.0
		\a node 配置项节点
		\a index 要设置的选中项索引
		手动设置某个ComboBox的选中项。
	*/
	void ConfigWidget::setComboBoxIndex(const QString& node, int index) {
		for (QComboBox* obj : d->ComboBoxDefault.keys()) {
			if (obj->objectName() == node) {
				if (index >= 0 && index < obj->count()) {
					obj->setCurrentIndex(index);
				}
				return;
			}
		}
	}

	/*!
		\since Visindigo 0.16.0
		\a node 配置项节点
		\a items 要设置的选项列表，格式为QList<QPair<QString, QString>>，其中第一个QString为选项显示文本，第二个QString为选项数据。
		\a defaultIndex 默认选中项索引，用于重置设置使用，默认为0，它不控制设置后的直接选中项。

		手动设置某个ComboBox的选项列表。
		这对于那些不能通过CWJson静态定义选项列表的场景非常有用，
		比如选项列表需要根据其他配置项动态生成，或者选项列表过长不适合放在CWJson中。

		\note 调用这个函数后，会直接选择第一个选项。如果要修改，请另行调用setComboBoxIndex()函数来设置选中项。
		默认选中项索引仅用于resetConfig()函数重置时使用，不会影响直接调用setComboBoxIndex()函数后的选中项。
	*/
	void ConfigWidget::setComboBoxItems(const QString& node, const QList<QPair<QString, QString>>& items, qint32 defaultIndex) {
		for (QComboBox* obj : d->ComboBoxDefault.keys()) {
			if (obj->objectName() == node) {
				obj->clear();
				for (const QPair<QString, QString>& item : items) {
					obj->addItem(item.first, item.second);
				}
				if (defaultIndex >= 0 && defaultIndex < obj->count()) {
					d->ComboBoxDefault[obj] = items[defaultIndex].second;
				}
				obj->setCurrentIndex(0);
				return;
			}
		}
	}


	/*!
		\since Visindigo 0.13.0
		\a node 配置项节点
		\a checked 要设置的选中状态
		手动设置某个RadioButton的选中状态。
	*/
	void ConfigWidget::setRadioButtonChecked(const QString& node, bool checked) {
		for (QRadioButton* obj : d->RadioButtonDefault.keys()) {
			if (obj->objectName() == node) {
				obj->setChecked(checked);
				return;
			}
		}
	}

	/*!
		\since Visindigo 0.18.0
		\a node 配置项节点
		\a value 要设置的滑块值
		手动设置某个Slider的值。超出范围的值会被QSlider自动限制到范围内。
	*/
	void ConfigWidget::setSliderValue(const QString& node, int value) {
		for (QSlider* obj : d->SliderDefault.keys()) {
			if (obj->objectName() == node) {
				obj->setValue(value);
				return;
			}
		}
	}

	/*!
		\since Visindigo 0.18.0
		\a node 配置项节点
		\a checked 要设置的选中状态
		手动设置某个CheckBox的选中状态。
	*/
	void ConfigWidget::setCheckBoxChecked(const QString& node, bool checked) {
		for (QCheckBox* obj : d->CheckBoxDefault.keys()) {
			if (obj->objectName() == node) {
				obj->setChecked(checked);
				return;
			}
		}
	}

	/*!
		\since Visindigo 0.14.0
		\a independent 设置独立模式。独立模式下将显示重置和保存按钮，非独立模式下隐藏重置和保存按钮。
		\a saveNeedRestart 设置保存后是否需要重启生效的提示，目前仅在独立模式下生效。
		请注意，需要重启的提示也仅作提示，不会强制要求用户重启。

		如果ConfigWidget不是独立模式，从外部接管配置文件的读取和保存，那么独立模式和保存后需要
		重启的提示都无效。
	*/
	void ConfigWidget::setIndependentMode(bool independent, bool saveNeedRestart) {
		d->IndependentMode = independent;
		d->saveNeedRestart = saveNeedRestart;
		d->ButtonWidget->setVisible(independent);
	}

	/*!
		\since Visindigo 0.13.0
		return 独立模式状态。
	*/
	bool ConfigWidget::isIndependentMode() const {
		return d->IndependentMode;
	}

	/*!
		\since Visindigo 0.14.0
		return 保存后是否需要重启的提示状态。
	*/
	bool ConfigWidget::isSaveNeedRestart() const {
		return d->saveNeedRestart;
	}
}