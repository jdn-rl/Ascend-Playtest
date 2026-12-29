// Runs the launcher's switching sequence against a pretend PC, then draws its window for review.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Text;
using System.Threading;
using System.Windows.Forms;

namespace Ascend.Launcher
{
    internal sealed class FakePc : IHost
    {
        public readonly List<string> Log = new List<string>();
        public byte[] Settings = Text("{\n  \"games\": {},\n  \"addons\": {}\n}"), JournalFile;
        public bool Game, WindowStuck, Steam, EpicHasGame = true, SteamHasGame, ChoosesSteam, Loads = true, Prompt, Outdated, Bakkes = true, BakkesInstalled = true, EpicIgnoresLink, NeverLogs, IgnoresOption;
        public double CloseDelay = 1, SaveDelay = 1.4;
        public bool? AntiCheat;
        public byte[] SettingsAtLaunch;
        public Action OnLink = () => { };
        public string Options = "", Link;
        public int Links;
        public Func<double, Wait> Holds = seconds => null;      // what the store is waiting on, by seconds since the last link
        private DateTime linked;
        private DateTime now = new DateTime(2026, 1, 1);
        private DateTime? closing, launch;

        public static byte[] Text(string s) { return Encoding.UTF8.GetBytes(s); }
        public string SettingsText { get { return Encoding.UTF8.GetString(Settings); } }

        public DateTime Now { get { return now; } }
        public void Sleep(int ms)
        {
            now = now.AddMilliseconds(ms);
            if (launch != null && now >= launch)
            {
                launch = null; Game = true; closing = null;
                SettingsAtLaunch = Settings;
                AntiCheat = IgnoresOption || (Link.StartsWith("steam:") ? !Link.EndsWith("/option1")
                    : Settings == null || !Encoding.UTF8.GetString(Settings).Contains("-noeac"));
                Log.Add("started");
            }
        }
        public bool GameRunning { get { return Game; } }
        public bool GameWindowOpen { get { return Game && (WindowStuck || closing == null || now < closing.Value.AddSeconds(CloseDelay)); } }
        public Store? GameStore { get { return Game ? Steam ? Store.Steam : Store.Epic : (Store?)null; } }
        public DateTime LastGameSave { get { return closing != null && now >= closing.Value.AddSeconds(SaveDelay) ? closing.Value.AddSeconds(SaveDelay) : DateTime.MinValue; } }
        public void AskGameToClose() { closing = now; Log.Add("ask"); }
        public void EndGame() { Log.Add(closing == null ? "end" : "end+" + (now - closing.Value).TotalSeconds.ToString("0.0")); Game = false; }
        public void PrepareGame(Mode mode) { Log.Add("prepare" + (Game ? " while open" : "")); }
        public bool? GameAntiCheat() { return Game && !NeverLogs && !GameMessageOpen ? AntiCheat : null; }
        public bool Installed(Store store) { return store == Store.Steam ? SteamHasGame : EpicHasGame; }
        public bool PreferSteam { get { return ChoosesSteam; } }
        public string SteamLaunchOptions() { return Options; }
        public bool WindowsPromptOpen { get { return Prompt; } }
        public double MessageFor;       // how long the game's own message box waits for an answer
        public bool GameMessageOpen { get { return Game && (now - linked).TotalSeconds < MessageFor; } }
        public bool BakkesModNeedsUpdate { get { return Outdated; } }
        public bool BakkesModUnsupported { get { return Unsupported; } }
        public bool Unsupported;
        public Wait Waiting(Store store, DateTime asked) { return Holds((now - linked).TotalSeconds); }
        public bool? BakkesModLoaded { get { return Game && Bakkes && Loads; } }
        public void OpenLink(Store store, string uri)
        {
            Log.Add("link"); Links++; Link = uri; linked = now; Steam = store == Store.Steam;
            OnLink();
            if (!EpicIgnoresLink && Holds(1) == null) launch = now.AddSeconds(2);
        }
        public byte[] ReadEpicSettings() { return Settings; }
        public void WriteEpicSettings(byte[] content) { Settings = content; Log.Add("settings"); }
        public byte[] ReadJournal() { return JournalFile; }
        public void WriteJournal(byte[] content) { JournalFile = content; }
        public void DeleteJournal() { JournalFile = null; }
        public bool BakkesModRunning { get { return Bakkes; } }
        public void StopBakkesMod() { Bakkes = false; Log.Add("bakkes off"); }
        public bool StartBakkesMod() { if (BakkesInstalled) { Bakkes = true; Log.Add("bakkes on"); } return BakkesInstalled; }
    }

    internal static class LauncherTests
    {
        private static int failures;

        private static void Check(bool ok, string what)
        {
            if (!ok) failures++;
            Console.WriteLine((ok ? "ok    " : "FAIL  ") + what);
        }

        private static string Run(FakePc pc, Mode mode, CancellationToken cancel = default(CancellationToken))
        {
            try { return new Switcher(pc, (step, s, detail) => { }).Run(mode, cancel); }
            catch (SwitchException e) { return "error: " + e.Message; }
            catch (OperationCanceledException) { return "cancelled"; }
        }

        private static FakePc Pc(string game)
        {
            return new FakePc { Settings = FakePc.Text("{\"games\":{\"" + EpicSettings.App + "\":" + game + ",\"other\":{\"autoUpdate\":false}}}") };
        }

