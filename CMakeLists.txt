cmake_minimum_required(VERSION 3.16)
project(pdf_tools VERSION 0.6.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(CTest)
add_custom_target(lint-cpp
    COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_SOURCE_DIR}/cmake/Format.cmake"
    COMMENT "Check C++ formatting" VERBATIM)
add_custom_target(format-cpp
    COMMAND "${CMAKE_COMMAND}" -DFIX=ON -P "${CMAKE_SOURCE_DIR}/cmake/Format.cmake"
    COMMENT "Format C++ sources" VERBATIM)
find_package(PkgConfig REQUIRED)
pkg_check_modules(OPENCV REQUIRED IMPORTED_TARGET opencv4)
pkg_check_modules(POPPLER REQUIRED IMPORTED_TARGET poppler-cpp)
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
pkg_check_modules(OCR REQUIRED IMPORTED_TARGET tesseract lept)
find_package(nlohmann_json REQUIRED)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
include(cmake/Analysis.cmake)
add_library(cli_protocol src/io/cli_protocol.cpp)
target_include_directories(cli_protocol PUBLIC src)
target_link_libraries(cli_protocol PUBLIC nlohmann_json::nlohmann_json PRIVATE parsing_io)
add_library(parsing_io src/io/files.cpp src/io/subprocess.cpp)
target_include_directories(parsing_io PUBLIC src)
add_library(line_detection src/image/line_detection.cpp)
target_include_directories(line_detection PUBLIC src src/image)
target_link_libraries(line_detection PUBLIC PkgConfig::OPENCV)
add_library(quarter_turn src/image/quarter_turn.cpp)
target_include_directories(quarter_turn PUBLIC src)
target_link_libraries(quarter_turn PUBLIC PkgConfig::OPENCV)
add_library(pdf_render src/pdf/render.cpp)
target_include_directories(pdf_render PUBLIC src)
target_link_libraries(pdf_render PUBLIC PkgConfig::OPENCV PkgConfig::POPPLER)
add_library(raster_writer src/pdf/raster_writer.cpp)
target_include_directories(raster_writer PUBLIC src)
target_link_libraries(raster_writer PUBLIC PkgConfig::OPENCV PkgConfig::CAIRO PRIVATE pdf_render parsing_io)

function(add_tool command name)
    add_library(${name}_core ${ARGN})
    target_link_libraries(${name}_core PUBLIC parsing_io)
    add_executable(${command} apps/${command}.cpp)
    target_link_libraries(${command} PRIVATE ${name}_core cli_protocol)
    install(TARGETS ${command} RUNTIME DESTINATION bin)
endfunction()
add_tool(pdf_deskew rotate_pdf src/pdf/pdf_deskew.cpp src/image/pdf_deskew.cpp)
add_tool(pdf_enhance_contrast contrast_pdf src/pdf/pdf_enhance_contrast.cpp src/image/pdf_enhance_contrast.cpp)
add_tool(pdf_denoise denoise_pdf src/pdf/pdf_denoise.cpp src/image/pdf_denoise.cpp)
add_tool(pdf_highlight_lines red_lines_pdf src/pdf/pdf_highlight_lines.cpp src/image/pdf_highlight_lines.cpp)
add_tool(pdf_filter_table_pages detect_tables_pdf src/tables/pdf_filter_table_pages.cpp)
foreach(name rotate_pdf contrast_pdf denoise_pdf red_lines_pdf detect_tables_pdf)
    target_link_libraries(${name}_core PUBLIC raster_writer PkgConfig::POPPLER)
endforeach()
foreach(name rotate_pdf red_lines_pdf detect_tables_pdf)
    target_link_libraries(${name}_core PUBLIC line_detection)
endforeach()
add_tool(pdf_extract_tables_from_text_layer tables_to_json src/tables/pdf_extract_tables_from_text_layer.cpp src/tables/rule_repair.cpp
    src/tables/table_structure.cpp src/tables/table_rotation.cpp)
target_link_libraries(tables_to_json_core PUBLIC line_detection quarter_turn pdf_render)
add_library(cell_recognition src/ocr/cell_recognition.cpp src/ocr/border_cleanup.cpp src/debug/ocr_trace.cpp
    src/ocr/artifact_retry.cpp src/ocr/cell_layout.cpp src/ocr/cell_quality.cpp src/ocr/column_profile.cpp
    src/ocr/orientation_samples.cpp src/ocr/text_axis.cpp src/ocr/orientation_probe.cpp
    src/ocr/tesseract_utils.cpp)
target_include_directories(cell_recognition PUBLIC src)
target_link_libraries(cell_recognition PUBLIC tables_to_json_core PkgConfig::OCR)
add_tool(pdf_add_text_layer text_layer_pdf src/ocr/pdf_add_text_layer.cpp)
target_link_libraries(text_layer_pdf_core PUBLIC cell_recognition PRIVATE pdf_render)
find_package(Threads REQUIRED)
add_tool(pdf_extract_tables_debug process_pdf_debug src/debug/trace_pdf.cpp
    src/debug/stage_pdf.cpp src/debug/geometry_pdf.cpp src/debug/table_overlay.cpp
    src/debug/ocr_pdf.cpp src/debug/ocr_labels.cpp src/debug/report.cpp src/debug/final_pdf.cpp)
target_link_libraries(process_pdf_debug_core PUBLIC process_pdf_core PRIVATE raster_writer)
add_tool(pdf_extract_tables process_pdf src/pipeline/pdf_extract_tables.cpp src/pipeline/page_processing.cpp
    src/pipeline/grid_selection.cpp src/pipeline/text_layer_analysis.cpp src/pipeline/cell_coverage.cpp
    src/pipeline/table_orientation.cpp
    src/image/binarization.cpp src/image/scan_artifacts.cpp src/image/scan_correction.cpp
    src/debug/metrics.cpp src/tables/borderless.cpp)
target_compile_definitions(pdf_extract_tables PRIVATE PDF_TOOLS_VERSION="${PROJECT_VERSION}")
target_link_libraries(process_pdf_core PUBLIC contrast_pdf_core denoise_pdf_core rotate_pdf_core
    detect_tables_pdf_core cell_recognition tables_to_json_core nlohmann_json::nlohmann_json Threads::Threads PRIVATE pdf_render)
if(BUILD_TESTING)
    find_package(GTest CONFIG REQUIRED)
    add_subdirectory(tests)
endif()

configure_pdf_tools_targets()
install(FILES README.md DESTINATION share/doc/pdf-tables-to-json)
include(cmake/Packaging.cmake)
