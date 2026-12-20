# 验收自测结果

环境：Windows 11 26200（虚拟机，Direct2D 走 WARP）、96 DPI、单显示器、Release 构建、SSD。
数据：`tools/seed-demo.ps1` 生成的 4 个分类 / 15 个条目（含 1 个故意失效的条目）。

图例：✅ 实测通过 ｜ ⚠️ 已实现、需真人或真设备复核

| 编号 | 对应需求 | 结果 | 证据 / 说明 |
|---|---|---|---|
| A-01 | F-01 | ⚠️ | 内置 .lnk 收纳链路已验证：`links/i*.lnk` 副本存在、目标解析成功、图标缓存 `icons/i*@48.png` 生成，图标不带快捷方式小箭头（见 `docs/screenshot-gyp.png`）。真实 Explorer 拖放过程本身未自动化。 |
| A-02 | F-01 | ⚠️ | exe / 文件夹以 path 记录并可启动（记事本启动实测）；.url、docx 未单独走查。 |
| A-03 | 7.1 | ⚠️ | 本机无商店应用快捷方式，未验证；实现上 .lnk 原样保留副本，无文件路径的商店应用也能执行该副本。 |
| A-04 | 7.1 | ⚠️ | 启动目标是 `links/{id}.lnk` 副本，删除桌面原件不影响使用；未做删除原件的实测。 |
| A-05 | F-03 | ✅ | 单击“记事本”单元格 → notepad.exe 进程出现，主窗口随即隐藏（visible=False）；拉伸窗口时列数随宽度重算并左右居中（522×483 → 3 列居中 + 常驻滚动条，`docs/grid-narrow.png`；900×560 → 7 列，`docs/grid-wide.png`）。 |
| A-06 | F-04 | ✅ | 右键菜单改为自制弹层（`docs/menu-item.png`）：打开 / 以管理员身份运行 / 打开所在位置 / 编辑… / 移动到▸ / 删除，右侧列快捷键；“移动到”原地展开分类（`docs/menu-expanded.png`）。管理员运行与打开位置未逐项点击（上一轮已验证过同一条命令路径）。 |
| A-07 | F-05、F-06 | ✅ | F2 打开“编辑快捷方式”窗口（`docs/dlg-item.png`：大图标预览、名称、更改图标/还原图标、目标、工作目录、参数、管理员复选框、确定/取消）；Delete 移除条目：data.json 条目数 15→14，同时删除对应 links/i*.lnk（8→7），磁盘上的目标文件未动。空名称不确认、Esc 取消由窗口过程实现。 |
| A-08 | F-07 | ✅ | 网格内拖动：Chrome 由第 1 位拖到第 4 位，data.json 顺序变为 Edge, Excel, PowerPoint, Chrome…；侧栏拖动：常用由第 1 位拖到第 3 位，顺序变为 开发, 设计, 常用, 办公。 |
| A-09 | F-08 | ⚠️ | 失效条目以 40% 不透明度显示、图标为占位块（`docs/screenshot-gyp.png` 右下“已失效的应用”）；单击后的“目标不存在 / 移除 / 取消”对话框未点击验证。 |
| A-10 | F-09 | ⚠️ | 实现为同分类内目标路径大小写不敏感比对，命中则跳过并让已有条目闪烁；需要拖入重复文件才能实测。 |
| A-11 | F-10~F-15 | ✅ | 侧栏底部“+”先弹出“编辑标签”窗口（`docs/dlg-label.png`），确定后才创建分类（便携模式下写出“常用, 新建分类”，取消则什么都不创建）；分类拖动排序见 A-08；单击切换分类正常；最后一个分类不可删除（Model::DeleteCategory 返回 false，菜单项置灰）。删除非空分类的计数确认框未点击。 |
| A-12 | F-20、F-22 | ⚠️ | 关闭按钮 / 最小化 / Esc 都隐藏到托盘（调试日志记录 WM_CLOSE → WM_SHOWWINDOW 0）；托盘图标与菜单已实现，托盘左键 / 右键的实际点击未自动化。 |
| A-13 | F-21 | ✅ | 注入真实按键 Alt+Q：窗口在隐藏 / 显示之间切换。热键被占用时的气泡提示路径已实现（未制造冲突）。 |
| A-14 | F-22 | ✅ | 窗口位置 / 尺寸在 WM_SIZE（非最大化、非最小化时）与 WM_EXITSIZEMOVE 写入 settings.window（物理像素），退出时同步保存；重启后按该矩形恢复（实测 880×600 @ 120,120 → 重启仍为 880×600 @ 120,120）。InitialWindowRect 在矩形不落在任何显示器时居中到主显示器工作区。 |
| A-15 | F-23 | ✅ | 运行中再次启动 exe：进程数保持 1，已有窗口被唤起（visible=True）。 |
| A-16 | F-24 | ✅ | 系统切到深色后重启，窗口整体为深色配色（`docs/screenshot-dark.png`）；运行中切换依赖 WM_SETTINGCHANGE(ImmersiveColorSet)，本机未在运行中触发验证。 |
| A-17 | F-25 | ⚠️ | HKCU\\...\\Run 写入 `"<exe>" --silent`，--silent 启动只进托盘；未重启电脑验证。 |
| A-26 | 窗口透明度 | ✅ | 设置里滑动条（20–100%）与数字输入框双向同步、拖动/输入即时预览，`settings.opacity` 落盘（实测 70 写入），取消恢复原值；重启后窗口带 `WS_EX_LAYERED` 生效。 |
| A-27 | 托盘开关 | ✅ | 主窗口隐藏到托盘时，右键菜单的「开机自启」「启动后自动隐藏」两项仍可切换：实测写入 HKCU\\...\\Run 与 `settings.hideAfterLaunch`，窗口保持隐藏。 |
| A-25 | 界面风格 | ✅ | 设置里新增「界面风格：经典 / 冰玻璃」，写入 `settings.style`；冰玻璃浅色/深色两套（`docs/glass-light.png`、`docs/glass-dark.png`），分类栏为半透明薄片、菜单用高不透明度面板。系统关闭动画时直接跳到终态（`SPI_GETCLIENTAREAANIMATION`）。 |
| A-24 | F-22、7.4 | ✅ | 标题栏两按钮：设置（`docs/settings.png`）、关闭（隐藏到托盘）；设置窗口分“外观 / 启动 / 全局热键”三组：主题切换立即生效并落盘 `settings.themeMode`，热键可录制（实测 Ctrl+F8 写入 `settings.hotkey`）并可启用/停用。托盘左键单击唤出窗口，右键菜单只有“开机自启 / 启动后自动隐藏 / 退出”三项（`docs/menu-tray.png`，勾选标记可见）；两项开关实测生效：勾选开机自启写入 HKCU\...\Run（`"<exe>" --silent`），勾选自动隐藏写入 `settings.hideAfterLaunch`。|
| A-18 | 7.4 | ⚠️ | WM_DPICHANGED 重建字体、重算图标尺寸并重新布局；本机单屏 96 DPI，未做 100% / 150% 双屏实测。 |
| A-19 | N-01~N-06 | ✅ | 见下表与 README 的非功能指标表。 |
| A-20 | N-08 | ✅ | 单元测试覆盖：原子保存、.bak 生成、主文件损坏时从备份恢复、两者皆坏时改名 .corrupt-<时间戳> 并以空数据启动；防抖 500 ms（强杀最多丢 1 秒）。52 checks / 0 failures。 |
| A-21 | 6.1 | ✅ | exe 旁创建 data 目录后启动，data.json、links/、icons/ 全部写入该目录，%APPDATA%\\Gyp 未被创建。 |

