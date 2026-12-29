// Differential test against the pinned ByteBotpack source tree (see MegabyteParity.cmd).
#include "../src/MegabyteBot.h"
#include <RLGymCPP/ObsBuilders/ByteObs.h>
#include <RLGymCPP/ActionParsers/ByteAction.h>
#include <iostream>

// Only CarState::HasFlipOrJump from Car.cpp is needed to exercise the two client
// classes. Keep its pinned RocketSim definition here to avoid linking a physics world.
bool RocketSim::CarState::HasFlipOrJump() const {
    return isOnGround || (!hasFlipped && !hasDoubleJumped &&
                          airTimeSinceJump < RocketSim::RLConst::DOUBLEJUMP_MAX_DELAY);
}

namespace mega = training::megabyte;
static mega::Vec3 vec(RocketSim::Vec v) { return {v.x,v.y,v.z}; }
static mega::Car car(const RLGC::Player& p) {
    return {{vec(p.pos),vec(p.vel),vec(p.angVel)},vec(p.rotMat.forward),vec(p.rotMat.up),
            p.boost/100.f,p.isOnGround,p.HasFlipOrJump(),p.isDemoed};
}
static mega::Action action(RLGC::Action a) {
    return {a.throttle,a.steer,a.pitch,a.yaw,a.roll,a.jump!=0,a.boost!=0,a.handbrake!=0};
}
int main() {
    RLGC::ByteObs builder(3);
    builder.SetEvaluationSeed(547);
    RLGC::ByteAction parser;
    RLGC::GameState gs;
    builder.Reset(gs);
    gs.players.resize(2);
    if (parser.actions.size() != mega::actions.size()) return 1;
    for (unsigned i = 0; i < 90; ++i)
        if (action(parser.actions[i]) != mega::actions[i]) return 2;

    for (unsigned k = 0; k < 128; ++k) {
        gs.lastTickCount = k;
        gs.ball.pos = {123,456,191}; gs.ball.vel = {-543,762,-34}; gs.ball.angVel = {-2,3,-1};
        mega::Observation obs;
        mega::Extras extras;
        obs.ball = {vec(gs.ball.pos),vec(gs.ball.vel),vec(gs.ball.angVel)};
        for (int j = 0; j < 2; ++j) {
            auto& p = gs.players[j];
            p.carId = j + 1;
            p.team = ((k+j)%2) ? RocketSim::Team::ORANGE : RocketSim::Team::BLUE;
            bool turtle = k%16 == 3;
            p.rotMat = RocketSim::Angle(k*.13f,turtle ? 0.f : .5f,turtle ? 3.14159f : -.2f).ToRotMat();
            p.pos = {203.f*j-123.f,881,31}; p.vel = {-344,631,12}; p.angVel = {.5f,-1.7f,3};
            p.hasJumped = (k+j)%3 == 0; p.isDemoed = (k+j)%5 == 0;
            p.hasFlipped = (k+j)%3 != 0; p.isOnGround = (k+j)%4 == 0;
            p.boost = k%2 ? 0.f : 73.f;
            p.worldContact.hasContact = turtle && !p.isDemoed && !p.isOnGround;
            p.worldContact.contactNormal = {0,0,1};
        }
        auto& own = gs.players[0];
        own.prevAction = parser.actions[k%90];
        obs.team = k%2 ? training::neural_bot::Team::Orange : training::neural_bot::Team::Blue;
        obs.own = car(own); obs.opponent = car(gs.players[1]);
        extras.ownHasJumped = own.hasJumped; extras.opponentHasJumped = gs.players[1].hasJumped;
        for (int i = 0; i < 34; ++i) {
            bool active = (i+k)%5 == 0;
            float timer = active ? 0.f : .1f + float(i)*.107f;
            gs.boostPads[i] = gs.boostPadsInv[33-i] = active;
            gs.boostPadTimers[i] = gs.boostPadTimersInv[33-i] = timer;
            obs.pads[i] = float(active); extras.padTimers[i] = timer;
        }
        auto expected = builder.BuildObs(own,gs);
        if (expected.size() != 233) return 3;
        unsigned slot = 0;
        while (slot < 3 && expected[172 + slot*30] == 0.f) ++slot;
        if (slot == 3) return 4;
        auto features = mega::observe(obs,extras,action(own.prevAction),slot);
        for (unsigned i = 0; i < 233; ++i)
            if (!(std::abs(features[i]-expected[i]) < .00001f)) {
                std::cerr << "Observation mismatch: " << k << ", " << i << "\n"; return 5;
            }
        auto mask = parser.GetActionMask(own,gs);
        for (unsigned i = 0; i < 90; ++i)
            if (mega::allowed(i,obs.own) != bool(mask[i])) return 6;
    }
    std::cout << "128 upstream observation and mask comparisons and all 90 controls passed\n";
}

