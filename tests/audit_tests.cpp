#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <utility>
#include "bgui.hpp"
#include "os/asset_manager.hpp"

std::u32string utf8_to_utf32(const std::string&, std::vector<size_t>*);

namespace {
class style_probe : public bgui::layout {
public:
    int visits = 0;
    bgui::layout* as_layout() override { ++visits; return this; }
};
class triangle_probe : public bgui::element {
public:
    int draws = 0;
    void get_requires(bgui::draw_data* data) override {
        ++draws;
        data->m_draw_list.add_triangle({0, 0}, {100, 0}, {0, 100});
    }
};
}

TEST(AuditTest, StoredFontsKeepTheirConfiguredResolution) {
    bgui::font value;
    auto& stored = bgui::asset_manager::get_instance().store_font(
        "audit-resolution-test",
        96,
        std::move(value)
    );
    EXPECT_EQ(stored.resolution, 96u);
}

#ifdef BGUI_USE_FREETYPE
TEST(AuditTest, GlobalScaleLoadsFontAtlasAtMatchingResolution) {
    bgui::scoped_interface interface;
    struct scale_guard {
        float previous = bgui::get_global_scale();
        ~scale_guard() { bgui::set_global_scale(previous); }
    } restore_scale;

    auto& fonts = bgui::font_manager::get_instance();
    bgui::set_global_scale(1.5f);
    ASSERT_EQ(bgui::font_manager::current_resolution(), 96u);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (!fonts.has_font("nerd_font", 96) &&
           std::chrono::steady_clock::now() < deadline) {
        bgui::load_font_queue();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ASSERT_TRUE(fonts.has_font("nerd_font", 96));
    EXPECT_EQ(fonts.get_font("nerd_font").resolution, 96u);
}

TEST(AuditTest, ExplicitDefaultFontSelectionSurvivesScaleChange) {
    bgui::scoped_interface interface;
    struct scale_guard {
        float previous = bgui::get_global_scale();
        ~scale_guard() { bgui::set_global_scale(previous); }
    } restore_scale;

    bgui::set_global_scale(1.f);
    auto& fonts = bgui::font_manager::get_instance();
    const auto path = bgui::asset_manager::get_instance().resolve_asset_path(
        "fonts/3270NerdFont-Regular.ttf");
    bgui::ft_load_font("scale-default-selection", path,
        bgui::font_manager::m_default_resolution);
    fonts.set_default_font("scale-default-selection");
    bgui::set_global_scale(1.5f);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while ((!fonts.has_font("scale-default-selection", 96) ||
            !fonts.has_font("default", 96)) &&
           std::chrono::steady_clock::now() < deadline) {
        bgui::load_font_queue();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    ASSERT_TRUE(fonts.has_font("scale-default-selection", 96));
    ASSERT_TRUE(fonts.has_font("default", 96));
    EXPECT_EQ(&fonts.get_font("default", 96),
        &fonts.get_font("scale-default-selection", 96));
}

TEST(AuditTest, FreeTypeSupportsRepeatedSetupShutdownAndInterfaceScopes) {
    for (int cycle = 0; cycle < 3; ++cycle) {
        bgui::scoped_interface interface;
        bgui::set_up_freetype();
        bgui::shutdown_freetype();
        bgui::shutdown_freetype();
        bgui::set_up_freetype();
        const auto& font = bgui::ft_load_font(
            "lifecycle-" + std::to_string(cycle),
            bgui::asset_manager::get_instance().resolve_asset_path("fonts/3270NerdFont-Regular.ttf"),
            bgui::font_manager::m_default_resolution);
        EXPECT_GT(font.atlas.m_size.x, 0);
    }
}
#endif

TEST(AuditTest, StyleInvalidationVisitsNestedLayoutsOnce) {
    bgui::scoped_interface interface;
    style_probe root;
    std::vector<style_probe*> children;
    auto* parent = &root;
    for (int depth = 0; depth < 8; ++depth) {
        parent = &parent->add<style_probe>();
        children.push_back(parent);
    }
    for (auto* child : children) {
        child->visits = 0;
        child->clear_style_dirty();
    }
    root.mark_style_dirty();
    for (auto* child : children) {
        EXPECT_EQ(child->visits, 1);
        EXPECT_TRUE(child->is_style_dirty());
    }
}

TEST(AuditTest, RenderCacheTracksPrimitiveClipState) {
    bgui::scoped_interface interface;
    triangle_probe triangle;
    bgui::draw_data initial;
    initial.m_clip_rect = {0, 0, 100, 100};
    triangle.get_cached_requires(&initial);
    ASSERT_EQ(initial.m_draw_list.get_vertices().size(), 3U);

    bgui::draw_data clipped;
    clipped.m_clip_rect = initial.m_clip_rect;
    clipped.m_draw_list.set_clip_rect({0, 0, 10, 10});
    triangle.get_cached_requires(&clipped);
    for (const auto& vertex : clipped.m_draw_list.get_vertices()) {
        EXPECT_LE(vertex.m_position.x, 10.f);
        EXPECT_LE(vertex.m_position.y, 10.f);
    }
    bgui::draw_data same_clip;
    same_clip.m_clip_rect = initial.m_clip_rect;
    same_clip.m_draw_list.set_clip_rect({0, 0, 10, 10});
    triangle.get_cached_requires(&same_clip);
    EXPECT_EQ(triangle.draws, 2);
    bgui::draw_data wider;
    wider.m_clip_rect = initial.m_clip_rect;
    wider.m_draw_list.set_clip_rect({0, 0, 20, 20});
    triangle.get_cached_requires(&wider);
    float max_x = 0;
    for (const auto& vertex : wider.m_draw_list.get_vertices())
        max_x = std::max(max_x, vertex.m_position.x);
    EXPECT_FLOAT_EQ(max_x, 20.f);
    bgui::draw_data unclipped;
    unclipped.m_clip_rect = initial.m_clip_rect;
    triangle.get_cached_requires(&unclipped);
    ASSERT_EQ(unclipped.m_draw_list.get_vertices().size(), 3U);
    EXPECT_FLOAT_EQ(unclipped.m_draw_list.get_vertices()[1].m_position.x, 100.f);
}

TEST(AuditTest, Utf8RejectsInvalidSequencesWithoutReadingPastInput) {
    for (const auto& input : {std::string("\xF0"), std::string("\xE2\x82"),
                             std::string("\xC0\xAF"), std::string("\xED\xA0\x80"),
                             std::string("\xF4\x90\x80\x80"), std::string("\x80"),
                             std::string("\xE2" "A")}) {
        std::vector<size_t> lengths;
        auto decoded = utf8_to_utf32(input, &lengths);
        ASSERT_EQ(decoded.size(), lengths.size());
        EXPECT_EQ(decoded.front(), U'\uFFFD');
        size_t consumed = 0;
        for (auto length : lengths) consumed += length;
        EXPECT_EQ(consumed, input.size());
    }
    for (int byte = 0x80; byte <= 0xFF; ++byte) {
        std::string input(64, 'a');
        input.push_back(static_cast<char>(byte));
        input.shrink_to_fit();
        std::vector<size_t> consumed;
        const auto decoded = utf8_to_utf32(input, &consumed);
        EXPECT_EQ(decoded, std::u32string(64, U'a') + U'\uFFFD');
        EXPECT_EQ(consumed, std::vector<size_t>(65, 1));
    }
    std::vector<size_t> lengths;
    EXPECT_EQ(utf8_to_utf32("A\xC3\xA7\xF0\x9F\x98\x80", &lengths), U"Aç😀");
    EXPECT_EQ(lengths, (std::vector<size_t>{1, 2, 4}));
}

TEST(AuditTest, ScaleChangeDuringUpdateReflowsInTheSameFrame) {
    bgui::scoped_interface interface;
    bgui::set_global_scale(1.f);
    auto& element = bgui::get_layout().add<bgui::element>();
    element.style.layout.require_size(100.f, 40.f);
    bgui::on_update();
    bgui::get_draw_data()->m_quad_requires = {};
    bgui::get_draw_data()->m_draw_list.clear();
    class zoom_on_update : public bgui::element {
        void on_update() override { bgui::set_global_scale(1.1f); }
    };
    bgui::get_layout().add<zoom_on_update>();
    bgui::on_update();
    EXPECT_EQ(element.processed_width(), 110);
    EXPECT_EQ(element.processed_height(), 44);
    bgui::set_global_scale(1.f);
}

TEST(AuditTest, ScaleCascadeDoesNotRepeatedlyInvalidateDirtyDescendants) {
    bgui::scoped_interface interface;
    bgui::set_global_scale(1.f);
    auto* parent = &bgui::get_layout();
    std::vector<style_probe*> nodes;
    for (int depth = 0; depth < 16; ++depth) {
        auto& node = parent->add<style_probe>();
        node.style.layout.require_size(100.f, 40.f);
        nodes.push_back(&node);
        parent = &node;
    }
    bgui::cascade_style();
    bgui::set_global_scale(1.1f);
    for (auto* node : nodes) node->visits = 0;
    bgui::cascade_style();
    for (auto* node : nodes) {
        EXPECT_LE(node->visits, 3);
        EXPECT_FALSE(node->is_style_dirty());
        EXPECT_FLOAT_EQ(node->computed_style.layout.size.x, 110.f);
    }
    bgui::set_global_scale(1.f);
}

TEST(AuditTest, UnchangedScaleDoesNotInvalidateStyles) {
    bgui::scoped_interface interface;
    bgui::set_global_scale(2.f);
    bgui::cascade_style();
    ASSERT_FALSE(bgui::get_layout().is_style_dirty());
    bgui::set_global_scale(2.f);
    EXPECT_FALSE(bgui::get_layout().is_style_dirty());
    bgui::set_global_scale(1.f);
}

namespace {
class measurement_probe final : public bgui::text {
public:
    int measurements{};
    measurement_probe() : bgui::text("stable", .3f) {}
    void calc_content_size(const bgui::layer& layer) override {
        ++measurements;
        bgui::text::calc_content_size(layer);
    }
};
}

TEST(AuditTest, ChangingOneTextDoesNotMeasureCleanSiblings) {
    bgui::scoped_interface interface;
    auto& root = bgui::get_layout();
    auto& first = root.add<measurement_probe>();
    auto& second = root.add<measurement_probe>();
    bgui::on_update();
    first.measurements = second.measurements = 0;
    auto* data = bgui::get_draw_data();
    data->m_quad_requires = {};
    data->m_draw_list.clear();
    first.set_buffer("changed content");
    bgui::on_update();
    EXPECT_GT(first.measurements, 0);
    EXPECT_EQ(second.measurements, 0);
}

#ifdef BGUI_USE_FREETYPE
TEST(AuditTest, TextWrapUsesWidgetBoundsAtGlobalScale) {
    bgui::scoped_interface interface;
    struct scale_guard {
        float previous = bgui::get_global_scale();
        ~scale_guard() { bgui::set_global_scale(previous); }
    } restore_scale;

    const auto font_path = bgui::asset_manager::get_instance().resolve_asset_path(
        "fonts/3270NerdFont-Regular.ttf");
    auto& fonts = bgui::font_manager::get_instance();
    bgui::ft_load_font("bounded-text-test", font_path,
        bgui::font_manager::m_default_resolution);
    fonts.set_default_font("bounded-text-test");

    auto& root = bgui::get_layout().add<bgui::linear>(bgui::orientation::vertical);
    root.style.layout.require_width(bgui::mode::pixel, 120.f);
    root.style.layout.require_height(bgui::mode::wrap_content);
    auto& label = root.add<bgui::text>(
        "Interface text that must remain inside its widget bounds", .3f);
    label.style.visual.font = "bounded-text-test";
    label.style.layout.require_width(bgui::mode::match_parent);
    label.style.layout.require_height(bgui::mode::wrap_content);
    label.set_wrap(true);
    auto& explicitly_sized = root.add<bgui::text>(
        "Explicitly sized text remains within its own bounds", .3f);
    explicitly_sized.style.visual.font = "bounded-text-test";
    explicitly_sized.style.layout.require_width(bgui::mode::pixel, 64.f);
    explicitly_sized.style.layout.require_height(bgui::mode::wrap_content);
    explicitly_sized.set_wrap(true);

    for (const float scale : {1.25f, 1.5f, 2.f}) {
        bgui::set_global_scale(scale);
        bgui::on_update();
        EXPECT_LE(label.processed_width(), 120.f * scale);
        EXPECT_LE(label.get_text_width(label.get_buffer()), label.processed_width());
        EXPECT_GT(label.get_content_size().y, 0);
        EXPECT_LE(explicitly_sized.get_content_size().x,
            explicitly_sized.processed_width());
    }
    bgui::set_global_scale(1.f);
}

TEST(AuditTest, TextWrapUsesAvailableParentWidth) {
    bgui::scoped_interface interface;
    struct scale_guard {
        float previous = bgui::get_global_scale();
        ~scale_guard() { bgui::set_global_scale(previous); }
    } restore_scale;

    bgui::set_global_scale(1.f);
    const auto font_path = bgui::asset_manager::get_instance().resolve_asset_path(
        "fonts/3270NerdFont-Regular.ttf");
    auto& fonts = bgui::font_manager::get_instance();
    bgui::ft_load_font("parent-width-wrap-test", font_path,
        bgui::font_manager::m_default_resolution);
    fonts.set_default_font("parent-width-wrap-test");

    auto& panel = bgui::get_layout().add<bgui::linear>(bgui::orientation::vertical);
    panel.style.layout.require_width(bgui::mode::pixel, 240.f);
    panel.style.layout.require_height(bgui::mode::pixel, 300.f);
    auto& label = panel.add<bgui::text>(
        "This text must wrap using the available width of its parent layout", .3f);
    label.style.visual.font = "parent-width-wrap-test";
    label.set_wrap(true);

    bgui::on_update();

    EXPECT_EQ(label.computed_style.layout.size_mode.x, bgui::mode::pixel);
    EXPECT_FLOAT_EQ(label.computed_style.layout.size.x, 0.f);
    EXPECT_GT(label.get_content_size().x, 15);
    EXPECT_LE(label.get_content_size().x, panel.processed_width());
}
#endif

namespace {
class click_probe : public bgui::element {
public:
    int& clicks;
    bool remove_on_click;
    click_probe(int& count, bool remove_self) : clicks(count), remove_on_click(remove_self) {
        receives_input(true);
        style.layout.require_size(50, 50);
    }

    void on_clicked() override {
        ++clicks;
        if (remove_on_click)
            get_parent()->remove(this);
    }
};

void click_at_origin() {
    auto& io = bgui::get_context();
    io.m_mouse_position = {10, 10};
    io.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    bgui::on_update();
    io.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::release;
    bgui::on_update();
}
}

TEST(AuditTest, WidgetCanRemoveItselfDuringClick) {
    bgui::scoped_interface interface;
    int clicks = 0;
    auto& root = bgui::get_layout();
    root.add<click_probe>(clicks, true);
    bgui::on_update();
    click_at_origin();
    EXPECT_EQ(clicks, 1);
    EXPECT_EQ(bgui::get_mouse_target(), nullptr);
    EXPECT_TRUE(root.get_elements().at(bgui::layer::base).empty());
}

TEST(AuditTest, FirstClickHitsAnOverlayOnlyLayout) {
    bgui::scoped_interface interface;
    int clicks = 0;
    bgui::get_layout().add<click_probe, bgui::layer::overlay>(clicks, false);
    // Publish geometry without letting an earlier hit test populate the layer map.
    bgui::get_context().m_mouse_position = {-1, -1};
    auto& root = bgui::get_layout();
    root.cascade_style();
    root.process_required_size(bgui::get_context_size());
    root.arrange();
    click_at_origin();
    EXPECT_EQ(clicks, 1);
    EXPECT_EQ(root.get_elements().count(bgui::layer::base), 0U);
}

TEST(AuditTest, InvisibleLayoutDoesNotBlockVisibleChildInput) {
    bgui::scoped_interface interface;
    int clicks = 0;
    auto& parent = bgui::get_layout().add<bgui::linear>(bgui::orientation::vertical);
    parent.style.visual.visible = false;
    parent.set_final_rect(0, 0, 100, 100);
    auto& probe = parent.add<click_probe>(clicks, false);
    probe.set_final_rect(0, 0, 100, 100);

    click_at_origin();

    EXPECT_EQ(clicks, 1);
    EXPECT_EQ(bgui::get_mouse_target(), &probe);
}

TEST(AuditTest, InvisibleInteractiveWidgetStillReceivesInput) {
    bgui::scoped_interface interface;
    int clicks = 0;
    auto& probe = bgui::get_layout().add<click_probe>(clicks, false);
    probe.style.visual.visible = false;
    probe.set_final_rect(0, 0, 100, 100);

    click_at_origin();

    EXPECT_EQ(clicks, 1);
    EXPECT_EQ(bgui::get_mouse_target(), &probe);
}

TEST(AuditTest, RejectsInvalidLayoutCounts) {
    bgui::scoped_interface interface;
    const auto path = std::filesystem::current_path() / "bgui-invalid-count-test.cfg";
    for (const auto* contents : {
            "cpp-bgui-ui 1\n-1\n",
            "cpp-bgui-ui 1\n1\n0.2 0.2 0.2 0.2 18446744073709551615\n",
            "[interface]\nformat = cpp-bgui-ui\nversion = 2\ndocks = -1\n",
            "[interface]\nformat = cpp-bgui-ui\nversion = 2\ndocks = 18446744073709551615\n",
            "[interface]\nformat = cpp-bgui-ui\nversion = 2\ndocks = 1\n"
            "[dock.0]\nleft_ratio = 0.2\nright_ratio = 0.2\ntop_ratio = 0.2\n"
            "bottom_ratio = 0.2\nwindows = -1\n"}) {
        SCOPED_TRACE(contents);
        std::ofstream(path) << contents;
        EXPECT_FALSE(bgui::load_configuration(path.string()));
    }
    std::filesystem::remove(path);
}

#ifdef BGUI_USE_FREETYPE
TEST(AuditTest, FontQueueLoadsProjectTtfAndSurvivesMalformedFonts) {
    bgui::scoped_interface interface;
    bgui::set_up_freetype();
    const auto source=bgui::asset_manager::get_instance().resolve_asset_path("fonts/3270NerdFont-Regular.ttf");
    const auto path=std::filesystem::temp_directory_path()/"bgui-project-font-test.ttf";
    std::filesystem::copy_file(source,path,std::filesystem::copy_options::overwrite_existing);
    auto& fonts=bgui::font_manager::get_instance();
    fonts.m_font_queue.push(path.string());
    bgui::load_font_queue();
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(!fonts.has_font(path.string()) && std::chrono::steady_clock::now()<deadline) {
        ASSERT_NO_THROW(bgui::load_font_queue());
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto broken=path.string()+".broken.ttf";
    {std::ofstream out(broken); out<<"invalid font";}
    fonts.m_font_queue.push(broken);
    bgui::load_font_queue();
    EXPECT_NO_THROW(bgui::shutdown_freetype());
    std::filesystem::remove(broken);
    EXPECT_TRUE(fonts.has_font(path.string()));
    std::filesystem::remove(path);
}
#endif
