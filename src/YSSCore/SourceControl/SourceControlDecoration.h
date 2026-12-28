#ifndef YSSCore_SourceControl_SourceControlDecoration_h
#define YSSCore_SourceControl_SourceControlDecoration_h
#include "YSSCoreCompileMacro.h"
#include <QtCore/qstring.h>
#include <QtGui/qcolor.h>
#include <QtGui/qicon.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlDecorationPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlDecoration final {
	public:
		SourceControlDecoration();
		VIMoveable(SourceControlDecoration);
		VICopyable(SourceControlDecoration);
		~SourceControlDecoration();
	public:
		QString getBadge() const;
		void setBadge(const QString& badge);
		QString getToolTip() const;
		void setToolTip(const QString& toolTip);
		QColor getColor() const;
		void setColor(const QColor& color);
		QIcon getIcon() const;
		void setIcon(const QIcon& icon);
		bool isFaded() const;
		void setFaded(bool faded);
		bool isStruckThrough() const;
		void setStruckThrough(bool struckThrough);
	public:
		bool isEmpty() const;
	private:
		SourceControlDecorationPrivate* d;
	};
}
#endif // YSSCore_SourceControl_SourceControlDecoration_h
