// The Play with Ascend / Play Online sequence. Nothing here touches Windows directly:
// everything goes through IHost, so failures can be tested without launching the game.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Web.Script.Serialization;

namespace Ascend.Launcher
{
    internal enum Mode { Offline, Online }
    internal enum Step { Closing, Starting, Checking }

    // A failure whose message is written for the player.
    internal sealed class SwitchException : Exception
    {
        public SwitchException(string message) : base(message) { }
    }

    internal interface IHost
    {
        DateTime Now { get; }
        void Sleep(int milliseconds);

        bool GameRunning { get; }
        bool GameWindowOpen { get; }
        bool GameMessageOpen { get; }   // a message box the game shows before it starts loading
        Store? GameStore { get; }       // null when the game is closed or Windows won't say
        DateTime LastGameSave { get; }
        void AskGameToClose();
        void EndGame();
        void PrepareGame(Mode mode);    // the game is closed, so its settings files are free
        bool? GameAntiCheat();          // null until the running game has logged its mode

        bool Installed(Store store);
        bool PreferSteam { get; }       // which copy to play when both are installed
        string SteamLaunchOptions();    // what the player typed in Steam; empty when there are none
        void OpenLink(Store store, string uri);
        Wait Waiting(Store store, DateTime asked);  // null while the launch is going normally
        bool WindowsPromptOpen { get; } // "Do you want to allow this app to make changes?"
        byte[] ReadEpicSettings();      // null when the file does not exist
        void WriteEpicSettings(byte[] content);

        byte[] ReadJournal();           // null when there is nothing to restore
        void WriteJournal(byte[] content);
        void DeleteJournal();

        bool BakkesModRunning { get; }
        void StopBakkesMod();
        bool StartBakkesMod();          // false when it is not installed
        bool? BakkesModLoaded { get; }  // null when Windows won't say what the game has loaded
        bool BakkesModNeedsUpdate { get; }  // by its own last check
        bool BakkesModUnsupported { get; }  // injector reports this game build is unsupported
    }

    // Epic's per-game launch options. The file is undocumented, so anything unfamiliar is an error
    // rather than a guess.
    internal static class EpicSettings
    {
        public const string App = "9773aa1aa54f4f7b80e44bef04986cea:530145df28a24424923f5828cc9031a1:Sugar";
        public const string LaunchLink =
            "com.epicgames.launcher://apps/9773aa1aa54f4f7b80e44bef04986cea%3A530145df28a24424923f5828cc9031a1%3ASugar?action=launch&silent=true";
        private const string Enabled = "additionalCommandsEnabled", Commands = "additionalCommands";
        private static readonly Regex noEac = new Regex(@"(?<!\S)-noeac(?!\S)", RegexOptions.IgnoreCase);

        public static bool TurnsAntiCheatOff(string options) { return noEac.IsMatch(options ?? ""); }

        // Returns the file to launch with, or null when it already asks for this mode.
        public static byte[] ForMode(byte[] original, Mode mode)
        {
            var root = Parse(original);
            var games = Games(root);
            var game = Game(games);
            object value;
            bool enabled = game != null && game.TryGetValue(Enabled, out value) && value is bool && (bool)value;
            string commands = game != null && game.TryGetValue(Commands, out value) ? value as string ?? "" : "";
            bool off = enabled && noEac.IsMatch(commands);
            if (off == (mode == Mode.Offline)) return null;
            if (game == null) games[App] = game = new Dictionary<string, object>();
            if (mode == Mode.Offline)
            {
                // Options the player typed but switched off stay off.
                commands = enabled && commands.Trim().Length > 0 ? commands.TrimEnd() + " -noeac" : "-noeac";
                game[Enabled] = true;
            }
            else commands = Regex.Replace(noEac.Replace(commands, ""), @"\s+", " ").Trim();
            game[Commands] = commands;
            return Write(root);
        }

        // Undoes only the launch options when Epic saved something else in the meantime.
        public static byte[] Undo(byte[] current, byte[] original)
        {
            var root = Parse(current);
            var games = Games(root);
            var now = Game(games);
            var before = Game(Games(Parse(original)));
            if (now == null && before == null) return null;
            if (now == null) games[App] = now = new Dictionary<string, object>();
            foreach (var key in new[] { Enabled, Commands })
            {
                object value;
                if (before != null && before.TryGetValue(key, out value)) now[key] = value;
                else now.Remove(key);
            }
            if (before == null && now.Count == 0) games.Remove(App);
            return Write(root);
        }

