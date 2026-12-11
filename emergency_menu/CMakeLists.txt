cmake_minimum_required(VERSION 3.15)

set(CMAKE_EXPORT_COMPILE_COMMANDS true)
set(CMAKE_TOOLCHAIN_FILE ${CMAKE_CURRENT_SOURCE_DIR}/toolchain.cmake)

project(patch_emergency_menu LANGUAGES C ASM)

set(EMERGENCY_STUB "${CMAKE_CURRENT_SOURCE_DIR}/../../pmb887x-emu/bsp/loaders/emergency/build/emergency-stub.bin"
	CACHE FILEPATH "emergency-stub.bin built by pmb887x-emu/bsp/loaders/emergency")
if (NOT EXISTS "${EMERGENCY_STUB}")
	message(FATAL_ERROR "Build pmb887x-emu/bsp/loaders/emergency first or set EMERGENCY_STUB")
endif()

set(BOOTCORE_REFERENCE "${CMAKE_CURRENT_BINARY_DIR}/bootcore-reference.bin")
add_custom_command(
	OUTPUT "${BOOTCORE_REFERENCE}"
	COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/make_reference.py" "${BOOTCORE_REFERENCE}"
	DEPENDS make_reference.py
	VERBATIM
)
add_custom_target(bootcore-reference DEPENDS "${BOOTCORE_REFERENCE}")

add_executable(emergency_menu patch.S)
set_property(TARGET emergency_menu PROPERTY SUFFIX ".elf")
target_compile_definitions(emergency_menu PRIVATE EMERGENCY_STUB="${EMERGENCY_STUB}")
set_source_files_properties(patch.S PROPERTIES OBJECT_DEPENDS "${EMERGENCY_STUB}")
target_link_options(emergency_menu PRIVATE -nostartfiles -Wl,-T,${CMAKE_CURRENT_SOURCE_DIR}/patch.ld)
set_property(TARGET emergency_menu PROPERTY LINK_DEPENDS
	"${CMAKE_CURRENT_SOURCE_DIR}/patch.ld" "${CMAKE_CURRENT_SOURCE_DIR}/header.txt")
add_dependencies(emergency_menu bootcore-reference)
add_custom_command(TARGET emergency_menu POST_BUILD
	COMMAND elf2vkp --section-names --chunk-size 64
		--header-from-file "${CMAKE_CURRENT_SOURCE_DIR}/header.txt"
		-f "${BOOTCORE_REFERENCE}" -i emergency_menu.elf -o emergency_menu.vkp
)
