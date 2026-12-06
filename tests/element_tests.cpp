#include <gtest/gtest.h>
#include "bgui.hpp"
#include "os/os.hpp"
#include "elem/traffic_light.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>

using namespace bgui;

#ifdef BGUI_USE_GLFW
TEST(InteractionTest, AccumulatesBothTrackpadScrollAxesUntilTheFrameIsProcessed) {
    bgui::scoped_interface interface;
    auto& io = bgui::get_context();
    io.m_scroll_delta_x = io.m_scroll_delta_y = 0.f;
    bgui::glfw_scroll_callback(nullptr, 0.25, 0.5);
    bgui::glfw_scroll_callback(nullptr, 0.5, -0.25);
    EXPECT_FLOAT_EQ(io.m_scroll_delta_x, 0.75f);
    EXPECT_FLOAT_EQ(io.m_scroll_delta_y, 0.25f);
    bgui::on_update();
    EXPECT_FLOAT_EQ(io.m_scroll_delta_x, 0.f);
    EXPECT_FLOAT_EQ(io.m_scroll_delta_y, 0.f);
}
#endif

namespace {
const vec2i available_size = {400, 300};

class drag_probe final : public element {
public:
	int drag_updates{0};

	void set_drag(const vec2i&) override {
		++drag_updates;
	}
};

class capture_probe final : public element {
public:
	explicit capture_probe(int& release_count) : m_release_count(release_count) {
		receives_input(true);
	}

	void on_released() override {
		++m_release_count;
	}

private:
	int& m_release_count;
};

class draw_count_probe final : public element {
public:
	int draw_count{0};

	void get_requires(draw_data* calls) override {
		++draw_count;
		element::get_requires(calls);
	}
};
}

TEST(ElementTest, RequireSizeAndMode) {
	element elem;
	elem.style.layout.require_size(150.f, 200.f);
	elem.compute_style();

	EXPECT_FLOAT_EQ(elem.computed_style.layout.size[0], 150.f);
	EXPECT_FLOAT_EQ(elem.computed_style.layout.size[1], 200.f);
	EXPECT_EQ(elem.computed_style.layout.size_mode[0], mode::pixel);
	EXPECT_EQ(elem.computed_style.layout.size_mode[1], mode::pixel);
}

TEST(ElementTest, FinalRectManipulation) {
	element elem;
	elem.set_final_rect(10, 20, 100, 50);

	EXPECT_EQ(elem.processed_x(), 10);
	EXPECT_EQ(elem.processed_y(), 20);
	EXPECT_EQ(elem.processed_width(), 100);
	EXPECT_EQ(elem.processed_height(), 50);

	elem.set_position(5, 15);
	elem.set_final_size(80, 40);
	EXPECT_EQ(elem.processed_x(), 5);
	EXPECT_EQ(elem.processed_y(), 15);
	EXPECT_EQ(elem.processed_width(), 80);
	EXPECT_EQ(elem.processed_height(), 40);
}

TEST(ElementTest, TrafficLightCircleUsesSmoothPolygonResolution) {
	bgui::scoped_interface interface;
	bgui::set_global_scale(1.f);

	traffic_light light{
		traffic_light_type::close,
		[] {}
	};
	light.set_final_rect(0, 0, 12, 12);

	draw_data calls;
	light.get_requires(&calls);

	EXPECT_EQ(calls.m_draw_list.get_vertices().size(), 96U * 3U);
}

TEST(DrawDataTest, CachedElementOutputReusesAndInvalidates) {
	layout root;
	auto& child = root.add<draw_count_probe>();
	child.set_final_rect(0, 0, 50, 50);

	draw_data first;
	first.m_clip_rect = {0, 0, 100, 100};
	root.get_cached_requires(&first);
	EXPECT_EQ(child.draw_count, 1);
	EXPECT_EQ(first.m_quad_requires.size(), 2U);

	draw_data second;
	second.m_clip_rect = {0, 0, 100, 100};
	root.get_cached_requires(&second);
	EXPECT_EQ(child.draw_count, 1);
	EXPECT_EQ(second.m_quad_requires.size(), 2U);

	child.mark_render_dirty();
	draw_data third;
	third.m_clip_rect = {0, 0, 100, 100};
	root.get_cached_requires(&third);
	EXPECT_EQ(child.draw_count, 2);
	EXPECT_EQ(third.m_quad_requires.size(), 2U);

	child.set_position(5, 5);
	draw_data moved;
	moved.m_clip_rect = {0, 0, 100, 100};
	root.get_cached_requires(&moved);
	EXPECT_EQ(child.draw_count, 3);
	EXPECT_EQ(moved.m_quad_requires.back().m_rect.x, 5.f);

	draw_data clipped;
	clipped.m_clip_rect = {0, 0, 25, 25};
	root.get_cached_requires(&clipped);
	EXPECT_EQ(child.draw_count, 4);
	ASSERT_EQ(clipped.m_quad_requires.size(), 2U);
	EXPECT_EQ(clipped.m_quad_requires.back().m_clip_rect, (vec4i{0, 0, 25, 25}));
}

