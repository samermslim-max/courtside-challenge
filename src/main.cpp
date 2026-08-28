#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "game_math.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <string>
#include <vector>
#if defined(PLATFORM_WEB)
#include <emscripten/emscripten.h>
#endif

namespace {
constexpr int SCREEN_W = 1280;
constexpr int SCREEN_H = 720;
constexpr float HOOP_Y = 3.05f;
constexpr float BALL_R = 0.12f;
constexpr float RIM_R = 0.25f;
constexpr float FIXED_DT = 1.0f / 120.0f;
constexpr float PI_F = 3.14159265358979323846f;

enum class GameState { Menu, Ready, Dragging, Flying, Result, Finished };

struct Particle { Vector3 p{}, v{}; float life{}, size{}; Color color{}; };
struct BallState {
    Vector3 p{}, v{}, spin{};
    bool active{}, scored{}, willScore{}, touchedRim{}, touchedBoard{};
    float age{};
    hoops::ScoreGate gate{};
};

struct Game {
    GameState state{GameState::Menu};
    int attempt{}, score{}, makes{}, best{};
    float stateTime{}, accumulator{}, netKick{}, cameraKick{};
    bool resultMade{};
    BallState ball{};
    Vector2 dragStart{}, dragBottom{}, release{};
    std::vector<Particle> particles;
    Sound swish{}, rim{}, bounce{}, cheer{}, clap{}, miss{}, woo{};
    float volume{0.75f};
};

float shooterZ(const Game& g) { return g.attempt < 5 ? 4.57f : 6.75f; }
const char* shotName(const Game& g) { return g.attempt < 5 ? "FREE THROW  |  1 POINT" : "THREE-POINTER  |  3 POINTS"; }

Color alpha(Color c, unsigned char a) { c.a = a; return c; }
float easeOut(float t) { t = Clamp(t, 0.0f, 1.0f); return 1.0f - (1.0f-t)*(1.0f-t); }
Vector2 pointerOffset() {
    float t=static_cast<float>(GetTime());
    return {std::sin(t*1.75f)*92.0f,std::sin(t*2.35f)*76.0f};
}
bool pointerOnTarget() {
    Vector2 p=pointerOffset();
    return std::fabs(p.x)<=26.0f && std::fabs(p.y)<=24.0f;
}

Sound makeTone(float hz, float seconds, float decay, float noise = 0.0f) {
    const unsigned rate = 44100;
    const unsigned frames = static_cast<unsigned>(seconds * rate);
    float* samples = static_cast<float*>(MemAlloc(frames * sizeof(float)));
    unsigned seed = 0x1234567u;
    for (unsigned i=0; i<frames; ++i) {
        float t = static_cast<float>(i)/rate;
        float env = std::pow(std::max(0.0f, 1.0f-t/seconds), decay);
        seed = seed*1664525u + 1013904223u;
        float n = (static_cast<float>((seed>>8)&65535)/32767.5f-1.0f)*noise;
        samples[i] = (std::sin(2*PI_F*hz*t) + 0.35f*std::sin(2*PI_F*hz*2.01f*t) + n)*0.32f*env;
    }
    Wave wave{frames, rate, 32, 1, samples};
    Sound sound = LoadSoundFromWave(wave);
    UnloadWave(wave);
    return sound;
}

Sound makeClap() {
    const unsigned rate=44100, frames=static_cast<unsigned>(0.42f*rate);
    float* samples=static_cast<float*>(MemAlloc(frames*sizeof(float)));
    unsigned seed=0x91A2B3C4u;
    for(unsigned i=0;i<frames;++i) {
        float t=static_cast<float>(i)/rate, value=0.0f;
        for(float hit : {0.0f,0.115f,0.235f}) {
            float local=t-hit;
            if(local>=0.0f && local<0.075f) {
                seed=seed*1664525u+1013904223u;
                float noise=static_cast<float>((seed>>8)&65535)/32767.5f-1.0f;
                float envelope=std::exp(-local*58.0f);
                value+=(noise*0.82f+std::sin(2*PI_F*920.0f*local)*0.18f)*envelope;
            }
        }
        samples[i]=Clamp(value*0.48f,-1.0f,1.0f);
    }
    Wave wave{frames,rate,32,1,samples};
    Sound sound=LoadSoundFromWave(wave);
    UnloadWave(wave);
    return sound;
}

Sound makeWoo() {
    const unsigned rate=44100, frames=static_cast<unsigned>(0.95f*rate);
    float* samples=static_cast<float*>(MemAlloc(frames*sizeof(float)));
    float phase=0.0f;
    for(unsigned i=0;i<frames;++i) {
        float t=static_cast<float>(i)/rate;
        float pitch=310.0f-105.0f*(t/0.95f)+8.0f*std::sin(t*10.0f);
        phase+=2.0f*PI_F*pitch/rate;
        float attack=Clamp(t/0.08f,0.0f,1.0f);
        float release=Clamp((0.95f-t)/0.22f,0.0f,1.0f);
        float vowel=std::sin(phase)+0.38f*std::sin(phase*2.0f)+0.16f*std::sin(phase*3.0f);
        samples[i]=vowel*0.22f*attack*release;
    }
    Wave wave{frames,rate,32,1,samples};
    Sound sound=LoadSoundFromWave(wave);
    UnloadWave(wave);
    return sound;
}

void loadBest(Game& g) { std::ifstream in("basketball_save.txt"); if (in) in >> g.best; }
void saveBest(const Game& g) { std::ofstream("basketball_save.txt") << g.best << '\n'; }

void resetBall(Game& g) {
    g.ball = {};
    g.ball.p = {0.0f, 1.52f, shooterZ(g)-0.52f};
    g.ball.gate.previousY = g.ball.p.y;
    g.state = GameState::Ready;
    g.stateTime = 0;
    g.resultMade = false;
}

void newGame(Game& g) {
    g.attempt = g.score = g.makes = 0;
    g.particles.clear();
    resetBall(g);
}

void spawnBurst(Game& g, Vector3 center, Color color, int count) {
    for (int i=0; i<count; ++i) {
        float a = (2*PI_F*i)/count + GetRandomValue(-30,30)*0.01f;
        float s = GetRandomValue(70,180)/100.0f;
        g.particles.push_back({center, {std::cos(a)*s, GetRandomValue(80,220)/100.0f, std::sin(a)*s},
                               GetRandomValue(45,90)/100.0f, GetRandomValue(2,6)/100.0f, color});
    }
}

void beginShot(Game& g, hoops::GestureResult gesture) {
    const bool three = g.attempt >= 5;
    // Beginner mode calculates a guaranteed descending arc through the exact
    // hoop center. The gesture starts the shot but cannot make it miss.
    const float flightTime = three ? 0.95f : 0.75f;
    const float distance = g.ball.p.z;
    const float zSpeed = distance / flightTime;
    const float ySpeed = ((HOOP_Y-g.ball.p.y) + 0.5f*9.81f*flightTime*flightTime) / flightTime;
    g.ball.active = true;
    g.ball.willScore = GetRandomValue(1,100) <= 50;
    const float missSide = GetRandomValue(0,1)==0 ? -1.0f : 1.0f;
    g.ball.v = {g.ball.willScore ? 0.0f : missSide*0.62f, ySpeed, -zSpeed};
    g.ball.spin = {-8.0f-gesture.power*6.0f, 0, -gesture.lateral*3.0f};
    g.ball.age = 0;
    g.ball.gate = {};
    g.ball.gate.previousY = g.ball.p.y;
    g.state = GameState::Flying;
    g.stateTime = 0;
}

void collideBall(Game& g) {
    BallState& b = g.ball;
    // Hardwood floor
    if (b.p.y < BALL_R) {
        b.p.y = BALL_R;
        if (b.v.y < -0.6f) { b.v.y *= -0.67f; b.v.x *= 0.87f; b.v.z *= 0.87f; PlaySound(g.bounce); }
        else b.v.y = 0;
    }
    // Backboard front face (shooter is on +Z side)
    if (b.p.z-BALL_R < -0.335f && b.p.z+BALL_R > -0.405f && std::fabs(b.p.x) < 0.95f && b.p.y > 2.45f && b.p.y < 3.65f && b.v.z < 0) {
        b.p.z = -0.335f + BALL_R;
        b.v.z = std::fabs(b.v.z)*0.72f;
        b.v.x *= 0.82f; b.v.y *= 0.88f;
        if (!b.touchedBoard) PlaySound(g.rim);
        b.touchedBoard = true; g.cameraKick = 0.12f;
    }
    // Rim represented by collision spheres around a regulation ring.
    constexpr int nodes = 20;
    for (int i=0; i<nodes; ++i) {
        float a = 2*PI_F*i/nodes;
        Vector3 rp{std::cos(a)*RIM_R, HOOP_Y, std::sin(a)*RIM_R};
        Vector3 d = Vector3Subtract(b.p, rp);
        float dist = Vector3Length(d), minD = BALL_R + 0.018f;
        if (dist < minD && dist > 0.0001f) {
            Vector3 n = Vector3Scale(d, 1.0f/dist);
            b.p = Vector3Add(rp, Vector3Scale(n, minD));
            float vn = Vector3DotProduct(b.v, n);
            if (vn < 0) b.v = Vector3Subtract(b.v, Vector3Scale(n, 1.62f*vn));
            b.v = Vector3Scale(b.v, 0.88f);
            if (!b.touchedRim) PlaySound(g.rim);
            b.touchedRim = true; g.netKick = 0.35f; g.cameraKick = 0.16f;
        }
    }
}

void finishAttempt(Game& g) {
    g.ball.active = false;
    g.resultMade = g.ball.scored;
    g.state = GameState::Result;
    g.stateTime = 0;
    if (!g.resultMade) { PlaySound(g.miss); PlaySound(g.woo); }
}

void stepPhysics(Game& g) {
    auto& b = g.ball;
    b.age += FIXED_DT;
    b.v.y -= 9.81f*FIXED_DT;
    b.p = Vector3Add(b.p, Vector3Scale(b.v, FIXED_DT));
    collideBall(g);

    // Guaranteed-basket assist: make scoring independent of collision and
    // floating-point differences across Windows graphics configurations.
    const float guaranteedTime = g.attempt < 5 ? 0.75f : 0.95f;
    if (b.willScore && !b.scored && b.age >= guaranteedTime) {
        b.p = {0.0f,HOOP_Y-0.04f,0.0f};
        b.v = {0.0f,-2.2f,0.0f};
        b.scored = true;
        int pts = hoops::pointsFor(g.attempt < 5 ? hoops::ShotType::FreeThrow : hoops::ShotType::ThreePointer);
        g.score += pts; g.makes++;
        g.netKick = 1.0f; PlaySound(g.swish); PlaySound(g.cheer); PlaySound(g.clap);
        spawnBurst(g,{0,3.2f,0},GOLD,26);
    }
    hoops::Vec3 hp{b.p.x,b.p.y,b.p.z};
    if (b.willScore && b.gate.update(hp, HOOP_Y, 0.0f, 0.15f) && !b.scored) {
        b.scored = true;
        int pts = hoops::pointsFor(g.attempt < 5 ? hoops::ShotType::FreeThrow : hoops::ShotType::ThreePointer);
        g.score += pts; g.makes++;
        g.netKick = 1.0f; PlaySound(g.swish); PlaySound(g.cheer); PlaySound(g.clap);
        spawnBurst(g, {0,3.2f,0}, GOLD, 26);
    }
    if (b.age > 5.5f || (b.age > 1.0f && b.p.y <= BALL_R+0.005f && Vector3Length(b.v) < 0.55f) || std::fabs(b.p.x)>9 || b.p.z>10 || b.p.z<-8)
        finishAttempt(g);
}

void updateParticles(Game& g, float dt) {
    for (auto& p : g.particles) { p.life -= dt; p.v.y -= 3.2f*dt; p.p = Vector3Add(p.p, Vector3Scale(p.v,dt)); }
    std::erase_if(g.particles, [](const Particle& p){ return p.life <= 0; });
}

void updateGame(Game& g, float dt) {
    g.stateTime += dt; g.netKick = std::max(0.0f,g.netKick-dt*1.7f); g.cameraKick = std::max(0.0f,g.cameraKick-dt*2.5f);
    updateParticles(g,dt);
    if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();
    if (IsKeyPressed(KEY_MINUS)) { g.volume = std::max(0.0f,g.volume-0.1f); SetMasterVolume(g.volume); }
    if (IsKeyPressed(KEY_EQUAL)) { g.volume = std::min(1.0f,g.volume+0.1f); SetMasterVolume(g.volume); }

    if (g.state == GameState::Menu) {
        // Ignore the trailing click from double-clicking the executable.
        if (g.stateTime > 0.45f && (IsKeyPressed(KEY_ENTER) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT))) newGame(g);
        return;
    }
    if (g.state == GameState::Finished) {
        if (IsKeyPressed(KEY_ENTER) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) newGame(g);
        if (IsKeyPressed(KEY_ESCAPE)) g.state = GameState::Menu;
        return;
    }
    if (g.state == GameState::Ready && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        beginShot(g,{g.attempt < 5 ? 0.61f : 0.66f,0.0f,true});
    }
    if (g.state == GameState::Ready && IsKeyPressed(KEY_SPACE)) {
        beginShot(g,{g.attempt < 5 ? 0.61f : 0.66f,0.0f,true});
    }
    if (g.state == GameState::Dragging) {
        Vector2 m = GetMousePosition();
        if (m.y > g.dragBottom.y) g.dragBottom = m;
        const float pullPixels = g.dragBottom.y-g.dragStart.y;
        const float risePixels = g.dragBottom.y-m.y;
        // Launch as soon as a clear upward flick is detected. This avoids lost
        // release events and feels natural with both touchpads and mice.
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) || (pullPixels >= 14.0f && risePixels >= 30.0f)) {
            g.release = m;
            auto shot = hoops::interpretGesture({g.dragStart.x,g.dragStart.y},{g.dragBottom.x,g.dragBottom.y},{m.x,m.y},
                                                 static_cast<float>(GetScreenWidth()),static_cast<float>(GetScreenHeight()));
            if (shot.valid) beginShot(g,shot); else { g.state=GameState::Ready; g.stateTime=0; }
        }
    }
    if (g.state == GameState::Flying) {
        g.accumulator += std::min(dt,0.05f);
        while (g.accumulator >= FIXED_DT && g.state == GameState::Flying) { stepPhysics(g); g.accumulator -= FIXED_DT; }
    }
    if (g.state == GameState::Result && g.stateTime > 1.65f) {
        g.attempt++;
        if (g.attempt >= 10) {
            g.state = GameState::Finished; g.stateTime = 0;
            if (g.score > g.best) { g.best = g.score; saveBest(g); }
        } else resetBall(g);
    }
}

