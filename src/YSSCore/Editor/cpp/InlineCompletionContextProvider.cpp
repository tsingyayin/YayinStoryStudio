#include "Editor/InlineCompletionContextProvider.h"
#include "Editor/TextEdit.h"

namespace YSSCore::Editor {
	class InlineCompletionPromptContextPrivate {
		friend class InlineCompletionPromptContext;
	protected:
		QString Instructions;
		QString Context;
		QString LanguageName;
	};

	InlineCompletionPromptContext::InlineCompletionPromptContext() : d(new InlineCompletionPromptContextPrivate()) {}

	InlineCompletionPromptContext::~InlineCompletionPromptContext() {
		delete d;
		d = nullptr;
	}

	QString& InlineCompletionPromptContext::getInstructions() { return d->Instructions; }
	const QString& InlineCompletionPromptContext::getInstructions() const { return d->Instructions; }
	void InlineCompletionPromptContext::setInstructions(const QString& instructions) { d->Instructions = instructions; }
	QString& InlineCompletionPromptContext::getContext() { return d->Context; }
	const QString& InlineCompletionPromptContext::getContext() const { return d->Context; }
	void InlineCompletionPromptContext::setContext(const QString& context) { d->Context = context; }
	QString& InlineCompletionPromptContext::getLanguageName() { return d->LanguageName; }
	const QString& InlineCompletionPromptContext::getLanguageName() const { return d->LanguageName; }
	void InlineCompletionPromptContext::setLanguageName(const QString& languageName) { d->LanguageName = languageName; }

	InlineCompletionContextProvider::InlineCompletionContextProvider(TextEdit* textEdit)
		: QObject(textEdit), TextEditPtr(textEdit) {}

	InlineCompletionContextProvider::~InlineCompletionContextProvider() = default;

	TextEdit* InlineCompletionContextProvider::getTextEdit() const {
		return TextEditPtr;
	}
}
