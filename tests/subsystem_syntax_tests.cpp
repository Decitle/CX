#include "cx/script.hpp"

#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {
int failures = 0;
void expect(bool condition, const std::string& message) {
    if (condition) return;
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
}
cx::ScriptProgram parse(const std::string& source) {
    return cx::ScriptParser{}.parseText(source, "<subsystem-syntax-corpus>");
}
void expectRejected(const std::string& source, const std::string& label) {
    const auto program = parse(source);
    expect(!program.diagnostics.empty(), "invalid syntax case '" + label + "' must be rejected");
}
void testSupportedSettingNamesAndRejectUnknowns() {
    const std::vector<std::string> supported = {
        "engine::window_title", "engine::window_width", "engine::window_height", "engine::vsync",
        "engine::target_fps", "engine::tick_rate", "engine::gravity", "engine::console_enabled",
        "engine::show_debug_overlay", "engine::texture_filter", "engine::pixel_perfect",
        "engine::lighting_enabled", "engine::screen_flash", "engine::ambient_light",
        "engine::lighting_quality", "engine::ui_scale", "engine::ui_reference_width",
        "engine::ui_reference_height", "engine::world_view_height_tiles", "engine::camera_follow",
        "engine::resolution_mode", "engine::font_path"
    };
    expect(supported.size() == 22, "engine settings inventory should contain 22 supported names");
    for (const auto& name : supported)
        expect(cx::isSupportedEngineSettingName(name), "known engine setting should be accepted: " + name);
    expect(!cx::isSupportedEngineSettingName("engine::tik_rate"),
           "unknown or misspelled engine settings should be rejected");

    expectRejected("set engine::tik_rate to 5\n", "unknown engine setting name");
    expectRejected(R"CX(on tick:
    if key "Banana" is down:
        log "never"
)CX", "unknown held-key condition identifier");
}