        [STAThread]
        private static int Main(string[] args)
        {
            var pc = new FakePc { Bakkes = false };
            byte[] original = pc.Settings;
            string result = Run(pc, Mode.Offline);
            Check(result.StartsWith("Ready to train"), "offline from closed");
            Check(Encoding.UTF8.GetString(pc.SettingsAtLaunch).Contains("\"additionalCommands\":\"-noeac\""), "game starts with the option set");
            Check(pc.SettingsText == Encoding.UTF8.GetString(original) && pc.JournalFile == null, "Epic's file is put back exactly");
            Check(pc.Log[pc.Log.Count - 1] == "bakkes on", "BakkesMod opens only after offline is confirmed");

            result = Run(pc, Mode.Online);
            Check(result.StartsWith("Ready to play online") && pc.AntiCheat == true && !pc.Bakkes, "offline to online");
            Check(pc.Log.IndexOf("bakkes off") < pc.Log.LastIndexOf("link"), "BakkesMod closes before the online launch");
            Check(pc.Log.IndexOf("end+3.4") < pc.Log.LastIndexOf("prepare") && pc.Log.LastIndexOf("prepare") < pc.Log.LastIndexOf("link"),
                "Rocket League's settings change only while it is closed");
            Check(pc.Log.Contains("end+3.4"), "game ends 2s after its last save: " + string.Join(", ", pc.Log));
            int steps = pc.Log.Count;
            Check(Run(pc, Mode.Online).StartsWith("Already online") && pc.Log.Count == steps, "online while online does nothing");

            pc = new FakePc { Game = true, AntiCheat = false, Bakkes = false };
            Check(Run(pc, Mode.Offline).StartsWith("Already offline") && pc.Bakkes && !pc.Log.Contains("ask"), "offline while offline only opens BakkesMod");

            pc = new FakePc { Game = true, AntiCheat = true, WindowStuck = true };
            Run(pc, Mode.Offline);
            Check(pc.Log[1] == "end+12.0", "a stuck window ends after 12s: " + pc.Log[1]);

            pc = Pc("{\"additionalCommandsEnabled\":true,\"additionalCommands\":\"-high -nomovie\",\"autoUpdate\":true}");
            original = pc.Settings;
            Run(pc, Mode.Offline);
            Check(Encoding.UTF8.GetString(pc.SettingsAtLaunch).Contains("\"-high -nomovie -noeac\""), "keeps the player's launch options");
            Check(pc.Settings.Length == original.Length && pc.SettingsText.Contains("\"-high -nomovie\""), "and puts them back");

            pc = Pc("{\"additionalCommandsEnabled\":false,\"additionalCommands\":\"-old\"}");
            Run(pc, Mode.Offline);
            Check(Encoding.UTF8.GetString(pc.SettingsAtLaunch).Contains("\"-noeac\"") && pc.SettingsText.Contains("false"), "switched-off options stay off");

            pc = Pc("{\"additionalCommandsEnabled\":true,\"additionalCommands\":\"-high -NoEAC -x\"}");
            Check(Run(pc, Mode.Online).StartsWith("Ready to play online") && Encoding.UTF8.GetString(pc.SettingsAtLaunch).Contains("\"-high -x\"")
                && pc.SettingsText.Contains("-NoEAC"), "online overrides a saved -noeac");

            pc = new FakePc();
            pc.OnLink = () => pc.Settings = FakePc.Text(pc.SettingsText.Replace("\"addons\":{}", "\"addons\":{\"new\":1}"));
            Run(pc, Mode.Offline);
            Check(pc.SettingsText.Contains("\"new\":1") && !pc.SettingsText.Contains("noeac") && !pc.SettingsText.Contains("Sugar"), "keeps what Epic saved during the launch");

            pc = new FakePc { EpicIgnoresLink = true };
            Check(Run(pc, Mode.Offline).Contains("didn't start") && !pc.SettingsText.Contains("noeac"), "a failed launch restores the file");

            pc = new FakePc();
            var cancel = new CancellationTokenSource();
            pc.OnLink = cancel.Cancel;
            Check(Run(pc, Mode.Offline, cancel.Token) == "cancelled" && !pc.SettingsText.Contains("noeac") && pc.JournalFile == null, "cancelling restores the file");
            Check(pc.Log.Contains("started") && !pc.Game, "cancelling after Epic was asked closes the game when it appears");

            // Power loss after the option was written: the next start repairs it.
            pc = new FakePc();
            original = pc.Settings;
            byte[] changed = null, journal = null;
            pc.OnLink = () => { changed = pc.Settings; journal = pc.JournalFile; };
            Run(pc, Mode.Offline);
            pc = new FakePc { Settings = changed, JournalFile = journal };
            new Switcher(pc, (step, s, detail) => { }).RestoreEpicSettings();
            Check(pc.SettingsText == Encoding.UTF8.GetString(original) && pc.JournalFile == null, "an interrupted switch is repaired");
            pc = new FakePc { JournalFile = FakePc.Text("half a jour") };
            new Switcher(pc, (step, s, detail) => { }).RestoreEpicSettings();
            Check(pc.JournalFile == null && pc.SettingsText == Encoding.UTF8.GetString(original), "a damaged journal changes nothing");

            foreach (var bad in new[] { "not json", "[]", "{}", "{\"games\":[]}", "{\"games\":{\"" + EpicSettings.App + "\":3}}", "" })
            {
                pc = new FakePc { Settings = FakePc.Text(bad), Game = true, AntiCheat = true };
                Check(Run(pc, Mode.Offline).Contains("needs an update") && pc.Game && pc.Log.Count == 0, "unfamiliar file stops before closing the game: " + bad);
            }

            pc = new FakePc { IgnoresOption = true, Bakkes = false };
            Check(Run(pc, Mode.Offline).Contains("anti-cheat on") && !pc.Bakkes, "offline that comes up online is reported, BakkesMod stays closed");
            pc = new FakePc { NeverLogs = true };
            Check(Run(pc, Mode.Online).Contains("couldn't confirm"), "an unconfirmed mode is never called ready");
            Check(Run(new FakePc { Settings = null }, Mode.Offline).Contains("Update Epic"), "older Epic launcher, offline");
            Check(Run(new FakePc { Settings = null }, Mode.Online).StartsWith("Ready"), "older Epic launcher, online still works");
            Check(Run(new FakePc { EpicHasGame = false }, Mode.Online).Contains("isn't installed"), "game missing");
            CheckSteam();
            CheckHolds();
            CheckLogs();
            Check(Run(new FakePc { Bakkes = false, BakkesInstalled = false }, Mode.Offline).Contains("BakkesMod wasn't found"), "BakkesMod missing");

            pc = new FakePc { Bakkes = false, Loads = false };
            Check(Run(pc, Mode.Offline).Contains("BakkesMod hasn't loaded") && pc.Game, "BakkesMod that won't load is reported, the game stays open");

            pc = new FakePc { Bakkes = false, Loads = false, Outdated = true };
            Check(Run(pc, Mode.Offline).Contains("BakkesMod needs an update") && pc.Game, "an outdated BakkesMod is named");
            Check(WindowsHost.UpdateWanted("\"update_required\": false}\r\n{\"update_required\": true, \"injector\"") && !WindowsHost.UpdateWanted("\"update_required\": true}\r\n{\"update_required\": false}")
                && !WindowsHost.UpdateWanted(""), "BakkesMod's log: its last check counts");
            pc = new FakePc { Game = true, AntiCheat = false, Loads = false, Unsupported = true };
            var started = pc.Now;
            Check(Run(pc, Mode.Offline).Contains("does not support this Rocket League update") && (pc.Now - started).TotalSeconds < 1 && pc.Game,
                "unsupported Rocket League build is reported without waiting for injection");
            Check(WindowsHost.UnsupportedState("Switching from BOOTING (0) to OUT_OF_DATE_SAFEMODE_ENABLED (4)")
                && !WindowsHost.UnsupportedState("Switching from BOOTING (0) to OUT_OF_DATE_SAFEMODE_ENABLED (4)\nSwitching from OUT_OF_DATE_SAFEMODE_ENABLED (4) to BOOTING (0)")
                && !WindowsHost.UnsupportedState(""), "only the injector's latest state determines compatibility");
            pc = new FakePc { MessageFor = 300 };
            Check(Run(pc, Mode.Offline).StartsWith("Ready to train"), "the game's own message can wait for minutes: " + Run(new FakePc { MessageFor = 300 }, Mode.Offline));
            Check(Run(new FakePc { MessageFor = 1e6 }, Mode.Offline).Contains("still showing a message"), "a message nobody answers is named");

            CheckMatchState();
            Check(Preferences.MenuColor("30 0 1 1 0 5 1 0 0 38 5 0 0 1").ToArgb() == Color.FromArgb(110, 163, 255).ToArgb(), "Menu Color: Blue");
            foreach (var other in new[] { null, "", "nonsense", "9 0 1 1 0 5 1 0 0 38 5 0 0", "30 0 1 1 0 5 1 0 0 38 5 99", "30 0 1 1 0 5 1 0 0 38 5 -1" })
                Check(Preferences.MenuColor(other).ToArgb() == Color.FromArgb(110, 163, 255).ToArgb(), "Menu Color: Blue when unreadable: " + other);
            Check(Preferences.MenuColor("30 0 1 1 0 5 1 0 0 38 5 8").ToArgb() == Color.FromArgb(255, 176, 0).ToArgb(), "Menu Color: Yellow");
            Check(StatsApi.TurnedOn("Port=49123\r\nPacketSendRate=0\r\n") == "Port=49123\r\nPacketSendRate=10\r\n", "turns the match feed on");
            Check(StatsApi.TurnedOn("PacketSendRate=0.000000") == "PacketSendRate=10" && StatsApi.TurnedOn("PacketSendRate=30") == "PacketSendRate=30",
                "and keeps a rate someone chose");
            var bind = Preferences.MenuKeybind("30 0 1 1 0 5 1 0 0 38 5 8");
            Check(bind.Key == 'J' && bind.Button == 0x1, "menu keybind: J and D-pad Up");
            bind = Preferences.MenuKeybind("30 0 1 1 0 5 1 0 0 99 1 8");
            Check(bind.Key == 0xBF && bind.Button == Controllers.Share, "menu keybind: the last key, /, and Share");
            bind = Preferences.MenuKeybind(null);
            Check(bind.Key == (int)Keys.F4 && bind.Button == 0x1, "menu keybind: Ascend's defaults when there are no settings");
            Check(Controllers.FromPlayStation(1u << 8, 0xFFFF) == Controllers.Share && Controllers.FromPlayStation(0, 0) == 0x1
                && Controllers.FromPlayStation(0, 31500) == 0x5 && Controllers.FromPlayStation(0, 18000) == 0x2, "PlayStation: Share and the D-pad");
            double last = -1;
            bool rising = true;
            foreach (Step step in Enum.GetValues(typeof(Step)))
                for (double t = 0; t < 60; t += .5) { double v = LoadingBar.At(step, t); rising &= v >= last && v <= 1; last = v; }
            Check(rising, "the loading bar only moves forward");

            Draw(args[0]);
            CheckUpdates(Path.Combine(args[0], "updates"));
            Console.WriteLine(failures == 0 ? "All launcher tests passed." : failures + " failed.");
            return failures;
        }

