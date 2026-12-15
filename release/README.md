# Gyp 1.0.9 · Windows x64

## 运行

双击 Gyp.exe 即可，无需安装、无需运行库（静态 CRT）。
数据写在 %APPDATA%\Gyp\data.json，卸载时删除 exe 与该文件夹即可。

## 系统要求

- Windows 10 1809 或更高 / Windows 11
- x64

## 1.0.9 主要变化

- 标识换成两片错叠的冰蓝与浅紫液态玻璃卡片（前片微卷，后片轮廓穿过重叠处）；应用图标更新为提供的 10 档 ICO（16–256 px）。
- 标题栏、关于窗口、检查更新窗口统一改用同一套标识帧绘制；小尺寸使用专用小图，高 DPI 自动选更大帧；任务栏与托盘按系统 DPI 取图标尺寸。
- 生成脚本 tools/make-logo.ps1 改为从 design/layered-glass 的源 ICO 提取各档 PNG 帧并嵌入 exe。

完整说明见仓库根目录的 README.md 与 CHANGELOG.md。
