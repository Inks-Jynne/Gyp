# Gyp · 项目描述 / Project Description

## 一句话（GitHub Description 字段）

**中文（≤120 字符）**
Windows 桌面快捷方式收纳启动板：玻璃质感自绘界面，分类拖拽排序，四套主题，单文件 exe 免安装。

**English (≤160 chars)**
A Windows shortcut launcher with a hand-drawn glass UI, drag-to-reorder categories, four themes. Single portable exe, no runtime.

---

## 仓库 Topics

```
windows  direct2d  directwrite  cpp20  win32  desktop-app  launcher
shortcut-manager  no-electron  portable  liquid-glass  custom-ui
```

---

## 完整介绍（About / README 开头）

### 中文

Gyp 是一个 Windows 桌面快捷方式收纳启动板。它把散落在桌面、开始菜单和各种文件夹里的快捷方式收进一个小窗口，按分类摆放，单击即启动。

界面完全由 Direct2D / DirectWrite 自绘，没有使用任何 UI 框架，也没有 Electron 或 WebView 这类运行时：整个程序是**一个 exe**，静态链接 C 运行库，复制到任意目录双击即可运行，不写注册表、不装服务。

主要能力：

- **收纳**：拖入 `.lnk` / `.exe` / 文件 / 文件夹 / `.url` 即可添加，也可以拖到某个分类名上归入该分类。
- **分类**：新建、重命名、删除；按住分类上下拖动可以排序，整行浮起跟随鼠标，相邻行让位，靠近边缘自动滚动。
- **移动到**：分类很多时用独立选择器，可滚动、可按名称筛选，鼠标与键盘共用一套选中逻辑。
- **外观**：四款界面风格——经典、冰玻璃、冰浅紫、冰果冻，可与浅色 / 深色 / 跟随系统自由组合；窗口透明度 20–100% 实时预览。
- **安全网**：移除条目后 3 秒内可撤销并还原到原位置；编辑弹窗切到别的窗口时保留草稿，只有「保存」才提交。
- **键盘**：方向键、`Enter`、`F2`、`Delete`、`Ctrl+Tab` 全程可用，弹窗内 `Tab` 按屏幕顺序移动焦点。

数据保存在 `%APPDATA%\Gyp\data.json`，写入是原子替换并带备份，主文件损坏会自动回退。

技术栈：C++20 / Win32 / Direct2D / DirectWrite / WIC / Shell COM，MIT 许可。

### English

Gyp is a shortcut launcher for the Windows desktop. It gathers the shortcuts scattered across your desktop, Start menu and folders into one small window, organised by category, and launches them with a single click.

The interface is drawn entirely with Direct2D / DirectWrite — no UI framework, no Electron, no WebView runtime. The whole program is **a single exe** with a statically linked C runtime: copy it anywhere, double-click, run. No registry writes, no installer, no services.

Highlights:

- **Collect**: drag in `.lnk`, `.exe`, files, folders or `.url` items; drop onto a category name to file it there.
- **Categories**: create, rename, delete; drag a category up or down to reorder — the row lifts, neighbours make room, and the list auto-scrolls near the edges.
- **Move to…**: with dozens of categories, a dedicated picker that scrolls, filters by name, and shares one selection model between mouse and keyboard.
- **Looks**: four interface styles — Classic, Ice Glass, Ice Lilac and Ice Jelly — combined freely with light / dark / follow-system; window opacity 20–100% with live preview.
- **Safety nets**: removed items can be undone for three seconds and return to their original category and position; an edit dialog keeps your draft when you switch windows, and only Save commits.
- **Keyboard**: arrows, `Enter`, `F2`, `Delete`, `Ctrl+Tab` all work; `Tab` moves focus top-to-bottom inside dialogs.

Data lives in `%APPDATA%\Gyp\data.json`, written atomically with a backup, and automatically recovered if the main file is damaged.

Built with C++20 / Win32 / Direct2D / DirectWrite / WIC / Shell COM. MIT licensed.

---

## Release 一句话（可选，中英各一行）

- 中文：Gyp 1.0.0 —— 玻璃质感的快捷方式启动板：拖拽排序、四套主题、单文件免安装。
- English: Gyp 1.0.0 — a glass-flavoured shortcut launcher: drag-to-reorder, four themes, one portable exe.