        private static FakePc SteamPc() { return new FakePc { EpicHasGame = false, SteamHasGame = true, Settings = null }; }

        private static void CheckSteam()
        {
            var pc = SteamPc();
            Check(Run(pc, Mode.Offline).StartsWith("Ready to train") && pc.Link == "steam://launch/252950/option1" && pc.AntiCheat == false, "Steam: offline picks the entry without anti-cheat");
            Check(!pc.Log.Contains("settings"), "Steam: Epic's settings aren't touched");
            Check(Run(pc, Mode.Online).StartsWith("Ready to play online") && pc.Link == "steam://launch/252950/default" && pc.AntiCheat == true && !pc.Bakkes, "Steam: online picks the normal entry");
            pc = SteamPc();
            pc.Options = "-high -NOEAC"; pc.Game = pc.Steam = true; pc.AntiCheat = false;
            Check(Run(pc, Mode.Online).Contains("-noeac") && pc.Game, "Steam: a saved -noeac stops Play Online before the game closes");
            pc = SteamPc();
            pc.Options = "-noeac";
            Check(Run(pc, Mode.Offline).StartsWith("Ready"), "Steam: and doesn't matter offline");
            pc = new FakePc { SteamHasGame = true };
            Run(pc, Mode.Offline);
            Check(!pc.Steam, "both installed: Epic Games unless the player chose Steam");
            pc = new FakePc { SteamHasGame = true, ChoosesSteam = true };
            Run(pc, Mode.Offline);
            Check(pc.Steam, "both installed: Steam when chosen");
            pc = new FakePc { SteamHasGame = true, Game = true, Steam = true, AntiCheat = true };
            Run(pc, Mode.Offline);
            Check(pc.Steam && pc.Links == 1, "both installed: switching keeps the copy that is open");
            Check(Run(new FakePc { EpicHasGame = false }, Mode.Offline).Contains("isn't installed in Epic Games or Steam"), "installed in neither");
        }

        private static void CheckHolds()
        {
            foreach (var store in new[] { Store.Epic, Store.Steam })
            {
                string name = Wait.Name(store) + ": ";
                Func<FakePc> make = () => store == Store.Steam ? SteamPc() : new FakePc();
                // Ten minutes to sign in, far past the normal limit, and the store then forgets the launch.
                var pc = make();
                pc.Holds = seconds => pc.Links == 1 && seconds < 600 ? Wait.Player("Sign in", "") : null;
                Check(Run(pc, Mode.Offline).StartsWith("Ready") && pc.Links == 2, name + "waits for a sign-in, then asks again");
                // The store carries on by itself.
                pc = make();
                var now = pc.Now;
                pc.Holds = seconds =>
                {
                    if (seconds < 600) return Wait.Busy("Updating Rocket League", "");
                    if (!pc.Game) { pc.Game = true; pc.AntiCheat = false; }
                    return null;
                };
                Check(Run(pc, Mode.Offline).StartsWith("Ready") && pc.Links == 1, name + "waits for an update and doesn't start the game twice");
                pc = make();
                pc.Holds = seconds => Wait.Player("Sign in to somewhere", "");
                string result = Run(pc, Mode.Offline);
                Check(result.Contains("still waiting: Sign in to somewhere") && pc.Links == 1 && (store == Store.Steam || !pc.SettingsText.Contains("noeac")), name + "gives up after a while and restores: " + result);
                pc = make();
                pc.Holds = seconds => seconds > 5 ? Wait.Failed("It broke.") : null;
                pc.EpicIgnoresLink = true;
                Check(Run(pc, Mode.Offline) == "error: It broke.", name + "a failure is reported at once");
                pc = make();
                var cancel = new CancellationTokenSource();
                now = pc.Now;
                pc.Holds = seconds => { if (seconds > 30) cancel.Cancel(); return Wait.Player("Sign in", ""); };
                Check(Run(pc, Mode.Offline, cancel.Token) == "cancelled" && (pc.Now - now).TotalSeconds < 40, name + "cancelling during a sign-in is immediate");
            }
            var slow = new FakePc { EpicIgnoresLink = true };
            slow.Prompt = true;
            slow.OnLink = () => { };
            Check(Run(slow, Mode.Offline).Contains("Windows prompt"), "a Windows prompt is named");
        }