## 性能指标实测

| 编号 | 指标 | 目标 | 实测值 | 方法 |
|---|---|---|---|---|
| N-01 | 单 exe 无依赖 | 是 | ✅ 646,656 B 单文件 | Get-Item；只链接系统 DLL |
| N-02 | exe ≤ 3 MB | 3 MB | ✅ 0.62 MB | 同上 |
| N-03 | 冷启动 ≤ 300 ms | 300 ms | ✅ 123 / 90 / 74 ms（均值 96 ms） | 3 次连续启动，轮询窗口可见 |
| N-05 | 托盘隐藏专用工作集 ≤ 40 MB | 40 MB | ✅ 11.9 MB | Process(Gyp) / Working Set - Private |
| N-06 | 空闲 CPU 0% | 0% | ✅ 0%（5 s 采样，窗口可见且无输入） | TotalProcessorTime 差值 |
| N-08 | 强杀最多丢 1 秒 | 1 s | ✅ 500 ms 防抖 + 原子替换 | 单元测试 + 代码审查 |

N-04（热键呼出延迟）与 N-07（单帧绘制耗时）未插桩计时；当前实现无窗口动画、无持续渲染循环，滚动与拖动期间无可感知卡顿。

## 单元测试输出

```
Gyp core tests
Model: defaults and categories
Model: item insert / move / duplicate
Store: serialize / load round trip
Store: debounced save and flush
Model: ids are unique and not reused

52 checks, 0 failure(s)
```

