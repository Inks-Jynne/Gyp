# Gyp

Windows 桌面快捷方式收纳启动板：把散落在桌面、开始菜单和文件夹里的快捷方式收进一个自绘的小窗口，按分类摆放，一键启动。

C++20 · Win32 自绘 · Direct2D / DirectWrite · WIC · Shell COM · 无 UI 框架 · 单个 exe、无运行库依赖。

![Gyp 双层液态玻璃标识](design/layered-glass/Gyp-Layered-Glass-Preview.png)

## 特性

**收纳与启动**

- 把 `.lnk` / `.exe` / 文件 / 文件夹 / `.url` 拖进窗口即可添加，拖到左侧分类名上则加入该分类；也可以右键空白处「添加文件 / 添加文件夹」。
- 单击条目启动；可设置启动后自动隐藏窗口。管理员启动、打开所在位置都在右键菜单里。
- 图标从目标文件里取（`.lnk` 会解析到真实目标，不带快捷方式小箭头），48 DIP 显示、两行文件名、超长中间省略。

**分类**

- 左侧分类栏，底部 `＋` 新建，右键重命名 / 删除。
- **拖拽排序**：按住分类上下拖，整行浮起跟随鼠标，相邻行让位；靠近侧栏上下边缘会自动滚动；`Esc` 取消。
- 分类很多时用「移动到…」的独立选择器：限高、可滚动、可输入名称筛选，鼠标和键盘共用一套选中逻辑。

**外观**

- 四款界面风格：**经典 / 冰玻璃 / 冰浅紫 / 冰果冻**，与「跟随系统 / 浅色 / 深色」正交组合。
- 窗口透明度 20–100% 可调（滑条 + 数字输入），即时预览。
- **快捷方式图标大小**：设置 → 外观 可选 小（32 DIP 图标 / 80 DIP 网格）、标准（48 / 96，默认）、大（64 / 112），确定后全局立即生效；切换时按条目 ID 保留选中项与浏览位置，图标按档位与 DPI 选择 32–256 px 缓存桶。
- **侧栏分类切换动效**：选中指示条平滑缓出滑动并随行程缩放/纵向拉伸，到达后回稳；无弹簧过冲或回弹。
- **图标边缘**：透明图标按正确 alpha 解码，不产生白色毛边；系统图标查询失败时从 exe 资源兜底提取。
- 所有弹层（菜单、设置、关于、编辑面板）都是自绘并跟随主题，无系统提示音；「检查更新」窗口按 `Esc` / `Enter` 关闭。

**更新**

- 设置面板左下角「检查更新」：独立圆角窗口显示当前版本，打开即查；已是最新显示「确认」，有新版本显示「更新至最新版」，失败显示「重新检查」，检查中按钮不可点。
- 点「更新至最新版」在后台把该版本 zip 下到「下载」文件夹，窗口随即关闭；主窗口标题栏用一枚图标胶囊显示下载进度，完成后按设置**自动解压、替换并重启**（旧版备份为 `Gyp.exe.bak`，失败回滚）。
- 版本检查读 github.com 的 release 跳转，不依赖 GitHub API 配额。

**操作**

- 键盘：方向键选择、`Enter` 启动、`F2` 编辑、`Delete` 移除、`Ctrl+Tab` 切换分类、`Esc` 隐藏。
- 移除条目后底部出现「已移除 … 撤销」，3 秒内可还原到原分类、原位置。
- 编辑弹窗在切到别的窗口时**保留草稿**，回来继续改；只有「保存」才提交。
- 全局热键默认 `Alt+Q` 呼出 / 隐藏，可在设置里录制。

## 界面风格

| 经典 | 冰玻璃 |
|---|---|
| ![经典](docs/screenshot-gyp.png) | ![冰玻璃](docs/glass-light.png) |

| 冰浅紫 | 冰果冻 |
|---|---|
| ![冰浅紫](docs/compare-lavender.png) | ![冰果冻](docs/jelly-dark.png) |

设置面板（颜色模式 / 界面风格 / 窗口透明度 / 快捷方式图标大小 四行命名控件）：

![设置](docs/qa110-settings-jelly-light.png)

检查更新窗口（版本、状态与按钮一一对应，可拖动、不可拉伸）：

![检查更新](docs/qa110-update-light.png)

### 快捷方式图标大小

