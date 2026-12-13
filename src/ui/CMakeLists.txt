set(DTB_UI_HEADERS
    MainWindow.h
    Names.h
    Theme.h
    widgets/AreaChart.h
    widgets/Card.h
    widgets/CircularGauge.h
    widgets/NavIcons.h
    widgets/FanCurveEditor.h
    widgets/WheelGuard.h
    pages/DashboardPage.h
    pages/ThermalPage.h
    pages/PerformancePage.h
    pages/BatteryPage.h
    pages/SettingsPage.h
)

set(DTB_UI_SOURCES
    MainWindow.cpp
    Theme.cpp
    widgets/FanCurveEditor.cpp
    widgets/CircularGauge.cpp
    widgets/AreaChart.cpp
    widgets/NavIcons.cpp
    pages/BatteryPage.cpp
    pages/DashboardPage.cpp
    pages/PerformancePage.cpp
    pages/SettingsPage.cpp
    pages/ThermalPage.cpp
)

add_library(dtb_ui STATIC ${DTB_UI_SOURCES} ${DTB_UI_HEADERS})
target_include_directories(dtb_ui PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(dtb_ui PUBLIC dtb_core Qt6::Widgets)
if(WIN32)
    target_link_libraries(dtb_ui PRIVATE dwmapi) # dark title bar
endif()
