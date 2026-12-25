# FlowAlbum

纯自用 / 分享级 Windows 原生 C++20 + Qt 6（QML）专辑向音乐播放器 —— **立体 3D CD 柜 + 沉浸歌词厅 + 自研 Biquad 调音台**。

- 产品需求文档：[docs/PRD.md](docs/PRD.md)
- 架构与数据设计：[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- 开发指南与原理解析：[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)

## 当前进度：V0.3 专业音频台 & 品牌美学完成（`v0.3.8-audio-router`）

- **专业多设备 WASAPI 音频路由台**（按 `O` 或点击底栏耳机图标）：支持枚举与一键切换 Windows WASAPI 播放设备（热插拔刷新）、单路 **WASAPI Exclusive 独占直通**（自动回退保护），以及 **双人两副不同耳机同时输出**（基于无锁 SPSC 环形缓冲 + 时钟漂移保护，A/B 通道各自独立音量、延迟补偿与独立 Biquad EQ 预设）。
- **自研 C++20 RBJ Biquad 均衡器**（按 `E` 或点击底栏调音图标）：10 段 GEQ + 最多 16 段参数化 PEQ、128 点实时对数频响曲线、前级防削波 `Preamp`、内置与自定义预设管理、一键粘贴导入 AutoEQ 曲线，双输出开启时支持在面板内直接切换精调通道 A / B。
- **FlowAlbum 原创品牌图标与 5 套主题**：原创 SVG Logo 与 7 尺寸高清 `.ico` 嵌入 `FlowAlbum.exe`；内置极简深炭、圣诞雪夜、万圣暮夜、樱落晨雾、蓝调星海 5 套克制主题与轻量节日氛围。
- **同根同源 3D 物理立体 CD 书脊书架 ↔ 固定尺寸平面封面墙**：35+ 统一纯白 SVG 图标、0.8s 奶油化开按钮 `CreamButton`、无边框融合标题栏、全宽融合底栏（最下方左右留 10% 贯穿进度条）、全屏沉浸逐字/双语/罗马音歌词与桌面真鼠标穿透悬浮小窗、实体内页扫图 Booklet 灯箱。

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
