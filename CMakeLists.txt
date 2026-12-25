cmake_minimum_required(VERSION 3.24)
project(FlowAlbum VERSION 1.0.0 LANGUAGES CXX)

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

# =============================================================================
# TagLib 2.0.2 (Static build — lossless metadata read & atomic write-back)
# =============================================================================
set(FLOWALBUM_TAGLIB_ENABLED OFF)
set(FLOWALBUM_TAGLIB_INCLUDES "")
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/taglib/CMakeLists.txt")
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_BINDINGS OFF CACHE BOOL "" FORCE)
    set(WITH_ZLIB OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/taglib EXCLUDE_FROM_ALL)
    set(FLOWALBUM_TAGLIB_ENABLED ON)
    set(TAGLIB_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/taglib/taglib")
    set(FLOWALBUM_TAGLIB_INCLUDES
        ${TAGLIB_SRC_DIR}
        ${TAGLIB_SRC_DIR}/toolkit
        ${TAGLIB_SRC_DIR}/asf
        ${TAGLIB_SRC_DIR}/mpeg
        ${TAGLIB_SRC_DIR}/mpeg/id3v2
        ${TAGLIB_SRC_DIR}/mpeg/id3v2/frames
        ${TAGLIB_SRC_DIR}/mpeg/id3v1
        ${TAGLIB_SRC_DIR}/ogg
        ${TAGLIB_SRC_DIR}/ogg/flac
        ${TAGLIB_SRC_DIR}/ogg/vorbis
        ${TAGLIB_SRC_DIR}/ogg/speex
        ${TAGLIB_SRC_DIR}/ogg/opus
        ${TAGLIB_SRC_DIR}/flac
        ${TAGLIB_SRC_DIR}/mpc
        ${TAGLIB_SRC_DIR}/mp4
        ${TAGLIB_SRC_DIR}/ape
        ${TAGLIB_SRC_DIR}/wavpack
        ${TAGLIB_SRC_DIR}/trueaudio
        ${TAGLIB_SRC_DIR}/riff
        ${TAGLIB_SRC_DIR}/riff/aiff
        ${TAGLIB_SRC_DIR}/riff/wav
        ${TAGLIB_SRC_DIR}/dsf
        ${TAGLIB_SRC_DIR}/dsdiff
    )
    message(STATUS "FlowAlbum: TagLib 2.0.2 static build ENABLED")
endif()

# =============================================================================
# FFmpeg 9.1 Shared SDK (In-process universal audio decoding — zero CLI spawn)
# =============================================================================
set(FFMPEG_ROOT "" CACHE PATH "Root directory of FFmpeg shared SDK (contains include/, lib/, bin/)")
if (NOT FFMPEG_ROOT AND DEFINED ENV{FFMPEG_ROOT})
    set(FFMPEG_ROOT "$ENV{FFMPEG_ROOT}")
endif()
if (NOT FFMPEG_ROOT AND WIN32)
    file(GLOB _WINGET_FFMPEG_CANDIDATES
        "$ENV{LOCALAPPDATA}/Microsoft/WinGet/Packages/Gyan.FFmpeg.Shared*/ffmpeg-*-shared"
    )
    list(SORT _WINGET_FFMPEG_CANDIDATES ORDER DESCENDING)
    if (_WINGET_FFMPEG_CANDIDATES)
        list(GET _WINGET_FFMPEG_CANDIDATES 0 FFMPEG_ROOT)
    endif()
endif()

set(FLOWALBUM_FFMPEG_ENABLED OFF)
set(FLOWALBUM_FFMPEG_INCLUDE_DIR "")
set(FLOWALBUM_FFMPEG_LIBS "")
set(FLOWALBUM_FFMPEG_AUDIO_DLLS "")

if (FFMPEG_ROOT AND EXISTS "${FFMPEG_ROOT}/include/libavformat/avformat.h")
    find_library(FFMPEG_AVFORMAT_LIB NAMES avformat PATHS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin" NO_DEFAULT_PATH)
    find_library(FFMPEG_AVCODEC_LIB NAMES avcodec PATHS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin" NO_DEFAULT_PATH)
    find_library(FFMPEG_SWRESAMPLE_LIB NAMES swresample PATHS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin" NO_DEFAULT_PATH)
    find_library(FFMPEG_AVUTIL_LIB NAMES avutil PATHS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/bin" NO_DEFAULT_PATH)

    if (FFMPEG_AVFORMAT_LIB AND FFMPEG_AVCODEC_LIB AND FFMPEG_SWRESAMPLE_LIB AND FFMPEG_AVUTIL_LIB)
        set(FLOWALBUM_FFMPEG_ENABLED ON)
        set(FLOWALBUM_FFMPEG_INCLUDE_DIR "${FFMPEG_ROOT}/include")
        set(FLOWALBUM_FFMPEG_LIBS
            "${FFMPEG_AVFORMAT_LIB}"
            "${FFMPEG_AVCODEC_LIB}"
            "${FFMPEG_SWRESAMPLE_LIB}"
            "${FFMPEG_AVUTIL_LIB}"
        )
        file(GLOB _FF_AVCODEC_DLL "${FFMPEG_ROOT}/bin/avcodec-*.dll")
        file(GLOB _FF_AVFORMAT_DLL "${FFMPEG_ROOT}/bin/avformat-*.dll")
        file(GLOB _FF_SWRESAMPLE_DLL "${FFMPEG_ROOT}/bin/swresample-*.dll")
        file(GLOB _FF_AVUTIL_DLL "${FFMPEG_ROOT}/bin/avutil-*.dll")
        set(FLOWALBUM_FFMPEG_AUDIO_DLLS
            ${_FF_AVCODEC_DLL}
            ${_FF_AVFORMAT_DLL}
            ${_FF_SWRESAMPLE_DLL}
            ${_FF_AVUTIL_DLL}
        )
        message(STATUS "FlowAlbum: FFmpeg in-process SDK ENABLED (${FFMPEG_ROOT})")
    endif()
endif()

qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(FlowAlbum
    src/main.cpp
    src/core/Types.h
    src/core/CueSheetParser.h
    src/core/CueSheetParser.cpp
    src/core/MetadataReader.h
    src/core/MetadataReader.cpp
    src/core/TagWriter.h
    src/core/TagWriter.cpp
    src/core/OnlineMetadataService.h
    src/core/OnlineMetadataService.cpp
    src/core/ColorExtractor.h
    src/core/ColorExtractor.cpp
    src/core/BookletScanner.h
    src/core/BookletScanner.cpp
    src/core/LibraryDatabase.h
    src/core/LibraryDatabase.cpp
    src/core/LibraryScanner.h
    src/core/LibraryScanner.cpp
    src/audio/SpscRingBuffer.h
    src/audio/IAudioTrackSource.h
    src/audio/PcmResampler44to48.h
    src/audio/BiquadEq.h
    src/audio/BiquadEq.cpp
    src/audio/UniversalTrackSource.h
    src/audio/UniversalTrackSource.cpp
    src/audio/GaplessAudioEngine.h
    src/audio/GaplessAudioEngine.cpp
    src/cd/CdTypes.h
    src/cd/CdDriveReader.h
    src/cd/CdDriveReader.cpp
    src/cd/CdDriveMonitor.h
    src/cd/CdDriveMonitor.cpp
    src/cd/CdDriveScheduler.h
    src/cd/CdDriveScheduler.cpp
    src/cd/CdTrackSource.h
    src/cd/CdTrackSource.cpp
    src/cd/CdMetadataLookup.h
    src/cd/CdMetadataLookup.cpp
    src/cd/CdRipper.h
    src/cd/CdRipper.cpp
    src/lyrics/LyricTypes.h
    src/lyrics/TextNormalizer.h
    src/lyrics/TextNormalizer.cpp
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
    src/ui/CdTrackListModel.h
    src/ui/CdTrackListModel.cpp
    src/ui/CdController.h
    src/ui/CdController.cpp
    src/ui/LibraryMetadataController.h
    src/ui/LibraryMetadataController.cpp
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
        shaders/lyric_word_sweep.frag
)

qt_add_resources(FlowAlbum "flowalbum_icons"
    PREFIX "/icons"
    BASE "assets/icons"
    FILES
        assets/icons/app-icon.svg
        assets/icons/arc-list.svg
        assets/icons/booklet.svg
        assets/icons/cd-disc-art.svg
        assets/icons/chevron-down.svg
        assets/icons/chevron-left.svg
        assets/icons/chevron-right.svg
        assets/icons/desktop-lyrics.svg
        assets/icons/disc.svg
        assets/icons/dual-output.svg
        assets/icons/edit-tag.svg
        assets/icons/eject.svg
        assets/icons/expand.svg
        assets/icons/filter.svg
        assets/icons/flat-list.svg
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
        assets/icons/rip.svg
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
        qml/components/RoundedCoverArt.qml
        qml/components/CreamButton.qml
        qml/components/OpticalDiscArt.qml
        qml/components/ThemeAtmosphere.qml
        qml/components/AlbumCard.qml
        qml/components/CdSpineItem.qml
        qml/components/AlbumShelfView.qml
        qml/components/AlbumDetailView.qml
        qml/components/AlbumMetadataEditor.qml
        qml/components/BatchScraperOverlay.qml
        qml/components/CdMetadataEditor.qml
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

if (FLOWALBUM_TAGLIB_ENABLED)
    target_compile_definitions(FlowAlbum PRIVATE FLOWALBUM_HAS_TAGLIB=1 TAGLIB_STATIC)
    target_include_directories(FlowAlbum PRIVATE ${FLOWALBUM_TAGLIB_INCLUDES})
    target_link_libraries(FlowAlbum PRIVATE tag)
endif()

if (FLOWALBUM_FFMPEG_ENABLED)
    target_compile_definitions(FlowAlbum PRIVATE FLOWALBUM_HAS_FFMPEG=1)
    target_include_directories(FlowAlbum PRIVATE ${FLOWALBUM_FFMPEG_INCLUDE_DIR})
    target_link_libraries(FlowAlbum PRIVATE ${FLOWALBUM_FFMPEG_LIBS})
    foreach(_dll ${FLOWALBUM_FFMPEG_AUDIO_DLLS})
        add_custom_command(TARGET FlowAlbum POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_dll}" "$<TARGET_FILE_DIR:FlowAlbum>"
            COMMENT "Copying FFmpeg audio runtime ${_dll}"
        )
    endforeach()
endif()

if (WIN32)
    target_link_libraries(FlowAlbum PRIVATE ole32 winmm uuid ksuser user32 mfplat mfreadwrite mfuuid propsys)
    set_target_properties(FlowAlbum PROPERTIES
        WIN32_EXECUTABLE TRUE
    )
endif()

enable_testing()
add_executable(FlowAlbumTests
    tests/CoreSmokeTest.cpp
    src/core/Types.h
    src/core/CueSheetParser.h
    src/core/CueSheetParser.cpp
    src/core/MetadataReader.h
    src/core/MetadataReader.cpp
    src/core/TagWriter.h
    src/core/TagWriter.cpp
    src/core/OnlineMetadataService.h
    src/core/OnlineMetadataService.cpp
    src/core/ColorExtractor.h
    src/core/ColorExtractor.cpp
    src/core/BookletScanner.h
    src/core/BookletScanner.cpp
    src/core/LibraryDatabase.h
    src/core/LibraryDatabase.cpp
    src/core/LibraryScanner.h
    src/core/LibraryScanner.cpp
    src/audio/SpscRingBuffer.h
    src/audio/IAudioTrackSource.h
    src/audio/PcmResampler44to48.h
    src/audio/BiquadEq.h
    src/audio/BiquadEq.cpp
    src/audio/UniversalTrackSource.h
    src/audio/UniversalTrackSource.cpp
    src/audio/GaplessAudioEngine.h
    src/audio/GaplessAudioEngine.cpp
    src/cd/CdTypes.h
    src/cd/CdDriveReader.h
    src/cd/CdDriveReader.cpp
    src/cd/CdDriveScheduler.h
    src/cd/CdDriveScheduler.cpp
    src/cd/CdTrackSource.h
    src/cd/CdTrackSource.cpp
    src/cd/CdMetadataLookup.h
    src/cd/CdMetadataLookup.cpp
    src/cd/CdRipper.h
    src/cd/CdRipper.cpp
    src/lyrics/LyricTypes.h
    src/lyrics/TextNormalizer.h
    src/lyrics/TextNormalizer.cpp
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
    Qt6::Network
)
if (FLOWALBUM_TAGLIB_ENABLED)
    target_compile_definitions(FlowAlbumTests PRIVATE FLOWALBUM_HAS_TAGLIB=1 TAGLIB_STATIC)
    target_include_directories(FlowAlbumTests PRIVATE ${FLOWALBUM_TAGLIB_INCLUDES})
    target_link_libraries(FlowAlbumTests PRIVATE tag)
endif()
if (FLOWALBUM_FFMPEG_ENABLED)
    target_compile_definitions(FlowAlbumTests PRIVATE FLOWALBUM_HAS_FFMPEG=1)
    target_include_directories(FlowAlbumTests PRIVATE ${FLOWALBUM_FFMPEG_INCLUDE_DIR})
    target_link_libraries(FlowAlbumTests PRIVATE ${FLOWALBUM_FFMPEG_LIBS})
endif()
if (WIN32)
    target_link_libraries(FlowAlbumTests PRIVATE ole32 winmm uuid ksuser mfplat mfreadwrite mfuuid propsys)
endif()
add_test(NAME CoreSmokeTest COMMAND FlowAlbumTests)
