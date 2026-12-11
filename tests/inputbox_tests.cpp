#include <gtest/gtest.h>

#include "bgui.hpp"
#include "os/asset_manager.hpp"
#include "os/os.hpp"
#include "utils/syntax_highlight.hpp"

#include <filesystem>
#include <fstream>
#include <regex>
#include <stdexcept>
#include <utility>

namespace {
    void ensure_test_font() {
        auto& fonts = bgui::font_manager::get_instance();
        constexpr auto resolution = bgui::font_manager::m_default_resolution;
        if (!fonts.has_font("input-area-test", resolution)) {
            bgui::font test_font;
            test_font.ascent = 8.f;
            test_font.descent = 2.f;
            for (char32_t codepoint = 32; codepoint < 127; ++codepoint) {
                bgui::character glyph;
                glyph.size = {8, 10};
                glyph.bearing = {0, 8};
                glyph.advance = 8;
                test_font.chs.emplace(codepoint, glyph);
            }

            bgui::asset_manager::get_instance().store_font(
                "input-area-test", resolution, std::move(test_font));
        }
        fonts.set_default_font("input-area-test", resolution);
    }
}

TEST(InputAreaTest, CursorAndBackspaceKeepUtf8CodepointsIntact) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("", "", 0.33f, [](const std::string&) {});
    input.set_focused(true);
    context.m_char_buffer = "\xC3\xA9";
    input.on_update();

    EXPECT_EQ(input.get_buffer(), "\xC3\xA9");
    EXPECT_EQ(input.get_cursor_position(), 2U);

    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 0U);

    context.m_input_map[bgui::input_key::left] = bgui::input_action::none;
    context.m_input_map[bgui::input_key::right] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 2U);

    context.m_input_map[bgui::input_key::right] = bgui::input_action::none;
    context.m_input_map[bgui::input_key::backspace] = bgui::input_action::press;
    input.on_update();
    EXPECT_TRUE(input.get_buffer().empty());
    EXPECT_EQ(input.get_cursor_position(), 0U);

    context.m_input_map.clear();
    context.m_char_buffer.clear();
}

TEST(InputAreaTest, NumberModeAcceptsOnlyNumericCharacters) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("", "", 0.33f, nullptr, bgui::input_mode::number);
    input.set_focused(true);
    context.m_char_buffer = "a-12.3x.4";
    input.on_update();

    EXPECT_EQ(input.get_buffer(), "-12.34");
    EXPECT_EQ(input.get_cursor_position(), 6U);

    context.m_char_buffer.clear();
    context.m_input_map.clear();
}

TEST(InputAreaTest, CursorArrowPressMovesOneCharacterInsteadOfPerFrame) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("abcd", "", 0.33f);
    input.set_focused(true);
    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;

    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 3U);
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 3U);

    context.m_input_map[bgui::input_key::left] = bgui::input_action::release;
    input.on_update();
    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 2U);

    context.m_input_map.clear();
}

TEST(InputAreaTest, MultilineEnterAndVerticalArrowsMoveWithinAdjacentLines) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("ab", "", 0.33f, nullptr, bgui::input_mode::multiline);
    input.set_focused(true);
    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
    input.on_update();
    context.m_input_map[bgui::input_key::left] = bgui::input_action::release;
    input.on_update();

    context.m_input_map[bgui::input_key::enter] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "a\nb");
    EXPECT_EQ(input.get_cursor_position(), 2U);
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "a\nb");

    context.m_input_map[bgui::input_key::enter] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 1U);
    context.m_input_map[bgui::input_key::left] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::down] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 3U);

    context.m_input_map[bgui::input_key::down] = bgui::input_action::release;
    input.on_update();
    context.m_input_map[bgui::input_key::up] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 1U);

    context.m_input_map.clear();
}

TEST(InputAreaTest, DeleteRemovesOneFollowingUtf8Character) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("\xC3\xA9x", "", 0.33f);
    input.set_focused(true);
    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
    input.on_update();
    ASSERT_EQ(input.get_cursor_position(), 2U);

    context.m_input_map[bgui::input_key::left] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::delete_key] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "\xC3\xA9");
    EXPECT_EQ(input.get_cursor_position(), 2U);

    context.m_input_map.clear();
}

