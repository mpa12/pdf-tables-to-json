include(GoogleTest)

function(add_parsing_test name level)
    add_executable(test_${name} ${level}/test_${name}.cpp)
    target_include_directories(test_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(test_${name} PRIVATE GTest::gtest_main GTest::gmock ${ARGN})
endfunction()

function(discover_parsing_tests name labels timeout)
    gtest_discover_tests(test_${name}
        TEST_PREFIX "${name}."
        PROPERTIES LABELS "${labels}" TIMEOUT "${timeout}"
    )
endfunction()

add_parsing_test(cli_integer unit parsing_io)
add_parsing_test(line_detection unit line_detection)
add_parsing_test(alignment unit rotate_pdf_core)
add_parsing_test(contrast unit contrast_pdf_core)
add_parsing_test(denoise unit denoise_pdf_core)
add_parsing_test(red_lines unit red_lines_pdf_core)
add_parsing_test(table_detection unit detect_tables_pdf_core)
add_parsing_test(table_extraction unit tables_to_json_core nlohmann_json::nlohmann_json)
add_parsing_test(text_cleaning unit text_layer_pdf_core)
foreach(name cli_integer line_detection alignment contrast denoise red_lines table_detection table_extraction text_cleaning)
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
add_parsing_test(io integration parsing_io)
discover_parsing_tests(io "integration" 120)
add_parsing_test(pdf_extract_tables_from_text_layer integration tables_to_json_core PkgConfig::CAIRO nlohmann_json::nlohmann_json)
discover_parsing_tests(pdf_extract_tables_from_text_layer "integration;pdf;tables" 120)
add_parsing_test(pdf_add_text_layer integration text_layer_pdf_core PkgConfig::CAIRO)
discover_parsing_tests(pdf_add_text_layer "integration;pdf;ocr" 180)

add_parsing_test(pdf_extract_tables e2e process_pdf_core PkgConfig::CAIRO)
add_parsing_test(pdf_extract_tables_debug e2e process_pdf_debug_core PkgConfig::CAIRO PkgConfig::POPPLER nlohmann_json::nlohmann_json)
add_dependencies(test_pdf_extract_tables_debug pdf_enhance_contrast pdf_denoise pdf_deskew pdf_filter_table_pages
                 pdf_add_text_layer pdf_extract_tables_from_text_layer)
add_parsing_test(cli_protocol e2e nlohmann_json::nlohmann_json PkgConfig::CAIRO)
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
gtest_discover_tests(test_tables_regression
    TEST_PREFIX "tables_regression."
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    PROPERTIES LABELS "tables;regression;real-pdf" TIMEOUT 180
)
