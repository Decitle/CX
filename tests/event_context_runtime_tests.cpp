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

void writeText(const std::filesystem::path& path, const std::string& content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << content;
}
}

int main() {
    const auto root = std::filesystem::temp_directory_path() / "cx-event-context-file-attach-tests";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "scripts");

    writeText(root / "drop.txt", "event payload fixture");
    writeText(root / "scripts" / "main.cx", R"CX(
set {attached_path} to "not supplied"
set {dropped_path} to "not supplied"
set {resumed_dropped_path} to "not resumed"
set {drop_x} to -1
set {drop_y} to -1
set {drop_button} to "not supplied"
set {drop_count} to 0
set {drop_cursor_over_absolute} to false
set {drop_cursor_over_grid} to false
set {resumed_path} to "not resumed"
set {resumed_x} to -1
set {resumed_button} to "not resumed"

canvas "Drop":
    create button "drop_zone" at (10, 20) size (100, 50) label "Drop"
    create button "grid_drop_zone" at grid (127, 127) anchor bottom right size (100, 50) label "Grid drop"

on load:
    open canvas "Drop"

on file drop:
    if mouse cursor is over button "drop_zone":
        set {drop_cursor_over_absolute} to true
    else:
        set {drop_cursor_over_absolute} to false
    if mouse cursor is over button "grid_drop_zone":
        set {drop_cursor_over_grid} to true
    else:
        set {drop_cursor_over_grid} to false
    set {attached_path} to {_attached_file}
    set {dropped_path} to {_dropped_file}
    set {drop_x} to {_mouse_x}
    set {drop_y} to {_mouse_y}
    set {drop_button} to {_button_under_cursor}
    add 1 to {drop_count}
    wait 1 milliseconds
    set {resumed_path} to {_attached_file}
    set {resumed_dropped_path} to {_dropped_file}
    set {resumed_x} to {_mouse_x}
    set {resumed_button} to {_button_under_cursor}
)CX");

    cx::Runtime runtime(root);
    expect(runtime.loadScripts(), "file-attachment event fixture should load");
    runtime.setViewportSize(800.0F, 600.0F);

    // The public host API resolves a relative path against the project root before
    // dispatching the desktop file-drop event. The preferred and legacy local names
    // expose the same absolute path; open canvas buttons are hit-tested as well.
    runtime.attachFile("drop.txt", 12.5F, 37.25F);

    const auto expectedPath = std::filesystem::absolute(root / "drop.txt").lexically_normal().string();
    expect(runtime.getGlobal("attached_path").toString() == expectedPath,
           "legacy attachment local should contain the resolved absolute file path");
    expect(runtime.getGlobal("dropped_path").toString() == expectedPath,
           "preferred dropped-file local should contain the same absolute path");
    expect(runtime.getGlobal("drop_x").numberOr(-1.0) == 12.5,
           "file-attachment context should contain the cursor x coordinate");
    expect(runtime.getGlobal("drop_y").numberOr(-1.0) == 37.25,
           "file-attachment context should contain the cursor y coordinate");
    expect(runtime.getGlobal("drop_button").toString() == "drop_zone",
           "file-attachment context should identify the open canvas button under the cursor");
    expect(runtime.getGlobal("drop_cursor_over_absolute").truthy(),
           "mouse-over-button condition should recognize an absolute-layout drop target");
    expect(!runtime.getGlobal("drop_cursor_over_grid").truthy(),
           "mouse-over-button condition should reject a grid-layout target elsewhere");
    expect(runtime.getGlobal("drop_count").numberOr(0.0) == 1.0,
           "one accepted file attachment should dispatch exactly one event");
    expect(runtime.getGlobal("resumed_path").toString() == "not resumed",
           "a handler that reaches wait should suspend before its later statements");

    // A suspended event continuation must retain its original event-local payload.
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    runtime.tick();
    expect(runtime.getGlobal("resumed_path").toString() == expectedPath,
           "legacy file local should remain available after the handler resumes");
    expect(runtime.getGlobal("resumed_dropped_path").toString() == expectedPath,
           "preferred dropped-file local should remain available after the handler resumes");
    expect(runtime.getGlobal("resumed_x").numberOr(-1.0) == 12.5,
           "event-local cursor coordinates should remain available after the handler resumes");
    expect(runtime.getGlobal("resumed_button").toString() == "drop_zone",
           "event-local button ID should remain available after the handler resumes");

    // A drop elsewhere on the viewport reports an empty button ID.
    runtime.attachFile("drop.txt", 200.0F, 200.0F);
    expect(runtime.getGlobal("drop_button").toString().empty(),
           "file-attachment context should provide empty text when no canvas button is under the cursor");
    expect(!runtime.getGlobal("drop_cursor_over_absolute").truthy() &&
           !runtime.getGlobal("drop_cursor_over_grid").truthy(),
           "mouse-over-button conditions should reject a drop outside all open buttons");
    expect(runtime.getGlobal("drop_count").numberOr(0.0) == 2.0,
           "each accepted file attachment should dispatch exactly one event");
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    runtime.tick();
    expect(runtime.getGlobal("resumed_button").toString().empty(),
           "the empty button ID should also remain available after event-handler resumption");

    // This location lies inside the grid-anchored button only after viewport
    // scaling and bottom-right anchoring are resolved (800x600 from 1280x720).
    // A hit test against the source declaration's raw coordinates misses it.
    runtime.attachFile("drop.txt", 750.0F, 580.0F);
    expect(runtime.getGlobal("drop_button").toString() == "grid_drop_zone",
           "file-attachment payload should hit-test scaled grid/anchor button bounds");
    expect(!runtime.getGlobal("drop_cursor_over_absolute").truthy() &&
           runtime.getGlobal("drop_cursor_over_grid").truthy(),
           "mouse-over-button condition and file-drop button ID should agree for resolved grid bounds");
    expect(runtime.getGlobal("drop_count").numberOr(0.0) == 3.0,
           "grid-layout file attachment should dispatch exactly one event");

    // Empty files are still readable regular files. The path is normalized before
    // validation, and no attempt is made to interpret or load the file's contents.
    writeText(root / "empty.txt", "");
    runtime.attachFile("missing/../empty.txt", 40.0F, 40.0F);
    const auto expectedEmptyPath = std::filesystem::absolute(root / "empty.txt").lexically_normal().string();
    expect(runtime.getGlobal("dropped_path").toString() == expectedEmptyPath,
           "a zero-byte regular file should be accepted and its normalized absolute path supplied");
    expect(runtime.getGlobal("drop_count").numberOr(0.0) == 4.0,
           "a valid zero-byte file should dispatch exactly one file-drop event");

    // Invalid drops must not dispatch handlers. A directory is not a file, and a
    // missing path must be rejected before the event exposes it to scripts.
    const auto invalidRoot = root / "invalid-inputs";
    std::filesystem::create_directories(invalidRoot / "scripts");
    std::filesystem::create_directories(invalidRoot / "folder");
    writeText(invalidRoot / "scripts" / "main.cx", R"CX(
set {drop_count} to 0
on file drop:
    add 1 to {drop_count}
)CX");
    cx::Runtime invalidRuntime(invalidRoot);
    expect(invalidRuntime.loadScripts(), "invalid file-drop fixture should load");
    invalidRuntime.attachFile({}, 0.0F, 0.0F);
    invalidRuntime.attachFile("missing.txt", 0.0F, 0.0F);
    invalidRuntime.attachFile("folder", 0.0F, 0.0F);
    expect(invalidRuntime.getGlobal("drop_count").numberOr(0.0) == 0.0,
           "missing paths and directories must not dispatch file-drop handlers");
    expect(invalidRuntime.hasErrors(),
           "rejected file-drop paths should produce diagnostics");

    expect(!runtime.hasErrors(), "valid file-attachment context should not produce runtime diagnostics");
    std::filesystem::remove_all(root);

    if (failures != 0) {
        std::cerr << "CX_EVENT_CONTEXT_RUNTIME_TESTS_FAILED failures=" << failures << '\n';
        return 1;
    }
    std::cout << "CX_EVENT_CONTEXT_RUNTIME_TESTS_OK\n";
    return 0;
}
