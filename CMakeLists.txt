cmake_minimum_required(VERSION 3.15)
project(IndexPSPAudioEditorCpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

add_library(ipsaudio_core STATIC
  src/pspsnd.cpp
  src/bgm.cpp
  src/notes.cpp
  src/marks.cpp
  src/log.cpp
  src/i18n.cpp
  src/loudness.cpp
  src/embedded.cpp
  src/audio_other.cpp
  src/snd_names.cpp
    src/snd_cues.cpp
  
  )
target_include_directories(ipsaudio_core PUBLIC src)
# The web UI backend listens on 127.0.0.1 and opens native file pickers.
if(WIN32)
  target_link_libraries(ipsaudio_core PUBLIC  comdlg32 shell32)
endif()

# ui_font.cpp is GUI-only (GDI/user32), keep it out of the core library so the
# console build and the tests stay link-clean.
add_library(ipsaudio_ui STATIC src/ui_font.cpp src/audio_out.cpp)
target_include_directories(ipsaudio_ui PUBLIC src)
target_link_libraries(ipsaudio_ui PUBLIC ipsaudio_core gdi32 winmm)

# Prefer the prebuilt decoder that build_mingw.bat / MSVC link in; fall back to the
# staged copy under tools/ so `cmake --build` works from a fresh checkout too.
set(IPSAUDIO_DECODER
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/at3dec.exe"
    CACHE FILEPATH "at3dec.exe to embed as the built-in ATRAC3+ decoder")

if(WIN32 AND EXISTS "${IPSAUDIO_DECODER}")
  enable_language(RC)
  # RCDATA resolves its file name through the resource compiler's include path,
  # so point it at the directory that holds the decoder and keep the .rc generic.
  get_filename_component(_ipsaudio_decoder_dir "${IPSAUDIO_DECODER}" DIRECTORY)
  set(CMAKE_RC_FLAGS "${CMAKE_RC_FLAGS} -I \"${_ipsaudio_decoder_dir}\" -I \"${CMAKE_CURRENT_SOURCE_DIR}/res\"")
  set(IPSAUDIO_EMBED_RES "${CMAKE_CURRENT_SOURCE_DIR}/res/decoder.rc"
                       "${CMAKE_CURRENT_SOURCE_DIR}/res/icon.rc")
else()
  message(WARNING "tools/at3dec.exe not found: the GUI and CLI will build without the "
                  "built-in decoder and preview will require an external ffmpeg/at3tool.")
  set(IPSAUDIO_EMBED_RES "")
endif()

add_executable(indexpspaudio src/main.cpp ${IPSAUDIO_EMBED_RES})
target_link_libraries(indexpspaudio PRIVATE ipsaudio_core)

if(WIN32)
  add_executable(indexpspaudio-gui WIN32 src/gui_win32.cpp ${IPSAUDIO_EMBED_RES})
  target_compile_definitions(indexpspaudio-gui PRIVATE IPSAUDIO_GUI UNICODE _UNICODE)
  target_link_libraries(indexpspaudio-gui PRIVATE ipsaudio_core ipsaudio_ui comctl32 ole32 oleaut32 uuid comdlg32 gdi32 winmm shell32)
endif()

if(WIN32)
  add_executable(gui_smoke tests/gui_smoke.cpp)
  target_compile_definitions(gui_smoke PRIVATE IPSAUDIO_GUI UNICODE _UNICODE)
  target_link_libraries(gui_smoke PRIVATE ipsaudio_core ipsaudio_ui comctl32 ole32 oleaut32 uuid comdlg32 gdi32 winmm shell32)
endif()

enable_testing()
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE ipsaudio_core)
add_test(NAME core COMMAND test_core)

add_executable(bgm_test tests/bgm_test.cpp)
target_link_libraries(bgm_test PRIVATE ipsaudio_core)
add_test(NAME bgm COMMAND bgm_test)