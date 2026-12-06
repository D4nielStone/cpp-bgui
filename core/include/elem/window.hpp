#pragma once
#include "lay/linear.hpp"
#include "elem/image.hpp"
#include "elem/inputbox.hpp"
#include "elem/traffic_light.hpp"
#include "elem/text.hpp"
#include "utils/syntax_highlight.hpp"
#include <memory>
#include <string>
#include <type_traits>
#include <utility>

namespace bgui {
    class window : public linear {
    private:
    
    bgui::linear* m_header = nullptr;
    bgui::image* m_icon = nullptr;
    bgui::text* m_title = nullptr;

    bgui::traffic_light* m_close_button = nullptr;
    bgui::traffic_light* m_minimize_button = nullptr;
    bgui::traffic_light* m_maximize_button = nullptr;
        linear* m_context{nullptr};
        float m_icon_aspect_ratio = 1.f;
        int m_icon_height = 0;
        std::shared_ptr<const std::vector<syntax_highlight_rule>> m_highlight_rules;
        vec2i m_pinned_drag_distance{0, 0};
        bool m_floating = true;
        bool m_dragging = false;
        bool m_minimized = false;
        bool m_maximized = false;
        vec4i m_minimized_rect{0, 0, 0, 0};
        vec4i m_restore_rect{0, 0, 0, 0};
        vec4i m_floating_rect{0, 0, 0, 0};

        void initialize_context();
        void set_floating_rect(const vec4i& rect);
    public:
        window();
        window(const char* title, float font_scale = 0.3, bool floating = true);
        ~window()=default;

        template<typename T, layer Lay = layer::base, typename... Args>
        scoped_element<T> add_scoped(Args&&... args) {
            auto added = m_context->add_scoped<T, Lay>(std::forward<Args>(args)...);
            if constexpr (std::is_base_of_v<inputbox, T>) {
                if (m_highlight_rules)
                    added->set_highlight_rules(m_highlight_rules);
            }
            return added;
        }

        template<typename T, layer Lay = layer::base, typename... Args>
        T& add(Args&&... args) {
            if (m_context) {
                auto& added = m_context->add<T, Lay>(
                    std::forward<Args>(args)...
                );
                if constexpr (std::is_base_of_v<inputbox, T>) {
                    if (m_highlight_rules)
                        added.set_highlight_rules(m_highlight_rules);
                }
                return added;
            }

            return linear::add<T, Lay>(
                std::forward<Args>(args)...
            );
        }

        linear& get_context() { return *m_context; }

        void on_update() override;
        void get_shadow_requires(draw_data* calls, bool above_siblings) override;
        void set_icon(const std::string& path);
        void use_highlight_config(const std::string& path);
        void set_title(const std::string& title) { m_title->set_buffer(title); }
        text& get_title() { return *m_title; }
        bool clips_children() const override { return true; }
        bool is_floating() const { return m_floating; }
        bool is_dragging() const { return m_dragging; }
        bool is_minimized() const { return m_minimized; }
        bool is_maximized() const { return m_maximized; }
        vec4i floating_restore_rect() const;
        void minimize();
        void maximize();
        void restore();
        void set_floating(bool floating);
        void set_tabbed(bool tabbed);
    };
}// namespace bgui
