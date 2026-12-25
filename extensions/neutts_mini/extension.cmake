# NeuTTS Mini 1: compila libneutts (el motor oficial, con su ggml e ICU) dentro
# del modulo. La primera compilacion descarga el codigo de GitHub.
set(NEUTTS_MINI_COMMIT 508ae30ef672c0c523365d1671fbbd29851ada4d)
include(FetchContent)
if(POLICY CMP0135)
  cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(neutts_mini_src
  URL https://github.com/neuphonic/neutts/archive/${NEUTTS_MINI_COMMIT}.tar.gz
  URL_HASH SHA256=ee4e683985c4013c427dcf4b32611538d73ad4799f0d492751dac5297e020a86
  SOURCE_SUBDIR not-built-from-here)
FetchContent_MakeAvailable(neutts_mini_src)
set(_neutts_root "${neutts_mini_src_SOURCE_DIR}")

# Parche: Gufo ya declara ICU::uc e ICU::i18n del sistema, y entonces libneutts
# no construye su ICU 78.3 (y fallaria por ICU::data). Sus librerias pasan a
# enlazar los targets privados neutts_icu_*, sin los nombres ICU::*. Los
# simbolos de ICU llevan la version y quedan ocultos dentro del modulo.
function(_neutts_mini_patch file from to)
  file(READ "${file}" _text)
  string(FIND "${_text}" "${from}" _at)
  if(_at EQUAL -1)
    string(FIND "${_text}" "# neutts_mini: ${to}" _done)
    if(_done EQUAL -1 AND NOT to STREQUAL "-w")
      message(FATAL_ERROR "neutts_mini: ${file} no longer contains '${from}'")
    endif()
    return()
  endif()
  # La marca va en linea aparte; los cambios dentro de una linea no la llevan.
  if(from MATCHES "^(if|include|target_link_libraries|add_library)")
    string(REPLACE "${from}" "# neutts_mini: ${to}\n${to}" _text "${_text}")
  else()
    string(REPLACE "${from}" "${to}" _text "${_text}")
  endif()
  file(WRITE "${file}" "${_text}")
endfunction()
set(_neutts_normaliser "${_neutts_root}/runtime/cmake/normaliser.cmake")
_neutts_mini_patch("${_neutts_normaliser}"
  "if(NEUTTS_ICU AND NOT NORMALISER_ICU_PREFIX AND NOT ICU_ROOT AND NOT TARGET ICU::uc)"
  "if(TRUE)")
_neutts_mini_patch("${_neutts_normaliser}"
  "include(\${N}/cmake/icu.cmake)"
  "set(NEUTTS_MINI_PRIVATE_ICU TRUE)")
_neutts_mini_patch("${_neutts_normaliser}"
  "target_link_libraries(\${name} PUBLIC ICU::uc ICU::i18n ICU::data)"
  "target_link_libraries(\${name} PUBLIC neutts_icu_in neutts_icu_uc neutts_icu_data)")
set(_neutts_icu "${_neutts_root}/runtime/cmake/icu/CMakeLists.txt")
foreach(_alias "ICU::uc ALIAS neutts_icu_uc" "ICU::i18n ALIAS neutts_icu_in"
    "ICU::data ALIAS neutts_icu_data")
  string(REPLACE "ICU::" "neutts_alias_" _renamed "${_alias}")
  _neutts_mini_patch("${_neutts_icu}" "add_library(${_alias})"
    "add_library(${_renamed})")
endforeach()
# Gufo valida los targets de terceros y no admite $<IF:...> (solo es /utf-8
# para MSVC, y este modulo es de Linux).
_neutts_mini_patch("${_neutts_icu}" "$<IF:$<BOOL:\${MSVC}>,/utf-8,-w>" "-w")

# FORCE: libneutts pide CMake 3.20, donde set(CACHE) pisa variables normales.
set(NEUTTS_CLI OFF CACHE BOOL "" FORCE)
set(NEUTTS_TESTS OFF CACHE BOOL "" FORCE)
set(NEUTTS_SHARED OFF CACHE BOOL "" FORCE)
# Sin telemetria: ni se activa ni hay a donde enviarla.
set(NEUTTS_TELEMETRY_DEFAULT "-1" CACHE STRING "" FORCE)
set(NEUTTS_TELEMETRY_URL "" CACHE STRING "" FORCE)
# Estatico dentro de un .so, y sin exportar sus simbolos.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
gufo_extension_vendor(NAME neutts SOURCE_DIR "${_neutts_root}/runtime")

