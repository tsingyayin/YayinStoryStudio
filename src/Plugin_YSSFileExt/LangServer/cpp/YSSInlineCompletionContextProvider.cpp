#include "LangServer/YSSInlineCompletionContextProvider.h"
#include <Editor/TextEdit.h>

namespace YSSFileExt {
	namespace InlineCompletionContext {
		QString leadingWhitespace(const QString& line) {
			qint32 i = 0;
			while (i < line.size() && (line.at(i) == QLatin1Char(' ') || line.at(i) == QLatin1Char('\t'))) {
				++i;
			}
			return line.left(i);
		}

		QString describeIndentation(const QString& line) {
			const QString whitespace = leadingWhitespace(line);
			if (whitespace.isEmpty()) {
				return QStringLiteral("none");
			}
			qint32 tabs = 0;
			qint32 spaces = 0;
			for (const QChar c : whitespace) {
				if (c == QLatin1Char('\t')) {
					++tabs;
				}
				else {
					++spaces;
				}
			}
			QStringList parts;
			if (tabs > 0) {
				parts.append(tabs == 1 ? QStringLiteral("1 tab") : QStringLiteral("%1 tabs").arg(tabs));
			}
			if (spaces > 0) {
				parts.append(spaces == 1 ? QStringLiteral("1 space") : QStringLiteral("%1 spaces").arg(spaces));
			}
			return parts.join(QStringLiteral(" + "));
		}

		QString formatTokenList(const QStringList& tokens, qint32 maxCount) {
			if (tokens.isEmpty()) {
				return QStringLiteral("(none)");
			}
			const qint32 count = qMin<qint32>(tokens.size(), maxCount);
			QStringList formatted;
			formatted.reserve(count);
			for (qint32 i = 0; i < count; ++i) {
				QString token = tokens.at(i);
				token.replace(QLatin1Char('\n'), QLatin1Char(' '));
				token.replace(QLatin1Char('\r'), QLatin1Char(' '));
				if (token.size() > 80) {
					token = token.left(77) + QStringLiteral("...");
				}
				token.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
				token.replace(QLatin1Char('"'), QStringLiteral("\\\""));
				formatted.append(QLatin1Char('"') + token + QLatin1Char('"'));
			}
			QString result = formatted.join(QStringLiteral(", "));
			if (tokens.size() > count) {
				result += QStringLiteral(", ... (+%1 more)").arg(tokens.size() - count);
			}
			return result;
		}

		QString formatPathComponent(const QString& component) {
			if (component.isEmpty()) {
				return QStringLiteral("[\"\"]");
			}
			if (component.startsWith(QLatin1Char('[')) && component.endsWith(QLatin1Char(']'))) {
				return component;
			}
			bool simple = true;
			for (const QChar c : component) {
				if (!c.isLetterOrNumber() && c != QLatin1Char('_') && c != QLatin1Char('-')) {
					simple = false;
					break;
				}
			}
			if (simple) {
				return component;
			}
			QString escaped = component;
			escaped.replace(QLatin1Char('\n'), QLatin1Char(' '));
			escaped.replace(QLatin1Char('\r'), QLatin1Char(' '));
			escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
			escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
			return QStringLiteral("[\"%1\"]").arg(escaped);
		}

		QString joinPath(const QString& parent, const QString& component) {
			const QString formatted = formatPathComponent(component);
			if (parent.isEmpty()) {
				return formatted;
			}
			if (formatted.startsWith(QLatin1Char('['))) {
				return parent + formatted;
			}
			return parent + QLatin1Char('.') + formatted;
		}
	}

	namespace {
		QString languageNameForConfig(YSSConfigLanguage language) {
			switch (language) {
			case YSSConfigLanguage::Json:
				return QStringLiteral("JSON");
			case YSSConfigLanguage::Yaml:
				return QStringLiteral("YAML");
			case YSSConfigLanguage::Xml:
				return QStringLiteral("XML");
			case YSSConfigLanguage::Toml:
				return QStringLiteral("TOML");
			case YSSConfigLanguage::Ini:
				return QStringLiteral("INI");
			case YSSConfigLanguage::Markdown:
				return QStringLiteral("Markdown");
			}
			return QString();
		}

