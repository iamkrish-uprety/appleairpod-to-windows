cmake_minimum_required(VERSION 3.20)
project(PodBridge VERSION 1.0.0 LANGUAGES CXX RC)

if(NOT WIN32)
  message(FATAL_ERROR "PodBridge is a Windows application. On other platforms only the parser tests can be built (see tests/).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: a single self-contained .exe, no Visual C++ redistributable needed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(PodBridge WIN32
  src/main.cpp
  src/ble_scanner.cpp
  src/bt_audio.cpp
  src/media.cpp
  src/popup.cpp
  src/settings.cpp
  res/app.rc
  res/app.manifest
)

target_compile_definitions(PodBridge PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)

if(MSVC)
  target_compile_options(PodBridge PRIVATE /W4 /permissive- /utf-8 /EHsc /bigobj
    $<$<CONFIG:Release,MinSizeRel>:/O1 /Gy /Gw /GL>)
  target_link_options(PodBridge PRIVATE
    $<$<CONFIG:Release,MinSizeRel>:/LTCG /OPT:REF /OPT:ICF>)
endif()

target_link_libraries(PodBridge PRIVATE
  windowsapp   # WinRT: Bluetooth LE + media session APIs
  bthprops     # classic Bluetooth device APIs
  setupapi cfgmgr32 dwmapi shell32 user32 gdi32 advapi32)
