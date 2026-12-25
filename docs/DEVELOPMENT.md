# FlowAlbum · 开发文档（Development Guide）

> **当前版本**：`v0.4.0-cd`  
> **技术栈**：C++20 · Qt 6.8.3（QML / Qt Quick / QtSvg / ShaderTools / Sql / Network / Concurrent）· `miniaudio`（Windows WASAPI Shared / Exclusive 双路由）· Win32 原生 CDDA IOCTL · SQLite · GLSL 440

本文档面向后续持续迭代（V0.3 专业双模式 EQ 与双人独立输出、V0.4 实体 CD 直放与无损抓轨）及 C++20 / Qt 6 学习参考，系统记录本项目的环境搭建、目录架构、核心模块原理、构建测试流程与关键工程约定。

---

## 1. 开发环境与工具链

本项目采用 **Qt 6.8.3 MinGW 64-bit** 与官方配套 **MinGW-w64 GCC 13.1.0** 独立目录隔离配置（不修改全局 PATH，避免与系统其它 GCC 版本产生 UCRT/MSVCRT ABI 冲突）：

| 组件 | 安装路径 / 版本 | 说明 |
| :--- | :--- | :--- |
| Qt 6 SDK | `D:\Qt\6.8.3\mingw_64` | 含 `Core`, `Gui`, `Qml`, `Quick`, `QuickControls2`, `Sql`, `Concurrent`, `Network`, `Svg`, `ShaderTools` |
| C++ 编译器 | `D:\Qt\Tools\mingw1310_64\bin\g++.exe` | GCC 13.1.0 (posix-seh-msvcrt)，启用 `-std=c++20` |
| 构建系统 | `cmake` + `ninja` | 通过根目录 `CMakePresets.json` 自动绑定工具链 |
| 音频后端 | `third_party/miniaudio/miniaudio.h` | 单头文件原生直连 Windows WASAPI，内建 FLAC/WAV/MP3 解码与重采样 |

### 常用命令（PowerShell）

```powershell
# 1. 临时将配套工具链置于当前会话 PATH 首位
$env:PATH = "D:\Qt\Tools\mingw1310_64\bin;D:\Qt\6.8.3\mingw_64\bin;" + $env:PATH
Set-Location e:\project_game_study\album-player

# 2. 配置并编译 Release（支持 mingw-release / mingw-debug）
cmake --preset mingw-release
cmake --build --preset mingw-release -j

# 3. 打包全部运行时依赖（含 QML 模块、qsvg.dll、qsqlite.dll、TLS 插件）
windeployqt --qmldir qml --no-translations build/mingw-release/AlbumPlayer.exe

# 4. 运行自动化核心测试（零网络依赖）
ctest --test-dir build/mingw-release --output-on-failure

# 5. 启动应用（可选 --data-dir 指定隔离数据目录用于测试，不污染日常曲库）
.\build\mingw-release\AlbumPlayer.exe
.\build\mingw-release\AlbumPlayer.exe --data-dir C:\temp\album_test_data
```

---

## 2. 项目目录结构