void testNaturalFormsNormalizeToExistingSemantics() {
    const auto program = parse(R"CX(
on load:
    create wave "tone" duration 0.25 sample rate 44100
    set beam "shaft" endpoint light radius to 180
    tween entity "boulder" to (20, 40) over 0.9 seconds easing ease in out
on projectile hit entity "warden":
    set {last_hit_damage} to {_hit_damage}
on entity "player" enter trigger "door":
    set {last_actor} to {_trigger_actor}
canvas "Natural":
    create text "Paused" at (300, 180) font size 24
    create button "play" at grid (127, 1) anchor top right size (180, 44) label "Play"
)CX");
    expect(program.diagnostics.empty(), "natural subsystem syntax should parse");
    expect(program.handlers.size() == 3, "load, projectile-hit, and trigger-enter handlers should be retained");
    if (program.handlers.size() == 3) {
        const auto& load = program.handlers[0];
        expect(load.type == cx::EventType::Load, "first handler should remain the load event");
        expect(load.body.size() == 3, "load handler should contain wave, beam, and tween statements");
        if (load.body.size() == 3) {
            expect(load.body[0].type == cx::StatementType::CreateWave, "natural sample rate should create a wave");
            expect(load.body[0].property == "44100", "sample rate should preserve its numeric value");
            expect(load.body[1].type == cx::StatementType::SetBeam, "natural endpoint-light property should set a beam");
            expect(load.body[1].property == "endpoint_light_radius", "spaced beam property should normalize to compatibility key");
            expect(load.body[2].type == cx::StatementType::TweenEntity, "natural easing phrase should create a tween");
            expect(load.body[2].property == "ease_in_out", "spaced easing should normalize to compatibility key");
        }
        expect(program.handlers[1].type == cx::EventType::ProjectileHit &&
               program.handlers[1].selector == "warden",
               "projectile-hit header should require and retain its target selector");
        expect(program.handlers[2].type == cx::EventType::TriggerEnter &&
               program.handlers[2].selector == "player" &&
               program.handlers[2].secondarySelector == "door",
               "trigger header should retain its explicit actor/trigger pair");
    }
    expect(program.canvases.size() == 1, "natural canvas should be retained");
    if (program.canvases.size() == 1 && program.canvases[0].elements.size() == 2) {
        const auto& text = program.canvases[0].elements[0];
        const auto& button = program.canvases[0].elements[1];
        expect(text.type == cx::CanvasElementType::Text && text.fontSize == 24,
               "font size should accept natural spacing and preserve its value");
        expect(button.type == cx::CanvasElementType::Button && button.anchor == "top_right",
               "spaced anchors should normalize to the existing anchor key");
    } else expect(false, "natural canvas should contain two elements");
}
void testPathSpeedExpressionsAndLegacyNumberAlias() {
    const auto program = parse(R"CX(
on load:
    set {_path_speed} to 2
    set path of "npc" to path "patrol" with speed {_path_speed} / 2
    set path of "npc" to path "patrol" with speed 1.25
    set path of "npc" to path "patrol" with speed "0.75"
on tick:
    move entity "npc" using WASD at speed {_path_speed} * 80
    move entity "npc" using arrows at speed 120
)CX");
    expect(program.diagnostics.empty(), "path and movement speed should accept variables, arithmetic expressions, direct numbers, and legacy quoted path numbers");
    expect(program.handlers.size() == 2 && program.handlers[0].body.size() == 4 && program.handlers[1].body.size() == 2,
           "path and movement speed forms should be retained under their respective event handlers");
    if (program.handlers.size() == 2 && program.handlers[0].body.size() == 4) {
        const auto& expression = program.handlers[0].body[1];
        const auto& number = program.handlers[0].body[2];
        const auto& legacy = program.handlers[0].body[3];
        expect(expression.type == cx::StatementType::SetEntityPath &&
               expression.property == "{_path_speed} / 2",
               "path speed should preserve an arithmetic expression for runtime evaluation");
        expect(number.type == cx::StatementType::SetEntityPath && number.property == "1.25",
               "unquoted path speed should be stored as a numeric expression");
        expect(legacy.type == cx::StatementType::SetEntityPath && legacy.property == "0.75",
               "legacy quoted numeric path speed should normalize to the same numeric expression");
    }
    if (program.handlers.size() == 2 && program.handlers[1].body.size() == 2) {
        const auto& wasd = program.handlers[1].body[0];
        const auto& arrows = program.handlers[1].body[1];
        expect(wasd.type == cx::StatementType::MoveEntityInput && wasd.expression == "{_path_speed} * 80",
               "WASD movement should preserve a variable-based arithmetic speed expression");
        expect(arrows.type == cx::StatementType::MoveEntityInput && arrows.expression == "120",
               "arrow-key movement should continue accepting an unquoted numeric speed");
    }
    expectRejected(R"CX(
on load:
    set path of "npc" to path "patrol" with speed
)CX", "path speed with a missing expression");
    expectRejected(R"CX(
on tick:
    move entity "npc" using WASD at speed
)CX", "movement input with a missing speed expression");
}
void testProceduralAudioLayerExpressionsAndLightProperties() {
    const auto program = parse(R"CX(
on load:
    set {_frequency} to 440
    set {_amplitude} to 0.2
    set {_noise_seed} to 12
    create wave "tone" duration 0.2 sample rate 44100
    add sine wave to "tone" frequency {_frequency} * 2 amplitude {_amplitude} / 2 phase 0.25 + 0.1
    add square wave to "tone" frequency 220 amplitude 0.1
    add triangle wave to "tone" frequency 330 amplitude 0.1
    add saw wave to "tone" frequency 110 amplitude 0.1
    add noise wave to "tone" amplitude {_amplitude} seed {_noise_seed} + 1
    set wave "tone" envelope attack 0.02 decay 0.05 sustain 0.7 release 0.1
    normalize wave "tone"
    save wave "tone" to "assets/audio/tone.wav"
    visualize wave "tone" to "assets/audio/tone.svg"
    play sound "tone"
    create light "torch" at (8, 5)
    set light "torch" radius to 180
    set light "torch" intensity to 0.85
    set light "torch" direction to 35
    set light "torch" beam to 55
    set light "torch" color to (255, 190, 120)
    set screen opacity to 0.25
    fade screen to opacity 0.5 over 250 milliseconds
    shake screen for 200 milliseconds with amplitude 0.35
)CX");
    expect(program.diagnostics.empty(),
           "wave-layer numeric expressions, all waveform kinds, light properties, and screen effects should parse");
    expect(program.handlers.size() == 1, "audio/light/screen sample should remain one startup handler");
    if (program.handlers.size() == 1) {
        const auto& body = program.handlers.front().body;
        const auto has = [&](cx::StatementType type, const std::string& property) {
            for (const auto& statement : body) {
                if (statement.type == type && statement.property == property) return true;
            }
            return false;
        };
        expect(has(cx::StatementType::AddWaveLayer, "sine") &&
               has(cx::StatementType::AddWaveLayer, "square") &&
               has(cx::StatementType::AddWaveLayer, "triangle") &&
               has(cx::StatementType::AddWaveLayer, "saw") &&
               has(cx::StatementType::AddWaveLayer, "noise"),
               "all five procedural waveform-layer commands should retain their kind");
        bool hasExpressionLayer = false;
        for (const auto& statement : body) {
            if (statement.type == cx::StatementType::AddWaveLayer &&
                statement.property == "sine" &&
                statement.expression.find("{_frequency} * 2") != std::string::npos &&
                statement.expression.find("{_amplitude} / 2") != std::string::npos) {
                hasExpressionLayer = true;
            }
        }
        expect(hasExpressionLayer, "wave-layer parameter expressions should be preserved for runtime evaluation");
        expect(has(cx::StatementType::SetLight, "radius") &&
               has(cx::StatementType::SetLight, "intensity") &&
               has(cx::StatementType::SetLight, "direction") &&
               has(cx::StatementType::SetLight, "beam") &&
               has(cx::StatementType::SetLight, "color"),
               "all five whitelisted light properties should be supported");
        expect(has(cx::StatementType::SetScreenOpacity, "") &&
               has(cx::StatementType::FadeScreen, "to_opacity") &&
               has(cx::StatementType::ShakeScreen, ""),
               "immediate opacity, timed opacity fade, and explicit screen shake should parse");
    }
}
void testUnderscoredCompatibilityAliases() {
    const auto program = parse(R"CX(
on load:
    create wave "tone" duration 0.25 sample_rate 22050
    set beam "shaft" endpoint_light_radius to 90
    tween entity "boulder" to (20, 40) over 0.9 seconds easing ease_in_out
canvas "Legacy":
    create text "Paused" at (300, 180) font_size 18
    create button "play" at grid (127, 1) anchor top_right size (180, 44) label "Play"
)CX");
    expect(program.diagnostics.empty(), "underscored compatibility spellings should remain accepted");
    expect(program.handlers.size() == 1 && program.handlers[0].body.size() == 3,
           "legacy audio, beam, and tween statements should be retained");
    if (program.handlers.size() == 1 && program.handlers[0].body.size() == 3) {
        expect(program.handlers[0].body[0].property == "22050", "sample_rate should preserve its value");
        expect(program.handlers[0].body[1].property == "endpoint_light_radius", "endpoint_light_radius should retain its key");
        expect(program.handlers[0].body[2].property == "ease_in_out", "ease_in_out should retain its key");
    }
    expect(program.canvases.size() == 1 && program.canvases[0].elements.size() == 2,
           "legacy canvas forms should remain accepted");
    if (program.canvases.size() == 1 && program.canvases[0].elements.size() == 2) {
        expect(program.canvases[0].elements[0].fontSize == 18, "font_size should preserve its value");
        expect(program.canvases[0].elements[1].anchor == "top_right", "top_right anchor should remain accepted");
    }
}
void testCanonicalRecoveryHintsUseNaturalForms() {
    const auto invalidText = parse(R"CX(canvas "Bad":
    create text "Paused" at (300, 180) font size 0
)CX");
    expect(!invalidText.diagnostics.empty(), "invalid canvas font size should produce a diagnostic");
    if (!invalidText.diagnostics.empty()) {
        const auto& suggestion = invalidText.diagnostics.front().suggestion;
        expect(suggestion.find("font size 24") != std::string::npos,
               "canvas text recovery should recommend the canonical word-spaced font size");
        expect(suggestion.find("font_size") == std::string::npos,
               "canvas text recovery should not recommend the legacy underscored alias");
    }

    const auto invalidTween = parse(R"CX(on load:
    tween entity "boulder" to (20, 40) over 0.9 seconds easing ease around
)CX");
    expect(!invalidTween.diagnostics.empty(), "invalid tween easing should produce a diagnostic");
    if (!invalidTween.diagnostics.empty()) {
        const auto& suggestion = invalidTween.diagnostics.front().suggestion;
        expect(suggestion.find("easing ease in out") != std::string::npos,
               "tween recovery should recommend the canonical word-spaced easing phrase");
        expect(suggestion.find("ease_in_out") == std::string::npos,
               "tween recovery should not recommend the legacy underscored easing alias");
    }
}