# --- Voces y datos de texto, incrustados en el modulo ------------------------
set(_gen "${CMAKE_CURRENT_BINARY_DIR}/neutts_mini_generated")
set(_data "${CMAKE_BINARY_DIR}/neutts-data")  # lo crea libneutts al configurar
file(GLOB_RECURSE _data_files RELATIVE "${_data}" "${_data}/*")
file(GLOB _voice_files "${_neutts_root}/neutts/voices/*.mtv")
list(SORT _data_files)
list(SORT _voice_files)

set(_names)
set(_paths)
foreach(_file IN LISTS _data_files)
  list(APPEND _names "${_file}")
  list(APPEND _paths "${_data}/${_file}")
endforeach()
foreach(_file IN LISTS _voice_files)
  get_filename_component(_name "${_file}" NAME)
  list(APPEND _names "voices/${_name}")
  list(APPEND _paths "${_file}")
endforeach()

set(_asm "")
set(_decls "")
set(_rows "")
set(_hashes "")
set(_index 0)
foreach(_name _path IN ZIP_LISTS _names _paths)
  file(SHA256 "${_path}" _hash)
  string(APPEND _hashes "${_name}:${_hash};")
  string(APPEND _asm
    "asm(\".pushsection .rodata\\n\"\n"
    "    \".global neutts_asset_${_index}_begin\\n.hidden neutts_asset_${_index}_begin\\n\"\n"
    "    \".global neutts_asset_${_index}_end\\n.hidden neutts_asset_${_index}_end\\n\"\n"
    "    \"neutts_asset_${_index}_begin:\\n.incbin \\\"${_path}\\\"\\n\"\n"
    "    \"neutts_asset_${_index}_end:\\n.popsection\\n\");\n")
  string(APPEND _decls
    "extern \"C\" const unsigned char neutts_asset_${_index}_begin[];\n"
    "extern \"C\" const unsigned char neutts_asset_${_index}_end[];\n")
  string(APPEND _rows
    "    {\"${_name}\", neutts_asset_${_index}_begin, neutts_asset_${_index}_end},\n")
  math(EXPR _index "${_index} + 1")
endforeach()
string(SHA256 _assets_hash "${_hashes}")
string(SUBSTRING "${_assets_hash}" 0 16 _assets_hash)

file(CONFIGURE OUTPUT "${_gen}/neutts_assets_table.hpp" @ONLY CONTENT
"// Generado por extension.cmake.
#pragma once
@_asm@
@_decls@
namespace neutts_ext {
struct Asset {
  const char* name;
  const unsigned char* begin;
  const unsigned char* end;
};
inline constexpr const char* kAssetsHash = \"@_assets_hash@\";
inline const Asset kAssets[] = {
@_rows@};
}  // namespace neutts_ext
")

file(READ "${_neutts_root}/neutts/voices/voices.json" _voices)
string(JSON _count LENGTH "${_voices}")
math(EXPR _last "${_count} - 1")
set(_rows "")
foreach(_i RANGE ${_last})
  string(JSON _voice MEMBER "${_voices}" ${_i})
  string(JSON _language GET "${_voices}" "${_voice}" language)
  string(JSON _transcript GET "${_voices}" "${_voice}" transcript)
  string(APPEND _rows
    "    {\"${_voice}\", \"${_language}\", R\"neutts(${_transcript})neutts\"},\n")
endforeach()
file(CONFIGURE OUTPUT "${_gen}/neutts_voices.hpp" @ONLY CONTENT
"// Generado por extension.cmake desde neutts/voices/voices.json.
#pragma once
namespace neutts_ext {
struct StockVoiceInfo {
  const char* name;
  const char* language;
  const char* transcript;
};
inline constexpr StockVoiceInfo kStockVoices[] = {
@_rows@};
}  // namespace neutts_ext
")

gufo_extension_target(
  NAME gufo_neutts_mini
  SOURCES src/neutts_mini.cpp src/engine.cpp src/assets.cpp src/text_split.cpp
  LINK_LIBRARIES gufo_ext_runtime gufo_ext_core neutts)

if(TARGET gufo_neutts_mini)
  target_include_directories(gufo_neutts_mini PRIVATE "${_gen}")
endif()

install(FILES "${GUFO_EXTENSION_BUILD_ROOT}/LICENSE"
        DESTINATION share/licenses/gufo/extensions/neutts_mini)
install(FILES "${_neutts_root}/LICENSE"
        DESTINATION share/licenses/gufo/extensions/neutts_mini
        RENAME LICENSE.neutts)
install(FILES "${_neutts_root}/runtime/THIRD_PARTY_NOTICES.md"
        DESTINATION share/licenses/gufo/extensions/neutts_mini)
