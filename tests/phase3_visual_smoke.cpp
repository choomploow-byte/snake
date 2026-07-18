#include "rendering2d/Render2D.h"
#include "rendering3d/Render3D.h"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#endif

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const auto root = std::filesystem::path(__FILE__).parent_path().parent_path();
    if (!snake::render2d::open(520, 360, "Snake Phase 3 Sprite Visual Check")) return 1;
    const auto texture = snake::render2d::loadTexture((root / "examples" / "assets" / "snake-sprite-sheet.png").string());
    const auto font = snake::render2d::loadFont("C:/Windows/Fonts/segoeui.ttf", 24);
    if (texture == 0 || font == 0) return 2;

    if (!snake::render3d::open(520, 360, "Snake Phase 3 OBJ Visual Check")) return 3;
    const auto mesh = snake::render3d::loadMesh((root / "examples" / "assets" / "ship.obj").string());
    const auto model = snake::render3d::createModel(mesh);
    if (mesh == 0 || model == 0) return 4;
    snake::render3d::setMaterialColor(model, 45, 210, 140);
    snake::render3d::setScale(model, 2.1, 2.1, 2.1);

    snake::render2d::SpriteOptions sprite;
    sprite.width = 128.0;
    sprite.height = 128.0;
    sprite.originX = 64.0;
    sprite.originY = 64.0;
    sprite.sourceWidth = 64.0;
    sprite.sourceHeight = 64.0;

    for (int frame = 0; frame < 1800; ++frame) {
        sprite.sourceX = ((frame / 18) % 2) * 64.0;
        sprite.rotationDegrees = std::sin(frame * 0.04) * 8.0;
        snake::render2d::clear(20, 31, 42);
        snake::render2d::drawSprite(texture, 260.0, 190.0, sprite);
        snake::render2d::drawText(font, "Decoded PNG + cached TTF", 105.0, 24.0, 245, 248, 250);
        snake::render2d::present();

        snake::render3d::setRotation(model, frame * 0.006, frame * 0.013, 0.0);
        snake::render3d::render();
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    snake::render3d::close();
    snake::render2d::close();
    return 0;
}
