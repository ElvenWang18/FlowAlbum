<div align="center">
  <img src="assets/icons/app-icon.svg" alt="FlowAlbum Logo" width="84" height="84" />
  <h1>FlowAlbum</h1>
  <p><strong>原生高性能 Windows 专辑向无损音乐播放器</strong></p>
  <p><em>A native C++20 &amp; Qt 6 album-first lossless music player for Windows — built for the ritual of listening to complete albums, physical CDs, and flowing word-by-word lyrics.</em></p>

  <p>
    <a href="https://github.com/ElvenWang18/FlowAlbum/releases/latest">
      <img src="https://img.shields.io/badge/Download-v1.0.0_Windows_Setup-2B5B84?style=for-the-badge" alt="Download v1.0.0" />
    </a>
    <img src="https://img.shields.io/badge/C%2B%2B-20-00599C?style=for-the-badge&logo=cplusplus&logoColor=white" alt="C++20" />
    <img src="https://img.shields.io/badge/Qt-6.8_QML_%2B_GLSL-41CD52?style=for-the-badge&logo=qt&logoColor=white" alt="Qt 6.8" />
    <a href="LICENSE">
      <img src="https://img.shields.io/badge/License-GPL--3.0-blue?style=for-the-badge" alt="GPL-3.0" />
    </a>
  </p>
</div>

---

> **设计哲学**：远离 Electron 与信息流噪音，不做碎片化歌单推荐。FlowAlbum 专为「安静坐下来完整听完一张专辑」而设计 —— 从第一首到最后一首无缝聆听，尊重创作者的专辑叙事与实体 CD 仪式感。

## 界面一览

<p align="center">
  <img src="docs/screenshots/lyrics-hall.png" alt="FlowAlbum 沉浸逐字歌词厅" width="100%" />
  <sub>沉浸逐字歌词厅：GLSL 封面流光背景 + 液态扫光逐字高亮 + 光学景深虚化 + 临界阻尼平滑滚动</sub>
</p>

<table>
  <tr>
    <td width="50%">
      <img src="docs/screenshots/bookshelf-anodized-dark.png" alt="3D 书脊唱片柜 — 阳极深炭铝" />
      <p align="center"><sub><b>阳极深炭铝</b> · 3D 物理立体 CD 书脊唱片柜</sub></p>
    </td>
    <td width="50%">
      <img src="docs/screenshots/bookshelf-gallery-light.png" alt="3D 书脊唱片柜 — 日间美术馆" />
      <p align="center"><sub><b>日间美术馆</b> · 完整日间浅色设计体系</sub></p>
    </td>
  </tr>
  <tr>
    <td width="50%">
      <img src="docs/screenshots/album-metadata-editor.png" alt="本地专辑标签与高清封面编辑器" />
      <p align="center"><sub><b>本地标签与 1200px 封面编辑器</b> · TagLib 2.0 原子无损回写</sub></p>
    </td>
    <td width="50%">
      <img src="docs/screenshots/biquad-eq-panel.png" alt="自研 10 段 GEQ / PEQ 调音台" />
      <p align="center"><sub><b>自研 Biquad 10 段 GEQ / 参数化 PEQ</b> · 支持 AutoEQ 导入</sub></p>
    </td>
  </tr>
</table>

---

## 核心特性（V1.0）

- **全格式进程内无损解码 & CUE 分轨**
  - 内置 **FFmpeg 9.1 进程内解码**（`libavformat` / `libavcodec` / `libswresample`），零外部子进程，毫秒级 Seek，支持 ITU-R BS.775 5.1 声道下混；全面覆盖 **FLAC / WAV / MP3 / ALAC & AAC (M4A) / APE / WavPack / DSD (`.dsf`/`.dff`) / AIFF / OGG / Opus / WMA / AC3 / DTS / MKA / WEBM** 等格式。
  - 原生解析 **`.cue` 整轨分轨**，支持 0 ms 无缝虚拟曲目切换；自动归并多碟目录（`CD1/`、`CD2/`）并基于 `mtime` 增量秒扫。
