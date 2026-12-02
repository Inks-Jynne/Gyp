# 发布到 GitHub

这个文件夹就是可以直接传上去的仓库内容。下面是从零到发布的完整步骤。

## 1. 建仓库

在 GitHub 新建一个 **Public** 空仓库（不要勾选 Initialize with README / .gitignore / license，本目录已经带了）。

建议填写：

- **Repository name**：`Gyp`
- **Description**：`Windows 桌面快捷方式收纳启动板 · C++20 + Direct2D 自绘 · 单文件 exe`
- **Topics**：`windows` `direct2d` `cpp20` `desktop-app` `launcher` `win32` `no-electron`

## 2. 推代码

在本目录（`github/`）里执行：

```powershell
git init
git add .
git commit -m "Initial commit: Gyp 1.0.0"
git branch -M main
git remote add origin https://github.com/<你的用户名>/Gyp.git
git push -u origin main
```

> `build/`、`.vs/`、`*.zip` 已被 `.gitignore` 排除；如果你把构建产物放在别处，记得不要提交。

## 3. 等 CI

`.github/workflows/build.yml` 会在 push 后自动：

1. 用 `Visual Studio 17 2022 / x64` 配置并构建 Release；
2. 运行 `ctest`（`GypCore`，75 项断言）；
3. 把 `Gyp.exe` 作为 artifact 上传（Actions 页面可下载）。

第一次运行若失败，先看 Configure 步骤是不是缺 Windows SDK。

## 4. 发 Release

1. 仓库右侧 **Releases → Draft a new release**；
2. **Choose a tag**：填 `v1.0.0`，点 **Create new tag**；
3. **Release title**：`Gyp 1.0.0`；
4. **Describe this release**（可直接用下面这段）：

```markdown
首个公开版本。

- 收纳 .lnk / .exe / 文件 / 文件夹 / .url，拖入即添加，按分类管理
- 拖拽排序分类，靠近边缘自动滚动；60+ 分类用「移动到…」选择器（可筛选）
- 四款界面风格：经典 / 冰玻璃 / 冰浅紫 / 冰果冻，可配浅色 / 深色 / 跟随系统
- 窗口透明度、全局热键、单文件无运行库依赖
- 移除可撤销、编辑草稿在切窗口后保留、键盘全流程可用

下载 `Gyp-1.0.0-win64.zip`，解压双击 Gyp.exe 即可，无需安装。
```

5. **Attach binaries**：拖入 `release/Gyp-1.0.0-win64.zip`；
6. 勾选 **Set as the latest release**，点 **Publish release**。

## 5. 发布后自检

- 仓库首页 README 的图片能正常显示（`docs/` 下的截图是相对路径引用）；
- Actions 里 `build` 工作流是绿色的；
- Releases 页面能下载到 zip，解压后双击 `Gyp.exe` 能启动；
- 用一台**没有装 VS 的机器**再跑一次 exe，确认没有缺 DLL（静态 CRT）。

## 目录说明

| 路径 | 内容 |
|---|---|
| `src/` | 应用源码（app / ui / core / platform 四层） |
| `res/` | 资源脚本、清单、程序图标 |
| `tests/` | 核心层单元测试 |
| `third_party/` | nlohmann/json 单头文件 |
| `design/` | Logo 矢量源与各尺寸位图 |
| `tools/` | 开发脚本（图标生成、数据播种、截图），不参与编译 |
| `docs/` | 截图与验收记录 |
| `release/` | 现成的 `Gyp.exe` 与发布用 zip（zip 已加入 .gitignore，只作为 Release 附件上传） |
| `Gyp设计方案.md` | 需求与设计说明 |
| `CHANGELOG.md` | 版本记录 |
| `LICENSE` | MIT |