void drawCourtLines() {
    // Court boundary and key, raised slightly to avoid z-fighting.
    Color line{236,225,196,255};
    float y=0.013f, w=0.045f;
    DrawCubeV({-7.48f,y,5.0f},{w,0.012f,20.0f},line); DrawCubeV({7.48f,y,5.0f},{w,0.012f,20.0f},line);
    DrawCubeV({0,y,-4.98f},{15.0f,0.012f,w},line); DrawCubeV({0,y,14.98f},{15.0f,0.012f,w},line);
    DrawCubeV({-2.44f,y,2.88f},{w,0.012f,5.76f},line); DrawCubeV({2.44f,y,2.88f},{w,0.012f,5.76f},line);
    DrawCubeV({0,y,5.76f},{4.88f,0.012f,w},line);
    // Free throw semicircle and three point arc.
    for (int i=0;i<64;++i) {
        float a0=PI_F*i/64.0f, a1=PI_F*(i+1)/64.0f;
        DrawLine3D({std::cos(a0)*1.8f,y,5.76f-std::sin(a0)*1.8f},{std::cos(a1)*1.8f,y,5.76f-std::sin(a1)*1.8f},line);
    }
    for (int i=0;i<96;++i) {
        float a0=(-1.22f)+(2.44f*i/96.0f), a1=(-1.22f)+(2.44f*(i+1)/96.0f);
        DrawLine3D({std::sin(a0)*6.75f,y,std::cos(a0)*6.75f},{std::sin(a1)*6.75f,y,std::cos(a1)*6.75f},line);
    }
}