## Logo 与界面标识验收（1.0.9 · 双层液态玻璃）

规格见 [design/LOGO.md](../design/LOGO.md)。设计源文件在 `design/layered-glass/`：`Gyp-Layered-Glass.png`（1024 px 透明母版）、`Gyp-Layered-Glass.ico`（10 档）、`Gyp-Layered-Glass-Preview.png`。旧 v2「叠片」素材与 `design/png/` 已移除。

| 检查项 | 结果 | 证据 |
|---|---|---|
| 提供的 ICO 含 16 / 20 / 24 / 32 / 40 / 48 / 64 / 96 / 128 / 256 px 共 10 帧 | ✅ | 解析 ICO 目录：16–128 为 32 位 BMP 帧、256 为 PNG 压缩帧 |
| 应用图标替换为提供的素材（未重绘） | ✅ | `res/app.ico`、`design/app.ico`、`design/layered-glass/Gyp-Layered-Glass.ico` SHA-256 相同：`79020A24…CC0C` |
| exe 内嵌 10 帧 ICON，shell 能取到新图标 | ✅ | `Gyp.exe` 资源表 `RT_ICON` 10 条（1128…32404 字节）；`ExtractAssociatedIcon` 得到新的玻璃卡片 32 px 位图 |
| 标题栏标识 | ✅ | 24 DIP 方框、x = 12 DIP、与标题文字间隔 8 DIP；四款主题 × 浅/深共 8 张 `docs/qa109-title-*.png`；经典浅色 259、经典深色 262 个彩色像素落在标识区域 |
| 关于窗口标识 | ✅ | 40 DIP，`docs/qa109-about-light.png`、`docs/qa109-about-dark.png`；浅色头部 44×44 区域 526 个彩色像素 |
| 检查更新窗口标识 | ✅ | 64 DIP 居中于版本号上方，`docs/qa109-update-light.png`、`docs/qa109-update-dark.png`；浅色版本 1340 个彩色像素 |
| 小尺寸使用专用帧而非母版缩小 | ✅ | `ui::BrandMark` 按目标实际像素选取覆盖所需的最小帧：100% 标题栏用 24 px 帧、200% 用 48 px 帧；10 个 RCDATA 帧全部编入 exe（856…32404 字节） |
| 透明背景与边缘 Alpha | ✅ | PNG 角落像素 A = 0，半透明边缘 RGB 为直通 Alpha（如 48 px 帧 A=49 处 RGB≈249,255,255），运行时由 WIC 转为预乘 BGRA |
| 隐藏到托盘、设备丢失后仍可重绘 | ✅ | `BrandMark::Reset()` 接入 `DiscardDeviceResources()`、关于/更新窗口的 `target.Reset()`；回归中多次打开关于与更新窗口、关闭后主窗口正常 |
| `tools/qa109.ps1` 全量通过 | ✅ | 8 个主题标题栏、关于与更新窗口浅色/深色共 12 张截图；16 项 `PASS`，0 失败 |
| 全界面使用霞鹜 975 圆体 SC，缺字体时逐级回退 | ✅ | 启动日志 `ui font family = LXGW 975 Yuan SC`；浅色/深色截图字形一致 |
| 编辑标签 / 编辑快捷方式：独立弹出窗口，控件字体为 975 圆体 | ✅ | docs/dlg-label.png、docs/dlg-item.png（`docs/screenshot-rename.png` 为已删除的内联输入框旧图） |