TEST(InputAreaTest, MultilineHomeEndAndTabEditAtExpectedPositions) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("first\nsecond", "", 0.33f, nullptr, bgui::input_mode::multiline);
    input.set_focused(true);

    context.m_input_map[bgui::input_key::home] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 6U);

    context.m_input_map[bgui::input_key::home] = bgui::input_action::release;
    input.on_update();
    context.m_input_map[bgui::input_key::end] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 12U);

    context.m_input_map[bgui::input_key::left_control] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::home] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 0U);

    context.m_input_map[bgui::input_key::home] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::left_control] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::end] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::tab] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "\tfirst\nsecond");
    EXPECT_EQ(input.get_cursor_position(), 1U);
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "\tfirst\nsecond");

    context.m_input_map.clear();
}

TEST(InputAreaTest, ShiftSelectsAndTypingReplacesTheSelectedText) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("abcd", "", 0.33f, nullptr, bgui::input_mode::multiline);
    input.set_focused(true);
    context.m_input_map[bgui::input_key::left_shift] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 3U);

    context.m_char_buffer = "X";
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "abcX");
    EXPECT_EQ(input.get_cursor_position(), 4U);

    context.m_input_map.clear();
    context.m_char_buffer.clear();
}

TEST(InputAreaTest, MultilineControlCAndVUseClipboardCallbacks) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("copy me", "", 0.33f, nullptr, bgui::input_mode::multiline);
    input.set_focused(true);
    std::string clipboard;
    context.m_set_clipboard = [&clipboard](const std::string& text) {
        clipboard = text;
    };
    context.m_get_clipboard = [&clipboard]() {
        return clipboard;
    };

    context.m_input_map[bgui::input_key::left_control] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::a] = bgui::input_action::press;
    input.on_update();
    context.m_input_map[bgui::input_key::a] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::c] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(clipboard, "copy me");

    context.m_input_map[bgui::input_key::c] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::a] = bgui::input_action::press;
    input.on_update();
    context.m_input_map[bgui::input_key::a] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::x] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(clipboard, "copy me");
    EXPECT_TRUE(input.get_buffer().empty());

    context.m_input_map[bgui::input_key::x] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::v] = bgui::input_action::press;
    clipboard = "pasted";
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "pasted");

    context.m_input_map.clear();
    context.m_get_clipboard = nullptr;
    context.m_set_clipboard = nullptr;
}

TEST(InputAreaTest, MultilineControlZUndoAndControlShiftZRedoEdits) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("abc", "", 0.33f, nullptr, bgui::input_mode::multiline);
    input.set_focused(true);
    context.m_char_buffer = "X";
    input.on_update();
    ASSERT_EQ(input.get_buffer(), "abcX");

    context.m_input_map[bgui::input_key::left_control] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::z] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "abc");
    EXPECT_EQ(input.get_cursor_position(), 3U);

    context.m_input_map[bgui::input_key::z] = bgui::input_action::release;
    input.on_update();
    context.m_input_map[bgui::input_key::left_shift] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::z] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "abcX");
    EXPECT_EQ(input.get_cursor_position(), 4U);

    context.m_input_map[bgui::input_key::z] = bgui::input_action::release;
    input.on_update();
    context.m_input_map[bgui::input_key::left_shift] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::z] = bgui::input_action::press;
    input.on_update();
    ASSERT_EQ(input.get_buffer(), "abc");

    context.m_input_map[bgui::input_key::z] = bgui::input_action::release;
    input.on_update();
    context.m_char_buffer = "Y";
    input.on_update();
    context.m_input_map[bgui::input_key::left_shift] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::z] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "abcY");

    context.m_input_map.clear();
    context.m_char_buffer.clear();
}

TEST(InputAreaTest, ControlArrowsAndDeleteOperateOnWholeWords) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_char_buffer.clear();
    context.m_input_map.clear();

    bgui::inputbox input("one two", "", 0.33f, nullptr, bgui::input_mode::multiline);
    input.set_focused(true);

    context.m_input_map[bgui::input_key::home] = bgui::input_action::press;
    input.on_update();
    context.m_input_map[bgui::input_key::home] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::left_control] = bgui::input_action::press;

    context.m_input_map[bgui::input_key::right] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 4U);
    context.m_input_map[bgui::input_key::right] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 0U);

    context.m_input_map[bgui::input_key::left] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::delete_key] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "two");
    EXPECT_EQ(input.get_cursor_position(), 0U);

    context.m_input_map[bgui::input_key::delete_key] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::end] = bgui::input_action::press;
    input.on_update();
    context.m_input_map[bgui::input_key::end] = bgui::input_action::release;
    context.m_input_map[bgui::input_key::backspace] = bgui::input_action::press;
    input.on_update();
    EXPECT_TRUE(input.get_buffer().empty());
    EXPECT_EQ(input.get_cursor_position(), 0U);

    context.m_input_map.clear();
}

