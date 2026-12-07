cmake_minimum_required(VERSION 3.15)
project(IndexPSPSNDEditorCpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_library(ipsnd_core STATIC src/pspsnd.cpp src/log.cpp src/i18n.cpp)
target_include_directories(ipsnd_core PUBLIC src)

# ui_font.cpp is GUI-only (GDI/user32), keep it out of the core library so the
# console build and the tests stay link-clean.
add_library(ipsnd_ui STATIC src/ui_font.cpp)
target_include_directories(ipsnd_ui PUBLIC src)
target_link_libraries(ipsnd_ui PUBLIC ipsnd_core gdi32)

add_executable(indexpspsnd src/main.cpp)
target_link_libraries(indexpspsnd PRIVATE ipsnd_core)

if(WIN32)
  add_executable(indexpspsnd-gui WIN32 src/gui_win32.cpp)
  target_compile_definitions(indexpspsnd-gui PRIVATE IPSND_GUI UNICODE _UNICODE)
  target_link_libraries(indexpspsnd-gui PRIVATE ipsnd_core ipsnd_ui comctl32 ole32 comdlg32 gdi32 winmm)
endif()

if(WIN32)
  add_executable(gui_smoke tests/gui_smoke.cpp)
  target_compile_definitions(gui_smoke PRIVATE IPSND_GUI UNICODE _UNICODE)
  target_link_libraries(gui_smoke PRIVATE ipsnd_core ipsnd_ui comctl32 ole32 comdlg32 gdi32 winmm)
endif()

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE ipsnd_core)
add_test(NAME core COMMAND test_core)
