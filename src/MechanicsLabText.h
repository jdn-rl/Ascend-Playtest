#pragma once

// Every word the Mechanics Lab says or shows. Edit this file to change the wording.
//
// [video]  taken from the creator's own tutorials (research/MECHANICS_LAB_REFERENCES.md)
// [draft]  written for Ascend and waiting for the creator's approval
// The newer mechanics name their source above each group.
//
// Sensei's voice is made from these lines by tools/voice/make_voice.py. Run it again after changing one.
//
// Words in {braces} become the player's own controls:
//                 controller                       keyboard
//   {jump}        Cross / A (the bound button)     the bound key
//   {boost}       the bound button                 the bound key
//   {roll}        the air roll left/right button   the air roll left/right key
//   {back}        the stick back                   S
//   {forward}     the stick forward                W
//   {against}     the stick away from your roll    A or D, opposite your roll
//   {letgo}       the stick                        S
//   {confirm}     Cross / A                        Space
//   {again}       Circle / B                       Backspace

#include "MechanicsLab.h"

#include <string_view>
#include <utility>

namespace ascend::lab::text {

inline constexpr const char* speaker = "Sensei"; // The bot's name, in the arena and in the subtitles.

struct MechanicText {
    const char* name;
    const char* tagline;   // Under the name on the path. Short enough for one line.
    const char* why;       // Top of the mechanic's page.
};

inline constexpr std::array<MechanicText, mechanicCount> mechanics{{
    {"Half Flip", "Turn around fast",
     "A half flip is the easiest way to turn around quickly."},
    {"Speed Flip", "Top speed in one flip",
     "A speed flip keeps your nose forward so you can boost through the flip."},
    {"Fast Aerial", "Leave the ground first",
     "Use both jumps to reach a high ball before your opponent."},
    {"Directional Air Roll", "Steer while you spin",
     "Watch your roof as you roll. It tells you which way to steer."},
    {"Wavedash", "Free speed from a landing",
     "A wavedash is an easy way to get free speed when you land."},
    {"Zap Dash", "A wavedash from a bounce",
     "A zap dash is a quick way to get speed from a bounce without using boost."},
    {"Chain Dash", "One side dash into another",
     "Chain dashing is a great way to cross the field when you're out of boost."},
    {"Stall", "Hang in the air",
     "A stall lets you hang in the air for a moment."},
    {"Ground Dribble", "Carry it on your roof",
     "Carry the ball on your roof so you can turn or flick when a defender challenges."},
    {"Power Shot", "Hit it properly hard",
     "A power shot is how you hit the ball really hard and stay in control."},
    {"45 Degree Flick", "Fast and hard to read",
     "Turn under the ball and use a diagonal backflip to launch it over a defender."},
    {"Musty Flick", "Scoop it with your tail",
     "Bring your car back, then backflip so your tail whips the ball forward."},
    {"Breezi Flick", "A musty with a spin",
     "A breezi flick is a musty with a spin that makes defenders jump early."},
    {"Air Dribble", "Carry it through the air",
     "An air dribble lets you carry the ball through the air and into the net."},
    {"Ceiling Shot", "Save your flip for later",
     "Fall off the ceiling and you can save your flip until the ball is in reach."},
    {"Flip Reset", "Get your flip back",
     "A flip reset gives you your flip back by putting your wheels on the ball."},
    {"Pop Reset", "Knock it up with the reset",
     "A pop reset uses your reset to knock the ball up and buy you some time."},
    {"Double Tap", "Off the backboard, then in",
     "A double tap is when you hit the ball off the backboard and then put it in."},
    {"Rapid Reset", "Two resets on one ball",
     "A rapid reset is two flip resets on one ball, so learn the single and the pop first."},
    {"Front Flick", "The first flick to learn",
     "Pop the ball off your car with a front flip to get it past a defender."},
    {"Ground Air Dribble", "Take off without a wall",
     "Pop a bouncing ball off the ground and carry it through the air into the goal."},
}};

struct StepText {
    const char* title;      // Short name of the step.
    const char* menu;       // Mechanic page: what the hands do and why, in one breath.
    const char* intro[2];   // Sensei, before showing it: the inputs in order, then what usually goes wrong. The second may be empty.
    const char* yourTurn;   // Sensei, when the player takes over: the inputs once more. Nothing is said during his demonstration.
};

inline const StepText& step(Drill drill)
{
    static constexpr std::array<StepText, drillCount> steps{{
        // ---- Half flip ------------------------------------------------------------------
        {"Backflip", "Hold {back}, then jump twice. This starts the turn.",                // [video] 2, 3
         {"The first step is a simple backflip.", ""},
         "Backflip by holding {back} and double tapping {jump}."},
        {"Cancel the flip", "Push {forward} once your nose is facing up, and hold it.",
         {"Same backflip. When your nose points straight up, push {forward} and hold it.", "The goal is for your car to be perfectly upside down."}, // [video] 4
         "Backflip then quickly push {forward} and hold."},
        {"Air roll to land", "Hold {roll} while your wheels are facing up.",
         {"Once your car is upside down, just hold {roll} until you flip back over.", ""},  // [video] 5
         "Backflip, flick joystick forward, then hold {roll}."},
        {"Add boost", "Hold {boost} as your wheels come down.",   // [video] 6
         {"Same thing, now I'm just adding boost at the end. {boost} while you're rolling over.", "Make sure to start boosting once your car is upside down. Any sooner will slow you down."},
         "Backflip, flip cancel, then {roll} and {boost} together."},
        {"The full half flip", "Three in a row, landing straight and fast.",
         {"Now that you know the steps, let's combine them and do some half flips.", ""},
         "Give me 3 good ones in a row."},

        // ---- Speed flip, the easiest method ---------------------------------------------
        {"Front flip", "Practice a quick double tap while holding forward.",
         {"The first step is just a simple front flip.", ""},
         "Hold {forward} and double tap {jump}."},
        {"Add air roll", "Hold your air roll button through the front flip.",
         {"Hold {roll} while you front flip.", "You can still push straight forward. Air roll gives the flip its angle."},
         "Keep {roll} held through the front flip."},
        {"Flip cancel", "Pull back as soon as you flip, and hold it.",
         {"As soon as you flip, pull {back} and hold it until your wheels face down.", ""},
         "Flip, pull {back} right away, and hold it until you land."},
        {"Add boost", "Boost from the run-up through the landing.",
         {"Start holding {boost} before you jump. Keep it held until you land.", "Turn a little the opposite way before you jump, so you land in a straight line."},
         "Keep {boost} held all the way through your speed flip."},
        {"The full speed flip", "Land straight at top speed three times in a row.",
         {"Put it together at full speed. Try to land facing straight down your lane.", "A quick cancel keeps your nose level so your boost pushes you forward."},
         "Land three straight speed flips in a row at top speed."},

        // ---- Fast aerial ----------------------------------------------------------------
        {"Hold the first jump", "Keep boost held and take one long jump.",
         {"Keep holding {boost}. Press {jump} once and hold it for about a fifth of a second.", "A quick tap cuts the jump short. Watch how high one held jump takes me."},
         "Hold {boost} and take one long jump."},
        {"Stop pulling back", "Let go of the direction before the next jump.",
         {"As soon as your nose points up, let go of {letgo}. Keep boosting.", "Stop here for now. If you jump again while pulling back, you'll backflip."},
         "Let go of {letgo} as your nose comes up."},
        {"Tap jump again", "Let go of the stick, then use your second jump.",
         {"Let go of {letgo}, then tap {jump} again.", "If you're still pulling {back} when you tap it, you'll backflip."},
         "Hold {jump} and pull {back}, let go of {letgo}, then tap {jump} again."},
        {"The full fast aerial", "Reach height quickly three times in a row.",
         {"Now do the whole thing as fast as you can, and keep boosting up.", ""},
         "Give me three fast takeoffs in a row."},

        // ---- Directional air roll -------------------------------------------------------
        {"Flip over in the air", "Hold {roll} for one full turn and land on your wheels.",             // [video] A3
         {"The first step is to hold {roll} for one full turn and land on your wheels.", "Pick whichever side feels natural. You'll use it for everything after this."}, // [video] A2
         "I'll launch you. Just hold {roll} for one full turn."},
        {"Tornado spin", "Hold {roll} and {against}. The spin stays tight and easy to control.",       // [video] B2
         {"Now hold {roll}, and push {against} at the same time.", "The goal is for your nose to draw a small circle."},
         "Hold {roll} and {against} together."},
        {"Lift your nose while spinning", "Wheels down: pull {back}. Roof down: push {forward}. Both lift your nose.", // [draft]
         {"Now while you spin, pull {back} when your wheels are down and push {forward} when your roof is down.", "I'll slow the game down until you get it right."},
         "Hold {roll}. Pull {back} with wheels down, push {forward} with roof down."},
        {"Small adjustments", "Keep rolling and nudge your nose onto the marker.",                       // [draft]
         {"Keep spinning and tap the stick until the small circle is on the marker.", "Make sure to only tap once every half turn."},
         "Hold {roll} and tap your nose onto the marker."},
        {"Fly straight while spinning", "Keep your nose near the marker, and boost while it's there.", // [draft]
         {"Same taps as before, now just hold {boost} whenever your nose is on the marker.", "If your nose drifts off, stop boosting and line it back up."},
         "Hold {roll}, line up with the marker, then boost."},
        {"Rolling through rings", "Hold air roll through five rings. Three runs in a row.",
         {"This time, keep holding {roll} through all five rings.", "Steer a little at a time. Start the next turn before you reach the ring."},
         "Hold {roll} and fly through all five rings."},

        // ---- Real situations ------------------------------------------------------------
        {"Race Sensei", "Both start backward. First over the line wins.",                // [draft]
         {"Now that you can half flip, let's test your speed.", "Let's see what you've got. Start whenever you're ready."},
         "Half flip, then boost to the line."},
        {"Half flip and score", "Half flip, chase down the ball and score past Sensei.",
         {"Now half flip, chase down the ball, and score past me.", ""},
         "Start whenever you're ready."},
        {"Kickoff", "Speed flip to the ball and get the first touch.",
         {"Now let's use your speed flip on a kickoff.", "Turn a little, then speed flip into the ball and get the first touch."}, // [video] slight turn
         "Speed flip and get to the ball first."},
        {"High ball", "The ball is in the air. Reach it before Sensei does.",
         {"Now let's see if you can beat me to a ball in the air.", "Fast aerial on go and get the first touch."},
         "Fast aerial and get to the ball first."},
        {"Hit a floating ball", "Fly to the ball while rolling. Hit it twice.",
         {"Now pretend the ball is a ring.", "Keep holding {roll} and boost when your nose points at the ball."},
         "Hold {roll} and hit the ball."},

        // ---- Wavedash (creator's video) -------------------------------------------------
        {"Land on your back wheels", "Tap {jump}, lean back a little, and let the back wheels touch first.",
         {"The first step is to tap {jump} and pull {back} a little, so you land on your back wheels.", "Make sure it's a quick tap, or you'll be in the air too long."},
         "Tap {jump}, lean back, and land back wheels first."},
        {"Flip into the ground", "Front flip just before your back wheels touch. The ground stops the flip.",
         {"Same thing, except right before you land, you push {forward} and press {jump}.", "Make sure to wait until you're almost on the ground."},
         "Jump, lean back, then {forward} and {jump} right before you land."},
        {"The full wavedash", "Three in a row. Each one has to add speed.",
         {"Now that you know the steps, let's combine them and do some wavedashes.", ""},
         "Give me 3 good wavedashes in a row."},

        // ---- Zap dash (creator's video) -------------------------------------------------
        {"Land nose first", "Jump and lean forward, so the front wheels touch first.",
         {"The first step is to press {jump} and push {forward}, so you land on your front wheels.", ""},
         "Press {jump}, then push {forward} and land nose first."},
        {"Jump off the landing", "Jump the moment your back wheels come down. Your nose pops up.",
         {"Same landing, except you press {jump} the moment your back wheels touch.", "Make sure to let go of {forward} first."},
         "Land nose first, then {jump} when your back wheels touch."},
        {"The full zap dash", "Nose pops up, then front flip. Three in a row.",
         {"Now that your nose pops up, just push {forward} and press {jump} to dash.", ""},
         "Give me 3 good zap dashes in a row."},

        // ---- Chain dash (creator's video) -----------------------------------------------
        {"Side dash", "Tap {jump}, tilt the car slightly, and side flip just before you land.",
         {"The first step is to tap {jump}, tilt to one side, and side flip right before you land.", "Make sure to flip toward the side that's higher."},
         "Tap {jump}, tilt, then side flip right before you land."},
        {"Double tap into a side flip", "Jump and side flip straight away, then roll back onto your wheels.",
         {"Now push the stick to one side and double tap {jump}.", "Then just air roll the same way until you're back on your wheels."},
         "Stick to the side, double tap {jump}, then air roll."},
        {"The full chain dash", "One dash straight into the next, landing on your wheels.",
         {"Now that you know the steps, let's chain one dash right into the next.", "Jump again as soon as your wheels touch."},
         "Give me 2 good chain dashes in a row."},

        // ---- Stall (creator's video) ----------------------------------------------------
        {"Roll against the stick", "In the air, hold {roll} and push the stick the other way.",
         {"The first step is to jump, hold {roll}, and push {against}.", ""},
         "Jump, then hold {roll} and {against}."},
        {"Press jump", "Keep both held and press {jump}. The flip cancels itself out.",
         {"Same thing, except now you press {jump} while you're holding both.", "Make sure the stick is straight to the side, or you'll flip."},
         "Jump, hold {roll} and {against}, then press {jump}."},
        {"The full stall", "Three in a row, all landing on your wheels.",
         {"Now that you know the steps, let's do some stalls and land on your wheels.", ""},
         "Give me 3 good stalls in a row."},

        // ---- Ground dribble (creator's dribbling mistakes) --------------------------------
        {"Balance and steer", "Carry the ball into the circle.",
         {"Keep it balanced and carry it into the circle.", ""},
         "Keep it balanced and carry it into the circle."},
        {"Turn with the ball", "Carry the ball around a turn and into the circle.",
         {"Let the ball roll a little toward the side you want to turn. Steer under it.", "Use small corrections. A sharp turn can send the ball off the other side."},
         "Follow the ball through the turn and into the circle."},
        {"The full dribble", "Catch the ball and carry it into the circle twice in a row.",
         {"See the circle on the field? Catch the ball and carry it there without dropping it.", ""},
         "Reach the circle with the ball still on your roof."},

        // ---- Power shot (creator's shooting mistakes) -------------------------------------
        {"Flip into the ball", "Jump early and front flip right as you reach the ball.",
         {"The first step is a small jump, then front flip right into the ball.", ""},
         "Jump, then front flip into the ball."},
        {"Cancel the flip", "Pull {back} right after the hit. You land sooner and stay in control.",
         {"Same thing, except you pull {back} right after you hit it.", "The goal is to land quickly so you're ready for the rebound."},
         "Flip into the ball, then quickly pull {back}."},
        {"The full power shot", "Over 110 km/h, on target and near a post. Three in a row.",
         {"Now that you know the steps, let's aim near a post and hit it over 110 km/h.", "Make sure to line up with the post before you jump."},
         "Give me 3 good power shots in a row."},

        // ---- 45 degree flick (EViL XRL) -------------------------------------------------
        {"Jump and turn 45 degrees", "Practice the turn without the ball.",
         {"Jump and turn left or right in the air.", ""},
         "Jump and turn left or right in the air."},
        {"Diagonal flip", "Flip back toward the side opposite your turn.",
         {"After you turn, do a backward diagonal flip.", "If you turned right, flip back-left. If you turned left, flip back-right."},
         "Turn one way, then flip diagonally back the other way."},
        {"The full 45 flick", "Score two in a row at 85 km/h or faster.",
         {"Now put it all together with the ball and score.", "You need two goals in a row at 85 km/h or faster."},
         "Score two 45 flicks in a row at 85 km/h or faster."},

        // ---- Musty flick (the player's version: jump, bring the car back, then backflip) ---------
        {"Bring the car back", "Jump and pull {back} until your car leans past straight up.",
         {"Jump, then pull {back} until your nose points up and your car leans over backward.", "Don't press {jump} again yet. You need that flip in the next step."},
         "Jump and pull {back} until you lean past straight up."},
        {"Backflip from there", "Keep pulling {back} and press {jump}.",
         {"Once you're leaning back, keep pulling {back} and press {jump}.", "If you flip too soon, your nose hits the ball instead of your tail."},
         "Jump, bring the car back, then {back} and {jump}."},
        {"The full musty", "Score two in a row at 80 km/h or faster.",
         {"Now put it all together with the ball and score.", "Let the ball settle first. Then jump, bring the car back and flip."},
         "Score two musty flicks in a row."},

        // ---- Breezi flick (creator's video) ---------------------------------------------
        {"Spin out of the jump", "Hold {roll} as you jump, let go of it, and keep {against} until your nose points down.",
         {"The first step is to hold {roll} and jump, then push {against}.", "Let go of {roll} halfway, but keep holding the stick until your nose is down."},
         "{roll} and {jump}, then hold {against} until your nose is down."},
        {"Backflip out of it", "Once your nose points down, pull {back} and press {jump}.",
         {"Same spin, except once your nose is down, you pull {back} and press {jump}.", ""},
         "Spin, get your nose down, then {back} and {jump}."},
        {"The full breezi", "Catch the ball, spin under it and backflip. Over 75 km/h, twice in a row.",
         {"Now let's add the ball. Catch it near the front of your car, then breezi it.", "The goal is to flick it over 75 km/h."},
         "Give me 2 good breezi flicks in a row."},

        // ---- Air dribble (creator's videos) ---------------------------------------------
        {"Take it off the wall", "Roll the ball up the wall, touch it softly, then jump off after it.",
         {"The first step is to roll the ball up the wall, touch it softly, and jump after it.", "If you hit it too hard, you won't catch it."},
         "Touch it softly, then jump off after it."},
        {"Keep it on your nose", "Get under the ball and tap {boost}. Two touches without dropping it.",
         {"Now you'll start in the air. Stay under the ball and tap {boost} for 2 touches.", "Make sure not to hold boost, or you'll push it away."},
         "Tap {boost} and get 2 soft touches."},
        {"The full air dribble", "Off the wall, three touches in the air, and in. Twice in a row.",
         {"Now that you know the steps, let's take it off the wall, get 3 touches, and score.", ""},
         "Give me 2 good air dribbles in a row."},

        // ---- Ceiling shot (creator's video) ---------------------------------------------
        {"Boost and land on the ceiling", "Pop the ball off the wall, then boost up and land wheels first.",
         {"Now just boost to the ceiling after popping it and jumping.", "Use {roll} to land on the ceiling with all four wheels."},
         "Pop it, {jump}, {boost} up and land flat on the ceiling."},
        {"Fall off and use your flip", "Fall off the ceiling without jumping, then flip into the ball to score.",
         {"Now fall off the ceiling and use your flip.", ""},
         "Fall off, then flip into the ball and score."},
        {"The full ceiling shot", "Set up your own ceiling shot and score twice in a row.",
         {"Start with the wall setup. Get your wheels on the ceiling, then drop or jump off it.", "If you drop, you've saved your flip. Wait until the ball is in reach before you use it."},
         "Score two ceiling shots in a row."},

        // ---- Flip reset (creator's videos) ----------------------------------------------
        {"Wheels on the ball", "Fly up to the ball, then lean so your wheels land on it. Three wheels is enough.",
         {"The first step is to boost to the ball, roll over, and pull {back} to get your wheels on it.", "Make sure at least 3 wheels touch."},
         "Boost to the ball, roll over, and get your wheels on it."},
        {"Use the flip", "You've got the reset. Line up and flip into the ball.",
         {"Now that you have the reset, just get close and flip into the ball.", ""},
         "Get close, then flip into the ball."},
        {"The full flip reset", "Off the wall, reset, flip, goal. Twice in a row.",
         {"Now that you know the steps, let's take it off the wall, get the reset, and score.", "Try to get there while the ball is still going up."},
         "Give me 2 good flip resets in a row."},

        // ---- Pop reset (creator's video) ------------------------------------------------
        {"Set it up off the wall", "Push the ball up the wall, then jump off just behind it.",
         {"The first step is to take the ball up the wall and jump off right after you touch it.", "The goal is to end up under the ball."},
         "Touch it softly up the wall, then jump off."},
        {"Get the reset from below", "Fly under the ball and put your wheels on the bottom of it.",
         {"Now fly under the ball, roll over, and put your wheels on the bottom of it.", "The lower you get on the ball, the higher it pops."},
         "Get under it, roll over, and get your wheels on it."},
        {"Pop the ball up", "Touch your wheels on, then flip right away so your car knocks the ball up.",
         {"Once your wheels touch, just push {forward} and press {jump} to pop it up.", "Make sure to wait for the wheels before you flip."},
         "Wheels on the ball, then flip it up."},
        {"The full pop reset", "Off the wall, reset, pop it up, and score. Twice in a row.",
         {"Now that you know the steps, let's get the reset, pop it up, and score.", "Try to send the pop up and toward the goal."},
         "Give me 2 good pop resets in a row."},

        // ---- Double tap (SpookyLuke, drrknd) --------------------------------------------
        {"Hit the backboard", "Fly up and hit the ball off the backboard, above the goal.",
         {"The first step is to fly up and hit the ball off the backboard, above the goal.", ""},
         "Jump early and hit it above the crossbar."},
        {"Finish the rebound", "Read the bounce and hit the ball before it lands.",
         {"Now let's hit the rebound before it lands.", "Make sure to start moving before it bounces."},
         "Tap {boost} and go get the rebound."},
        {"The full double tap", "Backboard, rebound, goal. Twice in a row.",
         {"Now that you know the steps, let's hit the backboard and then score the rebound.", ""},
         "Give me 2 good double taps in a row."},

        // ---- Double reset (Av, RocketStory) ---------------------------------------------
        {"Flip into the next reset", "Flip off the ball and cancel, so your wheels come back onto it.",
         {"The first step is to flip off the reset, cancel it, and get your wheels back on the ball.", ""},
         "Flip, cancel, and get your wheels back on."},
        {"The full rapid reset", "Off the wall, two resets, then the goal.",
         {"Now that you know the steps, let's take it off the wall, get 2 resets, and score.", "This is the hardest one here, so one good one is enough."},
         "Get 2 resets off the wall, then score."},

        // ---- Against Sensei, live ---------------------------------------------------------
        {"Loose ball, no boost", "Sensei is closer. Wavedash to get to the ball first. Two wins.",
         {"Now let's see if you can wavedash past me to a loose ball.", "Neither of us has boost. Get there first 2 times."},
         "Get rolling, then dash past me."},
        {"Loose ball, no boost", "Sensei is closer. Zap dash to get to the ball first. Two wins.",
         {"Now let's see if you can zap dash past me to a loose ball.", "Neither of us has boost. Get there first 2 times."},
         "Get rolling, then dash past me."},
        {"Loose ball, no boost", "Sensei is closer. Chain your dashes to get there first. Two wins.",
         {"Now let's see if you can chain dash past me to a loose ball.", "Neither of us has boost. Get there first 2 times."},
         "Get rolling, then keep dashing."},
        {"Dribble past Sensei", "Carry the ball for a second and a half, then score. Two goals.",
         {"Carry the ball at me, then front flip to send it over me.", ""},
         "Carry the ball past me and score twice."},
        {"Power shot past Sensei", "Beat him with a power shot. Two goals.",
         {"Now let's see if you can beat me with a power shot 2 times.", "I'm standing in the middle, so pick a corner."},
         "Pick a corner and shoot."},
        {"Flick past Sensei", "Beat Sensei with two 45 degree flicks.",
         {"Score two 45 flicks past me. Any speed counts here.", ""},
         "Carry the ball at me and flick it over."},
        {"Musty over Sensei", "Carry it at him and musty it over. Two goals.",
         {"Now let's see if you can musty it over me 2 times.", "Start the musty early, since it takes longer."},
         "Come at me and musty it over."},
        {"Breezi over Sensei", "Carry it at him and breezi it over. Two goals.",
         {"Now let's see if you can breezi it over me 2 times.", "Start the breezi early, since the spin takes time."},
         "Come at me and breezi it over."},
        {"Air dribble past Sensei", "Three touches in the air, then past him. Two goals.",
         {"Now let's see if you can air dribble past me 2 times.", "If I jump early, take one more touch around me."},
         "Take it off the wall, get 3 touches, and score."},
        {"Ceiling shot past Sensei", "Beat him with a ceiling shot. Two goals.",
         {"Now score two ceiling shots past me.", ""},
         "Drop or jump off the ceiling and flip it past me."},
        {"Flip reset past Sensei", "Get the reset, then flip it past him. Two goals.",
         {"Now let's see if you can flip reset past me 2 times.", "I'll usually jump first, so hold your flip for a moment."},
         "Get your reset off the wall and beat me."},
        {"Pop it over Sensei", "Get the reset and pop the ball over him. Two goals.",
         {"Now let's see if you can pop it over me 2 times.", "Pop it as I jump, so I can't get back to it."},
         "Get your reset, then pop it over me."},
        {"Double tap past Sensei", "Beat him with the rebound. Two goals.",
         {"Now let's see if you can double tap past me 2 times.", ""},
         "Hit the backboard, then score the rebound."},
        {"Rapid reset past Sensei", "Two resets with a defender on you. One goal is enough.",
         {"Now let's see if you can rapid reset past me.", "Just one goal and I'm impressed."},
         "Get 2 resets off the wall and beat me."},
        {"Stall your way to a rapid reset", "A rapid reset, with a stall to get the second one.",
         // Spoken with the double reset's recorded lines until the voice pack has ones about the stall.
         {"Now let's see if you can rapid reset past me.", "Just one goal and I'm impressed."},
         "Get 2 resets off the wall and beat me."},
        {"Start the cancel", "Pull straight back as soon as the flip starts.",
         {"As soon as you press {jump} the second time, pull {back} as fast as you can.", "Keep holding {roll}. Watch how the nose stops dipping when I pull back."},
         "Pull {back} the moment the flip starts."},
        {"Start with boost", "Hold boost on the ground before jumping.",
         {"Start by holding {boost} on the ground. Leave the jump for the next step.", "Starting your boost here gives you speed before you leave the ground."},
         "Hold {boost} and stay on the ground."},
        {"Jump and pull back", "Hold the first jump and point your nose up.",
         {"Hold {jump} and pull {back}.", ""},
         "Hold {jump} and pull {back}."},
        {"Catch a falling ball", "Get under a falling ball and balance it.",
         {"Try to keep your car inside the white circle below the ball.", ""},
         "Catch the ball and keep it balanced on your roof."},
        {"Set up the flick", "Let the ball settle on your windshield.",
         {"Get the ball on top of your car and let it settle on your windshield.", "Make sure the ball isn't bouncing, or you won't be able to flick it."},
         "Get the ball on your car and let it settle."},
        {"Jump with the ball", "Lift the ball without letting it bounce away.",
         {"I'll start you with the ball on your car. Hold {jump} so you rise with it.", "Keep the ball close to your roof. Save your turn and flip for later."},
         "Take one jump and keep the ball close."},
        {"Roll it up the wall", "Follow the ball up the side wall.",
         {"Guide the ball toward the side wall. Follow it up at about the same speed.", "Leave a little space so the ball clears the curve before your next touch."},
         "Follow the ball up the wall."},
        {"Pop it off the wall", "Hit the lower part of the ball to lift it off the wall.",
         {"Hit the lower part of the ball to pop it off the wall.", "Not too hard."},
         "Drive into the lower part of the ball to pop it up."},
        {"Jump off the wall", "Jump just after you pop the ball.",
         {"Press {jump} just after you pop the ball.", ""},
         "Pop the ball, then press {jump}."},
        {"Fall off the ceiling", "Let gravity pull you off so you keep your flip.",
         {"Let yourself fall. Keep your finger off {jump} as you leave the ceiling.", "Falling off lets you save your flip for as long as you need it."},
         "Fall off without pressing {jump}."},
        {"Boost toward the ceiling", "Climb above the ball after leaving the wall.",
         {"I'll start you just off the wall. Hold {boost} to fly up toward the ceiling.", "Let the ball move ahead of you. You'll catch up to it on the way down."},
         "Hold {boost} to climb toward the ceiling."},
        {"Catch a rolling ball", "Pop a rolling ball onto your car, then match its speed.",
         {"Boost a little into the ball, then keep your car inside the white circle.", "If it rolls forward, speed up. If it rolls back, ease off."},
         "Boost a little into the ball, then stay under it."},
        {"Land", "Hold air roll after the flip to land on your wheels.",
         {"Now hold {roll} to land on your wheels.", ""},
         "Turn, flip diagonally back, then hold {roll} to land."},
        {"Beat the clock", "Speed flip into the ball before time runs out. Three times.",
         {"Now speed flip into the ball before time runs out.", "Do it 3 times to finish."},
         "Speed flip straight into the ball."},
        {"Add boost", "Both jumps with boost held.",
         {"Now do it again while holding {boost}.", ""},
         "Hold {boost}, {jump} and pull {back}, then tap {jump} again."},

        // ---- Front flick (Joreuz, Dignitas) ---------------------------------------------
        {"Set up the flick", "Let the ball settle on the front of your car.",
         {"Catch the ball and let it settle on the front of your car.", "Match its speed. If it's still bouncing, the flick won't have any power."},
         "Get the ball on your car and let it settle."},
        {"Jump and front flip", "Jump with the ball, then front flip into it.",
         {"Hold {jump} so the ball rises with you. Then push {forward} and press {jump} again.", "Wait a moment between the two. The ball needs to lift off your car first."},
         "Jump, wait a moment, then {forward} and {jump}."},
        {"The full front flick", "Score two in a row at 65 km/h or faster.",
         {"Now catch the ball, let it settle and flick it in.", "This is the easiest flick, so use it when a defender rushes you."},
         "Score two front flicks in a row."},
        {"Front flick past Sensei", "Beat Sensei with two front flicks.",
         {"Score two front flicks past me. Any speed counts here.", ""},
         "Carry the ball at me and flick it over."},
        {"Set up the musty", "Let the ball settle near the front of your car.",
         {"Get the ball on your car and let it settle near the front.", "A musty takes longer than other flicks, so the ball has to sit still."},
         "Get the ball on your car and let it settle."},

        // ---- Ground air dribble (Yukeo, Dignitas) ---------------------------------------
        {"Pop it off the ground", "Hit the ball right after it bounces, and jump as you hit it.",
         {"Drive at the ball as it bounces. Hit it on the way up, and press {jump} at the same time.", "Come in just a little faster than the ball. Too fast and it flies away from you."},
         "Hit it right after the bounce and {jump} with it."},
        {"Stay behind it", "Point your nose at the ball and tap {boost}. Two touches in the air.",
         {"Now you'll start in the air behind the ball. Aim your nose at the bottom of it and tap {boost}.", "Short taps keep it close. If you hold boost, you'll knock it away."},
         "Tap {boost} and get 2 soft touches."},
        {"The full ground air dribble", "Off the ground, three touches in the air, and in. Twice in a row.",
         {"Now pop it off the ground, follow it up and carry it into the goal.", "Pull {back} right after you jump, so your nose is already under the ball."},
         "Pop it up, get 3 touches in the air and score."},
        {"Air dribble past Sensei", "Take it off the ground and past him. Two goals.",
         {"Now air dribble it past me from the ground.", ""},
         "Pop it up, get 3 touches and beat me."},

        // ---- Directional air roll, one side at a time (research/AIR_ROLL_TUTORIAL_IDEAS.md) ------------
        {"Land on your wheels", "You're flying upside down. Roll over before you hit.",
         {"I'll throw you at the ground or the wall on your roof. Hold {roll} until your wheels face it.", "You'll keep turning a little after you let go, so let go early."},
         "Hold {roll} and land on your wheels."},
        {"Match the cutout", "Turn in place to fit the car-shaped hole.",
         {"That hole in the wall is your own car. Tap {roll} until yours is turned the same way.", "Follow the stick guide to line up your nose. Hold still when the edge turns green."},
         "Tap {roll} and match the cutout."},
        {"Stick circle", "Move the stick around with the roll, so your nose climbs up and over.",
         {"Those pushes join into one circle. Move the stick around in time with your roll.", "Follow the ring on the stick. We'll start slow and speed up every time you get it."},
         "Hold {roll} and circle the stick until your nose goes over the top."},
        {"Straight through", "Fly through three rings upright.",
         {"Let's start with a straight line. Leave air roll alone for now.", "Pull {back} a little and tap {boost} to keep your height."},
         "Press {boost} to start. Fly through all three rings."},
        {"A slight turn", "Follow four rings around a bend.",
         {"See where the line bends? Start turning as you pass the second ring.", "Point your nose into the turn before you boost."},
         "Press {boost} to start. Follow the bend."},
        {"Upside down", "Fly through four rings upside down.",
         {"Roll halfway over before the first ring. Keep your wheels up all the way through.", "Upside down, push {forward} to lift your nose."},
         "Tap {roll} for half a turn. Fly through upside down."},
    }};
    return steps[static_cast<std::size_t>(drill)];
}

// One check on a rep. `chip` sits on the HUD. `advice` is what Sensei says when it is the first thing that
// went wrong. A %d is replaced by the measured number. His voice has no numbers, so those lines carry a spoken one.
struct CheckText { const char* chip; const char* advice; const char* spoken = nullptr; };

inline CheckText check(Check id)
{
    switch (id) {
    case Check::flipped: return {"Flip", "You never flipped. Let go of {jump}, then press it again in the air."};
    case Check::backFlip: return {"Back", "You flipped the wrong way. Hold only {back} on the second jump."};
    case Check::frontFlip: return {"Forward", "You weren't holding {forward} on the second jump."};
    case Check::fullTurn: return {"Full turn", "You stopped the flip early. Let it go all the way around."};
    case Check::quickFlip: return {"Jump timing", "That was %d ms between jumps. Hit the second one sooner.",       // [video] mistake
                                   "Too slow between jumps. Hit the second one sooner."};
    case Check::rollAtFlip: return {"Air roll", "Hold {roll} before your second jump and keep it held as you flip."};
    case Check::rollHeld: return {"Roll held", "You let go of {roll} too soon. Keep holding it."};
    case Check::cancelled: return {"Cancel", "You didn't cancel the flip."};
    case Check::cancelEarly: return {"Cancel", "A bit early, at %d ms. Wait until your nose is facing up.",
                                     "A bit early. Wait until your nose is facing up."};
    case Check::cancelLate: return {"Cancel", "A bit late, at %d ms. Flick it sooner.", "A bit late. Flick it sooner."};
    case Check::cancelFast: return {"Cancel", "Your cancel took %d ms. Pull {back} as soon as you start the flip.", // [video] mistake
                                    "Your cancel was slow, so the car ended up facing down."};
    case Check::cancelHeld: return {"Hold it", "You let go of the cancel. Hold it until your wheels face down."}; // [video] mistake
    case Check::roofDown: return {"Roof down", "The flip kept going. Cancel it, and keep holding."};
    case Check::rolled: return {"Air roll", "You didn't air roll. Hold {roll} while your wheels are facing up."};
    case Check::wheelsDown: return {"Wheels", "You didn't land on your wheels."};
    case Check::turnedAround: return {"Direction", "You landed %d degrees off. Finish the cancel before you roll.",
                                      "You didn't turn all the way. Finish the cancel before you roll."};
    case Check::straight: return {"Straight", "You landed %d degrees off line. Point your nose down the lane as your wheels come down.",
                                  "You landed crooked. Cancel faster and keep holding it."};
    case Check::boosted: return {"Boost", "You forgot boost. Hold {boost} as your wheels come down."};
    case Check::boostHeld: return {"Boost", "You were off boost for %d ms. Hold it the whole time.",           // [video] mistake
                                   "You let go of boost. Hold it the whole time."};
    case Check::drift: return {"Straight line", "You drifted %d degrees off your line. Turn a little the other way before you flip.", // [video] mistake
                               "You drifted off your line. Turn a little the other way before you flip."};
    case Check::gain: return {"Speed", "You gained %d km/h. Try starting your boost earlier in the run-up.",
                              "You barely sped up. Cancel faster and boost while the car is flat."};
    case Check::noseUp: return {"Nose up", "Your nose stayed low. Tap {back} each time your wheels face down."};
    case Check::onMarker: return {"Marker", "You never settled on the marker. Use shorter taps and follow the stick up top."};
    case Check::topSpeed: return {"Speed", "You came out at %d km/h. Stay flat and keep boosting to hit top speed.",
                                  "That wasn't top speed. Stay flat and keep boosting."};
    case Check::quickTurn: return {"Time", "That took %d ms. Start each input a little sooner.", "A little slow. Start each input sooner."};
    case Check::boostWithJump: return {"Boost", "Hold {boost} before you jump."};
    case Check::longJump: return {"Long jump", "You only held jump for %d ms. Hold it longer.", "You let go of jump too soon. Hold it longer."};
    case Check::leaned: return {"Lean", "Your nose stayed low. Pull {back} as you leave the ground."};
    case Check::letGo: return {"Let go", "You were still leaning. Let go of {letgo} before the second jump."};
    case Check::secondJump: return {"Second jump", "You never used your second jump. Tap {jump} again."};
    case Check::notFlipped: return {"No flip", "You flipped. Let go of {letgo} before you tap {jump}."};
    case Check::soon: return {"Timing", "You waited %d ms for the second jump. Tap it sooner.", "You waited too long for the second jump."};
    case Check::height: return {"Height", "You came up short. Point your nose up and keep boosting after the second jump."};
    case Check::oneTurn: return {"Full turn", "You didn't make it all the way around. Hold {roll} longer."};
    case Check::rollKept: return {"Roll held", "You held air roll %d percent of the time. Try not to let go.",
                                  "You let go of air roll. Try to hold it the whole time."};
    case Check::against: return {"Opposite", "Push {against} while you roll."};
    case Check::turns: return {"Two turns", "I want two full turns. Keep both held."};
    case Check::noTouch: return {"In the air", "You hit the ground. Boost a little more."};
    case Check::noseOnLine: return {"Nose", "Your nose was on the marker %d percent of the time. Use smaller taps.",
                                    "Your nose kept wandering off the marker. Use smaller taps."};
    case Check::rings: return {"Rings", "You missed a ring. Line up early and boost when your nose is on it."};
    case Check::finished: return {"Finish", "I got there first."};
    case Check::firstTouch: return {"First touch", "I touched it first."};
    case Check::scored: return {"Goal", "So close, but it didn't go in. Same again, and aim for the net."};
    case Check::hitBall: return {"Hit", "You missed the ball. Wait until you're closer, then go."};
    case Check::inBounds: return {"Lane", "You left the lane. Stay between the lines."};
    // Dashes
    case Check::backWheels: return {"Back wheels", "You came down flat. Pull {back} so the back wheels touch first."};
    case Check::frontWheels: return {"Nose first", "Push {forward} more, so your front wheels touch first."};
    case Check::landFirst: return {"Wait to land", "You jumped before you landed. Wait for the back wheels."};       // [video] mistake
    case Check::popUp: return {"Nose pop", "Your nose didn't pop up. Jump right as the back wheels come down."};
    case Check::dashTiming: return {"Timing", "Your wheels landed %d ms after the flip. Flip closer to the ground.",
                                    "You flipped too high up. Wait until you're almost touching the ground."};
    case Check::dashGain: return {"Speed", "You only gained %d km/h. Push the stick all the way when you flip.",
                                  "You barely sped up. Push the stick all the way when you flip."};
    case Check::sideFlip: return {"Side flip", "That flip wasn't sideways. Push the stick straight to one side."};
    case Check::dashCount: return {"Second dash", "Where's the second dash? Jump again as soon as you land."};
    case Check::dashGap: return {"Flow", "You waited %d ms between dashes. Go again as you land.", "Too long between dashes. Go again as you land."};
    // Stall
    case Check::stallRoll: return {"Both held", "Hold {roll} and push {against} at the same time."};
    case Check::stalled: return {"Stall", "That wasn't a stall. Push {against} all the way before you press {jump}."};
    // With the ball on the roof
    case Check::carried: return {"On the roof", "You had it for %d seconds. Look at the ball and match its speed.",
                                 "You lost it there. Look at the ball and match its speed."};
    case Check::carTurn: return {"Turn", "You only turned %d degrees. Let the ball lean over, then steer under it.",
                                 "I need a bigger turn. Let the ball lean over, then steer under it."};
    case Check::hitInFlip: return {"Contact", "Your flip and the hit were %d ms apart. Flip as you touch the ball.",
                                   "Your flip and the hit weren't together. Flip as you touch the ball."};
    case Check::shotCancel: return {"Cancel", "You let the flip go all the way. Pull {back} right after the hit."};   // [video] mistake
    case Check::shotSpeed: return {"Power", "That was %d km/h. Hit right through the middle of the ball.",
                                   "I need more power. Hit right through the middle of the ball."};
    case Check::shotSide: return {"Near a post", "That went down the middle. Aim for a post."};                       // [video] mistake
    case Check::flickTurned: return {"Turn", "You only turned %d degrees. Turn a little farther.",
                                     "Turn a little farther before you flip."};
    case Check::diagonalFlip: return {"Diagonal", "If you turned right, flip back-left. If you turned left, flip back-right."};
    case Check::noseDown: return {"Nose down", "Your nose needs to point at the floor before you flip."};
    case Check::spun: return {"Spin", "You left out the spin. Hold {roll} as you leave the ground."};
    // Off the wall
    case Check::wallHit: return {"Off the wall", "Touch the ball while it's up on the wall."};
    case Check::softTouch: return {"Soft touch", "It left your car at %d km/h, so it ran away. Match its speed first.",   // [video] mistake
                                   "You hit it too hard and it ran off. Match its speed first."};
    case Check::jumpedOffWall: return {"Jump off", "You stayed on the wall. Jump off right after your touch."};
    case Check::airTouches: return {"Air touches", "I counted %d in the air. Get under it and tap {boost}.",
                                    "I need more touches in the air. Get under it and tap boost."};
    case Check::onCeiling: return {"Ceiling", "Get all four wheels flat against the ceiling before you fall."};
    case Check::resetGot: return {"Reset", "You hit the ball, but not with your wheels. Roll over sooner, then pull {back}."};
    case Check::reachedBall: return {"Reach it", "You didn't get to the ball. Boost straight at it first, then roll over."};
    case Check::pastSensei: return {"Past Sensei", "I got to it first. Wait until I commit, then go around me or over me."};
    // Reuses a recorded line: a new spoken line would need a new clip.
    case Check::circle: return {"Circle", "Carry the ball all the way into the circle."};
    case Check::oneJump: return {"One jump", "Save the second jump for later. Just hold the first one this time."};
    case Check::wallJump: return {"Jump timing", "Press {jump} just after the ball leaves your car on the wall."};
    case Check::boostStart: return {"Boost first", "Stay on the ground and hold {boost} for a moment."};
    case Check::catchRoof: return {"Catch", "Drive under the falling ball. Aim the middle of your roof at the white circle."};
    case Check::lostFront: return {"Ahead", "The ball rolled off the front. Speed up a little to get back under it."};
    case Check::lostBack: return {"Behind", "The ball rolled off the back. Ease off the gas so it can catch up."};
    case Check::lostSide: return {"Side", "The ball slipped off the side. Steer under it with a smaller correction."};
    case Check::flickPosition: return {"Setup", "Settle the ball just ahead of the middle of your roof before you jump."};
    case Check::flickLift: return {"Lift", "Take one held jump with the ball close to your roof. Save the flip."};
    case Check::flickTooFar: return {"Turn", "You turned %d degrees. Stop a little sooner.", "Stop turning a little sooner."};
    case Check::flickContact: return {"Contact", "The flip missed the ball. Keep it close to your roof through the turn."};
    case Check::wallRoll: return {"Roll", "Follow the ball up the wall while it's still rolling upward."};
    case Check::wallPop: return {"Pop", "The ball needs to rise away from the wall. Aim a little lower on it."};
    case Check::ceilingRise: return {"Climb", "Point your nose toward the ceiling and hold {boost} after you jump."};
    case Check::fallOff: return {"Drop", "Let gravity pull you off the ceiling. Leave {jump} alone."};
    case Check::saveFlip: return {"Save it", "Save your flip while you fall. Wait until you're close enough to shoot."};
    case Check::shotHigh: return {"High", "You got the movement right. That went high. Aim a little lower next time."};
    case Check::shotLeft: return {"Left", "You got the movement right. The shot went wide left. Aim a little farther right."};
    case Check::shotRight: return {"Right", "You got the movement right. The shot went wide right. Aim a little farther left."};
    case Check::flickMiss: return {"Aim", "That's the right movement. Now put the flick in the net."};
    case Check::ceilingMiss: return {"Aim", "You got the ceiling shot right. Now put it in the net."};
    case Check::popHard: return {"Too hard", "You hit it too hard. Slow down a little and pop it off the wall softly."};
    case Check::popSoft: return {"Too soft", "That barely moved. Hit the lower part of the ball a little harder."};
    case Check::ballCeiling: return {"Below the ceiling", "The ball hit the ceiling. Pop it a little softer."};
    case Check::cleanSetup: return {"Setup", "The ball got away from you. Pop it softer so it stays close while you climb."};
    case Check::halfFlipped: return {"Half flip", "The goal only counts with a half flip. Backflip, cancel it, then air roll."};
    case Check::rollTurn: return {"Wheels", "You didn't land on your wheels. Start {roll} sooner, and let go as your wheels come around."};
    case Check::puzzle: return {"Match", "Line up your roof and nose, then hold still."};
    case Check::inverted: return {"Wheels up", "Turn over before the first ring and keep your wheels up."};
    case Check::noseLoop: return {"Nose climb", "Your nose climbed %d degrees. Keep the stick moving around with the roll.",
                                  "Keep the stick moving around with the roll."};
    case Check::noseBack: return {"Lean back", "Bring the car back first. Pull {back} until you lean past straight up, then flip."};
    case Check::jumpWithHit: return {"Jump with it", "Press {jump} as you hit the ball. If you wait, it leaves without you."};
    case Check::groundPop: return {"Lift", "The ball stayed low. Hit it lower, right after it bounces."};
    case Check::clock: return {"In time", "Time ran out. Flip sooner and drive straight at the ball."};
    case Check::resetUsed: return {"Use it", "You had the reset. Push towards the ball and press {jump} to use it."};
    case Check::popped: return {"Pop", "That barely lifted. Get lower on the ball and flip as soon as your wheels touch."};
    case Check::airHit: return {"In the air", "Jump for it. I want that first touch in the air."};
    case Check::board: return {"Backboard", "It missed the backboard. Aim above the crossbar."};
    case Check::rebound: return {"Rebound", "The rebound got away. Start moving before it bounces."};
    case Check::secondReset: return {"Second reset", "No second reset. Cancel the flip sooner so your wheels come back."};
    default: return {"", ""};
    }
}

// After a clean rep.
inline constexpr std::array praise{"Clean.", "Good.", "That's it.", "Nice one."};
inline constexpr std::array scenarioPraise{"You got me. I'll give you less of a head start.", "Quick. I'm leaving earlier next time."};

// After a goal on him.
inline constexpr std::array versusPraise{"Good finish. I'll defend better next time.", "You beat me. I'm trying harder now.", "Nice goal. Again."};

// Around the lesson.
inline constexpr const char* faster = "Good. A bit faster now.";
inline constexpr const char* fullSpeed = "Good. Full speed now.";
inline constexpr const char* fullSpeedAgain = "Good. Same speed again.";
inline constexpr const char* offerStep = "That step's done. Next one?";
inline constexpr const char* offerFull = "You've learned it. Now try it against me.";
inline constexpr const char* offerLast = "Now try it in a real game.";
// "Now you can flip reset. Try it in a real game."
inline std::string closing(Mechanic mechanic)
{
    if (mechanic == Mechanic::airRoll) return "Now you can steer while you air roll. Try it in a real game.";
    std::string name = mechanics[static_cast<std::size_t>(mechanic)].name;
    for (std::size_t i = 0; i < name.size(); ++i)
        if (i + 1 == name.size() || !std::isupper(static_cast<unsigned char>(name[i + 1]))) name[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[i])));
    // Two of them are not something you do by their name.
    const char* does = mechanic == Mechanic::fastAerial || mechanic == Mechanic::powerShot ? "hit a " : "";
    return std::string("Now you can ") + does + name + ". Try it in a real game.";
}
inline constexpr const char* offerScenario = "Good game. Next one?";
inline constexpr const char* tooFar = "You drove off. Back to the start.";