TEST(InputAreaTest, TextDoesNotWrapByDefault) {
    bgui::scoped_interface interface;
    ensure_test_font();

    bgui::text label(std::string(800, 'a'), 0.33f);
    EXPECT_FALSE(label.is_wrap_enabled());

    label.set_wrap(true);
    EXPECT_TRUE(label.is_wrap_enabled());
}

TEST(InputAreaTest, MultilineWrapCanBeToggled) {
    bgui::scoped_interface interface;
    ensure_test_font();

    bgui::inputbox input(std::string(800, 'a'), "", 0.33f, nullptr, bgui::input_mode::multiline);
    EXPECT_TRUE(input.is_wrap_enabled());
    EXPECT_NE(input.get_label().get_vertical_cursor_position(0, 1), 0U);

    input.set_wrap(false);
    EXPECT_FALSE(input.is_wrap_enabled());
    EXPECT_EQ(input.get_label().get_vertical_cursor_position(0, 1), 0U);

    input.set_wrap(true);
    EXPECT_TRUE(input.is_wrap_enabled());
    EXPECT_NE(input.get_label().get_vertical_cursor_position(0, 1), 0U);
}

TEST(InputAreaTest, TextDrawCallsAreClippedToInputBoxRect) {
    bgui::scoped_interface interface;
    ensure_test_font();

    bgui::inputbox input("clipped", "");
    input.set_final_rect(20, 30, 40, 15);
    input.cascade_style();
    input.get_label().set_final_rect(20, 30, 100, 15);

    bgui::draw_data data;
    data.m_clip_rect = {0, 31, 100, 20};
    input.get_requires(&data);

    ASSERT_GT(data.m_quad_requires.size(), 1U);
    data.m_quad_requires.pop();
    while (!data.m_quad_requires.empty()) {
        EXPECT_EQ(data.m_quad_requires.front().m_clip_rect, (bgui::vec4i{20, 31, 40, 14}));
        data.m_quad_requires.pop();
    }
}

TEST(InputAreaTest, DelimiterColorsRequireAnExplicitCodeMode) {
    bgui::scoped_interface interface;
    ensure_test_font();
    bgui::text label("([{x}])", 1.f);
    label.compute_style();
    label.set_final_rect(0, 0, 300, 100);

    auto count_overrides = [&] {
        bgui::draw_data data;
        data.m_clip_rect = {0, 0, 300, 100};
        label.get_requires(&data);
        EXPECT_EQ(data.m_quad_requires.size(), 7U);
        size_t count = 0;
        while (!data.m_quad_requires.empty()) {
            count += data.m_quad_requires.front().m_text_color_override.has_value();
            data.m_quad_requires.pop();
        }
        return count;
    };

    EXPECT_EQ(count_overrides(), 0U);
    label.set_delimiter_highlight_enabled(true);
    EXPECT_EQ(count_overrides(), 6U);
    label.set_delimiter_highlight_enabled(false);
    EXPECT_EQ(count_overrides(), 0U);
}

TEST(InputAreaTest, LoadsOrderedRegexHighlightRulesFromJsonAsset) {
    const auto rules = bgui::load_syntax_highlight_config("lua_highlight.json");

    ASSERT_EQ(rules.size(), 22U);
    EXPECT_TRUE(std::regex_search(std::string("\"text\""), rules[4].expression));
    EXPECT_TRUE(std::regex_search(std::string("-- function name"), rules[2].expression));
    EXPECT_TRUE(std::regex_search(std::string("function"), rules[7].expression));
    EXPECT_TRUE(std::regex_search(std::string("return"), rules[7].expression));
    EXPECT_TRUE(std::regex_search(std::string("my_func("), rules[13].expression));
    EXPECT_TRUE(std::regex_search(std::string("{"), rules[19].expression));
    EXPECT_TRUE(std::regex_search(std::string("}"), rules[19].expression));
    EXPECT_FLOAT_EQ(rules[7].color.r, 0x56 / 255.f);
    EXPECT_FLOAT_EQ(rules[7].color.g, 0x9C / 255.f);
    EXPECT_FLOAT_EQ(rules[13].color.r, 0xDC / 255.f);
    EXPECT_FLOAT_EQ(rules[19].color.r, 0xFF / 255.f);
}

