#ifndef Visindigo_Widgets_private_ConfigWidget_p_h
#define Visindigo_Widgets_private_ConfigWidget_p_h
#include <QtGui/qcolor.h>
#include <QtCore/qobject.h>
#include <QtCore/qlist.h>
#include <QtCore/qmap.h>
#include "Utility/JsonConfig.h"
class QString;
class QVBoxLayout;
class QWidget;
class QRadioButton;
class QComboBox;
class QLineEdit;
class QTextEdit;
class QLabel;
class QPushButton;
class QHBoxLayout;
class QToolButton;
class QSlider;
class QCheckBox;
class QScrollArea;
namespace Visindigo::Widgets {
	class ConfigWidget;
}

namespace Visindigo::__Private__ {
	class ConfigWidgetPrivate :public QObject {
		Q_OBJECT;
		friend class Visindigo::Widgets::ConfigWidget;
	protected:
		QString TargetConfigPath;
		QString TargetConfigNode;
		QVBoxLayout* Layout = nullptr;
		// 配置项区域放在滚动区里：条目多起来之后必须能滚动，
		// 否则布局会把各卡片压到最小高度，标题和描述会被挤没。
		QScrollArea* ScrollArea = nullptr;
		QWidget* ContentWidget = nullptr;
		QVBoxLayout* ContentLayout = nullptr;
		Visindigo::Utility::JsonConfig Config = Visindigo::Utility::JsonConfig();
		QMap<QComboBox*, QString> ComboBoxDefault;
		QMap<QRadioButton*, bool> RadioButtonDefault;
		QMap<QLineEdit*, QString> LineEditDefault;
		QMap<QLineEdit*, QComboBox*> LineEditPrefabricatedComboBox;
		QMap<QTextEdit*, QString> TextEditDefault;
		QMap<QLabel*, QString> ColorDialogDefault;
		QMap<QSlider*, int> SliderDefault;
		QMap<QCheckBox*, bool> CheckBoxDefault;
		// 每个右侧控件的首选宽度，由对应的 widget_XXX 在构造时算好
		QMap<QWidget*, int> ControlPreferredWidth;
		QList<QWidget*> SettingsWidget;
		QList<QToolButton*> FileButtons;
		QWidget* ButtonWidget = nullptr;
		QPushButton* ResetButton = nullptr;
		QPushButton* SaveButton = nullptr;
		QHBoxLayout* ButtonLayout = nullptr;
		Visindigo::Widgets::ConfigWidget* self;
		bool IndependentMode = false;
		bool saveNeedRestart = false;
		ConfigWidgetPrivate(Visindigo::Widgets::ConfigWidget* self);
		~ConfigWidgetPrivate();
		void loadCWJson(const QString& json);
		void initConfig();
		void syncConfig();
		void resetConfig();
		void spawnConfig();
		void saveConfig();
		virtual bool eventFilter(QObject* watched, QEvent* event) override;
		QList<QWidget*> spawnWidget(QList<Visindigo::Utility::JsonConfig>& config);
		QWidget* widgetSpawner(Visindigo::Utility::JsonConfig& config, const QString& parentPath = "");
		QWidget* widgetRouter(const QString& type, const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		QWidget* widget_QFrame(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		QWidget* widget_ComboBox(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		QWidget* widget_RadioButton(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		QWidget* widget_LineEdit(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		QWidget* widget_TextEdit(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		QWidget* widget_ColorDialog(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		QWidget* widget_Slider(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		QWidget* widget_CheckBox(const QString& node, Visindigo::Utility::JsonConfig& config, bool readOnly);
		// 右栏控件的首选宽度：优先取构造时算好的值，否则退回 sizeHint
		int controlPreferredWidth(QWidget* widget) const;
		// 输入框容器（输入框 + 可选的选择按钮 + 预置下拉）的首选宽度
		int lineEditContainerPreferredWidth(QLineEdit* lineEdit, QComboBox* comboBox) const;
	private slots:
		void onPaletteChanged();
		void onComboBoxIndexChanged(int index);
		void onRadioButtonChanged(bool checked);
		void onLineEditTextChanged(QString str);
		void onTextEditTextChanged();
		void onColorChanged(const QColor& clr);
		void onSliderValueChanged(int value);
		void onCheckBoxChanged(bool checked);
	};
}
#endif // Visindigo_Widgets_private_ConfigWidget_p_h
