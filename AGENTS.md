# AGENTS.md

> 本文件供人类维护者与 AI 编码助手（GitHub Copilot / Agent Mode 等）共同使用，会被 AI 助手自动加载。
> **完整规范与代码示例见 [`CONTRIBUTING.md`](./CONTRIBUTING.md)，一切以它为准。**
> **Pull request 规范见 [`PULL_REQUEST_TEMPLATE.md`](./PULL_REQUEST_TEMPLATE.md)。**

## Agent 运行资源约束

- 在 YSS 仓库中运行 Agent 时，目标内存峰值应尽量控制在 **1 GB** 以内。
- **禁止在仓库根目录进行全量递归列举或全文检索**（如根目录 `list_files` / `search_files`、`Get-ChildItem -Recurse`）。本仓库包含大量被忽略的构建产物与缓存（`x64/`、`.vs/`、`qt_creator/build/`、`binary/`、`doc/html/`、`*.pdb`、`*.ipch`、`*.7z` 等），总量超过 20 GB，其中存在 1.2 GB 的压缩包和多个 500 MB 以上的文件。
- 文本检索优先使用 `git grep`，或把 `search_files` / `Get-ChildItem` 限定到具体源码目录和文件；必要时先排除构建目录、二进制文件和大文件。
- 避免并行执行多个全量扫描或大文件读取操作；读取大文件时使用分页或流式读取，避免 `Get-Content -Raw`、`Out-String` 等整块加载方式。
- 命令输出尽早使用 `Select-Object -First` 等方式截断，不要让后续管道处理完整的大结果集。