		QString languageInstructionsForConfig(YSSConfigLanguage language) {
			switch (language) {
			case YSSConfigLanguage::Json:
				return QStringLiteral(
					"You are completing a JSON document. Output only the exact characters to insert at the cursor.\n"
					"- JSON is strict: strings and object keys use double quotes; no comments, trailing commas, or unquoted keys.\n"
					"- Insert only a valid JSON value (string, number, true, false, null, object, array) where the surrounding text expects it.\n"
					"- Match the file's existing indentation (spaces vs tabs, indentation width) and key naming style.\n"
					"- Do not duplicate keys already present in the same object; do not repeat text that follows the cursor.");
			case YSSConfigLanguage::Yaml:
				return QStringLiteral(
					"You are completing a YAML document. Output only the exact characters to insert at the cursor.\n"
					"- Indent with spaces only, never tabs, and follow the indentation width already used in the file.\n"
					"- Use valid YAML 1.2 syntax: `key: value` mappings, `- item` sequences, and quotes only when needed.\n"
					"- Respect the current mapping/sequence context; do not duplicate keys in the same mapping.\n"
					"- Preserve block scalars (`|`, `>`) and flow collections (`[]`, `{}`); do not repeat text that follows the cursor.");
			case YSSConfigLanguage::Xml:
				return QStringLiteral(
					"You are completing an XML document. Output only the exact characters to insert at the cursor.\n"
					"- Output well-formed XML: elements must nest and close correctly, attribute values must be quoted (match the file's quote style), and `<`/`&` in text use entities.\n"
					"- When inside a start tag, complete attributes or close the tag (`>` or `/>`); when in element content, insert valid child elements or text matching the existing structure.\n"
					"- Match the file's indentation, element naming, attribute naming and quoting style; do not repeat text that follows the cursor.");
			case YSSConfigLanguage::Toml:
				return QStringLiteral(
					"You are completing a TOML document. Output only the exact characters to insert at the cursor.\n"
					"- Use `key = value` assignments, `[table]` / `[[array-table]]` headers, lowercase `true`/`false`, and valid TOML strings, numbers, arrays and inline tables.\n"
					"- Respect the current table: do not redefine existing keys in the same table and use dotted keys only when consistent with the file.\n"
					"- Match the file's indentation, key naming and string quoting style; do not repeat text that follows the cursor.");
			case YSSConfigLanguage::Ini:
				return QStringLiteral(
					"You are completing an INI configuration document. Output only the exact characters to insert at the cursor.\n"
					"- Sections use `[section]` on their own line; entries use `key=value`; comments start with `;` or `#`.\n"
					"- Match the existing key/value separator spacing, quoting, casing and line style.\n"
					"- Respect the current section; do not duplicate keys already present in the same section; do not repeat text that follows the cursor.");
			case YSSConfigLanguage::Markdown:
				return QStringLiteral(
					"You are completing a Markdown (CommonMark/GFM) document. Output only the exact characters to insert at the cursor.\n"
					"- Use Markdown/GFM syntax consistent with the document: ATX/setext headings, lists, tables, links, images, blockquotes, emphasis and fenced code blocks.\n"
					"- Continue the current block type naturally and match the document's language, heading style, list markers and indentation.\n"
					"- Close fences or delimiters when appropriate and do not repeat text that follows the cursor.");
			}
			return QString();
		}

		YSSInlineCompletionDocument buildDocument(YSSCore::Editor::TextEdit* editor, qint32 position) {
			YSSInlineCompletionDocument document;
			if (editor == nullptr) {
				return document;
			}
			document.FullText = editor->getPlainText();
			document.Position = qBound<qint32>(0, position, document.FullText.size());
			const QString& text = document.FullText;
			qint32 line = 0;
			qint32 lineStart = 0;
			for (qint32 i = 0; i < document.Position; ++i) {
				if (text.at(i) == QLatin1Char('\n')) {
					++line;
					lineStart = i + 1;
				}
			}
			document.Lines = text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
			if (document.Lines.isEmpty()) {
				document.Lines.append(QString());
			}
			document.Line = qBound<qint32>(0, line, document.Lines.size() - 1);
			document.Column = document.Position - lineStart;
			const QString& currentLine = document.Lines.at(document.Line);
			document.Column = qBound<qint32>(0, document.Column, currentLine.size());
			return document;
		}
	}

	YSSConfigInlineCompletionContextProvider::YSSConfigInlineCompletionContextProvider(YSSCore::Editor::TextEdit* textEdit,
		YSSConfigLanguage language) : YSSCore::Editor::InlineCompletionContextProvider(textEdit), Language(language) {}

	YSSConfigInlineCompletionContextProvider::~YSSConfigInlineCompletionContextProvider() = default;

	void YSSConfigInlineCompletionContextProvider::onInlineCompletion(
		YSSCore::Editor::InlineCompletionPromptContext& context, qint32 position,
		const QString& prefix, const QString& suffix) {
		Q_UNUSED(prefix);
		Q_UNUSED(suffix);
		context.setLanguageName(languageNameForConfig(Language));
		context.setInstructions(languageInstructionsForConfig(Language));
		if (getTextEdit() == nullptr) {
			return;
		}
		const YSSInlineCompletionDocument document = buildDocument(getTextEdit(), position);
		const QString currentLine = document.Lines.value(document.Line);
		const QString lineBeforeCursor = currentLine.left(document.Column);
		QStringList lines;
		lines.append(QStringLiteral("Cursor position: line %1, column %2 (1-based). Indentation before cursor: %3.")
			.arg(document.Line + 1).arg(document.Column + 1)
			.arg(InlineCompletionContext::describeIndentation(lineBeforeCursor)));
		switch (Language) {
		case YSSConfigLanguage::Json:
			InlineCompletionContext::appendJsonContext(lines, document);
			break;
		case YSSConfigLanguage::Yaml:
			InlineCompletionContext::appendYamlContext(lines, document);
			break;
		case YSSConfigLanguage::Xml:
			InlineCompletionContext::appendXmlContext(lines, document);
			break;
		case YSSConfigLanguage::Toml:
			InlineCompletionContext::appendTomlContext(lines, document);
			break;
		case YSSConfigLanguage::Ini:
			InlineCompletionContext::appendIniContext(lines, document);
			break;
		case YSSConfigLanguage::Markdown:
			InlineCompletionContext::appendMarkdownContext(lines, document);
			break;
		}
		QString text = lines.join(QLatin1Char('\n')).trimmed();
		constexpr qsizetype MaxContextChars = 6000;
		if (text.size() > MaxContextChars) {
			text.truncate(MaxContextChars);
		}
		if (!text.isEmpty()) {
			context.setContext(text);
		}
	}
}