void drawArena() {
    // Warm wood base plus individual boards/specular streaks.
    DrawCubeV({0,-0.09f,5},{15.2f,0.18f,20.2f},{151,92,45,255});
    for (int x=-18;x<=18;++x) {
        float fx=x*0.405f; Color c = (x&1)?Color{196,132,69,255}:Color{181,113,55,255};
        DrawCubeV({fx,0.001f,5},{0.39f,0.015f,20.0f},c);
        for(int z=-4;z<15;z+=2) DrawCubeV({fx+(x%3)*0.03f,0.011f,z+0.4f},{0.018f,0.008f,1.15f},alpha(BROWN,75));
    }
    drawCourtLines();
    // Walls, tunnel, dark ceiling and tiered seating.
    DrawCubeV({0,5.0f,-5.25f},{18,10,0.4f},{34,39,47,255});
    DrawCubeV({-8.0f,3.0f,5},{0.5f,6,21},{24,29,37,255}); DrawCubeV({8.0f,3.0f,5},{0.5f,6,21},{24,29,37,255});
    DrawCubeV({0,8.0f,5},{17,0.35f,21},{16,19,25,255});
    for(int side=-1;side<=1;side+=2) for(int row=0;row<4;++row) {
        float x=side*(7.15f-row*0.32f); float h=0.35f+row*0.42f;
        Color tier{static_cast<unsigned char>(45+row*7), static_cast<unsigned char>(51+row*5), static_cast<unsigned char>(61+row*5), 255};
        DrawCubeV({x,h/2,5.5f},{0.55f,h,17.5f},tier);
        for(int z=-2;z<14;z+=1) DrawCubeV({x-side*0.32f,h+0.22f,(float)z},{0.25f,0.35f,0.48f},{118,35,32,255});
    }
    // Ceiling light panels.
    for(int x=-6;x<=6;x+=3) for(int z=-2;z<=12;z+=4) DrawCubeV({(float)x,7.78f,(float)z},{1.5f,0.03f,0.32f},{255,244,209,255});
}

