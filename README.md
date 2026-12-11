Bubble GUI
===

<p align="center"><b><em><q>I moved mountains to align a button.</q></em></b></p>

![preview](preview.png)

---

[![build without backend](https://github.com/D4nielStone/cpp-bgui/actions/workflows/cmake-multi-platform.yml/badge.svg)](https://github.com/D4nielStone/cpp-bgui/actions/workflows/cmake-multi-platform.yml)
[![Stars](https://img.shields.io/github/stars/D4nielStone/cpp-bgui?style=social)](https://github.com/D4nielStone/cpp-bgui/stargazers)

| [Overview](#overview) – [Releases & Changelogs](#releases--changelogs) – [Usage](#usage) - [Back end](#back-end) |
|:--:|

---

## Overview

Bubble GUI is a graphics library for developing desktop applications with a graphical user interface.  
This project was created to improve my skills in **C++** and **OpenGL**.

Bubble GUI is designed (but not limited) to simplify the creation of **web-like interfaces** using native rendering.

### Programming Model

Bubble GUI works with a **retained** logic model:

| Part          | Model                  |
| ------------- | ---------------------- |
| Initial State | Store configuration    |
| Layout        | Processes positioning  |
| Rendering     | Render the drawdata queue |
| Final State   | Store position to compare in future updates |

> The final visual state is calculated only when generating draw requires.
---

### Incremental rendering

Layout changes invalidate the affected layout and its ancestors; clean layouts
reuse their arranged geometry. Elements cache their draw data and rebuild it
when style, geometry, clipping, or tracked widget state changes. Custom
elements that change rendering data outside BGUI setters should call
`mark_render_dirty()`. Elements with externally updated render state can opt
out of caching with `supports_render_cache()`.

The OpenGL backend retains dynamic buffer capacity, batches adjacent draw
commands that share material and clip state, and uses scissor regions to avoid
drawing clipped content.

## Releases & Changelogs

You can find the latest version on the [**Releases**](https://github.com/D4nielStone/cpp-bgui/releases/) page.

---

## Usage

**Bubble GUI uses the power of C++ templates to create an intuitive and easy-to-use API.**  
After initializing the library, you can set the main layout and add UI elements to it.

### Nerd Font icons

When FreeType is enabled, BGUI loads its bundled Nerd Font alongside the default
font. Add an icon to a layout with its supported name:

```cpp
auto& folder_icon = panel.add<bgui::icon>("folder");
auto& open_folder_icon = panel.add<bgui::icon>("folder_open");
```

The icon element also supports names such as `file`, `search`, `settings`,
`home`, `save`, `play`, `pause`, `stop`, `warning`, `info`, `bug`, `code`,
`eye`, `eye_closed`, `trash`, and directional arrows. Unknown names throw
`std::invalid_argument`.

### Example

*Using GLFW & Opengl:*

- Initialize glfw and creates a window
- Initialize the library
- Set up the glfw and opengl/vulkan configs

#### GLFW and Opengl Preset

```cpp
/** backends are included based on the cmake build settings.
    EX: BGUI_USE_FREETYPE
        BGUI_USE_GLFW
        BGUI_USE_OPENGL
*/
#include <bgui.hpp>

int main() {
    // set up backends
    GLFWwindow* window = bgui::set_up_glfw(600, 400, "Todo List App");
    bgui::set_up_gl3();
    bgui::set_up_freetype();

    {
        bgui::scoped_interface ui;

        // Build interface here [...]

        while(!bgui::should_close_glfw()) {
            // update the context with glfw
            bgui::glfw_update(bgui::get_context());
            // load fonts requested by text widgets before building draw data
            bgui::load_font_queue();
            // update the layout
            bgui::on_update();
            // render with opengl3
            bgui::gl3_render(bgui::get_draw_data());
            bgui::swap_glfw();
        }
    }
    bgui::shutdown_gl3();
    bgui::shutdown_glfw();
    return 0;
}
```

#### GLFW and Vulkan

Build BGUI with both GLFW and Vulkan enabled:

```cmake
option(BGUI_USE_OPENGL "Enable OpenGL backend" OFF)
option(BGUI_USE_VULKAN "Enable Vulkan backend" ON)
option(BGUI_USE_GLFW "Enable GLFW backend" ON)
```

The Vulkan preset creates the GLFW window without an OpenGL context and initializes
the Vulkan swapchain through `set_up_vulkan(window)`. The loop updates BGUI,
queues fonts, and submits the generated draw data every frame:

```cpp
#include <bgui.hpp>
#include <GLFW/glfw3.h>

int main() {
    GLFWwindow* window = bgui::set_up_glfw(
        1280,
        720,
        "cpp-bgui | GLFW + Vulkan"
    );
    bgui::set_up_vulkan(window);
    bgui::set_up_freetype();

    {
        bgui::scoped_interface interface_scope;
        auto& root = bgui::set_layout<bgui::linear>(
            bgui::orientation::vertical
        );
        root.add<bgui::text>("GLFW + Vulkan", 0.55f);

        while (!bgui::should_close_glfw()) {
            glfwPollEvents();
            bgui::glfw_update(bgui::get_context());
            bgui::load_font_queue();
            bgui::on_update();
            bgui::vulkan_render(bgui::get_draw_data());
            bgui::swap_glfw();
        }
    }

    bgui::shutdown_freetype();
    bgui::shutdown_vulkan();
    bgui::shutdown_glfw();
    return 0;
}
```

The `examples/glfw_vulkan` showcase includes the same interactive widget gallery
as the OpenGL example: buttons, checkboxes, a combo box, progress controls, color
picker, text field, Lua editor with syntax highlighting, vector field, collapsible
details, modal, floating window, and layout/theme/scale menus.

![GLFW + Vulkan showcase](preview-vulkan.png)

### Text wrapping

`bgui::text` does not wrap lines by default. This keeps labels and status text
stable when a layout resizes and lets static text reuse cached rendering data.
Enable wrapping explicitly for content whose line layout should follow the
available width:

```cpp
auto& status = panel.add<bgui::text>("Ready", 0.36f);
status.set_wrap(false); // Default: no wrapping.

auto& editor = panel.add<bgui::text>("Dynamic content", 0.36f);
editor.set_wrap(true);
editor.style.layout.require_width(bgui::mode::match_parent);
```

#### Logging

BGUI logs are enabled by default in Debug builds and disabled in other build configurations. Change the setting at runtime with `bgui::set_logs_enabled(bool)` and query it with `bgui::logs_enabled()`.

```cpp
bgui::set_logs_enabled(false);
```

Enable the built-in profiling overlay to show rolling FPS, frame interval, BGUI
update duration, generated draw commands and geometry vertices, and window
resolution. The update duration does not include rendering, buffer swapping, or
GPU time. Profiling is off by default and can be hidden again at runtime:

```cpp
bgui::enable_profiling(true);
// ...
bgui::enable_profiling(false);
```

- Configure the layout as you want

```cpp
    bgui::layout& root = bgui::get_layout();

    // Keep each handle alive while its element should remain in the layout.
    auto panel = root.add_scoped<bgui::linear>(bgui::orientation::vertical);
    panel->style.layout.set_padding(10, 2);
    panel->require_width(bgui::mode::pixel, 300.f);
    panel->require_height(bgui::mode::match_parent);

    // layout are invisible by default
    panel->set_visible(true);

    auto txt = panel->add_scoped<bgui::text>("Linear Layout Example", 0.33f);
    txt->require_width(bgui::mode::match_parent);
    txt->set_alignment(bgui::alignment::center);
    auto button = panel->add_scoped<bgui::button>("Button Example", 0.33f, [](){});
    button->require_width(bgui::mode::match_parent);

    // window widget
    auto win = root.add_scoped<bgui::window>("Hello Bubble!");
    auto window2 = root.add_scoped<bgui::window>("win2");
    auto window3 = root.add_scoped<bgui::window>("win3");
    auto window4 = root.add_scoped<bgui::window>("win4");
    win->get_context().style.layout.set_padding(10, 10);
    auto window_text = win->add_scoped<bgui::text>("This is a window widget example.", 0.33f);
    auto txt2 = win->add_scoped<bgui::text>("Centered text", 0.33f);
    txt2->set_alignment(bgui::alignment::center);
    txt2->require_width(bgui::mode::stretch);
    auto button2 = win->add_scoped<bgui::button>("Button inside window", 0.33f, [](){});
    button2->require_width(bgui::mode::match_parent);

    // Slider and progress bar share an explicit value range.
    auto progress = win->add_scoped<bgui::progress_bar>(0.f, 100.f, 35.f);
    auto slider = win->add_scoped<bgui::slider>(0.f, 100.f, 35.f);
    slider->set_step(5.f);
    slider->set_on_change([&progress](float value) {
        progress->set_value(value);
    });

    // Put vertical controls in a row with an explicit height.
    auto vertical_controls = win->add_scoped<bgui::linear>(bgui::orientation::horizontal);
    vertical_controls->style.layout.require_width(bgui::mode::match_parent);
    vertical_controls->style.layout.require_height(bgui::mode::pixel, 110.f);
    auto vertical_slider = vertical_controls->add_scoped<bgui::slider>(
        -1.f, 1.f, 0.f, bgui::orientation::vertical);
    vertical_slider->style.layout.require_mode(bgui::mode::pixel, bgui::mode::pixel);
    vertical_slider->style.layout.require_size(28.f, 110.f);
    auto vertical_progress = vertical_controls->add_scoped<bgui::progress_bar>(
        0.f, 1.f, 0.65f, bgui::orientation::vertical);
    vertical_progress->style.layout.require_mode(bgui::mode::pixel, bgui::mode::pixel);
    vertical_progress->style.layout.require_size(28.f, 110.f);

    // style must be applyed in the end
    bgui::cascade_style(bgui::dark_style);
```

### Slider and progress bar

`bgui::slider` is an interactive, mouse-draggable control. `bgui::progress_bar`
displays a value without receiving input. Both accept a minimum, maximum,
initial value and orientation; their default orientations are horizontal.
Their appearance follows the `[type.slider]` and `[type.progressbar]`
sections of the active theme.

```cpp
auto progress = panel->add_scoped<bgui::progress_bar>(0.f, 100.f, 25.f);
auto slider = panel->add_scoped<bgui::slider>(0.f, 100.f, 25.f);

slider->set_step(5.f); // Snap to multiples of 5 from the minimum.
slider->set_on_change([&progress](float value) {
    progress->set_value(value);
});

slider->set_range(-50.f, 50.f);
slider->set_value(10.f);
const float current = slider->get_value();
const float minimum = slider->get_minimum();
const float maximum = slider->get_maximum();
const float step = slider->get_step();

auto vertical = panel->add_scoped<bgui::slider>(
    0.f, 1.f, 0.5f, bgui::orientation::vertical);
auto vertical_progress = panel->add_scoped<bgui::progress_bar>(
    0.f, 1.f, 0.5f, bgui::orientation::vertical);
```

The slider API also includes `set_range(minimum, maximum)`,
`set_value(value)`, `set_step(step)`, `set_on_change(callback)`, and
`get_orientation()`. A step of `0.f` disables snapping. The progress bar
provides `set_range`, `set_value`, `get_minimum`, `get_maximum`, `get_value`
and `get_orientation`. Its fill is updated by setting its value.

Both controls clamp finite values to their configured range. Constructors and
`set_range` throw `std::invalid_argument` when either endpoint is non-finite or
the maximum is not greater than the minimum. Non-finite values are rejected;
the slider also rejects negative or non-finite steps. A slider's change
callback runs only when its effective value changes, including changes caused
by updating its range or step.

### Vector field

`bgui::vector_field` is a composite element for editing a labeled set of
numeric components. The axis labels determine the component order, and each
input is accessible through `get_component(index)`.

```cpp
auto position = win->add_scoped<bgui::vector_field>(
    "Position", std::vector<std::string>{"x:", "y:", "z:"});
position->get_component(0).set_buffer("1.0");
```

The GLFW/OpenGL demo also includes a modal progress-bar example. Its worker
thread publishes progress through an atomic value, and the UI thread applies
that value to the widget each frame because the modal can be closed while the
worker is running. When a progress bar is guaranteed to outlive its worker,
`set_value()` and `get_value()` may also be called directly from background
threads. Configure its range before starting workers and do not change the
range while they are updating the value; all other widget and UI operations
remain on the UI thread.

### Color picker

`bgui::color_picker` provides a hue ring and a triangular saturation/value
selector. Drag the ring to choose a hue and the triangle to select a tint or
shade. Its selected RGBA color is available through `get_color()`; use
`set_color`, `set_hue`, and `set_on_change` to control or observe it.

```cpp
auto picker = panel->add_scoped<bgui::color_picker>();
picker->style.layout.require_size(160.f, 160.f);
picker->set_on_change([](const bgui::color& selected) {
    // Apply selected.r, selected.g, selected.b and selected.a.
});
```

### Combo box

`bgui::combo_box` displays the selected option and opens a dropdown list when
clicked. Read the selected index or option, change the selection
programmatically, or observe changes with `set_on_change`:

```cpp
auto combo = panel->add_scoped<bgui::combo_box>(
    std::vector<std::string>{"Small", "Medium", "Large"});
combo->set_on_change([](std::size_t index, const std::string& option) {
    // Apply the selected option.
});

const std::string& selected = combo->get_selected_option();
combo->set_selected_index(2);
```

The selected index defaults to zero. At least one option is required, and an
out-of-range selection throws `std::out_of_range`. The callback runs only when
the effective selection changes.

### Tree element

`bgui::tree` represents an expandable node. Add nested nodes with
`add_child`, and use `set_expanded` or click a node label to show or hide its
children:

```cpp
auto root = panel->add_scoped<bgui::tree>("Projects");
auto& source = root->add_child("Source");
source.add_child("main.cpp");
source.add_child("ui.cpp");
root->set_expanded(true);
```

Nodes start collapsed by default. Pass `true` as the third constructor
argument to start expanded. `children()` exposes the node's vertical layout for
adding other elements.

### Font families and styles

The FreeType backend keeps loaded fonts in a resolution-aware cache and lets
applications select a discovered system face by its family/style name:

```cpp
auto& regular = bgui::ft_load_system_font("DejaVu Sans Regular");
auto& bold_italic = bgui::ft_load_system_font("DejaVu Sans Bold Italic");
```

Supported styles include `regular`, `bold`, `italic`, `bold_italic`, `light`,
`semibold`, `black` and `thin`. Loaded faces retain their family and style
metadata in `bgui::font`, and repeated requests reuse the cached atlas.

FreeType prefers an installed monospace family for the `"default"` font
(including Consolas, DejaVu Sans Mono and Courier New). If no known monospace
family is found, it falls back to the available system fonts.

The first successfully loaded face is registered as the deterministic
`"default"` fallback used by text widgets and by unresolved font requests.
Font requests queued by text widgets are started on a background worker by
`bgui::load_font_queue()` before `bgui::on_update()`. FreeType atlas generation
runs off the UI thread; completed font data is added to the cache and its
callback is invoked on the thread that calls `load_font_queue()`. Keep calling
it once per frame so completed requests become available to the UI. Errors
during queued loads are rethrown from `load_font_queue()`. Direct calls to
`ft_load_system_font()` and `ft_load_font()` remain synchronous.
Applications can observe successful loads without owning font memory:

```cpp
bgui::font_manager::get_instance().set_font_loaded_callback(
    [](const bgui::font& loaded) {
        std::cout << loaded.family << " / " << loaded.style << '\n';
    }
);
```

### Runtime themes

Theme files are stored in `assets/themes` and loaded at runtime. The built-in
helpers load `dark.theme` and `light.theme`, while applications can load a
custom file with:

```cpp
auto custom_theme = bgui::load_theme("assets/themes/custom.theme");
bgui::style_manager::get_instance().apply_theme(custom_theme);
```

When building with CMake, the `assets` directory is copied to the build
directory. Files can be edited or replaced without recompiling the library.

The complete interface scale can be changed at runtime. A value of `1.0f`
keeps the default size, while `1.5f` enlarges layout metrics, borders and
text:

```cpp
bgui::set_global_scale(1.5f);
```

The scale must be greater than zero and can be queried with
`bgui::get_global_scale()`. FreeType font atlases are asynchronously
rasterized at a matching resolution when the scale changes; the previous atlas
remains in use until the higher-resolution variant is ready.

## Back end

Bubble's GUI is library-agnostic, so if you want to create a system window or render the elements, you must use ***back ends***.
You'll be able to set these options on the cmake configuration:
```cmake
BGUI_USE_OPENGL
BGUI_USE_GLFW
BGUI_USE_FREETYPE
BGUI_USE_VULKAN
```

Detailed backend documentation is available in
[`backend/README.md`](backend/README.md), with a separate README for GLFW,
OpenGL 3, FreeType, Vulkan and the Null backend.

---
# Multiline input and syntax highlighting

Use `bgui::input_mode::multiline` to enable newline insertion and vertical
cursor navigation in an input box. A window can load ordered regex-based
highlight rules with `use_highlight_config`; the rules are applied to its
existing input boxes and to input boxes added afterward.

Highlight configuration files use JSON with an ordered `rules` array. Each
rule has a `pattern` (a C++ ECMAScript regular expression) and a `color` in
`#RRGGBB` or `#RRGGBBAA` format. Earlier rules take precedence where matches
overlap. Relative paths are resolved using the regular `assets` search paths.

```json
{
  "rules": [
    { "pattern": "--.*", "color": "#6A9955" },
    { "pattern": "\\b(local|function|return)\\b", "color": "#569CD6" }
  ]
}
```

### Linux image dependencies

PNG and JPEG images use libpng and libjpeg (including libjpeg-turbo). Install the
headers and libraries before configuring: `sudo apt-get install libpng-dev libjpeg-dev`.
JPEG RGB, grayscale and CMYK images are decoded into RGBA buffers for all backends.
Windows continues to use WIC.

### Grid layout

`bgui::grid` arranges uniform cells from left to right and adds rows as needed.
Cell dimensions and gaps use logical pixels and follow the global UI scale.
For a responsive, scrollable file browser, place it in a scrollable vertical
`linear`, using `match_parent` width and `wrap_content` height:

```cpp
auto& entries = browser.add<bgui::grid>(bgui::vec2i{180, 40}, bgui::vec2i{6, 6});
entries.style.layout.require_mode(bgui::mode::match_parent, bgui::mode::wrap_content);
auto& item = entries.add<bgui::button>("File.lua", .28f);
item.style.layout.require_mode(bgui::mode::match_parent, bgui::mode::match_parent);
```

## Custom panel facade

Use `bgui::panel_facade` to build dock panels with a scrollable body, nested
rows/columns and native controls. The API is additive and keeps ownership in
the existing BGUI tree. See [the custom panel guide](docs/PANEL_FACADE.md) for
examples, layout defaults and lifetime rules.
