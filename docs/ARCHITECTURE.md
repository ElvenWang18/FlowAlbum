# Album Player · 架构设计文档

本文档记录 `album-player` 的 C++ 分层架构与演进设计，既服务于长期可维护性，也方便作为现代 C++20 实战学习路线。

---

## 1. 总体分层架构

```text
+-------------------------------------------------------------------+
|  UI 层 (QML + Qt Quick + GPU Shader)                              |
|  AlbumWallView | AlbumDetailView | NowPlayingBar | (V0.2 沉浸歌词) |
+-------------------------------------------------------------------+
                           |  Qt Property / Signal-Slot / QAbstractListModel
+-------------------------------------------------------------------+
|  应用控制层 (C++ ViewModels / Controllers)                         |
|  AppController | AlbumModel | TrackModel | PaletteExtractor       |
+-------------------------------------------------------------------+
                           |
+-------------------------------------------------------------------+
|  领域与基础设施层 (纯 C++20，低耦合、可独立单元测试)                 |
|  LibraryScanner  | LibraryRepository (SQLite) | AudioEngine       |
|  MetadataParser  | PlaybackStateStore         | (V0.3 DSP / EQ)   |
|                  |                            | (V0.4 CD/Ripper)  |
+-------------------------------------------------------------------+
```

### 设计原则
1. **UI 与核心引擎彻底解耦**：音频引擎、标签解析、SQLite 仓储均放在 `src/core/` 与 `src/audio/` 中，尽量保持清晰边界，便于单独阅读、学习和单元测试。
2. **无缝播放从 V0.1 就打好底子**：音频引擎采用**连续 PCM 回调流（Pull Model）**而非高层“播完一首再重开设备”的黑盒播放器。当前曲目读到 EOF 时，音频解码队列无缝切换到下一首的解码器继续输出 PCM，天然实现 **0 毫秒卡顿 Gapless Playback**，也为 V0.3 插入自研 Biquad EQ 与双路独立输出铺平道路。
3. **跨代音频引擎演进路径**：
   - **V0.1**：采用轻量单头文件 `miniaudio`（底层直连 Windows WASAPI），配合自研无缝队列解码器（支持 FLAC / WAV / MP3），快速跑通低延迟无缝播放与零卡顿体验。
   - **V0.3**：在音频回调中接入纯 C++ 自研 **Biquad 级联滤波器（10 段 GEQ + PEQ）**，并扩展为 **多端点音频路由器（单路 WASAPI Exclusive / 双端点独立环形缓冲 + 各路独立 DSP 管线）**。
   - **V0.4**：增加 `CdAudioSource`（Windows `IOCTL_CDROM_*` / TOC 读取 / 抓轨编码）接入同一解码与播放管线。

---

## 2. 数据模型（SQLite）

### `albums`
| 字段 | 类型 | 说明 |
| :--- | :--- | :--- |
| `id` | INTEGER PK | 专辑唯一 ID |
| `title` | TEXT | 专辑名称 |
| `artist` | TEXT | 专辑歌手 |
| `year` | INTEGER | 发行年份（0 表示未知） |
| `folder_path` | TEXT UNIQUE | 专辑所在目录 |
| `cover_path` | TEXT | 本地封面路径或缓存提取封面路径 |
| `accent_color` | TEXT | 从封面提取的主色调（如 `#5B7C99`） |
| `is_favorite` | INTEGER | 是否偏爱专辑（1 靠前，0 普通） |
| `source_type` | TEXT | `local` / `cd` / `nas` |
| `added_at` | INTEGER | 入库时间戳 |

### `tracks`
| 字段 | 类型 | 说明 |
| :--- | :--- | :--- |
| `id` | INTEGER PK | 曲目唯一 ID |
| `album_id` | INTEGER FK | 所属专辑 |
| `disc_number` | INTEGER | 碟号（默认 1） |
| `track_number` | INTEGER | 曲序 |
| `title` | TEXT | 曲名 |
| `artist` | TEXT | 歌手 |
| `file_path` | TEXT UNIQUE | 音频文件绝对路径 |
| `duration_ms` | INTEGER | 时长（毫秒） |
| `sample_rate` | INTEGER | 采样率 |
| `bit_depth` | INTEGER | 位深 |
| `codec` | TEXT | `FLAC` / `WAV` / `MP3` 等 |
| `is_loved` | INTEGER | 单曲轻量红心标记（0/1） |

### `playback_state`
| 字段 | 类型 | 说明 |
| :--- | :--- | :--- |
| `key` | TEXT PK | 配置键（如 `last_session`、`library_folders`、`volume`） |
| `value` | TEXT | JSON 或字符串值（记录上次播放的 `album_id`、`track_id`、`position_ms`） |

---

## 3. 目录结构（V0.1）

```text
album-player/
├── CMakeLists.txt
├── CMakePresets.json
├── docs/
│   ├── PRD.md
│   └── ARCHITECTURE.md
├── third_party/
│   └── miniaudio/            # 单头文件跨平台音频与 FLAC/WAV/MP3 解码
├── src/
│   ├── main.cpp              # 应用入口、Qt Quick 窗口与上下文装配
│   ├── core/
│   │   ├── Types.h           # Album / Track / PlaybackSnapshot 值对象
│   │   ├── MetadataReader.h/.cpp   # FLAC VorbisComment / ID3v2 / WAV 信息与内嵌封面提取
│   │   ├── ColorExtractor.h/.cpp   # 专辑封面主色调提取（视觉氛围驱动）
│   │   ├── LibraryDatabase.h/.cpp  # SQLite 持久化、偏爱/红心、进度记忆
│   │   └── LibraryScanner.h/.cpp   # 异步扫描本地目录、按专辑聚合建库
│   ├── audio/
│   │   └── GaplessAudioEngine.h/.cpp # 基于 WASAPI/miniaudio 的无缝播放引擎
│   └── ui/
│       ├── AlbumListModel.h/.cpp   # 专辑墙模型（按偏爱/歌手/年份排序筛选）
│       ├── TrackListModel.h/.cpp   # 当前专辑曲目列表模型
│       └── AppController.h/.cpp    # 面向 QML 的核心控制器
└── qml/
    ├── Main.qml                    # 主窗口（通透极简布局 + 动态封面氛围底色）
    ├── components/
    │   ├── AlbumCard.qml           # 高清封面卡片（偏爱标记、柔和悬浮态）
    │   ├── AlbumDetailDrawer.qml   # 专辑详情与曲序播放页（静态高清封面）
    │   └── PlayerBar.qml           # 底部沉浸播放控制条（进度、无缝切歌、音量）
    └── theme/
        └── Theme.qml               # Apple Music 式间距、字号、圆角与动态主题
```
