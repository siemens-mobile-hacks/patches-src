cmake_minimum_required(VERSION 3.15)

set(CMAKE_EXPORT_COMPILE_COMMANDS true)
set(CMAKE_TOOLCHAIN_FILE ${CMAKE_CURRENT_SOURCE_DIR}/toolchain.cmake)

project(patch_cx75_helix_decoder LANGUAGES C ASM)

set(CMAKE_C_STANDARD 11)
add_compile_options(-Os -ffunction-sections -fdata-sections)
add_link_options(-Wl,--gc-sections)

# Helix MP3/AAC decoders: lib/codec-helix (https://github.com/siemens-mobile-hacks/codec-helix). HE-AAC v2 with parametric stereo.
set(HELIX_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../lib/codec-helix/src)
file(GLOB HELIX_SOURCES ${HELIX_DIR}/libhelix-mp3/*.c ${HELIX_DIR}/libhelix-mp3/*.S ${HELIX_DIR}/libhelix-aac/*.c ${HELIX_DIR}/libhelix-aac/*.S)
set(HELIX_DEFINITIONS ARM HELIX_AAC_ARMV5E HELIX_AAC_ARM_ASM HELIX_AAC_16BIT_COEFS HELIX_AAC_SBR_LP HELIX_AAC_HUFF_LUT HELIX_MP3_ARM_ASM
	HELIX_MP3_16BIT_COEFS HELIX_FEATURE_AUDIO_CODEC_AAC_PS)
set(HELIX_DSP_DEFINITIONS HELIX_DSP HELIX_MP3_DSP HELIX_AAC_DSP)
set(HELIX_INCLUDES compat ${HELIX_DIR} ${HELIX_DIR}/libhelix-mp3 ${HELIX_DIR}/libhelix-aac)

# DSP programs of both mask ROMs: teak-assembler from https://github.com/siemens-mobile-hacks/teakra
find_program(TEAK_ASSEMBLER teak-assembler REQUIRED)
file(GLOB DSP_ASM ${CMAKE_CURRENT_SOURCE_DIR}/dsp/asm/* ${CMAKE_CURRENT_SOURCE_DIR}/dsp/*_map.h)
add_custom_command(
	OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/dsp_images.c
	COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_dsp.py --asm ${CMAKE_CURRENT_SOURCE_DIR}/dsp/asm --cpp ${CMAKE_C_COMPILER}
		--assembler ${TEAK_ASSEMBLER} ${CMAKE_CURRENT_BINARY_DIR}/dsp_images.c
	DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_dsp.py ${DSP_ASM}
)
set(DSP_SOURCES sacc_dsp.c dsp/link.c dsp/command.c dsp/mp3.c dsp/aac.c dsp/aac_windows.c dsp/sbr.c dsp/qmf.c
	dsp/dequant.c dsp/pack.c dsp/pack.S
	${CMAKE_CURRENT_BINARY_DIR}/dsp_images.c)
set_source_files_properties(${DSP_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2;-marm")

# Helix in two builds: all on the ARM, or with the offload API for the DSP
add_library(helix_arm OBJECT ${HELIX_SOURCES})
add_library(helix_dsp OBJECT ${HELIX_SOURCES})
foreach(helix helix_arm helix_dsp)
	target_compile_options(${helix} PRIVATE -O2 -marm -w)
	target_compile_definitions(${helix} PRIVATE ${HELIX_DEFINITIONS})
	target_include_directories(${helix} PRIVATE ${HELIX_INCLUDES})
endforeach()
target_compile_definitions(helix_dsp PRIVATE ${HELIX_DSP_DEFINITIONS})

# name_CX75vNN: with_dsp ON adds the DSP codecs, OFF decodes on the ARM alone
function(add_helix_patch name phone svn with_dsp)
	set(target ${name}_${phone}v${svn})
	add_executable(${target} string.c helix_memory.c pcm.c pcm_hook.S sacc.c sacc_hook.S shared_ram.S)
	target_include_directories(${target} PRIVATE . dsp ${HELIX_INCLUDES})
	target_compile_definitions(${target} PRIVATE ${HELIX_DEFINITIONS})
	if (with_dsp)
		target_sources(${target} PRIVATE ${DSP_SOURCES} $<TARGET_OBJECTS:helix_dsp>)
		target_compile_definitions(${target} PRIVATE ${HELIX_DSP_DEFINITIONS})
	else()
		target_sources(${target} PRIVATE $<TARGET_OBJECTS:helix_arm>)
	endif()
	target_link_libraries(${target} gcc)
	define_patch(${target} SG ${phone} ${svn})
endfunction()

foreach(svn 13 25)
	add_helix_patch(cx75_helix_decoder_dsp CX75 ${svn} ON)
	add_helix_patch(cx75_helix_decoder CX75 ${svn} OFF)
endforeach()
