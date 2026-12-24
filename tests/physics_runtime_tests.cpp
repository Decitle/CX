#include "cx/runtime.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

void expect(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void write(const std::filesystem::path& path, const std::string& contents) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary);
    output << contents;
    if (!output) throw std::runtime_error("could not write physics fixture");
}

bool near(float actual, float expected, float epsilon = 0.08F) {
    return std::abs(actual - expected) <= epsilon;
}

void createRoom(const std::filesystem::path& root, bool floor, bool wall) {
    write(root / "assets" / "textures" / "stone.png", "placeholder");
    write(root / "assets" / "textures" / "wall.png", "placeholder");
    write(root / "assets" / "collision.json", R"JSON({
  "schema": "cx-collision", "version": 1, "default": "none",
  "textures": {"stone": "none", "wall": "solid"}
})JSON");
    std::string tiles = "[";
    for (int y = 0; y < 6; ++y) {
        if (y != 0) tiles += ",";
        tiles += "[";
        for (int x = 0; x < 8; ++x) {
            if (x != 0) tiles += ",";
            const bool solid = (floor && y == 5) || (wall && x == 3);
            tiles += solid ? "\"wall\"" : "\"stone\"";
        }
        tiles += "]";
    }
    tiles += "]";
    write(root / "rooms" / "arena.room.json",
        "{\"schema\":\"cx-room\",\"version\":1,\"name\":\"arena\","
        "\"width\":8,\"height\":6,\"tileSize\":32,\"tiles\":" + tiles +
        ",\"entrances\":{\"spawn\":{\"x\":0,\"y\":0}}}");
}

void createBodyScript(const std::filesystem::path& root, const std::string& extra,
                      float x = 32.0F, float y = 32.0F) {
    write(root / "scripts" / "main.cx",
        "load room \"arena\"\n"
        "enter room \"arena\" at (0, 0)\n"
        "create entity \"player\" with texture {$stone}\n"
        "set entity \"player\" position to (" + std::to_string(x) + ", " +
        std::to_string(y) + ")\n"
        "set entity \"player\" physics to true\n" + extra);
}

void testGravityLandingAndJump() {
    const auto root = std::filesystem::temp_directory_path() / "cx-physics-gravity-landing-tests";
    std::filesystem::remove_all(root);
    createRoom(root, true, false);
    createBodyScript(root,
        "set entity \"player\" hitbox to (32, 32) offset (0, 0)\n"
        "set engine::gravity to 980\n");
    cx::Runtime runtime(root);
    expect(runtime.loadScripts(), "gravity/landing fixture should load");
    expect(runtime.sprites().at("player").physicsEnabled,
           "physics must remain an explicit entity opt-in");
    for (int tick = 0; tick < 60; ++tick) runtime.tick();
    const auto& landed = runtime.sprites().at("player");
    expect(landed.grounded, "a falling body should report grounded on the solid floor");
    expect(near(landed.y, 128.0F, 0.2F),
           "a 32-pixel body should stop at the top of the fifth 32-pixel room row");
    expect(near(landed.velocityY, 0.0F),
           "landing should clear downward velocity instead of repeatedly pushing into the floor");
    expect(runtime.getGlobal("entity::player::grounded").truthy(),
           "grounded state should be available to script conditions");
    expect(near(static_cast<float>(runtime.getGlobal("entity::player::velocity_y").numberOr(1.0)), 0.0F),
           "script velocity globals should reflect the resolved physics velocity");

    runtime.executeInline("set entity \"player\" vertical velocity to -420");
    for (int tick = 0; tick < 10; ++tick) runtime.tick();
    expect(runtime.sprites().at("player").y < 128.0F,
           "a negative vertical velocity should launch the body upward");
    expect(!runtime.sprites().at("player").grounded,
           "a jumping body should no longer report grounded");
    for (int tick = 0; tick < 90; ++tick) runtime.tick();
    expect(runtime.sprites().at("player").grounded,
           "the jumping body should return to the floor under gravity");
    expect(!runtime.hasErrors(), "gravity/landing/jump should not produce diagnostics");
    std::filesystem::remove_all(root);
}