```text
album-player/
├── CMakeLists.txt                  # 主构建脚本（Qt6 QML 模块、ShaderTools、SVG 资源、测试目标）
├── CMakePresets.json               # 锁定 Qt 6.8.3 + MinGW 13.10 编译预设
├── assets/
│   └── icons/                      # 35 个统一几何规范（24x24, 1.75px 线宽）纯白 SVG 矢量图标
├── shaders/
│   └── fluid_backdrop.frag         # GLSL 440 四色有机流光片元着色器（编译为 .qsb）
├── third_party/
│   └── miniaudio/miniaudio.h       # 音频设备与解码单头文件库
├── docs/
│   ├── PRD.md                      # 需求访谈总纲（纯专辑主义与反需求清单）
│   ├── ARCHITECTURE.md             # 初始分层架构设计
│   ├── V0.2_BLUEPRINT.md           # V0.2 专家组联合施工蓝图
│   ├── V0.2.5_UI_REWORK_SPEC.md    # V0.2.5 无边框/SVG/3D书脊/融合底栏重构规范
│   └── DEVELOPMENT.md              # 本开发文档
├── src/
│   ├── main.cpp                    # 程序入口、高 DPI 字体、--data-dir 参数、QML 上下文注入
│   ├── core/                       # 领域核心与基础设施（无 UI 依赖）
│   │   ├── Types.h                 # AlbumInfo / TrackInfo / AlbumPalette / BookletImage / UiPreferences
│   │   ├── MetadataReader.h/.cpp   # 二进制标签解析（FLAC/WAV/ID3v2）、内嵌封面与内嵌歌词提取
│   │   ├── ColorExtractor.h/.cpp   # 24 色相桶 4 色有机封面调色板提取（含黑白封面兜底）
│   │   ├── LibraryDatabase.h/.cpp  # SQLite 持久化、自动向后兼容列迁移、偏好与进度记忆
│   │   ├── LibraryScanner.h/.cpp   # 后台目录扫描、封面缓存与主线程安全事务入库
│   │   └── BookletScanner.h/.cpp   # 专辑内页/封底扫图安全扫描（头尾 64KB 指纹去重、自然排序）
│   ├── audio/
│   │   └── GaplessAudioEngine.h/.cpp # WASAPI 0ms 无缝播放、SeqLock 60fps 时钟、De-click 微淡化
│   ├── lyrics/                     # 独立歌词领域模块
│   │   ├── LyricTypes.h            # LyricWord / LyricLine / LyricDocument / LyricQuery
│   │   ├── LyricParser.h/.cpp      # .lrc（双语/罗马音合并）、.elrc 逐字、Apple Music .ttml 解析与间奏插行
│   │   ├── ILyricProvider.h        # 可插拔歌词提供者接口
│   │   ├── LrcLibClient.h/.cpp     # 基于 QNetworkAccessManager 的 LRCLIB 异步客户端（4.5s 超时）
│   │   └── LyricService.h/.cpp     # 四级异步责任链 + 24h 负缓存 + 原子落盘 + 防切歌竞态令牌
│   └── ui/                         # C++ ↔ QML ViewModel 与平台辅助
│       ├── AlbumListModel.h/.cpp   # 专辑墙/书架分组模型（按偏爱/年份/歌手/名称排序筛选）
│       ├── TrackListModel.h/.cpp   # 专辑曲目模型（严格曲序、音质徽标、单曲红心）
│       ├── LyricModel.h/.cpp       # 分离低频切行与 60fps 逐字刷新的歌词模型
│       ├── WindowHelper.h/.cpp     # Win32 WS_EX_TRANSPARENT | WS_EX_LAYERED 桌面歌词真鼠标穿透
│       └── AppController.h/.cpp    # 全局状态协调、播放色/浏览色拆离、防抖偏好持久化
├── qml/
│   ├── Main.qml                    # 无边框自定义标题栏、8向缩放、响应式纯SVG顶栏、全局快捷键
│   ├── theme/Theme.qml             # 极简深炭灰设计 Token 单例
│   └── components/
│       ├── SvgIcon.qml             # 2x 高DPI SVG 图标着色组件
│       ├── CreamButton.qml         # 1.5s Hover 上缘固定、下缘如奶油化开并挤压邻键的纯图标按钮
│       ├── CdSpineItem.qml         # 物理正确 3D 刚体立体 CD 盒（+72° 远小近大封面 + -76° 书脊联动）
│       ├── AlbumShelfView.qml      # 实体 CD 书脊书架（带纵深搁板）↔ 平面封面墙双模式分组视图
│       ├── AlbumCard.qml           # 平面模式克制小圆角封面卡片
│       ├── AlbumDetailView.qml     # 专辑详情页（多碟 DISC 分组、窄窗自动上下布局）
│       ├── PlayerBar.qml           # 全宽融合底部栏 + 最下方左右留 10% 贯穿进度条
│       ├── FluidBackdrop.qml       # 绑定 fluid_backdrop.frag.qsb 的沉浸页低饱和流光背景
│       ├── NowPlayingOverlay.qml   # 全屏沉浸歌词厅（宽窗左右双栏 / 窄窗自动切竖向迷你布局）
│       ├── DesktopLyricWindow.qml  # 独立透明置顶桌面小窗歌词（双层锐描边抗干扰、真鼠标穿透）
│       ├── BookletLightbox.qml     # 实体扫图灯箱（1x-4x 滚轮缩放、拖拽、双页对开、胶片预览条）
│       └── StyledComboBox.qml      # 统一暗色玻璃下拉控件
└── tests/
    └── CoreSmokeTest.cpp           # 纯本地零网络自动化集成与单元测试套件
```

