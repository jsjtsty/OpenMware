# OpenMware

[English](README.md)

一个用 C++20 编写的开源 “Mware” 引擎复刻，用于直接运行多款日式视觉小说的原版资源与 Squirrel 脚本——你只需要合法持有的游戏本体。

**本仓库不包含任何游戏数据和素材。** 当前支持游戏的解密密钥保存在 `keys.local.txt` 中（当前为私有仓库；公开前请先移除该文件）。

## 支持的游戏

| 游戏 | 档案 / 引擎版本 | 说明 |
| --- | --- | --- |
| 《君与彼女与彼女之恋》（*You and Me and Her*，Steam 中文版） | NPK3（AES-256 + zstd），新版 Mware | 标题、序章、主线、二周目黑化路线（含独立 UI）及三周目演出/特效已可运行 |
| 《沙耶之歌》（*The Song of Saya*） | NPK2（DEFLATE/zlib），旧版 Mware | 支持加载 `N4_sys.npk`、从 `setting.ini` 读取分辨率（`1280x960` 4:3）、`.nps` 文本脚本、千分比颜色、`SCREEN` 精灵与存档缩略图 |

> 项目仍在积极开发中，并非所有路线都已完成完整通关测试，运行过程中仍可能遇到未实现的原生函数或显示/脚本细节问题。

## 支持平台

| 平台 | GPU 后端 | 启动器 |
| --- | --- | --- |
| Windows | Direct3D 12（回退 Vulkan） | Qt |
| macOS（支持 Retina） | Metal | SwiftUI |
| Linux | Vulkan | Qt |
| Android | Vulkan | Jetpack Compose |
| iOS | Metal | SwiftUI |

Windows（Direct3D 12）和 macOS（Metal）为日常真机测试平台；Linux、Android 与 iOS 均已在 CI 中正常构建（移动端通过 `libmware` 进程内运行），但运行时验证相对较少。

## 主要特性

* **档案与脚本**：支持 NPK2（zlib/DEFLATE）与 NPK3（AES-256 + zstd）档案读取；Squirrel 2.2.4 虚拟机使用 32 位整数和字节码，指针宽度跟随宿主平台，并重新实现了游戏原生 API（含旧版 N1/NPS 脚本接口）。
* **渲染系统**：基于 SDL3 GPU（Direct3D 12、Metal、Vulkan），HLSL 着色器预编译为 DXIL、MSL 和 SPIR-V；支持遮罩、枢轴/层级变换、贝塞尔路径、混合模式、模糊/调色/扭曲特效以及 macOS Retina 渲染。
* **文字与多媒体**：基于 FreeType 的字体度量与轮廓光栅化（游戏未自带字体时可回退系统 CJK 字体）、富文本标记，以及使用 FFmpeg 进行音视频（WMV3/VC-1）解码、图片解码与 PNG 编码。
* **游玩与诊断**：虚拟机快照存读档、快速存档、快进与自动模式、剧情触发退出后重启续玩、按字节预算管理的纹理与音频缓存、按游戏独立保存的运行日志，以及启动信息横幅：
  ```text
  OpenMware 0.3.2 | macOS (metal) | SDL 3.4.22 | FFmpeg n9.1 | FreeType 2.15.0 | zstd 1.6.0 | zlib 1.2.12 | Squirrel 2.2.4 stable | 1280x720
  ```

### 迁移旧存档

虚拟机现使用 OMWS v2 快照，不能直接读取 v1。请先备份存档，解压后对每个含 v1 快照的文件运行
`python3 scripts/convert_save.py old.dat new.dat`。确认新档可用后再替换旧档。详见[存档格式与转换限制](docs/save-format.md)。

## 构建

CMake 会自动拉取并编译固定版本的 SDL3、zstd、FreeType 和 FFmpeg 源码。Apple 和 Android 平台使用系统 zlib，其余平台从源码编译 `zlib-ng`。

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

各平台构建细节（Windows 下编译 FFmpeg 需 MSYS2、Android NDK、Xcode）和着色器重新生成步骤见 [docs/building.md](docs/building.md)。各平台打包脚本位于 `scripts/` 与 `.github/workflows/build.yml`。

## 运行

启动对应平台的 **OpenMware** 原生启动器，添加游戏目录和密钥文件即可点击运行。

也可以直接调用命令行播放器 `openmware-player`：

```bash
openmware-player "/path/to/game" --keys keys.local.txt --data-dir ./data
```

更多说明见 [docs/running.md](docs/running.md)、[docs/launchers.md](docs/launchers.md) 与 [docs/mobile.md](docs/mobile.md)。

## 目录结构

| 路径 | 内容 |
| --- | --- |
| `src/` | 引擎核心库（`archive`、`game`、`render`、`audio`、`video`、`script`、`api`） |
| `apps/` | `openmware-player` 命令行播放器与开发测试程序（`scriptrun`、`gpu_demo`） |
| `include/mware/` | 供各启动器调用的 `libmware` C 接口 |
| `launcher/` | 各平台原生启动器：Qt（Windows、Linux）、SwiftUI（macOS、iOS）、Jetpack Compose（Android） |
| `shaders/` | HLSL 源码及预编译产物 `prebuilt/{spv,dxil,msl}` |
| `third_party/squirrel2` | 使用 32 位脚本数值和宿主原生指针的 Squirrel 2.2.4 分支 |
| `cmake/` | 依赖配置（`SDL3`、`zstd`、`zlib`、`FreeType`、`FFmpeg`）与着色器构建规则 |
| `tools/`、`scripts/` | 解包工具（`npktool`）、脚本反汇编（`nutdis`）、打包及逆向辅助脚本 |
| `docs/` | 构建、格式、渲染、脚本与问题排查笔记 |
| `.github/workflows/` | Windows、Linux、macOS、Android、iOS 的 CI 配置 |

## 声明

OpenMware 是独立项目，与原开发商、发行商无任何隶属或认可关系。请勿用于你不拥有的数据。

源代码以 **GPL-3.0-or-later** 授权（见 [LICENSE](LICENSE)）。第三方依赖遵循各自许可证，详见 [docs/third-party.md](docs/third-party.md)。本许可证仅覆盖仓库内代码，不包含任何游戏数据、脚本、美术和音频。
