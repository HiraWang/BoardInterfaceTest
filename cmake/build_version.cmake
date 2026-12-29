# Writes OUTPUT with the git commit of SOURCE_DIR; run on every build, the file only changes when the commit does.
# Usage: cmake -DSOURCE_DIR=... -DTEMPLATE=... -DOUTPUT=... -P build_version.cmake
set(BT_BUILD_VERSION "unknown")
find_program(BT_GIT git)
if (BT_GIT)
	execute_process(COMMAND ${BT_GIT} describe --always --dirty
		WORKING_DIRECTORY ${SOURCE_DIR}
		RESULT_VARIABLE BT_GIT_RESULT
		OUTPUT_VARIABLE BT_GIT_OUTPUT
		OUTPUT_STRIP_TRAILING_WHITESPACE
		ERROR_QUIET)
	if (BT_GIT_RESULT EQUAL 0)
		set(BT_BUILD_VERSION "${BT_GIT_OUTPUT}")
	endif()
endif()
configure_file(${TEMPLATE} ${OUTPUT} @ONLY)
