#pragma once

namespace parsing::pdf {
constexpr int default_dpi = 300;
constexpr double points_per_inch = 72.0;

// Geometry uses precomputed scales. Page dimensions multiply before dividing:
// regrouping the operations can change a pixel boundary after rounding.
[[nodiscard]] constexpr double points_per_pixel(double dpi) noexcept {
    return points_per_inch / dpi;
}
[[nodiscard]] constexpr double pixels_per_point(double dpi) noexcept {
    return dpi / points_per_inch;
}
[[nodiscard]] constexpr double pixels_to_points(double pixels, double dpi) noexcept {
    return pixels * points_per_inch / dpi;
}
[[nodiscard]] constexpr double points_to_pixels(double points, double dpi) noexcept {
    return points * dpi / points_per_inch;
}
} // namespace parsing::pdf
