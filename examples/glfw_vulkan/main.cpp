#include <bgui.hpp>

#include <GLFW/glfw3.h>

#include <exception>
#include <iostream>
#include <string>

namespace {
struct backend_lifetime {
    bool glfw = false;
    bool vulkan = false;
    bool freetype = false;

    ~backend_lifetime() noexcept {
        const auto cleanup = [](const char* name, auto&& shutdown) {
            try {
                shutdown();
            } catch (const std::exception& error) {
                std::cerr << "Failed to shut down " << name << ": "
                          << error.what() << '\n';
            } catch (...) {
                std::cerr << "Failed to shut down " << name
                          << " due to an unknown error.\n";
            }
        };
        if (freetype)
            cleanup("FreeType", [] { bgui::shutdown_freetype(); });
        if (vulkan)
            cleanup("Vulkan", [] { bgui::shutdown_vulkan(); });
        if (glfw)
            cleanup("GLFW", [] { bgui::shutdown_glfw(); });
    }
};

int run_example() {
    backend_lifetime lifetime;
    lifetime.glfw = true;
    GLFWwindow* window = bgui::set_up_glfw(
        1280,
        720,
        "cpp-bgui | GLFW + Vulkan"
    );

    lifetime.vulkan = true;
    bgui::set_up_vulkan(window);
    lifetime.freetype = true;
    bgui::set_up_freetype();
    bgui::set_font_antialiasing(true);
    bgui::set_global_scale(0.75f);

    {
        bgui::scoped_interface interface_scope;
        auto& styles = bgui::style_manager::get_instance();
        styles.apply_theme(bgui::dark_theme());

        auto& root = bgui::set_layout<bgui::linear>(
            bgui::orientation::vertical
        );
        auto& menu_bar = root.add<bgui::menu_bar>(root);
        menu_bar.style.layout.require_height(bgui::mode::wrap_content);

        auto& workspace = root.add<bgui::dock>();
        workspace.style.layout.require_mode(
            bgui::mode::match_parent,
            bgui::mode::stretch
        );

        auto& gallery = workspace.add_window(
            "Vulkan showcase",
            bgui::dock_area::center
        );
        auto& status = gallery.add<bgui::text>(
            "Vulkan backend ready",
            0.36f
        );
        status.style.layout.require_mode(
            bgui::mode::match_parent,
            bgui::mode::wrap_content
        );
        status.set_wrap(false);

        gallery.add<bgui::text>("Controls", 0.55f);
        auto& progress = gallery.add<bgui::progress_bar>(0.f, 100.f, 35.f);
        progress.style.layout.require_width(bgui::mode::match_parent);
        progress.style.layout.require_height(bgui::mode::pixel, 14.f);

        auto& slider = gallery.add<bgui::slider>(0.f, 100.f, 35.f);
        slider.style.layout.require_width(bgui::mode::match_parent);
        slider.style.layout.require_height(bgui::mode::pixel, 24.f);
        slider.set_step(5.f);
        slider.set_on_change(
            [&progress, &status](float value) {
                progress.set_value(value);
                status.set_buffer(
                    "Progress: " +
                    std::to_string(static_cast<int>(value)) +
                    "%"
                );
            }
        );

        auto& theme_toggle = gallery.add<bgui::checkbox>(
            "Dark theme",
            0.38f,
            true
        );
        theme_toggle.set_on_change([&styles](bool dark) {
            styles.apply_theme(dark ? bgui::dark_theme() : bgui::light_theme());
        });

        gallery.add<bgui::button>(
            "Reset",
            0.36f,
            [&progress, &slider, &status]() {
                slider.set_value(35.f);
                progress.set_value(35.f);
                status.set_buffer("Progress reset");
            }
        );

        menu_bar.add_menu(
            "Theme",
            0.36f,
            [&styles](bgui::context_menu& menu) {
                menu.add_item("Dark", 0.34f, [&styles]() {
                    styles.apply_theme(bgui::dark_theme());
                });
                menu.add_item("Light", 0.34f, [&styles]() {
                    styles.apply_theme(bgui::light_theme());
                });
            }
        );

        menu_bar.add_menu(
            "Scale",
            0.36f,
            [&status](bgui::context_menu& menu) {
                for (const float scale : {0.75f, 1.f, 1.25f, 1.5f, 2.f}) {
                    menu.add_item(
                        std::to_string(static_cast<int>(scale * 100.f)) + "%",
                        0.34f,
                        [scale, &status]() {
                            bgui::set_global_scale(scale);
                            status.set_buffer(
                                "Interface scale: " +
                                std::to_string(static_cast<int>(scale * 100.f)) +
                                "%"
                            );
                        }
                    );
                }
            }
        );

        while (!bgui::should_close_glfw()) {
            glfwPollEvents();
            bgui::glfw_update(bgui::get_context());
            bgui::load_font_queue();
            bgui::on_update();
            bgui::vulkan_render(bgui::get_draw_data());
            bgui::swap_glfw();
        }
    }

    lifetime.freetype = false;
    return 0;
}
}

int main() {
    try {
        return run_example();
    } catch (const std::exception& error) {
        std::cerr << "Vulkan showcase failed: " << error.what() << '\n';
    } catch (...) {
        std::cerr << "Vulkan showcase failed due to an unknown error.\n";
    }
    return 1;
}
