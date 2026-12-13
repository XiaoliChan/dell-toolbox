cmake_minimum_required(VERSION 3.24)

project(dell-toolbox
    VERSION 1.1.4
    DESCRIPTION "Open-source Dell toolbox: thermal control, power management"
    LANGUAGES CXX)

if(NOT PROJECT_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "PROJECT_VERSION must be X.Y.Z (3 numeric components), got '${PROJECT_VERSION}'")
endif()
foreach(ver_part ${PROJECT_VERSION_MAJOR} ${PROJECT_VERSION_MINOR} ${PROJECT_VERSION_PATCH})
    if(ver_part GREATER 65535)
        message(FATAL_ERROR "Windows VERSIONINFO component overflow: ${PROJECT_VERSION}")
    endif()
endforeach()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON) # qrc files listed as sources get compiled (qt_add_resources silently no-ops here)

set(DTB_HAL "mock" CACHE STRING "Hardware backend: win (real) or mock (dev/tests)")
set_property(CACHE DTB_HAL PROPERTY STRINGS win mock)
option(DTB_REQUIRE_ADMIN "Embed the requireAdministrator manifest" ON)
if(NOT DTB_HAL MATCHES "^(win|mock)$")
    message(FATAL_ERROR "DTB_HAL must be 'win' or 'mock', got '${DTB_HAL}'")
endif()
if(DTB_HAL STREQUAL "win" AND NOT WIN32)
    message(FATAL_ERROR "DTB_HAL=win requires a Windows toolchain (CI windows-latest)")
endif()

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets LinguistTools)
qt_standard_project_setup()

add_subdirectory(src)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
