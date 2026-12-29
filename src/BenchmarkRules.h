#pragma once

// Watches one Benchmark attempt and says whether it counts, and if not, which requirement failed.
// The Mechanics Lab's detector supplies jumps, flips, resets and touches. The requirements here are
// deliberately loose: enough to tell the mechanic was done, not how cleanly.

#include "BenchmarkCatalog.h"
#include "MechanicsLab.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>

namespace training::benchmark {

using ascend::lab::operator-; // Positions are training::Position, so lookup would miss it.

enum class Fail : std::uint8_t {
    none, noTouch, noGoal, notInAir, noFlip, wrongFlip, flipMissedBall, fewResets, fewAirTouches, noBackboard,
    noSecondTouch, notTurned, noseNotDown, noSpin, noPinch, notFromFloor, notFromWall, noSideWall, noCorner,
    noOwnBoard, noOwnWall, noCeiling, noStall, noseNotUp, noEarlyFlip, noBounce, carryShort, ballGotAway,
    halfCancel, halfRoll, halfTurn, halfBoost, halfSlow, speedJump, speedCancel, speedHold, speedLine, speedSlow,
    bounced, markedByPlayer, fewPops, count,
};
inline constexpr int failKinds = static_cast<int>(Fail::count);

inline constexpr std::array<const char*, failKinds> failTexts{
    "", "You didn't touch the ball", "It didn't go in", "The touch has to be in the air", "You didn't flip",
    "Wrong flip direction", "The flip didn't hit the ball", "Not enough flip resets", "Not enough touches in the air",
    "The ball didn't hit the backboard", "No touch after the backboard", "The car didn't turn far enough, or turned too far",
    "Your nose wasn't tipped down for a backflip", "You didn't spin before the flick", "No pinch on that surface",
    "Take off from the floor", "Take off from the wall", "The ball didn't come off the side wall",
    "The ball didn't come around the corner", "The ball didn't hit your own backboard", "The ball didn't hit your own backboard or corner",
    "You didn't use the ceiling", "You didn't stall between resets", "Your nose wasn't up on the reset",
    "Flip before your first touch", "The ball didn't bounce back into your car", "The ball didn't stay on your car long enough",
    "The ball got away", "Cancel the flip, in time, and hold it", "Roll over during the cancel", "Land facing back the way you came",
    "Be boosting when you land", "Too slow from jump to landing", "Jump again sooner, with air roll held",
    "Cancel the flip sooner and hold it", "Keep air roll and boost held", "Land closer to straight", "Land at top speed",
    "The ball hit the floor", "Not marked as made", "Pop the ball with your flip after each reset"};
inline const char* failText(Fail fail) { return failTexts[static_cast<std::size_t>(fail)]; }

class Tracker {
    using Vec = ascend::lab::Vec;
public:
    Tracker(const Entry& entry, bool allowBounces) : need_(entry.need), category_(entry.category), allowBounces_(allowBounces)
    {
        if (need_.special == Special::halfFlip) lab_ = std::make_unique<ascend::lab::Attempt>(ascend::lab::Drill::halfFlip);
        if (need_.special == Special::speedFlip) lab_ = std::make_unique<ascend::lab::Attempt>(ascend::lab::Drill::speedFlip);
    }

    // One sample, from the moment the attempt starts. Target goal is toward positive y.
    void update(const ascend::lab::Frame& f, float dt)
    {
        if (over_) return;
        elapsed_ += dt;
        if (lab_) {
            moves_.update(f, dt, {});
            if (lab_->update(f, dt)) over_ = true;
            return;
        }
        const std::size_t before = moves_.log.size();
        moves_.update(f, dt, {});
        if (!f.grounded) rotation_ += std::abs(f.rollRate()) * dt;
        for (std::size_t i = before; i < moves_.log.size(); ++i) note(moves_.log[i]);
        if (f.touching) lastTouch_ = elapsed_;
        watchWalls(f);
        if (lastTouch_ >= 0.f && f.ball.z > 320.f) lifted_ = true;
        if (zenAt_ >= 0.f && zenDistance_ < 0.f && elapsed_ - zenAt_ >= 1.5f)
            zenDistance_ = ascend::lab::length(f.ball - f.position);
        over_ = finished(f);
        ballVelocity_ = f.ballVelocity;
        seen_ = true;
    }

