<p align="center">
  <img src="screenshots/ascend-logo.png" alt="Ascend logo" width="200">
</p>

<h1 align="center">Ascend Training</h1>

<p align="center">
  A practice trainer for Rocket League on Windows.<br>
  Runs inside Free Play through BakkesMod, with controller and keyboard and mouse support.
</p>

<p align="center">
  <a href="https://github.com/jdn-rl/Ascend-Playtest/releases/latest/download/Ascend-Playtest-Setup.exe"><strong>Download Ascend-Playtest-Setup.exe</strong></a>
  &nbsp;&middot;&nbsp;
  <a href="#install">Install</a>
  &nbsp;&middot;&nbsp;
  <a href="#features">Features</a>
  &nbsp;&middot;&nbsp;
  <a href="#privacy">Privacy</a>
  &nbsp;&middot;&nbsp;
  <a href="#source-code">Source code</a>
</p>

<p align="center">
  <img src="screenshots/home.png" alt="Ascend Training in-game home menu" width="100%">
</p>

## About

Ascend is built so you do not end up memorizing a static custom training pack. It runs offline inside Free Play, shuffles and mirrors setups, adds small shot variance and puts optional barriers across the goal so you have to focus on your shot placement. It also tracks your results across sessions.

Press **F4** or hold up on the D-pad <img src="screenshots/dpad-up.png" alt="D-pad Up" width="18"> to open the training menu.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="screenshots/striker-ingame.jpg" alt="Striker in-game with a blue goal barrier and open target corner">
      <br><sub>Striker in Free Play with a blue goal barrier and an open corner.</sub>
    </td>
    <td width="50%" align="center">
      <img src="screenshots/freestyle-ingame.jpg" alt="Freestyle in-game trick scoring during a flip reset">
      <br><sub>Freestyle live trick scoring during a flip reset.</sub>
    </td>
  </tr>
</table>

## Features

### Shooting and goal barriers

Striker, Double Taps and Aerial Shots are a better version of standard custom training packs. Each mode has three difficulty tiers, shuffles and mirrors setups, and adds Shot Variance so shots change slightly between tries instead of playing the exact same way every time. Retrying repeats the exact same setup and goal opening.

Goal Barriers block part of the net with Easy, Medium or Hard openings, either still or moving (Default or Realistic Keeper sizing). Misses rebound off the barrier, and goals light it up. You can play Unlimited, Timed, Time Attack or Survival with Full or Realistic boost. In Aerial Shots, Shot Rotation lets you pick which setup types come up: mid-wall, ground-to-air, sidewall, corner, airborne pickups and more.

Everything works with a controller as well as keyboard and mouse.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="screenshots/striker-menu.png" alt="Striker playlist settings and goal barrier preview">
      <br><sub>Striker settings, live goal barrier preview and recent shot heatmap</sub>
    </td>
    <td width="50%" align="center">
      <img src="screenshots/aerial-controller.png" alt="Aerial Shots Shot Rotation dropdown with controller prompts">
      <br><sub>Aerial Shots rotation picker with controller prompts</sub>
    </td>
  </tr>
</table>

### Freestyle and Warmup

In Freestyle, pick a setup and go for points on a single shot. It scores flip resets, rapid resets, mustys, ceiling shots, double taps and pinches, plus bonuses for air time, goal speed, hitting the target and no-bounce goals. Best runs go onto a personal leaderboard with a breakdown of each score.

Warmup strings timed blocks of Striker, Double Taps, Aerial Shots, Freeplay, Rings and Workshop into one routine before ranked. Each block keeps its own settings. You can save routines, drag blocks to reorder them and import or share them with codes.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="screenshots/freestyle-menu.png" alt="Freestyle best shot breakdown and leaderboard">
      <br><sub>Freestyle score breakdown and best shots list</sub>
    </td>
    <td width="50%" align="center">
      <img src="screenshots/warmup-builder.png" alt="Warmup Builder timeline and block options">
      <br><sub>Warmup Builder timeline with settings for each block</sub>
    </td>
  </tr>
</table>

### Mechanics Lab and Stats

Mechanics Lab includes five guided lessons in the Playtest edition: Speed Flip, Ground Dribble, 45° Flick, Fast Aerial and Ceiling Shot. Ascend's mechanic teacher shows a clip of the move, walks you through slowed-down steps and practice drills, and checks each rep with on-screen feedback.

Stats records shooting %, first-try %, streaks, personal records, goal placement heatmaps and practice time by mode. You can look at the last 7, 30 or 90 days or all time, and export your data.

