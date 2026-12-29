# Ascend Playtest

A practice trainer for Rocket League on Windows. This page holds the playtest installer and Ascend's source code.

## [Download Ascend-Playtest-Setup.exe](https://github.com/jdn-rl/Ascend-Playtest/releases/latest/download/Ascend-Playtest-Setup.exe)

## Install

1. Install [BakkesMod](https://bakkesmod.com/) and open it once.
2. Close Rocket League.
3. Run `Ascend-Playtest-Setup.exe`.

You may see a "Windows protected your PC" message or an antivirus warning, because the installer isn't code-signed. On the "Windows protected your PC" popup, click **More info**, then **Run anyway**.

Start training from the Ascend app with **Play with Ascend**, which turns Easy Anti-Cheat off. Use **Play Online** before playing online.

## Updates

When a newer version is out, an **Update** button appears at the top of the Ascend app and at the bottom of the in-game Home page. Press it and confirm: Rocket League closes and restarts, so finish your match first. Ascend installs the update and reopens. Your settings and records are kept. The app only installs files signed with Ascend's own key.

## Privacy

Ascend has no server of its own and collects no analytics. Your settings, records and training history stay on your PC.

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

To build the Playtest edition you need Visual Studio 2022 or newer with **Desktop development with C++**, CMake 3.21 or newer and Git. In PowerShell, from this folder:

```powershell
git clone https://github.com/bakkesmodorg/BakkesModSDK.git build\sdk
git -C build\sdk checkout 479e8f571cf554b25f4eeb64d611dec4133edcaf
Expand-Archive build\sdk\imgui_bm.zip build\ui
cmake -S . -B build\windows -A x64 -DBT_DEV_BUILD=OFF -DBT_PLAYTEST_BUILD=ON "-DBAKKESMOD_SDK=$PWD\build\sdk" "-DBAKKESMOD_IMGUI=$PWD\build\ui\imgui"
cmake --build build\windows --config Release
ctest --test-dir build\windows -C Release --output-on-failure
```

This repository doesn't include the arena pictures or the SSL bot's model files.

Ascend is a fan project. It is not affiliated with or endorsed by Psyonix or Epic Games.