- **四源并发逐字歌词 & 丝滑物理动效**
  - 并发检索 **网易云 YRC / 酷狗 KRC（XOR+zlib）/ QQ 音乐 QRC / LRCLIB**，内置 Windows `LCMapStringEx` 繁简自动归一，同时支持本地侧车（`.ttml/.yrc/.qrc/.krc/.elrc/.lrc`）与音频内嵌歌词。
  - 自研 **GLSL 440 液态扫光着色器** + 临界阻尼微呼吸逐字微动 + 非当前行光学景深模糊；内置在线候选歌词手动搜索与切换、原版/简体/繁体实时切换、时间轴偏移微调、侧车导出以及支持鼠标穿透的桌面小窗歌词。
- **实体 CD 光驱仪式感闭环**
  - 无 UAC 权限直读 Windows 光驱，插碟自动触发光驱专属书架位与入盒动效；通过 MusicBrainz DiscID / 网易云 / Apple Music 联搜识别专辑与多 CD 发行版。
  - 支持像 CD 机一样 **0 ms 无缝光驱直放**，以及 **一键整碟抓轨 / 边听边抓（FLAC / ALAC / WAV）** 自动规范归档入库。
- **本地专辑整理：标签/封面编辑 & 一键批量补全**
  - 集成 **TagLib 2.0.2** 实现安全 `.tmp` 原子回写（播放中自动进入延迟队列，切歌后静默写入），自动修复旧版 GBK 编码 ID3v2 乱码。
  - 支持单张本地专辑全库联搜与 **1200px 高清封面画廊**，以及顶栏一键扫描缺封面/缺年份专辑的**批量补全刮削器**。
- **发烧级音频路由 & 自研 Biquad EQ**
  - 原生 **WASAPI** 设备一键切换、独占直通输出，以及 **双人双耳机同步输出**（两副不同耳机独立套用 EQ A / EQ B 与延迟补偿）。
  - 自研 10 段图形均衡器（GEQ）与参数化均衡器（PEQ），支持导入 **AutoEQ** 耳机校准预设。
- **7 套完整视觉主题 & 原创 SVG 交互美学**
  - 包含 **阳极深炭铝（默认）**、**暖胡桃听音室**、**日间美术馆（浅色）**、**圣诞雪夜**、**万圣暮夜**、**樱落晨雾**、**蓝调星海**。
  - 3D 书脊书架 ↔ 平面封面无缝切换、Hover 探出半碟、详情页沿光盘弧线滚轮选曲、无边框窗体与双向浮动展开 `CreamButton 2.0`、实体内页扫图 Booklet 灯箱。

---

## 快速下载安装（Windows 10 / 11 x64）