    // The attempt is decided without a goal.
    bool over() const { return over_; }
    bool wantsGoal() const { return need_.goal; }
    int resets() const { return static_cast<int>(resets_.size()); }
    int touches() const
    {
        return static_cast<int>(std::ranges::count_if(moves_.log, [](const auto& m) { return m.kind == ascend::lab::Move::Kind::touch; }));
    }
    bool boarded() const { return moves_.first(ascend::lab::Move::Kind::board) != nullptr; }

    void redirectContact(bool airborne)
    {
        if (!over_ && need_.special == Special::redirect)
            redirectAirborne_ = redirectAirborne_.value_or(false) || airborne;
    }

    Fail judge(bool scored) const
    {
        using ascend::lab::Move;
        using K = Move::Kind;
        if (lab_) return labFail();
        if (bounced_) return Fail::bounced;
        if (need_.selfMarked) return Fail::markedByPlayer;
        if (redirectAirborne_) {
            if (!*redirectAirborne_) return Fail::notInAir;
            return need_.goal && !scored ? Fail::noGoal : Fail::none;
        }
        const auto* touch = moves_.first(K::touch);
        if (need_.special == Special::carry) return moves_.bestCarry >= 6.f ? Fail::none : Fail::carryShort;
        // Wheels on the ball are a touch too.
        if (!touch && resets_.empty() && (need_.goal || need_.special == Special::zen)) return Fail::noTouch;
        if (need_.resets > resets()) return Fail::fewResets;
        if (need_.airTouches > static_cast<int>(moves_.airTouches(0.f))) return Fail::fewAirTouches;
        const auto* board = moves_.first(K::board);
        if (need_.backboard && !board) return Fail::noBackboard;
        if (need_.flipRequired) {
            bool any = false, right = false, hit = false;
            for (const auto& m : moves_.log) {
                if (m.kind != K::dodge) continue;
                any = true;
                if (!matches(m, need_.flip)) continue;
                right = true;
                hit |= moves_.hitWith(m) != nullptr;
            }
            if (!any) return Fail::noFlip;
            if (!right) return Fail::wrongFlip;
            if (!hit && touch) return Fail::flipMissedBall;
        }
        if (const Fail fail = special(); fail != Fail::none) return fail;
        return need_.goal && !scored ? Fail::noGoal : Fail::none;
    }

private:
    using Move = ascend::lab::Move;
    std::optional<bool> redirectAirborne_; // Airborne at contact, even if the player lands before the next sample.

    static bool matches(const Move& m, Flip flip)
    {
        const float forward = m.forward, side = std::abs(m.side);
        switch (flip) {
        case Flip::front: return forward > .6f && side < .6f;
        case Flip::back: return forward < -.5f && side < .7f;
        case Flip::side: return side > .7f && std::abs(forward) < .5f;
        case Flip::diagonal: return std::abs(forward) > .3f && side > .3f;
        default: return true;
        }
    }

    void note(const Move& m)
    {
        using K = Move::Kind;
        if (m.kind == K::dodge || m.kind == K::stall) flipUsed_ = true;
        // A second reset only counts once the flip from the one before was used.
        if (m.kind == K::reset && (resets_.empty() || flipUsed_)) {
            resets_.push_back({m, rotation_});
            flipUsed_ = false;
            lastTouch_ = elapsed_;
        }
        if (m.kind == K::touch && need_.special == Special::zen && zenAt_ < 0.f) zenAt_ = elapsed_;
    }

