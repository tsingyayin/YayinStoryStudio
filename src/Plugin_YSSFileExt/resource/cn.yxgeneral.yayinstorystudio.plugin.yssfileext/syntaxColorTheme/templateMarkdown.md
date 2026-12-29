---
title: YSS Markdown 颜色主题预览样本
author: Tsing Yayin
tags: [markdown, syntax, theme]
---

# 一级标题 Heading 1

这是一段普通文本，包含 **粗体**、*斜体*、***粗斜体***、~~删除线~~ 和 `行内代码`。
也支持转义字符：\*不是斜体\*，以及实体：&amp; &lt; &gt; &#169;。

## 二级标题 Heading 2

> 引用文本可以嵌套：
> > 这是一段嵌套引用。
>
> 引用中也可以有 **粗体**、`inline code` 和一个[链接](https://example.com)。

### 列表

- 无序列表项一
- 无序列表项二，带有 `inline code`
  - 嵌套子项
* 星号列表项
+ 加号列表项

1. 有序列表项一
2. 有序列表项二
   1. 嵌套有序项

- [ ] 待办事项
- [x] 已完成事项

### 链接与图片

[YSS 项目主页](https://example.com "项目主页") 是行内链接。
参考链接：[Markdown 规范][spec]。
自动链接：<https://example.com>，邮箱：<dev@example.com>。
图片：![示例图片](https://example.com/image.png)

[spec]: https://spec.commonmark.org/ "CommonMark"

行内 HTML：<span class="tag" data-id="1">标签</span>，HTML 注释：<!-- 行内注释 -->。
<!--
	多行 HTML 注释
	跨行延续
-->

### 表格

| 语法 | 样式 | 说明 |
| :--- | :---: | ---: |
| **粗体** | `Strong` | 加粗文本 |
| *斜体* | `Emphasis` | 倾斜文本 |
| ~~删除~~ | `Strikethrough` | 删除线 |

### 代码块

```cpp
int main() {
	return 0;
}
```

~~~
Tilde 围栏代码块同样支持跨行着色。
~~~

---

Setext 标题
===========

另一个 Setext 标题
------------------

分隔线上方是普通段落。
***