TEST(DrawDataTest, RootStyleChangesInvalidateCachedOutput) {
	layout root;
	root.style.visual.background.normal = color{0.2f, 0.3f, 0.4f, 1.f};
	root.cascade_style();

	draw_data first;
	first.m_clip_rect = {0, 0, 100, 100};
	root.get_cached_requires(&first);

	const color updated{0.7f, 0.6f, 0.5f, 1.f};
	root.style.visual.background.normal = updated;
	root.cascade_style();

	draw_data second;
	second.m_clip_rect = {0, 0, 100, 100};
	root.get_cached_requires(&second);
	EXPECT_EQ(root.get_material().m_properties.at("bg_color"), propertie{updated});
}

TEST(ElementTest, UpdateSizeCalculation) {
	element elem;
	elem.style.layout.require_width(mode::percent, 50.f);
	elem.style.layout.require_height(mode::percent, 25.f);
	elem.compute_style();
	elem.process_required_size(available_size);

	EXPECT_EQ(elem.processed_width(), 200);
	EXPECT_EQ(elem.processed_height(), 75);
}

TEST(ElementTest, ScopedInterfaceInitializesAndShutsDown) {
	EXPECT_THROW(bgui::get_layout(), std::runtime_error);

	{
		bgui::scoped_interface interface;
		EXPECT_NO_THROW(bgui::get_layout());
	}

	EXPECT_THROW(bgui::get_layout(), std::runtime_error);
}

TEST(ElementTest, LoggingDefaultFollowsBuildConfiguration) {
#ifdef BGUI_LOGS_DEFAULT_ENABLED
	EXPECT_TRUE(bgui::logs_enabled());
#else
	EXPECT_FALSE(bgui::logs_enabled());
#endif
}

TEST(ElementTest, LoggingCanBeToggled) {
	const bool initial_state = bgui::logs_enabled();
	std::ostringstream captured_output;
	auto* previous_buffer = std::cout.rdbuf(captured_output.rdbuf());

	bgui::set_logs_enabled(true);
	bgui::detail::log_out() << "visible";
	bgui::set_logs_enabled(false);
	bgui::detail::log_out() << "hidden";

	std::cout.rdbuf(previous_buffer);
	bgui::set_logs_enabled(initial_state);

	EXPECT_EQ(captured_output.str(), "visible");
}

TEST(ElementTest, TextWithoutConfiguredFontDoesNotThrow) {
	bgui::text text("text without font", 1.f);
	text.style.visual.font = "missing-font-for-test";
	text.compute_style();

	EXPECT_NO_THROW(text.calc_content_size(bgui::layer::base));
	EXPECT_FLOAT_EQ(text.get_text_width(text.get_buffer()), 0.f);
	bgui::draw_data data;
	EXPECT_NO_THROW(text.get_requires(&data));
	EXPECT_TRUE(data.m_quad_requires.empty());
}

TEST(ElementTest, ScopedElementIsRemovedWhenHandleLeavesScope) {
	layout root;
	EXPECT_TRUE(root.get_elements().empty());

	{
		auto handle = root.add_scoped<element>();
		EXPECT_TRUE(handle);
		EXPECT_EQ(root.get_elements().at(layer::base).size(), 1U);
	}
	EXPECT_TRUE(root.get_elements().at(layer::base).empty());
}

