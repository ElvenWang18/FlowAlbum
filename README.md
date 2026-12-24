# FlowAlbum

纯自用 / 分享级 Windows 原生 C++20 + Qt 6（QML）专辑向音乐播放器 —— **立体 3D CD 柜 + 沉浸歌词厅 + 自研 Biquad 调音台**。

- 产品需求文档：[docs/PRD.md](docs/PRD.md)
- 架构与数据设计：[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- 开发指南与原理解析：[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)

## 当前进度：V0.2 极致美学与双形态歌词

- **GPU 动态流光背景**：通过 Qt 6 `ShaderTools` 编译 GLSL 440 四色有机流光片元着色器（`shaders/fluid_backdrop.frag`），配合 24 桶 4 色封面色板提取、防 8-bit 色带抖动及播放/浏览主题色拆离（避免跨专辑串色）。
- **全屏沉浸歌词厅**：左侧静态高清封面（绝不旋转、暂停微缩）与极简播控；右侧大字逐字扫光歌词（60fps 无锁 SeqLock 音频时钟驱动、36% 锚定弹性滚动、防抢滚、间奏三点呼吸、纯音乐自动居中典藏构图、单曲歌词偏移微调 `±0.1s/±0.5s`）；支持 `.ttml` / `.elrc` / `.lrc`、内嵌歌词与异步 LRCLIB 在线匹配缓存，外文支持双语翻译与克制罗马音。
- **桌面悬浮小窗歌词**：独立无边框透明置顶窗口，移出纯净无框（双层锐描边+柔影抗背景干扰），移入浮现磨砂控制条，支持自由拖拽、字号/双语切换与 Win32 真鼠标穿透锁定。
- **实体内页扫图（Booklet）灯箱**：自动发现并指纹去重专辑封底与内页扫图，支持滚轮 1x–4x 缩放、拖拽平移、单页/双页对开与缩略图胶片条。
- **V0.1 核心与精修**：纯专辑墙、0 ms 无缝播放（新增主动停/拖 De-click 微淡化与平滑三次方感知音量）、多碟 `DISC` 分组、单曲红心、偏爱置顶、播放进度记忆与全局窗口快捷键。

## 构建与运行（Windows + Qt 6.8.3 MinGW）

```powershell
$env:PATH = "D:\Qt\Tools\mingw1310_64\bin;D:\Qt\6.8.3\mingw_64\bin;" + $env:PATH
cmake --preset mingw-release
cmake --build --preset mingw-release -j
ctest --test-dir build/mingw-release --output-on-failure
```

直接启动已打包依赖的播放器：
```powershell
.\build\mingw-release\AlbumPlayer.exe
```

## C++ 学习导读（推荐阅读顺序）

1. `src/core/Types.h` —— 领域值对象与强类型 `enum class`
2. `src/core/MetadataReader.cpp` —— 二进制协议解析（FLAC / WAV / ID3v2 字节序与编码处理）
3. `src/core/ColorExtractor.cpp` —— 像素遍历与 HSV/HSL 色相桶聚色算法
4. `src/core/LibraryDatabase.cpp` —— SQLite 持久化、参数化查询与 `QMutex` 保护
5. `src/core/LibraryScanner.cpp` —— 后台线程（`QtConcurrent`）与主线程安全交接（`QMetaObject::invokeMethod`）
6. `src/audio/GaplessAudioEngine.cpp` —— 实时音频回调、`std::atomic`、`try_to_lock` 与解码器延迟回收模式
7. `src/ui/AlbumListModel.cpp` & `src/ui/AppController.cpp` —— Qt `QAbstractListModel` 与 C++ ↔ QML 双向绑定