void drawHoop(float netKick) {
    // Stanchion, board, padding, rim and net.
    DrawCubeV({0,1.45f,-1.15f},{0.32f,2.9f,0.32f},{52,58,66,255});
    DrawCubeV({0,0.22f,-1.15f},{1.55f,0.42f,1.45f},{37,44,54,255});
    DrawCylinderEx({0,2.1f,-1.12f},{0,3.04f,-0.35f},0.11f,0.08f,12,{65,72,82,255});
    DrawCubeV({0,3.25f,-0.37f},{1.8f,1.05f,0.07f},{219,231,235,190});
    DrawCubeWiresV({0,3.25f,-0.37f},{1.8f,1.05f,0.07f},{235,245,247,255});
    DrawCubeWiresV({0,3.12f,-0.325f},{0.60f,0.45f,0.025f},WHITE);
    for (int i=0; i<32; ++i) {
        float a=2*PI_F*i/32.0f, b=2*PI_F*(i+1)/32.0f;
        DrawCylinderEx({std::cos(a)*RIM_R,HOOP_Y,std::sin(a)*RIM_R},
                       {std::cos(b)*RIM_R,HOOP_Y,std::sin(b)*RIM_R},
                       0.018f,0.018f,6,{225,67,22,255});
    }
    for(int i=0;i<12;++i) {
        float a=2*PI_F*i/12; float sway=std::sin(GetTime()*13+i)*netKick*0.045f;
        Vector3 top{std::cos(a)*(RIM_R-0.01f),HOOP_Y-0.015f,std::sin(a)*(RIM_R-0.01f)};
        Vector3 mid{std::cos(a+0.18f)*0.185f+sway,2.72f,std::sin(a+0.18f)*0.185f};
        Vector3 bot{std::cos(a)*0.125f+sway,2.48f,std::sin(a)*0.125f};
        DrawLine3D(top,mid,alpha(RAYWHITE,210)); DrawLine3D(mid,bot,alpha(RAYWHITE,180));
        float b=2*PI_F*(i+1)/12;
        DrawLine3D(mid,{std::cos(b+0.18f)*0.185f+sway,2.72f,std::sin(b+0.18f)*0.185f},alpha(RAYWHITE,150));
    }
}

