# libjpeg-turbo, as bb_jpeg: unpacks and shrinks the JPEG pictures of cameras. Downloaded at a fixed version and checked, like
# the libraries in Network.cmake, because the Jetson's Ubuntu 18.04 no longer gets free security updates.
#
# Its build cannot be part of another one, so it runs as a build of its own. Version 3.2 needs GCC 12 to be fast on ARM.
# To update it, change its version and hash here, and watch https://github.com/libjpeg-turbo/libjpeg-turbo/releases
set(jpeg_version 3.1.4.1)
set(jpeg_hash ecae8008e2cc9ade2f2c1bb9d5e6d4fb73e7c433866a056bd82980741571a022)

include(ExternalProject)
enable_language(C)
set(jpeg_dir "${CMAKE_BINARY_DIR}/_jpeg")
message(STATUS "Pictures: libjpeg-turbo ${jpeg_version}")
bb_download("https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/${jpeg_version}/libjpeg-turbo-${jpeg_version}.tar.gz"
	${jpeg_hash} "${jpeg_dir}/libjpeg-turbo-${jpeg_version}.tar.gz")
ExternalProject_Add(bb_jpeg_build
	URL "${jpeg_dir}/libjpeg-turbo-${jpeg_version}.tar.gz"
	URL_HASH SHA256=${jpeg_hash}
	PREFIX "${jpeg_dir}"
	CMAKE_ARGS -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=${CMAKE_C_COMPILER} -DENABLE_SHARED=OFF -DWITH_TOOLS=OFF
		-DWITH_TESTS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON
	BUILD_COMMAND "${CMAKE_COMMAND}" --build <BINARY_DIR> --target turbojpeg-static
	INSTALL_COMMAND ""
	BUILD_BYPRODUCTS <BINARY_DIR>/libturbojpeg.a
	LOG_CONFIGURE ON
	LOG_BUILD ON
	LOG_OUTPUT_ON_FAILURE ON)
ExternalProject_Get_Property(bb_jpeg_build SOURCE_DIR BINARY_DIR)
add_library(bb_jpeg INTERFACE)
target_include_directories(bb_jpeg SYSTEM INTERFACE "${SOURCE_DIR}/src")
target_link_libraries(bb_jpeg INTERFACE "${BINARY_DIR}/libturbojpeg.a")
add_dependencies(bb_jpeg bb_jpeg_build)
