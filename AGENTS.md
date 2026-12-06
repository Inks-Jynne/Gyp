# Gyp — 工作约定

## 版本与测试

- `dist\Gyp.exe` **就是最新版本**，目录里只保留这一个可执行文件。
- 任何时候测试、截图、验收，都用 `dist\Gyp.exe`（或 `build\Release\Gyp.exe`，两者同一份构建）；
  **不要**再复制出 `Gyp-1.0.x.exe` 这类带版本号的副本，也不要为测试保留旧版本的可执行文件。
- 升级版本号时同步三处：`CMakeLists.txt` 的 `project(Gyp VERSION …)` 与 `GYP_VERSION_STRING`、
  `res/app.rc` 的 `FILEVERSION` / `FileVersion` / `ProductVersion`。
- 发布产物：`github\release\Gyp.exe` + `github\release\Gyp-<版本>-win64.zip`（只留最新一个 zip）。
- GitHub 上保留历史 Release，供旧客户端「检查更新」与回滚使用。

## 构建

```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --target Gyp
GypTests.exe   # 期望 75 checks, 0 failures
```

## 硬性约束

- 源码 UTF-8 **无 BOM**；C++ 里的中文一律写成 `\uXXXX`；`res/app.rc` 是 UTF-8 **带 BOM**。
- 分层 `app → ui → core → platform`，下层不认识上层。
- `/W4` 零警告；Direct2D 只在 `WM_PAINT` 里绘制。
- 大文件禁止「整文件读出再整文件写回」（曾两次截断 `MainWindow.cpp`），用定点 `edit`。