---

## 3. 核心模块设计原理

### 3.1 无缝音频引擎、SeqLock 60fps 时钟与 De-click（`GaplessAudioEngine`）
- **0 ms 真无缝播放**：引擎采用 Pull Model 连续回调流（统一输出 `48000 Hz / float32 / Stereo`），每次切歌后提前在主线程打开下一首的 `ma_decoder`（`m_nextDecoder`）。当实时回调 `renderAudio()` 读到当前解码器 EOF 时，**在同一回调缓冲周期内**直接无缝切换指针至 `m_nextDecoder` 继续输出样本，旧解码器交由 `m_retiredDecoder` 延后在主线程安全释放，彻底避免实时音频线程堆释放卡顿。
- **De-click 微淡入淡出与感知音量**：仅对用户主动触发的暂停、恢复与 Seek 施加约 `15 ms` 极短线性包络消除爆音（**自然跨曲目 Gapless 严禁加淡化**）；音量使用逐采样平滑的三次方感知曲线（`vol^3`），夜晚小音量精细柔和无拉链噪点。
- **无锁 SeqLock 音频时钟**：音频线程写入 `(m_anchorFrame, m_anchorSteadyNs)` 并递增 `m_clockSeq` 奇偶版本；UI 线程通过 `interpolatedPositionMs()` 乐观无锁读取并做最大 `40 ms` 安全外推，配合 QML `FrameAnimation` 仅在沉浸歌词页或桌面小窗可见且播放时以显示器 VSync 刷新逐字扫光，空闲时 `0%` 额外 CPU 唤醒。
- **V0.3 双路独立 DSP 与多设备 WASAPI 路由（已落地）**：
  - `src/audio/BiquadEq.h/.cpp`：纯 C++20 RBJ 二阶 IIR 级联均衡器（Direct Form II Transposed），三缓冲无锁系数切换，支持 10 段 GEQ、最多 16 段参数化 PEQ、128 点实时对数频响曲线计算与 AutoEQ 文本导入。
  - `src/audio/SpscRingBuffer.h`：32768 帧（~682 ms）无锁单生产者单消费者环形缓冲，在主设备 A 解码并施加 De-click 后、施加通道 A EQ/音量之前分流纯净 PCM 给副设备 B。
