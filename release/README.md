# Gyp 1.0.1 · Windows x64

## 运行

双击 `Gyp.exe` 即可，无需安装、无需运行库（静态 CRT）。
数据写在 `%APPDATA%\Gyp\data.json`，卸载时删除 exe 与该文件夹即可。

## 系统要求

- Windows 10 1809 或更高 / Windows 11
- x64

## 校验

```
Gyp.exe               SHA-256  5E60719BC99A1943314CD135CF78038718EEB34AEBD7AE1D9E20844E1F847CD9
Gyp-1.0.1-win64.zip   SHA-256  C3E0B71BAD55802C717C648C0F029219FECB8832AC9C31D1A0BAE105E419F65A
```

## 1.0.1 主要变化

- 修复分类拖拽松手落点、拖拽后残留高亮、拖拽判定坐标不一致
- 修复鼠标抬起消息丢失后无法切换分类
- 外部拖入改为无描边圆角接收区 + 落点胶囊提示
- 新增「冰果冻」主题；「冰浅紫」改为对角渐变 + 薄玻璃选中项

完整说明见仓库根目录的 `README.md` 与 `CHANGELOG.md`。