TEST(InputAreaTest, LoadsPythonAndCfgHighlightRulesFromJsonAssets) {
    const auto python_rules =
        bgui::load_syntax_highlight_config("python_highlight.json");
    const auto cfg_rules =
        bgui::load_syntax_highlight_config("cfg_highlight.json");

    ASSERT_FALSE(python_rules.empty());
    ASSERT_FALSE(cfg_rules.empty());
    EXPECT_TRUE(std::regex_search(std::string("# comment"), python_rules[1].expression));
    EXPECT_TRUE(std::regex_search(std::string("def function_name"), python_rules[3].expression));
    EXPECT_TRUE(std::regex_search(std::string("; comment"), cfg_rules[0].expression));
    EXPECT_TRUE(std::regex_search(std::string("[section]"), cfg_rules[1].expression));
    EXPECT_TRUE(std::regex_search(std::string("key = value"), cfg_rules[2].expression));
}

TEST(InputAreaTest, InvalidRegexRuleIsSkipped) {
    const auto path =
        std::filesystem::temp_directory_path() / "bgui-invalid-highlight.json";
    {
        std::ofstream file(path);
        file << R"({
            "rules": [
                { "pattern": "(?<=\\.)name", "color": "#FF0000" },
                { "pattern": "\\bhello\\b", "color": "#00FF00" }
            ]
        })";
    }

    const auto rules = bgui::load_syntax_highlight_config(path.string());
    std::filesystem::remove(path);

    ASSERT_EQ(rules.size(), 1U);
    EXPECT_TRUE(std::regex_search(std::string("hello"), rules.front().expression));
}

TEST(InputAreaTest, MissingHighlightConfigurationReportsAnError) {
    EXPECT_THROW(
        bgui::load_syntax_highlight_config("missing_highlight_config.json"),
        std::runtime_error);
}

TEST(InputAreaTest, SingleLineControlAReplacesEntireBuffer) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_input_map.clear();
    context.m_char_buffer.clear();
    bgui::inputbox input("original");
    input.set_focused(true);
    context.m_input_map[bgui::input_key::right_control] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::a] = bgui::input_action::press;
    input.on_update();
    context.m_input_map.clear();
    context.m_char_buffer = "replacement";
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "replacement");
    context.m_input_map.clear();
    context.m_char_buffer.clear();
}

TEST(InputAreaTest, SingleLineScrollFollowsHomeEndAndResize) {
    bgui::scoped_interface interface;
    ensure_test_font();
    auto& context = bgui::get_context();
    context.m_input_map.clear();
    context.m_char_buffer.clear();
    bgui::inputbox input("abcdefghijklmnopqrst", "", 1.f);
    input.set_final_rect(20, 30, 40, 20);
    input.get_label().set_final_rect(20, 30, 40, 20);
    input.set_focused(true);
    input.on_update();
    auto draw = [&]() {
        bgui::draw_data data;
        input.get_requires(&data);
    };
    draw();
    EXPECT_GT(input.get_label().get_cursor_position_at(55.f, 30.f), 10U);
    const auto clicked_position = input.get_label().get_cursor_position_at(35.f, 30.f);
    context.m_mouse_position = {35, 30};
    input.on_clicked();
    EXPECT_EQ(input.get_cursor_position(), clicked_position);
    context.m_input_map[bgui::input_key::home] = bgui::input_action::press;
    input.on_update();
    draw();
    EXPECT_EQ(input.get_cursor_position(), 0U);
    EXPECT_EQ(input.get_label().get_cursor_position_at(20.f, 30.f), 0U);
    context.m_input_map.clear();
    context.m_input_map[bgui::input_key::left_control] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::end] = bgui::input_action::press;
    input.on_update();
    draw();
    EXPECT_EQ(input.get_cursor_position(), input.get_buffer().size());
    EXPECT_GT(input.get_label().get_cursor_position_at(55.f, 30.f), 10U);
    context.m_input_map.clear();
    for (size_t position = input.get_buffer().size(); position > 0; --position) {
        context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
        input.on_update();
        draw();
        EXPECT_EQ(input.get_cursor_position(), position - 1);
        EXPECT_LE(input.get_label().get_cursor_position_at(20.f, 30.f), position - 1);
        EXPECT_GE(input.get_label().get_cursor_position_at(60.f, 30.f), position - 1);
        context.m_input_map[bgui::input_key::left] = bgui::input_action::release;
        input.on_update();
    }
    context.m_input_map.clear();
    context.m_input_map[bgui::input_key::end] = bgui::input_action::press;
    input.on_update();
    draw();
    input.set_final_rect(20, 30, 10000, 20);
    input.get_label().set_final_rect(20, 30, 10000, 20);
    draw();
    EXPECT_EQ(input.get_label().get_cursor_position_at(20.f, 30.f), 0U);
    context.m_input_map.clear();
}

