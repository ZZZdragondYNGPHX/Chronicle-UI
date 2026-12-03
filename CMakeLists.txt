cmake_minimum_required(VERSION 3.20)
project(modern_ui LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(DFHACK_SOURCE_DIR "${CMAKE_SOURCE_DIR}/reference/dfhack" CACHE PATH "Matching DFHack source and generated structures")
if(WIN32)
    # DFHack 53.17-r1 decodes MSVC's virtual-member-pointer thunks. clang-cl
    # emits a different sequence: static interpose constructors abort at load.
    if(NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        message(FATAL_ERROR "DFHack 53.17-r1 Windows interposes require the MSVC compiler. Use a native x64 Visual Studio 2022 build; clang-cl produces incompatible virtual-method thunks.")
    endif()
    set(MODERN_UI_DEFAULT_RUNTIME "C:/Program Files (x86)/Steam/steamapps/common/Dwarf Fortress/hack")
    set(MODERN_UI_PLUGIN_SUFFIX ".plug.dll")
    # Keep artifacts beside the generated ini with single/multi-config generators.
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
    foreach(config DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}")
        set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${config} "${CMAKE_BINARY_DIR}")
    endforeach()
    set(MODERN_UI_SHIM_PATH "hack/dfhooks_chronicle_ui.dll")
    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "Windows builds require x64")
    endif()
else()
    set(MODERN_UI_DEFAULT_RUNTIME "$ENV{HOME}/.local/share/Steam/steamapps/common/DFHack/hack")
    set(MODERN_UI_PLUGIN_SUFFIX ".plug.so")
    set(MODERN_UI_SHIM_PATH "hack/libdfhooks_chronicle_ui.so")
endif()
set(DFHACK_RUNTIME_DIR "${MODERN_UI_DEFAULT_RUNTIME}" CACHE PATH "Installed DFHack hack directory (read only)")
set(MODERN_UI_RUNTIME_DLL_DIRS "" CACHE STRING "Additional native DLL directories, e.g. the Dwarf Fortress game root")
set(MODERN_UI_DLL_ARGS)
foreach(directory IN LISTS MODERN_UI_RUNTIME_DLL_DIRS)
    list(APPEND MODERN_UI_DLL_ARGS --dll-dir "${directory}")
endforeach()
option(MODERN_UI_VERIFY_RUNTIME_ABI "Verify installed DFHack metadata at configure time (disable only for cross compilation)" ON)
if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    set(MODERN_UI_WARNINGS /W4 /utf-8 /vmg /vmm)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
        # SDL 2.32's fallback redeclares a builtin on recent clang-cl.
        add_compile_definitions(__PRFCHWINTRIN_H)
        # Upstream ImGui passes an intentionally unused address with length 0.
        set_source_files_properties(third_party/imgui/imgui_widgets.cpp PROPERTIES
            COMPILE_OPTIONS "-Wno-uninitialized-const-pointer")
        set_source_files_properties(third_party/imgui/misc/freetype/imgui_freetype.cpp PROPERTIES
            COMPILE_OPTIONS "-Wno-unused-function")
    endif()
else()
    set(MODERN_UI_WARNINGS -Wall -Wextra)
endif()
set(MODERN_UI_DFHACK_VERSION "53.17-r1" CACHE STRING "Target DFHack version")
set(MODERN_UI_DFHACK_DESCRIPTION "53.17-r1-0-g3bc63a22" CACHE STRING "Target DFHack build")
set(MODERN_UI_DFHACK_ABI "2" CACHE STRING "Target runtime ABI (autobutcher plugin export)")
if(NOT EXISTS "${DFHACK_SOURCE_DIR}/library/include/df/world.h")
    message(FATAL_ERROR "Generate DF headers first: scripts/generate_df_headers.sh")
endif()
if(WIN32)
    add_library(Threads::Threads INTERFACE IMPORTED)
else()
    find_package(Threads REQUIRED)
endif()
if(NOT CMAKE_CROSSCOMPILING)
    find_package(fmt CONFIG QUIET)
