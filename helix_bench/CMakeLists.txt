cmake_minimum_required(VERSION 3.15)

set(BSP ${CMAKE_CURRENT_SOURCE_DIR}/../../pmb887x-emu/bsp)
set(CMAKE_TOOLCHAIN_FILE ${BSP}/lib/toolchain.cmake)

project(app LANGUAGES C ASM)

set(PATCH ${CMAKE_CURRENT_SOURCE_DIR}/../cx75_helix_decoder)
set(HELIX ${CMAKE_CURRENT_SOURCE_DIR}/../lib/codec-helix/src)
set(STREAMS_DIR ${CMAKE_CURRENT_SOURCE_DIR}/data CACHE PATH
	"directory with mp3_128.mp3, mp3_320.mp3, aac_lc.aac, he_aac.aac and he_aac_v2.aac")

execute_process(COMMAND perl -I${BSP}/unit/dsp ${CMAKE_CURRENT_SOURCE_DIR}/harness.pl
	${CMAKE_CURRENT_SOURCE_DIR}/harness.asm ${CMAKE_BINARY_DIR}/harness.inc DSP_HARNESS COMMAND_ERROR_IS_FATAL ANY)
file(GLOB DSP_ASM ${PATCH}/dsp/asm/* ${PATCH}/dsp/*_map.h)
add_custom_command(
	OUTPUT ${CMAKE_BINARY_DIR}/dsp_images.c
	COMMAND python3 ${PATCH}/tools/build_dsp.py --asm ${PATCH}/dsp/asm ${CMAKE_BINARY_DIR}/dsp_images.c
	DEPENDS ${PATCH}/tools/build_dsp.py ${DSP_ASM}
)

file(GLOB HELIX_SOURCES ${HELIX}/libhelix-mp3/*.c ${HELIX}/libhelix-mp3/*.S
	${HELIX}/libhelix-aac/*.c ${HELIX}/libhelix-aac/*.S)
set(HELIX_OPTIONS -O2 -marm -DARM -w
	-DHELIX_AAC_ARMV5E -DHELIX_AAC_ARM_ASM -DHELIX_AAC_16BIT_COEFS -DHELIX_AAC_SBR_LP -DHELIX_AAC_HUFF_LUT
	-DHELIX_MP3_ARM_ASM -DHELIX_MP3_16BIT_COEFS -DHELIX_MP3_DSP -DHELIX_AAC_DSP -DHELIX_FEATURE_AUDIO_CODEC_AAC_PS)
set_source_files_properties(${HELIX_SOURCES} PROPERTIES COMPILE_OPTIONS "${HELIX_OPTIONS}")
set_source_files_properties(streams.S PROPERTIES COMPILE_OPTIONS "-Wa,-I${STREAMS_DIR}")

set(PATCH_DSP
	${PATCH}/dsp/link.c ${PATCH}/dsp/command.c ${PATCH}/dsp/mp3.c ${PATCH}/dsp/aac.c ${PATCH}/dsp/aac_windows.c
	${PATCH}/dsp/sbr.c ${PATCH}/dsp/qmf.c ${PATCH}/dsp/dequant.c ${PATCH}/dsp/pack.c ${PATCH}/dsp/pack.S
	${PATCH}/shared_ram.S ${PATCH}/sacc_dsp.c ${CMAKE_BINARY_DIR}/dsp_images.c)
set_source_files_properties(${PATCH_DSP} PROPERTIES COMPILE_OPTIONS "-marm")

add_executable(app main.c streams.S ${PATCH_DSP} ${HELIX_SOURCES} ${BSP}/unit/dsp/dsp-hw.c)
target_compile_definitions(app PRIVATE HELIX_DSP HELIX_MP3_DSP HELIX_AAC_DSP HELIX_FEATURE_AUDIO_CODEC_AAC_PS)
target_include_directories(app PRIVATE ${CMAKE_BINARY_DIR} ${PATCH} ${PATCH}/dsp ${PATCH}/compat ${BSP}/unit ${HELIX}
	${HELIX}/libhelix-mp3 ${HELIX}/libhelix-aac)
target_compile_options(app PUBLIC -O2)
target_bsp_setup(app BOARD "${BOARD}" BOOT extram)
target_link_libraries(app PRIVATE pmb887x)
