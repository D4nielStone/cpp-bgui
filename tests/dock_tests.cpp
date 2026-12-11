#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "bgui.hpp"
#include "elem/button.hpp"
#include "elem/window.hpp"
#include "lay/dock.hpp"
#include "os/os.hpp"

// This suite exercises the dock layout behavior with real UI state changes,
// mouse drag simulation, and configuration persistence.
namespace {
    // Recursively finds a button inside nested layouts by its CSS class so tests
    // can validate dock controls without depending on a specific widget tree shape.
    bgui::button* find_button(bgui::layout& parent, const std::string& class_name) {
        for (auto& [lay, elements] : parent.get_elements()) {
            for (auto& element : elements) {
                if (auto* button = dynamic_cast<bgui::button*>(element.get());
                    button && button->has_class(class_name))
                    return button;
                if (auto* child_layout = element->as_layout()) {
                    if (auto* button = find_button(*child_layout, class_name))
                        return button;
                }
            }
        }
        return nullptr;
    }

    bgui::element* find_tab(bgui::dock& dock, const std::string& title) {
        for (auto& [layer, elements] : dock.get_elements())
            for (auto& element : elements) {
                if (!element->has_class("dock-tab")) continue;
                for (auto& [child_layer, children] : element->as_layout()->get_elements())
                    for (auto& child : children)
                        if (auto* label = dynamic_cast<bgui::text*>(child.get());
                            label && label->get_buffer() == title) return element.get();
            }
        return nullptr;
    }

    void update_dock(bgui::dock& value) {
        value.on_update();
        bgui::element::begin_arranging();
        value.arrange();
        bgui::element::end_arranging();
    }

}

// Ensures pinned dock windows remain tiled and can be resized by dragging a
// divider between the left pane and the central area.
TEST(DockTest, PinnedWindowsTileAndResizeByDraggingDividers) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);

    auto& left = dock.add_window("Left", bgui::dock_area::left);
    auto& center = dock.add_window("Center", bgui::dock_area::center);
    dock.cascade_style();
    update_dock(dock);

    EXPECT_FALSE(left.is_floating());
    EXPECT_FALSE(center.is_floating());
    EXPECT_GT(left.processed_width(), 0);
    EXPECT_EQ(left.processed_x(), 0);
    EXPECT_EQ(center.processed_x(), left.processed_width() + 4);

    bgui::element* left_divider = nullptr;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-splitter") && element->is_enabled() &&
                element->processed_width() == 4 && element->processed_height() == 600) {
                left_divider = element.get();
                break;
            }
        }
        if (left_divider)
            break;
    }
    ASSERT_NE(left_divider, nullptr);

    const int initial_width = left.processed_width();
    left_divider->set_drag({40, 0});
    update_dock(dock);
    update_dock(dock);
    std::cout << left.processed_width() << " " << initial_width << "\n";
    EXPECT_GT(left.processed_width(), initial_width);
}

// Verifies that floating windows always render above pinned content even when the
// insertion order is different from the expected z-order.
TEST(DockTest, FloatingWindowsStayAbovePinnedWindowsRegardlessOfInsertionOrder) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& floating = dock.add<bgui::window>("Floating", true);
    auto& pinned = dock.add_window("Pinned", bgui::dock_area::center);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    update_dock(dock);

    const auto& elements = dock.get_elements()[bgui::layer::base];
    const auto floating_position = std::find_if(elements.begin(), elements.end(), [&floating](const auto& element) {
        return element.get() == &floating;
    });
    const auto pinned_position = std::find_if(elements.begin(), elements.end(), [&pinned](const auto& element) {
        return element.get() == &pinned;
    });

    ASSERT_NE(floating_position, elements.end());
    ASSERT_NE(pinned_position, elements.end());
    EXPECT_LT(pinned_position, floating_position);

    for (auto splitter = elements.begin(); splitter != elements.end(); ++splitter) {
        if (splitter->get()->has_class("dock-splitter"))
            EXPECT_LT(splitter, floating_position);
    }
}

// Confirms that focusing a floating window raises it to the top of the dock stack.
TEST(DockTest, FocusedFloatingWindowBecomesTopmost) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& focused = dock.add<bgui::window>("Focused", true);
    auto& other = dock.add<bgui::window>("Other", true);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();

    dock.focus_window(&focused);
    update_dock(dock);

    const auto& elements = dock.get_elements()[bgui::layer::base];
    const auto focused_position = std::find_if(elements.begin(), elements.end(), [&focused](const auto& element) {
        return element.get() == &focused;
    });
    const auto other_position = std::find_if(elements.begin(), elements.end(), [&other](const auto& element) {
        return element.get() == &other;
    });

    ASSERT_NE(focused_position, elements.end());
    ASSERT_NE(other_position, elements.end());
    EXPECT_LT(other_position, focused_position);
}

TEST(DockTest, DockTabsStayBelowFloatingWindows) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& anchor = dock.add_window("Anchor", bgui::dock_area::center);
    auto& second = dock.add_window("Second", bgui::dock_area::center);
    auto& floating = dock.add<bgui::window>("Floating", true);
    auto& focused_floating = dock.add<bgui::window>("Focused floating", true);
    auto configuration = dock.get_configuration();
    configuration.tab_groups.push_back({
        "Anchor",
        "Anchor",
        {"Anchor", "Second"}
    });
    dock.apply_configuration(configuration);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    dock.focus_window(&focused_floating);
    update_dock(dock);

    const auto& elements = dock.get_elements()[bgui::layer::base];
    const auto floating_position = std::find_if(elements.begin(), elements.end(), [&floating](const auto& element) {
        return element.get() == &floating;
    });
    const auto focused_position = std::find_if(elements.begin(), elements.end(), [&focused_floating](const auto& element) {
        return element.get() == &focused_floating;
    });
    ASSERT_NE(floating_position, elements.end());
    ASSERT_NE(focused_position, elements.end());

    std::size_t tab_count = 0;
    for (auto tab = elements.begin(); tab != elements.end(); ++tab) {
        if (!(*tab)->has_class("dock-tab"))
            continue;
        ++tab_count;
        EXPECT_LT(tab, floating_position);
        EXPECT_LT(tab, focused_position);
    }
    EXPECT_EQ(tab_count, 2u);
}

TEST(DockTest, TabIndicatorAndSeparatorUseScaledDimensions) {
    bgui::scoped_interface interface;
    bgui::set_global_scale(1.5f);
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.add_window("Anchor", bgui::dock_area::center);
    dock.add_window("Second", bgui::dock_area::center);
    auto configuration = dock.get_configuration();
    configuration.tab_groups.push_back({
        "Anchor", "Anchor", {"Anchor", "Second"}
    });
    dock.apply_configuration(configuration);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    update_dock(dock);

    int indicator_height = 0;
    int tab_height = 0;
    int separator_width = 0;
    int separator_height = 0;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (!element->has_class("dock-tab"))
                continue;
            tab_height = element->processed_height();
            for (auto& [tab_layer, children] : element->as_layout()->get_elements()) {
                for (auto& child : children) {
                    if (child->has_class("dock-tab-active-indicator"))
                        indicator_height = child->processed_height();
                    if (child->has_class("dock-tab-separator")) {
                        separator_width = child->processed_width();
                        separator_height = child->processed_height();
                        EXPECT_TRUE(child->style.visual.visible.value_or(false));
                    }
                }
            }
            break;
        }
    }
    bgui::set_global_scale(1.f);

    EXPECT_EQ(indicator_height, 3);
    EXPECT_EQ(separator_width, 2);
    EXPECT_EQ(separator_height, std::max(0, tab_height - 9));
}

