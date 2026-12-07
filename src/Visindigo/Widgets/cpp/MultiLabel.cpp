#include <QtWidgets/qapplication.h>
#include <QtWidgets/qboxlayout.h>
#include <QtWidgets/qgridlayout.h>
#include <QtWidgets/qlabel.h>
#include "Widgets/MultiLabel.h"
namespace Visindigo::Widgets {
	class MultiLabelPrivate {
		friend class MultiLabel;
	protected:
		QLabel* Title;
		QLabel* Description;
		QLabel* Icon;
		// 标题与描述放在一个垂直布局里，作为整体在卡片内垂直居中，
		// 避免右侧控件变高时把标题和描述拉开（WinUI3 设置卡片的行为）
		QWidget* TextBlock;
		QVBoxLayout* TextLayout;
		QString PixmapPath;
		QGridLayout* Layout;
		QWidget* CustomWidget = nullptr;
		Qt::Orientation CustomWidgetOrientation = Qt::Horizontal;
		// 自适应：面板窄到放不下"文字列 + 控件"时，把控件换到描述下方（WinUI3 的窄面板行为）
		bool AdaptiveLayout = true;
		bool Stacked = false;
		// 左右两栏之间的空隙（图标列与文字列之间、文字列与自定义组件之间都用它）
		int HorizontalSpacing = 24;
		// 标题与描述之间的行距
		int VerticalSpacing = 4;
		// 换成上下布局后，描述与控件之间的空隙
		int StackedSpacing = 12;
		// 自定义组件的首选宽度；0 表示使用组件自身的 sizeHint
		int CustomWidgetPreferredWidth = 0;
		// 文字列至少要保留多少宽度，剩下的才给自定义组件
		int TextColumnMinimumWidth = 220;
		// 自定义组件无论如何缩窄，也不小于这个宽度；上下布局时作为最小宽度
		static const int MinimumControlWidth = 120;

		int preferredControlWidth() const {
			if (CustomWidget == nullptr) {
				return 0;
			}
			return CustomWidgetPreferredWidth > 0 ? CustomWidgetPreferredWidth : CustomWidget->sizeHint().width();
		}

		/// <summary>左右布局所需的最小宽度：文字列 + 两栏间距 + 控件至少拿到首选宽度的 3/5。</summary>
		int stackingThreshold() const {
			const int control = qMax(MinimumControlWidth, preferredControlWidth() * 3 / 5);
			return TextColumnMinimumWidth + HorizontalSpacing + control;
		}