同一窗口、同一份数据在三个档位下的网格（720 × 480，经典浅色）。设置 → 外观 → 快捷方式图标大小，三段单选，默认「标准」：

![快捷方式图标大小三档对比](docs/qa110-tiers-compare.png)

| 档位 | 图标边长 | 网格单元 | 第一行可容纳（720 DIP 宽窗口） |
| --- | ---: | ---: | ---: |
| 小 | 32 DIP | 80 × 80 DIP | 6 个 |
| 标准（默认） | 48 DIP | 96 × 96 DIP | 5 个 |
| 大 | 64 DIP | 112 × 112 DIP | 5 个，图标更大且两行名称完整 |

键盘：`Tab` 进入或离开三段控件，`←` / `→` 切换 小 / 标准 / 大，`Space` 确认焦点所在的段；`Esc` 或「取消」不保存候选档位。

### 侧栏指示条与图标显示

分类指示条改为独立缓出滑动：移动时按速度拉长并整体缩放，静止时恢复 3 × 16 DIP，没有弹簧回弹；见 [动效抽帧](docs/qa111-accent-motion.png)。图标解码按 straight alpha 转预乘，透明边缘保留原本色相，不出现白晕；[44 个真实图标在深色背景上的检查图](docs/qa111-icons-dark.png)。

冰玻璃浅色主题的悬停高亮改为淡冷蓝灰：[静止状态](docs/qa111-clash-rest.png) / [悬停状态](docs/qa111-clash-hover.png)。

## 标识

标识是两片错叠的**冰蓝与浅紫玻璃卡片**，呼应分类与快捷方式：前片微微卷起，后片的轮廓穿过重叠处，形成一条弯曲的折射线。小尺寸版放大了主体，也加深了两片之间的边界。

- 应用图标 `res/app.ico` 取自提供的 `Gyp-Layered-Glass.ico`，含 16 / 20 / 24 / 32 / 40 / 48 / 64 / 96 / 128 / 256 px 共 10 帧；exe、任务栏、Alt+Tab 与托盘共用这一份资源（托盘与任务栏按系统 DPI 取对应档位）。
- 标题栏（24 DIP）、关于窗口（40 DIP）与检查更新窗口（64 DIP）由 `ui::BrandMark` 用同一 ICO 的各档帧绘制，并从内嵌的 `res/brand/mark-<px>.png` 按实际像素挑选覆盖所需大小的最小帧，所以小尺寸是设计方单独绘制的小图，而不是大图缩小。
- 源文件在 `design/layered-glass/`：1024 px 透明 PNG、10 档 ICO、预览图。改动图标后运行 `powershell -ExecutionPolicy Bypass -File tools/make-logo.ps1` 会更新 `res/app.ico`、`design/app.ico` 与 `res/brand/` 的各档帧。

## 快速开始

1. 从 [Releases](../../releases) 下载 `Gyp-1.0.11-win64.zip`，解压到任意文件夹。
2. 双击 `Gyp.exe`。首次启动会自动创建「常用」分类，数据写在 `%APPDATA%\Gyp\data.json`。
3. 把快捷方式拖进窗口，或右键空白处添加。

不需要安装，不写注册表（除可选的「开机自启」会写一条 `Run` 项），卸载 = 删除 exe 和 `%APPDATA%\Gyp`。

## 构建