> 本次回归在 100% 显示缩放下用窗口消息驱动完成；125% / 150% / 200% 的图标选档由 `GetSystemMetricsForDpi` 与 `BrandMark` 的像素换算保证，未做真机多 DPI 截图。

## 快捷方式图标大小验收（1.0.10）

三档由 `core/Types.h` 的 `ShortcutIconMetricsFor()` 统一定义；设置 → 外观 使用 `Gyp.SettingsPanel` 的三段单选（`小 / 标准 / 大`），值以 `small / standard / large` 存入 `settings.shortcutIconSize`。验收脚本 [tools/qa110.ps1](../tools/qa110.ps1) 全部在隔离 `GYP_DATA_DIR` 下驱动 `build/Release/Gyp.exe`。

| 检查项 | 结果 | 证据与数值 |
|---|---|---|
| 旧配置缺少字段默认「标准」 | ✅ | 无 `shortcutIconSize` 的夹具打开设置测得选中段为索引 1（标准）；`GypTests` 同步覆盖 |
| 三档分别保存并重启 | ✅ | 小 → `"small"`、标准 → `"standard"`、大 → `"large"`；每次重启后设置选中态与网格几何均保持（`qa110-grid-after-ok-small.png`、`qa110-grid-after-restart-standard.png`、`qa110-grid-after-restart-large.png`） |
| 非法类型 / 未知值回退 | ✅ | 核心测试覆盖 `2`、`"huge"`、`"Standard"`、`" small"`、`true`、`null`、`{}`、`[]`、`1.5`；界面测试用数字 `2` 与 `"huge"` 显示为「标准」，下次保存归一化为 `"standard"`，其余设置（opacity）与分类保留 |
| 取消 / Esc / 未确认关闭不提交 | ✅ | 选「大」后点取消：`data.json` 逐字节不变、仍为 `small`、重开设置仍选「小」；选「标准」后按 Esc 同样保持 `small` |
| 面板选中态即时更新，确定后才应用主窗口 | ✅ | `Get-SelectedTier` 按三枚药丸内部的色度判定；ok 后立即截图测得小档 6 列 |
| 键盘：三段为一个 Tab 停靠点 | ✅ | 15 次 Tab 从无色焦点进入已选中的「标准」；`→` 选中「大」，`←` 两次选中「小」，`Space` 确认；再按 Tab 离开段落、`Space` 激活下一控件「检查更新」（更新窗口打开）。`docs/qa110-settings-focus-standard.png`、`docs/qa110-settings-keyboard-large.png` |
| 新行对齐与面板布局 | ✅ | 标签「快捷方式图标大小」与控件共用 x=132 DIP 对齐线，三段各 60 DIP；面板 478×478 DIP，启动/热键分组和底部按钮同步下移；浅色、经典深色、冰浅紫深色、冰果冻浅色截图均无重叠（`qa110-settings-*.png`） |
| 100%（720×480）三档网格几何 | ✅ | 扫描首行图标中心线：小 6 列、中心距 84 px（80+4）、图标盒 ≤32 px；标准 5 列、中心距 100 px（96+4）、≤48 px；大 5 列、中心距 116 px（112+4）、≤64 px。`docs/qa110-tiers-compare.png` |
| 最小窗口 480×320 三档 | ✅ | 首行列数：小 4（pitch 84）、标准 3（pitch 100）、大 2（pitch 116）；长中文 / 中英混排名称按原字号两行省略。`docs/qa110-min-{small,standard,large}.png` |
| 点击启动、右键菜单、方向键、拖拽、切换分类 | ✅ | 三档分别用 `.cmd` 夹具写回启动序号：点击首项启动 1；右方向 + 下方向选中下一行（小档第 7 项、标准/大档第 6 项），Enter 启动正确项；右键打开项菜单、Esc 关闭；首项拖到第三格后顺序变为 i2,i3,i1；切到「设计素材」点击首项启动 901。三档共 21 项断言全部通过 |
| 保留选中项与浏览位置 | ✅ | 标准档滚轮 240 px 后可见首项为第 11 项，选中第 15 项；确定切到大档后首项仍为第 11 项（保持 -40 px 偏移）、Enter 仍启动第 15 项；再切到小档，选中项仍为第 11 项，滚动夹紧到合法底部（y=100 命中第 7 项而非第 13 项）。`docs/qa110-anchor-{standard,large,small}.png` |
| 300 条目的快速 小 → 大 → 标准 | ✅ | 每次确定到面板关闭且主窗口响应 `WM_NULL` 用时 320 / 254 / 290 ms（含脚本消息间隔）；最终 `data.json` 为 `standard`、重开设置选中标准、首行测量为标准档 5 列、重启后仍为标准 |
| 图标缓存与 DPI 桶 | ✅ | `GypTests` 断言：小 100%→32、125%→40、150%→48、200%→64；标准 48/64/96/96；大 64/96/96/128（命中需求示例 150% 大档 96、200% 大档 128）；缓存键仍为 `itemId@px`，可见项请求 `priority=true` 入队最前 |
| 核心测试 | ✅ | `GypTests` 202 项检查、0 失败（新增档位表、桶、JSON 往返、缺省、9 种非法值共 84 项相关断言） |

