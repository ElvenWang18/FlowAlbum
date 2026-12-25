cmake_minimum_required(VERSION 3.24)
project(FlowAlbum VERSION 0.3.8 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.8 REQUIRED COMPONENTS
    Core
    Gui
    Svg
    Qml
    Quick
    QuickControls2
    Sql
    Concurrent
    Network
    ShaderTools
)

qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(FlowAlbum
    src/main.cpp
    src/core/Types.h
    src/core/MetadataReader.h
    src/core/MetadataReader.cpp
    src/core/ColorExtractor.h
    src/core/ColorExtractor.cpp
    src/core/BookletScanner.h
    src/core/BookletScanner.cpp
    src/core/LibraryDatabase.h
    src/core/LibraryDatabase.cpp
    src/core/LibraryScanner.h
    src/core/LibraryScanner.cpp
    src/audio/SpscRingBuffer.h
    src/audio/BiquadEq.h
    src/audio/BiquadEq.cpp
    src/audio/GaplessAudioEngine.h
    src/audio/GaplessAudioEngine.cpp
    src/lyrics/LyricTypes.h
    src/lyrics/LyricParser.h
    src/lyrics/LyricParser.cpp
    src/lyrics/ILyricProvider.h
    src/lyrics/LrcLibClient.h
    src/lyrics/LrcLibClient.cpp
    src/lyrics/LyricService.h
    src/lyrics/LyricService.cpp
    src/ui/AlbumListModel.h
    src/ui/AlbumListModel.cpp
    src/ui/TrackListModel.h
    src/ui/TrackListModel.cpp
    src/ui/LyricModel.h
    src/ui/LyricModel.cpp
    src/ui/EqController.h
    src/ui/EqController.cpp
    src/ui/AudioOutputController.h
    src/ui/AudioOutputController.cpp
    src/ui/WindowHelper.h
    src/ui/WindowHelper.cpp
    src/ui/AppController.h
    src/ui/AppController.cpp
    assets/flowalbum.rc
)

qt6_add_shaders(FlowAlbum "flowalbum_shaders"
    PREFIX "/shaders"
    BASE "shaders"
    FILES
        shaders/fluid_backdrop.frag
)

qt_add_resources(FlowAlbum "flowalbum_icons"
    PREFIX "/icons"
    BASE "assets/icons"
    FILES
        assets/icons/app-icon.svg
        assets/icons/booklet.svg
        assets/icons/chevron-down.svg
        assets/icons/chevron-left.svg
        assets/icons/chevron-right.svg
        assets/icons/desktop-lyrics.svg
        assets/icons/dual-output.svg
        assets/icons/expand.svg
        assets/icons/filter.svg
        assets/icons/folder-plus.svg
        assets/icons/grid.svg
        assets/icons/heart-filled.svg
        assets/icons/heart-outline.svg
        assets/icons/lock.svg
        assets/icons/lyrics.svg
        assets/icons/music-note.svg
        assets/icons/next.svg
        assets/icons/output-device.svg
        assets/icons/palette.svg
        assets/icons/pause.svg
        assets/icons/play.svg
        assets/icons/prev.svg
        assets/icons/refresh.svg
        assets/icons/search.svg
        assets/icons/shelf.svg
        assets/icons/single-page.svg
        assets/icons/sort.svg
        assets/icons/spread.svg
        assets/icons/star-filled.svg
        assets/icons/star-outline.svg
        assets/icons/tune.svg
        assets/icons/unlock.svg
        assets/icons/volume-high.svg
        assets/icons/volume-low.svg
        assets/icons/volume-mute.svg
        assets/icons/win-close.svg
        assets/icons/win-max.svg
        assets/icons/win-min.svg
        assets/icons/win-restore.svg
)

set_source_files_properties(qml/theme/Theme.qml PROPERTIES
    QT_QML_SINGLETON_TYPE TRUE
)

qt_add_qml_module(FlowAlbum
    URI FlowAlbum
    VERSION 1.0
    QML_FILES
        qml/Main.qml
        qml/theme/Theme.qml
        qml/components/SvgIcon.qml
        qml/components/CreamButton.qml
        qml/components/ThemeAtmosphere.qml
        qml/components/AlbumCard.qml
        qml/components/CdSpineItem.qml
        qml/components/AlbumShelfView.qml
        qml/components/AlbumDetailView.qml
        qml/components/PlayerBar.qml
        qml/components/FluidBackdrop.qml
        qml/components/StyledComboBox.qml
        qml/components/NowPlayingOverlay.qml
        qml/components/DesktopLyricWindow.qml
        qml/components/BookletLightbox.qml
        qml/components/EqPanel.qml
        qml/components/AudioOutputPanel.qml
)

target_include_directories(FlowAlbum PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniaudio
)

target_link_libraries(FlowAlbum PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Svg
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Sql
    Qt6::Concurrent
    Qt6::Network
)

if (WIN32)
    target_link_libraries(FlowAlbum PRIVATE ole32 winmm uuid ksuser user32)
    set_target_properties(FlowAlbum PROPERTIES
        WIN32_EXECUTABLE TRUE
    )
endif()

enable_testing()
add_executable(FlowAlbumTests
    tests/CoreSmokeTest.cpp
    src/core/Types.h
    src/core/MetadataReader.h
    src/core/MetadataReader.cpp
    src/core/ColorExtractor.h
    src/core/ColorExtractor.cpp
    src/core/BookletScanner.h
    src/core/BookletScanner.cpp
    src/core/LibraryDatabase.h
    src/core/LibraryDatabase.cpp
    src/core/LibraryScanner.h
    src/core/LibraryScanner.cpp
    src/audio/SpscRingBuffer.h
    src/audio/BiquadEq.h
    src/audio/BiquadEq.cpp
    src/audio/GaplessAudioEngine.h
    src/audio/GaplessAudioEngine.cpp
    src/lyrics/LyricTypes.h
    src/lyrics/LyricParser.h
    src/lyrics/LyricParser.cpp
    src/ui/AlbumListModel.h
    src/ui/AlbumListModel.cpp
    src/ui/LyricModel.h
    src/ui/LyricModel.cpp
    src/ui/EqController.h
    src/ui/EqController.cpp
    src/ui/AudioOutputController.h
    src/ui/AudioOutputController.cpp
)
target_include_directories(FlowAlbumTests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniaudio
)
target_link_libraries(FlowAlbumTests PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Sql
    Qt6::Concurrent
)
if (WIN32)
    target_link_libraries(FlowAlbumTests PRIVATE ole32 winmm uuid ksuser)
endif()
add_test(NAME CoreSmokeTest COMMAND FlowAlbumTests)
