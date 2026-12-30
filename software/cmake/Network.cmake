# What bb-network needs for HTTPS, at fixed versions: Mbed TLS, as the target mbedtls, and the header cpp-httplib, as
# bb_httplib. They are downloaded into the build folder and checked against their SHA-256. The packages of the Jetson's
# Ubuntu 18.04 are not used: they are too old for cpp-httplib and no longer get free security updates.
#
# The JSON library is nlohmann/json (MIT), as bb_json.
#
# To update one, change its version and hash here. Mbed TLS 3.6 is a version with long support; watch its releases for
# security fixes: https://github.com/Mbed-TLS/mbedtls/releases
set(mbedtls_version 3.6.8)
set(mbedtls_hash bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b)
set(httplib_version 0.73.0)
set(httplib_hash e319edbd4013038d77ed4ed682f82f9c143a656da5cd06cd7546495da76a6363)
set(json_version 3.12.0)
set(json_hash aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63)

function(bb_download url hash file)
	if(EXISTS "${file}")
		file(SHA256 "${file}" have)
		if(have STREQUAL hash)
			return()
		endif()
	endif()
	foreach(attempt RANGE 1 3)
		file(DOWNLOAD "${url}" "${file}" STATUS status TLS_VERIFY ON INACTIVITY_TIMEOUT 30)
		file(SHA256 "${file}" have)
		if(have STREQUAL hash)
			return()
		endif()
	endforeach()
	file(REMOVE "${file}")
	message(FATAL_ERROR "could not download ${url}: ${status}")
endfunction()

set(network_dir "${CMAKE_BINARY_DIR}/_network")
message(STATUS "Network: Mbed TLS ${mbedtls_version}, cpp-httplib ${httplib_version}")
set(mbedtls_archive "${network_dir}/mbedtls-${mbedtls_version}.tar.bz2")
bb_download("https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-${mbedtls_version}/mbedtls-${mbedtls_version}.tar.bz2"
	${mbedtls_hash} "${mbedtls_archive}")
bb_download("https://raw.githubusercontent.com/yhirose/cpp-httplib/v${httplib_version}/httplib.h"
	${httplib_hash} "${network_dir}/include/httplib.h")

set(mbedtls_dir "${network_dir}/mbedtls-${mbedtls_version}")
if(NOT EXISTS "${mbedtls_dir}/unpacked")
	# Without its tests, programs and documents.
	set(top "mbedtls-${mbedtls_version}")
	file(ARCHIVE_EXTRACT INPUT "${mbedtls_archive}" DESTINATION "${network_dir}" PATTERNS
		"${top}/CMakeLists.txt" "${top}/LICENSE" "${top}/library/*" "${top}/include/*" "${top}/3rdparty/*" "${top}/cmake/*"
		"${top}/pkgconfig/*" "${top}/scripts/*" "${top}/framework/CMakeLists.txt" "${top}/framework/scripts/*")
	file(TOUCH "${mbedtls_dir}/unpacked")
endif()

# The web server handles connections on several threads, which Mbed TLS has to be told.
file(CONFIGURE OUTPUT "${network_dir}/bb_mbedtls_config.h"
	CONTENT "#define MBEDTLS_THREADING_C\n#define MBEDTLS_THREADING_PTHREAD\n" @ONLY)
set(MBEDTLS_USER_CONFIG_FILE "${network_dir}/bb_mbedtls_config.h" CACHE INTERNAL "")
foreach(option ENABLE_PROGRAMS ENABLE_TESTING MBEDTLS_FATAL_WARNINGS GEN_FILES)
	set(${option} OFF CACHE INTERNAL "")
endforeach()
set(CMAKE_WARN_DEPRECATED OFF)
add_subdirectory("${mbedtls_dir}" "${CMAKE_BINARY_DIR}/mbedtls" EXCLUDE_FROM_ALL)
unset(CMAKE_WARN_DEPRECATED)

add_library(bb_httplib INTERFACE)
target_include_directories(bb_httplib SYSTEM INTERFACE "${network_dir}/include")
# Else it asks before it sends more than 1 KB, and waits a second when a server does not know that question.
target_compile_definitions(bb_httplib INTERFACE CPPHTTPLIB_EXPECT_100_THRESHOLD=0)
target_compile_definitions(bb_httplib INTERFACE CPPHTTPLIB_MBEDTLS_SUPPORT)
target_link_libraries(bb_httplib INTERFACE mbedtls mbedx509 mbedcrypto Threads::Threads)

bb_download("https://raw.githubusercontent.com/nlohmann/json/v${json_version}/single_include/nlohmann/json.hpp"
	${json_hash} "${network_dir}/json/nlohmann/json.hpp")
add_library(bb_json INTERFACE)
target_include_directories(bb_json SYSTEM INTERFACE "${network_dir}/json")