> 说明：本机桌面为 **1920×1080 @ 96 DPI**，因此所有三档截图与几何测量均在 100% 下完成。125% / 150% / 200% 的缓存桶取值由核心测试直接断言；设置面板 478 DIP 高在 200% 下为 956 px，仍小于 1032 px 工作区高度，且新增了工作区夹紧，但真机高 DPI 逐档截图未在本环境执行。

## 1.0.11 回归测试与修复验收

本轮以发布构建 `build/Release/Gyp.exe` 做全量回归：核心单测 204 项；界面/交互脚本 `qa108`、`qa109`、`qa110`、`qa111` 共 **186 项断言，0 失败**。所有 QA 脚本只使用隔离的 `GYP_DATA_DIR`，不读不写用户的 `%APPDATA%\Gyp`。

### 发现并修复的问题

| 问题 | 根因 | 修复 | 证据 |
|---|---|---|---|
| Antigravity 等个别应用没有图标 | 冷启动时系统图标查询偶发返回空；Gyp 把失败永久记入该会话且没有磁盘缓存 | 增加 `PrivateExtractIconsW` + `CreateBitmapFromHICON` 资源兜底；缓存代际升级为 `*.v2.png` | `qa111 -Scenario icons`：6 个真实目标全部生成 48×48 缓存；44 个真实图标均存在；`docs/qa111-icons-dark.png` |
| 部分图标有白色毛边/白晕 | `IShellItemImageFactory` 返回 straight-alpha BGRA，被按 premultiplied 解释，低 alpha 边缘被截成纯白 | `PixelsFromHBITMAP` 改用 `WICBitmapUseAlpha`，随后正常转预乘 PBGRA | 修复前 Clash 边缘 `(12,2)=(255,255,255,a27)`；修复后 `(254,236,245,a27)`，保留粉色相；`qa111` 断言通过 |
| 冰玻璃浅色主题悬停时圆图标像带白框 | 浅色玻璃的悬停底为高不透明度白色 | 改为淡冷蓝灰（`#7C9BC4` 20% / `#6B8DBB` 30%） | `docs/qa111-clash-rest.png`、`docs/qa111-clash-hover.png`；`qa110 -Scenario settings` 截图回归通过 |
| 检查更新窗口按 Esc / Enter 无法关闭 | `IsDialogMessageW` 把 Esc/Enter 转成 `WM_COMMAND IDCANCEL/IDOK`，面板过程未处理 `WM_COMMAND` | 增加 `WM_COMMAND` 分支，两条消息路径都关闭面板 | `qa109` 新增 `Esc closes the update panel`（浅/深色各 1 项）；`qa111 -Scenario panelkeys` Esc/Enter 各关闭一次，8 项断言通过 |
| `qa109.ps1` 对话框场景点击不到「检查更新」 | 1.0.10 设置面板新增图标大小行后按钮下移到 y=426 DIP，脚本仍点旧的 394 DIP | 更新脚本坐标并补充关闭断言 | `qa109 -Scenario all` 18 项通过，0 失败 |

### 新功能验收

#### 侧栏指示条动效（`qa111 -Scenario motion`，10 项通过）