前置：**Visual Studio 2022**（“使用 C++ 的桌面开发”工作负载）+ **Windows SDK 10**。

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
# 产物：build\Release\Gyp.exe
```

核心层单元测试（Model / Store，不依赖 UI）：

```powershell
cmake --build build --config Release --target GypTests
ctest --test-dir build -C Release --output-on-failure
# 204 checks, 0 failures
```

## 数据与备份

- 主数据：`%APPDATA%\Gyp\data.json`（UTF-8，带版本号）。
- 每次写入都是**原子替换**：先写 `data.json.tmp`，再 `ReplaceFile`，同时保留 `data.json.bak`；启动时若主文件损坏会回退到备份。
- `.lnk` 会被复制成 `links/<id>.lnk` 一并保存；图标缓存在 `icons/`。
- 快捷键、分类、条目、主题、透明度、窗口位置都存在同一个 JSON 里，可直接编辑。

## 快捷键

| 位置 | 按键 | 作用 |
|---|---|---|
| 主窗口 | `↑ ↓ ← →` | 在网格中移动选择 |
| 主窗口 | `Enter` | 启动选中条目 |
| 主窗口 | `F2` | 编辑选中条目 |
| 主窗口 | `Delete` | 从 Gyp 移除选中条目（可撤销） |
| 主窗口 | `Ctrl+Z` | 撤销上一次移除 |
| 主窗口 | `Ctrl+Tab` / `Ctrl+Shift+Tab` | 切换分类 |
| 主窗口 | `Esc` | 隐藏到托盘 |
| 全局 | `Alt+Q`（可改） | 呼出 / 隐藏窗口 |
| 弹窗 | `Tab` / `Shift+Tab` | 在字段与按钮间移动 |
| 弹窗 | `Space` | 触发当前焦点项 |
| 弹窗 | `Enter` / `Esc` | 确定 / 取消 |

## 工程结构

单向依赖：`app → ui → core → platform`（下层不认识上层）。

```
src/
├─ app/        main.cpp（单实例、消息循环、--silent）、DebugLog
├─ ui/         MainWindow  Sidebar  Grid  ContextMenu  CategoryPicker
│              EditPanels  SettingsPanel  AboutBox  Theme  TextFormats  TrayIcon  BrandMark
├─ core/       Model（分类与条目）Store（JSON 原子写 + 防抖 + 备份恢复）
│              AppPaths  Types  Utf
└─ platform/   ShellLink  Launcher  IconLoader  DropTarget  Hotkey  AutoStart
res/           app.rc  app.manifest（PerMonitorV2 + asInvoker + comctl32 v6）  app.ico  brand/mark-*.png（品牌标识帧）
design/        layered-glass/：双层液态玻璃标识源文件（1024 PNG、10 档 ICO、预览）
tools/         make-logo.ps1（生成标识帧与 app.ico）  seed-demo.ps1  capture.ps1  qa109.ps1  qa110.ps1  qa111.ps1（开发脚本，不参与编译）
tests/         test_core.cpp
docs/          截图与验收记录
```

## 实现要点

- **收纳**：`.lnk` 不是只记目标路径，而是把快捷方式文件本身复制成 `links/{id}.lnk`，之后用 `IShellLinkW + IPersistFile` 读目标（不调 `Resolve`，避免弹“查找目标”）。非 `.lnk` 记为 `path`。
- **启动**：统一 `ShellExecuteExW`；管理员用 `runas`，用户取消 UAC（`ERROR_CANCELLED`）静默退出。清单声明 `asInvoker`，保证能接收资源管理器拖放。
- **图标**：两个后台线程 + 内存/磁盘双层缓存；`.lnk` 先 `GetIconLocation`，再 `IShellItemImageFactory`，全失败才回退快捷方式本身。系统位图按 straight alpha 解码为预乘 PBGRA；系统查询失败时用 `PrivateExtractIconsW` 直接从 exe/icon 资源兜底；缓存文件以 `.v2.png` 结尾，避免复用旧版错误透明度的缓存。
- **图标大小**：三档（32/80、48/96、64/112 DIP）由 `core/Types.h` 一张表驱动 Grid、图标绘制与缓存桶；桶按「档位 DIP × DPI」向上取整（32 / 40 / 48 / 64 / 96 / 128 / 256 px），可见项优先入队，切换档位后按新桶重新请求。
- **窗口**：保留 `WS_THICKFRAME|WS_CAPTION`，在 `WM_NCCALCSIZE` 里把客户区扩到整窗（保留系统阴影 / 贴靠 / Win11 圆角），`WM_NCHITTEST` 自定标题与八向缩放。
- **渲染**：`ID2D1HwndRenderTarget` 只在 `WM_PAINT` 绘制；动效期间 16 ms 定时器驱动，结束即停，空闲 CPU 约 0%。`D2DERR_RECREATE_TARGET` 时整组设备资源重建。
- **拖放**：`IDropTarget` + `CF_HDROP`，`DragOver` 返回 `DROPEFFECT_LINK`；内部排序不用 OLE，鼠标捕获 + 让位动画。拖拽若异常中断（源窗口关掉、落点被别的窗口抢走），看门狗会在 700 ms 后自动清掉落点提示。

## 更新记录

见 [CHANGELOG.md](CHANGELOG.md)。

## 许可

[MIT](LICENSE)。第三方仅 `nlohmann/json` 单头文件（MIT），见 `third_party/nlohmann/json.hpp`。