// Before a mechanic that rolls: the missing bind, then the side to learn it on.
inline constexpr const char* bindLine = "You need an Air Roll Left or Right button for this one. Pick whichever feels comfortable.";
inline constexpr const char* bindTips = "Popular pro binds:";
// The other buttons a mechanic is played with. The bit is the Bind in MechanicsLabTutor.h.
inline constexpr const char* bindOther = " button for this one. Pick whichever feels comfortable.";
constexpr const char* bindName(unsigned bind)
{
    return bind == 1 ? "Air Roll Left or Right" : bind == 2 ? "Jump" : bind == 4 ? "Boost" : bind == 8 ? "Powerslide" : "Ball Cam";
}
inline constexpr const char* sideLine = "Which way do you want to flip?";
inline constexpr const char* sideRollLine = "Which way do you want to roll? We'll stick to one side.";
inline constexpr const char* sideLeft = "Left";
inline constexpr const char* sideRight = "Right";
inline constexpr const char* bindSkip = "Continue without it";
inline constexpr const char* startLabel = "Start";
inline constexpr const char* continueLabel = "Continue";
inline constexpr const char* repeatLabel = "Keep practicing";
inline constexpr const char* finishLabel = "Back to the Lab";
inline constexpr const char* nextLabel = "Next";
inline constexpr const char* skipLabel = "Skip";
inline constexpr const char* previousLabel = "Previous step";
inline constexpr const char* forwardLabel = "Next step";

