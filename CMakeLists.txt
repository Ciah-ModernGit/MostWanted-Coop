cmake_minimum_required(VERSION 3.20)
project(NFSMWCoopCareer VERSION 1.2.0 LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "NFSMWCoopCareer targets Win32 x86 (PE32) only.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "NFSMWCoopCareer MUST be built as 32-bit x86 (sizeof(void*) == 4, got ${CMAKE_SIZEOF_VOID_P}).")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/W3 /EHsc /MP /Zc:__cplusplus /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /DWIN32_LEAN_AND_MEAN)
endif()

set(MINHOOK_SRCS
    extern/minhook/src/buffer.c
    extern/minhook/src/hook.c
    extern/minhook/src/trampoline.c
    extern/minhook/src/hde/hde32.c
)

set(COOP_CORE_SRCS
    src/core/Logger.cpp
    src/core/ConfigurationManager.cpp
    src/core/VersionGuard.cpp
    src/core/HookManager.cpp
    src/core/CrashDiagnostics.cpp
    src/core/ModBootstrap.cpp
    src/player/PlayerContext.cpp
    src/input/InputRouter.cpp
    src/render/CameraManager.cpp
    src/render/SplitScreenRenderer.cpp
    src/world/CareerManager.cpp
    src/world/VehicleManager.cpp
    src/garage/GarageManager.cpp
    src/garage/SplitCarSelect.cpp
    src/garage/SplitCustomizeShop.cpp
    src/gameplay/RaceCoordinator.cpp
    src/gameplay/PursuitCoordinator.cpp
    src/ui/NativeUIManager.cpp
    src/save/SaveManager.cpp
)

add_library(coop_core STATIC ${COOP_CORE_SRCS} ${MINHOOK_SRCS})
target_include_directories(coop_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/extern/minhook/include"
)
target_link_libraries(coop_core PUBLIC kernel32 user32 gdi32 advapi32 shell32 d3d9 dxguid dinput8)

add_library(NFSMWCoopCareer SHARED src/dllmain.cpp)
target_link_libraries(NFSMWCoopCareer PRIVATE coop_core)
set_target_properties(NFSMWCoopCareer PROPERTIES
    PREFIX ""
    OUTPUT_NAME "NFSMWCoopCareer"
    SUFFIX ".asi"
)

add_executable(CoopCoreTests tests/CoopCoreTests.cpp)
target_link_libraries(CoopCoreTests PRIVATE coop_core)
