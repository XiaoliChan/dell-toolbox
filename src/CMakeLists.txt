add_subdirectory(core)

if(DTB_HAL STREQUAL "mock" OR BUILD_TESTING)
    add_library(dtb_hal_mock STATIC hal/mock/MockHal.cpp)
    target_include_directories(dtb_hal_mock PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(dtb_hal_mock PUBLIC dtb_core Qt6::Core)
endif()

add_subdirectory(ui)

qt_add_executable(dell-toolbox main.cpp)

target_include_directories(dell-toolbox PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(dell-toolbox PRIVATE dtb_ui dtb_core Qt6::Widgets)
if(WIN32)
    target_link_libraries(dell-toolbox PRIVATE shell32)
endif()

# AUTORCC compiles this qrc (see top-level CMAKE_AUTORCC). qt_add_resources
# silently no-ops with a bare .qrc positional in this setup - the arrow image
# and autostart task XML were never embedded before this.
target_sources(dell-toolbox PRIVATE ${CMAKE_SOURCE_DIR}/res/resources.qrc)

if(DTB_HAL STREQUAL "win")
    target_compile_definitions(dell-toolbox PRIVATE DTB_HAL_WIN)
    add_subdirectory(hal/win)
    target_link_libraries(dell-toolbox PRIVATE dtb_hal_win)
    set_target_properties(dell-toolbox PROPERTIES WIN32_EXECUTABLE TRUE)
    file(TO_CMAKE_PATH "${CMAKE_SOURCE_DIR}/res/dell-toolbox.ico" DTB_ICON_PATH)
    configure_file(${CMAKE_SOURCE_DIR}/res/app.rc.in ${CMAKE_CURRENT_BINARY_DIR}/app.rc @ONLY)
    # UAC lives in the linker-generated manifest (/MANIFESTUAC); a hand-written
    # rc manifest caused "side-by-side configuration is incorrect" on real
    # machines even though it parsed as valid XML.
    target_sources(dell-toolbox PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/app.rc)
    if(DTB_REQUIRE_ADMIN)
        target_link_options(dell-toolbox PRIVATE "/MANIFESTUAC:level='requireAdministrator'")
    endif()
else()
    target_link_libraries(dell-toolbox PRIVATE dtb_hal_mock)
endif()

# Qt translation catalogs: the .ts is edited by hand (or with Linguist), the
# build runs lrelease and embeds the .qm as ":/i18n/<name>.qm". English is the
# source language, so only the Simplified Chinese catalog ships.
qt_add_translations(dell-toolbox
    TS_FILES ${CMAKE_SOURCE_DIR}/i18n/dell-toolbox_zh_CN.ts
    RESOURCE_PREFIX "/i18n"
    LUPDATE_OPTIONS -no-obsolete -locations none
)
