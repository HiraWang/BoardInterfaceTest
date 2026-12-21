cmake_minimum_required (VERSION 3.8)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(BoardInterfaceTest CXX)

# The CLI and core library have no Qt dependency.
# Turn this on when the GUI is added (src/gui), it reuses the same bt_core library.
option(BT_BUILD_GUI "Build the Qt GUI (not implemented yet)" OFF)

# ---------------------------------------------------------------------------
# core library: transport / framing / main board API / config / QC runner / mock board
# ---------------------------------------------------------------------------
add_library(bt_core STATIC
	src/core/status.h
	src/core/hex.h
	src/core/hex.cpp
	src/core/transport.h
	src/core/serial_port.h
	src/core/serial_port.cpp
	src/core/protocol.h
	src/core/protocol.cpp
	src/core/frame.h
	src/core/frame.cpp
	src/core/main_board.h
	src/core/main_board.cpp
	src/core/json.h
	src/core/json.cpp
	src/core/test_config.h
	src/core/test_config.cpp
	src/core/qc_runner.h
	src/core/qc_runner.cpp
	src/core/report.h
	src/core/report.cpp
	src/core/xlsx_writer.h
	src/core/xlsx_writer.cpp
	src/core/mock_main_board.h
	src/core/mock_main_board.cpp)

target_include_directories(bt_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

if (MSVC)
	target_compile_options(bt_core PUBLIC /W4 /permissive- /utf-8)
	target_compile_definitions(bt_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
else()
	target_compile_options(bt_core PUBLIC -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# command line tool
# ---------------------------------------------------------------------------
add_executable(boardtest
	src/cli/main.cpp)

target_link_libraries(boardtest PRIVATE bt_core)

# boardtest reads its default config from config/ beside the executable (reports go to report/ there),
# so every build copies the repo's config/ next to it; edit the repo's copy, the one beside the exe is overwritten.
add_custom_target(boardtest_config ALL
	COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/config $<TARGET_FILE_DIR:boardtest>/config
	COMMENT "Copying config/ next to boardtest")
add_dependencies(boardtest_config boardtest)

# ---------------------------------------------------------------------------
# release folder for the QC vendor: cmake --install out/build/x64-release
# -> out/install/x64-release (installDir of the preset): boardtest.exe, the MSVC runtime DLLs, config/
# The runtime stays dynamic (/MD) because the Qt GUI must use it too; the DLLs ship beside the exe.
# ---------------------------------------------------------------------------
install(TARGETS boardtest RUNTIME DESTINATION .)
install(DIRECTORY config/ DESTINATION config)

# The DLLs come from the redist folder vcvars points to (VCToolsRedistDir, the newest one installed).
# A newer runtime runs programs built with an older toolset, so 14.29 builds can use it.
# InstallRequiredSystemLibraries is not used: CMake 3.30 does not know the VS 18 redist (VC145).
if (MSVC)
	if (CMAKE_SIZEOF_VOID_P EQUAL 8)
		set(BT_REDIST_ARCH x64)
	else()
		set(BT_REDIST_ARCH x86)
	endif()
	file(TO_CMAKE_PATH "$ENV{VCToolsRedistDir}" BT_REDIST_DIR)
	file(GLOB BT_RUNTIME_DLLS "${BT_REDIST_DIR}/${BT_REDIST_ARCH}/Microsoft.VC*.CRT/*.dll")
	if (BT_RUNTIME_DLLS)
		install(PROGRAMS ${BT_RUNTIME_DLLS} DESTINATION .)
	else()
		message(WARNING "MSVC runtime DLLs not found (VCToolsRedistDir='$ENV{VCToolsRedistDir}'): "
			"the install folder will need the VC++ 2015-2022 redistributable")
	endif()
endif()

# ---------------------------------------------------------------------------
# GUI (later): same Qt setup as MCUControllerCPP
# ---------------------------------------------------------------------------
if (BT_BUILD_GUI)
	set(CMAKE_AUTOMOC ON)
	set(CMAKE_AUTORCC ON)
	set(CMAKE_AUTOUIC ON)

	set(CMAKE_PREFIX_PATH $ENV{QTDIR})

	find_package(Qt6 COMPONENTS Widgets Core Gui REQUIRED)

	qt_standard_project_setup()

	# qt_add_executable(boardtest_gui src/gui/main.cpp ...)
	# target_link_libraries(boardtest_gui PRIVATE bt_core Qt6::Widgets Qt6::Core Qt6::Gui)
endif()