        private static Dictionary<string, object> Parse(byte[] content)
        {
            Dictionary<string, object> root = null;
            try { root = Json().DeserializeObject(Encoding.UTF8.GetString(content).TrimStart('﻿')) as Dictionary<string, object>; }
            catch (ArgumentException) { }
            catch (InvalidOperationException) { }
            if (root == null) throw Unfamiliar();
            return root;
        }

        private static Dictionary<string, object> Games(Dictionary<string, object> root)
        {
            object games;
            if (!root.TryGetValue("games", out games) || !(games is Dictionary<string, object>)) throw Unfamiliar();
            return (Dictionary<string, object>)games;
        }

        private static Dictionary<string, object> Game(Dictionary<string, object> games)
        {
            object game;
            if (!games.TryGetValue(App, out game)) return null;
            if (!(game is Dictionary<string, object>)) throw Unfamiliar();
            return (Dictionary<string, object>)game;
        }

        private static SwitchException Unfamiliar()
        {
            return new SwitchException("Epic Games changed how it saves launch options. Ascend needs an update.");
        }

        private static byte[] Write(Dictionary<string, object> root) { return new UTF8Encoding(false).GetBytes(Json().Serialize(root)); }
        private static JavaScriptSerializer Json() { return new JavaScriptSerializer { MaxJsonLength = int.MaxValue }; }
    }

    internal sealed class Switcher
    {
        private readonly IHost host;
        private readonly Action<Step, string, string> progress;     // the step, what is happening, and a second line or null

        // The game saves as soon as its window closes, then spends about 17 seconds on cleanup.
        internal const int CloseSeconds = 12, SettleSeconds = 2, LaunchSeconds = 90, ConfirmSeconds = 90, GapSeconds = 10,
            RetrySeconds = 20, PlayerMinutes = 15, BusyMinutes = 180, LoadSeconds = 60;

        public Switcher(IHost host, Action<Step, string, string> progress) { this.host = host; this.progress = progress; }

        // Returns a message for the player. Throws SwitchException or OperationCanceledException.
        public string Run(Mode mode, CancellationToken cancel)
        {
            RestoreEpicSettings();
            var store = ChooseStore();
            if (host.GameRunning && host.GameAntiCheat() == (mode == Mode.Online))
                return Finish(mode, true, cancel);

            // Work out the settings first, so an unfamiliar file fails before the game is closed.
            byte[] original = store == Store.Epic ? host.ReadEpicSettings() : null, changed = null;
            if (store == Store.Steam)
            {
                if (mode == Mode.Online && EpicSettings.TurnsAntiCheatOff(host.SteamLaunchOptions()))
                    throw new SwitchException("Steam's launch options for Rocket League turn anti-cheat off. Remove -noeac there, then try again.");
            }
            else if (original != null) changed = EpicSettings.ForMode(original, mode);
            else if (mode == Mode.Offline)
                throw new SwitchException("Update Epic Games Launcher, open it once, then try again.");

            CloseGame(cancel);
            if (mode == Mode.Online && host.BakkesModRunning)
            {
                progress(Step.Closing, "Closing BakkesMod", null);
                host.StopBakkesMod();
                if (host.BakkesModRunning) throw new SwitchException("Close BakkesMod, then try again.");
            }
            cancel.ThrowIfCancellationRequested();
            host.PrepareGame(mode);

            bool asked = false;
            held = false;
            try
            {
            try
            {
                if (changed != null)
                {
                    host.WriteJournal(Journal(original, changed));
                    host.WriteEpicSettings(changed);
                }
                asked = true;
                Launch(store, store == Store.Steam ? SteamFiles.LaunchLink(mode) : EpicSettings.LaunchLink, cancel);
            }
            finally { if (changed != null) RestoreEpicSettings(); }

            progress(Step.Checking, "Checking anti-cheat", null);
            bool? antiCheat = null;
            // Anti-cheat's own starter can exit just before the game appears, so allow a short gap.
            var lastSeen = host.Now;
            var confirmBy = host.Now.AddSeconds(ConfirmSeconds);
            WaitFor(PlayerMinutes * 60, cancel, () =>
            {
                // Anti-cheat may need to install or repair itself first, which Windows asks the player about.
                var hold = host.WindowsPromptOpen ? Wait.WindowsPrompt() : host.GameMessageOpen ? Wait.GameMessage() : null;
                if (hold != null) confirmBy = host.Now.AddSeconds(ConfirmSeconds);
                if (hold != null || host.GameRunning) lastSeen = host.Now;
                progress(Step.Checking, hold == null ? "Checking anti-cheat" : hold.Title, hold == null ? null : hold.Detail);
                return (antiCheat = host.GameAntiCheat()) != null || host.Now >= lastSeen.AddSeconds(GapSeconds) || host.Now >= confirmBy;
            });
            if (antiCheat == null && host.GameMessageOpen) throw new SwitchException("Rocket League is still showing a message. Choose OK there, then try again.");
            if (antiCheat == null)
                throw new SwitchException(host.GameRunning
                    ? "Rocket League opened, but Ascend couldn't confirm whether anti-cheat is on."
                    : "Rocket League closed while it was starting. Try again.");
            if (antiCheat != (mode == Mode.Online))
                throw new SwitchException(mode == Mode.Online
                    ? "Rocket League opened with anti-cheat off. Choose Play Online again before you queue."
                    : "Rocket League opened with anti-cheat on, so Ascend won't load. Try Play with Ascend again.");
            }
            catch (OperationCanceledException)
            {
                // A launch the store is still holding has nothing to close yet.
                if (asked && !held) StopLaunch();
                throw;
            }
            cancel.ThrowIfCancellationRequested();
            return Finish(mode, false, cancel);
        }

