#ifndef YSSCore_SourceControl_SourceControlInputBox_h
#define YSSCore_SourceControl_SourceControlInputBox_h
#include "YSSCoreCompileMacro.h"
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::SourceControl {
	class SourceControlInputBoxPrivate;
}
// Main
namespace YSSCore::SourceControl {
	class YSSCoreAPI SourceControlInputBox final {
	public:
		SourceControlInputBox();
		VIMoveable(SourceControlInputBox);
		VICopyable(SourceControlInputBox);
		~SourceControlInputBox();
	public:
		QString getLabel() const;
		void setLabel(const QString& label);
		QString getPlaceholder() const;
		void setPlaceholder(const QString& placeholder);
		QString getText() const;
		void setText(const QString& text);
		bool isVisible() const;
		void setVisible(bool visible);
		bool isEnabled() const;
		void setEnabled(bool enabled);
		QString getAcceptActionID() const;
		void setAcceptActionID(const QString& actionID);
	private:
		SourceControlInputBoxPrivate* d;
	};
}
#endif // YSSCore_SourceControl_SourceControlInputBox_h
