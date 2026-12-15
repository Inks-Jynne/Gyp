cmake_minimum_required(VERSION 3.20)

project(Gyp VERSION 1.0.10 LANGUAGES CXX RC)

if(NOT MSVC)
  message(FATAL_ERROR "Gyp is a Windows-only MSVC project.")
endif()

# The resource script holds Chinese dialog text, so tell RC it is UTF-8.
set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} /c65001")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INCLUDE_CURRENT_DIR OFF)

set(GYP_CORE_SOURCES
  src/core/Model.cpp
  src/core/Store.cpp
  src/core/AppPaths.cpp
)

set(GYP_PLATFORM_SOURCES
  src/platform/ShellLink.cpp
  src/platform/UpdateDownload.cpp
  src/platform/Launcher.cpp
  src/platform/IconLoader.cpp
  src/platform/DropTarget.cpp
  src/platform/Hotkey.cpp
  src/platform/AutoStart.cpp
)

set(GYP_UI_SOURCES
  src/ui/Theme.cpp
  src/ui/BrandMark.cpp
  src/ui/TextFormats.cpp
  src/ui/EditDialogs.cpp
  src/ui/AboutBox.cpp
  src/ui/UpdatePanel.cpp
  src/ui/EditPanels.cpp
  src/ui/SettingsPanel.cpp
  src/ui/ContextMenu.cpp
  src/ui/CategoryPicker.cpp
  src/ui/Sidebar.cpp
  src/ui/Grid.cpp
  src/ui/TrayIcon.cpp
  src/ui/MainWindow.cpp
  src/ui/Dialogs.cpp
)

set(GYP_APP_SOURCES
  src/app/main.cpp
  src/app/DebugLog.cpp
)

set(GYP_ALL_SOURCES
  ${GYP_CORE_SOURCES} ${GYP_PLATFORM_SOURCES} ${GYP_UI_SOURCES} ${GYP_APP_SOURCES}
  src/core/pch.h
  res/app.rc
)

add_executable(Gyp WIN32 ${GYP_ALL_SOURCES})

target_include_directories(Gyp PRIVATE src third_party)

target_compile_definitions(Gyp PRIVATE
  UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
  _CRT_SECURE_NO_WARNINGS
  WINVER=0x0A00 _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000000
  GYP_VERSION_STRING=L"1.0.10"
)

target_compile_options(Gyp PRIVATE /utf-8 /W4 /permissive- /Zc:__cplusplus /Zc:preprocessor /EHsc /GR-)

# Static CRT (/MT) so the release build is a single dependency-free exe.
set_property(TARGET Gyp PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

target_link_libraries(Gyp PRIVATE
  d2d1 dwrite dwmapi windowscodecs shlwapi shell32 ole32 oleaut32 uuid
  user32 gdi32 advapi32 comctl32 uxtheme shcore propsys winmm msimg32
)

set_target_properties(Gyp PROPERTIES
  OUTPUT_NAME "Gyp"
  LINK_FLAGS "/MANIFEST:NO"
  VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:Gyp>"
)

# Size-oriented release settings (N-02).
if(MSVC)
  string(APPEND CMAKE_CXX_FLAGS_RELEASE " /O2 /GL /Gy /Gw /DNDEBUG")
  string(APPEND CMAKE_EXE_LINKER_FLAGS_RELEASE " /LTCG /OPT:REF /OPT:ICF /INCREMENTAL:NO")
  string(APPEND CMAKE_CXX_FLAGS_DEBUG " /Od /RTC1")
endif()

# ---- core unit tests -------------------------------------------------------
add_executable(GypTests
  tests/test_core.cpp
  ${GYP_CORE_SOURCES}
)
target_include_directories(GypTests PRIVATE src third_party)
target_compile_definitions(GypTests PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS WINVER=0x0A00 _WIN32_WINNT=0x0A00)
target_compile_options(GypTests PRIVATE /utf-8 /W4 /permissive- /Zc:__cplusplus /EHsc)
set_property(TARGET GypTests PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
target_link_libraries(GypTests PRIVATE shlwapi shell32 ole32 uuid advapi32)

# ---- CTest ---------------------------------------------------------------
enable_testing()
add_test(NAME GypCore COMMAND GypTests)
set_tests_properties(GypCore PROPERTIES
  PASS_REGULAR_EXPRESSION "0 failure"
  FAIL_REGULAR_EXPRESSION "failure\(s\): [1-9]"
)
