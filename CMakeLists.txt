cmake_minimum_required(VERSION 3.25)
project(NeuroRevision VERSION 12.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets Sql)
qt_standard_project_setup()

qt_add_executable(NeuroRevision
    src/main.cpp
    src/Flashcard.h
    src/ReviewSchedule.h
    src/ImageData.h
    src/Database.h
    src/Database.cpp
    src/Csv.h
    src/Csv.cpp
    src/MainWindow.h
    src/MainWindow.cpp
)

target_link_libraries(NeuroRevision PRIVATE
    Qt6::Core Qt6::Widgets Qt6::Sql
)

target_compile_definitions(NeuroRevision PRIVATE NEUROREVISION_VERSION="${PROJECT_VERSION}")

set_target_properties(NeuroRevision PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_BUNDLE_NAME "NeuroRevision"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.neurorevision.app"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
)
