#pragma once

namespace bgui {
    enum class cursor {
        arrow,
        hand,
        ibeam,
        resize_horizontal,
        resize_vertical,
        resize_nwse,
        resize_nesw
    };
    enum class input_key {
        none,
        mouse_left,
        mouse_right,
        mouse_middle,
        backspace,
        enter,
        left,
        right,
        escape
        ,q, w, e, r, t, y, u, i, o, p
        ,a, s, d, f, g, h, j, k, l
        ,z, x, c, v, b, n, m
        ,up, down, home, end, tab, left_shift, right_shift
        ,left_control, right_control, left_alt, right_alt
        ,delete_key, f5, keypad_enter, space
        ,equal, minus, zero, keypad_add, keypad_subtract, keypad_zero
        ,f3, f11
        ,page_up, page_down, keypad_one, keypad_two, keypad_three, keypad_four
        ,keypad_five, keypad_six, keypad_seven, keypad_eight, keypad_nine, keypad_decimal
    };
    enum class input_action {
        none,
        press,
        release,
        repeat
    };
    enum class state {
        normal,
        hover,
        pressed,
        focused,
        disabled
    };
    enum class mode {
        percent,
        pixel,
        match_parent,
        wrap_content,
        stretch,
        same
    };
    enum class orientation {
        vertical,
        horizontal
    };
    enum class alignment {
        start,
        center,
        end
    };
}
