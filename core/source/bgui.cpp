#include "bgui.hpp"
#include "os/os.hpp"
#include "os/style_manager.hpp"
#include "lay/dock.hpp"
#include <utils/vec.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <stdexcept>
#include <iostream>
#include <sstream>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

static bool init_trigger = false;
std::unique_ptr<bgui::layout> bgui::s_main_layout;
static std::unique_ptr<bgui::draw_data> s_draw_data;
static std::queue<std::function<void()>> s_functions;
static bgui::element* s_keyboard_focused = nullptr;
static bgui::element* s_mouse_target = nullptr;
static bgui::element* s_mouse_captured = nullptr;
static float s_global_scale = 1.0f;
static bgui::element* s_tooltip_target = nullptr;
static std::chrono::steady_clock::time_point s_tooltip_since;
namespace {
class tooltip_view final : public bgui::linear {
public:
    bgui::text& title;
    bgui::text& description;
    tooltip_view() : bgui::linear(bgui::orientation::vertical),
        title(add<bgui::text>("", .27f)), description(add<bgui::text>("", .24f)) {
        receives_input(false);
        set_input_passthrough(true);
        style.visual.visible = true;
        style.visual.background.normal = bgui::color{.055f,.055f,.055f,.98f};
        style.visual.border.normal = bgui::color{.32f,.32f,.32f,1.f};
        style.visual.border_size = 1.f;
        style.visual.border_radius = 4.f;
        for (auto* label : {&title, &description}) {
            label->receives_input(false);
            label->set_wrap(false);
            label->style.layout.align = {bgui::alignment::start, bgui::alignment::start};
        }
        title.style.visual.text.normal = bgui::color{.94f,.94f,.94f,1.f};
        description.style.visual.text.normal = bgui::color{.72f,.72f,.72f,1.f};
    }
};
}
static std::unique_ptr<tooltip_view> s_tooltip_view;

static void draw_tooltip(const bgui::vec2i& size) {
    auto* target = s_mouse_target;
    if (bgui::get_pressed(bgui::input_key::mouse_left) ||
        bgui::get_pressed(bgui::input_key::mouse_right) || s_mouse_captured)
        target = nullptr;
    if (target && target->get_tooltip().empty()) target = nullptr;
    const auto now = std::chrono::steady_clock::now();
    if (target != s_tooltip_target) {
        s_tooltip_target = target;
        s_tooltip_since = now;
    }
    if (!target || now - s_tooltip_since < target->get_tooltip_delay()) return;
    if (!s_tooltip_view) s_tooltip_view = std::make_unique<tooltip_view>();
    auto& view = *s_tooltip_view;
    view.cascade_style();
    const int padding = std::max(1, int(8 * bgui::get_global_scale()));
    const int gap = target->get_tooltip_description().empty() ? 0 : std::max(1, int(4 * bgui::get_global_scale()));
    const float max_width = std::max(1, std::min(int(320 * bgui::get_global_scale()), size.x) - 2 * padding);
    const auto wrap = [max_width](bgui::text& label, const std::string& hint) {
        std::string wrapped, line;
        for (std::size_t i = 0; i < hint.size();) {
            auto end = i + 1;
            while (end < hint.size() && (static_cast<unsigned char>(hint[end]) & 0xc0) == 0x80) ++end;
            const auto character = hint.substr(i, end - i);
            if (character == "\n") {
                wrapped += line + "\n";
                line.clear();
            } else {
                if (!line.empty() && label.get_text_width(line + character) > max_width) {
                    wrapped += line + "\n";
                    line.clear();
                }
                line += character;
            }
            i = end;
        }
        label.set_buffer(wrapped + line);
        label.calc_content_size(bgui::layer::base);
    };
    wrap(view.title, target->get_tooltip());
    view.description.set_enable(!target->get_tooltip_description().empty());
    wrap(view.description, target->get_tooltip_description());
    const auto title = view.title.get_content_size();
    const auto description = view.description.is_enabled() ? view.description.get_content_size() : bgui::vec2i{0,0};
    const bgui::vec2i content{std::min(size.x, std::max(title.x, description.x) + 2 * padding),
        std::min(size.y, title.y + description.y + gap + 2 * padding)};
    const auto anchor = target->processed_rect();
    const int x = std::clamp(anchor.x, 0, std::max(0, size.x - content.x));
    int y = anchor.y + anchor.w + int(6 * bgui::get_global_scale());
    if (y + content.y > size.y) y = anchor.y - content.y - int(6 * bgui::get_global_scale());
    y = std::max(0, y);
    view.set_final_rect(x, y, content.x, content.y);
    view.title.set_final_rect(x + padding, y + padding, std::max(0, content.x - 2 * padding), title.y);
    view.description.set_final_rect(x + padding, y + padding + title.y + gap,
        std::max(0, content.x - 2 * padding), description.y);
    view.get_cached_requires(bgui::get_draw_data());
}

namespace {
    constexpr const char* legacy_configuration_header = "cpp-bgui-ui 1";
    constexpr const char* profiling_overlay_id = "bgui.profiling_overlay";

