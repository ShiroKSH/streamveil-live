cmake_minimum_required(VERSION 3.24)
project(streamveil VERSION 0.2.1 LANGUAGES C CXX)
if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Use a Visual Studio x64 developer prompt")
endif()

set(OBS_ROOT "C:/Program Files/obs-studio" CACHE PATH "OBS Studio installation")
set(SV_DEPS "${CMAKE_SOURCE_DIR}/.deps" CACHE PATH "Extracted SDKs and model files")
set(OBS_INC "${SV_DEPS}/obs-studio-32.1.2/libobs")
set(OBS_BIN "${OBS_ROOT}/bin/64bit")
set(OBS_BETA 0)
set(OBS_RELEASE_CANDIDATE 0)
configure_file("${OBS_INC}/obsconfig.h.in" obsconfig.h)

# Derive an import library from the installed OBS exports. No third-party SDK binaries.
execute_process(COMMAND "${CMAKE_LINKER}" /dump /nologo /exports "${OBS_BIN}/obs.dll"
                OUTPUT_VARIABLE exports COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "[ \t]+[0-9]+[ \t]+[0-9A-F]+[ \t]+[0-9A-F]+[ \t]+[a-zA-Z_][a-zA-Z_0-9]*" symbols "${exports}")
set(def "LIBRARY obs.dll\nEXPORTS\n")
foreach(symbol IN LISTS symbols)
  string(REGEX REPLACE "^.*[ \t]" "" symbol "${symbol}")
  string(STRIP "${symbol}" symbol)
  string(APPEND def "  ${symbol}\n")
endforeach()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/obs.def" "${def}")
execute_process(COMMAND "${CMAKE_AR}" /nologo /machine:x64 /def:obs.def /out:obs.lib
                WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" COMMAND_ERROR_IS_FATAL ANY)
add_library(libobs INTERFACE)
target_link_libraries(libobs INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/obs.lib")
target_include_directories(libobs SYSTEM INTERFACE "${OBS_INC}" "${CMAKE_CURRENT_BINARY_DIR}")
set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
add_compile_options(/utf-8 /W4 /wd4100 /wd4244 /wd4505 /wd4191)
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)

add_library(veil STATIC core/veil.c core/mirror.c core/blood.c core/exposure.c core/privacy.c core/qr.c core/sensitive.c)
target_include_directories(veil PUBLIC core)
add_library(inference STATIC obs/inference.cpp)
target_include_directories(inference PUBLIC obs)
target_include_directories(inference SYSTEM PRIVATE "${SV_DEPS}/ort/build/native/include" "${SV_DEPS}/dml/include")
target_link_libraries(inference PUBLIC veil PRIVATE dxgi)
add_library(streamveil MODULE obs/plugin.cpp)
target_link_libraries(streamveil PRIVATE libobs inference)

set(plugin_dir streamveil)
install(TARGETS streamveil LIBRARY DESTINATION "${plugin_dir}/bin/64bit")
install(FILES obs/veil.effect "${SV_DEPS}/big.onnx" "${SV_DEPS}/mobile.onnx" "${SV_DEPS}/rating.onnx" "${SV_DEPS}/scene.onnx"
              "${SV_DEPS}/hot.onnx" "${SV_DEPS}/blood.onnx" "${SV_DEPS}/text.onnx" "${SV_DEPS}/read.onnx"
        DESTINATION "${plugin_dir}/data")
install(DIRECTORY obs/locale DESTINATION "${plugin_dir}/data")
install(FILES "${SV_DEPS}/ort/runtimes/win-x64/native/onnxruntime.dll"
              "${SV_DEPS}/ort/runtimes/win-x64/native/onnxruntime_providers_shared.dll"
              "${SV_DEPS}/dml/bin/x64-win/DirectML.dll" DESTINATION "${plugin_dir}/data/runtime")
install(FILES "${SV_DEPS}/ort/LICENSE" "${SV_DEPS}/ort/ThirdPartyNotices.txt" DESTINATION "${plugin_dir}/licenses/ONNX")
install(FILES "${SV_DEPS}/dml/LICENSE.txt" "${SV_DEPS}/dml/ThirdPartyNotices.txt" DESTINATION "${plugin_dir}/licenses/DirectML")
install(FILES LICENSE NOTICE.md licenses/Apache-2.0.txt licenses/DeepGHS-MIT.txt licenses/Scene-MIT.txt
        licenses/TorchVision-BSD.txt
        DESTINATION "${plugin_dir}/licenses")

include(CTest)
if(BUILD_TESTING)
  add_executable(probe tests/probe.cpp)
  target_link_libraries(probe PRIVATE inference)
  add_executable(reader tests/reader.cpp)
  target_link_libraries(reader PRIVATE inference)
  add_executable(core_test tests/core.c)
  target_link_libraries(core_test PRIVATE veil)
  add_test(NAME masks COMMAND core_test)
  add_executable(obs_test tests/obs.cpp)
  target_link_libraries(obs_test PRIVATE libobs)
endif()