void testNegativeAmbiguousAndMissingContextForms() {
    const std::vector<std::pair<std::string, std::string>> rejected = {
        {R"CX(canvas "Bad":
    create text "Paused" at (0, 0) font size "large"
)CX", "font size with a text value"},
        {R"CX(canvas "Bad":
    create button "play" at grid (127, 1) anchor top diagonal size (180, 44) label "Play"
)CX", "unknown canvas anchor"},
        {R"CX(on load:
    create wave "tone" duration 0.25 sample rate fast
)CX", "non-numeric sample rate"},
        {R"CX(on load:
    tween entity "boulder" to (20, 40) over 0.9 seconds easing ease around
)CX", "unknown easing phrase"},
        {R"CX(on load:
    set beam "shaft" endpoint glow radius to 180
)CX", "unknown beam property"},
        {R"CX(on press mouse button "   ":
    set {pressed} to true
)CX", "mouse-press event with a whitespace-only button selector"},
        {R"CX(on release mouse button "SIDE":
    set {released} to true
)CX", "mouse-release event with an unsupported button selector"},
        {R"CX(on load:
    set light "torch" blur to 20
)CX", "unknown light property"}, 
        {R"CX(on projectile hit:
    set {damage} to {_hit_damage}
)CX", "projectile-hit without target selector"},
        {R"CX(on entity "player" enter trigger:
    set {actor} to {_trigger_actor}
)CX", "trigger event without trigger selector"},
        {R"CX(on projectile hit entity "   ":
    set {damage} to {_hit_damage}
)CX", "projectile-hit with an empty quoted selector"},
        {R"CX(on tween complete for entity "   ":
    set {name} to {_tween_entity}
)CX", "tween completion with an empty quoted selector"},
        {R"CX(on animation complete "   " for entity "player":
    set {clip} to {_animation_name}
)CX", "animation completion with an empty clip selector"},
        {R"CX(on entity "   " focus enter entity "chest":
    set {focus} to {_focus_entity}
)CX", "focus event with an empty actor selector"},
        {R"CX(on entity "player" focus exit entity "   ":
    set {focus} to {_focus_entity}
)CX", "focus event with an empty target selector"},
        {R"CX(on entity "player" exit trigger "   ":
    set {actor} to {_trigger_actor}
)CX", "trigger event with an empty quoted selector"},
        {R"CX(when key "   " is pressed:
    set {pressed} to true
)CX", "key event with an empty quoted selector"},
        {R"CX(on button click "   ":
    set {clicked} to true
)CX", "button event with an empty quoted selector"},
        {R"CX(on press key "SPACE:
    set {pressed} to true
)CX", "key event with an unmatched opening quote"},
        {R"CX(on key press SPACE":
    set {pressed} to true
)CX", "key event with an unmatched closing quote"},
        {R"CX(every 604800001 ticks:
    set {periodic} to true
)CX", "periodic tick count above the maximum possible seven-day interval"},
        {R"CX(canvas "Bad":
    create button "play" at grid (127, 1) anchor top right bottom left size (180, 44) label "Play"
)CX", "ambiguous multiple-anchor phrase"}
    };
    for (const auto& item : rejected) expectRejected(item.first, item.second);
}
}
int main() {
    testSupportedSettingNamesAndRejectUnknowns();
    testNaturalFormsNormalizeToExistingSemantics();
    testUnderscoredCompatibilityAliases();
    testProceduralAudioLayerExpressionsAndLightProperties();
    testPathSpeedExpressionsAndLegacyNumberAlias();
    testCanonicalRecoveryHintsUseNaturalForms();
    testNegativeAmbiguousAndMissingContextForms();
    if (failures != 0) {
        std::cerr << "CX_SUBSYSTEM_SYNTAX_TESTS_FAILED failures=" << failures << '\n';
        return 1;
    }
    std::cout << "CX_SUBSYSTEM_SYNTAX_TESTS_OK\n";
    return 0;
}