TEST(DockTest, TabSeparatorIsHiddenWhenOnlyOneTabRemains) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.add_window("Anchor", bgui::dock_area::center);
    auto& second = dock.add_window("Second", bgui::dock_area::center);
    auto configuration = dock.get_configuration();
    configuration.tab_groups.push_back({
        "Anchor", "Anchor", {"Anchor", "Second"}
    });
    dock.apply_configuration(configuration);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    ASSERT_TRUE(dock.remove_window(&second));
    const auto remaining = dock.get_configuration();
    EXPECT_TRUE(remaining.tab_groups.empty());
    update_dock(dock);

    bool found_separator = false;
    std::size_t tab_count = 0;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (!element->has_class("dock-tab"))
                continue;
            ++tab_count;
            for (auto& [tab_layer, children] : element->as_layout()->get_elements()) {
                for (auto& child : children) {
                    if (!child->has_class("dock-tab-separator"))
                        continue;
                    found_separator = true;
                    EXPECT_FALSE(child->style.visual.visible.value_or(true));
                }
            }
        }
    }
    EXPECT_EQ(tab_count, 1u);
    EXPECT_TRUE(found_separator);
}

// Covers the drag-preview path: a floating window should expose valid drop targets
// and highlight the center preview while it is being moved.
TEST(DockTest, DraggedFloatingWindowShowsDockPinTargets) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& floating = dock.add<bgui::window>("Floating", true);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();

    bgui::get_context().m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    bgui::get_context().m_mouse_position = {200, 200};
    floating.get_title().set_drag({25, 0});
    floating.on_update();
    update_dock(dock);

    std::vector<bgui::element*> targets;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-drop-zone"))
                targets.push_back(element.get());
        }
    }

    ASSERT_EQ(targets.size(), 5u);
    for (auto* target : targets)
        EXPECT_TRUE(target->is_enabled());

    bgui::element* center_target = nullptr;
    bgui::element* preview = nullptr;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-drop-zone-center"))
                center_target = element.get();
            if (element->has_class("dock-drop-preview"))
                preview = element.get();
        }
    }
    ASSERT_NE(center_target, nullptr);
    ASSERT_NE(preview, nullptr);
    const auto center_rect = center_target->processed_rect();
    bgui::get_context().m_mouse_position = {
        center_rect.x + center_rect.z / 2,
        center_rect.y + center_rect.w / 2
    };
    update_dock(dock);
    EXPECT_TRUE(preview->is_enabled());
    EXPECT_EQ(preview->processed_rect().x, dock.processed_x());
    EXPECT_EQ(preview->processed_rect().y, dock.processed_y());
    EXPECT_EQ(preview->processed_rect().z, dock.processed_width());
    EXPECT_EQ(preview->processed_rect().w, dock.processed_height());

    bgui::get_context().m_input_map[bgui::input_key::mouse_left] = bgui::input_action::none;
    floating.get_title().set_drag({0, 0});
    floating.on_update();
    update_dock(dock);
    for (auto* target : targets)
        EXPECT_FALSE(target->is_enabled());
}

// When the mouse is released over a drop zone, the floating window should snap into
// the dock layout instead of lingering in an invalid intermediate state.
TEST(DockTest, FloatingWindowSnapsToDropAreaWhenReleased) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& floating = dock.add<bgui::window>("Floating", true);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();

    auto& context = bgui::get_context();
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    context.m_mouse_position = {450, 300};
    floating.get_title().set_drag({25, 0});
    update_dock(dock);
    ASSERT_TRUE(floating.is_dragging());

    bgui::element* center_target = nullptr;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-drop-zone-center"))
                center_target = element.get();
        }
    }
    ASSERT_NE(center_target, nullptr);
    ASSERT_TRUE(center_target->is_enabled());
    const auto target_rect = center_target->processed_rect();
    context.m_mouse_position = {
        target_rect.x + target_rect.z / 2,
        target_rect.y + target_rect.w / 2
    };
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::none;

    update_dock(dock);
    update_dock(dock);

    EXPECT_FALSE(floating.is_floating());
    EXPECT_EQ(floating.processed_rect().x, dock.processed_x());
    EXPECT_GE(floating.processed_rect().y, dock.processed_y());
    EXPECT_LT(floating.processed_rect().y, dock.processed_y() + dock.processed_height());
}

// Tests the side-drop behavior for a floating window: dragging it onto a dock edge
// should split the hovered panel and persist the split configuration.
TEST(DockTest, FloatingWindowSplitsHoveredDockOnSideDrop) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& anchor = dock.add_window("Anchor", bgui::dock_area::center);
    auto& floating = dock.add<bgui::window>("Floating", true);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    update_dock(dock);

    auto& context = bgui::get_context();
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    const auto anchor_rect = anchor.processed_rect();
    context.m_mouse_position = {
        anchor_rect.x + anchor_rect.z / 2,
        anchor_rect.y + anchor_rect.w / 2
    };
    floating.get_title().set_drag({5, 0});
    floating.on_update();
    update_dock(dock);

    bgui::element* left_target = nullptr;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-drop-zone-left"))
                left_target = element.get();
        }
    }
    ASSERT_NE(left_target, nullptr);
    ASSERT_TRUE(left_target->is_enabled());
    const auto target_rect = left_target->processed_rect();
    context.m_mouse_position = {
        target_rect.x + target_rect.z / 2,
        target_rect.y + target_rect.w / 2
    };
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::none;

    update_dock(dock);
    update_dock(dock);

    EXPECT_FALSE(floating.is_floating());
    EXPECT_LT(floating.processed_rect().x, anchor.processed_rect().x);
    EXPECT_GT(floating.processed_rect().z, 0);
    auto configuration = dock.get_configuration();
    ASSERT_EQ(configuration.splits.size(), 1u);
    EXPECT_EQ(configuration.splits.front().anchor, "Anchor");
    EXPECT_EQ(configuration.splits.front().added, "Floating");

    const auto config_path = std::filesystem::temp_directory_path() /
        "cpp-bgui-dock-split-test.cfg";
    ASSERT_TRUE(bgui::save_configuration(config_path.string()));
    dock.apply_configuration({});
    ASSERT_TRUE(bgui::load_configuration(config_path.string()));
    std::filesystem::remove(config_path);
    update_dock(dock);
    configuration = dock.get_configuration();
    ASSERT_EQ(configuration.splits.size(), 1u);
    EXPECT_EQ(configuration.splits.front().anchor, "Anchor");
    EXPECT_EQ(configuration.splits.front().added, "Floating");
}

