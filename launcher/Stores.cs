// Epic Games and Steam: how each one starts Rocket League, and what it is waiting for when the game doesn't appear.
// Both write down every step of a launch in their own logs. Nothing here reads or changes sign-in details.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text.RegularExpressions;

namespace Ascend.Launcher
{
    internal enum Store { Epic, Steam }

    // Something other than loading that keeps the game from starting.
    internal sealed class Wait
    {
        public readonly string Title, Detail;       // two short lines on the loading card
        public readonly bool Working;               // true while the store is busy; false when it needs the player
        public readonly string Failure;             // set when waiting longer can't help

        private Wait(string title, string detail, bool working, string failure) { Title = title; Detail = detail; Working = working; Failure = failure; }
        public static Wait Player(string title, string detail) { return new Wait(title, detail, false, null); }
        public static Wait Busy(string title, string detail) { return new Wait(title, detail, true, null); }
        public static Wait Failed(string failure) { return new Wait(null, null, false, failure); }

        public const string Continues = "This continues on its own";
        public static Wait WindowsPrompt() { return Player("Answer the Windows prompt", "Choose Yes to let it continue"); }
        public static Wait GameMessage() { return Player("Rocket League is waiting", "Choose OK in its message"); }
        public static Wait Check(Store store) { return Player("Check " + Name(store), "It's showing a message"); }
        public static string Name(Store store) { return store == Store.Steam ? "Steam" : "Epic Games"; }
    }

    // Follows Epic's log from the start of its session, so being signed out earlier still counts.
    internal sealed class EpicLog
    {
        private static readonly Regex line = new Regex(@"^(\S+Z)\s.*?\bcategory=([A-Za-z.]+)", RegexOptions.Compiled);
        private bool signedOut, updatingEpic, updatingGame, full, failed, declined;

        public void Read(string text, DateTime askedUtc)
        {
            var match = line.Match(text);
            if (!match.Success) return;
            DateTime when;
            if (!DateTime.TryParse(match.Groups[1].Value, CultureInfo.InvariantCulture,
                DateTimeStyles.AdjustToUniversal | DateTimeStyles.AssumeUniversal, out when)) return;
            bool ours = when >= askedUtc;
            string what = match.Groups[2].Value;
            switch (what)
            {
                case "Auth.Restore.NoToken": case "Auth.SignInSurfaceShown": case "Auth.SignedOut": case "DeepLink.SignInRequired":
                case "Auth.Restore.CredentialRejected": case "Update.CheckWaitingForAuth":
                    signedOut = true; break;
                case "Auth.Restore.Succeeded": case "Auth.SignInTokensReceived": case "Auth.Token.ExchangeSucceeded":
                    signedOut = false; break;
                case "SelfUpdate.Forced.HeldForDownload": case "SelfUpdate.Forced.DownloadStarted": case "SelfUpdate.Forced.BundleDownloading":
                case "SelfUpdate.Forced.InstallStarted": case "SelfUpdate.InstallStarted":
                    updatingEpic = true; break;
                case "SelfUpdate.Forced.AlreadyCurrent": case "SelfUpdate.Forced.Skipped": case "SelfUpdate.Forced.DownloadFailed":
                case "SelfUpdate.Forced.InstallFailed": case "SelfUpdate.Forced.InstallHoldReleased": case "SelfUpdate.InstallFailed":
                    updatingEpic = false; break;
                case "DeepLink.LaunchDeferredUpdate": case "Launch.UpdateRequired": if (ours) updatingGame = true; break;
                case "Download.DriveFullLeftPaused": case "Download.QueueParkedForDiskSpace": if (ours) full = true; break;
                case "Download.QueueDiskSpaceWaitEnded": full = false; break;
                case "Download.OperationFailed": case "DeepLink.DeferredLaunchFailed": case "DeepLink.DeferredLaunchRefused":
                case "DeepLink.DeferredLaunchExpired": case "Launch.SpawnFailed": case "Launch.InstallTreeIncomplete":
                    if (ours) failed = true; break;
                case "Launch.ElevationDeclined": if (ours) declined = true; break;
                case "Launch.GameSpawning":
                    signedOut = updatingEpic = updatingGame = full = failed = declined = false; break;
            }
        }

        public Wait Waiting()
        {
            if (declined) return Wait.Failed("Windows was told not to let Rocket League start. Try again and choose Yes.");
            if (updatingEpic) return Wait.Busy("Epic Games is updating", Wait.Continues);
            if (signedOut) return Wait.Player("Sign in to Epic Games", Wait.Continues);
            if (full) return Wait.Player("Your drive is full", "Free some space to update");
            if (failed) return Wait.Check(Store.Epic);
            if (updatingGame) return Wait.Busy("Updating Rocket League", Wait.Continues);
            return null;
        }
    }