TEST(InteractionTest, RemovingCapturedElementAndAncestorCancelsCapture) {
	bgui::scoped_interface interface;
	auto& root = bgui::get_layout();
	auto& context = bgui::get_context();
	context.m_input_map.clear();
	context.m_mouse_position = {10, 10};
	context.m_input_map[input_key::mouse_left] = input_action::press;

	int direct_release_count = 0;
	auto& direct = root.add<capture_probe>(direct_release_count);
	direct.set_final_rect(0, 0, 50, 50);
	bgui::on_update();
	EXPECT_EQ(bgui::get_mouse_target(), &direct);
	ASSERT_TRUE(root.remove(&direct));
	EXPECT_EQ(bgui::get_mouse_target(), nullptr);

	context.m_input_map[input_key::mouse_left] = input_action::release;
	bgui::on_update();
	EXPECT_EQ(direct_release_count, 0);

	context.m_input_map[input_key::mouse_left] = input_action::press;
	auto& parent = root.add<layout>();
	parent.set_final_rect(0, 0, 200, 200);
	int nested_release_count = 0;
	auto& nested = parent.add<capture_probe>(nested_release_count);
	nested.set_final_rect(0, 0, 50, 50);
	bgui::on_update();
	EXPECT_EQ(bgui::get_mouse_target(), &nested);
	ASSERT_TRUE(root.remove(&parent));
	EXPECT_EQ(bgui::get_mouse_target(), nullptr);

	context.m_input_map[input_key::mouse_left] = input_action::release;
	bgui::on_update();
	context.m_input_map.clear();
}

TEST(InteractionTest, DisablingCapturedElementCancelsCapture) {
	bgui::scoped_interface interface;
	auto& root = bgui::get_layout();
	auto& context = bgui::get_context();
	context.m_input_map.clear();
	context.m_mouse_position = {10, 10};
	context.m_input_map[input_key::mouse_left] = input_action::press;

	int release_count = 0;
	auto& target = root.add<capture_probe>(release_count);
	target.set_final_rect(0, 0, 50, 50);
	bgui::on_update();
	ASSERT_EQ(bgui::get_mouse_target(), &target);

	target.set_enable(false);
	EXPECT_EQ(target.get_style_state(), state::disabled);
	EXPECT_EQ(bgui::get_mouse_target(), nullptr);

	context.m_input_map[input_key::mouse_left] = input_action::release;
	bgui::on_update();
	EXPECT_EQ(release_count, 0);

	target.set_enable(true);
	EXPECT_EQ(target.get_style_state(), state::normal);
	context.m_input_map.clear();
}

TEST(InteractionTest, DisablingFocusedInputClearsKeyboardFocus) {
	bgui::scoped_interface interface;
	auto& root = bgui::get_layout();
	auto& context = bgui::get_context();
	context.m_input_map.clear();
	context.m_mouse_position = {10, 10};
	context.m_input_map[input_key::mouse_left] = input_action::press;

	auto& target = root.add<inputbox>("input");
	target.set_final_rect(0, 0, 100, 30);
	bgui::on_update();
	ASSERT_TRUE(target.is_focused());

	target.set_enable(false);
	EXPECT_FALSE(target.is_focused());
	EXPECT_EQ(target.get_style_state(), state::disabled);

	context.m_input_map[input_key::mouse_left] = input_action::release;
	bgui::on_update();
	context.m_input_map.clear();
}

TEST(ConfigurationTest, ReplacesExistingFileWithoutLeavingTemporaryFiles) {
	bgui::scoped_interface interface;
	const auto path = std::filesystem::temp_directory_path() / "bgui-configuration-atomic-test.cfg";
	{
		std::ofstream previous(path, std::ios::binary | std::ios::trunc);
		ASSERT_TRUE(previous);
		previous << "previous";
	}

	ASSERT_TRUE(bgui::save_configuration(path.string()));
	std::ifstream saved(path, std::ios::binary);
	const std::string contents(std::istreambuf_iterator<char>(saved), {});
	EXPECT_NE(contents.find("[interface]"), std::string::npos);

	std::size_t files = 0;
	for (const auto& entry : std::filesystem::directory_iterator(path.parent_path())) {
		if (entry.path().filename().string().starts_with("bgui-configuration-atomic-test.cfg"))
			++files;
	}
	EXPECT_EQ(files, 1U);

	const auto directory_path = std::filesystem::temp_directory_path() / "bgui-configuration-atomic-test-directory";
	std::filesystem::create_directories(directory_path);
	{
		std::ofstream marker(directory_path / "preserved.txt", std::ios::binary | std::ios::trunc);
		ASSERT_TRUE(marker);
		marker << "preserved";
	}
	EXPECT_FALSE(bgui::save_configuration(directory_path.string()));
	EXPECT_TRUE(std::filesystem::is_regular_file(directory_path / "preserved.txt"));

	std::error_code ignored;
	std::filesystem::remove(path, ignored);
	std::filesystem::remove_all(directory_path, ignored);
}

