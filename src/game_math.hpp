#pragma once
#include <algorithm>
#include <cmath>

namespace hoops {

enum class ShotType { FreeThrow, ThreePointer };

constexpr int pointsFor(ShotType type) {
    return type == ShotType::FreeThrow ? 1 : 3;
}

struct Vec2 { float x{}, y{}; };
struct Vec3 { float x{}, y{}, z{}; };

inline float length(Vec2 v) { return std::sqrt(v.x*v.x + v.y*v.y); }
inline float clamp(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

struct GestureResult {
    float power{};       // 0..1
    float lateral{};     // -1..1
    bool valid{};
};

inline GestureResult interpretGesture(Vec2 dragStart, Vec2 dragBottom, Vec2 release,
                                      float screenWidth, float screenHeight) {
    const float scale = std::max(480.0f, std::min(screenWidth, screenHeight));
    const float pull = (dragBottom.y - dragStart.y) / scale;
    const float rise = (dragBottom.y - release.y) / scale;
    const float side = (release.x - dragBottom.x) / scale;
    const bool valid = pull >= 0.018f && rise >= 0.035f;
    const float gestureEnergy = clamp(pull * 1.8f + rise * 2.0f, 0.0f, 1.0f);
    // Keep ordinary desktop-mouse movements in a useful shooting range while
    // preserving enough variation for short and strong releases.
    const float assistedPower = 0.42f + gestureEnergy * 0.42f;
    return {clamp(assistedPower, 0.42f, 0.84f), clamp(side * 4.2f, -1.0f, 1.0f), valid};
}

struct ScoreGate {
    bool armed{};
    bool scored{};
    float previousY{};

    bool update(Vec3 p, float hoopY, float hoopZ, float innerRadius) {
        if (scored) return false;
        const float radial2 = p.x*p.x + (p.z-hoopZ)*(p.z-hoopZ);
        // Count one downward crossing of the rim plane while the ball center
        // is inside the hoop. Two separated trigger planes reject valid fast shots.
        if (previousY >= hoopY && p.y < hoopY && radial2 < innerRadius*innerRadius) {
            scored = true;
            return true;
        }
        if (p.y > hoopY) armed = true;
        previousY = p.y;
        return false;
    }
};

inline ShotType shotTypeForAttempt(int attempt) {
    return attempt < 5 ? ShotType::FreeThrow : ShotType::ThreePointer;
}

} // namespace hoops