        private static string Epic(string seconds, string what) { return "2026-12-14T06:00:" + seconds + ".000000Z DEBUG x: y.rs:1: Words category=" + what + " app=1"; }

        private static string EpicSays(params string[] lines)
        {
            var log = new EpicLog();
            foreach (string line in lines) log.Read(line, new DateTime(2026, 12, 14, 6, 0, 30, DateTimeKind.Utc));
            var hold = log.Waiting();
            return hold == null ? "" : hold.Failure ?? hold.Title;
        }

        private static string SteamSays(int later, params string[] lines)
        {
            var asked = new DateTime(2026, 12, 14, 6, 0, 30);
            var log = new List<string>();
            foreach (string line in lines) log.Add("[2026-12-14 06:00:" + line.Substring(0, 2) + "] GameAction [AppID 252950, ActionID 4] : LaunchApp " + line.Substring(3));
            var hold = SteamFiles.Waiting(log, asked, asked.AddSeconds(later), 42);
            return hold == null ? "" : hold.Failure ?? hold.Title + (hold.Working ? " " + hold.Detail : "");
        }

        private static void CheckLogs()
        {
            Check(EpicSays(Epic("01", "Auth.Restore.NoToken")) == "Sign in to Epic Games", "Epic log: signed out before the launch");
            Check(EpicSays(Epic("01", "Auth.Restore.NoToken"), Epic("40", "Auth.SignInTokensReceived")) == "", "Epic log: signed in since");
            Check(EpicSays(Epic("10", "DeepLink.LaunchDeferredUpdate")) == "", "Epic log: an earlier launch's update doesn't count");
            Check(EpicSays(Epic("31", "DeepLink.LaunchDeferredUpdate")) == "Updating Rocket League", "Epic log: the launch waits for an update");
            Check(EpicSays(Epic("31", "DeepLink.LaunchDeferredUpdate"), Epic("32", "Download.QueueParkedForDiskSpace")) == "Your drive is full", "Epic log: no room for the update");
            Check(EpicSays(Epic("31", "DeepLink.LaunchDeferredUpdate"), Epic("50", "Launch.GameSpawning")) == "", "Epic log: the update finished");
            Check(EpicSays(Epic("31", "SelfUpdate.Forced.DownloadStarted")) == "Epic Games is updating", "Epic log: Epic updates itself first");
            Check(EpicSays(Epic("31", "Launch.ElevationDeclined")).Contains("choose Yes"), "Epic log: the player refused Windows' prompt");
            Check(EpicSays("", "nonsense", "category=Auth.SignedOut") == "", "Epic log: unreadable lines are ignored");
            Check(SteamSays(20, "31 changed task to DownloadingDepots with \"\"") == "Updating Rocket League 42%", "Steam log: updating, with its progress");
            Check(SteamSays(20, "31 waiting for user response to SynchronizingCloud \"syncfailed\"") == "Steam Cloud didn't sync", "Steam log: a cloud sync question");
            Check(SteamSays(2, "31 waiting for user response to CreatingProcess \"\"") == "", "Steam log: questions Steam answers itself are ignored");
            Check(SteamSays(20, "31 waiting for user response to ShowInterstitials \"\"", "31 continues with user response \"ShowInterstitials\"") == "", "Steam log: an answered question");
            Check(SteamSays(20, "31 failed with AppError_16 with \"\"", "31 changed task to Failed with \"\"").Contains("AppError_16"), "Steam log: a failed launch names the error");
            Check(SteamSays(20, "10 failed with AppError_16 with \"\"") == "", "Steam log: an earlier launch doesn't count");
            Check(SteamSays(20, "31 changed task to Completed with \"\"") == "", "Steam log: launched");
            var since = new DateTime(2026, 12, 14, 6, 0, 0);
            Check(SteamFiles.UpdatingItself(new[] { "[2026-12-14 06:00:05] Downloading update (1,024 of 90,000 KB)..." }, since)
                && !SteamFiles.UpdatingItself(new[] { "[2026-12-14 06:00:05] Installing update...", "[2026-12-14 06:00:09] Verification complete" }, since)
                && !SteamFiles.UpdatingItself(new[] { "[2026-12-13 06:00:05] Installing update..." }, since), "Steam log: Steam updates itself");
            string vdf = "\"Store\"{\"depots\"{\"252950\"\t\t\"x\"}\"other\"{\"252950\"{\"a\"\"1\"}}\"apps\"{\"10\"{\"LaunchOptions\"\t\t\"-noeac\"}\"252950\"\n{\n\"cloud\"{\"b\"\t\"}{\"}\n\"LaunchOptions\"\t\t\"-high \\\"x\\\"\"\n}}}";
            Check(SteamFiles.LaunchOptions(vdf) == "-high \"x\"", "Steam settings: finds Rocket League's launch options: " + SteamFiles.LaunchOptions(vdf));
            Check(SteamFiles.LaunchOptions("") == "" && SteamFiles.LaunchOptions("\"252950\" {") == "", "Steam settings: none, or a damaged file");
            var libraries = SteamFiles.Libraries("\"0\"{\"path\"\t\t\"C:\\\\Games\\\\Steam\"}\"1\"{\"path\" \"D:\\\\SteamLibrary\"}");
            Check(libraries.Count == 2 && libraries[0] == "C:\\Games\\Steam" && libraries[1] == "D:\\SteamLibrary", "Steam settings: every library folder");
        }

        private static string Packet(string name, string id)
        {
            // A player called MatchDestroyed must not end the match.
            return "{\"Event\":\"" + name + "\",\"Data\":\"{\\\"MatchGuid\\\":\\\"" + id
                + "\\\",\\\"Name\\\":\\\"\\\\\\\"Event\\\\\\\":\\\\\\\"MatchDestroyed\\\"}\"}";
        }