    // The ball turning around next to a wall. Contacts before the player's own are part of the feed.
    void watchWalls(const ascend::lab::Frame& f)
    {
        if (!seen_ || f.ball.z < -500.f) return;
        const auto turned = [](float was, float now) { return was > 150.f && now < 0.f; };
        const float x = f.ball.x, y = f.ball.y;
        const float sx = x < 0.f ? -1.f : 1.f, sy = y < 0.f ? -1.f : 1.f;
        const bool xTurn = turned(ballVelocity_.x * sx, f.ballVelocity.x * sx);
        const bool yTurn = turned(ballVelocity_.y * sy, f.ballVelocity.y * sy);
        const bool diagonal = turned((ballVelocity_.x * sx + ballVelocity_.y * sy) * .7071f,
                                     (f.ballVelocity.x * sx + f.ballVelocity.y * sy) * .7071f);
        // A redirect is the player's own: they put the ball into the wall, then meet it coming off.
        if (std::abs(x) > 3850.f && std::abs(y) < 4000.f && xTurn && lastTouch_ >= 0.f && sideAt_ < 0.f) sideAt_ = elapsed_;
        if (std::abs(x) + std::abs(y) > 7600.f && (diagonal || xTurn || yTurn)) {
            if (lastTouch_ >= 0.f && cornerAt_ < 0.f) cornerAt_ = elapsed_;
            if (y < 0.f && lastTouch_ >= 0.f && ownCornerAt_ < 0.f) ownCornerAt_ = elapsed_;
        }
        if (y < -4850.f && f.ball.z > 500.f && yTurn && lastTouch_ >= 0.f && ownBoardAt_ < 0.f) ownBoardAt_ = elapsed_;
    }

    bool finished(const ascend::lab::Frame& f)
    {
        using K = Move::Kind;
        const auto* touch = moves_.first(K::touch);
        const bool pogo = need_.special == Special::pogoFloor || need_.special == Special::pogoCeiling;
        if (!allowBounces_ && hasBounces(category_) && !pogo && touch) {
            const auto* bounce = moves_.first(K::bounce, touch->at + .15f);
            // In the air sections a bounce only counts against you once the ball has been up.
            if (bounce && (category_ != aerialShots || lifted_)) { bounced_ = true; return true; }
        }
        if (need_.special == Special::carry)
            return moves_.bestCarry >= 6.f || (moves_.dropped() && moves_.at - moves_.dropped()->at > .15f) || elapsed_ > 20.f;
        if (need_.special == Special::zen && zenDistance_ >= 0.f) return true;
        // A custom mechanic without a goal ends as soon as everything it asks for has happened.
        if (!need_.goal && !need_.selfMarked && need_.special == Special::none && elapsed_ > 1.f && judge(false) == Fail::none) return true;
        if (elapsed_ > 30.f) return true;
        if (lastTouch_ < 0.f) return elapsed_ > 12.f;
        // Nothing has happened to the ball for a while: it is not going in.
        return elapsed_ - lastTouch_ > 6.f && (f.ball.z < 200.f || elapsed_ - lastTouch_ > 9.f);
    }