void drawBall(Vector3 p, Vector3 spin, float age) {
    rlPushMatrix();
    rlTranslatef(p.x,p.y,p.z); rlRotatef((spin.x*age)*RAD2DEG,1,0,0); rlRotatef((spin.z*age)*RAD2DEG,0,0,1);
    DrawSphereEx({0,0,0},BALL_R,24,32,{208,91,25,255});
    DrawCircle3D({0,0,0},BALL_R+0.001f,{1,0,0},90, {42,25,19,255});
    DrawCircle3D({0,0,0},BALL_R+0.001f,{0,0,1},90, {42,25,19,255});
    DrawCircle3D({0,0,0},BALL_R+0.001f,{1,0,1},90, {42,25,19,255});
    rlPopMatrix();
}

void drawArms(float z, bool pulling, float pullAmount) {
    float py=1.16f-pullAmount*0.15f, pz=z+0.07f+pullAmount*0.12f;
    Color skin{183,119,78,255}, sleeve{23,49,91,255};
    DrawCylinderEx({-0.34f,0.92f,z+0.48f},{-0.16f,py,pz},0.105f,0.085f,12,sleeve);
    DrawCylinderEx({0.34f,0.92f,z+0.48f},{0.16f,py,pz},0.105f,0.085f,12,sleeve);
    DrawCylinderEx({-0.16f,py,pz},{-0.10f,1.43f-pullAmount*0.1f,z-0.02f},0.075f,0.06f,12,skin);
    DrawCylinderEx({0.16f,py,pz},{0.10f,1.43f-pullAmount*0.1f,z-0.02f},0.075f,0.06f,12,skin);
}