TEST(InputAreaTest, NumberControlAReplacesSelectionAndEndMovesPastSelection) {
    bgui::scoped_interface interface;
    auto& context = bgui::get_context();
    context.m_input_map.clear();
    context.m_char_buffer.clear();
    bgui::inputbox input("12345", "", 0.33f, nullptr, bgui::input_mode::number);
    input.set_focused(true);
    context.m_input_map[bgui::input_key::left_control] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::a] = bgui::input_action::press;
    input.on_update();
    context.m_input_map.clear();
    context.m_char_buffer = "67";
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "67");
    context.m_input_map[bgui::input_key::left_shift] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::left] = bgui::input_action::press;
    input.on_update();
    context.m_input_map.clear();
    context.m_input_map[bgui::input_key::left_control] = bgui::input_action::press;
    context.m_input_map[bgui::input_key::end] = bgui::input_action::press;
    input.on_update();
    EXPECT_EQ(input.get_cursor_position(), 2U);
    context.m_input_map.clear();
    context.m_char_buffer = "8";
    input.on_update();
    EXPECT_EQ(input.get_buffer(), "678");
    context.m_input_map.clear();
    context.m_char_buffer.clear();
}

TEST(InputAreaTest, LargeTextChunksKeepVisibleRenderingAndLineNumbers) {
    bgui::scoped_interface interface;
    ensure_test_font();
    std::string source;
    for (int i = 0; i < 4096; ++i) source += "hello\n";
    bgui::text label(source, 1.f);
    label.set_wrap(false);
    label.set_line_numbers_enabled(true);
    label.set_editor_guides_enabled(false);
    label.compute_style();
    label.set_final_rect(0, 0, 300, 50000);
    EXPECT_EQ(label.chunk_count(), 65u);
    EXPECT_TRUE(label.line_numbers_enabled());
    bgui::draw_data data;
    data.m_clip_rect = {0, 20000, 300, 30};
    label.get_requires(&data);
    EXPECT_GT(data.m_quad_requires.size(), 0u);
    EXPECT_LT(data.m_quad_requires.size(), 100u);
    bgui::text reference(source, 1.f);
    reference.set_wrap(true);
    reference.set_line_numbers_enabled(true);
    reference.compute_style();
    reference.set_final_rect(0, 0, 300, 50000);
    bgui::draw_data expected;
    expected.m_clip_rect = data.m_clip_rect;
    reference.get_requires(&expected);
    ASSERT_EQ(data.m_quad_requires.size(), expected.m_quad_requires.size());
    while (!data.m_quad_requires.empty()) {
        EXPECT_EQ(data.m_quad_requires.front().m_rect, expected.m_quad_requires.front().m_rect);
        data.m_quad_requires.pop();
        expected.m_quad_requires.pop();
    }
    EXPECT_EQ(label.get_buffer(), source);
    const auto size = label.get_content_size();
    label.calc_content_size(bgui::layer::base);
    EXPECT_EQ(label.get_content_size(), size);
    label.set_buffer("short");
    EXPECT_EQ(label.chunk_count(), 1u);
    label.calc_content_size(bgui::layer::base);
    EXPECT_LT(label.get_content_size().y, size.y);
}
