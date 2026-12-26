# RecentsClear（最近任务清理按钮）

一个独立的 LSPosed 模块：**控制最近任务界面「清理按钮」的显示方式** —— 默认 / 隐藏 / 关闭。

它是从 HyperLight（LiquidGlass，`com.kiminonawa.HyperLight` v1.2.6 API-102）中把「最近任务清理按钮」这一个功能单独抽取出来做成的独立模块，去掉了其他所有功能，只保留这一个设置项。

## 三种模式

| 模式 | 效果 | 实现（对桌面 `libapp.so` 的内存补丁） |
| --- | --- | --- |
| 默认 | 系统原有行为 | 不修改任何代码 |
| 隐藏 | 保留清理功能，仅隐藏清理按钮 | `_ClearAnimationWidgetState._syncVisibility` 内两处分支改写 + `initState` 初始动画由 `forward` 改为 `reverse`（共 3 条指令） |
| 关闭 | 同时移除清理按钮与清理功能 | `_initHideAndShowRecentsAnimation` 中调用 `_insertClearButtonOverlay` 的 `bl` 改为 `nop`；`_buildFoldDockClearContainer` 函数头改为早返回常量空 widget（共 5 个字） |

两种模式的补丁语义与 HyperLight 的 `rust_clear_button_mode`（隐藏 = feature 18、关闭 = feature 9）一致。

## 工作原理

桌面（`com.miui.home`）是 Rust + Dart AOT 的 Flutter 应用，最近任务界面由 `libapp.so` 里的 Dart AOT 代码绘制，Java hook 无法触达，因此本模块由两部分组成：

1. **Java 入口**（`Main.java`，运行在 `com.miui.home` 进程内）：读取模块的远程 SharedPreferences（`recents_clear_mode`），把模式写入桌面自己数据目录下的 `/data/user/<user>/com.miui.home/files/recents_clear.cfg`（内容就是 `0` / `1` / `2`），并监听偏好变化实时更新。
2. **Native 库**（`librecentsclear.so`，由 LSPosed 通过 `META-INF/xposed/native_init.list` 载入 `com.miui.home` 进程）：
   - 进程启动后找到桌面 `libapp.so` 的加载基址；
   - 由后台线程轮询上述配置文件，按模式对 `libapp.so` 的代码页做 inline patch（`mprotect` → 写指令 → `clear_cache` → 恢复 `r-x`）；
   - 每个补丁位写入前都会按「原始指令字」严格校验，**只要有一处对不上（例如桌面版本不同）就完全不写**，只记录警告日志；
   - 支持热切换：修改模式会先把上一模式的补丁还原为原始指令，再应用新模式；并定时检查补丁是否被还原、被还原则重新打上；
   - 兼容 HyperOS 4 的 `hyos_spawner` 预 fork 启动方式（模块库在预 fork 进程里不会创建线程，等进程变成 `com.miui.home` 后再启动工作线程）。

> 模块只作用于内存中的代码，不修改 APK、不写入系统分区；关闭模块或重启桌面即恢复原样。

## 环境要求

- HyperOS 4（Android 15+），arm64 设备
- 已 Root，并安装 LSPosed（现代 Xposed API，API 102）
- 作用域：仅勾选「桌面 / 系统桌面」（`com.miui.home`）
- **适配桌面 8.01.02.9262 与 8.01.03.343 的 `libapp.so`**（按补丁位原始指令字自动识别版本，不匹配则不写入）。其他桌面版本会因指令校验不通过而不产生任何效果（不会损坏桌面），等待后续适配即可。

## 下载安装

从 [Releases](../../releases) 页面下载最新的 `RecentsClear-vX.Y.Z-hyperos4-release.apk`：

1. 安装 APK。
2. 在 LSPosed 中启用本模块，作用域只勾选「桌面 / 系统桌面」（`com.miui.home`）。
3. 重启桌面（可在模块设置页点「重启桌面」按钮，需 root；或直接重启手机）。
4. 打开模块设置页，在「显示方式」里选择 **默认 / 隐藏 / 关闭**。设置会即时写入配置；若当前最近任务界面已经创建，可点「重启桌面」让它按新模式重新构建。

> 仓库不包含发布签名密钥（`.gitignore` 已排除）。自行编译时会自动回退到 debug 签名，产物同样可安装，只是与 Release 的签名不同，无法覆盖升级。

## 设置界面

设置页使用 **miuix**（`top.yukonga.miuix.kmp`，MIUI/HyperOS 风格的 Compose 组件库）编写，按 HyperOS 4 设计规范实现，布局仿照系统设置页：

- 顶部大标题（`title1` 文本 token，32sp），一个 Card（16dp 圆角）内是标准 preference 列表项：`OverlayDropdownPreference`（显示方式：默认 / 隐藏 / 关闭，右侧显示当前值与箭头，点击弹出三选项）、`SwitchPreference`（隐藏桌面图标）、`ArrowPreference`（重启桌面），项间内缩分隔线，底部是 `footnote1` token 的灰色脚注。字体、字号、间距、颜色均走 miuix 的 token。
- **显示方式**：写入模块的 `module` SharedPreferences 的 `recents_clear_mode`（int，0/1/2），桌面进程内的 Hook 侧即时生效。
- **隐藏桌面图标**：桌面入口被放在 `activity-alias` 上，关闭时只禁用该别名，`SettingsActivity` 本身始终保留 LSPosed 的 `MODULE_SETTINGS` 入口——图标藏起来后，仍可从 LSPosed 管理器进入本设置页。
- **重启桌面**：`ArrowPreference` 整行可点（右侧箭头），通过 `su -c "kill $(pidof com.miui.home)"` 杀掉桌面进程，由系统自动拉起，使补丁按配置重新应用；无 root / 授权被拒会给出 Toast 提示。

## 编译

工程使用 Gradle 9.7.1 + Android Gradle Plugin 9.4.0 + Jetpack Compose + miuix 0.9.5-rc06，compileSdk 37.2、minSdk 35、Java 17、现代 Xposed API 102。用 Android Studio 打开本目录，或命令行：

```bash
./gradlew :app:assembleRelease
```

产物在 `app/build/outputs/apk/release/`。`io.github.libxposed:api` 是 `compileOnly`，由框架在运行时提供，不会打进 APK。

### 重新编译 native 库

`app/src/main/jniLibs/arm64-v8a/librecentsclear.so` 已随仓库提交（Gradle 直接打包它，不需要 CMake）。如需修改 `app/src/main/cpp/recents_clear.cpp` 后重新编译：

```bash
ANDROID_NDK_HOME=/path/to/android-ndk-r27c scripts/build-native.sh
```

脚本用 NDK 里的 `aarch64-linux-android35-clang++` 以 C++20、`-fno-exceptions -fno-rtti -nostdlib++` 编译，`-Wl,-z,max-page-size=16384` 满足 16KB 页对齐，链接后只依赖 `liblog.so / libdl.so / libc.so`。`app/src/main/cpp/CMakeLists.txt` 是等价的参考工程。

### 自动发布（GitHub Actions）

仓库内置 `.github/workflows/release.yml`：推送 `v*` 标签即可由 CI 自动构建 APK 并创建 GitHub Release（附件名 `RecentsClear-vX.Y.Z-hyperos4-release.apk`，说明取 `RELEASE_NOTES.md`）。
