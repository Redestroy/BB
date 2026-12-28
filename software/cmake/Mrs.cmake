# Makes the MRS targets mrs_core and mrs_algorithms available, at the commit pinned in mrs-files.txt.
#
# Only the files BB needs are downloaded (about 1 MB; an MRS checkout is about 1.3 GB), each checked against its
# SHA-256. To build against a local libmrs instead, set BB_MRS_DIR to its folder (MRSlib/libmrs in a checkout).
# Change the pinned commit with tools/update-mrs.sh.
set(BB_MRS_DIR "" CACHE PATH "Local libmrs folder to use instead of the pinned download")

if(BB_MRS_DIR)
	set(mrs_dir "${BB_MRS_DIR}")
	message(STATUS "MRS: local copy in ${mrs_dir}, not the pinned commit")
else()
	set(manifest "${CMAKE_CURRENT_LIST_DIR}/mrs-files.txt")
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
	file(STRINGS "${manifest}" mrs_lines)
	list(POP_FRONT mrs_lines mrs_commit)
	string(REPLACE "commit " "" mrs_commit "${mrs_commit}")
	set(mrs_dir "${CMAKE_BINARY_DIR}/_mrs/${mrs_commit}")
	set(mrs_url "https://raw.githubusercontent.com/Redestroy/MRS/${mrs_commit}/MRSlib/libmrs")
	message(STATUS "MRS: commit ${mrs_commit}")
	foreach(line IN LISTS mrs_lines)
		string(SUBSTRING "${line}" 0 64 hash)
		string(SUBSTRING "${line}" 65 -1 path)
		set(have "")
		if(EXISTS "${mrs_dir}/${path}")
			file(SHA256 "${mrs_dir}/${path}" have)
		endif()
		if(have STREQUAL hash)
			continue()
		endif()
		foreach(attempt RANGE 1 3)
			file(DOWNLOAD "${mrs_url}/${path}" "${mrs_dir}/${path}" STATUS status TLS_VERIFY ON INACTIVITY_TIMEOUT 30)
			list(GET status 0 code)
			if(code EQUAL 0)
				break()
			endif()
		endforeach()
		file(SHA256 "${mrs_dir}/${path}" have)
		if(NOT code EQUAL 0 OR NOT have STREQUAL hash)
			file(REMOVE "${mrs_dir}/${path}")
			message(FATAL_ERROR "MRS: could not download ${path}: ${status}. "
				"Try again, or set BB_MRS_DIR to a local MRSlib/libmrs folder.")
		endif()
	endforeach()
endif()

add_library(mrs_warnings INTERFACE)  # libmrs expects its top-level CMakeLists.txt to define this
add_subdirectory("${mrs_dir}/core" "${CMAKE_BINARY_DIR}/mrs_core" EXCLUDE_FROM_ALL)
add_subdirectory("${mrs_dir}/algorithms" "${CMAKE_BINARY_DIR}/mrs_algorithms" EXCLUDE_FROM_ALL)

add_library(bb_doctest INTERFACE)
target_include_directories(bb_doctest SYSTEM INTERFACE "${mrs_dir}/tests/third_party")