    Fail special() const
    {
        using K = Move::Kind;
        const auto* touch = moves_.first(K::touch);
        const auto* board = moves_.first(K::board);
        const auto after = [&](float at) { return moves_.first(K::touch, at + .05f); };
        const auto flipHit = [&](auto&& wanted) {
            for (const auto& m : moves_.log)
                if (m.kind == K::dodge && moves_.hitWith(m) && wanted(m)) return true;
            return false;
        };
        const Move* flip = nullptr; // The flip that hit the ball, else the first one.
        for (const auto& m : moves_.log)
            if (m.kind == K::dodge && (!flip || (!moves_.hitWith(*flip) && moves_.hitWith(m)))) flip = &m;
        const Move* roof = nullptr;
        for (const auto& m : moves_.log) if (!roof && m.kind == K::land && m.up.z < -.7f) roof = &m;
        const auto musty = [&](const Move& m) { return m.lowest <= -.35f && matches(m, Flip::back); };
        const auto pinched = [&](auto&& onSurface) {
            for (const auto& m : moves_.log)
                if (m.kind == K::touch && onSurface(m) && ascend::lab::length(m.ballAfter) >= 2500.f
                    && ascend::lab::length(m.ballAfter - m.ballBefore) >= 1000.f) return true;
            return false;
        };
        const auto takeoffBefore = [&](auto&& wanted) {
            for (const auto& m : moves_.log) if (m.kind == K::takeoff && wanted(m)) return true;
            return false;
        };

        switch (need_.special) {
        case Special::flick45:
        case Special::flick180: {
            if (!flip) return Fail::noFlip;
            if (!moves_.hitWith(*flip)) return Fail::flipMissedBall;
            const bool half = need_.special == Special::flick180;
            return flip->turned >= (half ? 130.f : 25.f) && flip->turned <= (half ? 181.f : 110.f) ? Fail::none : Fail::notTurned;
        }
        case Special::musty:
        case Special::breezi:
            if (!flip) return Fail::noFlip;
            if (need_.special == Special::breezi && flip->spun < 1.5f) return Fail::noSpin;
            if (!matches(*flip, Flip::back)) return Fail::wrongFlip;
            if (flip->lowest > -.35f) return Fail::noseNotDown;
            return moves_.hitWith(*flip) ? Fail::none : Fail::flipMissedBall;
        case Special::pinchGround:
            return pinched([](const Move& m) { return m.ball.z < 180.f; }) ? Fail::none : Fail::noPinch;
        case Special::pinchCeiling:
            return pinched([](const Move& m) { return m.ball.z > 1850.f; }) ? Fail::none : Fail::noPinch;
        case Special::kuxir:
            return pinched([](const Move& m) { return std::abs(m.ball.x) > 3850.f && m.ball.y < 500.f; }) ? Fail::none : Fail::noPinch;
        case Special::redirect: return moves_.airTouches(0.f) ? Fail::none : Fail::notInAir;
        case Special::sideRedirect:
            return (sideAt_ >= 0.f && moves_.first(K::touch, sideAt_))
                || (cornerAt_ >= 0.f && moves_.first(K::touch, cornerAt_)) ? Fail::none : Fail::noSideWall;
        case Special::groundDribble:
            return takeoffBefore([](const Move& m) { return m.position.z < 120.f && m.up.z > .7f; }) ? Fail::none : Fail::notFromFloor;
        case Special::wallDribble:
            return takeoffBefore([](const Move& m) { return m.position.z > 150.f; }) ? Fail::none : Fail::notFromWall;
        case Special::doubleTap:
        case Special::dribbleDoubleTap: {
            if (!board) return Fail::noBackboard;
            const auto* again = after(board->at);
            return again && !again->grounded ? Fail::none : Fail::noSecondTouch;
        }
        case Special::ceilingDouble:
            if (!roof) return Fail::noCeiling;
            return board ? Fail::none : Fail::noBackboard;
        case Special::ceilingReset:
            return roof && !resets_.empty() && resets_.front().move.at > roof->at ? Fail::none : Fail::noCeiling;
        case Special::resetMusty:
            return flipHit([&](const Move& m) { return m.at > resets_.front().move.at && matches(m, Flip::back); }) ? Fail::none : Fail::wrongFlip;
        case Special::pop:
            return flipHit([&](const Move& m) { return m.at > resets_.front().move.at; }) ? Fail::none : Fail::flipMissedBall;
        case Special::multiPop: {
            // Each reset needs its own flip into the ball before the next reset.
            const std::size_t needed = std::min<std::size_t>(resets_.size(), static_cast<std::size_t>(need_.resets));
            for (std::size_t i = 0; i < needed; ++i) {
                const float from = resets_[i].move.at;
                const float until = i + 1 < resets_.size() ? resets_[i + 1].move.at : std::numeric_limits<float>::max();
                const bool popped = std::ranges::any_of(moves_.log, [&](const Move& m) {
                    return m.kind == K::dodge && moves_.hitWith(m) && m.at > from && m.at < until;
                });
                if (!popped) return Fail::fewPops;
            }
            return Fail::none;
        }
        case Special::resetDoubleTap: {
            if (!board || board->at < resets_.front().move.at) return Fail::noBackboard;
            return after(board->at) ? Fail::none : Fail::noSecondTouch;
        }
        case Special::stallReset: {
            const auto* stall = moves_.first(K::stall, resets_.front().move.at);
            return stall && resets_.back().move.at > stall->at ? Fail::none : Fail::noStall;
        }
        case Special::arsenal: return resets_.front().move.nose.z >= .4f ? Fail::none : Fail::noseNotUp;
        case Special::heli: {
            const auto* stall = moves_.first(K::stall);
            if (!stall) return Fail::noStall;
            return stall->spun >= 2.5f ? Fail::none : Fail::noSpin;
        }
        case Special::tko: {
            const auto* early = moves_.first(K::dodge);
            return early && touch && early->at <= touch->at + .05f ? Fail::none : Fail::noEarlyFlip;
        }
        case Special::spinReset: return resets_.back().rotation - resets_.front().rotation >= 4.5f ? Fail::none : Fail::noSpin;
        case Special::pogoFloor:
        case Special::pogoCeiling: {
            if (need_.special == Special::pogoCeiling && resets_.front().move.position.z < 1500.f) return Fail::noCeiling;
            const auto* bounce = moves_.first(K::bounce, resets_.front().move.at);
            return bounce && after(bounce->at) ? Fail::none : Fail::noBounce;
        }
        case Special::psycho: {
            // Either the backboard or the corner counts, and a touch after either one makes it.
            if (ownBoardAt_ < 0.f && ownCornerAt_ < 0.f) return Fail::noOwnWall;
            const bool second = (ownBoardAt_ >= 0.f && after(ownBoardAt_)) || (ownCornerAt_ >= 0.f && after(ownCornerAt_));
            return second ? Fail::none : Fail::noSecondTouch;
        }
        case Special::mustyPsycho:
            if (!flipHit([&](const Move& m) { return matches(m, Flip::back); })) return Fail::wrongFlip;
            if (ownBoardAt_ < 0.f) return Fail::noOwnBoard;
            return after(ownBoardAt_) ? Fail::none : Fail::noSecondTouch;
        case Special::ceilingShot:
        case Special::ceilingMusty: {
            if (!roof) return Fail::noCeiling;
            const auto* drop = moves_.first(K::dodge, roof->at);
            if (!drop) return Fail::noFlip;
            if (need_.special == Special::ceilingMusty && !musty(*drop) && !matches(*drop, Flip::back)) return Fail::wrongFlip;
            return moves_.hitWith(*drop) ? Fail::none : Fail::flipMissedBall;
        }
        case Special::zen:
            return zenDistance_ >= 0.f && zenDistance_ < 600.f ? Fail::none : Fail::ballGotAway;
        default: return Fail::none;
        }
    }