- 使用经典浅色 720×480 隔离夹具与 9 个分类，连续抓取 36 帧（约 16 ms/帧）。
- 长距离切换（第 1 行 → 第 9 行）：指示条峰值约 **5 × 33 px**（含纵向拉伸与整体缩放；静止 3 × 16 DIP = 3 × 16 px），最后回落到 **3 × 16 px**。
- **无弹簧过冲**：指示条中心最大值 353.5 px，目标行中心 354 px；单调靠近目标，无回弹/振铃；800 ms 内到达并回稳。
- 快速连续切换 7 次后：窗口可响应；指示条停在最后选中的第 3 行（中心 137.5 px，期望 138 px），`data.json` 的 `lastCategoryId` 为 `c3`。
- 抽帧：[qa111-accent-motion.png](qa111-accent-motion.png)；回稳截图：[qa111-accent-rapid-final.png](qa111-accent-rapid-final.png)。

#### 检查更新键盘关闭（`qa111 -Scenario panelkeys`，8 项通过）

- 打开设置 → 点击「检查更新」→ 更新窗口出现 → 发 `Esc` → `Gyp.UpdatePanel` 销毁；主窗口 `WM_NULL` 响应。
- 重复上述流程改用 `Enter`（VK_RETURN）→ 同样关闭并保持主窗口响应。

#### 真实图标健康检查（`qa111 -Scenario icons`，16 项通过）

- 夹具包含本机 6 个真实目标：Antigravity、Clash Verge、Typora、DeepSeek Harness、Visual Studio Code、DeskBox（自定义 `.ico`）。
- 全部生成 `iXXX@48.v2.png`，均为 48×48；旧式未带版本的缓存文件数量为 0。
- Clash Verge 边缘 `(12,2)=(254,236,245,a27)`、`(13,2)=(251,175,211,a147)`：低 alpha 保留色相且 alpha 由外到内平滑递增，无纯白毛边。

### 全量回归结果

| 脚本 / 场景 | 断言通过 | 失败 | 覆盖 |
|---|---:|---:|---|
| `GypTests` | 204 | 0 | 模型、持久化、备份恢复、防抖、ID、路径、容错、保存失败、图标大小档位、缓存 v2 路径 |
| `qa108.ps1 -Scenario all` | 29 | 0 | 保存失败重试、网格拖拽校验、编辑面板 Enter/校验、滚动记忆、只读未来版本、视觉主题 |
| `qa109.ps1 -Scenario all` | 18 | 0 | 8 主题标题标识、浅/深色关于窗口、检查更新窗口、Esc 关闭 |
| `qa110.ps1 -Scenario tiers` | 9 | 0 | 三档图标网格几何扫描 |
| `qa110.ps1 -Scenario settings` | 37 | 0 | 默认/键盘/鼠标/OK/Cancel/Esc/重启/非法值回退、Esc 关闭更新窗口 |
| `qa110.ps1 -Scenario functional` | 21 | 0 | 三档点击启动、右键、方向键、拖拽换位、切分类 |
| `qa110.ps1 -Scenario anchor` | 9 | 0 | 档位切换保留选中项/首项锚点、滚动夹紧 |
| `qa110.ps1 -Scenario minimal` | 6 | 0 | 480×320 最小窗口三档列数/间距 |
| `qa110.ps1 -Scenario stress` | 20 | 0 | 300 条目快速 小→大→标准；确定到响应 264/238/232 ms；最终配置与重启 |
| `qa110.ps1 -Scenario themes` | 3 | 0 | 经典深色、冰浅紫深色、冰果冻浅色设置面板选中态 |
| `qa111.ps1 -Scenario motion` | 10 | 0 | 指示条滑动/缩放/无过冲/回稳/快速切换 |
| `qa111.ps1 -Scenario panelkeys` | 8 | 0 | 更新面板 Esc / Enter 关闭与响应 |
| `qa111.ps1 -Scenario icons` | 16 | 0 | 真实目标图标解码、尺寸、无旧缓存、低 alpha 边缘色相 |

> 测试机桌面为 1920×1080 @ 96 DPI；125% / 150% / 200% 的缓存桶取值与设置面板工作区夹紧仍由核心断言/统一缩放覆盖，未做真机高 DPI 截图。
