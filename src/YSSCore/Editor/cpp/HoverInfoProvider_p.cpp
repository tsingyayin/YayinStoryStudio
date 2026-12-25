#include <QtWidgets/qscrollbar.h>
#include <QtWidgets/qstackedwidget.h>
#include <Widgets/LiquidGlassEffect.h>
#include <Widgets/MarkdownView.h>
#include <Widgets/ThemeManager.h>
#include "Editor/private/HoverInfoProvider_p.h"

namespace YSSCore::__Private__ {
	HoverInfoWidget::HoverInfoWidget(QWidget* parent) :QFrame(parent) {
		this->setFixedSize(DefaultWidth, DefaultHeight);
		auto* glass = new Visindigo::Widgets::LiquidGlassEffect(this);
		this->setGraphicsEffect(glass);
		auto font = this->font();
		font.setPointSizeF(font.pointSizeF() * 0.8);
		this->setFont(font);
		ContentStack = new QStackedWidget(this);
		ContentArea = new QTextBrowser(ContentStack);
		MarkdownArea = new YSSCore::Widgets::MarkdownBrowser(ContentStack);
		ContentStack->addWidget(ContentArea);
		ContentStack->addWidget(MarkdownArea);
		ContentStack->setCurrentWidget(ContentArea);
		Layout = new QVBoxLayout(this);
		this->setLayout(Layout);
		Layout->addWidget(ContentStack);
		Layout->setContentsMargins(0, 0, 0, 0);
		Visindigo::Widgets::LiquidGlassEffect::applyForegroundAlpha(this);
	}

	void HoverInfoWidget::setPlainText(const QString& text) {
		ContentStack->setCurrentWidget(ContentArea);
		ContentArea->setPlainText(text);
	}

	void HoverInfoWidget::setMarkdown(const QString& md) {
		ContentStack->setCurrentWidget(MarkdownArea);
		MarkdownArea->setMarkdown(md);
	}

	void HoverInfoWidget::setHtml(const QString& html) {
		ContentStack->setCurrentWidget(ContentArea);
		ContentArea->setHtml(html);
	}

	void HoverInfoWidget::scrollBy(qint32 deltaY) {
		QAbstractScrollArea* area = qobject_cast<QAbstractScrollArea*>(ContentStack->currentWidget());
		if (area == nullptr) {
			return;
		}
		QScrollBar* vBar = area->verticalScrollBar();
		vBar->setValue(vBar->value() + deltaY);
	}

	void HoverInfoWidget::recoverDefaultWidth() {
		this->setFixedWidth(DefaultWidth);
	}
}