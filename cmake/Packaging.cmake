# Native Debian package; OCR models are provided by the distribution.
set(CPACK_PACKAGE_NAME "pdf-tables-to-json")
set(CPACK_PACKAGE_VENDOR "mpa12")
set(CPACK_PACKAGE_CONTACT "mpa12 <mpa12@users.noreply.github.com>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Extract tables from PDF documents as JSON")
set(CPACK_PACKAGE_DESCRIPTION "C++ tools for PDF image preprocessing, table detection, Russian and English OCR, and JSON table export. Includes the native command-line utilities; PHP bindings are distributed separately.")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/mpa12/pdf-tables-to-json")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_PACKAGE_DIRECTORY "${CMAKE_BINARY_DIR}/packages")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(CPACK_GENERATOR "DEB")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
    set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    # These are runtime data and subprocess dependencies, not linked libraries.
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "tesseract-ocr-rus, tesseract-ocr-eng, fonts-dejavu-core, qpdf")
endif()

include(CPack)
