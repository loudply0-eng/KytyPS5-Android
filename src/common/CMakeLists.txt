file(GLOB common_src CONFIGURE_DEPENDS
	"*.cpp"
	"logging/*.cpp"
	"platform/*.cpp"
)

file(GLOB_RECURSE common_headers CONFIGURE_DEPENDS "*.h")

# Shared, source-backed PS5 FIH/NAPS/CNT package filesystem used by the
# Kyty archive adapter. Reads remain positional against the original package.
file(GLOB abrj_package_src CONFIGURE_DEPENDS
    "${KYTY_SOURCE_DIR}/abrj/src/*.cpp"
)
file(GLOB abrj_package_headers CONFIGURE_DEPENDS
    "${KYTY_SOURCE_DIR}/abrj/include/abrj/*.hpp"
)
list(APPEND common_src ${abrj_package_src})
list(APPEND common_headers ${abrj_package_headers})

# The Android NDK disables C++ exceptions by default. The read-only PKG
# parser uses exceptions internally for bounded validation; enable them only
# for these isolated package-reader translation units, not the whole emulator.
if(KYTY_ANDROID)
	set_source_files_properties(
		${abrj_package_src}
		"${CMAKE_CURRENT_SOURCE_DIR}/ps5PkgArchive.cpp"
		PROPERTIES COMPILE_OPTIONS "-fexceptions"
	)
endif()


if(KYTY_CLANG_CL)
	set_source_files_properties(${common_src} PROPERTIES COMPILE_FLAGS "-Wno-pragma-pack")
endif()

add_library(common STATIC ${common_src} ${common_headers})

set(localization_dir "${PROJECT_SOURCE_DIR}/assets/localization")
file(GLOB localization_catalogs CONFIGURE_DEPENDS "${localization_dir}/*.json")
set(localization_data "${CMAKE_CURRENT_BINARY_DIR}/localizationData.h")
add_custom_command(
	OUTPUT "${localization_data}"
	COMMAND ${CMAKE_COMMAND} "-DINPUTS=${localization_catalogs}" "-DOUTPUT=${localization_data}"
		-P "${KYTY_SOURCE_DIR}/embed_localization.cmake"
	DEPENDS ${localization_catalogs} "${KYTY_SOURCE_DIR}/embed_localization.cmake"
	COMMENT "Embed notification localization catalogs"
	VERBATIM
)
target_sources(common PRIVATE "${localization_data}")

target_include_directories(common
	PUBLIC
		${KYTY_SOURCE_DIR}
		${KYTY_SOURCE_DIR}/abrj/include
	PRIVATE
		${CMAKE_CURRENT_BINARY_DIR}
		${KYTY_THIRD_PARTY_DIR}/cpuinfo/include
)

if(ANDROID)
	target_link_libraries(common PRIVATE ${CMAKE_DL_LIBS})
endif()

target_link_libraries(common
	PUBLIC
		fmt::fmt
		Tracy::TracyClient
	PRIVATE
		cpuinfo
		kyty_git_version
		spdlog::spdlog
		ZArchive::zarchive
		nlohmann_json::nlohmann_json
)

get_property(inc_headers TARGET common PROPERTY INCLUDE_DIRECTORIES)
set(check_headers ${CMAKE_CURRENT_SOURCE_DIR})

clang_tidy_check(common "" "${check_headers}" "${inc_headers}")
include_what_you_use(common "${inc_headers}")