- **V0.4 实体 CD 光驱闭环与抽碟弧形选曲（已落地）**：
  - `src/cd/CdDriveReader.h/.cpp` & `CdDriveMonitor.h/.cpp`：自包含 Win32 WDK ABI 控制码（无需管理员权限直开 `\\.\G:`）、`WM_DEVICECHANGE` 热插拔监测、Enhanced CD `11400` 扇区修正、标准 `libdiscid` 804B MusicBrainz DiscID、2352B `IOCTL_CDROM_RAW_READ` 与 `IOCTL_STORAGE_EJECT_MEDIA` 弹仓。
  - `src/audio/IAudioTrackSource.h` & `src/cd/CdDriveScheduler.h/.cpp` & `CdTrackSource.h/.cpp`：单光驱独占调度 + 播放水线 `< 2000ms` 优先仲裁 + `ISectorTap` 边听边抓扇区实时分流；预读线程 + `PcmResampler44to48` + `SpscStereoRingBuffer<262144>`（~5.46s）无缝接入 `GaplessAudioEngine`（原生享受 0ms 跨轨、De-click、60fps 歌词、双路 EQ 与双人输出）。
  - `src/cd/CdMetadataLookup.h/.cpp` & `CdRipper.h/.cpp`：MusicBrainz 多 Release 智能匹配 + Cover Art Archive 3 级回退下载 + 本地 `<discId>.json` 编辑记忆；一键整碟抓轨 / 边听边抓，经 `ffmpeg` stdin 管道无损封装 FLAC / ALAC (`.m4a`, UTF-8 标签 + 内嵌封面) 或纯 C++ 原生 WAV (`LIST/INFO`) 并自动扫描入库 SQLite。
  - `OpticalDiscArt.qml` / `CdSpineItem.qml` / `AlbumDetailView.qml` / `CdMetadataEditor.qml`：双层解耦反光金属光盘、4 阶段插碟入盒与逆向弹仓动效、Hover 右侧探出 44% 半碟、点击抽碟 + `-58°~+58°` 极坐标弧形滚轮选曲（光盘 `-7°/首` 跟手微转绝不播放自转，3 点钟焦点 `+18px` 突出）及冷门碟多版本/标签拖拽编辑浮层。

### 3.2 多格式歌词引擎与四级异步检索（`src/lyrics/`）
- **解析覆盖**：`LyricParser` 支持 UTF-8/UTF-16/系统编码自动解码；解析标准 `.lrc`（含 `[offset:]`、多时间戳展开、同时间戳双语与罗马音智能合并）、增强逐字 `.elrc`（`<mm:ss.xx>`）以及 Apple Music `.ttml`（`QXmlStreamReader` 解析逐字 `<span>`、`<iTunesMetadata>` 的翻译/罗马音与 `ttm:role="x-translation"/"x-roman"`）；长前奏/长间奏自动插入 `isInterlude` 呼吸占位行。
- **四级短路优先级（全部异步防竞态）**：
  1. 音频同目录本地伴随文件（`.ttml` → `.elrc` → `.lrc`）
  2. 音频内嵌标签歌词（FLAC `SYNCEDLYRICS`/`LYRICS`/`UNSYNCEDLYRICS`，MP3 `USLT`/`TXXX`）
  3. 应用缓存目录（含 24h `.miss` 负缓存，避免纯音乐反复联网）
  4. LRCLIB 异步网络检索（4.5s 超时，`/api/get` 精确匹配失败后降级 `/api/search` 时长择优，命中后通过 `QSaveFile` 原子写盘）
- **单曲时间偏移微调**：针对港台/内地版 CD 前导静音差异，支持沉浸页内 `±0.1s / ±0.5s` 微调并按 `track_id` 持久化至 SQLite `tracks.lyric_offset_ms`。

### 3.3 GPU 动态流光着色器（`shaders/fluid_backdrop.frag`）
- 通过 `qt6_add_shaders` 在构建期交叉编译为包含 HLSL 5.0（Windows D3D11）/ SPIR-V / GLSL 的 `.qsb` 资产。
- 严格遵循 `std140` 16 字节对齐（前两槽为 Qt 内置 `mat4 qt_Matrix` 与 `float qt_Opacity`，后接 `uTime`, `uIntensity`, `uAspect` 凑齐 16B，再接 4 个 `vec4` 封面主色调，禁用 `vec3` 以防 HLSL `cbuffer` 错位）。
- 内置 Domain-Warped 4-Blob 有机光场、Rec.709 亮度安全压顶（`maxSafeLum = 0.20` 保障沉静质感与歌词高对比度）、Interleaved Gradient Noise 防 8-bit 暗部色带以及预乘 Alpha 输出。