        private bool held;      // the store was waiting on something when last asked

        private Store ChooseStore()
        {
            var running = host.GameRunning ? host.GameStore : null;
            if (running != null) return running.Value;
            bool epic = host.Installed(Store.Epic), steam = host.Installed(Store.Steam);
            if (!epic && !steam) throw new SwitchException("Rocket League isn't installed in Epic Games or Steam.");
            return steam && (!epic || host.PreferSteam) ? Store.Steam : Store.Epic;
        }

        // Asks the store for the game and waits for it. Signing in, updating or answering a question takes as long
        // as it takes, so the time limit starts over once the store is ready again.
        private void Launch(Store store, string link, CancellationToken cancel)
        {
            progress(Step.Starting, "Starting Rocket League", null);
            var asked = host.Now;
            host.OpenLink(store, link);
            DateTime deadline = host.Now.AddSeconds(LaunchSeconds), nextLook = host.Now, holdEnds = DateTime.MaxValue;
            DateTime? askAgain = null;
            string title = null;
            int asks = 1;
            while (!host.GameRunning)
            {
                cancel.ThrowIfCancellationRequested();
                if (host.Now >= nextLook)
                {
                    nextLook = host.Now.AddSeconds(1);
                    var hold = host.WindowsPromptOpen ? Wait.WindowsPrompt() : host.Waiting(store, asked);
                    if (hold != null && hold.Failure != null) throw new SwitchException(hold.Failure);
                    if (hold != null && hold.Title != title) holdEnds = host.Now.AddMinutes(hold.Working ? BusyMinutes : PlayerMinutes);
                    if (hold != null) { askAgain = null; title = hold.Title; }
                    else if (held) { deadline = host.Now.AddSeconds(LaunchSeconds); askAgain = host.Now.AddSeconds(RetrySeconds); title = null; }
                    held = hold != null;
                    progress(Step.Starting, held ? hold.Title : "Starting Rocket League", held ? hold.Detail : null);
                    if (held && host.Now >= holdEnds)
                        throw new SwitchException("Rocket League didn't start. " + Wait.Name(store) + " was still waiting: " + hold.Title + ".");
                }
                // The store can forget the launch while it signs in or updates.
                if (!held && askAgain != null && host.Now >= askAgain && asks < 4)
                {
                    asks++;
                    askAgain = null;
                    asked = host.Now;
                    host.OpenLink(store, link);
                }
                if (!held && host.Now >= deadline)
                    throw new SwitchException("Rocket League didn't start. Open " + Wait.Name(store) + " and check for a sign-in, update or message.");
                host.Sleep(100);
            }
            held = false;
        }

