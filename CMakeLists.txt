cmake_minimum_required(VERSION 3.25)
project(TrueSync VERSION 1.4.0 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Statisk runtime: inga extra DLL-filer behövs på användarens dator
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

# Spärr: MSVC 14.50 (Visual Studio 2026) och nyare kan inte bygga för Windows 7.
if(MSVC AND MSVC_VERSION GREATER_EQUAL 1950)
    message(FATAL_ERROR "Denna kompilator stöder inte Windows 7. Använd Visual Studio 2022 (toolset v143).")
endif()

if(MSVC)
    add_compile_options(/utf-8)   # källfilerna är UTF-8 (svenska kommentarer)
endif()

if(WIN32)
    add_compile_definitions(_WIN32_WINNT=0x0601 WINVER=0x0601 NOMINMAX _CRT_SECURE_NO_WARNINGS)
    set(TRUESYNC_EDITOR_SOURCES TrueSyncEditor.cpp Manual.h)
    set(TRUESYNC_EDITOR_LIBS gdiplus user32 gdi32 shell32 comdlg32 ole32)
endif()

# --- VST2-pluginet (bara på Windows) ---------------------------------------
if(WIN32)
    add_library(TrueSync MODULE TrueSync.cpp TrueSyncCore.h TrueSyncDSP.h vst2.h ${TRUESYNC_EDITOR_SOURCES})
    set_target_properties(TrueSync PROPERTIES PREFIX "" SUFFIX ".dll")
    target_link_libraries(TrueSync PRIVATE ${TRUESYNC_EDITOR_LIBS})
endif()

# --- Automatiska tester ----------------------------------------------------
enable_testing()

add_executable(TrueSyncTests TrueSyncTests.cpp)
add_test(NAME dsp COMMAND TrueSyncTests)

add_executable(HostTests HostTests.cpp TrueSync.cpp ${TRUESYNC_EDITOR_SOURCES})
target_link_libraries(HostTests PRIVATE ${TRUESYNC_EDITOR_LIBS})
add_test(NAME host COMMAND HostTests)

# Bilder av gränssnittet (Windows): ritas med samma kod som pluginet
if(WIN32)
    add_executable(RenderGui RenderGui.cpp ${TRUESYNC_EDITOR_SOURCES})
    target_link_libraries(RenderGui PRIVATE ${TRUESYNC_EDITOR_LIBS})
endif()

# --- VST3-pluginet (om Steinbergs VST 3 SDK finns, MIT-licens) --------------
set(TRUESYNC_VST3_SDK "" CACHE PATH "Sökväg till Steinbergs VST 3 SDK")
if(TRUESYNC_VST3_SDK)
    set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
    set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
    set(SMTG_USE_STATIC_CRT ON CACHE BOOL "" FORCE)
    set(SMTG_RUN_VST_VALIDATOR ON CACHE BOOL "" FORCE)     # Steinbergs validator körs efter varje bygge
    add_subdirectory(${TRUESYNC_VST3_SDK} ${CMAKE_BINARY_DIR}/vst3sdk)
    set(SDK_ROOT ${TRUESYNC_VST3_SDK})
    set(public_sdk_SOURCE_DIR ${TRUESYNC_VST3_SDK}/public.sdk)

    smtg_add_vst3plugin(TrueSyncVST3
        PACKAGE_NAME "TrueSync"
        SOURCES_LIST
            TrueSyncVST3.cpp TrueSyncCore.h TrueSyncDSP.h
            ${TRUESYNC_VST3_SDK}/public.sdk/source/vst/vstsinglecomponenteffect.cpp
            ${TRUESYNC_VST3_SDK}/public.sdk/source/vst/vstsinglecomponenteffect.h
            ${TRUESYNC_EDITOR_SOURCES})
    target_link_libraries(TrueSyncVST3 PRIVATE sdk ${TRUESYNC_EDITOR_LIBS})
    target_include_directories(TrueSyncVST3 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
endif()