// H-O-R-S-E. The call is the mechanic's name followed by one of the first three.
inline constexpr const char* horseRight = ", off the right wall.";
inline constexpr const char* horseLeft = ", off the left wall.";
inline constexpr const char* horseMiddle = ". The ball rolls to you, so catch it first.";
inline constexpr const char* horseTurn = "Your turn. Same shot.";
inline constexpr std::array horseMatched{"Matched. Next shot.", "Alright, you've got that one.", "Good. This next one's harder."};
inline constexpr const char* horseLost = "That spells horse. Go again?";
inline constexpr const char* horseWon = "You matched my last shot. You win.";
inline constexpr const char* horsePerfect = "Not a single letter. I can't beat that.";
inline constexpr const char* horseAgain = "Play again";
inline constexpr const char* rewatchLabel = "Watch again";
inline constexpr const char* reviewLabel = "Show me";

// ---- The menu --------------------------------------------------------------------------
inline constexpr std::array<const char*, 4> branchNames{"Movement", "Ball Control", "In the Air", "Off the Wall"};
inline constexpr std::array<const char*, 4> levelNames{"Easy", "Medium", "Hard", "Expert"};
inline constexpr const char* welcome = "New to this? Start at the top of a branch.";
inline constexpr const char* allLearned = "You've learned all of it. Play me at horse.";
inline constexpr const char* horseRules = "I play a shot, you copy it. A miss is a letter. Spell horse and I win.";

