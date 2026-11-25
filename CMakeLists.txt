cmake_minimum_required(VERSION 3.19)

project(movespace VERSION 0.2.2 LANGUAGES CXX)

include(GNUInstallDirs)
include(CTest)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)
pkg_check_modules(HYPRLAND REQUIRED IMPORTED_TARGET hyprland)

add_library(movespace MODULE
    src/main.cpp
    src/SwitchContext.cpp
)

target_include_directories(movespace PRIVATE src ${HYPRLAND_INCLUDE_DIRS})
target_compile_definitions(movespace PRIVATE MOVESPACE_VERSION="${PROJECT_VERSION}")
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
