include(GoogleTest)

if(PDF_TOOLS_ASAN_UBSAN)
    pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
    add_library(cairo_test_main STATIC support/cairo_test_main.cpp)
    target_link_libraries(cairo_test_main PRIVATE GTest::gtest PkgConfig::CAIRO PkgConfig::FONTCONFIG)
endif()

function(add_parsing_test name level)
    add_executable(test_${name} ${level}/test_${name}.cpp)
    target_include_directories(test_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    set(test_main GTest::gtest_main)
    if(PDF_TOOLS_ASAN_UBSAN AND "PkgConfig::CAIRO" IN_LIST ARGN)
        set(test_main cairo_test_main)
    endif()
    target_link_libraries(test_${name} PRIVATE ${test_main} GTest::gmock ${ARGN})
endfunction()

function(discover_parsing_tests name labels timeout)
    # GoogleTest discovery flattens list-valued properties in CMake 3.25.
    # Apply labels to the discovered names at CTest load time instead.
    set(script "${CMAKE_CURRENT_BINARY_DIR}/${name}_labels.cmake")
    gtest_discover_tests(test_${name}
        TEST_PREFIX "${name}."
        ${ARGN}
        PROPERTIES TIMEOUT "${timeout}"
    )
    file(WRITE "${script}" "foreach(case IN LISTS test_${name}_TESTS)\n"
        "    set_tests_properties(\"\${case}\" PROPERTIES LABELS \"${labels}\")\n"
        "endforeach()\n")
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${script}")
endfunction()

add_library(borderless_experiment ../src/tables/borderless.cpp)
target_link_libraries(borderless_experiment PUBLIC tables_to_json_core PRIVATE cell_recognition)
add_parsing_test(borderless unit borderless_experiment)
discover_parsing_tests(borderless "unit;fast" 30)
add_parsing_test(borderless_pdf integration borderless_experiment PkgConfig::CAIRO)
discover_parsing_tests(borderless_pdf "integration;pdf" 120)
add_parsing_test(borderless_corpus e2e borderless_experiment PkgConfig::CAIRO nlohmann_json::nlohmann_json)
discover_parsing_tests(borderless_corpus "e2e" 120)

add_parsing_test(cli_integer unit parsing_io)
add_parsing_test(line_detection unit line_detection)
add_parsing_test(alignment unit rotate_pdf_core)
add_parsing_test(contrast unit contrast_pdf_core)
add_parsing_test(ocr_trace unit process_pdf_debug_core PkgConfig::CAIRO)
discover_parsing_tests(ocr_trace "unit;fast" 30)
add_parsing_test(native_text unit process_pdf_core)
discover_parsing_tests(native_text "unit;fast" 30)
add_parsing_test(binarization unit process_pdf_core)
discover_parsing_tests(binarization "unit;fast" 30)
add_parsing_test(adaptive_grid e2e process_pdf_core PkgConfig::CAIRO)
discover_parsing_tests(adaptive_grid "e2e" 120)
add_parsing_test(denoise unit denoise_pdf_core)
add_parsing_test(red_lines unit red_lines_pdf_core)
add_parsing_test(table_detection unit detect_tables_pdf_core)
add_parsing_test(table_structure unit tables_to_json_core detect_tables_pdf_core)
discover_parsing_tests(table_structure "unit;fast" 30)
add_parsing_test(rule_repair unit tables_to_json_core)
discover_parsing_tests(rule_repair "unit;fast" 30)
add_parsing_test(table_extraction unit tables_to_json_core nlohmann_json::nlohmann_json)
add_parsing_test(column_profile unit cell_recognition)
add_parsing_test(cell_quality unit cell_recognition)
add_parsing_test(cell_layout unit cell_recognition)
add_parsing_test(text_cleaning unit cell_recognition)
foreach(name cli_integer line_detection alignment contrast denoise red_lines table_detection table_extraction text_cleaning cell_layout cell_quality column_profile)
    discover_parsing_tests(${name} "unit;fast" 30)
endforeach()

add_parsing_test(pdf_deskew integration rotate_pdf_core)
add_parsing_test(pdf_enhance_contrast integration contrast_pdf_core)
add_parsing_test(pdf_denoise integration denoise_pdf_core)
add_parsing_test(pdf_highlight_lines integration red_lines_pdf_core)
add_parsing_test(pdf_filter_table_pages integration detect_tables_pdf_core)
foreach(name pdf_deskew pdf_enhance_contrast pdf_denoise pdf_highlight_lines pdf_filter_table_pages)
    discover_parsing_tests(${name} "integration;pdf" 120)
endforeach()
add_parsing_test(debug_geometry integration process_pdf_debug_core PkgConfig::CAIRO)
discover_parsing_tests(debug_geometry "integration;pdf;tables" 120)
add_parsing_test(io integration parsing_io)
discover_parsing_tests(io "integration" 120)
add_parsing_test(pdf_extract_tables_from_text_layer integration tables_to_json_core PkgConfig::CAIRO nlohmann_json::nlohmann_json)
discover_parsing_tests(pdf_extract_tables_from_text_layer "integration;pdf;tables" 120)
add_parsing_test(pdf_add_text_layer integration text_layer_pdf_core PkgConfig::CAIRO)
discover_parsing_tests(pdf_add_text_layer "integration;pdf;ocr" 180)

add_parsing_test(pdf_extract_tables e2e process_pdf_core PkgConfig::CAIRO)
add_parsing_test(debug_ocr e2e process_pdf_debug_core PkgConfig::CAIRO)
discover_parsing_tests(debug_ocr "e2e;ocr" 180)
add_parsing_test(page_processing e2e process_pdf_core PkgConfig::CAIRO)
discover_parsing_tests(page_processing "e2e;ocr" 180)
add_parsing_test(pdf_extract_tables_debug e2e process_pdf_debug_core PkgConfig::CAIRO PkgConfig::POPPLER nlohmann_json::nlohmann_json)
add_dependencies(test_pdf_extract_tables_debug pdf_enhance_contrast pdf_denoise pdf_deskew pdf_filter_table_pages
                 pdf_add_text_layer pdf_extract_tables_from_text_layer)
add_parsing_test(cli_protocol e2e nlohmann_json::nlohmann_json PkgConfig::CAIRO pdf_render raster_writer)
add_dependencies(test_cli_protocol pdf_deskew pdf_enhance_contrast pdf_denoise pdf_highlight_lines pdf_filter_table_pages
                 pdf_add_text_layer pdf_extract_tables_from_text_layer pdf_extract_tables pdf_extract_tables_debug)
target_compile_definitions(test_cli_protocol PRIVATE PDF_TOOLS_VERSION="${PROJECT_VERSION}")
foreach(name cli_protocol pdf_extract_tables_debug)
    target_compile_definitions(test_${name} PRIVATE PARSING_TEST_BINARY_DIR="$<TARGET_FILE_DIR:pdf_extract_tables>")
endforeach()
foreach(name pdf_extract_tables pdf_extract_tables_debug cli_protocol)
    discover_parsing_tests(${name} "e2e;ocr" 180)
endforeach()

set(TABLES_REGRESSION_PDF "" CACHE FILEPATH
    "Original text-layer regression PDF: page 2 has 1220/2 619 and 1230/2 843 795; page 4 has 1420/660")
set(TABLES_REGRESSION_V2_PDF "" CACHE FILEPATH
    "V2 text-layer regression PDF: page 2 has the complete 1210/15 400/12 368/13 847 row")
add_parsing_test(tables_regression regression tables_to_json_core)
target_compile_definitions(test_tables_regression PRIVATE
    TABLES_REGRESSION_PDF="${TABLES_REGRESSION_PDF}"
    TABLES_REGRESSION_V2_PDF="${TABLES_REGRESSION_V2_PDF}"
)
discover_parsing_tests(tables_regression "regression;tables;real-pdf" 180
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")

add_library(quality_metrics quality/compare.cpp)
target_link_libraries(quality_metrics PUBLIC nlohmann_json::nlohmann_json)
add_library(quality_report quality/report.cpp)
target_link_libraries(quality_report PUBLIC process_pdf_core nlohmann_json::nlohmann_json)
add_executable(table_quality quality/main.cpp)
target_link_libraries(table_quality PRIVATE quality_metrics quality_report)
add_parsing_test(quality unit quality_metrics)
discover_parsing_tests(quality "unit" 30)
add_parsing_test(quality_metrics integration process_pdf_core PkgConfig::CAIRO)
discover_parsing_tests(quality_metrics "integration" 120)
add_parsing_test(quality_report unit quality_report)
discover_parsing_tests(quality_report "unit" 30)
add_parsing_test(quality_corpus e2e quality_metrics quality_report PkgConfig::CAIRO)
discover_parsing_tests(quality_corpus "e2e" 180)

configure_pdf_tools_targets()