TEST(DockTest, RightSideSplitResizesInDragDirection) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& anchor = dock.add_window("Anchor", bgui::dock_area::center);
    auto& floating = dock.add<bgui::window>("Floating", true);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    update_dock(dock);

    auto& context = bgui::get_context();
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    const auto anchor_rect = anchor.processed_rect();
    context.m_mouse_position = {
        anchor_rect.x + anchor_rect.z / 2,
        anchor_rect.y + anchor_rect.w / 2
    };
    floating.get_title().set_drag({5, 0});
    floating.on_update();
    update_dock(dock);

    bgui::element* right_target = nullptr;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-drop-zone-right"))
                right_target = element.get();
        }
    }
    ASSERT_NE(right_target, nullptr);
    ASSERT_TRUE(right_target->is_enabled());
    const auto target_rect = right_target->processed_rect();
    context.m_mouse_position = {
        target_rect.x + target_rect.z / 2,
        target_rect.y + target_rect.w / 2
    };
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::none;
    update_dock(dock);
    update_dock(dock);

    ASSERT_FALSE(floating.is_floating());
    ASSERT_GT(floating.processed_rect().x, anchor.processed_rect().x);
    bgui::element* splitter = nullptr;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-splitter") && element->is_enabled() &&
                element->processed_width() == 4 && element->processed_height() == 600) {
                splitter = element.get();
                break;
            }
        }
        if (splitter)
            break;
    }
    ASSERT_NE(splitter, nullptr);

    const int initial_anchor_width = anchor.processed_width();
    const int initial_added_width = floating.processed_width();
    splitter->set_drag({30, 0});
    update_dock(dock);
    update_dock(dock);

    EXPECT_GT(anchor.processed_width(), initial_anchor_width);
    EXPECT_LT(floating.processed_width(), initial_added_width);
}

// Validates the tab-creation workflow when a floating window is dropped over the
// center area of another docked window.
TEST(DockTest, FloatingWindowCenterDropCreatesTabsForHoveredDock) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& anchor = dock.add_window("Anchor", bgui::dock_area::center);
    auto& floating = dock.add<bgui::window>("Floating", true);
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    update_dock(dock);

    auto& context = bgui::get_context();
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    const auto anchor_rect = anchor.processed_rect();
    context.m_mouse_position = {
        anchor_rect.x + anchor_rect.z / 2,
        anchor_rect.y + anchor_rect.w / 2
    };
    floating.get_title().set_drag({5, 0});
    floating.on_update();
    update_dock(dock);

    bgui::element* center_target = nullptr;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-drop-zone-center"))
                center_target = element.get();
        }
    }
    ASSERT_NE(center_target, nullptr);
    ASSERT_TRUE(center_target->is_enabled());
    const auto target_rect = center_target->processed_rect();
    context.m_mouse_position = {
        target_rect.x + target_rect.z / 2,
        target_rect.y + target_rect.w / 2
    };
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::none;

    update_dock(dock);
    update_dock(dock);

    EXPECT_FALSE(anchor.is_enabled());
    EXPECT_FALSE(floating.is_floating());
    EXPECT_TRUE(floating.is_enabled());
    auto configuration = dock.get_configuration();
    ASSERT_EQ(configuration.tab_groups.size(), 1u);
    EXPECT_EQ(configuration.tab_groups.front().active, "Floating");
    ASSERT_EQ(configuration.tab_groups.front().windows.size(), 2u);
    std::size_t tabs = 0;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-tab")) {
                EXPECT_EQ(element->type, "dock-tab");
                EXPECT_EQ(dynamic_cast<bgui::button*>(element.get()), nullptr);
                ++tabs;
            }
        }
    }
    EXPECT_EQ(tabs, 2u);

    const auto config_path = std::filesystem::temp_directory_path() /
        "cpp-bgui-dock-tabs-test.cfg";
    ASSERT_TRUE(bgui::save_configuration(config_path.string()));
    dock.apply_configuration({});
    ASSERT_TRUE(bgui::load_configuration(config_path.string()));
    std::filesystem::remove(config_path);
    configuration = dock.get_configuration();
    ASSERT_EQ(configuration.tab_groups.size(), 1u);
    EXPECT_EQ(configuration.tab_groups.front().active, "Floating");
    EXPECT_FALSE(anchor.is_enabled());
    EXPECT_TRUE(floating.is_enabled());
}

TEST(DockTest, TabsHaveNoCloseButtonsAndRemovingOneKeepsTheGroupTabbed) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.add_window("Anchor", bgui::dock_area::center);
    dock.add_window("Second", bgui::dock_area::center);
    auto& selected = dock.add_window("Selected", bgui::dock_area::center);

    auto configuration = dock.get_configuration();
    configuration.tab_groups.push_back({
        "Anchor",
        "Selected",
        {"Anchor", "Second", "Selected"}
    });
    dock.apply_configuration(configuration);

    EXPECT_EQ(find_button(dock, "dock-tab-close"), nullptr);
    EXPECT_TRUE(dock.remove_window(&selected));

    const auto remaining = dock.get_configuration();
    ASSERT_EQ(remaining.tab_groups.size(), 1u);
    EXPECT_EQ(remaining.tab_groups.front().active, "Second");
    EXPECT_EQ(remaining.tab_groups.front().windows.size(), 2u);

    std::size_t tab_count = 0;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-tab"))
                ++tab_count;
        }
    }
    EXPECT_EQ(tab_count, 2u);
}

TEST(DockTest, TabWidthsReserveEachTabsMinimumWidth) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.compute_style();
    dock.process_required_size({260, 300});
    dock.set_final_rect(0, 0, 260, 300);

    dock.add_window(
        "A deliberately long editor panel title",
        bgui::dock_area::center
    );
    dock.add_window("Short", bgui::dock_area::center);
    auto configuration = dock.get_configuration();
    configuration.tab_groups.push_back({
        "A deliberately long editor panel title",
        "Short",
        {"A deliberately long editor panel title", "Short"}
    });
    dock.apply_configuration(configuration);

    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-tab"))
                element->style.layout.limit_min = bgui::vec2i{80, 0};
        }
    }

    dock.cascade_style();
    update_dock(dock);

    std::size_t tabs = 0;
    for (auto& [lay, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (!element->has_class("dock-tab"))
                continue;
            ++tabs;
            EXPECT_GE(element->processed_width(), 80);
        }
    }
    EXPECT_EQ(tabs, 2u);
}

TEST(DockTest, SingleRemainingTabKeepsItsStripOverflowAndTextHeight) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);

    auto& anchor = dock.add_window("Anchor", bgui::dock_area::center);
    auto& removed = dock.add_window("Removed", bgui::dock_area::center);
    auto configuration = dock.get_configuration();
    configuration.tab_groups.push_back({
        "Anchor",
        "Anchor",
        {"Anchor", "Removed"}
    });
    dock.apply_configuration(configuration);
    dock.cascade_style();
    update_dock(dock);

    ASSERT_TRUE(dock.remove_window(&removed));
    dock.cascade_style();
    update_dock(dock);

    std::size_t tab_count = 0;
    std::size_t overflow_count = 0;
    for (auto& [layer, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-tab")) {
                ++tab_count;
                EXPECT_TRUE(element->has_class("dock-tab-active"));
                auto* tab_layout = element->as_layout();
                ASSERT_NE(tab_layout, nullptr);
                const auto& tab_children = tab_layout->get_elements();
                const auto text_layer = tab_children.find(bgui::layer::base);
                ASSERT_NE(text_layer, tab_children.end());
                ASSERT_FALSE(text_layer->second.empty());
                EXPECT_EQ(
                    element->processed_height(),
                    text_layer->second.front()->processed_height() +
                        element->computed_style.layout.padding.y +
                        element->computed_style.layout.padding.w
                );
            }
            if (element->has_class("dock-tab-overflow"))
                ++overflow_count;
        }
    }
    EXPECT_EQ(tab_count, 1u);
    EXPECT_EQ(overflow_count, 1u);

    const auto restored = dock.get_configuration();
    EXPECT_TRUE(restored.tab_groups.empty());
    EXPECT_TRUE(anchor.is_enabled());

    dock.apply_configuration(restored);
    update_dock(dock);
    tab_count = 0;
    overflow_count = 0;
    for (auto& [layer, elements] : dock.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("dock-tab"))
                ++tab_count;
            if (element->has_class("dock-tab-overflow"))
                ++overflow_count;
        }
    }
    EXPECT_EQ(tab_count, 1u);
    EXPECT_EQ(overflow_count, 1u);
}

