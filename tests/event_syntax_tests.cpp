#include "cx/script.hpp"

#include <algorithm>
#include <iostream>
#include <string>

namespace {
int failures = 0;

void expect(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
}
}

int main() {
    const std::string source = R"CX(
on load:
    set {load_seen} to true
on start:
    set {start_seen} to true
on startup:
    set {startup_seen} to true
on project start:
    set {project_start_seen} to true
on project load:
    set {project_load_seen} to true
on initialize:
    set {initialize_seen} to true

on tick:
    set {tick_seen} to true
every tick:
    set {every_tick_seen} to true
on every tick:
    set {on_every_tick_seen} to true
each tick:
    set {each_tick_seen} to true
on each tick:
    set {on_each_tick_seen} to true
every 250 milliseconds:
    set {periodic_seen} to true
on every 1 second:
    set {periodic_seconds_seen} to true
every 604800000 ticks:
    set {periodic_ticks_seen} to true

on file drop:
    set {file_drop_seen} to true
on file dropped:
    set {file_dropped_seen} to true
on file attach:
    set {file_attach_seen} to true
on file attached:
    set {file_attached_seen} to true

on projectile hit entity " WARDEN ":
    set {projectile_hit_seen} to true
on tween complete for entity " Boulder ":
    set {tween_complete_seen} to true
on animation complete " Wake " for entity " Player ":
    set {animation_complete_seen} to true
on entity " Player " focus enter entity " Chest ":
    set {focus_enter_seen} to true
on entity " Player " focus exit entity " Chest ":
    set {focus_exit_seen} to true
on entity " Player " enter trigger " Door ":
    set {trigger_enter_seen} to true
on entity " Player " exit trigger " Door ":
    set {trigger_exit_seen} to true

on press key "SPACE":
    set {space_seen} to true
on press key P:
    set {unquoted_p_seen} to true
on key press Q:
    set {unquoted_q_seen} to true
on key press "A":
    set {a_seen} to true
on key "RETURN" pressed:
    set {enter_seen} to true
when key "ESC" is pressed:
    set {escape_seen} to true
on press escape:
    set {escape_alias_seen} to true
on press key escape:
    set {escape_key_alias_seen} to true
when escape is pressed:
    set {escape_when_alias_seen} to true
on release key "SPACE":
    set {space_release_seen} to true
on key release P:
    set {p_release_seen} to true
on key "RETURN" released:
    set {enter_release_seen} to true
when key "ESC" is released:
    set {escape_release_seen} to true
when escape is released:
    set {escape_when_release_seen} to true
on release escape:
    set {escape_release_alias_seen} to true

on press mouse button "LEFT":
    set {left_press_seen} to true
on mouse button "PRIMARY" pressed:
    set {primary_press_seen} to true
when mouse button "MIDDLE" is pressed:
    set {middle_press_seen} to true
on press mouse button BUTTON4:
    set {extra_press_seen} to true
on release mouse button "LEFT":
    set {left_release_seen} to true
on mouse button "SECONDARY" released:
    set {secondary_release_seen} to true
when mouse button "MIDDLE" is released:
    set {middle_release_seen} to true
on release mouse button BUTTON5:
    set {extra_release_seen} to true
on mouse move:
    set {mouse_move_seen} to true
on mouse moved:
    set {mouse_moved_seen} to true

on press mouse button "LMB":
    set {left_lmb_seen} to true
on press mouse button "BUTTON1":
    set {left_button1_seen} to true
on press mouse button "MOUSE1":
    set {left_mouse1_seen} to true
on release mouse button "RMB":
    set {right_rmb_seen} to true
on release mouse button "BUTTON2":
    set {right_button2_seen} to true
on release mouse button "MOUSE2":
    set {right_mouse2_seen} to true
on press mouse button "MMB":
    set {middle_mmb_seen} to true
on press mouse button "BUTTON3":
    set {middle_button3_seen} to true
on press mouse button "MOUSE3":
    set {middle_mouse3_seen} to true
on release mouse button "X1":
    set {extra1_x1_seen} to true
on release mouse button "BUTTON4":
    set {extra1_button4_seen} to true
on release mouse button "MOUSE4":
    set {extra1_mouse4_seen} to true
on press mouse button "X2":
    set {extra2_x2_seen} to true
on press mouse button "BUTTON5":
    set {extra2_button5_seen} to true
on press mouse button "MOUSE5":
    set {extra2_mouse5_seen} to true

on click button "resume":
    set {resume_seen} to true
on button click "settings":
    set {settings_seen} to true
on button "quit" click:
    set {quit_click_seen} to true
on button "confirm" clicked:
    set {confirm_clicked_seen} to true
when button "save" is clicked:
    set {save_seen} to true
)CX";

    const auto program = cx::ScriptParser{}.parseText(source);
    expect(program.diagnostics.empty(), "all canonical event headers and documented aliases should parse without diagnostics");
    expect(program.handlers.size() == 70, "every event declaration should produce one handler");

    const auto countType = [&](cx::EventType type) {
        return static_cast<std::size_t>(std::count_if(
            program.handlers.begin(), program.handlers.end(),
            [type](const cx::EventHandler& handler) { return handler.type == type; }));
    };
    const auto countSelector = [&](cx::EventType type, const std::string& selector) {
        return static_cast<std::size_t>(std::count_if(
            program.handlers.begin(), program.handlers.end(),
            [&](const cx::EventHandler& handler) {
                return handler.type == type && handler.selector == selector;
            }));
    };
    const auto hasEvent = [&](cx::EventType type, const std::string& selector,
                              const std::string& secondarySelector = std::string()) {
        return std::any_of(program.handlers.begin(), program.handlers.end(),
            [&](const cx::EventHandler& handler) {
                return handler.type == type && handler.selector == selector &&
                       handler.secondarySelector == secondarySelector;
            });
    };

    expect(countType(cx::EventType::Load) == 6, "all startup aliases should map to the load event");
    expect(countType(cx::EventType::Tick) == 5, "all fixed-step tick aliases should map to tick");
    expect(countType(cx::EventType::Periodic) == 3, "duration-based schedules should retain the periodic event type");
    expect(std::any_of(program.handlers.begin(), program.handlers.end(), [](const cx::EventHandler& handler) {
        return handler.type == cx::EventType::Periodic && handler.intervalValue == 604800000.0 &&
               handler.intervalUnit == "ticks";
    }), "the parser should retain long tick intervals until the effective tick rate is known");
    expect(countType(cx::EventType::FileAttach) == 4, "all file-drop/attachment header aliases should map to the same event");

    expect(hasEvent(cx::EventType::ProjectileHit, "warden"), "projectile-hit selectors should trim and lowercase entity names");
    expect(hasEvent(cx::EventType::TweenComplete, "boulder"), "tween completion selectors should trim and lowercase entity names");
    expect(hasEvent(cx::EventType::AnimationComplete, "player", "wake"),
           "animation completion should normalize the entity and clip selectors independently");
    expect(hasEvent(cx::EventType::FocusEnter, "player", "chest") &&
           hasEvent(cx::EventType::FocusExit, "player", "chest"),
           "focus transition headers should preserve their explicit actor/target pair");
    expect(hasEvent(cx::EventType::TriggerEnter, "player", "door") &&
           hasEvent(cx::EventType::TriggerExit, "player", "door"),
           "trigger transition headers should preserve their explicit actor/trigger pair");

    expect(hasEvent(cx::EventType::KeyPress, "SPACE"), "quoted press-key syntax should remain valid");
    expect(hasEvent(cx::EventType::KeyPress, "P") && hasEvent(cx::EventType::KeyPress, "Q"),
           "single-token key names should remain valid without quotes in both supported word orders");
    expect(hasEvent(cx::EventType::KeyPress, "A"), "key-press word order should remain valid");
    expect(hasEvent(cx::EventType::KeyPress, "ENTER"), "RETURN should canonicalize to ENTER");
    expect(countType(cx::EventType::KeyPress) == 9, "all documented key forms should map to key press");
    expect(hasEvent(cx::EventType::KeyPress, "ESCAPE"), "ESC and the escape aliases should canonicalize consistently");

    expect(hasEvent(cx::EventType::KeyRelease, "SPACE"), "release-key syntax should be valid");
    expect(hasEvent(cx::EventType::KeyRelease, "P"), "key-release word order should accept a single-token unquoted key");
    expect(hasEvent(cx::EventType::KeyRelease, "ENTER"), "RETURN should canonicalize consistently for key release");
    expect(hasEvent(cx::EventType::KeyRelease, "ESCAPE"), "escape release aliases should canonicalize consistently");
    expect(countType(cx::EventType::KeyRelease) == 6, "all documented key-release forms should map to key release");
    const auto invalidPressKey = cx::ScriptParser{}.parseText("on press key \"Spcae\":\\n    log \"bad\"\\n");
    expect(!invalidPressKey.diagnostics.empty(), "misspelled key names in press events should be rejected");
    const auto invalidReleaseKey = cx::ScriptParser{}.parseText("on release key \"Banana\":\\n    log \"bad\"\\n");
    expect(!invalidReleaseKey.diagnostics.empty(), "unsupported key names in release events should be rejected");
    for (const std::string key : {"A", "Z", "0", "9", "SPACE", "ENTER", "RETURN", "ESCAPE", "ESC",
                                  "TAB", "BACKSPACE", "LEFT", "RIGHT", "UP", "DOWN", "ADD", "SUBTRACT",
                                  "SHIFT", "CTRL", "F1", "F12"}) {
        expect(cx::isSupportedEventKeyName(key), "key validator should accept host key " + key);
    }
    expect(!cx::isSupportedEventKeyName("Spcae"), "key validator should reject misspellings");
    expect(!cx::isSupportedEventKeyName("Banana"), "key validator should reject unsupported names");

    expect(countType(cx::EventType::MousePress) == 13, "canonical names and all documented left/right/middle/extra-button aliases should map to mouse press");
    expect(countSelector(cx::EventType::MousePress, "LEFT") == 5, "PRIMARY, LMB, BUTTON1, and MOUSE1 should all normalize to LEFT");
    expect(countSelector(cx::EventType::MousePress, "MIDDLE") == 4, "MMB, BUTTON3, and MOUSE3 should all normalize to MIDDLE");
    expect(countSelector(cx::EventType::MousePress, "EXTRA2") == 3, "X2, BUTTON5, and MOUSE5 should all normalize to EXTRA2");
    expect(hasEvent(cx::EventType::MousePress, "LEFT"), "left mouse press should canonicalize to LEFT");
    expect(hasEvent(cx::EventType::MousePress, "EXTRA1"), "BUTTON4 should canonicalize to EXTRA1");
    expect(countType(cx::EventType::MouseRelease) == 10, "canonical names and documented right/extra-button aliases should map to mouse release");
    expect(countSelector(cx::EventType::MouseRelease, "RIGHT") == 4, "SECONDARY, RMB, BUTTON2, and MOUSE2 should all normalize to RIGHT");
    expect(countSelector(cx::EventType::MouseRelease, "EXTRA1") == 3, "X1, BUTTON4, and MOUSE4 should all normalize to EXTRA1");
    expect(hasEvent(cx::EventType::MouseRelease, "RIGHT"), "SECONDARY should canonicalize to RIGHT for release");
    expect(hasEvent(cx::EventType::MouseRelease, "EXTRA2"), "BUTTON5 should canonicalize to EXTRA2");
    expect(countType(cx::EventType::MouseMove) == 2, "mouse-move aliases should map to the shared event");
    const auto invalidMouseButton = cx::ScriptParser{}.parseText("on press mouse button \"SIDE\":\n    broadcast \"bad\"\n");
    expect(!invalidMouseButton.diagnostics.empty(), "unsupported mouse button names should be rejected");

    expect(hasEvent(cx::EventType::ButtonClick, "resume"), "click-button syntax should remain valid");
    expect(hasEvent(cx::EventType::ButtonClick, "settings"), "button-click syntax should remain valid");
    expect(countType(cx::EventType::ButtonClick) == 5, "all documented button-click aliases should map to button click");
    expect(hasEvent(cx::EventType::ButtonClick, "quit"), "button click syntax should remain valid");
    expect(hasEvent(cx::EventType::ButtonClick, "confirm"), "button clicked syntax should remain valid");
    expect(hasEvent(cx::EventType::ButtonClick, "save"), "when-button-clicked syntax should remain valid");

    if (failures != 0) {
        std::cerr << "CX_EVENT_SYNTAX_TESTS_FAILED failures=" << failures << '\n';
        return 1;
    }
    std::cout << "CX_EVENT_SYNTAX_TESTS_OK\n";
    return 0;
}
