cmake_minimum_required(VERSION 3.19)

project(WstTJTools VERSION 1.0.0 LANGUAGES C CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "WstTJTools 仅支持在 Windows 上构建")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 与 Qt 官方预编译库保持一致：动态 CRT（/MD）
cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")

# 源码为 UTF-8（含中文）
add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)

# ---------------------------------------------------------------------------
# Qt5：优先使用命令行传入的 Qt5_DIR，其次使用仓库内 .toolchain 下的本地 Qt
# ---------------------------------------------------------------------------
if(NOT Qt5_DIR)
    set(_wst_local_qt "${CMAKE_CURRENT_SOURCE_DIR}/.toolchain/qt/5.15.2/msvc2019/lib/cmake/Qt5")
    if(EXISTS "${_wst_local_qt}/Qt5Config.cmake")
        set(Qt5_DIR "${_wst_local_qt}" CACHE PATH "Qt5 cmake 目录")
    endif()
endif()
find_package(Qt5 5.15 COMPONENTS Widgets REQUIRED)

# ---------------------------------------------------------------------------
# 公共静态库：common / whitelist / auth / sqlite3
# ---------------------------------------------------------------------------
add_library(wsttj_core STATIC
    src/common.cpp
    src/whitelist.cpp
    src/auth.cpp
    third_party/sqlite/sqlite3.c
)
target_include_directories(wsttj_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite"
)
target_compile_definitions(wsttj_core PUBLIC
    UNICODE
    _UNICODE
    WINVER=0x0601
    _WIN32_WINNT=0x0601
)
target_compile_definitions(wsttj_core PRIVATE
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_THREADSAFE=0
    SQLITE_DEFAULT_MEMSTATUS=0
    SQLITE_OMIT_DEPRECATED
)
target_link_libraries(wsttj_core PUBLIC
    ole32 oleaut32 uuid user32 advapi32 shell32 shlwapi
    comdlg32 gdi32 imm32 winmm ws2_32 version userenv
    netapi32 mpr bcrypt
)

# ---------------------------------------------------------------------------
# Qt 图形界面（动态库），由 exe 通过 LoadLibrary 加载
# ---------------------------------------------------------------------------
add_library(WstTJToolsGui SHARED
    src/gui.cpp
    src/ui.cpp
)
target_link_libraries(WstTJToolsGui PRIVATE wsttj_core Qt5::Widgets)
set_target_properties(WstTJToolsGui PROPERTIES OUTPUT_NAME "WstTJToolsGui")

# ---------------------------------------------------------------------------
# 命令行入口 / 启动器（Win32 GUI 子系统）
# ---------------------------------------------------------------------------
add_executable(WstTJTools WIN32
    src/main.cpp
    src/cli.cpp
    src/app.rc
)
target_link_libraries(WstTJTools PRIVATE wsttj_core)

# app.rc 已内嵌 app.manifest，禁止链接器再生成默认 manifest，避免资源重复
if(MSVC)
    target_link_options(WstTJTools PRIVATE /MANIFEST:NO)
endif()

# ---------------------------------------------------------------------------
# 安装与打包
# ---------------------------------------------------------------------------
install(TARGETS WstTJTools WstTJToolsGui
    RUNTIME DESTINATION .
    LIBRARY DESTINATION .
)

# Qt 运行时 DLL
get_target_property(_wst_qt_core Qt5::Core IMPORTED_LOCATION_RELEASE)
if(NOT _wst_qt_core)
    get_target_property(_wst_qt_core Qt5::Core IMPORTED_LOCATION)
endif()
get_filename_component(_wst_qt_bin "${_wst_qt_core}" DIRECTORY)
get_filename_component(_wst_qt_prefix "${_wst_qt_bin}" DIRECTORY)
install(FILES
    "${_wst_qt_bin}/Qt5Core.dll"
    "${_wst_qt_bin}/Qt5Gui.dll"
    "${_wst_qt_bin}/Qt5Widgets.dll"
    DESTINATION .
)
install(FILES "${_wst_qt_prefix}/plugins/platforms/qwindows.dll" DESTINATION platforms)
install(FILES "${_wst_qt_prefix}/plugins/styles/qwindowsvistastyle.dll"
    DESTINATION styles OPTIONAL)

file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/qt.conf" "[Paths]\nPlugins = .\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/qt.conf" DESTINATION .)

# MSVC / UCRT 运行库，保证打包结果可在纯净系统上运行
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ".")
set(CMAKE_INSTALL_UCRT_LIBRARIES TRUE)
include(InstallRequiredSystemLibraries)

set(CPACK_GENERATOR "ZIP")
set(CPACK_PACKAGE_NAME "WstTJTools")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "WstTJTools_win32")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY OFF)
include(CPack)
