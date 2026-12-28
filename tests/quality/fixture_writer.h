#pragma once
#include "pdf/raster_writer.h"
#include <nlohmann/json.hpp>
#include <fstream>

namespace quality {
inline parsing::pdf::Surface fixture_pdf(const std::filesystem::path& path, int width, int height) {
    parsing::pdf::Surface pdf(cairo_pdf_surface_create(path.c_str(), width, height),
                              cairo_surface_destroy);
    cairo_pdf_surface_set_metadata(pdf.get(), CAIRO_PDF_METADATA_CREATE_DATE,
                                   "2000-01-01T00:00:00Z");
    return pdf;
}

inline void save_labels(const std::filesystem::path& path, const nlohmann::json& labels) {
    std::ofstream out;
    out.exceptions(std::ios::failbit | std::ios::badbit);
    out.open(path);
    out << labels.dump(2) << '\n';
    out.close();
}
} // namespace quality
