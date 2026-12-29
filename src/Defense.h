#pragma once
#include <array>
#include <cmath>
#include "Training.h"

namespace defense {
inline constexpr float clearDistance = 1800.f, clearGain = 450.f;
inline constexpr float expirySeconds = 12.f, longestSeconds = 20.f;

// Distance on the field to the nearest point of the defended goal mouth. A high
// ball above the goal line is still dangerous. A clear into either corner counts.
inline float distanceFromGoal(training::Position ball, int sign)
{
    return std::hypot(std::max(0.f, std::abs(ball.x) - training::goalHalfWidth),
                      std::max(0.f, training::blockerY + ball.y * sign));
}

// A soft block can travel far enough to count as a clear while still
// dropping to the shooter. Let the follow-up happen.
inline bool stillDangerous(float x, float y, float vx, float vy, float gap, float chaseGap)
{
    const bool secondTouch = gap < 490.f || (gap < 1850.f && chaseGap < 660.f);
    const bool acrossBox = y < -2950.f && std::abs(x + vx * .6f) < 1450.f && vy < 400.f;
    const bool onTarget = vy < -150.f && std::abs(x + vx * (-training::blockerY - y) / vy) < 1000.f;
    return secondTouch || acrossBox || onTarget;
}

struct ClearAttempt {
    std::optional<float> touchedAt;
    float controlledFor = 0.f;
    float stoppedFor = 0.f;

    // A catch or won 50 can end a possession before it travels 450 units.
    bool controls(float gap, float opponentGap, float relativeSpeed, float y, float vy, float dt) {
        const bool secure = touchedAt && gap < 280.f && opponentGap > 850.f && relativeSpeed < 500.f
            && y > -4700.f && vy > -150.f;
        controlledFor = secure ? controlledFor + std::clamp(dt, 0.f, .05f) : 0.f;
        return controlledFor >= .55f;
    }

    // Stopping an air dribble or stuffing a play ends the rep once the attack is clearly dead
    // and the ball wasn't spilled dangerously across the front of goal.
    bool stopped(float gap, float opponentGap, float x, float vx, float y, float vy, float dt) {
        const bool centerSpill = (std::abs(x) < 1200.f && y < -2800.f && vy < 120.f && gap > 280.f)
            || (vy < -120.f && std::abs(x) < 1500.f);
        const bool safeSide = std::abs(x) > 1500.f && x * vx > -50.f;
        const bool awayFromGoal = (vy > -120.f || safeSide) && (opponentGap > 680.f || gap + 320.f < opponentGap);
        stoppedFor = (touchedAt && !centerSpill && awayFromGoal) ? stoppedFor + std::clamp(dt, 0.f, .05f) : 0.f;
        return stoppedFor >= .40f;
    }

    void touch(float distance) { touchedAt = std::min(touchedAt.value_or(distance), distance); }
    bool cleared(float distance) const {
        return touchedAt && distance >= clearDistance && distance >= *touchedAt + clearGain;
    }
};

constexpr bool expired(float live, bool ballOnGround)
{
    return live >= longestSeconds || (ballOnGround && live >= expirySeconds);
}

// Manual Reset and conceding a goal draw from the same retry on a Focused setup.
struct FocusedRetry {
    bool used = false;

    bool consume(bool eligible, bool& mirrored)
    {
        if (!eligible || used) return false;
        used = true;
        mirrored = !mirrored;
        return true;
    }
};

// Preserve the selected shot until the native round is ready. The caller then
// applies exactly one of retry, queued navigation or automatic result handling.
inline bool resumeAfterGoal(training::Playlist& playlist, training::ReplayFrame frame,
                            bool nativeReplayActive = false)
{
    // The live ball can reach kickoff before the active replay director finishes.
    if (nativeReplayActive || !playlist.readyAfterGoal(frame)) return false;
    playlist.advance(playlist.shot());
    return true;
}

struct AxisMotion { float position, velocity; };

// Cubic Hermite interpolation keeps position and drive velocity continuous
// through each recorded car sample. Duration is the positive sample interval.
inline AxisMotion sampleCarAxis(float start, float end, float v0, float v1, float duration, float u)
{
    const float displacement = end - start;
    const float tangent = duration * v0;
    const float quadratic = 3.f * displacement - duration * (2.f * v0 + v1);
    const float cubic = duration * (v0 + v1) - 2.f * displacement;
    return {
        start + u * (tangent + u * (quadratic + u * cubic)),
        (tangent + u * (2.f * quadratic + 3.f * u * cubic)) / duration
    };
}

struct Setup {
    const char* name;
    float defenderX, defenderY, attackerX, attackerY, ballX, ballY, ballZ;
    float ballVX, ballVY, ballVZ, attackSpeed, recoverySpeed;
    bool shadow = false;
};
inline constexpr std::array tiers{"Beginner", "Intermediate", "Advanced", "Pro"};
inline constexpr std::array ranks{"Bronze - Gold", "Gold - Platinum", "Diamond - Champion", "GC - SSL"};
inline constexpr int shotsPerTier = 5;
inline constexpr Setup setups[][5]{
    {{"Slow breakaway",0,-4250,-220,-1450,-180,-1750,95,90,-460,0,620,0},
     {"Rolling center",240,-4500,740,-2700,1600,-3270,95,-650,-50,0,690,120},
     {"Straight shot",-420,-4540,120,-2180,150,-2620,95,0,-630,0,820,140},
     {"Corner pickup",700,-4600,2350,-3200,2600,-3750,95,-250,-410,0,850,230},
     {"Loose rebound",-870,-4600,440,-3010,650,-3750,290,-380,-120,230,960,290}},
    {{"Shadow the carry",-230,-3660,-350,-1650,-320,-1900,110,100,-780,0,850,520,true},
     {"Near-post cut",970,-4540,2030,-2980,1930,-3280,95,-270,-700,0,990,230},
     {"Midfield counter",-780,-2850,460,-520,370,-850,95,-180,-1080,0,1240,840},
     {"Bouncing approach",70,-4480,-760,-2330,-680,-2820,275,140,-830,-200,1050,220},
     {"Recover across goal",2300,-3910,-650,-2220,-700,-2650,95,250,-1050,0,1180,800}},
    {{"Shadow a central carry",280,-3620,120,-1680,130,-1720,155,0,-1120,0,1120,740,true},
     {"Airborne center",-750,-4420,430,-2320,820,-2890,480,-270,-850,160,1240,430},
     {"Read the backboard",800,-4350,-940,-3230,-700,-4070,850,260,-1150,260,1380,430},
     {"Cut from the wall",1280,-4040,2950,-2340,2760,-2670,95,-580,-950,0,1320,590},
     {"Far-post recovery",-2220,-3980,1300,-2290,1000,-2710,180,-430,-1170,100,1510,980}},
    {{"Air-dribble approach",600,-4310,-2240,-2250,-2210,-2820,400,390,-1050,310,1350,650},
     {"Late challenge",-230,-3290,-470,-1740,-460,-1790,155,30,-1380,0,1380,1000},
     {"High backboard return",940,-4530,-710,-3160,-560,-4250,1050,240,-1340,180,1610,610},
     {"Corner rebound",-1550,-4200,1750,-3010,2850,-3940,780,820,-1170,-80,1660,930},
     {"Fast shadow recovery",870,-3420,220,-1610,200,-1880,95,-90,-1550,0,1710,1150,true}}
};
}