void testSweptPhysicsStopsBeforeWall() {
    const auto root = std::filesystem::temp_directory_path() / "cx-physics-wall-sweep-tests";
    std::filesystem::remove_all(root);
    createRoom(root, false, true);
    createBodyScript(root,"set engine::gravity to 0\nset entity \"player\" velocity to (10000, 0)\n",32.0F,32.0F);
    cx::Runtime runtime(root);
    expect(runtime.loadScripts(), "high-speed physics fixture should load");
    runtime.tick();
    const auto& player = runtime.sprites().at("player");
    expect(near(player.x, 64.0F, 0.2F),
           "a fast body should stop flush against a thin solid tile wall without tunneling");
    expect(near(player.velocityX, 0.0F),
           "horizontal contact should clear velocity into the wall");
    expect(!runtime.hasErrors(), "swept wall collision should not produce diagnostics");
    std::filesystem::remove_all(root);
}

void testTopDownGravityScaleAndInput() {
    const auto root = std::filesystem::temp_directory_path() / "cx-physics-topdown-tests";
    std::filesystem::remove_all(root);
    createRoom(root, false, false);
    createBodyScript(root,
        "set engine::gravity to 980\n"
        "set entity \"player\" gravity scale to 0\n"
        "on tick:\n"
        "    move entity \"player\" using arrows at speed 120\n");
    cx::Runtime runtime(root);
    expect(runtime.loadScripts(), "top-down physics fixture should load");
    runtime.setKeyDown("RIGHT", true);
    for (int tick = 0; tick < 60; ++tick) runtime.tick();
    const auto& player = runtime.sprites().at("player");
    expect(near(player.x, 152.0F, 0.15F),
           "a top-down physics body should move 120 world pixels in one second at 60 Hz");
    expect(near(player.y, 32.0F),
           "zero gravity scale should prevent vertical falling");
    expect(near(player.velocityY, 0.0F),
           "top-down horizontal steering should not create vertical velocity");
    runtime.setKeyDown("RIGHT", false);
    runtime.tick();
    expect(near(runtime.sprites().at("player").velocityX, 0.0F),
           "releasing the directional key should stop input-controlled top-down movement");
    expect(!runtime.hasErrors(), "top-down physics movement should not produce diagnostics");
    std::filesystem::remove_all(root);
}

void testPhysicsOwnsMovementAndRejectsTweensAndPaths() {
    const auto root = std::filesystem::temp_directory_path() / "cx-physics-movement-ownership-tests";
    std::filesystem::remove_all(root);
    createRoom(root, false, false);
    createBodyScript(root,"create path \"route\" through tiles (1, 1), (2, 1)\n");
    cx::Runtime runtime(root);
    expect(runtime.loadScripts(), "movement ownership fixture should load");
    runtime.executeInline("set path of \"player\" to path \"route\" with speed \"1\"");
    expect(runtime.hasErrors(), "physics-enabled entities should reject path ownership");
    expect(runtime.sprites().at("player").pathName.empty(), "a body should not retain a path owner");
    runtime.clearDiagnostics();
    runtime.executeInline("tween entity \"player\" to (120, 120) over 1 seconds");
    expect(runtime.hasErrors(), "physics-enabled entities should reject tween ownership");
    expect(!runtime.sprites().contains("missing"), "invalid movement ownership must not create an entity");
    std::filesystem::remove_all(root);
}

void testInvalidPhysicsRangesAreDiagnosed() {
    const auto root = std::filesystem::temp_directory_path() / "cx-physics-invalid-range-tests";
    std::filesystem::remove_all(root);
    createRoom(root, false, false);
    createBodyScript(root,"");
    cx::Runtime runtime(root);
    expect(runtime.loadScripts(), "invalid physics range fixture should load initially");
    runtime.executeInline("set entity \"player\" gravity scale to 11");
    expect(runtime.hasErrors(), "gravity scale above 10 should be rejected");
    std::filesystem::remove_all(root);
}

} // namespace

int main() {
    try {
        testGravityLandingAndJump();
        testSweptPhysicsStopsBeforeWall();
        testTopDownGravityScaleAndInput();
        testPhysicsOwnsMovementAndRejectsTweensAndPaths();
        testInvalidPhysicsRangesAreDiagnosed();
        std::cout << "All deterministic physics body tests passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Physics runtime test failure: " << error.what() << '\n';
        return 1;
    }
}
