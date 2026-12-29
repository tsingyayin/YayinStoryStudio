#include "Plugin_YSSGit.h"
#include "GitGraphWidget.h"
#include "GitCommitWidget.h"
#include "GitSourceControlProvider.h"
#include "GitFileTemplateProvider.h"

namespace YSS::Git {
	namespace {
		QByteArray gitIgnoreTemplateContent() {
			return QByteArray(R"GITIGNORE(# 构建产物
/build/
/dist/
/out/
/cmake-build-*/
*.obj
*.pdb
*.dll
*.exe
*.lib
*.so
*.dylib

# IDE 与编辑器
.vs/
.vscode/
.idea/
*.user
*.suo

# 依赖与缓存
/node_modules/
/vendor/
__pycache__/
*.pyc
.cache/

# 环境与日志
.env
.env.*
*.log
*.tmp

# 系统文件
.DS_Store
Thumbs.db
Desktop.ini
)GITIGNORE");
		}

		QByteArray gitAttributesTemplateContent() {
			return QByteArray(R"GITATTRIBUTES(* text=auto

# 常见文本文件统一使用 LF
*.c      text eol=lf
*.h      text eol=lf
*.cpp    text eol=lf
*.hpp    text eol=lf
*.md     text eol=lf
*.json   text eol=lf
*.xml    text eol=lf
*.yml    text eol=lf
*.yaml   text eol=lf
*.sh     text eol=lf

# Windows 脚本使用 CRLF
*.bat    text eol=crlf
*.cmd    text eol=crlf
*.ps1    text eol=crlf

# 二进制文件
*.png binary
*.jpg binary
*.jpeg binary
*.gif binary
*.ico binary
*.pdf binary
*.zip binary
*.7z binary
*.ttf binary
*.otf binary
*.wav binary
*.mp3 binary
*.mp4 binary
)GITATTRIBUTES");
		}

		QByteArray readmeTemplateContent() {
			return QByteArray(R"README(# 项目名称

简要描述项目的用途、目标和主要功能。

## 功能特性

- 特性一
- 特性二
- 特性三

## 快速开始

### 环境要求

- 列出运行或开发所需的工具与版本。

### 安装与运行

```bash
# 在此填写安装或启动命令
```

## 使用说明

补充常见使用方式和示例。

## 项目结构

简要说明重要目录和文件。

## 贡献

欢迎提交 Issue 或 Pull Request。

## 许可证

本项目采用 [LICENSE](LICENSE.md) 中声明的许可证。
)README");
		}

		QByteArray licenseTemplateContent() {
			return QByteArray(R"LICENSE(MIT License

Copyright (c) [Year] [Copyright Holder]

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
)LICENSE");
		}
	}

	Main::Main() : YSSCore::Editor::EditorPlugin("cn.yxgeneral.yayinstorystudio.plugin.yssgit") {
		setPluginVersion(Compiled_VIAPI_Version);
		setPluginName("YSS Git");
		setPluginAuthor({ "Tsing Yayin" });
		setPluginDescription("Git source control provider for Yayin Story Studio");
	}

	Main::~Main() {}

	void Main::onPluginEnable() {
		registerSourceControlProvider(new GitSourceControlProvider(this));
		registerFileServer(new GitGraphFileServer(this));
		registerFileServer(new GitCommitFileServer(this));
		registerFileTemplateProvider(new GitFileTemplateProvider(this,
			"YSS Git Ignore File Template Provider", "YSSGit_GitIgnoreFileTemplate",
			"YSSGitGitIgnoreFile", "Git 忽略规则（.gitignore）",
			"创建包含常见构建产物、IDE 和系统文件规则的 .gitignore。",
			QStringList({ "Git", "版本控制", "配置" }),
			QStringLiteral(".gitignore"), gitIgnoreTemplateContent(), QStringLiteral("gitignore")));
		registerFileTemplateProvider(new GitFileTemplateProvider(this,
			"YSS Git Attributes File Template Provider", "YSSGit_GitAttributesFileTemplate",
			"YSSGitGitAttributesFile", "Git 属性配置（.gitattributes）",
			"创建 .gitattributes，配置文本换行与二进制文件处理规则。",
			QStringList({ "Git", "版本控制", "配置" }),
			QStringLiteral(".gitattributes"), gitAttributesTemplateContent(), QStringLiteral("gitattributes")));
		registerFileTemplateProvider(new GitFileTemplateProvider(this,
			"YSS Git README File Template Provider", "YSSGit_ReadmeFileTemplate",
			"YSSGitReadmeFile", "README 文档（README.md）",
			"创建带基础章节的 README.md 项目说明文档。",
			QStringList({ "Git", "版本控制", "README", "文档" }),
			QStringLiteral("README.md"), readmeTemplateContent(), QStringLiteral("md")));
		registerFileTemplateProvider(new GitFileTemplateProvider(this,
			"YSS Git License File Template Provider", "YSSGit_LicenseFileTemplate",
			"YSSGitLicenseFile", "LICENSE 许可证（LICENSE.md）",
			"创建 MIT License 的 LICENSE.md 许可证模板。",
			QStringList({ "Git", "版本控制", "LICENSE", "文档" }),
			QStringLiteral("LICENSE.md"), licenseTemplateContent(), QStringLiteral("md")));
	}

	void Main::onPluginDisable() {}
}