endif()
if(NOT TARGET fmt::fmt-header-only)
    find_path(MODERN_UI_FMT_INCLUDE_DIR fmt/format.h REQUIRED)
    add_library(modern_ui_fmt INTERFACE)
    target_include_directories(modern_ui_fmt SYSTEM INTERFACE "${MODERN_UI_FMT_INCLUDE_DIR}")
    target_compile_definitions(modern_ui_fmt INTERFACE FMT_HEADER_ONLY)
    add_library(fmt::fmt-header-only ALIAS modern_ui_fmt)
endif()
find_package(SDL2 REQUIRED)
find_package(Freetype REQUIRED)
find_library(DFHACK_LIBRARY NAMES dfhack PATHS "${DFHACK_RUNTIME_DIR}" NO_DEFAULT_PATH REQUIRED)
find_library(DFHACK_LUA_LIBRARY NAMES lua53 PATHS "${DFHACK_RUNTIME_DIR}" NO_DEFAULT_PATH REQUIRED)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
if(MODERN_UI_VERIFY_RUNTIME_ABI)
if(CMAKE_CROSSCOMPILING AND WIN32)
    set(MODERN_UI_ABI_INSPECTION --inspect-pe)
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/verify_plugin_abi.py"
    ${MODERN_UI_ABI_INSPECTION} ${MODERN_UI_DLL_ARGS} --runtime-dir "${DFHACK_RUNTIME_DIR}" --expected "${MODERN_UI_DFHACK_ABI}"
    --version "${MODERN_UI_DFHACK_VERSION}" --description "${MODERN_UI_DFHACK_DESCRIPTION}"
    "${DFHACK_RUNTIME_DIR}/plugins/autobutcher${MODERN_UI_PLUGIN_SUFFIX}"
    RESULT_VARIABLE ABI_CHECK_RESULT OUTPUT_VARIABLE ABI_CHECK_OUTPUT ERROR_VARIABLE ABI_CHECK_ERROR)
if(NOT ABI_CHECK_RESULT EQUAL 0)
    message(FATAL_ERROR "Installed DFHack ABI verification failed: ${ABI_CHECK_OUTPUT}${ABI_CHECK_ERROR}")
endif()
message(STATUS "${ABI_CHECK_OUTPUT}")
endif()

