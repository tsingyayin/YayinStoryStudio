#ifndef YSSCore_Editor_InlineCompletionContextProvider_h
#define YSSCore_Editor_InlineCompletionContextProvider_h
#include "YSSCoreCompileMacro.h"
#include <QtCore/qobject.h>
#include <QtCore/qstring.h>
// Forward declarations
namespace YSSCore::Editor {
	class TextEdit;
	class InlineCompletionPromptContextPrivate;
}
// Main
namespace YSSCore::Editor {
	class YSSCoreAPI InlineCompletionPromptContext {
	public:
		InlineCompletionPromptContext();
		~InlineCompletionPromptContext();
		InlineCompletionPromptContext(const InlineCompletionPromptContext&) = delete;
		InlineCompletionPromptContext& operator=(const InlineCompletionPromptContext&) = delete;
	public:
		QString& getInstructions();
		const QString& getInstructions() const;
		void setInstructions(const QString& instructions);
		QString& getContext();
		const QString& getContext() const;
		void setContext(const QString& context);
		QString& getLanguageName();
		const QString& getLanguageName() const;
		void setLanguageName(const QString& languageName);
	private:
		InlineCompletionPromptContextPrivate* d;
	};

	class YSSCoreAPI InlineCompletionContextProvider : public QObject {
		Q_OBJECT;
	public:
		explicit InlineCompletionContextProvider(TextEdit* textEdit);
		virtual ~InlineCompletionContextProvider();
		TextEdit* getTextEdit() const;
		/*!
			\since YSS 0.19.0
			\a context 供提供者填充的语言相关提示词。
			\a position 光标在文档中的绝对位置。
			\a prefix 截取后的光标前文本。
			\a suffix 截取后的光标后文本。

			每次内联补全请求前在 GUI 线程调用。通过 context.setInstructions() 注入追加到
			系统提示词的规则说明，通过 context.setContext() 注入用户提示词中的语言上下文
			（例如 DSL 语法、当前规则、候选值列表等），通过 context.setLanguageName() 可
			覆盖默认按扩展名推断的语言名。
		*/
		virtual void onInlineCompletion(InlineCompletionPromptContext& context, qint32 position,
			const QString& prefix, const QString& suffix) = 0;
	private:
		TextEdit* TextEditPtr = nullptr;
	};
}
#endif
