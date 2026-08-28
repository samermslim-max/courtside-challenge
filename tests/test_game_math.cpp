#include "game_math.hpp"
#include <cassert>
#include <iostream>

using namespace hoops;

int main() {
    static_assert(pointsFor(ShotType::FreeThrow) == 1);
    static_assert(pointsFor(ShotType::ThreePointer) == 3);
    assert(shotTypeForAttempt(0) == ShotType::FreeThrow);
    assert(shotTypeForAttempt(4) == ShotType::FreeThrow);
    assert(shotTypeForAttempt(5) == ShotType::ThreePointer);
    assert(shotTypeForAttempt(9) == ShotType::ThreePointer);

    auto good = interpretGesture({500,400}, {500,560}, {520,220}, 1920, 1080);
    assert(good.valid && good.power > 0.5f && good.lateral > 0.0f);
    auto shortFlick = interpretGesture({500,400}, {500,425}, {503,390}, 1280, 720);
    assert(shortFlick.valid && shortFlick.power >= 0.42f);
    auto tiny = interpretGesture({500,400}, {500,410}, {500,390}, 1920, 1080);
    assert(!tiny.valid);

    ScoreGate gate{};
    gate.previousY = 3.20f;
    assert(!gate.update({0,3.08f,0}, 3.05f, 0, 0.20f));
    assert(gate.armed);
    assert(gate.update({0,3.04f,0}, 3.05f, 0, 0.20f));
    assert(!gate.update({0,2.80f,0}, 3.05f, 0, 0.20f));

    ScoreGate below{};
    below.previousY = 2.8f;
    assert(!below.update({0,3.2f,0}, 3.05f, 0, 0.20f));
    std::cout << "All basketball game math tests passed.\n";
}
