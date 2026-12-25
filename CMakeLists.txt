cmake_minimum_required(VERSION 3.25)
project(NeuroRevision VERSION 13.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets Sql Network)
qt_standard_project_setup()

qt_add_executable(NeuroRevision
    src/main.cpp
    src/Updater.h
    src/Updater.cpp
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
    Qt6::Core Qt6::Widgets Qt6::Sql Qt6::Network
)

set(NEUROREVISION_UPDATE_REPOSITORY "" CACHE STRING "Public GitHub releases repository (owner/name)")
if(NOT NEUROREVISION_UPDATE_REPOSITORY STREQUAL "" AND
   NOT NEUROREVISION_UPDATE_REPOSITORY MATCHES "^[A-Za-z0-9-]+/[A-Za-z0-9_.-]+$")
    message(FATAL_ERROR "Invalid update repository. Use owner/repository.")
endif()
target_compile_definitions(NeuroRevision PRIVATE
    NEUROREVISION_VERSION="${PROJECT_VERSION}"
    NEUROREVISION_UPDATE_REPOSITORY="${NEUROREVISION_UPDATE_REPOSITORY}")
qt_add_resources(NeuroRevision "update_helpers"
    PREFIX "/updater"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/packaging/updater"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/updater/windows-update.ps1"
          "${CMAKE_CURRENT_SOURCE_DIR}/packaging/updater/macos-update.sh"
)

set_target_properties(NeuroRevision PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
    MACOSX_BUNDLE_BUNDLE_NAME "NeuroRevision"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.neurorevision.app"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
)