void drawPlayer(float z, Vector3 ballPos) {
    Color skin{184,120,80,255}, skinDark{139,82,54,255};
    Color jersey{24,61,126,255}, jerseyLight{38,84,162,255}, trim{242,176,45,255};
    Color shorts{17,35,72,255}, shoe{235,238,243,255}, sole{42,45,52,255};
    // Soft floor shadow grounds the character in the arena.
    DrawCylinder({0,0.012f,z+0.12f},0.47f,0.47f,0.008f,32,alpha(BLACK,85));
    // Calves, knees, socks and layered shoes.
    DrawCapsule({-0.17f,0.28f,z+0.14f},{-0.17f,0.83f,z+0.12f},0.105f,18,12,skin);
    DrawCapsule({0.17f,0.28f,z+0.14f},{0.17f,0.83f,z+0.12f},0.105f,18,12,skin);
    DrawSphereEx({-0.17f,0.78f,z+0.11f},0.115f,14,18,skinDark);
    DrawSphereEx({0.17f,0.78f,z+0.11f},0.115f,14,18,skinDark);
    DrawCylinderEx({-0.17f,0.18f,z+0.14f},{-0.17f,0.36f,z+0.14f},0.108f,0.103f,16,WHITE);
    DrawCylinderEx({0.17f,0.18f,z+0.14f},{0.17f,0.36f,z+0.14f},0.108f,0.103f,16,WHITE);
    DrawCubeV({-0.17f,0.105f,z-0.03f},{0.27f,0.14f,0.52f},shoe);
    DrawCubeV({0.17f,0.105f,z-0.03f},{0.27f,0.14f,0.52f},shoe);
    DrawCubeV({-0.17f,0.045f,z-0.03f},{0.29f,0.045f,0.54f},sole);
    DrawCubeV({0.17f,0.045f,z-0.03f},{0.29f,0.045f,0.54f},sole);
    // Shorts with separate legs, waistband and gold side trim.
    DrawCubeV({-0.16f,0.90f,z+0.14f},{0.28f,0.43f,0.36f},shorts);
    DrawCubeV({0.16f,0.90f,z+0.14f},{0.28f,0.43f,0.36f},shorts);
    DrawCubeV({0,1.105f,z+0.14f},{0.61f,0.075f,0.37f},trim);
    DrawCubeV({-0.31f,0.91f,z+0.14f},{0.035f,0.40f,0.37f},trim);
    DrawCubeV({0.31f,0.91f,z+0.14f},{0.035f,0.40f,0.37f},trim);
    // Layered tapered torso, shoulder panels and collar.
    DrawCubeV({0,1.39f,z+0.15f},{0.62f,0.64f,0.36f},jersey);
    DrawCubeV({0,1.55f,z+0.337f},{0.58f,0.20f,0.018f},jerseyLight);
    DrawCubeV({-0.29f,1.58f,z+0.15f},{0.11f,0.20f,0.38f},trim);
    DrawCubeV({0.29f,1.58f,z+0.15f},{0.11f,0.20f,0.38f},trim);
    DrawCubeV({0,1.69f,z+0.15f},{0.25f,0.055f,0.37f},trim);
    // A clear segmented number 11 on the jersey back (camera-facing side).
    DrawCubeV({-0.095f,1.40f,z+0.338f},{0.045f,0.30f,0.018f},WHITE);
    DrawCubeV({0.095f,1.40f,z+0.338f},{0.045f,0.30f,0.018f},WHITE);
    // Neck, ears, smooth head and layered hair cap.
    DrawCylinderEx({0,1.67f,z+0.15f},{0,1.79f,z+0.15f},0.095f,0.09f,18,skinDark);
    DrawSphereEx({0,1.94f,z+0.14f},0.19f,24,28,skin);
    DrawSphereEx({-0.19f,1.95f,z+0.14f},0.038f,10,12,skinDark);
    DrawSphereEx({0.19f,1.95f,z+0.14f},0.038f,10,12,skinDark);
    DrawSphereEx({0,2.065f,z+0.17f},0.16f,20,24,{38,24,19,255});
    // Bent arms reach around and visibly hold the basketball.
    Vector3 leftShoulder{-0.34f,1.55f,z+0.10f}, rightShoulder{0.34f,1.55f,z+0.10f};
    Vector3 leftElbow{-0.42f,1.34f,z-0.18f}, rightElbow{0.42f,1.34f,z-0.18f};
    Vector3 leftHand{ballPos.x-0.13f,ballPos.y,ballPos.z+0.02f};
    Vector3 rightHand{ballPos.x+0.13f,ballPos.y,ballPos.z+0.02f};
    DrawCapsule(leftShoulder,leftElbow,0.078f,18,12,skin); DrawCapsule(leftElbow,leftHand,0.067f,18,12,skin);
    DrawCapsule(rightShoulder,rightElbow,0.078f,18,12,skin); DrawCapsule(rightElbow,rightHand,0.067f,18,12,skin);
    DrawSphereEx(leftElbow,0.082f,12,16,skinDark); DrawSphereEx(rightElbow,0.082f,12,16,skinDark);
    DrawSphereEx(leftHand,0.078f,14,18,skin); DrawSphereEx(rightHand,0.078f,14,18,skin);
}

