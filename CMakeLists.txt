cmake_minimum_required(VERSION 3.19)

project(movespace VERSION 0.3.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(HYPRLAND REQUIRED IMPORTED_TARGET hyprland)

# Hyprland 0.57 moved several internal classes. Select the matching source
# adapter from the version advertised by the headers we are actually using.
if(HYPRLAND_VERSION VERSION_LESS "0.57.0")
    set(MOVESPACE_HYPRLAND_ADAPTER "056")
    set(MOVESPACE_HYPRLAND_DEFINITION MOVESPACE_HYPRLAND_056=1)
else()
    set(MOVESPACE_HYPRLAND_ADAPTER "057")
    set(MOVESPACE_HYPRLAND_DEFINITION MOVESPACE_HYPRLAND_057=1)
endif()
message(STATUS "movespace: building for Hyprland ${HYPRLAND_VERSION} (${MOVESPACE_HYPRLAND_ADAPTER} adapter)")

add_library(movespace MODULE
    src/main.cpp
    src/SwitchContext.cpp
)

target_include_directories(movespace PRIVATE src ${HYPRLAND_INCLUDE_DIRS})
target_compile_definitions(movespace PRIVATE
    MOVESPACE_VERSION="${PROJECT_VERSION}"
    ${MOVESPACE_HYPRLAND_DEFINITION}
)
target_compile_options(movespace PRIVATE
    -Wall
    -Wextra
    -Wno-unused-parameter
    -Wno-missing-field-initializers
)
set_target_properties(movespace PROPERTIES
    PREFIX ""
    OUTPUT_NAME "movespace"
)

if(BUILD_TESTING)
    add_executable(movespace_switch_context_test
        tests/SwitchContextTest.cpp
        src/SwitchContext.cpp
    )
    target_include_directories(movespace_switch_context_test PRIVATE src)
    target_compile_options(movespace_switch_context_test PRIVATE -Wall -Wextra -Wno-unused-parameter)
    add_test(NAME movespace_switch_context_test COMMAND movespace_switch_context_test)
endif()

install(TARGETS movespace
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