<table>
  <tr>
    <td width="50%" align="center">
      <img src="screenshots/mechanics-lab.png" alt="Mechanics Lab Speed Flip lesson">
      <br><sub>Speed Flip lesson with demo clip and step list</sub>
    </td>
    <td width="50%" align="center">
      <img src="screenshots/stats.png" alt="Stats view showing shooting percentage trend and goal placement heatmap">
      <br><sub>Shooting trend, first-try rate, records and goal heatmap</sub>
    </td>
  </tr>
</table>

### Other modes

Freeplay loads any arena with search, favorites, game speed control, Unlimited or Timed runs and optional still or moving goal barriers.

The Rings mode is a better version of Rocket League's native aerial targets mode. It generates rings inside any arena for Classic, Ring Race or Time Attack runs. Pick from three difficulties, unlimited or refill-on-ring boost, a ring color and game speed.

Workshop lets you browse, download, favorite and launch community Rocket League maps inside Ascend.

### Quality of life

The Ascend app switches between **Play with Ascend** (Easy Anti-Cheat off, BakkesMod on) and **Play Online** (anti-cheat on, BakkesMod closed) so you do not have to manage launch options by hand.

The Replays tab loads faster than the in-game replay browser and lets you download and watch public replays from inside Rocket League. You can also track your own match history by signing in with Epic or adding a ballchasing.com API key.

A **Go to Freeplay** bind inside the menu (the Freeplay button, or left stick click on controller) drops you straight into Freeplay from the Home screen and top-level mode pages.

Other small extras:

- Warmup routines that chain your favorite modes into a single timed session before ranked.
- A timer HUD for Timed Freeplay sessions.
- An improved map selector with search, favorites and Random Favorite.
- Custom ring colors in Rings mode.

<p align="center">
  <img src="screenshots/launcher.png" alt="Ascend desktop app launcher with Play with Ascend and Play Online cards" width="75%">
  <br><sub>Ascend desktop app for switching between offline training and online play</sub>
</p>

## Install

Close Rocket League and run `Ascend-Playtest-Setup.exe`. If BakkesMod is not installed yet, the installer includes a link to download it.

You may see a "Windows protected your PC" message or an antivirus warning, because the installer isn't code-signed. On the "Windows protected your PC" popup, click **More info**, then **Run anyway**.

Start training from the Ascend app with **Play with Ascend**, which turns Easy Anti-Cheat off. Use the Ascend app to switch to online mode before queuing.

## Updates

When a newer version is out, an **Update** button appears at the top of the Ascend app. Press it and confirm: Rocket League closes and restarts, so finish your match first. Ascend installs the update and reopens. Your settings and records are kept.

## Privacy

Ascend collects no analytics itself. Your settings, records and training history stay on your PC.

**Replays (optional).** To read your match history, you can sign in with Epic:

- You type your password on Epic's own page, never into Ascend.
- Epic then shows a one-time code. Ascend reads it from that browser window or from your clipboard.
- The sign-in is saved on your PC, encrypted by Windows. It is the same kind of sign-in the Epic Games Launcher uses, so it can do more than read replays. Ascend uses it to get your Rocket League match history and replays.
- Signing out ends the sign-in and deletes it.
- This is not an official Epic feature, so it's your choice whether to use it.

**Ballchasing (optional).** If you add a ballchasing.com API key, it is stored as plain text on your PC and sent only to ballchasing.com.

**Other connections.** Ascend checks GitHub for updates and for the game version numbers that replay downloads need, and its Workshop page gets maps from ModifyApp.

## Source code

The code in this repository is the latest release's source, sometimes with small changes waiting for the next update. It is under the [GNU GPL version 3](LICENSE), with [one added permission](LICENSE-EXCEPTION.md) so it can run in BakkesMod and Rocket League. See [CREDITS.md](CREDITS.md) for the training packs and projects behind it.

Players using `Ascend-Playtest-Setup.exe` do not need Visual Studio, CMake or Git. Those tools are only needed if you want to build Ascend from source.

To build the Playtest edition you need Visual Studio 2022 or newer with **Desktop development with C++**, CMake 3.21 or newer and Git. In PowerShell, from this folder:

```powershell
git clone https://github.com/bakkesmodorg/BakkesModSDK.git build\sdk
git -C build\sdk checkout 479e8f571cf554b25f4eeb64d611dec4133edcaf
Expand-Archive build\sdk\imgui_bm.zip build\ui
cmake -S . -B build\windows -A x64 -DBT_DEV_BUILD=OFF -DBT_PLAYTEST_BUILD=ON "-DBAKKESMOD_SDK=$PWD\build\sdk" "-DBAKKESMOD_IMGUI=$PWD\build\ui\imgui"
cmake --build build\windows --config Release
ctest --test-dir build\windows -C Release --output-on-failure
```

The installer includes the arena pictures; this public source repository leaves out the arena pictures and the SSL bot's model files.

Ascend is a fan project. It is not affiliated with or endorsed by Psyonix or Epic Games.