void drawWorld(Game& g) {
    float sz=shooterZ(g);
    float shake=g.cameraKick*std::sin(GetTime()*75.0);
    // Keep the hoop in the upper third while leaving enough of the floor,
    // held ball and shooting arms visible to make the first-person view clear.
    Camera3D cam{{shake*0.05f,2.18f+shake*0.02f,sz+3.0f},{0,1.68f,0},{0,1,0},58,CAMERA_PERSPECTIVE};
    BeginMode3D(cam);
    drawArena(); drawHoop(g.netKick);
    for(auto& p:g.particles) DrawSphere(p.p,p.size,alpha(p.color,(unsigned char)(Clamp(p.life,0,1)*255)));
    if (g.state==GameState::Ready || g.state==GameState::Dragging) {
        float pull=0;
        if(g.state==GameState::Dragging) pull=Clamp((g.dragBottom.y-g.dragStart.y)/250.0f,0,1);
        Vector3 held{0,1.52f-pull*0.08f,sz-0.52f};
        drawPlayer(sz+0.12f,held); drawBall(held,{0,0,0},0);
        g.ball.p=held;
    } else if(g.state==GameState::Flying || g.state==GameState::Result) {
        drawPlayer(sz+0.12f,{0,1.64f,sz-0.46f});
        drawBall(g.ball.p,g.ball.spin,g.ball.age);
    }
    EndMode3D();

    // Timing pointer: it sweeps vertically through the rim. A green pointer
    // means the left mouse button will launch a guaranteed basket.
    if (g.state==GameState::Ready || g.state==GameState::Dragging) {
        Vector2 rim = GetWorldToScreen({0.0f,HOOP_Y,0.0f},cam);
        Vector2 motion=pointerOffset();
        Vector2 pointer{rim.x+motion.x,rim.y+motion.y};
        bool ready=pointerOnTarget(); Color c=ready?LIME:GOLD;
        float radius=ready?28.0f:22.0f;
        DrawLineEx({rim.x,rim.y-88},{rim.x,rim.y+88},3,alpha(WHITE,95));
        DrawCircleV(rim,30,alpha(LIME,35));
        DrawRing(rim,28,31,0,360,40,alpha(LIME,150));
        DrawCircleV(pointer,radius,alpha(c,55));
        DrawRing(pointer,radius-4,radius,0,360,40,c);
        DrawLineEx({pointer.x-radius-9,pointer.y},{pointer.x+radius+9,pointer.y},3,WHITE);
        DrawLineEx({pointer.x,pointer.y-radius-9},{pointer.x,pointer.y+radius+9},3,WHITE);
        const char* label=ready?"CLICK NOW":"WAIT FOR GREEN";
        DrawText(label,static_cast<int>(pointer.x-MeasureText(label,18)/2),static_cast<int>(pointer.y-radius-30),18,c);
    }
}

void centerText(const char* text,int y,int size,Color color) { DrawText(text,(GetScreenWidth()-MeasureText(text,size))/2,y,size,color); }
void panel(int x,int y,int w,int h,Color c) { DrawRectangleRounded({(float)x,(float)y,(float)w,(float)h},0.18f,8,c); }

void drawHUD(Game& g) {
    int w=GetScreenWidth(), h=GetScreenHeight();
    DrawRectangleGradientV(0,0,w,125,alpha(BLACK,185),BLANK);
    DrawText("COURTSIDE",38,25,28,WHITE); DrawText("CHALLENGE",39,56,15,{247,174,58,255});
    std::string score="SCORE  "+std::to_string(g.score); centerText(score.c_str(),24,38,WHITE);
    std::string shot="SHOT "+std::to_string(std::min(g.attempt+1,10))+" / 10";
    DrawText(shot.c_str(),w-205,27,23,WHITE);
    std::string made=std::to_string(g.makes)+" MADE"; DrawText(made.c_str(),w-205,58,17,LIGHTGRAY);
    panel(w/2-170,91,340,38,alpha(BLACK,185)); centerText(shotName(g),101,17,{255,207,91,255});

    if (g.state==GameState::Ready) {
        panel(w/2-255,h-145,510,90,alpha(BLACK,185));
        centerText("LEFT CLICK TO SCORE",h-125,23,WHITE);
        centerText("50% MAKE CHANCE  |  SPACE also shoots",h-91,16,LIGHTGRAY);
    } else if(g.state==GameState::Dragging) {
        DrawLineEx(g.dragStart,g.dragBottom,5,alpha(ORANGE,180));
        Vector2 m=GetMousePosition(); DrawLineEx(g.dragBottom,m,7,GOLD); DrawCircleV(m,12,alpha(WHITE,190));
        centerText("FLICK UP AND RELEASE",h-80,22,WHITE);
    } else if(g.state==GameState::Result) {
        float t=easeOut(g.stateTime/0.25f); int size=(int)(54+22*(1-t));
        centerText(g.resultMade?"BUCKET!":"MISSED",h/2-40,size,g.resultMade?GOLD:Color{235,235,235,255});
        if(g.resultMade) centerText(g.attempt<5?"+1 POINT":"+3 POINTS",h/2+28,23,WHITE);
    }
    DrawText("F11  FULLSCREEN",28,h-31,14,alpha(WHITE,150));
    DrawText("- / +  VOLUME",w-155,h-31,14,alpha(WHITE,150));
}

