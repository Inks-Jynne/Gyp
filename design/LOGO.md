# Gyp 标识规格（双层液态玻璃）

标识由**两片错叠的玻璃卡片**组成：后片偏浅紫、竖立在后；前片偏冰蓝、微微卷起压在前面。
后片的轮廓从前片的重叠处穿出，在交叠区域形成一条弯曲的折射线。两张卡片对应「分类」与「快捷方式」，
冰蓝与浅紫的柔和过渡是 Gyp 的识别色。

## 源文件（`design/layered-glass/`）

| 文件 | 规格 | 用途 |
|---|---|---|
| `Gyp-Layered-Glass.png` | 1024 × 1024，32 位 RGBA，透明背景 | 设计母版，仅作参考与再导出，不直接编入 exe |
| `Gyp-Layered-Glass.ico` | 10 档：16 / 20 / 24 / 32 / 40 / 48 / 64 / 96 / 128 / 256 px；16–128 为 32 位 BMP 帧，256 为 PNG 压缩帧 | 应用图标源文件 |
| `Gyp-Layered-Glass-Preview.png` | 940 × 570 预览图：大图 + 浅色/深色背景上的 16 / 24 / 32 / 48 px 效果 | 设计说明与 README 展示 |

母版由设计方以渲染方式制作，没有矢量路径；请勿用脚本重画或以低分辨率放大来「重建」小尺寸。

## 尺寸与可读性

- **大尺寸**（64 px 及以上）：完整保留两片卡片的渐变、高光、柔和边缘与落影；前片偏冰蓝、后片偏浅紫。
- **小尺寸**（16 / 20 / 24 / 32 / 40 / 48 px）：单独绘制，放大了主体、加深了两片之间的边界与折射线，弱化细碎高光。
  16 px 帧仍能分辨两片错叠的轮廓，不直接使用 1024 px 母版缩小。
- 透明区域为真透明（四角 Alpha = 0），RGB 为直通 Alpha；运行时由 WIC 转成预乘 BGRA，边缘无暗边。
- 图标不依赖浅色或深色主题的变体：半透亮的玻璃材质在两种底色上均直接使用同一份帧。

## 在程序中的位置

| 位置 | 尺寸（DIP，100%） | 实现 |
|---|---|---|
| exe 文件图标、任务栏、Alt+Tab | 32 px（随系统 DPI：125%→40、150%→48、200%→64） | `res/app.ico` → `IDI_APP_ICON`，`LoadImageW` + `GetSystemMetricsForDpi` |
| 系统托盘 | 16 px（随系统 DPI：125%→20、150%→24） | 同一 `IDI_APP_ICON`，由 `LoadImageW` 选档 |
| 主窗口标题栏 | 24 × 24，方框左上角 (12, 10)，标题文字从 x = 44 起 | `ui::BrandMark::Draw`（`src/ui/BrandMark.cpp`），使用 24 px 帧 |
| 关于窗口 | 40 × 40，位于 22 DIP 内边距的头部 | 同上，使用 40 px 帧 |
| 检查更新窗口 | 64 × 64，居中于版本号上方（中心 y = 80 DIP） | 同上，使用 64 px 帧 |

`ui::BrandMark` 的选档规则：读取目标渲染表面的真实像素尺寸，选取**覆盖所需像素的最小图标帧**（例如 100% 时 24 DIP 标题栏用 24 px 帧，200% 时用 48 px 帧）；
超过 256 px 时使用 256 px 帧。位图缓存在各自窗口的 `BrandMark` 实例中，随渲染目标一起释放（`Reset()`）。

## 编入与生成

`tools/make-logo.ps1` 从 `design/layered-glass/Gyp-Layered-Glass.ico` 解析 10 档目录：

- 把 256 px 的 PNG 压缩帧原样写出，把 16–128 px 的 BMP 帧经 `Icon.ToBitmap()` 转为 32 位 ARGB 后另存为 PNG；
- 输出 `res/brand/mark-<px>.png`（10 个文件），由 `res/app.rc` 以 `IDR_BRAND_MARK_<px>` RCDATA 编入 exe；
- 把源 ICO 原样复制到 `res/app.ico` 与 `design/app.ico`（两者与源文件逐字节一致）。

```powershell
powershell -ExecutionPolicy Bypass -File tools/make-logo.ps1
```

输出与 `src/app/Resource.h` 中的帧表、`res/app.rc` 中的资源行一一对应；增删尺寸时三处（ICO、Resource.h、rc）需同步，脚本会校验帧集合必须为上述 10 档。

## 使用禁忌

- 不重绘、不描摹、不修改两片卡片的重叠关系或折射线走向；
- 不替换配色、不加纯色底板或矩形外框，不在图形内放文字；
- 不为浅色/深色主题重新着色；
- 不用 1024 px 母版直接缩到 48 px 以下代替小尺寸专用帧；
- 不改变 exe 图标的 10 档尺寸集合。

## 历史

v1（四格磨砂玻璃）与 v2（蓝色渐变叠片）已被本版取代，旧 SVG 与 PNG 已从仓库移除；历史版本记录见 `CHANGELOG.md`。