// Confirms that dragging a pinned window by its title bar converts it into a
// floating window and re-enables the normal window controls.
TEST(DockTest, PinnedWindowUnpinsAfterDraggingItsHeader) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& panel = dock.add_window("Panel", bgui::dock_area::center);

    auto* close = find_button(panel, "window-close-button");
    ASSERT_NE(close, nullptr);
    EXPECT_FALSE(panel.is_floating());
    EXPECT_FALSE(close->is_enabled());

    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    update_dock(dock);

    auto& context = bgui::get_context();
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    const auto scale = bgui::get_global_scale();
    const int drag_threshold = std::max(12, static_cast<int>(24.f * scale));
    const int drag_step = (drag_threshold + 2) / 3;
    panel.get_title().set_drag({drag_step, 0});
    panel.on_update();
    EXPECT_FALSE(panel.is_floating());
    panel.get_title().set_drag({drag_step, 0});
    panel.on_update();
    EXPECT_FALSE(panel.is_floating());
    panel.get_title().set_drag({drag_step, 0});
    panel.on_update();

    EXPECT_TRUE(panel.is_floating());
    EXPECT_TRUE(close->is_enabled());
    const auto detached_x = panel.processed_x();
    const auto detached_y = panel.processed_y();
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.cascade_style();
    update_dock(dock);
    EXPECT_EQ(panel.processed_rect(), (bgui::vec4i{
        detached_x, detached_y, static_cast<int>(480 * scale), static_cast<int>(360 * scale)}));
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::none;
    dock.cascade_style();
    update_dock(dock);

    bgui::linear* header = nullptr;
    for (auto& [lay, elements] : panel.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("window-header"))
                header = dynamic_cast<bgui::linear*>(element.get());
        }
    }
    ASSERT_NE(header, nullptr);
    bgui::linear* controls = nullptr;
    for (auto& [lay, elements] : header->get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("window-controls"))
                controls = dynamic_cast<bgui::linear*>(element.get());
        }
    }
    ASSERT_NE(controls, nullptr);
    EXPECT_EQ(controls->processed_x() + controls->processed_width(),
              header->processed_x() + header->processed_width());
}

TEST(DockTest, FloatingWindowTrafficLightsMinimizeAndToggleMaximize) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& panel = dock.add<bgui::window>("Panel", true);
    panel.style.layout.require_size(280.f, 190.f);
    panel.set_position(30, 40);
    panel.mark_style_dirty();
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    update_dock(dock);

    const auto initial_rect = panel.processed_rect();
    auto& context = bgui::get_context();
    ASSERT_GT(initial_rect.z, 0);
    ASSERT_GT(initial_rect.w, 0);

    panel.minimize();
    EXPECT_TRUE(panel.is_minimized());
    EXPECT_TRUE(panel.get_title().is_enabled());
    dock.cascade_style();
    update_dock(dock);
    EXPECT_LT(panel.processed_height(), initial_rect.w);

    panel.minimize();
    EXPECT_FALSE(panel.is_minimized());
    dock.cascade_style();
    update_dock(dock);
    EXPECT_EQ(panel.processed_rect().x, initial_rect.x);
    EXPECT_EQ(panel.processed_rect().y, initial_rect.y);
    EXPECT_EQ(panel.processed_rect().z, initial_rect.z);
    EXPECT_EQ(panel.processed_rect().w, initial_rect.w);

    panel.maximize();
    EXPECT_TRUE(panel.is_maximized());
    dock.cascade_style();
    update_dock(dock);
    EXPECT_EQ(panel.processed_rect(), dock.processed_rect());

    panel.maximize();
    EXPECT_FALSE(panel.is_maximized());
    dock.cascade_style();
    update_dock(dock);
    EXPECT_EQ(panel.processed_rect().x, initial_rect.x);
    EXPECT_EQ(panel.processed_rect().y, initial_rect.y);
    EXPECT_EQ(panel.processed_rect().z, initial_rect.z);
    EXPECT_EQ(panel.processed_rect().w, initial_rect.w);
}

// Covers serialization and restoration of the dock state, including legacy config
// parsing as well as regular save/load round-trips.
TEST(DockTest, ConfigurationCanSaveAndRestoreWindowAndDockState) {
    bgui::scoped_interface interface;
    auto& root = bgui::set_layout<bgui::layout>();
    auto& dock = root.add<bgui::dock>();
    auto& left = dock.add_window("Left", bgui::dock_area::left);
    auto& floating = dock.add<bgui::window>("Floating", true);
    floating.set_final_rect(45, 55, 280, 190);

    auto saved = dock.get_configuration();
    saved.left_ratio = 0.31f;
    for (auto& window : saved.windows) {
        if (window.title == "Left")
            window.weight = 0.72f;
        if (window.title == "Floating")
            window.rect = {45, 55, 280, 190};
    }
    dock.apply_configuration(saved);

    const auto config_path = std::filesystem::temp_directory_path() /
        "cpp-bgui-dock-test.cfg";
    ASSERT_TRUE(bgui::save_configuration(config_path.string()));
    std::ifstream saved_file(config_path);
    ASSERT_TRUE(saved_file);
    std::ostringstream saved_contents;
    saved_contents << saved_file.rdbuf();
    saved_file.close();
    EXPECT_NE(saved_contents.str().find("[interface]\n"), std::string::npos);
    EXPECT_NE(saved_contents.str().find("format = \"cpp-bgui-ui\""), std::string::npos);
    EXPECT_NE(saved_contents.str().find("left_ratio = "), std::string::npos);
    EXPECT_NE(saved_contents.str().find("[dock.0.window.0]"), std::string::npos);

    auto changed = dock.get_configuration();
    changed.left_ratio = 0.48f;
    for (auto& window : changed.windows) {
        if (window.title == "Left")
            window.area = bgui::dock_area::right;
        if (window.title == "Floating")
            window.rect = {5, 10, 150, 120};
    }
    dock.apply_configuration(changed);
    ASSERT_TRUE(bgui::load_configuration(config_path.string()));
    std::filesystem::remove(config_path);

    const auto restored = dock.get_configuration();
    EXPECT_NEAR(restored.left_ratio, 0.31f, 0.001f);
    ASSERT_EQ(restored.windows.size(), 2u);
    const auto left_state = std::find_if(restored.windows.begin(), restored.windows.end(), [](const auto& item) {
        return item.title == "Left";
    });
    ASSERT_NE(left_state, restored.windows.end());
    EXPECT_EQ(left_state->area, bgui::dock_area::left);
    EXPECT_NEAR(left_state->weight, 0.72f, 0.001f);

    const auto floating_state = std::find_if(restored.windows.begin(), restored.windows.end(), [](const auto& item) {
        return item.title == "Floating";
    });
    ASSERT_NE(floating_state, restored.windows.end());
    EXPECT_TRUE(floating_state->floating);
    EXPECT_EQ(floating_state->rect.x, 45);
    EXPECT_EQ(floating_state->rect.y, 55);
    EXPECT_EQ(floating_state->rect.z, 280);
    EXPECT_EQ(floating_state->rect.w, 190);
    EXPECT_FALSE(left.is_floating());
    EXPECT_TRUE(floating.is_floating());

    std::ofstream legacy_file(config_path, std::ios::trunc);
    legacy_file << "cpp-bgui-ui 1\n"
                << "1\n"
                << "0.31 0.32 0.24 0.24 2\n"
                << "\"Left\" 0 0.72 0 0 0 0 0\n"
                << "\"Floating\" 4 1 1 45 55 280 190\n";
    legacy_file.close();
    changed.left_ratio = 0.48f;
    dock.apply_configuration(changed);
    ASSERT_TRUE(bgui::load_configuration(config_path.string()));
    EXPECT_NEAR(dock.get_configuration().left_ratio, 0.31f, 0.001f);
    std::filesystem::remove(config_path);
}