### 3.4 3D 物理立体 CD 盒书架数学原理（`CdSpineItem.qml`）
在 Qt Quick 坐标系（X 向右、Y 向下、Z 指向屏幕外/观众）中，绕 Y 轴旋转角 $\theta$ 满足 $z' = -\Delta x \cdot \sin\theta$：
- **正面封面（`188×188`，转轴位于左边缘 `origin.x = 0`，所有像素 $\Delta x > 0$）**：
  - 使用 **正角** $\theta_{\text{cover}} = (1 - t) \cdot 72^\circ$（$t \in [0, 1]$ 为 `openProgress`）。
  - 常态 $t=0$ 时 $z' = -\Delta x \sin 72^\circ < 0$，封面右侧真正向屏幕深处退缩，呈现物理正确的“远小近大”透视，绝不向前翘出或刺穿搁板。
- **左侧书脊（`34×188`，转轴位于右连接棱 `origin.x = 34`，所有像素 $\Delta x < 0$）**：
  - 使用 **负角** $\theta_{\text{spine}} = -t \cdot 76^\circ$。
  - 常态 $t=0$ 时端正面向用户；悬停展开 $t=1$ 时 $z' = -(\Delta x)\sin(-76^\circ) < 0$，书脊左缘同步向屏幕深处旋收，在高清封面左侧留下一道真实的 3D 实体盒厚侧边。
- 书脊与封面在铰链棱 `x = 34` 处 0 像素刚性咬合，配合亚克力左槽纹理、随角度变化的真实光照暗影、底部接触阴影（AO）以及纵深实体搁板，形成完整的立体 CD 书架体验。

### 3.5 去文字极简化与 `CreamButton` 奶油化开交互
- 顶栏、底栏与工具区默认只展示高 DPI 矢量 `SvgIcon`，最大化减少界面常驻文字噪音。
- `CreamButton` 内置 800ms 悬停计时器：快速经过或直接点击立即响应无延迟；持续悬停满 `0.8s` 时，按钮**上缘严格锁定不动**，下缘以 `440ms OutQuint` 曲线柔和向下展开显示说明文本，同时宽度平滑舒展使同组左右按钮自然让位并呈现 `scale: 0.94` 的温柔受压弹性。

---

## 4. 数据库 Schema 与自动迁移约定

SQLite 数据库位于 `%LOCALAPPDATA%\AlbumPlayer\AlbumPlayer\library.sqlite`（启用 `WAL` 与 `foreign_keys`）：
- `albums`：专辑元数据、4 色封面调色板（`accent_color`, `secondary_color`, `highlight_color`, `ambient_color`）、`is_favorite`、`track_count`、`total_duration_ms`。
- `tracks`：曲目元数据、音质（`sample_rate`, `bit_depth`, `codec`）、`is_loved`、`lyric_offset_ms`。
- `playback_state`：键值持久化，存储 `library_folders`、`last_session`（上次播放快照）与 `ui_preferences`（视图模式 `shelf`/`grid`、桌面歌词几何与字号、双语/罗马音开关）。
- **向后兼容原则**：`LibraryDatabase::initialize()` 通过 `PRAGMA table_info(...)` 自动检测并按需 `ALTER TABLE` 增量补列，老版本库升级零数据丢失。

---

## 5. 测试与质量守则

1. **所有纯核心模块必须有零网络依赖的自动化测试**：[tests/CoreSmokeTest.cpp](file:///e:/project_game_study/album-player/tests/CoreSmokeTest.cpp) 当前覆盖元数据解析、4 色取色、SQLite 迁移/持久化、分组模型、多格式歌词解析与间奏插行、Booklet 扫描去重以及无缝音频引擎基础校验。
2. **线程安全红线**：
   - `QSqlDatabase` 仅在创建它的主线程访问；后台扫描与网络解析结果通过 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 回主线程落库。
   - 音频实时回调 `renderAudio()` 严禁堆分配/释放、磁盘 I/O 或阻塞锁（只允许 `std::try_to_lock` 与原子操作）。
3. **打包与运行时零警告核验**：新增 Qt 模块（如 `Qt6::Svg`、`Qt6::Network`）后必须重新执行 `windeployqt`，并在脱离 Qt PATH 且开启 `QT_FORCE_STDERR_LOGGING=1` 的环境下验证零 QML / SVG / Shader 警告与优雅退出。
