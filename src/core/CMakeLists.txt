add_library(dtb_core STATIC
    FanCurve.cpp
    SceneDetector.cpp
    BaselinePolicy.cpp
    ConfigStore.cpp
    Controller.cpp
    Language.cpp
    Logger.cpp
    Autostart.cpp
)

target_include_directories(dtb_core PUBLIC ${CMAKE_SOURCE_DIR}/src)
target_compile_definitions(dtb_core PUBLIC DTB_APP_VERSION="${PROJECT_VERSION}")
target_link_libraries(dtb_core PUBLIC Qt6::Core)