// Uses the editor header padding and the mutation/arrange/commit frame cycle.
TEST(DockTest, UndockedContentFollowsWindowMovement) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& panel = dock.add_window("Panel", bgui::dock_area::center);
    for (auto& [layer, elements] : panel.get_elements()) {
        for (auto& element : elements) {
            if (element->has_class("window-header"))
                element->style.layout.padding = bgui::vec4i{0, 4, 0, 4};
        }
    }
    auto& row = panel.add<bgui::linear>(bgui::orientation::horizontal);
    row.style.layout.require_mode(bgui::mode::match_parent, bgui::mode::wrap_content);
    auto& button = row.add<bgui::button>("Content", 0.3f, [] {});
    const auto frame = [&] {
        dock.cascade_style();
        bgui::element::begin_geometry_frame();
        dock.prepare_geometry_frame();
        dock.on_update();
        dock.calculate_content_sizes();
        bgui::element::begin_arranging();
        dock.arrange();
        bgui::element::end_arranging();
        dock.commit_geometry();
        bgui::element::end_geometry_frame();
    };
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    dock.cascade_style();
    frame();
    auto& context = bgui::get_context();
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    panel.get_title().set_drag({100, 100});
    panel.on_update();
    dock.cascade_style();
    frame();
    ASSERT_TRUE(panel.is_floating());
    for (int step = 0; step < 5; ++step) {
        dock.cascade_style();
        frame();
    }
    const auto before = button.processed_rect();
    const auto window_before = panel.processed_rect();
    panel.get_title().set_drag({80, 60});
    frame();
    EXPECT_EQ(panel.processed_x(), window_before.x + 80);
    EXPECT_EQ(button.processed_x(), before.x + 80);
    EXPECT_EQ(button.processed_y(), before.y + 60);
    EXPECT_LE(button.processed_y() + button.processed_height(),
              panel.processed_y() + panel.processed_height());
    const auto settled = button.processed_rect();
    for (int step = 0; step < 5; ++step)
        frame();
    EXPECT_EQ(button.processed_y(), settled.y);
    EXPECT_EQ(button.processed_height(), settled.w);
    context.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::none;
}

TEST(DockTest, TrafficLightsFitInsideControlsAtEveryScale) {
    bgui::scoped_interface interface;
    for (float scale : {1.f, 1.5f, 2.f}) {
        bgui::set_global_scale(scale);
        auto& panel = bgui::get_layout().add<bgui::window>("Controls", 0.3f, true);
        panel.style.layout.require_size(400.f, 240.f);
        bgui::get_context().m_size = {1400, 900};
        for (int frame = 0; frame < 4; ++frame) bgui::on_update();
        auto* controls = panel.get_title().get_parent()->as_layout();
        for (auto& [layer, children] : controls->get_elements()) {
            for (auto& child : children) {
                if (!child->has_class("window-controls")) continue;
                int count = 0;
                for (auto& [button_layer, buttons] : child->as_layout()->get_elements()) {
                    for (auto& button : buttons) {
                        ++count;
                        EXPECT_GE(button->processed_width(), static_cast<int>(12 * scale));
                        EXPECT_LE(button->processed_x() + button->processed_width(),
                                  child->processed_x() + child->processed_width());
                    }
                }
                EXPECT_EQ(count, 3);
            }
        }
    }
    bgui::set_global_scale(1.f);
}

TEST(DockTest, FloatingWindowDragAndCornerResizePublishExactGeometryInSameFrame) {
    for (float scale : {1.f, 1.5f, 2.f}) {
    bgui::scoped_interface interface;
    bgui::set_global_scale(scale);
    auto& io = bgui::get_context();
    io.m_size = {1200, 900};
    io.m_input_map.clear();
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& panel = dock.add<bgui::window>("Geometry", 0.3f, true);
    panel.style.layout.require_size(400.f, 300.f);
    panel.set_position(100, 100);
    auto& row = panel.add<bgui::linear>();
    row.style.layout.require_mode(bgui::mode::match_parent, bgui::mode::match_parent);
    auto& nested = row.add<bgui::linear>();
    nested.style.layout.require_mode(bgui::mode::match_parent, bgui::mode::match_parent);
    auto& wrapped = nested.add<bgui::text>(
        "Text wrapping must return to the same position after resizing the window",
        0.3f);
    wrapped.style.layout.require_mode(bgui::mode::match_parent, bgui::mode::wrap_content);
    auto& button = nested.add<bgui::button>("Content", 0.3f, [] {});
    for (int frame = 0; frame < 5; ++frame) bgui::on_update();
    const auto original_text = wrapped.processed_rect();
    for (int step = 0; step < 5; ++step) {
        const auto before = panel.processed_rect();
        const auto content = button.get_label().processed_rect();
        panel.get_title().set_drag({13, 17});
        bgui::on_update();
        EXPECT_EQ(panel.processed_x(), before.x + 13);
        EXPECT_EQ(panel.processed_y(), before.y + 17);
        EXPECT_EQ(button.get_label().processed_x(), content.x + 13);
        EXPECT_EQ(button.get_label().processed_y(), content.y + 17);
        EXPECT_EQ(wrapped.processed_x(), original_text.x + (step + 1) * 13);
        EXPECT_EQ(wrapped.processed_y(), original_text.y + (step + 1) * 17);
    }
    const auto dragged_panel = panel.processed_rect();
    const auto dragged_text = wrapped.processed_rect();
    bgui::element* corner = nullptr;
    for (auto& [layer, children] : panel.get_elements())
        for (auto& child : children)
            if (child->has_class("resize-left") && child->has_class("resize-top"))
                corner = child.get();
    ASSERT_NE(corner, nullptr);
    for (int step = 0; step < 5; ++step) {
        const auto before = panel.processed_rect();
        corner->set_drag({7, 9});
        bgui::on_update();
        EXPECT_EQ(panel.processed_x(), before.x + 7);
        EXPECT_EQ(panel.processed_y(), before.y + 9);
        EXPECT_EQ(panel.processed_width(), before.z - 7);
        EXPECT_EQ(panel.processed_height(), before.w - 9);
        EXPECT_EQ(panel.processed_x() + panel.processed_width(), before.x + before.z);
        EXPECT_EQ(panel.processed_y() + panel.processed_height(), before.y + before.w);
    }
    for (int step = 0; step < 5; ++step) {
        corner->set_drag({-7, -9});
        bgui::on_update();
    }
    EXPECT_EQ(panel.processed_rect(), dragged_panel);
    EXPECT_EQ(wrapped.processed_rect(), dragged_text);
    }
    bgui::set_global_scale(1.f);
}

// Clear existing work to isolate invalidations introduced by a single operation.
namespace {
    void clear_dock_audit_flags(bgui::element& value) {
        if (auto* child_layout = value.as_layout()) {
            for (auto& [layer, elements] : child_layout->get_elements()) {
                for (auto& child : elements)
                    clear_dock_audit_flags(*child);
            }
        }
        value.clear_layout_dirty();
        value.clear_style_dirty();
    }