    using profiling_clock = std::chrono::steady_clock;
    bool s_profiling_enabled = false;
    bool s_has_previous_profile_frame = false;
    bool s_has_profile_frame_time = false;
    bool s_has_profile_update_time = false;
    profiling_clock::time_point s_previous_profile_frame;
    profiling_clock::time_point s_profile_fps_window;
    std::uint64_t s_profile_frame_count = 0;
    float s_profile_frame_time_ms = 0.f;
    float s_profile_update_time_ms = 0.f;
    int s_profile_fps = 0;
    std::size_t s_profile_draw_calls = 0;
    std::size_t s_profile_geometry_vertices = 0;

    class profiling_overlay final : public bgui::linear {
        std::array<bgui::text*, 6> m_metrics;

    public:
        profiling_overlay()
            : bgui::linear(bgui::orientation::vertical) {
            id = profiling_overlay_id;
            receives_input(false);
            style.layout.require_size(230.f, 142.f);
            style.layout.set_padding(8, 6);
            style.visual.background.normal = bgui::color{0.04f, 0.05f, 0.07f, 0.9f};
            style.visual.border.normal = bgui::color{0.3f, 0.33f, 0.4f, 1.f};
            style.visual.border_size = 1.f;

            const std::array<const char*, 6> initial_metrics = {
                "FPS: --", "Frame interval: -- ms", "UI update: -- ms",
                "Draw commands: --", "Geometry vertices: --", "Resolution: -- x --"
            };
            for (std::size_t i = 0; i < initial_metrics.size(); ++i) {
                m_metrics[i] = &add<bgui::text>(initial_metrics[i], 0.32f);
                auto* label = m_metrics[i];
                label->style.layout.require_mode(
                    bgui::mode::wrap_content, bgui::mode::wrap_content);
                label->style.visual.background.normal = bgui::color{0.f, 0.f, 0.f, 0.f};
                label->style.visual.text.normal = bgui::color{0.92f, 0.94f, 0.97f, 1.f};
                label->receives_input(false);
            }
        }

        void set_metrics(
            bool has_frame_time,
            float frame_time_ms,
            bool has_update_time,
            float update_time_ms,
            int fps,
            std::size_t draw_calls,
            std::size_t geometry_vertices,
            const bgui::vec2i& resolution
        ) {
            m_metrics[0]->set_buffer(fps > 0
                ? "FPS: " + std::to_string(fps)
                : "FPS: --");
            const auto format_time = [](bool available, float time_ms) {
                if (!available)
                    return std::string("-- ms");
                std::ostringstream value;
                value << std::fixed << std::setprecision(2) << time_ms << " ms";
                return value.str();
            };
            m_metrics[1]->set_buffer("Frame interval: " +
                format_time(has_frame_time, frame_time_ms));
            m_metrics[2]->set_buffer("UI update: " +
                format_time(has_update_time, update_time_ms));
            m_metrics[3]->set_buffer("Draw commands: " + std::to_string(draw_calls));
            m_metrics[4]->set_buffer(
                "Geometry vertices: " + std::to_string(geometry_vertices));
            m_metrics[5]->set_buffer(
                "Resolution: " + std::to_string(resolution.x) + " x " +
                std::to_string(resolution.y));
        }
    };

    profiling_overlay* find_profiling_overlay(bgui::layout& root) {
        const auto& elements = root.get_elements();
        const auto overlay_layer = elements.find(bgui::layer::overlay);
        if (overlay_layer == elements.end())
            return nullptr;
        for (const auto& element : overlay_layer->second) {
            if (element && element->id == profiling_overlay_id)
                return dynamic_cast<profiling_overlay*>(element.get());
        }
        return nullptr;
    }

    profiling_overlay* ensure_profiling_overlay(bgui::layout& root) {
        if (auto* existing = find_profiling_overlay(root))
            return existing;
        return &root.add<profiling_overlay, bgui::layer::overlay>();
    }

    void remove_profiling_overlay(bgui::layout& root) {
        const auto& elements = root.get_elements();
        const auto overlay_layer = elements.find(bgui::layer::overlay);
        if (overlay_layer == elements.end())
            return;
        bgui::element* overlay = nullptr;
        for (const auto& element : overlay_layer->second) {
            if (element && element->id == profiling_overlay_id) {
                overlay = element.get();
                break;
            }
        }
        if (overlay)
            root.remove(overlay);
    }

    void reset_profiling_metrics() {
        s_has_previous_profile_frame = false;
        s_has_profile_frame_time = false;
        s_has_profile_update_time = false;
        s_profile_frame_count = 0;
        s_profile_frame_time_ms = 0.f;
        s_profile_update_time_ms = 0.f;
        s_profile_fps = 0;
        s_profile_draw_calls = 0;
        s_profile_geometry_vertices = 0;
    }

    using configuration_sections = std::map<std::string, std::map<std::string, std::string>>;
    void collect_docks(bgui::layout& current, std::vector<bgui::dock*>& docks);

