cmake_minimum_required (VERSION 3.8)

# Without this CMake adds /W3 by default, and cl warns (D9025) when /W4 overrides it. Must be set before project().
if (POLICY CMP0092)
	cmake_policy(SET CMP0092 NEW)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

project(BoardInterfaceTest CXX)

# The CLI and core library have no Qt dependency.
# Turn this on to build the GUI (src/gui) as well, it reuses the same bt_core library.
option(BT_BUILD_GUI "Build the Qt GUI (boardtest_gui)" OFF)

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
	src/core/run_log.h
	src/core/run_log.cpp
	src/core/crc32.h
	src/core/crc32.cpp
	src/core/xlsx_writer.h
	src/core/xlsx_writer.cpp
	src/core/mock_main_board.h
	src/core/mock_main_board.cpp
	src/core/connection.h
	src/core/connection.cpp)

target_include_directories(bt_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

# The debug log names the git commit the program was built from; checked on every build.
set(BT_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
add_custom_target(bt_build_version
	COMMAND ${CMAKE_COMMAND} -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
		-DTEMPLATE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_version.h.in
		-DOUTPUT=${BT_GENERATED_DIR}/build_version.h
		-P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/build_version.cmake
	BYPRODUCTS ${BT_GENERATED_DIR}/build_version.h
	COMMENT "Checking the build version")
add_dependencies(bt_core bt_build_version)
target_include_directories(bt_core PRIVATE ${BT_GENERATED_DIR})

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

# Icon of the programs, made from the CYTESI logo.
set_source_files_properties(resources/cytesi.rc PROPERTIES
	OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/resources/cytesi.ico)
if (WIN32)
	target_sources(boardtest PRIVATE resources/cytesi.rc)
endif()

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
# GUI: QtWidgets, same Qt setup as MCUControllerCPP
# ---------------------------------------------------------------------------
if (BT_BUILD_GUI)
	set(CMAKE_AUTOMOC ON)

	if (DEFINED ENV{QTDIR})
		set(CMAKE_PREFIX_PATH $ENV{QTDIR})
	endif()

	find_package(Qt6 COMPONENTS Widgets Core Gui REQUIRED)

	qt_standard_project_setup()

	qt_add_executable(boardtest_gui WIN32
		src/gui/main.cpp
		src/gui/main_window.h
		src/gui/main_window.cpp
		src/gui/qc_worker.h
		src/gui/qc_worker.cpp
		src/gui/views/command_view.h
		src/gui/views/command_view.cpp
		src/gui/views/confirm_dialog.h
		src/gui/views/confirm_dialog.cpp
		src/gui/views/connection_view.h
		src/gui/views/connection_view.cpp
		src/gui/views/log_view.h
		src/gui/views/log_view.cpp
		src/gui/views/result_banner.h
		src/gui/views/result_banner.cpp
		src/gui/views/test_tree_view.h
		src/gui/views/test_tree_view.cpp
		src/gui/widgets/color.h
		src/gui/widgets/cytesi_button.h
		src/gui/widgets/cytesi_button.cpp
		src/gui/widgets/cytesi_card.h
		src/gui/widgets/cytesi_card.cpp
		src/gui/widgets/cytesi_check_box.h
		src/gui/widgets/cytesi_check_box.cpp
		src/gui/widgets/cytesi_combo_box.h
		src/gui/widgets/cytesi_combo_box.cpp
		src/gui/widgets/cytesi_dialog.h
		src/gui/widgets/cytesi_dialog.cpp
		src/gui/widgets/cytesi_line_edit.h
		src/gui/widgets/cytesi_line_edit.cpp
		src/gui/widgets/cytesi_scroll_bar.h
		src/gui/widgets/cytesi_scroll_bar.cpp
		src/gui/widgets/cytesi_tree.h
		src/gui/widgets/cytesi_tree.cpp)

	target_link_libraries(boardtest_gui PRIVATE bt_core Qt6::Widgets Qt6::Core Qt6::Gui)
	if (WIN32)
		target_sources(boardtest_gui PRIVATE resources/cytesi.rc)
	endif()

	# config/ is copied by boardtest_config, both programs are in the same folder.
	add_dependencies(boardtest_gui boardtest_config)

	# Put the Qt DLLs beside the exe, so it can be started by a double click; the install folder gets them too.
	if (WIN32)
		get_target_property(BT_QMAKE Qt6::qmake IMPORTED_LOCATION)
		get_filename_component(BT_QT_BIN "${BT_QMAKE}" DIRECTORY)
		set(BT_DEPLOY "${BT_QT_BIN}/windeployqt.exe" --no-translations --no-compiler-runtime --no-opengl-sw
			--no-system-d3d-compiler)
		add_custom_command(TARGET boardtest_gui POST_BUILD
			COMMAND ${BT_DEPLOY} --verbose 0 $<TARGET_FILE:boardtest_gui>
			COMMENT "Copying the Qt DLLs next to boardtest_gui")
		install(TARGETS boardtest_gui RUNTIME DESTINATION .)
		install(CODE "execute_process(COMMAND ${BT_DEPLOY} --verbose 0 \"\${CMAKE_INSTALL_PREFIX}/boardtest_gui.exe\"
			COMMAND_ERROR_IS_FATAL ANY)")
	endif()
endif()