    void prepare_audit_dock(bgui::dock& dock) {
        dock.compute_style();
        dock.process_required_size({900, 600});
        dock.set_final_rect(0, 0, 900, 600);
        dock.cascade_style();
        update_dock(dock);
    }
}

TEST(DockTest, IdleTabsShouldKeepLayoutClean) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& anchor = dock.add_window("Anchor");
    auto& other = dock.add_window("Other");
    dock.merge_window_as_tab(anchor, other);
    prepare_audit_dock(dock);
    clear_dock_audit_flags(dock);

    for (int frame = 0; frame < 3; ++frame) {
        dock.on_update();
        EXPECT_FALSE(dock.is_layout_dirty());
    }
}

TEST(DockTest, AfterDetachIdleArrangeShouldKeepLayoutClean) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& anchor = dock.add_window("Anchor");
    auto& other = dock.add_window("Other");
    dock.merge_window_as_tab(anchor, other);
    prepare_audit_dock(dock);
    other.set_floating(true);
    update_dock(dock);
    clear_dock_audit_flags(dock);

    for (int frame = 0; frame < 3; ++frame) {
        // Even when arrange is needed, hiding already hidden targets must not
        // schedule another layout pass.
        dock.mark_layout_dirty();
        update_dock(dock);
        EXPECT_FALSE(dock.is_layout_dirty());
    }
    EXPECT_TRUE(other.is_floating());
}

TEST(DockTest, DetachKeepsOneActiveWindowInTheRemainingGroup) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& anchor = dock.add_window("Anchor");
    auto& second = dock.add_window("Second");
    auto& third = dock.add_window("Third");
    dock.merge_window_as_tab(anchor, second);
    dock.merge_window_as_tab(anchor, third);
    prepare_audit_dock(dock);
    EXPECT_FALSE(anchor.is_enabled());
    EXPECT_FALSE(second.is_enabled());
    EXPECT_TRUE(third.is_enabled());

    third.set_floating(true);
    dock.on_update();

    EXPECT_TRUE(anchor.is_enabled());
    EXPECT_FALSE(second.is_enabled());
    EXPECT_TRUE(third.is_enabled());
    const auto config = dock.get_configuration();
    ASSERT_EQ(config.tab_groups.size(), 1u);
    EXPECT_EQ(config.tab_groups.front().windows, (std::vector<std::string>{"Anchor", "Second"}));
}

TEST(DockTest, GenericRemovalRepairsTabbedWindowReferences) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& first = dock.add_window("First", bgui::dock_area::center);
    auto& second = dock.add_window("Second", bgui::dock_area::center);
    auto& third = dock.add_window("Third", bgui::dock_area::center);
    dock.merge_window_as_tab(first, second);
    dock.merge_window_as_tab(first, third);
    dock.focus_window(&first);
    // Removal through panel_content/layout must be safe as well as remove_window.
    ASSERT_TRUE(static_cast<bgui::layout&>(dock).remove(&first));
    auto config = dock.get_configuration();
    ASSERT_EQ(config.windows.size(), 2u);
    ASSERT_EQ(config.tab_groups.size(), 1u);
    EXPECT_EQ(config.tab_groups.front().windows.size(), 2u);
    dock.on_update();
    ASSERT_TRUE(static_cast<bgui::layout&>(dock).remove(&second));
    dock.on_update();
    EXPECT_TRUE(third.is_enabled());
    ASSERT_TRUE(static_cast<bgui::layout&>(dock).remove(&third));
    dock.on_update();
    EXPECT_TRUE(dock.get_configuration().windows.empty());
}

TEST(DockTest, QueuedTabSelectionSurvivesGenericWindowRemoval) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& first = dock.add_window("First", bgui::dock_area::center);
    dock.add_window("Second", bgui::dock_area::center);
    dock.get_configuration();
    bgui::element* tab = nullptr;
    for (auto& [layer, elements] : dock.get_elements())
        for (auto& candidate : elements)
            if (candidate->has_class("dock-tab")) {
                tab = candidate.get();
                break;
            }
    ASSERT_NE(tab, nullptr);
    tab->on_released();
    ASSERT_TRUE(static_cast<bgui::layout&>(dock).remove(&first));
    bgui::on_update();
    EXPECT_EQ(dock.get_configuration().windows.size(), 1u);
}

TEST(DockTest, ReplacingRootCancelsQueuedTabSelection) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.add_window("First", bgui::dock_area::center);
    dock.get_configuration();
    bgui::element* tab = nullptr;
    for (auto& [layer, elements] : dock.get_elements())
        for (auto& candidate : elements)
            if (candidate->has_class("dock-tab"))
                tab = candidate.get();
    ASSERT_NE(tab, nullptr);
    tab->on_released();
    bgui::set_layout<bgui::layout>();
    EXPECT_NO_THROW(bgui::on_update());
}

TEST(DockTest, ActiveTabCollapsesAndFocusRestoresContent) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& window = dock.add_window("Panel", bgui::dock_area::center);
    dock.get_configuration();
    bgui::element* tab = nullptr;
    for (auto& [layer, elements] : dock.get_elements())
        for (auto& candidate : elements)
            if (candidate->has_class("dock-tab")) tab = candidate.get();
    ASSERT_NE(tab, nullptr);
    tab->on_released();
    bgui::on_update();
    dock.on_update();
    EXPECT_FALSE(window.is_enabled());
    EXPECT_TRUE(tab->is_enabled());
    tab->on_released();
    bgui::on_update();
    dock.on_update();
    EXPECT_TRUE(window.is_enabled());
    auto* overflow = find_button(dock, "dock-tab-overflow");
    ASSERT_NE(overflow, nullptr);
    overflow->on_released();
    bgui::on_update();
    bool open = false;
    for (auto& [layer, elements] : overflow->get_elements())
        for (auto& child : elements)
            if (child->has_class("context-menu-popup")) open = child->is_enabled();
    EXPECT_TRUE(open);
}

TEST(DockTest, CollapsedBottomDockReturnsSpaceAndRestoresRatio) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.compute_style();
    dock.process_required_size({900, 600});
    dock.set_final_rect(0, 0, 900, 600);
    auto& center = dock.add_window("Center", bgui::dock_area::center);
    auto& bottom = dock.add_window("Bottom", bgui::dock_area::bottom);
    dock.cascade_style();
    update_dock(dock);
    const int original = center.processed_height();
    auto* overflow = find_button(dock, "dock-tab-overflow");
    for (auto& [layer, elements] : dock.get_elements())
        for (auto& child : elements)
            if (child->has_class("dock-tab-overflow") && child->processed_y() > 300)
                overflow = dynamic_cast<bgui::button*>(child.get());
    ASSERT_NE(overflow, nullptr);
    auto* action = find_button(*overflow, "context-menu-option");
    ASSERT_NE(action, nullptr);
    action->on_released();
    bgui::on_update();
    dock.set_final_rect(0, 0, 900, 600);
    update_dock(dock);
    EXPECT_FALSE(bottom.is_enabled());
    EXPECT_GT(center.processed_height(), original);
    dock.focus_window(&bottom);
    update_dock(dock);
    EXPECT_TRUE(bottom.is_enabled());
    EXPECT_EQ(center.processed_height(), original);
}