普通用户无需安装任何运行库，直接前往 **[Releases 页面](https://github.com/ElvenWang18/FlowAlbum/releases/latest)** 下载最新的 **`FlowAlbum-Setup-v1.0.0.exe`**，双击安装即可使用。

---

## 常用快捷键

| 快捷键 | 功能 |
| --- | --- |
| `Space` | 播放 / 暂停 |
| `←` / `→` | 快退 / 快进 5 秒 |
| `Ctrl + ←` / `Ctrl + →` | 上一曲 / 下一曲 |
| `F` 或 `L` | 打开 / 关闭全屏沉浸歌词厅 |
| `E` | 打开 / 关闭 10 段 GEQ / PEQ 调音台 |
| `O` | 打开 / 关闭 WASAPI 输出与双耳机路由 |
| `M` | 静音 / 取消静音 |
| `Esc` | 逐级关闭弹窗、歌词厅或返回唱片柜 |

---

## 从源码构建（Windows + Qt 6.8+ MinGW）

### 1. 环境准备

- **Qt 6.8+**（MinGW 64-bit，需包含 `Core`, `Gui`, `Svg`, `Qml`, `Quick`, `QuickControls2`, `Sql`, `Concurrent`, `Network`, `ShaderTools`）
- **MinGW GCC 13+**（随 Qt Online Installer 安装）、**CMake 3.24+**、**Ninja**
- **TagLib 2.0.2**（克隆到 `third_party/taglib`，静态编译）
- **FFmpeg Shared SDK**（用于进程内全格式解码）
- **Inno Setup 6**（仅打包 `.exe` 安装程序时需要）

### 2. 获取依赖并编译

```powershell
# 1. 克隆本仓库
git clone https://github.com/ElvenWang18/FlowAlbum.git
cd FlowAlbum

# 2. 获取 TagLib 2.0.2 源码（含 utfcpp 子模块）
git clone --depth 1 --branch v2.0.2 --recurse-submodules https://github.com/taglib/taglib.git third_party/taglib

# 3. 安装 FFmpeg Shared SDK（CMake 会自动发现 WinGet 安装路径，也可用 -DFFMPEG_ROOT=... 指定）
winget install Gyan.FFmpeg.Shared

# 4. 配置 Qt 6 MinGW 工具链（替换为你的 Qt 安装目录）
$env:QT6_DIR   = "C:\Qt\6.8.3\mingw_64"
$env:MINGW_BIN = "C:\Qt\Tools\mingw1310_64\bin"
$env:PATH      = "$env:MINGW_BIN;$env:QT6_DIR\bin;" + $env:PATH
$env:CMAKE_PREFIX_PATH = $env:QT6_DIR

# 5. 构建 Release 并运行单元测试
cmake --preset mingw-release
cmake --build --preset mingw-release -j
windeployqt --qmldir qml build/mingw-release/FlowAlbum.exe
ctest --test-dir build/mingw-release --output-on-failure -V
```

### 3. 一键构建独立安装程序

```powershell
pwsh -File scripts/package_installer.ps1
# 生成：build/FlowAlbum-Setup-v1.0.0.exe
```

---

## 项目文档与 C++ 代码导读

- 产品需求与设计理念：[docs/PRD.md](docs/PRD.md)
- 系统架构与数据库设计：[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- 开发指南与核心原理解析：[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)

**推荐源码阅读顺序**：
1. `src/core/Types.h` & `src/core/CueSheetParser.cpp` —— 领域数据结构与 CUE 分轨解析
2. `src/core/MetadataReader.cpp` & `src/core/TagWriter.cpp` —— TagLib 2.0 多格式读取与原子写回
3. `src/audio/UniversalTrackSource.cpp` & `src/audio/GaplessAudioEngine.cpp` —— FFmpeg 进程内解码、实时 WASAPI 回调与 SPSC 无锁环形缓冲
4. `src/audio/BiquadEq.cpp` —— RBJ Biquad 10 段 GEQ / 参数化 PEQ DSP 实现
5. `src/lyrics/LrcLibClient.cpp` & `src/lyrics/LyricParser.cpp` —— 四源并发逐字歌词检索与 YRC / KRC / QRC / TTML 解析
6. `shaders/lyric_word_sweep.frag` & `qml/components/NowPlayingOverlay.qml` —— GLSL 液态扫光着色器与 60fps 物理动效

---

## 开源协议与致谢

本项目基于 **[GNU General Public License v3.0 (GPL-3.0)](LICENSE)** 开源。

感谢以下优秀开源项目与社区服务：
- [Qt 6](https://www.qt.io/)（LGPLv3 / GPLv3）
- [FFmpeg](https://ffmpeg.org/)（LGPL / GPL）
- [TagLib](https://taglib.org/)（LGPL-2.1 / MPL-1.1）
- [miniaudio](https://miniaud.io/)（MIT-0 / Public Domain）
- [SQLite](https://sqlite.org/)（Public Domain）
- [MusicBrainz](https://musicbrainz.org/) / [Cover Art Archive](https://coverartarchive.org/) / [LRCLIB](https://lrclib.net/)
