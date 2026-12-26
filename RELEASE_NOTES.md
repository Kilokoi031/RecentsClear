## RecentsClear v1.0.0

HyperOS 4 的 LSPosed 模块：**控制最近任务界面「清理按钮」的显示方式（默认 / 隐藏 / 关闭）**。

### 下载

从本页下载 `RecentsClear-v1.0.0-hyperos4-release.apk`（约 23 MB），安装后按下面的步骤启用。

### 使用步骤

1. 安装 APK。
2. 打开 **LSPosed → 模块 → 最近任务清理按钮**，启用模块，作用域只勾选 **「桌面 / 系统桌面」**（`com.miui.home`）。
3. 重启桌面：在模块设置页点「重启桌面」（需 root），或直接重启手机。
4. 进入模块设置页，把「显示方式」设为 **默认 / 隐藏 / 关闭**。

### 本版本包含

- **最近任务清理按钮显示方式**：默认（不改动）/ 隐藏（保留清理功能，仅隐藏按钮）/ 关闭（按钮与清理功能一并移除）。
- **隐藏桌面图标**：隐藏后仍可从 LSPosed 管理器进入本设置页。
- **重启桌面**：root 方式重启桌面进程（`com.miui.home`），让设置立即按新模式生效。
- 对桌面 `libapp.so` 的补丁全部带原始指令校验：桌面版本不匹配时不会写入任何内容，不会损坏桌面。
- miuix 风格单页设置界面，遵循 HyperOS 4 设计规范，状态栏图标随主题自动反色。

### 兼容性

- 仅适配 **桌面 8.01.02.9262** 的 `libapp.so`（arm64）。其他桌面版本本模块不产生效果，等待后续适配。
- 需要 Root + LSPosed（现代 Xposed API 102）+ HyperOS 4（Android 15+）。
- 编译目标：compileSdk 37.2 / minSdk 35 / targetSdk 37，Java 17。

> 本项目整体以 AGPL-3.0-only 发布。功能提取自 HyperLight（LiquidGlass）的「最近任务清理按钮」，native 加载模式参考 HyperChanger，详见仓库中的 NOTICE。