TEST(DockTest, DragReleaseDoesNotCollapseTab) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& window = dock.add_window("Panel", bgui::dock_area::center);
    dock.get_configuration();
    bgui::element* tab = nullptr;
    for (auto& [layer, elements] : dock.get_elements())
        for (auto& candidate : elements)
            if (candidate->has_class("dock-tab")) tab = candidate.get();
    ASSERT_NE(tab, nullptr);
    tab->set_drag({2, 0});
    dock.on_update();
    tab->on_released();
    bgui::on_update();
    dock.on_update();
    EXPECT_TRUE(window.is_enabled());
}

TEST(DockTest, OverflowCanSelectNextTabAndFloatIt) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& first = dock.add_window("First", bgui::dock_area::center);
    auto& second = dock.add_window("Second", bgui::dock_area::center);
    dock.merge_window_as_tab(first, second);
    dock.focus_window(&first);
    dock.on_update();
    auto* overflow = find_button(dock, "dock-tab-overflow");
    ASSERT_NE(overflow, nullptr);
    std::vector<bgui::button*> options;
    for (auto& [layer, elements] : overflow->get_elements())
        for (auto& child : elements)
            if (child->has_class("context-menu-popup"))
                for (auto& [menu_layer, items] : child->as_layout()->get_elements())
                    for (auto& item : items)
                        if (auto* button = dynamic_cast<bgui::button*>(item.get())) options.push_back(button);
    ASSERT_EQ(options.size(), 3u);
    options[1]->on_released();
    bgui::on_update();
    dock.on_update();
    EXPECT_FALSE(first.is_enabled());
    EXPECT_TRUE(second.is_enabled());
    options[2]->on_released();
    bgui::on_update();
    dock.on_update();
    EXPECT_TRUE(second.is_floating());
    EXPECT_TRUE(first.is_enabled());
}

TEST(DockTest, CollapsedSideTabsAreSquareAndReleaseWidth) {
    for (const auto area : {bgui::dock_area::left, bgui::dock_area::right}) {
        for (bool with_center : {false, true}) {
            bgui::scoped_interface interface;
            bgui::get_context().m_size = {900, 600};
            auto& dock = bgui::get_layout().add<bgui::dock>();
            auto& side = dock.add_window("Side", area);
            auto& sibling = dock.add_window("Sibling", area);
            auto& neighbor = dock.add_window("Neighbor", with_center
                ? bgui::dock_area::center
                : (area == bgui::dock_area::left ? bgui::dock_area::right : bgui::dock_area::left));
            dock.merge_window_as_tab(side, sibling);
            dock.focus_window(&side);
            for (int i = 0; i < 4; ++i) bgui::on_update();
            const int before = neighbor.processed_width();
            auto* active = find_tab(dock, "Side");
            ASSERT_NE(active, nullptr);
            active->on_released();
            for (int i = 0; i < 4; ++i) bgui::on_update();
            EXPECT_FALSE(side.is_enabled());
            EXPECT_EQ(active->processed_width(), active->processed_height());
            EXPECT_GT(neighbor.processed_width(), before);
            auto* overflow = find_button(dock, "dock-tab-overflow");
            ASSERT_NE(overflow, nullptr);
            EXPECT_EQ(overflow->processed_width(), overflow->processed_height());
            bool has_dot = false;
            for (auto& [layer, elements] : active->as_layout()->get_elements())
                for (auto& element : elements)
                    has_dot |= element->has_class("dock-tab-compact-dot") && element->is_enabled();
            EXPECT_TRUE(has_dot);
            active->on_released();
            for (int i = 0; i < 4; ++i) bgui::on_update();
            EXPECT_TRUE(side.is_enabled());
        }
    }
}

TEST(DockTest, VerticalDocksCollapseWithCenterOrOppositeNeighbor) {
    for (float scale : {1.f, 1.5f}) {
        for (auto area : {bgui::dock_area::top, bgui::dock_area::bottom}) {
            for (bool with_center : {false, true}) {
                bgui::scoped_interface interface;
                bgui::set_global_scale(scale);
                bgui::get_context().m_size = {900, 600};
                auto& dock = bgui::get_layout().add<bgui::dock>();
                auto& panel = dock.add_window("Panel", area);
                auto& neighbor = dock.add_window("Neighbor", with_center
                    ? bgui::dock_area::center
                    : (area == bgui::dock_area::top ? bgui::dock_area::bottom : bgui::dock_area::top));
                for (int i = 0; i < 4; ++i) bgui::on_update();
                const int before = neighbor.processed_height();
                auto* tab = find_tab(dock, "Panel");
                ASSERT_NE(tab, nullptr);
                tab->on_released();
                for (int i = 0; i < 4; ++i) bgui::on_update();
                EXPECT_FALSE(panel.is_enabled());
                EXPECT_GT(neighbor.processed_height(), before);
                tab->on_released();
                for (int i = 0; i < 4; ++i) bgui::on_update();
                EXPECT_TRUE(panel.is_enabled());
                EXPECT_EQ(neighbor.processed_height(), before);
            }
        }
    }
    bgui::set_global_scale(1.f);
}

TEST(DockTest, OverflowMenuStaysInsideViewportNearBottomEdge) {
    bgui::scoped_interface interface;
    bgui::get_context().m_size = {480, 320};
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.add_window("Bottom", bgui::dock_area::bottom);
    dock.add_window("Center", bgui::dock_area::center);
    for (int i = 0; i < 4; ++i) bgui::on_update();
    auto* overflow = find_button(dock, "dock-tab-overflow");
    ASSERT_NE(overflow, nullptr);
    overflow->on_released();
    for (int i = 0; i < 2; ++i) bgui::on_update();
    bool found = false;
    for (auto& element : overflow->get_elements()[bgui::layer::overlay]) {
        if (!element->has_class("context-menu-popup")) continue;
        found = true;
        EXPECT_TRUE(element->is_enabled());
        EXPECT_GE(element->processed_x(), 0);
        EXPECT_GE(element->processed_y(), 0);
        EXPECT_LE(element->processed_x() + element->processed_width(), 480);
        EXPECT_LE(element->processed_y() + element->processed_height(), 320);
    }
    EXPECT_TRUE(found);
}

TEST(DockTest, OverflowMenuDrawsAboveWindowAndAcceptsMouseSelection) {
    bgui::scoped_interface interface;
    auto& io = bgui::get_context();
    io.m_size = {900, 600};
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& panel = dock.add_window("Panel", bgui::dock_area::center);
    for (int i = 0; i < 4; ++i) bgui::on_update();
    auto* overflow = find_button(dock, "dock-tab-overflow");
    ASSERT_NE(overflow, nullptr);
    overflow->on_released();
    for (int i = 0; i < 2; ++i) bgui::on_update();

    const auto& elements = dock.get_elements()[bgui::layer::base];
    const auto window_it = std::find_if(elements.begin(), elements.end(),
        [&panel](const auto& item) { return item.get() == &panel; });
    const auto overflow_it = std::find_if(elements.begin(), elements.end(),
        [overflow](const auto& item) { return item.get() == overflow; });
    ASSERT_NE(window_it, elements.end());
    ASSERT_NE(overflow_it, elements.end());
    EXPECT_LT(window_it, overflow_it);

    bgui::button* collapse = nullptr;
    for (auto& item : overflow->get_elements()[bgui::layer::overlay]) {
        if (!item->has_class("context-menu-popup")) continue;
        for (auto& option : item->as_layout()->get_elements()[bgui::layer::base]) {
            auto* button = dynamic_cast<bgui::button*>(option.get());
            if (button && button->get_label().get_buffer() == "Expand / collapse")
                collapse = button;
        }
    }
    ASSERT_NE(collapse, nullptr);
    const bgui::vec2i point{collapse->processed_x() + collapse->processed_width() / 2,
        collapse->processed_y() + collapse->processed_height() / 2};
    io.m_mouse_left_events.push_back({bgui::input_action::press, point});
    io.m_mouse_left_events.push_back({bgui::input_action::release, point});
    bgui::on_update();
    bgui::on_update();
    EXPECT_FALSE(panel.is_enabled());
}