    // Half flip and Speedflip are judged exactly as the Lab's full drill does.
    Fail labFail() const
    {
        using ascend::lab::Check;
        const auto report = lab_->report();
        const bool half = need_.special == Special::halfFlip;
        for (const auto& result : report.results) {
            if (result.pass) continue;
            switch (result.check) {
            case Check::flipped: return Fail::noFlip;
            case Check::backFlip: return Fail::wrongFlip;
            case Check::frontFlip: return Fail::wrongFlip;
            case Check::cancelled:
            case Check::cancelEarly:
            case Check::cancelLate:
            case Check::cancelFast: return half ? Fail::halfCancel : Fail::speedCancel;
            case Check::cancelHeld: return half ? Fail::halfCancel : Fail::speedCancel;
            case Check::rolled: return Fail::halfRoll;
            case Check::turnedAround: return Fail::halfTurn;
            case Check::boosted: return Fail::halfBoost;
            case Check::quickTurn: return Fail::halfSlow;
            case Check::quickFlip:
            case Check::rollAtFlip: return Fail::speedJump;
            case Check::rollHeld:
            case Check::boostHeld: return Fail::speedHold;
            case Check::drift:
            case Check::straight:
            case Check::wheelsDown: return Fail::speedLine;
            default: return Fail::speedSlow;
            }
        }
        // A rep cut short never reached its landing checks.
        const auto last = half ? Check::quickTurn : Check::topSpeed;
        const bool reached = std::ranges::any_of(report.results, [&](const auto& r) { return r.check == last; });
        return reached ? Fail::none : half ? Fail::halfTurn : Fail::speedLine;
    }

    struct ResetSeen {
        Move move;
        float rotation = 0.f;
    };

    Need need_;
    int category_;
    bool allowBounces_;
    ascend::lab::Moves moves_;
    std::unique_ptr<ascend::lab::Attempt> lab_;
    std::vector<ResetSeen> resets_;
    ascend::lab::Vec ballVelocity_{};
    float elapsed_ = 0.f, lastTouch_ = -1.f, rotation_ = 0.f, sideAt_ = -1.f, cornerAt_ = -1.f, ownCornerAt_ = -1.f,
          ownBoardAt_ = -1.f, zenAt_ = -1.f, zenDistance_ = -1.f;
    bool over_ = false, flipUsed_ = false, lifted_ = false, bounced_ = false, seen_ = false;
};

} // namespace training::benchmark