        // The launcher as the Ascend app runs it: words in, words out.
#if PLAYTEST
        // Playtest's entry is "Ascend", unless another copy, such as a developer's build, already has that name.
        private static void CheckNames(string menu)
        {
            string name = StartMenu.Name, id = StartMenu.Id, title = StartMenu.Title;
            string own = Path.GetDirectoryName(Application.ExecutablePath), ascend = Path.Combine(menu, "Ascend.lnk"), second = Path.Combine(menu, "Ascend Playtest.lnk");
            var icon = Theme.IconFile(Theme.Picture("Ascend.png"));
            if (Directory.Exists(menu)) Directory.Delete(menu, true);
            Directory.CreateDirectory(menu);
            StartMenu.UseHub(own, menu);
            Check(StartMenu.Name == "Ascend.lnk", "playtest: the entry is called Ascend");
            StartMenu.PublishDesktop(menu, menu, Path.Combine(Environment.SystemDirectory, "cmd.exe"), Color.White, icon);
            StartMenu.UseHub(own, menu);
            Check(StartMenu.Name == "Ascend Playtest.lnk", "playtest: another copy keeps the name Ascend");
            StartMenu.PublishDesktop(menu, menu, Application.ExecutablePath, Color.White, icon);
            File.Delete(ascend);
            StartMenu.UseHub(own, menu);
            using (var picture = Theme.LogoPicture(Theme.Picture("Ascend.png"), 64))
                StartMenu.Publish(menu, menu, Application.ExecutablePath, Color.White, icon, picture, menu);
            Check(File.Exists(ascend) && !File.Exists(second), "playtest: the earlier release's entry is renamed");
            StartMenu.Name = name; StartMenu.Id = id; StartMenu.Title = title;
        }

#endif
        private static void CheckEngine(string folder)
        {
            var place = Path.Combine(folder, "engine");
            if (Directory.Exists(place)) Directory.Delete(place, true);
            Directory.CreateDirectory(place);
            File.WriteAllText(Path.Combine(place, "Ascend Launcher.lnk"), "");
            var pc = new FakePc { Bakkes = false, SteamHasGame = true };
            var said = new StringWriter();
            string name = StartMenu.Name, id = StartMenu.Id, title = StartMenu.Title;
            var accent = Theme.Accent;
            var before = SynchronizationContext.Current;
            using (var engine = new Engine(pc, new WaitingReader(), said) { Icons = place, Desktop = place, Programs = place,
                Updates = new Updater("", "", new Version(0, 1), place) })
            {
                StartMenu.UseHub();
                engine.Begin();
                Pump(() => said.ToString().Contains("mode\tclosed\n"));
                engine.Do("offline");
                Pump(() => said.ToString().Contains("mode\toffline\n"));
                engine.Do("online");
                Pump(() => said.ToString().Contains("mode\tonline\n"));
                string all = said.ToString();
                Check(all.StartsWith("stores\t1\t1\n"), "engine: says which stores have the game");
                Check(all.Contains("switching\toffline\nstep\t") && all.Contains("done\tReady to train"), "engine: switches offline when asked");
                Check(all.Contains("switching\tonline\n") && all.Contains("done\tReady to play online"), "engine: and online");
                pc.EpicIgnoresLink = true;
                pc.Game = false;
                engine.Do("offline");
                Pump(() => said.ToString().Contains("failed\t"));
                Check(said.ToString().Contains("failed\tRocket League didn't start."), "engine: passes on what went wrong");
                engine.Do("color\t6EA3FF");
                engine.Do("shortcuts\t" + Application.ExecutablePath);
                Check(File.Exists(Path.Combine(place, StartMenu.Name)) && Directory.GetFiles(place, "*.lnk").Length == 1, "engine: one Ascend shortcut replaces the launcher's");
                Check(said.ToString().Contains("icon\t" + Path.Combine(place, "Ascend-6EA3FF.ico")) && said.ToString().Contains("desktop\t1"), "engine: says where the icon is");
            }
            Microsoft.Win32.Registry.CurrentUser.DeleteSubKeyTree(@"Software\Classes\AppUserModelId\" + StartMenu.Id, false);
            SynchronizationContext.SetSynchronizationContext(before);
            StartMenu.Name = name; StartMenu.Id = id; StartMenu.Title = title;
            Theme.Accent = accent;
        }

        private sealed class WaitingReader : TextReader { public override string ReadLine() { Thread.Sleep(Timeout.Infinite); return null; } }

        private static void Pump(Func<bool> done)
        {
            for (var end = DateTime.UtcNow.AddSeconds(10); !done() && DateTime.UtcNow < end; Thread.Sleep(5)) Application.DoEvents();
        }

        private static void CheckMatchState()
        {
            var t = new DateTime(2026, 1, 1);
            var state = new MatchState(t);
            Check(!state.InMenu(t.AddSeconds(1)) && state.InMenu(t.AddSeconds(3)), "button: main menu, after a moment to rule out a match");
            state.Receive(Packet("UpdateState", "ABC"), t.AddSeconds(4));
            Check(!state.InMenu(t.AddSeconds(4)) && !state.InMenu(t.AddSeconds(60)), "button: hidden for a whole online match, even with no updates");
            state.Receive(Packet("MatchPaused", "ABC"), t.AddSeconds(61));
            Check(!state.InMenu(t.AddSeconds(62)), "button: hidden in an online match's pause menu");
            state.Receive(Packet("MatchDestroyed", "ABC"), t.AddSeconds(70));
            Check(state.InMenu(t.AddSeconds(70)), "button: back once the match is gone");
            state.Receive(Packet("UpdateState", "") + Packet("UpdateState", ""), t.AddSeconds(80));
            Check(!state.InMenu(t.AddSeconds(80)), "button: hidden while driving in freeplay");
            state.Receive(Packet("MatchPaused", ""), t.AddSeconds(81));
            Check(state.InMenu(t.AddSeconds(81)), "button: shown in the freeplay pause menu");
            state.Receive(Packet("MatchUnpaused", ""), t.AddSeconds(82));
            Check(!state.InMenu(t.AddSeconds(82)), "button: hidden after resuming");

            // Network reads can split a packet anywhere.
            var ended = new List<string>();
            var counted = new MatchState(t);
            counted.Ended += ended.Add;
            counted.Receive(Packet("MatchEnded", "") + Packet("GoalScored", "ABC") + Packet("MatchEnded", "ABC"), t);
            Check(ended.Count == 1 && ended[0] == "ABC", "match count: only the end of an online match");
            bool seen = true;
            string whole = Packet("MatchCreated", "ABC");
            for (int cut = 1; cut < whole.Length; cut++)
            {
                state = new MatchState(t);
                state.Receive(whole.Substring(0, cut), t);
                state.Receive(whole.Substring(cut), t);
                seen &= !state.InMenu(t.AddSeconds(30));
            }
            Check(seen, "button: a match is seen however its packet is split");

            var log = new GameLog();
            Check(!log.Ready(t), "button: hidden before Launch.log confirms passing StartMenu");
            log.ReceiveLine("[0008.01] Log: LoadMap: MENU_Main_p", t.AddSeconds(1));
            log.ReceiveLine("[0008.73] Log: ########### Finished loading level: 0.72s", t.AddSeconds(2));
            log.ReceiveLine("[0013.25] AuthEpicVerbose: [GFx] Epic login changed. m_uiState:StartMenu bPromptParentalConsent:false", t.AddSeconds(3));
            Check(!log.Ready(t.AddSeconds(4)), "button: hidden on Press Any Button screen");
            log.ReceiveLine("[0019.64] AuthEpicVerbose: [GFx] Epic login changed. m_uiState:MainMenu bPromptParentalConsent:false", t.AddSeconds(5));
            Check(log.Ready(t.AddSeconds(5)), "button: shown once past Press Any Button");
            log.ReceiveLine("[0029.83] DevNet: Browse: woods_p?Game=TAGame.GameInfo_Soccar_TA?GameTags=Freeplay", t.AddSeconds(6));
            Check(!log.Ready(t.AddSeconds(6)), "button: hidden during loading screen");
            log.OnStatsPacket(false, t.AddSeconds(7));
            Check(log.Ready(t.AddSeconds(7)), "button: StatsAPI packet clears loading if Finished loading level was buffered");
            log.OnStatsPacket(true, t.AddSeconds(8));
            Check(!log.Ready(t.AddSeconds(8.5)), "button: hidden briefly while leaving match back to menu");
            log.ReceiveLine("[0040.00] Log: LoadMap: MENU_Main_p?closed", t.AddSeconds(9));
            Check(!log.Ready(t.AddSeconds(9.2)), "button: hidden while loading back to main menu");
            log.ReceiveLine("[0040.70] Log: ########### Finished loading level: 0.70s", t.AddSeconds(10));
            Check(log.Ready(t.AddSeconds(10)), "button: shown again after main menu finishes loading");
            log.Reset();
            log.ReceiveLine("[0020.00] RankedReconnect: LocalPlayer_TA_0.CheckForRankedReconnect() bOpenedStartMenu=(True) IsMenuLevel=(True)", t.AddSeconds(11));
            Check(log.Ready(t.AddSeconds(11)), "button: bOpenedStartMenu=(True) also marks past StartMenu");
        }

        // Feeds the updater from a folder, signed with a key made for the test.
        private static void CheckUpdates(string root)
        {
            if (Directory.Exists(root)) Directory.Delete(root, true);
            string feed = Path.Combine(root, "feed"), saved = Path.Combine(root, "saved");
            Directory.CreateDirectory(feed);
            using (var ours = new System.Security.Cryptography.RSACryptoServiceProvider(2048) { PersistKeyInCsp = false })
            using (var theirs = new System.Security.Cryptography.RSACryptoServiceProvider(2048) { PersistKeyInCsp = false })
            {
                string address = new Uri(feed + "\\").AbsoluteUri, key = ours.ToXmlString(false);
                byte[] setup = Encoding.ASCII.GetBytes(new string('x', 300000));
                string installer = Path.Combine(feed, "Ascend-0.7.0-Setup.exe");
                string hash = BitConverter.ToString(System.Security.Cryptography.SHA256.Create().ComputeHash(setup)).Replace("-", "").ToLowerInvariant();
                Action<string, string, System.Security.Cryptography.RSACryptoServiceProvider> publish = (version, file, signer) =>
                {
                    string text = Release.Heading + "\nversion=" + version + "\nfile=" + file + "\nsize=" + setup.Length + "\nsha256=" + hash + "\nnotes=New lessons\n";
                    string signature = Convert.ToBase64String(signer.SignData(Encoding.UTF8.GetBytes(text), new System.Security.Cryptography.SHA256CryptoServiceProvider()));
                    File.WriteAllText(Path.Combine(feed, "update.txt"), text + "signature=" + signature + "\n");
                };
                Func<string, Updater> from = installed => new Updater(address, key, new Version(installed), saved);
                Func<Func<object>, string> attempt = action =>
                {
                    try { var got = action(); return got == null ? "nothing" : "ok"; }
                    catch (SwitchException e) { return e.Message; }
                };
                string refused = Release.Untrusted().Message;

                File.WriteAllBytes(installer, setup);
                publish("0.7.0", "Ascend-0.7.0-Setup.exe", ours);
                var found = from("0.6.37.0").Look();
                Check(found != null && found.Version == new Version(0, 7, 0) && found.Notes == "New lessons", "update: a newer signed version is found");
                Check(from("0.7.0.0").Look() == null && from("0.8.0.0").Look() == null, "update: the same or an older version is never offered");
                Check(!new Updater("", key, new Version(0, 1), saved).Enabled && new Updater("", key, new Version(0, 1), saved).Look() == null, "update: nothing is looked up without a download page");

                int seen = 0;
                string path = from("0.6.37.0").Download(found, percent => seen = percent, CancellationToken.None);
                Check(seen == 100 && File.ReadAllBytes(path).Length == setup.Length && Directory.GetFiles(saved).Length == 1, "update: downloads the whole installer");

                publish("0.7.0", "Ascend-0.7.0-Setup.exe", theirs);
                Check(attempt(() => from("0.6.37.0").Look()) == refused, "update: another key's signature is refused");
                publish("0.7.0", "Ascend-0.7.0-Setup.exe", ours);
                string signed = File.ReadAllText(Path.Combine(feed, "update.txt"));
                File.WriteAllText(Path.Combine(feed, "update.txt"), signed.Replace("version=0.7.0", "version=0.9.0"));
                Check(attempt(() => from("0.6.37.0").Look()) == refused, "update: a changed description is refused");
                publish("0.7.0", "Ascend-0.7.0-Setup.exe", ours);
                Func<FakePc, string> press = pc =>
                {
                    string started = null;
                    using (var form = new LauncherForm(pc, false) { Updates = from("0.6.37.0"), RunSetup = (file, arguments) => started = Path.GetFileName(file) + " " + arguments, Remember = version => { } })
                    {
                        form.ShowInTaskbar = false;
                        form.Show();
                        form.Location = new Point(-4000, -4000);
                        form.InstallUpdate();
                        for (int i = 0; i < 200 && !form.IsDisposed && (started == null || form.Visible); i++) { Application.DoEvents(); Thread.Sleep(20); }
                        for (int i = 0; i < 5; i++) { Application.DoEvents(); Thread.Sleep(20); }
                        return (form.IsDisposed ? "closed " : "open ") + started;
                    }
                };
                var training = new FakePc { Game = true, AntiCheat = false };
                Check(press(training) == "closed Ascend-0.7.0-Setup.exe --update --then=offline" && !training.Game, "update: one press downloads, closes the game, starts Setup and leaves, to come back in training");
                Check(press(new FakePc { Game = true, AntiCheat = true }).EndsWith("--then=online"), "update: comes back online if that's where the player was");
                Check(press(new FakePc()) == "closed Ascend-0.7.0-Setup.exe --update", "update: with the game closed, the game stays closed");
                // The Ascend app's engine offers the same update and installs it on request.
                var before = SynchronizationContext.Current;
                string started2 = null, remembered = null;
                var said = new StringWriter();
                var playing = new FakePc { Game = true, AntiCheat = false };
                using (var engine = new Engine(playing, new WaitingReader(), said) { Icons = root, Desktop = root, Programs = root,
                    Updates = from("0.6.37.0"), RunSetup = (file, arguments) => started2 = Path.GetFileName(file) + " " + arguments, Remember = version => remembered = version })
                {
                    engine.Begin();
                    Pump(() => said.ToString().Contains("update\t0.7.0\n"));
                    Check(remembered == "0.7.0" && said.ToString().Contains("update\t0.7.0\n"), "engine: says a newer version is out, and tells the game's menu");
                    engine.Do("update");
                    Pump(() => said.ToString().Contains("done\t"));
                    Check(said.ToString().Contains("switching\tupdate\n") && said.ToString().Contains("done\tInstalling the update.")
                        && started2 == "Ascend-0.7.0-Setup.exe --update --then=offline" && !playing.Game, "engine: installs the update when asked");
                }
                SynchronizationContext.SetSynchronizationContext(before);
                File.WriteAllText(Path.Combine(feed, "update.txt"), "<html>Not found</html>");
                Check(attempt(() => from("0.6.37.0").Look()) == refused, "update: a web page in place of the description is refused");
                publish("0.7.0", "..\\evil.exe", ours);
                Check(attempt(() => from("0.6.37.0").Look()) == refused, "update: a file name can't leave the folder");

                Directory.Delete(saved, true);
                setup[1000] ^= 1;
                File.WriteAllBytes(installer, setup);
                Check(attempt(() => from("0.6.37.0").Download(found, percent => { }, CancellationToken.None)) == refused
                    && Directory.GetFiles(saved).Length == 0, "update: an installer that was changed is refused and deleted");
                File.Delete(installer);
                Check(attempt(() => from("0.6.37.0").Download(found, percent => { }, CancellationToken.None)).StartsWith("Couldn't reach"), "update: a missing installer says so");
            }
        }

        private static void Draw(string folder)
        {
            Directory.CreateDirectory(folder);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            using (var form = new LauncherForm(new FakePc(), false))
            {
                form.ShowInTaskbar = false;
                form.Show();
                Check(Screen.PrimaryScreen.WorkingArea.Contains(form.Bounds) && form.Right > Screen.PrimaryScreen.WorkingArea.Right - 30
                    && form.Bottom > Screen.PrimaryScreen.WorkingArea.Bottom - 30, "window: opens at the bottom right");
                form.Location = new Point(-4000, -4000);
                form.SetCurrent(true);
                Save(form, folder, "ready.png");
                form.SetCurrent(false);      // the longer description shares its row with "Now playing"
                Save(form, folder, "ready-offline.png");
                form.SetCurrent(true);
                form.ShowStatus("Rocket League didn't start. Open Epic Games and check for a sign-in, update or message.", true);
                Save(form, folder, "error.png");
                form.ShowSettings(true);
                Save(form, folder, "settings.png");
                form.Hide();
                form.Reveal();
                form.Location = new Point(-4000, -4000);
                Check(!form.ShowingSettings, "window: reopening always returns to the launch page");
                form.ShowSettings(true);
                var formDesktop = Path.Combine(folder, "form-desktop");
                var formIcons = Path.Combine(folder, "form-icons");
                if (Directory.Exists(formDesktop)) Directory.Delete(formDesktop, true);
                if (Directory.Exists(formIcons)) Directory.Delete(formIcons, true);
                form.DesktopFolder = formDesktop;
                form.IconDirectory = formIcons;
                form.DesktopShortcutButton.PerformClick();
                Check(File.Exists(Path.Combine(formDesktop, StartMenu.Name)), "settings: Create desktop shortcut button writes the shortcut");
                Save(form, folder, "settings-shortcut.png");
            }
            var newest = new Release { Version = new Version(0, 6, 99), File = "Ascend-0.6.99-Setup.exe" };
            using (var form = new LauncherForm(new FakePc(), false))
            {
                string remembered = null;
                form.Remember = version => remembered = version;
                form.ShowInTaskbar = false;
                form.Show();
                form.Location = new Point(-4000, -4000);
                Check(!form.UpdateButton.Visible, "update: no button until there is something to install");
                form.OfferUpdate(newest);
                Check(form.UpdateButton.Visible && form.UpdateButton.Text == "Update to 0.6.99" && remembered == "0.6.99", "update: the button names the version, and Ascend's menu hears about it");
                Save(form, folder, "update.png");
                form.OfferUpdate(null);
                Check(!form.UpdateButton.Visible && remembered == null, "update: the button goes once there is nothing newer");
            }
            using (var both = new LauncherForm(new FakePc { SteamHasGame = true }, false))
            {
                both.ShowInTaskbar = false;
                both.Show();
                both.Location = new Point(-4000, -4000);
                int mainHeight = both.ClientSize.Height;
                both.ShowSettings(true);
                Check(both.ClientSize.Height > mainHeight, "settings: grows cleanly when both Epic and Steam are installed");
                both.ShowStatus("Desktop shortcut created.", false);
                Save(both, folder, "settings-both.png");
                both.ShowSettings(false);
                Check(both.ClientSize.Height == mainHeight, "settings: restores main height when closed");
            }
            Theme.Accent = Preferences.MenuColor("30 0 1 1 0 5 1 0 0 38 5 1");
            using (var card = new SwitchCard(Theme.Picture("Ascend.png"), 1, () => { }))
            {
                card.Begin("Checking anti-cheat");
                Check(Screen.PrimaryScreen.WorkingArea.Contains(card.Bounds), "card: opens on the main screen");
                card.Location = new Point(-4000, -4000);
                card.ShowProgress(.6);
                Save(card, folder, "card.png");
                card.Say("Updating Rocket League", Wait.Continues);
                Save(card, folder, "card-longest.png");
                card.Say(Wait.GameMessage().Title, Wait.GameMessage().Detail);
                Save(card, folder, "card-message.png");
                card.End();
            }
            foreach (int side in new[] { 16, 24, 32, 48 })
                using (var icon = Theme.LogoIcon(Theme.Picture("Ascend.png"), side))
                using (var picture = icon.ToBitmap())
                {
                    Check(picture.Width == side && picture.GetPixel(0, 0).A == 0 && picture.GetPixel(side - 1, side - 1).A == 0, "tray icon: no background at " + side);
                    picture.Save(Path.Combine(folder, "tray" + side + ".png"));
                }
            // The Start menu entry, written beside the tests instead of into Windows.
            var menu = Path.Combine(folder, "start-menu");
            var desktop = Path.Combine(folder, "desktop");
            if (Directory.Exists(menu)) Directory.Delete(menu, true);
            if (Directory.Exists(desktop)) Directory.Delete(desktop, true);
            var wanted = Theme.Accent;
            foreach (var color in new[] { Color.FromArgb(255, 176, 0), Preferences.MenuColor((string)null) })
            {
                Theme.Accent = color;
                using (var picture = Theme.LogoPicture(Theme.Picture("Ascend.png"), 64))
                    StartMenu.Publish(menu, menu, Application.ExecutablePath, color, Theme.IconFile(Theme.Picture("Ascend.png")), picture, desktop);
            }
            Check(File.Exists(Path.Combine(menu, "Ascend Launcher.lnk")), "start menu: a shortcut named Ascend Launcher");
            Check(!File.Exists(Path.Combine(desktop, "Ascend Launcher.lnk")), "desktop: Publish alone does not create a desktop shortcut");
            StartMenu.PublishDesktop(desktop, menu, Application.ExecutablePath, Color.FromArgb(255, 176, 0), Theme.IconFile(Theme.Picture("Ascend.png")));
            Check(File.Exists(Path.Combine(desktop, "Ascend Launcher.lnk")), "desktop: PublishDesktop creates Ascend Launcher.lnk");
            using (var picture = Theme.LogoPicture(Theme.Picture("Ascend.png"), 64))
                StartMenu.Publish(menu, menu, Application.ExecutablePath, Preferences.MenuColor((string)null), Theme.IconFile(Theme.Picture("Ascend.png")), picture, desktop);
            var icons = Directory.GetFiles(menu, "*.ico");
            Check(icons.Length == 1 && icons[0].EndsWith("Ascend-6EA3FF.ico") && Directory.GetFiles(menu, "*.png").Length == 1, "start menu: one icon, in the latest color");
            File.WriteAllBytes(Path.Combine(folder, "Ascend.ico"), Theme.IconFile(Theme.Picture("Ascend.png")));
            Theme.Accent = wanted;
#if PLAYTEST
            CheckNames(Path.Combine(folder, "names"));
#endif
            CheckEngine(folder);
            foreach (float unit in new[] { 1f, 2f })
                using (var picture = MatchCard.Picture("18 new replays", "Close Rocket League soon to save them all.", .6, unit))
                {
                    Check(picture.GetPixel(0, picture.Height - 1).A == 0 && picture.GetPixel(picture.Width / 2, picture.Height / 2).A == 255, "match card: its bottom left corner is cut off");
                    picture.Save(Path.Combine(folder, "match-card-" + unit + ".png"));
                }
            int switches = 0;
            using (var button = new InGameButton(Theme.Picture("Ascend.png"), () => switches++))
            {
                var now = DateTime.UtcNow;
                var game = new Rectangle(-4000, -4000, 1920, 1080);
                button.Show();
                button.Place(game);
                Save(button, folder, "logo.png");
                // Holds a button for a while, the way the timer would see it.
                Action<double, bool, bool> hold = (seconds, keybind, play) =>
                {
                    for (var end = now.AddSeconds(seconds); now < end; now = now.AddSeconds(.033)) button.Advance(now, keybind, play);
                };
                hold(1, true, true);
                Check(!button.Open && switches == 0, "logo: buttons already held when it appears do nothing");
                hold(.1, false, false); hold(.16, true, false);
                Check(!button.Open && button.OpenIndicator == 0, "logo: a quick press of the menu keybind shows no hold trace");
                hold(.18, true, false);
                Check(!button.Open && button.OpenIndicator > .2 && button.OpenIndicator < .8, "logo: holding past the tap delay traces around the square");
                Save(button, folder, "logo-open-hold.png");
                hold(.1, false, false); hold(.55, true, true);
                Check(button.Open && button.OpenIndicator == 0, "logo: holding the menu keybind opens it");
                hold(2, true, true);
                Check(switches == 0, "logo: the hold that opened it never switches");
                hold(.1, false, false); hold(.6, false, true);
                Check(button.Holding > .4 && button.Holding < .8, "logo: Play with Ascend fills while held");
                button.Place(game);
                Save(button, folder, "logo-holding.png");
                hold(.1, false, false);
                Check(button.Holding == 0 && switches == 0 && button.Open, "logo: letting go early cancels");
                Action<double, bool> idle = (seconds, hovering) =>
                {
                    for (var end = now.AddSeconds(seconds); now < end; now = now.AddSeconds(.033)) button.Advance(now, false, false, hovering);
                };
                idle(5, true);
                Check(button.Open, "logo: stays open while the pointer is on it");
                idle(.05, false);
                Check(!button.Open, "logo: moving the pointer off the overlay collapses it");
                button.Advance(now, false, false, true);
                Check(button.Open, "logo: hovering over it opens it");
                idle(.05, false);
                Check(!button.Open, "logo: closes immediately after moving away");
                button.Place(game);
                Check(button.Width == 72 && button.Height == 67 && game.Right - button.Right == 50, "logo: the minimized HUD's size, just outside the banner: " + button.Bounds);
                button.NoteInput(true, false);
                button.Toggle(now); button.Place(game);
                Save(button, folder, "logo-pad.png");
                int withPad = button.Width;
                button.NoteInput(false, true); button.Place(game);
                Save(button, folder, "logo-keyboard.png");
                Check(button.Width < withPad, "logo: the controller button goes away with keyboard or mouse");
                button.Toggle(now);
                hold(.5, true, false); hold(.1, false, false); hold(1.2, true, true);
                Check(switches == 1, "logo: a full hold switches once, even when the menu button is Share too");
                Check(!button.Open, "logo: collapsed before testing hold-to-open-and-switch");
                hold(.1, false, false);
                hold(.4, false, true);
                Check(button.Open && button.Holding > .3 && button.Holding < .5 && switches == 1,
                    "logo: holding down before it expands opens it and keeps counting the hold");
                hold(.7, false, true);
                Check(switches == 2 && !button.Open, "logo: finishing that hold switches to offline without releasing");
            }
        }

        private static void Save(Form form, string folder, string name)
        {
            Application.DoEvents();
            using (var picture = new Bitmap(form.Width, form.Height, System.Drawing.Imaging.PixelFormat.Format32bppRgb))   // GDI text needs an opaque picture
            {
                form.DrawToBitmap(picture, new Rectangle(Point.Empty, form.Size));
                picture.Save(Path.Combine(folder, name));
            }
        }
    }
}