TEST(DockTest, MultipleSideTabsCollapseToTheirOriginalHeaderHeight) {
    bgui::scoped_interface interface;
    bgui::get_context().m_size = {900, 600};
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& first = dock.add_window("First", bgui::dock_area::left);
    auto& second = dock.add_window("Second", bgui::dock_area::left);
    dock.merge_window_as_tab(first, second);
    dock.focus_window(&first);
    for (int i = 0; i < 4; ++i) bgui::on_update();
    auto* first_tab = find_tab(dock, "First");
    auto* second_tab = find_tab(dock, "Second");
    ASSERT_NE(first_tab, nullptr);
    ASSERT_NE(second_tab, nullptr);
    for (auto* tab : {first_tab, second_tab}) {
        tab->style.layout.padding = bgui::vec4i{8, 4, 8, 4};
        tab->mark_style_dirty();
    }
    for (int i = 0; i < 2; ++i) bgui::on_update();
    const int header_height = first_tab->processed_height();
    ASSERT_GT(header_height, 0);
    first_tab->on_released();
    for (int i = 0; i < 4; ++i) bgui::on_update();
    EXPECT_EQ(first_tab->processed_width(), header_height);
    EXPECT_EQ(first_tab->processed_height(), header_height);
    EXPECT_EQ(second_tab->processed_width(), header_height);
    EXPECT_EQ(second_tab->processed_height(), header_height);
    EXPECT_EQ(second_tab->processed_y(), first_tab->processed_y() + header_height);
    EXPECT_FALSE(first.is_enabled());
    EXPECT_FALSE(second.is_enabled());
    second_tab->on_released();
    for (int i = 0; i < 4; ++i) bgui::on_update();
    EXPECT_TRUE(second.is_enabled());
    EXPECT_FALSE(first.is_enabled());
}

TEST(DockTest, FloatingOneTabPreservesRemainingGroupAndNestedSplit) {
    for (bool float_anchor : {false, true}) {
        bgui::scoped_interface interface;
        auto& dock = bgui::get_layout().add<bgui::dock>();
        auto& first = dock.add_window("First");
        auto& second = dock.add_window("Second");
        auto& third = dock.add_window("Third");
        dock.add_window("Below");
        auto config = dock.get_configuration();
        config.splits.push_back({"First", "Below", false, true, .5f});
        config.tab_groups = {{"First", "Second", {"First", "Second", "Third"}}};
        dock.apply_configuration(config);
        (float_anchor ? first : second).set_floating(true);
        config = dock.get_configuration();
        ASSERT_EQ(config.splits.size(), 1u);
        EXPECT_EQ(config.splits[0].anchor, float_anchor ? "Second" : "First");
        const auto group = std::find_if(config.tab_groups.begin(), config.tab_groups.end(),
            [](const auto& value) { return value.windows.size() == 2; });
        ASSERT_NE(group, config.tab_groups.end());
        EXPECT_EQ(group->windows.back(), "Third");
        EXPECT_FALSE(third.is_floating());
        prepare_audit_dock(dock);
        const float before = dock.get_configuration().splits.front().ratio;
        for (auto& child : dock.get_elements()[bgui::layer::base]) {
            if (!child->has_class("dock-splitter") || !child->is_enabled()) continue;
            if (child->processed_width() < child->processed_height()) continue;
            child->set_drag({0, 20});
            child->on_update();
        }
        EXPECT_NE(dock.get_configuration().splits.front().ratio, before);
    }
}

TEST(DockTest, OverflowControlsStayBelowEveryFloatingWindow) {
    bgui::scoped_interface interface;
    bgui::get_context().m_size = {900, 600};
    auto& dock = bgui::get_layout().add<bgui::dock>();
    dock.add_window("Docked");
    auto& floating = dock.add<bgui::window>("Floating", .3f, true);
    for (int i = 0; i < 4; ++i) bgui::on_update();
    const auto& elements = dock.get_elements()[bgui::layer::base];
    const auto floater = std::find_if(elements.begin(), elements.end(),
        [&floating](const auto& item) { return item.get() == &floating; });
    for (auto it = elements.begin(); it != elements.end(); ++it)
        if ((*it)->has_class("dock-tab-overflow")) EXPECT_LT(it, floater);
}

TEST(DockTest, VerticalSplitInTopDockShrinksAndKeepsLastCollapsedPanelExpanded) {
    bgui::scoped_interface interface;
    bgui::get_context().m_size = {900, 600};
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& first = dock.add_window("First", bgui::dock_area::top);
    auto& second = dock.add_window("Second", bgui::dock_area::top);
    dock.add_window("Center");
    auto config = dock.get_configuration();
    config.splits.push_back({"First", "Second", false, true, .5f});
    dock.apply_configuration(config);
    for (int i = 0; i < 4; ++i) bgui::on_update();
    const int original = second.processed_height();
    auto* first_tab = find_tab(dock, "First");
    auto* second_tab = find_tab(dock, "Second");
    ASSERT_NE(first_tab, nullptr);
    ASSERT_NE(second_tab, nullptr);
    first_tab->on_released();
    for (int i = 0; i < 4; ++i) bgui::on_update();
    EXPECT_FALSE(first.is_enabled());
    EXPECT_GT(second.processed_height(), original);
    second_tab->on_released();
    for (int i = 0; i < 4; ++i) bgui::on_update();
    EXPECT_TRUE(second.is_enabled());
    EXPECT_FALSE(first.is_enabled());
}

TEST(DockTest, FloatingSizeSurvivesDockingAndDockResize) {
    bgui::scoped_interface interface;
    bgui::get_context().m_size = {900, 600};
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& value = dock.add<bgui::window>("Floating", .3f, true);
    value.style.layout.require_size(310, 230);
    for (int i = 0; i < 4; ++i) bgui::on_update();
    const auto original = value.processed_size();
    value.set_floating(false);
    for (int i = 0; i < 4; ++i) bgui::on_update();
    EXPECT_NE(value.processed_size(), original);
    value.set_floating(true);
    for (int i = 0; i < 4; ++i) bgui::on_update();
    EXPECT_EQ(value.processed_size(), original);
}

TEST(DockTest, CyclesTabsInFocusedGroupAndClearsFocusOnRemoval) {
    bgui::scoped_interface interface;
    auto& dock = bgui::get_layout().add<bgui::dock>();
    auto& scene = dock.add_window("Scene");
    auto& game = dock.add_window("Game");
    auto& inspector = dock.add_window("Inspector", bgui::dock_area::right);
    dock.merge_window_as_tab(scene, game);
    update_dock(dock);
    dock.focus_window(&scene);
    EXPECT_TRUE(dock.cycle_tab());
    EXPECT_EQ(dock.focused_window(), &game);
    EXPECT_TRUE(game.is_enabled());
    EXPECT_FALSE(scene.is_enabled());
    EXPECT_TRUE(dock.cycle_tab(true));
    EXPECT_EQ(dock.focused_window(), &scene);
    ASSERT_TRUE(dock.remove_window(&scene));
    EXPECT_EQ(dock.focused_window(), &game);
    EXPECT_FALSE(dock.cycle_tab());
    EXPECT_TRUE(inspector.is_enabled());
}