    bool write_file_atomically(const std::string& path, const std::string& contents) {
        static std::atomic_uint64_t temporary_sequence{0};
        const std::filesystem::path destination(path);
        const auto temporary_path = std::filesystem::path(path + ".tmp." +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "." +
            std::to_string(temporary_sequence.fetch_add(1, std::memory_order_relaxed)));
        {
            std::ofstream output(temporary_path, std::ios::binary | std::ios::trunc);
            if (!output)
                return false;
            output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
            output.flush();
            if (!output.good()) {
                output.close();
                std::error_code ignored;
                std::filesystem::remove(temporary_path, ignored);
                return false;
            }
            output.close();
            if (output.fail()) {
                std::error_code ignored;
                std::filesystem::remove(temporary_path, ignored);
                return false;
            }
        }
#ifdef _WIN32
        if (!MoveFileExW(
                temporary_path.c_str(),
                destination.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            std::error_code ignored;
            std::filesystem::remove(temporary_path, ignored);
            return false;
        }
#else
        std::error_code error;
        std::filesystem::rename(temporary_path, destination, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(temporary_path, ignored);
            return false;
        }
#endif
        return true;
    }

    bool contains_element(bgui::element* subtree, bgui::element* candidate) {
        if (subtree == candidate)
            return true;
        auto* layout = subtree->as_layout();
        if (!layout)
            return false;
        for (const auto& [layer, elements] : layout->get_elements()) {
            for (const auto& child : elements) {
                if (contains_element(child.get(), candidate))
                    return true;
            }
        }
        return false;
    }

    std::string trim(const std::string& value) {
        const auto first = value.find_first_not_of(" \t\r\n");
        if (first == std::string::npos)
            return {};
        const auto last = value.find_last_not_of(" \t\r\n");
        return value.substr(first, last - first + 1);
    }

    bool parse_configuration_sections(
        std::istream& input,
        configuration_sections& sections)
    {
        std::string section = "interface";
        std::string line;
        while (std::getline(input, line)) {
            line = trim(line);
            if (line.empty() || line.front() == '#' || line.front() == ';')
                continue;
            if (line.front() == '[' && line.back() == ']') {
                section = trim(line.substr(1, line.size() - 2));
                if (section.empty())
                    return false;
                continue;
            }

            const auto separator = line.find('=');
            if (separator == std::string::npos)
                return false;
            const auto key = trim(line.substr(0, separator));
            const auto value = trim(line.substr(separator + 1));
            if (key.empty() || !sections[section].emplace(key, value).second)
                return false;
        }
        return input.eof();
    }

    bool read_count(std::istream& input, std::size_t& count) {
        input >> std::ws;
        return input.peek() != '-' && static_cast<bool>(input >> count);
    }

    template<typename T>
    bool read_configuration_value(
        const configuration_sections& sections,
        const std::string& section,
        const std::string& key,
        T& value)
    {
        const auto section_entry = sections.find(section);
        if (section_entry == sections.end())
            return false;
        const auto value_entry = section_entry->second.find(key);
        if (value_entry == section_entry->second.end())
            return false;

        std::istringstream input(value_entry->second);
        if constexpr (std::is_same_v<T, std::size_t>) {
            if (!read_count(input, value))
                return false;
        } else if (!(input >> value)) {
            return false;
        }
        input >> std::ws;
        return input.eof();
    }

    bool read_configuration_string(
        const configuration_sections& sections,
        const std::string& section,
        const std::string& key,
        std::string& value)
    {
        const auto section_entry = sections.find(section);
        if (section_entry == sections.end())
            return false;
        const auto value_entry = section_entry->second.find(key);
        if (value_entry == section_entry->second.end())
            return false;

        std::istringstream input(value_entry->second);
        if (!(input >> std::quoted(value)))
            return false;
        input >> std::ws;
        return input.eof();
    }

    bool load_legacy_configuration(std::istream& input) {
        std::size_t dock_count = 0;
        if (!read_count(input, dock_count))
            return false;

        std::vector<bgui::dock::configuration> configurations;
        for (std::size_t dock_index = 0; dock_index < dock_count; ++dock_index) {
            bgui::dock::configuration configuration;
            std::size_t window_count = 0;
            if (!(input >> configuration.left_ratio >> configuration.right_ratio
                        >> configuration.top_ratio >> configuration.bottom_ratio) ||
                !read_count(input, window_count))
                return false;

            for (std::size_t index = 0; index < window_count; ++index) {
                bgui::dock::window_configuration window;
                int area = 0;
                int floating = 0;
                if (!(input >> std::quoted(window.title) >> area >> window.weight >> floating
                            >> window.rect.x >> window.rect.y >> window.rect.z >> window.rect.w) ||
                    area < static_cast<int>(bgui::dock_area::left) ||
                    area > static_cast<int>(bgui::dock_area::center))
                    return false;
                window.area = static_cast<bgui::dock_area>(area);
                window.floating = floating != 0;
                configuration.windows.push_back(std::move(window));
            }
            configurations.push_back(std::move(configuration));
        }

        std::vector<bgui::dock*> docks;
        collect_docks(bgui::get_layout(), docks);
        for (std::size_t index = 0; index < std::min(docks.size(), configurations.size()); ++index)
            docks[index]->apply_configuration(configurations[index]);
        return true;
    }

    bool load_cfg_configuration(std::istream& input) {
        configuration_sections sections;
        if (!parse_configuration_sections(input, sections))
            return false;

        std::string format;
        int version = 0;
        std::size_t dock_count = 0;
        if (!read_configuration_string(sections, "interface", "format", format) ||
            format != "cpp-bgui-ui" ||
            !read_configuration_value(sections, "interface", "version", version) ||
            (version != 1 && version != 2) ||
            !read_configuration_value(sections, "interface", "docks", dock_count))
            return false;

        std::vector<bgui::dock::configuration> configurations;
        for (std::size_t dock_index = 0; dock_index < dock_count; ++dock_index) {
            const auto section = "dock." + std::to_string(dock_index);
            bgui::dock::configuration configuration;
            std::size_t window_count = 0;
            if (!read_configuration_value(sections, section, "left_ratio", configuration.left_ratio) ||
                !read_configuration_value(sections, section, "right_ratio", configuration.right_ratio) ||
                !read_configuration_value(sections, section, "top_ratio", configuration.top_ratio) ||
                !read_configuration_value(sections, section, "bottom_ratio", configuration.bottom_ratio) ||
                !read_configuration_value(sections, section, "windows", window_count))
                return false;

            for (std::size_t window_index = 0; window_index < window_count; ++window_index) {
                const auto window_section = section + ".window." + std::to_string(window_index);
                bgui::dock::window_configuration window;
                int area = 0;
                std::string floating;
                if (!read_configuration_string(sections, window_section, "title", window.title) ||
                    !read_configuration_value(sections, window_section, "area", area) ||
                    area < static_cast<int>(bgui::dock_area::left) ||
                    area > static_cast<int>(bgui::dock_area::center) ||
                    !read_configuration_value(sections, window_section, "weight", window.weight) ||
                    !read_configuration_value(sections, window_section, "floating", floating) ||
                    (floating != "true" && floating != "false") ||
                    !read_configuration_value(sections, window_section, "rect_x", window.rect.x) ||
                    !read_configuration_value(sections, window_section, "rect_y", window.rect.y) ||
                    !read_configuration_value(sections, window_section, "rect_width", window.rect.z) ||
                    !read_configuration_value(sections, window_section, "rect_height", window.rect.w))
                    return false;
                window.area = static_cast<bgui::dock_area>(area);
                window.floating = floating == "true";
                configuration.windows.push_back(std::move(window));
            }

            if (version < 2) {
                configurations.push_back(std::move(configuration));
                continue;
            }

            std::size_t split_count = 0;
            std::size_t tab_group_count = 0;
            if (!read_configuration_value(sections, section, "splits", split_count) ||
                !read_configuration_value(sections, section, "tab_groups", tab_group_count))
                return false;
            for (std::size_t split_index = 0; split_index < split_count; ++split_index) {
                const auto split_section = section + ".split." + std::to_string(split_index);
                bgui::dock::split_configuration split;
                std::string horizontal;
                std::string after;
                if (!read_configuration_string(sections, split_section, "anchor", split.anchor) ||
                    !read_configuration_string(sections, split_section, "added", split.added) ||
                    !read_configuration_string(sections, split_section, "horizontal", horizontal) ||
                    !read_configuration_string(sections, split_section, "after", after) ||
                    (horizontal != "true" && horizontal != "false") ||
                    (after != "true" && after != "false") ||
                    !read_configuration_value(sections, split_section, "ratio", split.ratio))
                    return false;
                split.horizontal = horizontal == "true";
                split.after = after == "true";
                configuration.splits.push_back(std::move(split));
            }

            for (std::size_t group_index = 0; group_index < tab_group_count; ++group_index) {
                const auto group_section = section + ".tabs." + std::to_string(group_index);
                bgui::dock::tab_group_configuration group;
                std::size_t tab_count = 0;
                if (!read_configuration_string(sections, group_section, "anchor", group.anchor) ||
                    !read_configuration_string(sections, group_section, "active", group.active) ||
                    !read_configuration_value(sections, group_section, "windows", tab_count))
                    return false;
                for (std::size_t tab_index = 0; tab_index < tab_count; ++tab_index) {
                    std::string title;
                    if (!read_configuration_string(
                            sections, group_section, "window." + std::to_string(tab_index), title))
                        return false;
                    group.windows.push_back(std::move(title));
                }
                configuration.tab_groups.push_back(std::move(group));
            }
            configurations.push_back(std::move(configuration));
        }

        std::vector<bgui::dock*> docks;
        collect_docks(bgui::get_layout(), docks);
        for (std::size_t index = 0; index < std::min(docks.size(), configurations.size()); ++index)
            docks[index]->apply_configuration(configurations[index]);
        return true;
    }

    void collect_docks(bgui::layout& current, std::vector<bgui::dock*>& docks) {
        if (auto* dock = dynamic_cast<bgui::dock*>(&current))
            docks.push_back(dock);

        for (auto& [layer, elements] : current.get_elements()) {
            for (auto& element : elements) {
                if (auto* child = element->as_layout())
                    collect_docks(*child, docks);
            }
        }
    }
}

bool bgui::load_configuration(const std::string& path) {
    if (!init_trigger)
        return false;

    std::ifstream input(path);
    std::string header;
    if (!input || !std::getline(input, header))
        return false;
    if (header == legacy_configuration_header)
        return load_legacy_configuration(input);

    input.clear();
    input.seekg(0);
    return load_cfg_configuration(input);
}

bool bgui::save_configuration(const std::string& path) {
    if (!init_trigger)
        return false;

    std::vector<dock*> docks;
    collect_docks(get_layout(), docks);
    std::ostringstream output;

    output << "[interface]\n"
           << "format = \"cpp-bgui-ui\"\n"
           << "version = 2\n"
           << "docks = " << docks.size() << "\n"
           << std::setprecision(9);
    for (std::size_t dock_index = 0; dock_index < docks.size(); ++dock_index) {
        auto* dock = docks[dock_index];
        const auto configuration = dock->get_configuration();
        const auto section = "dock." + std::to_string(dock_index);
        output << "\n[" << section << "]\n"
               << "left_ratio = " << configuration.left_ratio << '\n'
               << "right_ratio = " << configuration.right_ratio << '\n'
               << "top_ratio = " << configuration.top_ratio << '\n'
               << "bottom_ratio = " << configuration.bottom_ratio << '\n'
               << "windows = " << configuration.windows.size() << '\n'
               << "splits = " << configuration.splits.size() << '\n'
               << "tab_groups = " << configuration.tab_groups.size() << '\n';
        for (std::size_t window_index = 0; window_index < configuration.windows.size(); ++window_index) {
            const auto& window = configuration.windows[window_index];
            output << "\n[" << section << ".window." << window_index << "]\n"
                   << "title = " << std::quoted(window.title) << '\n'
                   << "area = " << static_cast<int>(window.area) << '\n'
                   << "weight = " << window.weight << '\n'
                   << "floating = " << (window.floating ? "true" : "false") << '\n'
                   << "rect_x = " << window.rect.x << '\n'
                   << "rect_y = " << window.rect.y << '\n'
                   << "rect_width = " << window.rect.z << '\n'
                   << "rect_height = " << window.rect.w << '\n';
        }
        for (std::size_t split_index = 0; split_index < configuration.splits.size(); ++split_index) {
            const auto& split = configuration.splits[split_index];
            output << "\n[" << section << ".split." << split_index << "]\n"
                   << "anchor = " << std::quoted(split.anchor) << '\n'
                   << "added = " << std::quoted(split.added) << '\n'
                   << "horizontal = " << std::quoted(split.horizontal ? "true" : "false") << '\n'
                   << "after = " << std::quoted(split.after ? "true" : "false") << '\n'
                   << "ratio = " << split.ratio << '\n';
        }
        for (std::size_t group_index = 0; group_index < configuration.tab_groups.size(); ++group_index) {
            const auto& group = configuration.tab_groups[group_index];
            output << "\n[" << section << ".tabs." << group_index << "]\n"
                   << "anchor = " << std::quoted(group.anchor) << '\n'
                   << "active = " << std::quoted(group.active) << '\n'
                   << "windows = " << group.windows.size() << '\n';
            for (std::size_t tab_index = 0; tab_index < group.windows.size(); ++tab_index)
                output << "window." << tab_index << " = " << std::quoted(group.windows[tab_index]) << '\n';
        }
    }
    return write_file_atomically(path, output.str());
}

static void shutdown_interface() noexcept {
    if (bgui::s_main_layout)
        bgui::cancel_interactions(bgui::s_main_layout.get());
    s_profiling_enabled = false;
    reset_profiling_metrics();
    init_trigger = false;
    bgui::get_context().m_mouse_left_events.clear();
    bgui::get_context().m_mouse_press_position.reset();
    s_keyboard_focused = nullptr;
    s_mouse_target = nullptr;
    s_mouse_captured = nullptr;
    bgui::s_main_layout.reset();
    s_tooltip_view.reset();
    s_tooltip_target = nullptr;
    s_draw_data.reset();
    std::queue<std::function<void()>> empty;
    s_functions.swap(empty);
#ifdef BGUI_USE_FREETYPE
    try {
        bgui::shutdown_freetype();
    } catch (const std::exception& error) {
        bgui::detail::log_err() << "[BGUI] FreeType shutdown: " << error.what() << '\n';
    } catch (...) {
        bgui::detail::log_err() << "[BGUI] FreeType shutdown failed.\n";
    }
#endif
}

static void set_keyboard_focus(bgui::element* element) {
    if (s_keyboard_focused == element) {
        if (auto* input = dynamic_cast<bgui::inputbox*>(element)) {
            input->set_focused(true);
        }
        return;
    }

    if (auto* input = dynamic_cast<bgui::inputbox*>(s_keyboard_focused)) {
        input->set_focused(false);
    } else if (s_keyboard_focused) {
        s_keyboard_focused->set_style_state(bgui::state::normal);
    }

    s_keyboard_focused = element;
    if (auto* input = dynamic_cast<bgui::inputbox*>(element)) {
        input->set_focused(true);
    } else if (element) {
        element->set_style_state(bgui::state::focused);
    }
}

void bgui::focus_keyboard(element& value) {
    set_keyboard_focus(&value);
}

void bgui::clear_keyboard_focus() {
    set_keyboard_focus(nullptr);
}

bgui::element* bgui::get_keyboard_focus() {
    return s_keyboard_focused;
}

void bgui::cancel_interactions(bgui::element* subtree) noexcept {
    if (!subtree)
        return;
    if (s_tooltip_target && contains_element(subtree, s_tooltip_target))
        s_tooltip_target = nullptr;
    if (s_mouse_captured && contains_element(subtree, s_mouse_captured))
        s_mouse_captured = nullptr;
    if (s_mouse_target && contains_element(subtree, s_mouse_target))
        s_mouse_target = nullptr;
    if (s_keyboard_focused && contains_element(subtree, s_keyboard_focused))
        set_keyboard_focus(nullptr);
}

bgui::layout& bgui::get_layout() {
    if(!init_trigger) throw std::runtime_error("[BGUI] You must initialize the library.");
    return *s_main_layout;
}

void bgui::set_up() {
    //std::cout << "[BGUI] Setting-up the library.\n";
    init_trigger = true;
    // Create the default layout
    if(!s_main_layout)
        set_layout<bgui::layout>();
    // Create draw data structure
    if(!s_draw_data)
        s_draw_data = std::make_unique<bgui::draw_data>();
#ifdef BGUI_USE_FREETYPE
    bgui::set_up_freetype();
    bgui::load_font_queue();
#endif
    // Set up default theme
    auto& sm = style_manager::get_instance();
}

bgui::scoped_interface::scoped_interface() {
    if (init_trigger)
        throw std::runtime_error("[BGUI] The library is already initialized.");
    try {
        bgui::set_up();
    } catch (...) {
        shutdown_interface();
        throw;
    }
}

bgui::scoped_interface::~scoped_interface() noexcept {
    if (init_trigger)
        shutdown_interface();
}

void bgui::cascade_style() {
    if(!init_trigger)
        throw std::runtime_error("[BGUI] You must initialize the library.");

    auto& sm = style_manager::get_instance();

    bgui::s_main_layout->style.layout.require_height(bgui::mode::match_parent);
    bgui::s_main_layout->style.layout.require_width(bgui::mode::match_parent);
    s_main_layout->cascade_style();
}

bgui::draw_data* bgui::get_draw_data() {
    if(!init_trigger) throw std::runtime_error("[BGUI] You must initialize the library.");
    return s_draw_data.get();
}

bgui::draw_list& bgui::get_draw_list() {
    return get_draw_data()->m_draw_list;
}
bool bgui::shutdown_lib() {
    if(!init_trigger) throw std::runtime_error("[BGUI] You must initialize the library.");
    shutdown_interface();
    return true;
}

static void clear_stale_mouse_hover(bgui::layout& lay, bgui::element* target) {
    for (auto& [layer, elements] : lay.get_elements()) {
        for (auto& owned_element : elements) {
            auto* element = owned_element.get();
            if (element != target && element->get_style_state() == bgui::state::hover)
                element->on_mouse_leave();

            if (auto* child_layout = element->as_layout())
                clear_stale_mouse_hover(*child_layout, target);
        }
    }
}

static void dispatch_mouse_hit(bgui::element& element, bool click) {
    s_mouse_target = &element;
    element.on_mouse_hover();
    if (!click || !s_mouse_target)
        return;

    s_mouse_captured = &element;
    set_keyboard_focus(element.type == "inputarea" ? &element : nullptr);
    element.on_clicked();
    // Removal or disabling during the callback cancels capture.
    if (s_mouse_captured)
        s_mouse_captured->on_pressed();
}

static bool update_inputs(bgui::layout& lay, bool previous_pressed,
                          const bgui::vec2i& previous_position) {
    if (!lay.is_enabled())
        return false;

    auto m = bgui::get_mouse_position();
    float mx = m[0];
    float my = m[1];

    if (lay.clips_children()) {
        const auto clip = lay.get_children_clip_rect();
        if (mx < clip.x || mx > clip.x + clip.z ||
            my < clip.y || my > clip.y + clip.w)
            return false;
    }

    bool mouse_now = bgui::get_pressed(bgui::input_key::mouse_left);
    bool mouse_click = (mouse_now && !previous_pressed);
    bool mouse_released = (!mouse_now && previous_pressed);

    if (s_mouse_captured) {
        s_mouse_target = s_mouse_captured;
        if (mouse_released) {
            s_mouse_captured->on_released();
            s_mouse_captured = nullptr;
        } else if (mouse_now) {
            s_mouse_captured->set_drag(m - previous_position);
        }
        return true;
    }

    if (auto* scrollable = dynamic_cast<bgui::linear*>(&lay)) {
        for (auto* bar : {&scrollable->get_scrollbar_element(), &scrollable->get_horizontal_scrollbar_element()}) {
        auto& scrollbar = *bar;
        const float x = static_cast<float>(scrollbar.processed_x());
        const float y = static_cast<float>(scrollbar.processed_y());
        const float w = static_cast<float>(scrollbar.processed_width());
        const float h = static_cast<float>(scrollbar.processed_height());
        const bool inside = scrollbar.is_enabled() &&
            mx >= x && mx <= x + w && my >= y && my <= y + h;

        if (inside) {
            dispatch_mouse_hit(scrollbar, mouse_click);
            return true;
        }
        }
    }

    if (bgui::get_pressed(bgui::input_key::escape) && s_keyboard_focused) {
        set_keyboard_focus(nullptr);
    }

    if (mouse_click) {
        if (auto* window = dynamic_cast<bgui::window*>(&lay)) {
            const auto rect = window->processed_rect();
            const bool inside = mx >= rect.x && mx <= rect.x + rect.z &&
                my >= rect.y && my <= rect.y + rect.w;
            if (inside) {
                if (auto* parent_dock = dynamic_cast<bgui::dock*>(window->get_parent()))
                    parent_dock->focus_window(window);
            }
        }
    }
    
    auto& layers = lay.get_elements();
    for (auto layer = layers.rbegin(); layer != layers.rend(); ++layer) {
        auto& elements = layer->second;
        for (size_t i = elements.size(); i-- > 0; ) {
            auto elem = elements[i].get();

            if (!elem->is_enabled() || elem->input_passthrough())
                continue;
            if (elem->id == profiling_overlay_id)
                continue;

            if (auto* cast = elem->as_layout())
                if(update_inputs(*cast, previous_pressed, previous_position)) {
                    return true;
                }
            
            // inside test
            float x = elem->processed_x();
            float y = elem->processed_y();
            float w = elem->processed_width();
            float h = elem->processed_height();

            bool inside =
                mx >= x &&
                mx <= x + w &&
                my >= y &&
                my <= y + h;

            if (inside) {
                if (!elem->receives_input()) {
                    // A non-interactive child bubbles the hit to its
                    // interactive parent, but a front-most sibling blocks
                    // elements behind it from receiving the click.
                    if (elem->get_parent() && elem->get_parent()->receives_input()) {
                        return false;
                    }
                    if (mouse_click && s_keyboard_focused) {
                        set_keyboard_focus(nullptr);
                    }
                    return true;
                }
                dispatch_mouse_hit(*elem, mouse_click);
                return true;
            }
        }
    }
    if (mouse_click && s_keyboard_focused) {
        set_keyboard_focus(nullptr);
    }
    return false;
}
// Updates the main layout
void bgui::enable_profiling(bool enabled) {
    if (s_profiling_enabled == enabled)
        return;

    s_profiling_enabled = enabled;
    reset_profiling_metrics();
    if (!enabled) {
        if (s_main_layout)
            remove_profiling_overlay(*s_main_layout);
        return;
    }

    if (init_trigger && s_main_layout) {
        s_profile_fps_window = profiling_clock::now();
        ensure_profiling_overlay(*s_main_layout);
    }
}

void bgui::on_update() {
    if(!init_trigger) throw std::runtime_error("[BGUI] You must initialize the library.");

    const auto update_start = s_profiling_enabled
        ? profiling_clock::now()
        : profiling_clock::time_point{};
    bgui::vec2i w_size = bgui::get_context_size();
    if (s_profiling_enabled) {
        const auto now = profiling_clock::now();
        if (s_has_previous_profile_frame) {
            s_profile_frame_time_ms =
                std::chrono::duration<float, std::milli>(now - s_previous_profile_frame).count();
            s_has_profile_frame_time = true;
            ++s_profile_frame_count;
            const float elapsed =
                std::chrono::duration<float>(now - s_profile_fps_window).count();
            if (elapsed >= 1.f) {
                s_profile_fps = static_cast<int>(s_profile_frame_count / elapsed);
                s_profile_frame_count = 0;
                s_profile_fps_window = now;
            }
        } else {
            s_profile_fps_window = now;
            s_has_previous_profile_frame = true;
        }
        s_previous_profile_frame = now;

    }

    // the main layout must to be resized based on the window size by default.
    while(!s_functions.empty()) {
        auto& f = s_functions.front();
        f();
        s_functions.pop();
    }

    if (s_profiling_enabled) {
        auto* overlay = ensure_profiling_overlay(*s_main_layout);
        overlay->set_metrics(
            s_has_profile_frame_time,
            s_profile_frame_time_ms,
            s_has_profile_update_time,
            s_profile_update_time_ms,
            s_profile_fps,
            s_profile_draw_calls,
            s_profile_geometry_vertices,
            w_size);
        const float scale = bgui::get_global_scale();
        const int margin = static_cast<int>(8.f * scale);
        const int width = static_cast<int>(230.f * scale);
        overlay->set_position(std::max(0, w_size.x - width - margin), margin);
    }

    // --- Mutation phase: cascade styles and run mutation/update logic
    cascade_style();

    // Begin a geometry frame so mutation does not publish geometry changes.
    bgui::element::begin_geometry_frame();
    bgui::s_main_layout->prepare_geometry_frame();

    // Resolve mouse focus before updating keyboard-driven elements.
    get_context().m_actual_cursor = cursor::arrow;
    s_mouse_target = nullptr;
    const float scale_before_update = s_global_scale;
    auto& io = get_context();
    const auto current_action = io.m_input_map[input_key::mouse_left];
    const auto current_position = io.m_mouse_position;
    const bool has_mouse_events = !io.m_mouse_left_events.empty();
    bool previous_pressed = io.m_last_mouse_left;
    auto previous_position = io.m_last_mouse_pos;
    while (!io.m_mouse_left_events.empty()) {
        const auto event = io.m_mouse_left_events.front();
        io.m_mouse_left_events.pop_front();
        io.m_mouse_position = event.position;
        io.m_input_map[input_key::mouse_left] = event.action;
        s_mouse_target = nullptr;
        update_inputs(*s_main_layout, previous_pressed, previous_position);
        previous_pressed = get_pressed(input_key::mouse_left);
        previous_position = event.position;
        if (event.action == input_action::press)
            io.m_mouse_press_position = event.position;
    }
    io.m_mouse_position = current_position;
    io.m_input_map[input_key::mouse_left] = current_action;
    if (!has_mouse_events || current_position != previous_position ||
        get_pressed(input_key::mouse_left) != previous_pressed) {
        s_mouse_target = nullptr;
        update_inputs(*s_main_layout, previous_pressed, previous_position);
    }
    if (has_mouse_events) s_tooltip_target = nullptr;
    clear_stale_mouse_hover(*bgui::s_main_layout, s_mouse_target);
    bgui::s_main_layout->on_update();
    io.m_mouse_press_position.reset();
    if (s_global_scale != scale_before_update)
        cascade_style();
    bgui::get_context().m_scroll_delta_y = 0.f;
    bgui::get_context().m_scroll_delta_x = 0.f;

    if (!s_keyboard_focused) {
        bgui::get_context().m_char_buffer.clear();
    }

    if (s_main_layout->is_layout_dirty())
        s_main_layout->calculate_content_sizes();

    // --- Arrange phase: compute the new geometry into arranged_rect
    bgui::element::begin_arranging();
    bgui::s_main_layout->process_required_size(w_size);
    bgui::s_main_layout->arrange();
    bgui::element::end_arranging();

    // --- Commit & Render phase: publish geometry and produce draw commands
    bgui::s_main_layout->commit_geometry();
    bgui::element::end_geometry_frame();

    bgui::get_context().m_last_mouse_left = bgui::get_pressed(bgui::input_key::mouse_left);
    bgui::get_context().m_last_mouse_pos = bgui::get_mouse_position();

    // get new requires
    if(!get_draw_data()->m_quad_requires.empty()) bgui::detail::log_out() << "[BGUI] Warning: draw data not empty at beginning of frame.\nMake sure you are resetting draw data each frame.\n";
    get_draw_data()->m_clip_rect = {0, 0, w_size.x, w_size.y};
    get_draw_data()->m_widget_vertex_begin = get_draw_list().get_vertices().size();
    bgui::s_main_layout->get_cached_requires(get_draw_data());
    draw_tooltip(w_size);
    get_draw_data()->m_widget_vertex_end = get_draw_list().get_vertices().size();
    if (s_profiling_enabled) {
        const auto update_end = profiling_clock::now();
        s_profile_update_time_ms =
            std::chrono::duration<float, std::milli>(update_end - update_start).count();
        s_has_profile_update_time = true;
        s_profile_draw_calls = get_draw_data()->m_quad_requires.size();
        s_profile_geometry_vertices = get_draw_data()->m_draw_list.get_vertices().size();
    }
}

bgui::element* bgui::get_mouse_target() {
    return s_mouse_target;
}

void bgui::add_function(const std::function<void()>& f) {
    if(!init_trigger) throw std::runtime_error("[BGUI] You must initialize the library.");
    s_functions.push(f);
}

void bgui::set_global_scale(float scale) {
    if (!std::isfinite(scale) || scale <= 0.f) {
        throw std::invalid_argument("[BGUI] Global scale must be greater than zero.");
    }
    if (s_global_scale == scale)
        return;
    s_global_scale = scale;
#ifdef BGUI_USE_FREETYPE
    bgui::request_font_resolution(bgui::font_manager::current_resolution());
#endif
    if (s_main_layout) {
        s_main_layout->mark_style_dirty();
    }
}

float bgui::get_global_scale() {
    return s_global_scale;
}
