#include "os/font.hpp"
#include "os/asset_manager.hpp"
#include "utils/logging.hpp"
#include <algorithm>
#include <stdexcept>
#include <limits>
#include <cmath>

namespace bgui {
    float get_global_scale();
}

const char* bgui::font_style_name(const bgui::font_style style) {
    switch (style) {
        case bgui::font_style::regular: return "regular";
        case bgui::font_style::bold: return "bold";
        case bgui::font_style::italic: return "italic";
        case bgui::font_style::bold_italic: return "bold_italic";
        case bgui::font_style::light: return "light";
        case bgui::font_style::semibold: return "semibold";
        case bgui::font_style::black: return "black";
        case bgui::font_style::thin: return "thin";
    }
    return "regular";
}

bgui::font_manager& bgui::font_manager::get_instance() {
    static bgui::font_manager instance;
    return instance;
}

bgui::font_manager::font_manager() = default;

unsigned int bgui::font_manager::resolution_for_scale(const float scale) {
    if (!std::isfinite(scale) || scale <= 0.f)
        throw std::invalid_argument("Font scale must be finite and greater than zero.");
    const double resolution = std::ceil(
        static_cast<double>(m_default_resolution) * static_cast<double>(scale));
    if (resolution > std::numeric_limits<unsigned int>::max())
        throw std::invalid_argument("Font resolution exceeds the supported range.");
    return static_cast<unsigned int>(std::max(1.0, resolution));
}

unsigned int bgui::font_manager::current_resolution() {
    return resolution_for_scale(bgui::get_global_scale());
}

std::string bgui::font_manager::make_key(
    const std::string& name,
    const unsigned int resolution
) {
    return name + "#" + std::to_string(resolution);
}

void bgui::font_manager::set_font_loaded_callback(
    std::function<void(const bgui::font&)> callback
) {
    m_on_font_loaded = std::move(callback);
}

void bgui::font_manager::set_default_font(
    const std::string& name,
    const unsigned int resolution
) {
    if (name.empty() || resolution == 0)
        throw std::invalid_argument("Default font name and resolution are required.");

    bgui::asset_manager::get_instance().set_default_font(name, resolution);
    if (resolution == m_default_resolution)
        m_default_font_name = name;
}

bool bgui::font_manager::has_font(
    const std::string& name,
    unsigned int resolution
) const {
    auto& assets = bgui::asset_manager::get_instance();
    if (resolution == 0) {
        resolution = current_resolution();
        return assets.has_font(name, resolution) ||
            (resolution != m_default_resolution &&
             assets.has_font(name, m_default_resolution));
    }
    return assets.has_font(name, resolution);
}

bgui::font& bgui::font_manager::get_font(
    const std::string& name,
    unsigned int resolution
) {
    auto& manager = bgui::asset_manager::get_instance();
    if (resolution == 0) {
        resolution = current_resolution();
        if (!manager.has_font(name, resolution) &&
            resolution != m_default_resolution &&
            manager.has_font(name, m_default_resolution))
            resolution = m_default_resolution;
    }
    if (manager.has_font(name, resolution))
        return manager.get_font(name, resolution);

    bgui::detail::log_err() << "[FONT] Font " << name << " not found. Have you added it to the backend?" << std::endl;
    return manager.get_font(name, resolution);
}
