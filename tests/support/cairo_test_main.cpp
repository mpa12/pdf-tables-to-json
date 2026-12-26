#include <cairo.h>
#include <fontconfig/fontconfig.h>
#include <gtest/gtest.h>

int main(int argc, char** argv) {
    testing::InitGoogleTest(&argc, argv);
    const int result = RUN_ALL_TESTS();
    // All fixtures and workers are gone. Release Cairo's font references before
    // Fontconfig's process-wide caches so LeakSanitizer can check the rest.
    cairo_debug_reset_static_data();
    FcFini();
    return result;
}
