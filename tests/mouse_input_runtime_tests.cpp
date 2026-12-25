#include "cx/runtime.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>

namespace {
int failures = 0;
void expect(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
}
}

int main() {
    const auto root = std::filesystem::temp_directory_path() / "cx-mouse-input-runtime-tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "scripts");
    {
        std::ofstream file(root / "scripts" / "main.cx");
        file << R"CX(
set {press_count} to 0
set {release_count} to 0
set {move_count} to 0
set {resumed_release_button} to "not resumed"
set {resumed_release_x} to -1

on press mouse button "PRIMARY":
    add 1 to {press_count}
    set {press_button} to {_mouse_button}
    set {press_x} to {_mouse_x}
    set {press_y} to {_mouse_y}
    set {press_delta_x} to {_mouse_delta_x}
    set {press_delta_y} to {_mouse_delta_y}

on release mouse button "RIGHT":
    add 1 to {release_count}
    set {right_release_button} to {_mouse_button}
    set {right_release_x} to {_mouse_x}
    wait 1 milliseconds
    set {resumed_release_button} to {_mouse_button}
    set {resumed_release_x} to {_mouse_x}

on release mouse button "LEFT":
    add 1 to {release_count}
    set {left_release_button} to {_mouse_button}

on mouse move:
    add 1 to {move_count}
    set {move_x} to {_mouse_x}
    set {move_y} to {_mouse_y}
    set {move_button} to {_mouse_button}
    set {move_delta_x} to {_mouse_delta_x}
    set {move_delta_y} to {_mouse_delta_y}

on tick:
    if mouse button "LEFT" is down:
        set {left_down_condition} to true
    else:
        set {left_down_condition} to false
    if mouse button "LEFT" is held:
        set {left_held_alias_condition} to true
    else:
        set {left_held_alias_condition} to false
    if mouse button "RIGHT" is not down:
        set {right_not_down_condition} to true
    else:
        set {right_not_down_condition} to false
)CX";
    }
    cx::Runtime runtime(root);
    expect(runtime.loadScripts(), "mouse input event project should load");
    expect(!runtime.hasErrors(), "valid mouse event handlers should not produce diagnostics");

    runtime.moveMouse(10.0F, 20.0F);
    expect(runtime.getGlobal("move_x").numberOr(-1.0) == 10.0, "mouse move should capture cursor x");
    expect(runtime.getGlobal("move_y").numberOr(-1.0) == 20.0, "mouse move should capture cursor y");
    expect(runtime.getGlobal("move_delta_x").numberOr(-1.0) == 0.0 &&
           runtime.getGlobal("move_delta_y").numberOr(-1.0) == 0.0, "first pointer event should have zero delta");

    runtime.moveMouse(14.0F, 26.0F);
    expect(runtime.getGlobal("move_delta_x").numberOr(-1.0) == 4.0 &&
           runtime.getGlobal("move_delta_y").numberOr(-1.0) == 6.0, "mouse move should report signed pixel deltas");

    runtime.tick();
    expect(!runtime.getGlobal("left_down_condition").truthy(), "held mouse condition should be false before press");
    expect(runtime.getGlobal("right_not_down_condition").truthy(), "not-down condition should be true before press");

    runtime.pressMouseButton("LEFT", 20.0F, 30.0F);
    runtime.tick();
    expect(runtime.mouseButtonDown("PRIMARY"), "held state should accept primary alias");
    expect(runtime.getGlobal("left_down_condition").truthy(), "mouse button is down condition should detect press");
    expect(runtime.getGlobal("left_held_alias_condition").truthy(), "mouse button is held should alias is down");
    expect(runtime.getGlobal("press_count").numberOr(0.0) == 1.0, "press edge should dispatch once");
    expect(runtime.getGlobal("press_button").toString() == "LEFT", "press payload should use canonical button name");
    expect(runtime.getGlobal("press_x").numberOr(-1.0) == 20.0 &&
           runtime.getGlobal("press_y").numberOr(-1.0) == 30.0, "press payload should contain window-pixel coordinates");
    expect(runtime.getGlobal("press_delta_x").numberOr(-1.0) == 6.0 &&
           runtime.getGlobal("press_delta_y").numberOr(-1.0) == 4.0, "press payload should preserve pointer delta");

    runtime.moveMouse(24.0F, 29.0F);
    expect(runtime.getGlobal("move_button").toString() == "LEFT", "move payload should identify a held button during drag");
    expect(runtime.getGlobal("move_delta_x").numberOr(-1.0) == 4.0 &&
           runtime.getGlobal("move_delta_y").numberOr(-1.0) == -1.0, "drag movement should report signed deltas");

    runtime.pressMouseButton("RIGHT", 30.0F, 40.0F);
    runtime.tick();
    expect(!runtime.getGlobal("right_not_down_condition").truthy(), "not-down condition should become false while the button is held");
    runtime.moveMouse(31.0F, 41.0F);
    expect(runtime.getGlobal("move_button").toString() == "RIGHT", "latest pressed button should be reported while multiple buttons are held");
    runtime.releaseMouseButton("RIGHT", 32.0F, 42.0F);
    runtime.tick();
    expect(runtime.getGlobal("right_not_down_condition").truthy(), "not-down condition should become true after release");
    expect(runtime.getGlobal("right_release_button").toString() == "RIGHT", "release payload should identify its button");
    expect(runtime.getGlobal("right_release_x").numberOr(-1.0) == 32.0, "release payload should capture pointer position");
    expect(runtime.getGlobal("release_count").numberOr(0.0) == 1.0, "release edge should dispatch once");
    expect(runtime.mouseButtonDown("LEFT") && !runtime.mouseButtonDown("RIGHT"), "releasing one button should leave another held");

    runtime.moveMouse(33.0F, 43.0F);
    expect(runtime.getGlobal("move_button").toString() == "LEFT", "remaining held button should be active after release");
    runtime.releaseMouseButton("LEFT", 34.0F, 44.0F);
    runtime.tick();
    expect(!runtime.getGlobal("left_down_condition").truthy(), "held mouse condition should return false after release");
    expect(runtime.getGlobal("left_release_button").toString() == "LEFT", "left release should report its own name");
    expect(runtime.getGlobal("release_count").numberOr(0.0) == 2.0, "each accepted release should dispatch once");
    expect(!runtime.mouseButtonDown("LEFT"), "released button should no longer be held");

    runtime.moveMouse(35.0F, 45.0F);
    expect(runtime.getGlobal("move_button").toString().empty(), "unheld pointer movement should expose empty button name");

    runtime.pressMouseButton("LEFT", 40.0F, 50.0F);
    const double releaseCountBeforeFocusLoss = runtime.getGlobal("release_count").numberOr(0.0);
    runtime.clearHeldMouseButtons();
    runtime.tick();
    expect(!runtime.getGlobal("left_down_condition").truthy(), "focus loss should clear the script-level held condition");
    expect(!runtime.mouseButtonDown("LEFT"), "focus loss should clear held mouse buttons");
    runtime.moveMouse(41.0F, 51.0F);
    expect(runtime.getGlobal("move_button").toString().empty(), "pointer event after focus loss should show no held button");
    expect(runtime.getGlobal("move_delta_x").numberOr(-1.0) == 0.0 &&
           runtime.getGlobal("move_delta_y").numberOr(-1.0) == 0.0,
           "the first pointer movement after focus is regained should reset its delta baseline");
    expect(runtime.getGlobal("release_count").numberOr(0.0) == releaseCountBeforeFocusLoss,
           "clearing held buttons must not synthesize release events");

    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    runtime.tick();
    expect(runtime.getGlobal("resumed_release_button").toString() == "RIGHT", "release locals should survive wait suspension");
    expect(runtime.getGlobal("resumed_release_x").numberOr(-1.0) == 32.0, "release coordinates should survive wait suspension");
    expect(!runtime.hasErrors(), "valid mouse input should not produce diagnostics");

    std::filesystem::remove_all(root);
    if (failures != 0) {
        std::cerr << "CX_MOUSE_INPUT_RUNTIME_TESTS_FAILED failures=" << failures << '\n';
        return 1;
    }
    std::cout << "CX_MOUSE_INPUT_RUNTIME_TESTS_OK\n";
    return 0;
}
