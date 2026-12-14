# CherryTree 工作空间增强版 / CherryTree Workspace Enhanced

> **English**: This project is a modified distribution based on [Cherrytree](https://github.com/giuspen/cherrytree)
> by Giuseppe Penone and Evgenii Gurianov, licensed under the GNU GPL-3.0-or-later.
> All modifications in this repository are also released under GPL-3.0-or-later.

## 关于本项目（开源声明）

本项目基于开源项目 **[Cherrytree](https://github.com/giuspen/cherrytree)**（官方主页 [giuspen.net/cherrytree](https://www.giuspen.net/cherrytree/)）修改而来。

- **上游项目**：Cherrytree，Copyright (C) 2009-2025 Giuseppe Penone (giuspen) 及 Evgenii Gurianov (txe) 等上游作者
- **上游许可证**：GNU GPL-3.0-or-later
- **本仓库许可证**：GNU GPL-3.0-or-later（与上游一致，见 [LICENSE](LICENSE) 文件）

依据 GPL-3.0-or-later 许可证，本仓库公开全部修改源代码；原版权声明与许可条款全部保留。
除下述修改部分外，程序功能与上游 cherrytree 1.7.2 一致，上游的功劳和贡献属于原作者。

## AI 辅助声明

本项目的上述修改大部分由 AI 编程助手 **[CodeBuddy](https://www.codebuddy.ai)**（腾讯）辅助完成，
涵盖功能设计、编码、调试与自动化测试；全部改动均由本项目作者审核确认并整合发布。
特此声明，一并致谢。

## 文档

- [工作空间增强版概览](docs/OVERVIEW.md)：核心模型、镜像逻辑、功能地图和设计边界
- [使用简介](docs/USAGE.md)：从第一次启动到日常操作的分步说明
- [BUILDING.md](BUILDING.md) 与 `build.sh`：源码构建说明（Linux/macOS/Windows MSYS2-UCRT64）

Windows 用户可直接从本仓库 [Releases](https://github.com/Hdog19/cherrytree-workspace-enhanced/releases)
下载绿色版压缩包。

## 本增强版做了什么

这个版本保留 CherryTree 1.7.2 的富文本笔记能力，并把笔记树与真实文件夹接成一套工作流：

- **笔记树 ↔ 文件夹镜像**：节点按名称链映射到目录；新建、改名、移动、删除节点会同步目录，
  外部文件夹刷新可反向补建节点。删除文件夹不会反向删除节点，避免误删整棵树
- **每个文档独立工作空间**：`<文档路径>.ctws` 保存挂载文件夹、笔记快捷入口、MirrorMode、
  自定义排序和展开状态，随文档走
- **工作空间浏览器**：详情/图标视图、右键打开/重命名/删除/复制路径、
  PowerShell、文件系统监视；支持 Windows 资源管理器 `CF_HDROP` 文件粘贴
- **文件/文件夹链接**：把工作空间里的文件或文件夹以可点击链接插入笔记
- **资源树细节**：樱桃节点图标去枝叶并按 HiDPI 渲染，淡色悬停阴影，樱桃图标可点击打开目录，
  内联改名可靠落盘，展开箭头弱化
- **启动体验**：默认进入编辑器区域内嵌欢迎页，列出最近文档；移除记录只清理列表，不删文件

更完整的说明和边界见 [概览](docs/OVERVIEW.md) 与 [使用简介](docs/USAGE.md)。

---

# CherryTree

A hierarchical note taking application, featuring rich text and syntax highlighting, storing data in either a single file (xml or sqlite) or multiple files and directories.
The project home page is [giuspen.net/cherrytree](https://www.giuspen.net/cherrytree/).

Written by Giuseppe Penone (aka giuspen) and Evgenii Gurianov (aka txe).

![CherryTree 工作空间增强版主界面](docs/workspace-enhanced-main.png)

上图展示增强版的三栏布局：左侧笔记资源树、中间笔记编辑器、右侧工作空间浏览器。

## Features
- Rich text (foreground color, background color, bold, italic, underline, strikethrough, small, h1, h2, h3, h4, h5, h6, subscript, superscript, monospace)
- Syntax highlighting supporting several programming languages
- Images handling: insertion in the text, edit (resize/rotate), save as png file
- Latex math equations rendering
- Embedded files handling: insertion in the text, save to disk
- Multi-level lists handling (bulleted, numbered, to-do and switch between them, multiline with shift+enter)
- Simple tables handling (cells with plain text), cut/copy/paste row, import/export as csv file
- Codeboxes handling: boxes of plain text (optionally with syntax highlighting) into rich text, import/export as text file
- Execution of the code for code nodes and codeboxes; the terminal and the command per syntax highlighting is configurable in the preferences dialog; an embedded terminal is available on linux and mac os
- Alignment of text, images, tables and codeboxes (left/center/right/fill)
- Hyperlinks associated to text and images (links to webpages, links to nodes/nodes + anchors, links to files, links to folders)
- Spell check (using [gspell](https://gitlab.gnome.org/GNOME/gspell))
- Intra application copy/paste: supported single images, single codeboxes, single tables and a compound selection of rich text, images, codeboxes and tables
- Cross application copy/paste (tested with libreoffice and gmail): supported single images, single codeboxes, single tables and a compound selection of rich text, images, codeboxes and tables
- Copying a list of files from the file manager and pasting in cherrytree will create a list of links to files, images are recognized and inserted in the text
- Print & save as pdf file of a selection / node / node and subnodes / the whole tree
- Export to html of a selection / node / node and subnodes / the whole tree
- Export to plain text of a selection / node / node and subnodes / the whole tree
- Toc generation for a node / node and subnodes / the whole tree, based on headers h1, h2, h3, h4, h5, h6 and text sections between headers collapsible
- Find a node, find in selected node, find in selected node and subnodes, find in all nodes
- Replace in nodes names, replace in selected node, replace in selected node and subnodes, replace in all nodes
- Iteration of the latest find, iteration of the latest replace, iteration of the latest applied text formatting
- Import from html file, import from folder of html files
- Import from plain text file, import from folder of plain text files
- Import from basket, cherrytree, epim html, gnote, keepnote, keynote, knowit, mempad, notecase, rednotebook, tomboy, treepad lite, tuxcards, zim
- Export to cherrytree file of a selection / node / node and subnodes / the whole tree
- Password protection (using https://www.7-zip.org/) available only for storage as single file – NOTE: while a cherrytree password protected document is opened, an unprotected copy is extracted to a temporary -folder of the filesystem; this copy is removed when you close cherrytree
- Tree nodes drag and drop
- Automatic link to web page if writing the URL
- Automatic link to node if writing node name surrounded by [[node name]]

## Prebuilt binaries
本增强版的 Windows 绿色版从本仓库 [Releases](https://github.com/Hdog19/cherrytree-workspace-enhanced/releases) 下载。
上游 CherryTree 的官方预编译包见 [github.com/giuspen/cherrytree/releases](https://github.com/giuspen/cherrytree/releases)
和 [giuspen.net/cherrytree/#downl](https://www.giuspen.net/cherrytree/#downl)。

## How to build from source code
To build from the source code, please read [BUILDING.md](BUILDING.md).

## Localization
The following languages are supported (if you want to help translate to your language, please write me):

– Arabic (ar, Abdulrahman Karajeh)
– Armenian (hy, Seda Stamboltsyan)
– Bulgarian (bg, Iliya Nikolaev)
– Chinese Simplified (zh_CN, Wang Yu)
– Chinese Traditional (zh_TW, Emer Chen)
– Croatian (hr, Filip Bakula)
– Czech (cs, Pavel Fric)
– Dutch (nl)
– English (en, default)
– Finnish (fi)
– French (fr, Francis Gernet)
– German (de, Mr.Update)
– Greek (el, Asterios Siomos)
– Hindi India (hi_IN)
– Hungarian (hu, Stiener Norbert)
– Italian (it, Vincenzo Reale)
– Japanese (ja, Piyo)
– Kazakh (kk_KZ, Viktor Polyanskiy)
– Kazakh (kk_LA, Latin, Viktor Polyanskiy)
– Korean (ko, Sean Lee)
– Lithuanian (lt)
– Persian (fa, Majid Abri)
– Polish (pl, Mariusz Gasperaniec)
– Portuguese (pt, Rui Santos)
– Portuguese Brazil (pt_BR, Raysa Dutra)
– Romanian (ro, Tudor Sprinceana)
– Russian (ru, Viktor Polyanskiy)
– Slovak (sk, Michal Fusatý)
– Slovenian (sl, Erik Lovrič)
– Spanish (es, MP)
– Swedish (sv, Åke Engelbrektson)
– Tamil (ta, TamilNeram)
– Turkish (tr, Ferhat Aydin)
– Ukrainian (uk, Giuseppe Penone)

## Programming with GTKmm3
https://docs.huihoo.com/gtkmm/programming-with-gtkmm-3/3.17.50/en/

## Third party
- Outstanding third party Android project: https://github.com/FFDA/SourCherry
- Enhanced web interface post export to HTML: https://github.com/coregtree/cherrytree-notes-web-interface

## Code Signing Policy
- Free code signing for the Windows binaries provided by [SignPath.io](https://signpath.io/), certificate by [SignPath Foundation](https://signpath.org/)
- This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it
- Approver: [Giuseppe Penone](https://github.com/giuspen)