TEST(DrawDataTest, EnqueueCapturesIntersectedClipRect) {
	const auto clip = intersect_rect(vec4i{10, 20, 80, 60}, vec4i{40, 0, 80, 50});
	EXPECT_EQ(clip, (vec4i{40, 20, 50, 30}));

	element elem;
	draw_data data;
	data.m_clip_rect = clip;
	data.enqueue({elem.get_material()});

	ASSERT_EQ(data.m_quad_requires.size(), 1U);
	EXPECT_EQ(data.m_quad_requires.front().m_clip_rect, clip);
}

TEST(DrawListTest, TessellatesPrimitivesWithEditableColor) {
	draw_list list;
	const vec4 color{0.2f, 0.4f, 0.6f, 0.8f};
	list.set_color(color);
	list.add_line({0.f, 0.f}, {10.f, 0.f}, 2.f);
	list.add_polyline({{0.f, 0.f}, {5.f, 5.f}, {10.f, 0.f}}, 1.f);
	list.add_triangle({0.f, 0.f}, {10.f, 0.f}, {5.f, 10.f});
	list.add_quad({0.f, 0.f}, {10.f, 0.f}, {10.f, 10.f}, {0.f, 10.f});
	list.add_circle({0.f, 0.f}, 5.f, 4);
	list.add_rect_filled({0.f, 0.f}, {10.f, 10.f});
	list.add_rect({0.f, 0.f}, {10.f, 10.f});
	list.add_circle_filled({0.f, 0.f}, 5.f, 8);
	list.add_convexpolyfilled({{0.f, 0.f}, {10.f, 0.f}, {5.f, 10.f}});

	ASSERT_EQ(list.get_vertices().size(), 6U + 12U + 3U + 6U + 24U + 6U + 24U + 24U + 3U);
	EXPECT_EQ(list.get_color(), color);
	for (const auto& vertex : list.get_vertices())
		EXPECT_EQ(vertex.m_color, color);
}

TEST(ElementTest, TooltipWaitsAndCancelsOnExitPressDisableAndRemoval) {
    bgui::scoped_interface interface;
    auto& io = bgui::get_context();
    io.m_size = {400, 300};
    io.m_input_map.clear();
    auto& root = bgui::get_layout();
    auto& button = root.add<bgui::button>("Tool", .34f, [] {});
    button.style.layout.require_size(40, 30);
    button.set_tooltip("Information", std::chrono::hours{1});
    auto frame = [] {
        auto* data = bgui::get_draw_data();
        *data = bgui::draw_data{};
        bgui::on_update();
        return data->m_quad_requires.size();
    };
    frame();
    io.m_mouse_position = {button.processed_x() + 5, button.processed_y() + 5};
    const auto waiting = frame();
    ASSERT_EQ(bgui::get_mouse_target(), &button);
    button.set_tooltip("Information", std::chrono::milliseconds{0});
    const auto visible = frame();
    EXPECT_GT(visible, waiting);
    EXPECT_EQ(bgui::get_mouse_target(), &button);
    io.m_mouse_position = {200, 200};
    EXPECT_EQ(frame(), waiting);
    io.m_mouse_position = {5, 5};
    EXPECT_EQ(frame(), visible);
    io.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::press;
    EXPECT_EQ(frame(), waiting);
    io.m_input_map[bgui::input_key::mouse_left] = bgui::input_action::release;
    frame();
    button.set_enable(false);
    frame();
    EXPECT_NE(bgui::get_mouse_target(), &button);
    button.set_enable(true);
    frame();
    root.remove(&button);
    EXPECT_NO_THROW(frame());
}

TEST(ElementTest, TooltipDefaultsAndNegativeDelay) {
    bgui::element element;
    EXPECT_TRUE(element.get_tooltip().empty());
    element.set_tooltip("Hint");
    EXPECT_EQ(element.get_tooltip_delay(), std::chrono::milliseconds{650});
    element.set_tooltip("", std::chrono::milliseconds{-1});
    EXPECT_TRUE(element.get_tooltip().empty());
    EXPECT_EQ(element.get_tooltip_delay(), std::chrono::milliseconds{0});
}