void drawMenu(const Game& g) {
    int w=GetScreenWidth(),h=GetScreenHeight();
    DrawRectangleGradientV(0,0,w,h,alpha(Color{5,10,20,255},80),alpha(Color{5,10,20,255},230));
    centerText("COURTSIDE",h/2-190,72,WHITE); centerText("CHALLENGE",h/2-112,38,{244,155,43,255});
    centerText("10 SHOTS  |  5 FREE THROWS  |  5 THREE-POINTERS",h/2-42,18,LIGHTGRAY);
    panel(w/2-170,h/2+24,340,64,{220,79,30,235}); centerText("CLICK TO PLAY",h/2+43,26,WHITE);
    std::string best="BEST SCORE  "+std::to_string(g.best)+" / 20"; centerText(best.c_str(),h/2+116,20,{255,211,105,255});
    centerText("Mouse: drag down, then flick upward to shoot",h-75,16,alpha(WHITE,180));
}

void drawFinished(const Game& g) {
    int w=GetScreenWidth(),h=GetScreenHeight(); DrawRectangle(0,0,w,h,alpha(Color{4,8,16,255},215));
    centerText("FINAL SCORE",h/2-185,26,LIGHTGRAY);
    std::string value=std::to_string(g.score)+" / 20"; centerText(value.c_str(),h/2-145,82,g.score>=15?GOLD:WHITE);
    std::string stats=std::to_string(g.makes)+" / 10 MADE   |   "+std::to_string(g.makes*10)+"% ACCURACY";
    centerText(stats.c_str(),h/2-42,20,LIGHTGRAY);
    const char* grade=g.score>=18?"ELITE SHOOTER":g.score>=13?"SHARP SHOOTER":g.score>=7?"SOLID FORM":"KEEP PRACTICING";
    centerText(grade,h/2+12,30,{255,184,67,255});
    panel(w/2-155,h/2+82,310,58,{220,79,30,245}); centerText("PLAY AGAIN",h/2+99,24,WHITE);
    centerText("Press Esc for menu",h/2+164,16,alpha(WHITE,170));
}

Game* activeGame=nullptr;
void gameFrame() {
    Game& game=*activeGame;
    float dt=GetFrameTime(); updateGame(game,dt);
    BeginDrawing(); ClearBackground({10,15,22,255}); drawWorld(game);
    if(game.state==GameState::Menu) drawMenu(game);
    else if(game.state==GameState::Finished) drawFinished(game);
    else drawHUD(game);
    EndDrawing();
}
}

int main() {
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(SCREEN_W,SCREEN_H,"Courtside Challenge");
    SetWindowMinSize(960,540);
    RestoreWindow();
    const int monitor = GetCurrentMonitor();
    SetWindowPosition((GetMonitorWidth(monitor)-SCREEN_W)/2,
                      (GetMonitorHeight(monitor)-SCREEN_H)/2);
    SetWindowFocused();
    SetTargetFPS(120);
    InitAudioDevice();
    static Game game; loadBest(game);
    game.swish=makeTone(1150,0.24f,2.8f,0.10f); game.rim=makeTone(430,0.18f,3.2f,0.12f);
    game.bounce=makeTone(115,0.16f,2.3f,0.05f); game.cheer=makeTone(620,0.35f,1.5f,0.18f);
    game.clap=makeClap(); game.miss=makeTone(145,0.25f,2.0f,0.04f); game.woo=makeWoo();
    SetMasterVolume(game.volume);
    activeGame=&game;
#if defined(PLATFORM_WEB)
    // Public Safari build opens directly into gameplay with no title-screen click.
    newGame(game);
    emscripten_set_main_loop(gameFrame,0,1);
#else
    while(!WindowShouldClose()) {
        // Some Windows configurations minimize a newly launched oversized or
        // background-started OpenGL window. Keep only the startup period visible;
        // normal user minimization works after this guard expires.
        if (GetTime() < 4.0 && IsWindowMinimized()) {
            RestoreWindow();
            SetWindowFocused();
        }
        float dt=GetFrameTime(); updateGame(game,dt);
        BeginDrawing(); ClearBackground({10,15,22,255}); drawWorld(game);
        if(game.state==GameState::Menu) drawMenu(game);
        else if(game.state==GameState::Finished) drawFinished(game);
        else drawHUD(game);
        EndDrawing();
    }
    UnloadSound(game.swish); UnloadSound(game.rim); UnloadSound(game.bounce); UnloadSound(game.cheer); UnloadSound(game.clap); UnloadSound(game.miss); UnloadSound(game.woo);
    CloseAudioDevice(); CloseWindow();
#endif
    return 0;
}