		/// <summary>把三个部件按当前模式（左右 / 上下）重新摆进网格。</summary>
		void applyLayoutGeometry() {
			Layout->removeWidget(Icon);
			Layout->removeWidget(TextBlock);
			if (CustomWidget != nullptr) {
				Layout->removeWidget(CustomWidget);
			}
			Layout->setColumnStretch(0, 0);
			Layout->setColumnStretch(1, 0);
			Layout->setColumnStretch(2, 0);
			Layout->setRowStretch(0, 0);
			Layout->setRowStretch(1, 0);
			Layout->setHorizontalSpacing(HorizontalSpacing);
			TextLayout->setSpacing(VerticalSpacing);
			if (CustomWidgetOrientation != Qt::Horizontal || Stacked) {
				// 上下布局：图标 + 文字在上，控件独占下一行并铺满宽度
				Layout->setVerticalSpacing(StackedSpacing);
				Layout->addWidget(Icon, 0, 0, Qt::AlignLeft | Qt::AlignTop);
				Layout->addWidget(TextBlock, 0, 1);
				Layout->setColumnStretch(1, 1);
				if (CustomWidget != nullptr) {
					Layout->addWidget(CustomWidget, 1, 1, Qt::AlignLeft | Qt::AlignVCenter);
				}
			}
			else {
				Layout->setVerticalSpacing(0);
				Layout->addWidget(Icon, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
				Layout->addWidget(TextBlock, 0, 1, Qt::AlignVCenter);
				// 文字列吃掉多余宽度，把自定义组件顶到最右侧，和 WinUI3 设置卡片一致
				Layout->setColumnStretch(1, 1);
				if (CustomWidget != nullptr) {
					Layout->addWidget(CustomWidget, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
				}
			}
			Layout->invalidate();
		}
	};

	/*!
		\class Visindigo::Widgets::MultiLabel
		\brief 一个包含标题、描述和图标的标签组件.
		\since Visindigo 0.13.0
		\inmodule Visindigo

		这个类提供一个现代UI中特别常见的需求，即图标-标题-描述的组合展示。
		它允许开发者轻松地创建一个包含图标、标题和描述的标签组件。如果有需要，
		也可以通过addCustomWidget()方法添加一个自定义的子组件，以满足更复杂的布局需求。
	*/

	/*!
		\since Visindigo 0.13.0
		\a parent 父窗口

		构造函数
	*/
	MultiLabel::MultiLabel(QWidget* parent) : BorderFrame(parent) {
		d = new MultiLabelPrivate;
		d->Title = new QLabel(this);
		d->Title->setObjectName("TitleLabel");
		d->Description = new QLabel(this);
		d->Description->setObjectName("DescriptionLabel");
		d->Description->setWordWrap(true);
		d->Icon = new QLabel(this);
		d->Icon->setObjectName("IconLabel");
		d->TextBlock = new QWidget(this);
		d->TextLayout = new QVBoxLayout(d->TextBlock);
		d->TextLayout->setContentsMargins(0, 0, 0, 0);
		d->TextLayout->setSpacing(4);
		d->TextLayout->addWidget(d->Title);
		d->TextLayout->addWidget(d->Description);
		d->Layout = new QGridLayout(this);
		this->setLayout(d->Layout);
		d->Icon->setAlignment(Qt::AlignCenter);
		this->setPixmapFixedWidth(64);
		d->Icon->hide();
		d->Description->hide();
		this->setAlignment(Qt::AlignLeft);
		// 三栏一行：图标 / 文字块 / 右侧控件。文字块不加水平对齐，让它铺满文字列宽度——
		// 否则 QLabel 按 sizeHint 宽度算高度，换行后的描述会被裁掉。
		d->applyLayoutGeometry();
	}

	/*!
		\since Visindigo 0.13.0
		析构函数
	*/
	MultiLabel::~MultiLabel() {
		delete d;
	}

	/*!
		\since Visindigo 0.13.0
		\a str 要设置的标题文本

		设置标题文本
	*/
	void MultiLabel::setTitle(const QString& str) {
		d->Title->setText(str);
		//d->Title->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
	}

	/*!
		\since Visindigo 0.13.0
		\a str 要设置的描述文本

		设置描述文本
	*/
	void MultiLabel::setDescription(const QString& str) {
		d->Description->setText(str);
		if (not str.isEmpty()) {
			d->Description->show();
		}
		else {
			d->Description->hide();
		}
		QFont font = qApp->font();
		font.setPointSizeF(font.pointSizeF() * 0.9);
		d->Description->setFont(font);
		auto palette = qApp->palette();
		palette.setColor(QPalette::WindowText, palette.color(QPalette::WindowText).darker(120));
		d->Description->setPalette(palette);
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.13.0
		\a filePath 图标文件路径，可以是相对路径或绝对路径，支持常见的图像格式如PNG、JPEG等。

		设置图标路径
	*/
	void MultiLabel::setPixmapPath(const QString& filePath) {
		if (filePath.isEmpty()) {
			d->Icon->hide();
			this->updateCustomWidgetGeometry();
			return;
		}
		d->Icon->setStyleSheet("QLabel{border-image: url(" + filePath + ");}");
		d->PixmapPath = filePath;
		d->Icon->setFixedHeight(d->Icon->width());
		d->Icon->show();
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.13.0
		\a left 左边距, \a top 上边距, \a right 右边距, \a bottom 下边距

		设置内容边距
	*/
	void MultiLabel::setContentsMargins(int left, int top, int right, int bottom) {
		d->Layout->setContentsMargins(left, top, right, bottom);
	}

	/*!
		\since Visindigo 0.13.0
		\a spacing 组件间距

		设置组件间距
	*/
	void MultiLabel::setSpacing(int spacing) {
		d->HorizontalSpacing = spacing;
		d->VerticalSpacing = spacing;
		d->applyLayoutGeometry();
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.18.0
		\a horizontal 左右方向的间距，\a vertical 上下方向的间距

		分别设置水平与垂直间距。水平间距同时用作图标列与文字列、文字列与自定义组件之间的空隙。
	*/
	void MultiLabel::setContentSpacing(int horizontal, int vertical) {
		d->HorizontalSpacing = horizontal;
		d->VerticalSpacing = vertical;
		d->StackedSpacing = qMax(vertical * 3, 8);
		d->applyLayoutGeometry();
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.18.0
		\a width 首选宽度，0 表示使用组件自身的 sizeHint

		设置自定义子组件的首选宽度。组件靠右对齐且不会被拉伸，实际宽度取首选宽度与
		可用空间（扣除文字列的最小宽度）中的较小值，因此窗口变窄时控件会先让出空间。
	*/
	void MultiLabel::setCustomWidgetPreferredWidth(int width) {
		d->CustomWidgetPreferredWidth = width;
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.18.0
		\a width 文字列至少保留的宽度

		设置文字列（标题与描述）至少保留的宽度，避免右侧控件过宽把描述挤成一两个字宽。
	*/
	void MultiLabel::setTextColumnMinimumWidth(int width) {
		d->TextColumnMinimumWidth = qMax(0, width);
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.18.0
		\a enabled 是否启用自适应布局

		启用后，面板窄到放不下"文字列 + 控件"时，自动把自定义组件挪到描述下方并铺满整行；
		面板变宽后自动恢复左右布局。默认启用。
	*/
	void MultiLabel::setAdaptiveLayout(bool enabled) {
		d->AdaptiveLayout = enabled;
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.18.0

		按当前可用宽度更新自定义子组件的位置与宽度：
		\list
		\li 宽度够：左右布局，控件停在首选宽度并靠右；
		\li 宽度不够：改成上下布局，控件放到描述下方并铺满整行；
		\li 宽度介于两者之间：控件按比例让出空间，但不小于 MinimumControlWidth。
		\endlist
	*/
	void MultiLabel::updateCustomWidgetGeometry() {
		if (d->CustomWidget == nullptr) {
			return;
		}
		if (this->width() <= 0) {
			return;
		}
		const QMargins margins = d->Layout->contentsMargins();
		int available = this->width() - margins.left() - margins.right();
		const int spacing = d->HorizontalSpacing;
		if (d->Icon->isVisible()) {
			available -= d->Icon->width() + spacing;
		}
		available = qMax(available, 0);

		// 先决定布局方向：窄到放不下左右两栏就改成上下
		const bool wantStacked = d->CustomWidgetOrientation != Qt::Horizontal
			|| (d->AdaptiveLayout && available < d->stackingThreshold());
		if (wantStacked != d->Stacked) {
			d->Stacked = wantStacked;
			d->applyLayoutGeometry();
		}

		const int preferred = d->preferredControlWidth();
		int target;
		if (d->Stacked) {
			// 上下布局：控件铺满整行（与描述同宽）
			target = qMax(available, MultiLabelPrivate::MinimumControlWidth);
		}
		else {
			// 左右布局：文字列优先，空间不够时只给控件留下一半，但仍然不小于 MinimumControlWidth；
			// 本身就比 MinimumControlWidth 窄的控件（例如单选按钮）按自身宽度处理，不强行拉宽
			const int forControl = available - spacing;
			const int reservedForText = qMin(d->TextColumnMinimumWidth, forControl / 2);
			const int allowed = qMax(forControl - reservedForText, MultiLabelPrivate::MinimumControlWidth);
			const int floorWidth = qMin(preferred, MultiLabelPrivate::MinimumControlWidth);
			target = qMax(qMin(preferred, allowed), floorWidth);
		}
		// 对齐方式会让布局按 sizeHint 摆放而不拉伸，所以宽度的上下界都要设，才能精确控制
		if (d->CustomWidget->minimumWidth() != target || d->CustomWidget->maximumWidth() != target) {
			d->CustomWidget->setFixedWidth(target);
		}
	}

	/*!
		\since Visindigo 0.13.0
		return 标题文本
	*/
	QString MultiLabel::getTitle() {
		return d->Title->text();
	}

	/*!
		\since Visindigo 0.13.0
		return 描述文本
	*/
	QString MultiLabel::getDescription() {
		return d->Description->text();
	}

	/*!
		\since Visindigo 0.13.0
		return 图标路径
	*/
	QString MultiLabel::getPixmapPath() {
		return d->PixmapPath;
	}

	/*!
		\since Visindigo 0.13.0
		\a align 要设置的对齐方式

		设置文本对齐方式
	*/
	void MultiLabel::setAlignment(Qt::Alignment align) {
		if (d->Description->isVisible()) {
			d->Title->setAlignment(align);
			d->Description->setAlignment(align);
		}
		else {
			d->Title->setAlignment(align | Qt::AlignVCenter);
			d->Description->setAlignment(align | Qt::AlignVCenter);
		}
	}

	/*!
		\since Visindigo 0.13.0
		\a width 图标固定宽度，单位为像素

		设置图标固定宽度（高度会自动调整以保持正方形）
	*/
	void MultiLabel::setPixmapFixedWidth(int width) {
		d->Icon->setFixedWidth(width);
		d->Icon->setFixedHeight(width);
	}

	/*!
		\since Visindigo 0.13.0
		\a widget 要添加的自定义子组件

		添加一个自定义的子组件，位于标题和描述的右侧。

		这个函数会接管设置组件的所有权。调用此函数后
		不应再在外部保留该组件的指针。
	*/
	void MultiLabel::addCustomWidget(QWidget* widget) {
		if (d->CustomWidget != nullptr) {
			d->Layout->removeWidget(d->CustomWidget);
			d->CustomWidget->deleteLater();
		}
		d->CustomWidget = widget;
		widget->setParent(this);
		d->CustomWidget->show();
		d->applyLayoutGeometry();
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.14.0
		\a orientation 布局方向

		设置自定义子组件的布局方向，默认为水平布局。
	*/
	void MultiLabel::setCustomWidgetOrientation(Qt::Orientation orientation) {
		d->CustomWidgetOrientation = orientation;
		d->applyLayoutGeometry();
		this->updateCustomWidgetGeometry();
	}

	/*!
		\since Visindigo 0.13.0
		\a event resize事件

		由MultiLabel重载的resizeEvent函数，用于在组件大小发生改变时调整图标的高度以保持正方形。
		如果继承此类并重写了resizeEvent函数，则必须显式调用此函数以保持图标的正确显示，否则图标可能会变形或布局可能会错乱。
	*/
	void MultiLabel::resizeEvent(QResizeEvent* event) {
		if (d->Icon->isVisible()) {
			d->Icon->setFixedHeight(d->Icon->width());
		}
		this->updateCustomWidgetGeometry();
		BorderFrame::resizeEvent(event);
	}

	/*!
		\since Visindigo 0.16.0
		\a event 事件
		由MultiLabel重载的changeEvent函数，用于在主题发生改变时调整描述文本的颜色以保持与当前主题的协调。
		如果继承此类并重写了changeEvent函数，则必须显式调用此函数以保持描述文本的正确显示，否则描述文本可能会与当前主题不协调。
	*/
	void MultiLabel::changeEvent(QEvent* event) {
		if (event->type() == QEvent::PaletteChange) {
			auto palette = qApp->palette();
			palette.setColor(QPalette::WindowText, palette.color(QPalette::WindowText).darker(120));
			d->Description->setPalette(palette);
		}
	}

	/*!
		\since Visindigo 0.13.0
		return 当前的自定义子组件，如果没有则返回nullptr。
	*/
	QWidget* MultiLabel::getCustomWidget() {
		return d->CustomWidget;
	}
}