        // Neither store can be told to forget a launch, so the game is closed as soon as it shows up.
        private void StopLaunch()
        {
            var none = CancellationToken.None;
            if (!WaitFor(LaunchSeconds, none, () => host.GameRunning)) return;
            do
            {
                WaitFor(CloseSeconds, none, () =>
                {
                    if (!host.GameRunning) return true;
                    host.EndGame();
                    if (!host.GameRunning) return true;
                    host.AskGameToClose();      // anti-cheat can refuse the first way
                    return false;
                });
            }
            while (!host.GameRunning && WaitFor(SettleSeconds, none, () => host.GameRunning));
        }

        // Also called when the launcher starts, in case the last switch was interrupted.
        public void RestoreEpicSettings()
        {
            byte[] journal = host.ReadJournal();
            if (journal == null) return;
            byte[] original = null, changed = null;
            try
            {
                var parts = Encoding.ASCII.GetString(journal).Split('\n');
                if (parts.Length == 2) { original = Convert.FromBase64String(parts[0]); changed = Convert.FromBase64String(parts[1]); }
            }
            catch (FormatException) { }
            // The journal is written in full before Epic's file is touched, so a damaged one means nothing changed.
            if (original != null)
            {
                byte[] current = host.ReadEpicSettings();
                byte[] restored = current == null || Same(current, original) ? null
                    : Same(current, changed) ? original : EpicSettings.Undo(current, original);
                if (restored != null) host.WriteEpicSettings(restored);
            }
            host.DeleteJournal();
        }

        public void CloseGame(CancellationToken cancel)
        {
            if (!host.GameRunning) return;
            progress(Step.Closing, "Closing Rocket League", null);
            host.AskGameToClose();
            DateTime? windowClosed = null;
            WaitFor(CloseSeconds, cancel, () =>
            {
                if (!host.GameRunning) return true;
                if (host.GameWindowOpen) { windowClosed = null; return false; }
                if (windowClosed == null) windowClosed = host.Now;
                var settled = host.Now.AddSeconds(-SettleSeconds);
                return windowClosed <= settled && host.LastGameSave <= settled;
            });
            if (host.GameRunning) host.EndGame();
            if (!WaitFor(10, cancel, () => !host.GameRunning))
                throw new SwitchException("Rocket League didn't close. Close it, then try again.");
        }

        private string Finish(Mode mode, bool already, CancellationToken cancel)
        {
            if (mode == Mode.Online) return already ? "Already online with anti-cheat on." : "Ready to play online. Anti-cheat is on.";
            if (!host.BakkesModRunning && !host.StartBakkesMod())
                throw new SwitchException("Rocket League is open with anti-cheat off, but BakkesMod wasn't found. Install or open BakkesMod to use Ascend.");
            // After a Rocket League update BakkesMod can refuse to load until it has one too.
            progress(Step.Checking, "Loading BakkesMod", null);
            WaitFor(LoadSeconds, cancel, () => host.BakkesModLoaded == true || !host.GameRunning || host.BakkesModUnsupported);
            if (!host.GameRunning) throw new SwitchException("Rocket League closed while BakkesMod was loading. Try again.");
            if (host.BakkesModLoaded != true && host.BakkesModUnsupported)
                throw new SwitchException("BakkesMod does not support this Rocket League update yet. Ascend will be available after BakkesMod updates.");
            if (host.BakkesModLoaded == false && host.BakkesModNeedsUpdate)
                throw new SwitchException("BakkesMod needs an update for this version of Rocket League. Open BakkesMod and install it.");
            if (host.BakkesModLoaded == false)
                throw new SwitchException("Rocket League is open, but BakkesMod hasn't loaded. Open it and check for an update or message.");
            return already ? "Already offline with anti-cheat off." : "Ready to train. Anti-cheat is off.";
        }

        private bool WaitFor(int seconds, CancellationToken cancel, Func<bool> done)
        {
            var end = host.Now.AddSeconds(seconds);
            for (;;)
            {
                cancel.ThrowIfCancellationRequested();
                if (done()) return true;
                if (host.Now >= end) return false;
                host.Sleep(100);
            }
        }

        private static byte[] Journal(byte[] original, byte[] changed)
        {
            return Encoding.ASCII.GetBytes(Convert.ToBase64String(original) + "\n" + Convert.ToBase64String(changed));
        }

        private static bool Same(byte[] a, byte[] b)
        {
            return StructuralComparisons.StructuralEqualityComparer.Equals(a, b);
        }
    }
}
