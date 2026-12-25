# FlowAlbum

纯自用 / 分享级 Windows 原生 C++20 + Qt 6（QML）专辑向音乐播放器 —— **立体 3D CD 柜 + 沉浸歌词厅 + 自研 Biquad 调音台**。

- 产品需求文档：[docs/PRD.md](docs/PRD.md)
- 架构与数据设计：[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- 开发指南与原理解析：[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)

## 当前进度：V0.4 实体 CD 仪式感闭环完成（`v0.4.0-cd`）

- **实体 CD 光驱全链路闭环**：无 UAC 权限直读 Windows 光驱，插碟自动触发「光驱在碟」专属书架位 + **4 阶段光盘滑入入盒动效**；按标准 MusicBrainz DiscID 自动识别专辑/曲目/年份/多发行版本并从 Cover Art Archive 下载高清封面；支持像 CD 机一样 **0 ms 无缝光驱直放**（原生接入双路独立 Biquad EQ 与双人输出）、**一键整碟无损抓轨 / 边听边抓（FLAC / ALAC / WAV）**自动归档入库、冷门碟手动标签与拖拽封面编辑及一键安全弹仓。
- **Hover 探半碟 + 点击抽碟沿光盘弧线滚轮选曲**：书脊/平面悬停右侧探出 44% 精致银灰金属光盘（静止不自转）；点击专辑后光盘向右抽出大半圆，曲目沿光盘右侧弧线按序排布，滚轮平滑滚动（光盘 `-7°/首` 极轻微跟手微转、松手即停）让 3 点钟焦点曲目自动向右突出放大，右上角可一键切传统直列（窄窗自动适配）。
- **专业多设备 WASAPI 音频路由台 & 自研 Biquad EQ**（`O` / `E`）：WASAPI 设备一键切换、单路独占直通、双人两副不同耳机各自独立 10 段 GEQ / 参数化 PEQ（含 AutoEQ 导入）与延迟补偿。
- **FlowAlbum 品牌美学**：原创 SVG/ICO 图标、5 套节日/四季主题（含圣诞雪夜、万圣暮夜、樱落晨雾、蓝调星海）、3D 物理立体 CD 书脊书架 ↔ 固定尺寸平面封面同根同源翻转、0.8s 奶油化开按钮、全屏沉浸逐字/双语/罗马音歌词与桌面真鼠标穿透小窗、实体内页扫图 Booklet 灯箱。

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