add_library(dfhooks_chronicle_ui SHARED src/shim/dfhooks_chronicle_ui.cpp)
target_link_libraries(dfhooks_chronicle_ui PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
target_compile_options(dfhooks_chronicle_ui PRIVATE ${MODERN_UI_WARNINGS})
if(WIN32)
    set_target_properties(dfhooks_chronicle_ui PROPERTIES PREFIX "")
endif()
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/dfhooks_chronicle_ui.ini" CONTENT "${MODERN_UI_SHIM_PATH}\n")

set(MODERN_UI_IMGUI_SOURCES
    third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_sdl2.cpp
    third_party/imgui/backends/imgui_impl_sdlrenderer2.cpp
    third_party/imgui/misc/freetype/imgui_freetype.cpp)
set(MODERN_UI_LODEPNG_SOURCE "${DFHACK_SOURCE_DIR}/depends/lodepng/lodepng.cpp")
if(MSVC)
    set_source_files_properties("${MODERN_UI_LODEPNG_SOURCE}" PROPERTIES COMPILE_OPTIONS /W0)
else()
    set_source_files_properties("${MODERN_UI_LODEPNG_SOURCE}" PROPERTIES COMPILE_OPTIONS -w)
endif()
add_library(modern_ui_imgui STATIC ${MODERN_UI_IMGUI_SOURCES} "${MODERN_UI_LODEPNG_SOURCE}")
target_include_directories(modern_ui_imgui PUBLIC third_party/imgui third_party/imgui/backends third_party/imgui/misc/freetype
    "${DFHACK_SOURCE_DIR}/depends/lodepng")
target_compile_definitions(modern_ui_imgui PUBLIC IMGUI_ENABLE_FREETYPE)
target_link_libraries(modern_ui_imgui PUBLIC SDL2::SDL2 Freetype::Freetype)
target_compile_options(modern_ui_imgui PRIVATE ${MODERN_UI_WARNINGS})

file(GLOB BACKEND_SOURCES CONFIGURE_DEPENDS src/bridge/*.cpp src/sim/*.cpp src/config/*.cpp)
list(REMOVE_ITEM BACKEND_SOURCES "${CMAKE_SOURCE_DIR}/src/bridge/linux_glibc_compat.cpp")
add_library(modern_ui_backend STATIC ${BACKEND_SOURCES} src/plugin.cpp)
target_include_directories(modern_ui_backend PUBLIC include src)
target_include_directories(modern_ui_backend PRIVATE "${DFHACK_SOURCE_DIR}/depends/lodepng")
target_include_directories(modern_ui_backend SYSTEM PUBLIC "${DFHACK_SOURCE_DIR}/library/include" "${DFHACK_SOURCE_DIR}/depends/lua/include")
if(WIN32)
    target_compile_definitions(modern_ui_backend PUBLIC WIN32_BUILD NOMINMAX)
else()
    target_compile_definitions(modern_ui_backend PUBLIC LINUX_BUILD)
endif()
target_compile_definitions(modern_ui_backend PUBLIC USE_FMTLIB
    MODERN_UI_DFHACK_VERSION="${MODERN_UI_DFHACK_VERSION}"
    MODERN_UI_DFHACK_DESCRIPTION="${MODERN_UI_DFHACK_DESCRIPTION}"
    MODERN_UI_DFHACK_ABI=${MODERN_UI_DFHACK_ABI})
target_link_libraries(modern_ui_backend PUBLIC fmt::fmt-header-only SDL2::SDL2 Threads::Threads ${CMAKE_DL_LIBS})
target_compile_options(modern_ui_backend PRIVATE ${MODERN_UI_WARNINGS})

if(EXISTS "${CMAKE_SOURCE_DIR}/src/ui/ui_frontend.cpp")
    file(GLOB FRONTEND_SOURCES CONFIGURE_DEPENDS src/ui/*.cpp)
    # plugin_init must be present even though DFHack discovers it via dlsym.
    add_library(chronicle-ui MODULE ${FRONTEND_SOURCES})
    if(MSVC)
        target_link_libraries(chronicle-ui PRIVATE modern_ui_backend)
        target_link_options(chronicle-ui PRIVATE "/WHOLEARCHIVE:$<TARGET_FILE:modern_ui_backend>")
    else()
        target_link_libraries(chronicle-ui PRIVATE -Wl,--whole-archive modern_ui_backend -Wl,--no-whole-archive)
    endif()
    target_link_libraries(chronicle-ui PRIVATE
        modern_ui_imgui "${DFHACK_LIBRARY}" "${DFHACK_LUA_LIBRARY}" fmt::fmt-header-only SDL2::SDL2 Freetype::Freetype)
    target_compile_options(chronicle-ui PRIVATE ${MODERN_UI_WARNINGS})
    if(UNIX AND NOT APPLE)
        target_sources(chronicle-ui PRIVATE src/bridge/linux_glibc_compat.cpp)
        foreach(symbol acosf atan2f sqrtf fmodf hypotf __isoc23_sscanf __isoc23_strtol dlopen dlsym dlclose
                _ZSt21ios_base_library_initv
                _ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE15_M_replace_coldEPcmPKcmm
                __cxa_call_terminate)
            target_link_options(chronicle-ui PRIVATE "-Wl,--wrap=${symbol}")
        endforeach()
        target_link_libraries(chronicle-ui PRIVATE dl)
    endif()
    if(NOT MSVC)
        target_link_options(chronicle-ui PRIVATE -Wl,--no-undefined)
    endif()
    set_target_properties(chronicle-ui PROPERTIES PREFIX "" SUFFIX "${MODERN_UI_PLUGIN_SUFFIX}")
    if(NOT WIN32)
        set_target_properties(chronicle-ui PROPERTIES
            BUILD_RPATH "${DFHACK_RUNTIME_DIR}" INSTALL_RPATH "$ORIGIN/.." BUILD_WITH_INSTALL_RPATH TRUE)
    endif()
    install(TARGETS chronicle-ui RUNTIME DESTINATION hack/plugins LIBRARY DESTINATION hack/plugins)
    if(WIN32 AND NOT CMAKE_CROSSCOMPILING)
        add_custom_command(TARGET chronicle-ui POST_BUILD
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_SOURCE_DIR}/scripts/verify_plugin_abi.py"
                --runtime-dir "${DFHACK_RUNTIME_DIR}" ${MODERN_UI_DLL_ARGS}
                --expected "${MODERN_UI_DFHACK_ABI}" --version "${MODERN_UI_DFHACK_VERSION}"
                --description "${MODERN_UI_DFHACK_DESCRIPTION}" "$<TARGET_FILE:chronicle-ui>"
            COMMENT "Loading Windows DLL constructors against the installed DFHack runtime"
            VERBATIM)
    endif()
endif()
install(TARGETS dfhooks_chronicle_ui RUNTIME DESTINATION hack LIBRARY DESTINATION hack)
if(NOT WIN32)
install(CODE "file(REMOVE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/libdfhooks_chronicle_ui.so\")")
endif()
install(FILES "${CMAKE_BINARY_DIR}/dfhooks_chronicle_ui.ini" DESTINATION .)
if(EXISTS "${CMAKE_SOURCE_DIR}/data/i18n/zh_CN_glossary.json")
    install(FILES data/i18n/zh_CN_glossary.json DESTINATION data/chronicle-ui/i18n)
endif()

foreach(asset ui_atlas.png ui_atlas.json title_hero.png)
    if(EXISTS "${CMAKE_SOURCE_DIR}/data/assets/${asset}")
        install(FILES "${CMAKE_SOURCE_DIR}/data/assets/${asset}" DESTINATION data/chronicle-ui/assets)
    endif()
endforeach()
install(FILES
    "${CMAKE_SOURCE_DIR}/data/assets/buildings_atlas.png"
    "${CMAKE_SOURCE_DIR}/data/assets/buildings_atlas.json"
    "${CMAKE_SOURCE_DIR}/data/assets/portraits_atlas.png"
    "${CMAKE_SOURCE_DIR}/data/assets/portraits_atlas.json"
    "${CMAKE_SOURCE_DIR}/data/assets/items_zones_atlas.png"
    "${CMAKE_SOURCE_DIR}/data/assets/items_zones_atlas.json"
    DESTINATION data/chronicle-ui/assets
    OPTIONAL)

# Pure value boundaries run without launching the game or touching Steam files.
include(CTest)
if(BUILD_TESTING)
    add_executable(modern_ui_value_tests tests/backend_value_tests.cpp
        src/config/config_store.cpp src/bridge/viewport_projector.cpp)
    target_include_directories(modern_ui_value_tests PRIVATE include src)
    target_compile_options(modern_ui_value_tests PRIVATE ${MODERN_UI_WARNINGS})
    target_link_libraries(modern_ui_value_tests PRIVATE dfhooks_chronicle_ui)
    if(WIN32)
        target_compile_definitions(modern_ui_value_tests PRIVATE MODERN_UI_SHIM_CONSUMER NOMINMAX)
    endif()
    add_test(NAME modern_ui_values COMMAND modern_ui_value_tests)
    add_executable(modern_ui_frontend_tests tests/frontend_regression_tests.cpp ${FRONTEND_SOURCES} ${MODERN_UI_IMGUI_SOURCES})
    target_include_directories(modern_ui_frontend_tests PRIVATE include src
        third_party/imgui third_party/imgui/backends third_party/imgui/misc/freetype)
    target_compile_definitions(modern_ui_frontend_tests PRIVATE SDL_MAIN_HANDLED IMGUI_ENABLE_FREETYPE MODERN_UI_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
    target_compile_options(modern_ui_frontend_tests PRIVATE ${MODERN_UI_WARNINGS})
    if(MSVC)
        target_compile_options(modern_ui_frontend_tests PRIVATE /UNDEBUG)
    else()
        target_compile_options(modern_ui_frontend_tests PRIVATE -UNDEBUG)
    endif()
    target_link_libraries(modern_ui_frontend_tests PRIVATE modern_ui_imgui)
    add_test(NAME modern_ui_frontend_tests COMMAND modern_ui_frontend_tests)
    set_tests_properties(modern_ui_frontend_tests PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy" TIMEOUT 60)
endif()
