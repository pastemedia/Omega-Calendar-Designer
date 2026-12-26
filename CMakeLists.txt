cmake_minimum_required(VERSION 3.24)

project(OmegaCalendarStudio
    VERSION 3.0.0
    DESCRIPTION "Offline-first desktop calendar designer and print production studio"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(OMEGA_BUILD_GUI "Build the Qt 6 Widgets desktop application" OFF)
option(OMEGA_BUILD_TESTS "Build the unit and acceptance test suite" ON)

find_package(SQLite3 REQUIRED)
find_package(ZLIB REQUIRED)

find_package(JPEG QUIET)

# Required HarfBuzz shaping for accurate GSUB/GPOS Indic & Meitei Mayek PDF export
find_package(harfbuzz CONFIG QUIET)
if(harfbuzz_FOUND)
    set(OMEGA_HARFBUZZ_TARGET harfbuzz::harfbuzz)
else()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(HARFBUZZ QUIET IMPORTED_TARGET harfbuzz)
        if(HARFBUZZ_FOUND)
            set(OMEGA_HARFBUZZ_TARGET PkgConfig::HARFBUZZ)
        endif()
    endif()
endif()

function(omega_enable_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /utf-8 /permissive-)
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# Core domain libraries (no QtWidgets dependency)
add_library(omega_core STATIC
    src/core/sha256.cpp
    src/core/json.cpp
    src/core/cmyk_palettes.cpp
    src/core/rich_text.cpp
    src/calendar/civil_date.cpp
    src/localization/locale.cpp
    src/localization/mayek_script.cpp
    src/datasets/csv_parser.cpp
    src/datasets/dataset_service.cpp
    src/document/document_model.cpp
    src/document/calendar_table_generator.cpp
    src/document/template_factory.cpp
    src/document/ocal_archive.cpp
    src/export/svg_exporter.cpp
    src/export/ttf_embedder.cpp
    src/export/cmyk_pdf_writer.cpp
    src/preflight/preflight_service.cpp
    src/imposition/imposition_service.cpp
    src/batch/batch_service.cpp
    src/workers/worker_runner.cpp
)

target_include_directories(omega_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(omega_core PUBLIC
    SQLite::SQLite3
    ZLIB::ZLIB
)

if(JPEG_FOUND)
    target_link_libraries(omega_core PRIVATE JPEG::JPEG)
elseif(OMEGA_BUILD_GUI)
    # Desktop installations can use Qt's bundled JPEG codec.
    find_package(Qt6 REQUIRED COMPONENTS Gui)
    target_link_libraries(omega_core PRIVATE Qt6::Gui)
    target_compile_definitions(omega_core PRIVATE OMEGA_QT_JPEG)
else()
    message(WARNING "JPEG unavailable. Headless exports will reject JPEG artwork. Install libjpeg-dev to enable it.")
    target_compile_definitions(omega_core PUBLIC OMEGA_NO_JPEG)
endif()

if(DEFINED OMEGA_HARFBUZZ_TARGET)
    target_link_libraries(omega_core PUBLIC ${OMEGA_HARFBUZZ_TARGET})
    target_compile_definitions(omega_core PUBLIC OMEGA_HAS_HARFBUZZ=1)
    message(STATUS "HarfBuzz enabled for PDF Indic/Meitei shaping: ${OMEGA_HARFBUZZ_TARGET}")
else()
    message(FATAL_ERROR "HarfBuzz development files are required for production shaping")
endif()

omega_enable_warnings(omega_core)

# Headless CLI utility for calendar auditing, CSV validation, and batch checks
add_executable(omega-calendar-cli
    src/cli/main.cpp
)
target_link_libraries(omega-calendar-cli PRIVATE omega_core)
omega_enable_warnings(omega-calendar-cli)

# Optional Qt 6 Widgets desktop shell
if(OMEGA_BUILD_GUI)
    find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg SvgWidgets Network)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
    set(CMAKE_AUTOUIC ON)

    add_library(omega_desktop OBJECT
        src/ui/studio_info.cpp
        src/ui/guided.cpp
        src/ui/studio_actions.cpp
        src/ui/studio3.cpp
        src/ui/typing.cpp
        src/ui/main_window.cpp
        src/ui/dialogs.cpp
        src/canvas/calendar_scene.cpp
        src/canvas/canvas_view.cpp
        src/canvas/rulers.cpp
        src/export/pdf_exporter.cpp
        src/typography/text_shaper.cpp
        resources/omega_resources.qrc
    )
    target_link_libraries(omega_desktop PUBLIC
        omega_core
        Qt6::Core
        Qt6::Gui
        Qt6::Network
        Qt6::Widgets
        Qt6::Svg
        Qt6::SvgWidgets
    )
    add_executable(omega-calendar-studio src/app/main.cpp)
    target_link_libraries(omega-calendar-studio PRIVATE omega_desktop)
    omega_enable_warnings(omega_desktop)
    if(WIN32)
        target_sources(omega-calendar-studio PRIVATE resources/brand/windows.rc)
        target_include_directories(omega-calendar-studio PRIVATE resources/brand)
        set_target_properties(omega-calendar-studio PROPERTIES WIN32_EXECUTABLE TRUE)
    endif()
    omega_enable_warnings(omega-calendar-studio)
endif()

# Unit & acceptance test suite
if(OMEGA_BUILD_TESTS)
    enable_testing()

    add_executable(omega_tests
        tests/unit/test_main.cpp
        tests/unit/test_calendar.cpp
        tests/unit/test_localization.cpp
        tests/unit/test_csv_datasets.cpp
        tests/unit/test_document_ocal.cpp
        tests/unit/test_preflight_batch.cpp
        tests/unit/test_export_templates.cpp
    )
    target_link_libraries(omega_tests PRIVATE omega_core)
    target_include_directories(omega_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/unit)
    target_compile_definitions(omega_tests PRIVATE
        OMEGA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    omega_enable_warnings(omega_tests)

    add_test(NAME omega_unit_tests COMMAND omega_tests)
    if(OMEGA_BUILD_GUI)
        add_executable(omega_session_tests tests/gui/project_session.cpp)
        target_link_libraries(omega_session_tests PRIVATE omega_desktop)
        add_test(NAME omega_project_session COMMAND omega_session_tests)
        add_executable(omega_workspace_tests tests/gui/workspace.cpp)
        target_link_libraries(omega_workspace_tests PRIVATE omega_desktop)
        add_test(NAME omega_workspace COMMAND omega_workspace_tests)
        add_executable(omega_audit_tests tests/gui/studio_audit.cpp)
        target_link_libraries(omega_audit_tests PRIVATE omega_desktop)
        add_test(NAME omega_studio_audit COMMAND omega_audit_tests)
        add_executable(omega_typing_tests tests/gui/typing_test.cpp)
        target_link_libraries(omega_typing_tests PRIVATE omega_desktop)
        omega_enable_warnings(omega_typing_tests)
        add_test(NAME omega_typing COMMAND omega_typing_tests)
        add_executable(omega_studio3_tests tests/gui/studio3_test.cpp)
        target_link_libraries(omega_studio3_tests PRIVATE omega_desktop)
        add_test(NAME omega_studio3 COMMAND omega_studio3_tests)
        set_tests_properties(omega_project_session omega_workspace omega_studio_audit omega_typing omega_studio3 PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 90)
    endif()
endif()