TEST(ElementTest, TooltipFitsContextAndRestartsAfterRootReplacement) {
    bgui::scoped_interface interface;
    auto& io = bgui::get_context();
    io.m_size = {400, 300};
    io.m_input_map.clear();
    auto& button = bgui::get_layout().add<bgui::button>("Tool", .34f, [] {});
    button.style.layout.require_size(30, 30);
    button.set_position(370, 270);
    button.set_tooltip("Informação sobre a ferramenta", std::chrono::milliseconds{0});
    auto frame = [] {
        *bgui::get_draw_data() = bgui::draw_data{};
        bgui::on_update();
    };
    io.m_mouse_position = {0, 0};
    frame();
    const auto baseline = bgui::get_draw_data()->m_quad_requires.size();
    io.m_mouse_position = {375, 275};
    frame();
    ASSERT_EQ(bgui::get_mouse_target(), &button);
    auto calls = bgui::get_draw_data()->m_quad_requires;
    ASSERT_GT(calls.size(), baseline);
    for (std::size_t i = 0; i < baseline; ++i) calls.pop();
    const auto bubble = calls.front().m_rect;
    EXPECT_GE(bubble.x, 0);
    EXPECT_GE(bubble.y, 0);
    EXPECT_LE(bubble.x + bubble.z, io.m_size.x);
    EXPECT_LE(bubble.y + bubble.w, button.processed_y());
    bgui::set_layout<bgui::layout>();
    EXPECT_NO_THROW(frame());
    EXPECT_EQ(bgui::get_mouse_target(), nullptr);
}

TEST(ElementTest, TooltipDescriptionKeepsItsTitleAndDrawsAnOpaqueDarkSurface) {
    bgui::scoped_interface interface;
    auto& io = bgui::get_context(); io.m_size = {400,300}; io.m_input_map.clear();
    auto& button = bgui::get_layout().add<bgui::button>("Save", .3f, [] {});
    button.style.layout.require_size(50,30);
    button.set_tooltip("Save", "Writes the pending model changes to disk.", std::chrono::milliseconds{0});
    EXPECT_EQ(button.get_tooltip(), "Save");
    EXPECT_EQ(button.get_tooltip_description(), "Writes the pending model changes to disk.");
    bgui::on_update();
    io.m_mouse_position = {button.processed_x()+5,button.processed_y()+5};
    *bgui::get_draw_data() = bgui::draw_data{}; bgui::on_update();
    auto calls = bgui::get_draw_data()->m_quad_requires;
    bool background = false;
    while (!calls.empty()) {
        const auto& material = calls.front().m_material;
        const auto color = material.m_properties.find("bg_color");
        if (color != material.m_properties.end() && color->second.m_type == 0x2) {
            const auto value = color->second.m_value.m_vec4;
            if (std::abs(value.r - .055f) < .0001f && value.r == value.g && value.g == value.b && value.a >= .98f)
                background = true;
        }
        calls.pop();
    }
    EXPECT_TRUE(background);
    button.set_tooltip("Saved");
    EXPECT_FALSE(button.get_tooltip_description().empty());
}

TEST(DrawDataTest, ThousandRowsReuseGeometryAndOnlyRebuildChangedRow) {
    layout root;
    std::vector<draw_count_probe*> rows;
    for (int index = 0; index < 1000; ++index) {
        auto& row = root.add<draw_count_probe>();
        row.set_final_rect(0, index * 20, 100, 20);
        rows.push_back(&row);
    }
    auto draw = [&]() {
        draw_data calls;
        calls.m_clip_rect = {0, 0, 100, 20000};
        root.get_cached_requires(&calls);
        EXPECT_EQ(calls.m_quad_requires.size(), 1001u);
    };
    draw();
    for (int frame = 0; frame < 10; ++frame) draw();
    for (auto* row : rows) EXPECT_EQ(row->draw_count, 1);
    rows[500]->mark_render_dirty();
    draw();
    for (int index = 0; index < 1000; ++index)
        EXPECT_EQ(rows[index]->draw_count, index == 500 ? 2 : 1);
}

TEST(ElementTest, ParentResizeDoesNotInvalidateDescendantStyles) {
    layout root;
    auto& nested = root.add<layout>();
    auto& leaf = nested.add<element>();
    root.cascade_style();
    root.style.layout.require_size(800.f, 600.f);
    root.compute_style();
    EXPECT_TRUE(root.is_layout_dirty());
    EXPECT_FALSE(nested.is_style_dirty());
    EXPECT_FALSE(leaf.is_style_dirty());
    root.style.visual.text.normal = color{1.f, 0.f, 0.f, 1.f};
    root.compute_style();
    EXPECT_TRUE(nested.is_style_dirty());
    EXPECT_TRUE(leaf.is_style_dirty());
}
