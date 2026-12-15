function(add_parsing_test name level)
    add_executable(test_${name} ${level}/test_${name}.cpp)
    target_include_directories(test_${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(test_${name} PRIVATE ${ARGN})
    add_test(NAME ${name} COMMAND test_${name})
    if(level STREQUAL "unit")
        set_tests_properties(${name} PROPERTIES LABELS "unit;fast" TIMEOUT 30)
    else()
        set_tests_properties(${name} PROPERTIES LABELS "${level}" TIMEOUT 120)
    endif()
endfunction()

add_parsing_test(line_detection unit line_detection)
add_parsing_test(alignment unit rotate_pdf_core)
add_parsing_test(contrast unit contrast_pdf_core)
add_parsing_test(denoise unit denoise_pdf_core)
add_parsing_test(red_lines unit red_lines_pdf_core)
add_parsing_test(table_detection unit detect_tables_pdf_core)
add_parsing_test(table_extraction unit tables_to_json_core nlohmann_json::nlohmann_json)
add_parsing_test(text_cleaning unit text_layer_pdf_core)
add_parsing_test(extract_codes unit extract_codes_core)

foreach(name rotate_pdf contrast_pdf denoise_pdf red_lines_pdf detect_tables_pdf)
    add_parsing_test(${name} integration ${name}_core)
    set_tests_properties(${name} PROPERTIES LABELS "integration;pdf")
endforeach()
add_parsing_test(io integration parsing_io)
add_parsing_test(extract_codes_io integration extract_codes_core)
add_parsing_test(tables_to_json integration tables_to_json_core PkgConfig::CAIRO nlohmann_json::nlohmann_json)
set_tests_properties(tables_to_json PROPERTIES LABELS "integration;pdf;tables")
add_parsing_test(text_layer_pdf integration text_layer_pdf_core PkgConfig::CAIRO)
set_tests_properties(text_layer_pdf PROPERTIES LABELS "integration;pdf;ocr" TIMEOUT 180)

add_parsing_test(process_pdf e2e process_pdf_core PkgConfig::CAIRO)
add_parsing_test(process_pdf_debug e2e process_pdf_debug_core PkgConfig::CAIRO PkgConfig::POPPLER nlohmann_json::nlohmann_json)
add_dependencies(test_process_pdf_debug contrast_pdf denoise_pdf rotate_pdf detect_tables_pdf
                 text_layer_pdf tables_to_json)
add_executable(test_cli_protocol e2e/test_cli_protocol.cpp)
target_include_directories(test_cli_protocol PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(test_cli_protocol PRIVATE nlohmann_json::nlohmann_json PkgConfig::CAIRO)
add_dependencies(test_cli_protocol rotate_pdf contrast_pdf denoise_pdf red_lines_pdf detect_tables_pdf
                 text_layer_pdf tables_to_json extract_codes process_pdf process_pdf_debug)
add_test(NAME cli_protocol COMMAND test_cli_protocol "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
set_tests_properties(process_pdf process_pdf_debug cli_protocol PROPERTIES LABELS "e2e;ocr" TIMEOUT 180)

set(TABLES_REGRESSION_PDF "" CACHE FILEPATH
    "Original text-layer regression PDF: page 2 has 1220/2 619 and 1230/2 843 795; page 4 has 1420/660")
set(TABLES_REGRESSION_V2_PDF "" CACHE FILEPATH
    "V2 text-layer regression PDF: page 2 has the complete 1210/15 400/12 368/13 847 row")
add_executable(test_tables_regression regression/test_tables_regression.cpp)
target_link_libraries(test_tables_regression PRIVATE tables_to_json_core)
add_test(NAME tables_regression_original
    COMMAND test_tables_regression original "${TABLES_REGRESSION_PDF}")
add_test(NAME tables_regression_v2
    COMMAND test_tables_regression v2 "${TABLES_REGRESSION_V2_PDF}")
set_tests_properties(tables_regression_original tables_regression_v2 PROPERTIES
    LABELS "tables;regression;real-pdf" TIMEOUT 180 SKIP_RETURN_CODE 77
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
