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