// A line for his voice: the same for a controller and a keyboard, so it names the input instead of the button.
inline std::string voiced(std::string words)
{
    static constexpr std::pair<std::string_view, std::string_view> names[]{
        {"{jump}", "jump"}, {"{boost}", "boost"}, {"{roll}", "air roll"}, {"{back}", "back"}, {"{forward}", "forward"},
        {"{against}", "the stick the other way"}, {"{letgo}", "the stick"}, {"{confirm}", "confirm"}, {"{again}", "back"},
    };
    for (const auto& [token, name] : names)
        for (auto at = words.find(token); at != std::string::npos; at = words.find(token)) words.replace(at, token.size(), name);
    // Dots only pace the subtitle.
    while (words.starts_with('.')) words.erase(0, 1);
    if (words.ends_with("...")) words.resize(words.size() - 2);
    if (!words.empty() && words[0] >= 'a' && words[0] <= 'z') words[0] = static_cast<char>(words[0] - 'a' + 'A');
    return words;
}

// A line for the menu, where a control is named instead of drawn.
inline std::string spoken(std::string words, bool keyboard)
{
    const std::pair<const char*, const char*> names[]{
        {"{jump}", "jump"}, {"{boost}", "boost"}, {"{roll}", "air roll"},
        {"{back}", keyboard ? "S" : "the stick back"}, {"{forward}", keyboard ? "W" : "the stick forward"},
        {"{against}", keyboard ? "the opposite of your roll" : "the stick away from your roll"}, {"{letgo}", keyboard ? "S" : "the stick"},
        {"{confirm}", keyboard ? "Space" : "Cross / A"}, {"{again}", keyboard ? "Backspace" : "Circle / B"},
    };
    for (const auto& [token, name] : names)
        for (auto at = words.find(token); at != std::string::npos; at = words.find(token)) words.replace(at, std::string_view(token).size(), name);
    return words;
}

} // namespace ascend::lab::text
