/*!
	\class YSSFileExt::YSSConfigInlineCompletionContextProvider
	\brief 通用配置语言的内联补全上下文提供者.
	\since YSS 0.19.0
	\inmodule YSSFileExt

	为 JSON、YAML、XML、TOML、INI 与 Markdown 设置语言名和该语言的输出规则，
	并委派对应语言服务器追加光标处的结构化上下文（当前路径、已有键、所属表/节、
	已打开标签、Markdown 标题层级等），供内联补全模型使用。
*/
#ifndef Plugin_YSSFileExt_LangServer_YSSInlineCompletionContextProvider_h
#define Plugin_YSSFileExt_LangServer_YSSInlineCompletionContextProvider_h
#include <Editor/InlineCompletionContextProvider.h>
#include <QtCore/qstring.h>
#include <QtCore/qstringlist.h>

namespace YSSFileExt {
	enum class YSSConfigLanguage {
		Json,
		Yaml,
		Xml,
		Toml,
		Ini,
		Markdown
	};

	struct YSSInlineCompletionDocument {
		QStringList Lines;
		QString FullText;
		qint32 Position = 0;   // 光标的绝对位置，与 FullText 对应
		qint32 Line = 0;       // 0-based
		qint32 Column = 0;     // 0-based
	};

	namespace InlineCompletionContext {
		QString leadingWhitespace(const QString& line);
		QString describeIndentation(const QString& line);
		QString formatTokenList(const QStringList& tokens, qint32 maxCount = 24);
		QString formatPathComponent(const QString& component);
		QString joinPath(const QString& parent, const QString& component);

		// 各语言在对应 LangServer 的实现文件中提供；向 out 追加该语言的光标上下文。
		void appendJsonContext(QStringList& out, const YSSInlineCompletionDocument& document);
		void appendYamlContext(QStringList& out, const YSSInlineCompletionDocument& document);
		void appendXmlContext(QStringList& out, const YSSInlineCompletionDocument& document);
		void appendTomlContext(QStringList& out, const YSSInlineCompletionDocument& document);
		void appendIniContext(QStringList& out, const YSSInlineCompletionDocument& document);
		void appendMarkdownContext(QStringList& out, const YSSInlineCompletionDocument& document);
	}

	// 不需要自己的信号与槽，与项目中其他只用 lambda 连接的 QObject 派生类一样省略 Q_OBJECT。
	class YSSConfigInlineCompletionContextProvider : public YSSCore::Editor::InlineCompletionContextProvider {
	public:
		explicit YSSConfigInlineCompletionContextProvider(YSSCore::Editor::TextEdit* textEdit, YSSConfigLanguage language);
		virtual ~YSSConfigInlineCompletionContextProvider();
	public:
		virtual void onInlineCompletion(YSSCore::Editor::InlineCompletionPromptContext& context, qint32 position,
			const QString& prefix, const QString& suffix) override;
	private:
		YSSConfigLanguage Language;
	};
}
#endif // Plugin_YSSFileExt_LangServer_YSSInlineCompletionContextProvider_h