    internal static class SteamFiles
    {
        public const string App = "252950";
        // Steam lists Rocket League twice: "default" starts with anti-cheat, "option1" is
        // "Rocket League with Anti-Cheat Disabled". Naming one skips Steam's own question.
        public static string LaunchLink(Mode mode) { return "steam://launch/" + App + (mode == Mode.Offline ? "/option1" : "/default"); }

        private static readonly Regex step = new Regex(
            @"^\[([^\]]+)\] GameAction \[AppID " + App + @", ActionID \d+\] : LaunchApp (changed task to|waiting for user response to|continues with user response|failed with) ""?(\w+)",
            RegexOptions.Compiled);

        // The last thing Steam said about this launch. Steam answers some of its own questions within a moment,
        // so only one that stays open needs the player.
        public static Wait Waiting(IEnumerable<string> log, DateTime asked, DateTime now, int percent)
        {
            string kind = null, what = null;
            DateTime when = DateTime.MinValue;
            foreach (string text in log)
            {
                var match = step.Match(text);
                DateTime time;
                if (!match.Success || !DateTime.TryParseExact(match.Groups[1].Value, "yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture,
                    DateTimeStyles.None, out time) || time < asked.AddSeconds(-1)) continue;
                if (match.Groups[3].Value == "Failed" && kind == "failed with") continue;       // keeps the error's name
                kind = match.Groups[2].Value; what = match.Groups[3].Value; when = time;
            }
            if (kind == null || what == "Completed") return null;
            if (kind == "failed with")
                return Wait.Failed("Steam couldn't start Rocket League (" + what + "). Open Steam, start it once there, then try again.");
            if (what == "Failed") return Wait.Failed("Steam couldn't start Rocket League. Open Steam, start it once there, then try again.");
            if (kind.StartsWith("waiting"))
            {
                if (now < when.AddSeconds(3)) return null;
                if (what == "SynchronizingCloud") return Wait.Player("Steam Cloud didn't sync", "Choose what to do in Steam");
                if (what == "ShowEula") return Wait.Player("Steam has an agreement", "Accept it to continue");
                if (what == "ShowLaunchOption") return Wait.Player("Steam is asking how to play", "Choose a launch option");
                return Wait.Check(Store.Steam);
            }
            if (what == "DownloadingDepots" || what == "VerifyingFiles" || what == "UpdatingAppInfo")
                return Wait.Busy("Updating Rocket League", percent > 0 && percent < 100 ? percent + "%" : Wait.Continues);
            return null;
        }

        // Steam's own updater runs before anything else in Steam.
        public static bool UpdatingItself(IEnumerable<string> log, DateTime since)
        {
            bool updating = false;
            foreach (string text in log)
            {
                DateTime time;
                if (text.Length < 22 || text[0] != '[' || !DateTime.TryParseExact(text.Substring(1, 19), "yyyy-MM-dd HH:mm:ss",
                    CultureInfo.InvariantCulture, DateTimeStyles.None, out time) || time < since) continue;
                string what = text.Substring(21).Trim();
                if (what.StartsWith("Downloading update") || what.StartsWith("Installing update") || what.StartsWith("Extracting package")) updating = true;
                else if (what.StartsWith("Verification complete") || what.StartsWith("Nothing to do") || what.StartsWith("Update complete")) updating = false;
            }
            return updating;
        }

        // Each library folder Steam knows about.
        public static List<string> Libraries(string vdf)
        {
            var found = new List<string>();
            foreach (Match match in Regex.Matches(vdf, "\"path\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\"", RegexOptions.IgnoreCase)) found.Add(Unescape(match.Groups[1].Value));
            return found;
        }

        public static string Value(string vdf, string key)
        {
            var match = Regex.Match(vdf, "\"" + Regex.Escape(key) + "\"\\s+\"((?:[^\"\\\\]|\\\\.)*)\"", RegexOptions.IgnoreCase);
            return match.Success ? Unescape(match.Groups[1].Value) : null;
        }

        // The launch options saved for Rocket League in one Steam account's settings. Empty when there are none.
        public static string LaunchOptions(string vdf)
        {
            // The app's number also names blocks elsewhere in the file, so check each one.
            foreach (Match match in Regex.Matches(vdf, "\"" + App + "\"\\s*\\{"))
            {
                int depth = 1, end = match.Index + match.Length;
                bool quoted = false;
                for (; end < vdf.Length && depth > 0; end++)
                {
                    char c = vdf[end];
                    if (quoted && c == '\\') { end++; continue; }
                    if (c == '"') quoted = !quoted;
                    else if (!quoted) depth += c == '{' ? 1 : c == '}' ? -1 : 0;
                }
                int start = match.Index + match.Length;
                string options = Value(vdf.Substring(start, Math.Min(end, vdf.Length) - start), "LaunchOptions");
                if (options != null) return options;
            }
            return "";
        }

        private static string Unescape(string text) { return Regex.Replace(text, @"\\(.)", "$1"); }
    }
}
