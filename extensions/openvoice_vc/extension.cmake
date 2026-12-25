# Conversion de voz con el convertidor de tono de OpenVoice V2, ejecutado con
# audio.cpp (ggml). audio.cpp se compila como proyecto externo: trae su propio
# ggml y sentencepiece, cuyos targets chocarian con los de Gufo. La primera
# compilacion descarga unos 120 MB de GitHub.
set(OPENVOICE_VC_COMMIT 410a79d33cbcd3a7caad041299accd5685674911)
include(ExternalProject)
find_package(OpenMP REQUIRED COMPONENTS CXX)
find_package(Threads REQUIRED)

# GPU por Vulkan (AMD, NVIDIA, Intel). OPENVOICE_VC_VULKAN=ON la exige, OFF la
# quita; sin definir, se activa si la maquina que compila tiene el SDK.
set(_want_vulkan "$ENV{OPENVOICE_VC_VULKAN}")
if(_want_vulkan STREQUAL "")
  set(_want_vulkan AUTO)
endif()
set(_vulkan OFF)
if(_want_vulkan STREQUAL "AUTO" OR _want_vulkan)
  find_package(Vulkan QUIET COMPONENTS glslc)
  # Las tres disposiciones de cabeceras que admite ggml-vulkan.
  find_path(OPENVOICE_VC_SPIRV_HEADERS
            NAMES spirv/unified1/spirv.hpp spirv-headers/spirv.hpp spirv.hpp
            HINTS ${Vulkan_INCLUDE_DIRS})
  if(Vulkan_FOUND AND Vulkan_glslc_FOUND AND OPENVOICE_VC_SPIRV_HEADERS)
    set(_vulkan ON)
  elseif(NOT _want_vulkan STREQUAL "AUTO")
    message(FATAL_ERROR "openvoice_vc: OPENVOICE_VC_VULKAN=${_want_vulkan} "
      "needs the Vulkan loader and headers, glslc and SPIRV-Headers")
  endif()
endif()
message(STATUS "openvoice_vc: Vulkan ${_vulkan}")
# audio.cpp vuelve a buscar Vulkan: que use el mismo que se ha encontrado aqui.
set(_vulkan_args)
if(_vulkan)
  set(_vulkan_args
    -DVulkan_INCLUDE_DIR=${Vulkan_INCLUDE_DIR}
    -DVulkan_LIBRARY=${Vulkan_LIBRARY}
    -DVulkan_GLSLC_EXECUTABLE=${Vulkan_GLSLC_EXECUTABLE})
endif()

set(_src "${CMAKE_CURRENT_BINARY_DIR}/audiocpp-src")
set(_bin "${CMAKE_CURRENT_BINARY_DIR}/audiocpp-build")
# El orden es el de enlazado: cada libreria antes de las que usa.
set(_libs
  "${_bin}/bin/libaudiocpp.a"
  "${_bin}/libengine_runtime.a"
  "${_bin}/libcjson_vendor.a"
  "${_bin}/libyaml_vendor.a"
  "${_bin}/external/sentencepiece/src/libsentencepiece.a"
  "${_bin}/ggml/src/libggml.a"
  "${_bin}/ggml/src/libggml-cpu.a"
  "${_bin}/ggml/src/libggml-base.a")
set(_system_libs)
if(_vulkan)
  # Entre libggml (que la registra) y libggml-base (que usa).
  list(FIND _libs "${_bin}/ggml/src/libggml-cpu.a" _at)
  list(INSERT _libs ${_at} "${_bin}/ggml/src/ggml-vulkan/libggml-vulkan.a")
  set(_system_libs "${Vulkan_LIBRARIES}")
endif()

ExternalProject_Add(openvoice_vc_audiocpp
  URL https://codeload.github.com/0xShug0/audio.cpp/tar.gz/${OPENVOICE_VC_COMMIT}
  URL_HASH SHA256=702d4db9f2dfd7bb87e9d1d0841805596c30fe1a035cee2c3f7349602bd49874
  DOWNLOAD_NAME audiocpp-${OPENVOICE_VC_COMMIT}.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SOURCE_DIR "${_src}"
  BINARY_DIR "${_bin}"
  CMAKE_ARGS
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}
    -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON
    -DCMAKE_POLICY_DEFAULT_CMP0063=NEW
    -DCMAKE_CXX_VISIBILITY_PRESET=hidden
    -DCMAKE_C_VISIBILITY_PRESET=hidden
    -DAUDIOCPP_MODEL_SET=custom
    -DAUDIOCPP_MODELS=tone_color_vc
    -DAUDIOCPP_BUILD_C_API=ON
    -DAUDIOCPP_BUILD_C_API_STATIC=ON
    -DAUDIOCPP_DEPLOYMENT_BUILD=ON
    # El modulo debe servir en otra maquina distinta de la que lo compila.
    -DENGINE_ENABLE_NATIVE_CPU=OFF
    -DENGINE_ENABLE_VULKAN=${_vulkan}
    ${_vulkan_args}
  BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --target audiocpp_static
  BUILD_BYPRODUCTS ${_libs}
  INSTALL_COMMAND "")

gufo_extension_target(
  NAME gufo_openvoice_vc
  SOURCES src/openvoice_vc.cpp src/engine.cpp src/audio.cpp
  LINK_LIBRARIES gufo_ext_runtime gufo_ext_core ${_libs} OpenMP::OpenMP_CXX
                 Threads::Threads ${CMAKE_DL_LIBS} ${_system_libs})

if(TARGET gufo_openvoice_vc)
  add_dependencies(gufo_openvoice_vc openvoice_vc_audiocpp)
  # La cabecera C de audio.cpp aparece al descargar el proyecto externo.
  target_include_directories(gufo_openvoice_vc PRIVATE "${_src}/include")
endif()

install(FILES "${GUFO_EXTENSION_BUILD_ROOT}/LICENSE"
        DESTINATION share/licenses/gufo/extensions/openvoice_vc)
