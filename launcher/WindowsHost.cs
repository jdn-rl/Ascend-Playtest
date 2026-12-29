// The real Windows, Epic Games, Steam and BakkesMod side of the switch.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using Microsoft.Win32;

namespace Ascend.Launcher
{
    internal sealed class WindowsHost : IHost
    {
        private static readonly string local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        private static readonly string epicData = Path.Combine(local, "com.epicgames.eglv2");
        private static readonly string epicSettings = Path.Combine(epicData, @"settings\game-settings.json");
        private static readonly string gameData = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), @"My Games\Rocket League\TAGame");
        private static readonly string journal = Path.Combine(local, @"Ascend\Launcher\epic-restore.txt");
        private const string BakkesMod = "BakkesMod";

        public DateTime Now { get { return DateTime.Now; } }
        public void Sleep(int milliseconds) { Thread.Sleep(milliseconds); }

        public bool GameRunning { get { return Any(GameProcesses()); } }
        public Store? GameStore
        {
            get
            {
                Store? store = null;
                Each(GameProcesses(), p =>
                {
                    string path = PathOf(p);
                    if (path.Length > 0) store = path.IndexOf(@"\steamapps\", StringComparison.OrdinalIgnoreCase) >= 0 ? Store.Steam : Store.Epic;
                });
                return store;
            }
        }
        public bool GameWindowOpen { get { return Windows(GameProcesses()).Count > 0; } }
        // Something is wrong but not fatal, such as two maps with the same file name. The game waits for an answer.
        public bool GameMessageOpen { get { return Windows(GameProcesses()).Any(w => TitleOf(w) == "Message"); } }

        public DateTime LastGameSave
        {
            get
            {
                // Epic's saves sit in the first folder and Steam's in the second.
                var latest = DateTime.MinValue;
                foreach (string folder in new[] { "SaveDataEpic", "SaveData" })
                    try
                    {
                        latest = new DirectoryInfo(Path.Combine(gameData, folder)).EnumerateFiles("*", SearchOption.AllDirectories)
                            .Select(f => f.LastWriteTime).Concat(new[] { latest }).Max();
                    }
                    catch (IOException) { }
                    catch (UnauthorizedAccessException) { }
                return latest;
            }
        }

        public void AskGameToClose()
        {
            foreach (var window in Windows(GameProcesses())) PostMessage(window, 0x0010 /* WM_CLOSE */, IntPtr.Zero, IntPtr.Zero);
        }

        public void EndGame() { Each(GameProcesses(), Kill); }

        public void PrepareGame(Mode mode)
        {
            if (mode == Mode.Online && (Preferences.ButtonInGame || Engine.WantsMatches)) StatsApi.TurnOn();
        }

        public bool? GameAntiCheat()
        {
            DateTime started = DateTime.MaxValue;
            Each(Process.GetProcessesByName("RocketLeague"), p => started = p.StartTime);
            if (started == DateTime.MaxValue) return null;
            string log = Path.Combine(gameData, @"Logs\Launch.log");
            try
            {
                // Until the new game opens its log, this is still the previous session's.
                if (File.GetLastWriteTime(log) < started) return null;
                using (var file = new FileStream(log, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new StreamReader(file))
                {
                    string line;
                    while ((line = reader.ReadLine()) != null)
                    {
                        var match = Regex.Match(line, @"bAntiCheatEnabled=\((True|False)\)");
                        if (match.Success) return match.Groups[1].Value == "True";
                    }
                }
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            return null;
        }

        public bool Installed(Store store) { return store == Store.Steam ? SteamManifest() != null : InstalledInEpic; }
        public bool PreferSteam { get { return Preferences.PlayThroughSteam; } }

        // Epic appends one line per change, so this only shows the game was installed at some point. If Epic stops
        // writing it, assume the game is there unless Steam has it: the launch itself reports a missing game.
        private static bool InstalledInEpic
        {
            get
            {
                try { return File.ReadAllText(Path.Combine(epicData, "installations.jsonl")).Contains("\"artifactId\":\"Sugar\""); }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
                return SteamManifest() == null;
            }
        }

        private static string SteamFolder { get { return (Steam("", "SteamPath") as string ?? "").Replace('/', '\\'); } }

        private static object Steam(string key, string name)
        {
            using (var opened = Registry.CurrentUser.OpenSubKey(@"Software\Valve\Steam" + key)) return opened == null ? null : opened.GetValue(name);
        }

        // Steam's record of the installed game, or null when it isn't installed.
        private static string SteamManifest()
        {
            string steam = SteamFolder;
            if (steam.Length == 0) return null;
            var libraries = SteamFiles.Libraries(ReadShared(Path.Combine(steam, @"steamapps\libraryfolders.vdf")) ?? "");
            libraries.Add(steam);
            return libraries.Select(library => ReadShared(Path.Combine(library, @"steamapps\appmanifest_" + SteamFiles.App + ".acf"))).FirstOrDefault(text => text != null);
        }

        public string SteamLaunchOptions()
        {
            // Options belong to the signed-in account. When nobody is signed in yet, use the account that played last.
            var accounts = Path.Combine(SteamFolder, "userdata");
            int user = Steam(@"\ActiveProcess", "ActiveUser") as int? ?? 0;
            string file = Path.Combine(accounts, ((uint)user).ToString(), @"config\localconfig.vdf");
            try
            {
                if (user == 0)
                    file = Directory.GetDirectories(accounts).Select(folder => Path.Combine(folder, @"config\localconfig.vdf"))
                        .Where(File.Exists).OrderByDescending(File.GetLastWriteTime).FirstOrDefault();
            }
            catch (IOException) { file = null; }
            catch (UnauthorizedAccessException) { file = null; }
            return SteamFiles.LaunchOptions(file == null ? "" : ReadShared(file) ?? "");
        }

        public bool WindowsPromptOpen { get { return Any(Process.GetProcessesByName("consent")); } }

        public Wait Waiting(Store store, DateTime asked)
        {
            var hold = store == Store.Steam ? SteamWaiting(asked) : EpicWaiting(asked);
            // A store in front of everything else a while after the launch is asking for something.
            return hold ?? (DateTime.Now > asked.AddSeconds(10) && InFront(store == Store.Steam ? "steamwebhelper" : "EpicGamesLauncher") ? Wait.Check(store) : null);
        }

        private static Wait SteamWaiting(DateTime asked)
        {
            string logs = Path.Combine(SteamFolder, "logs");
            if (SteamFiles.UpdatingItself(Lines(Path.Combine(logs, "bootstrap_log.txt")), asked)) return Wait.Busy("Steam is updating", Wait.Continues);
            // Steam clears this when it closes and fills it in once an account is signed in.
            if ((Steam(@"\ActiveProcess", "ActiveUser") as int? ?? 0) == 0)
                return DateTime.Now < asked.AddSeconds(25) ? null : Wait.Player("Sign in to Steam", Wait.Continues);
            int percent = 0;
            string manifest = SteamManifest();
            double done, total;
            if (manifest != null && double.TryParse(SteamFiles.Value(manifest, "BytesDownloaded"), out done)
                && double.TryParse(SteamFiles.Value(manifest, "BytesToDownload"), out total) && total > 0) percent = (int)(100 * done / total);
            return SteamFiles.Waiting(Lines(Path.Combine(logs, "console_log.txt")), asked, DateTime.Now, percent);
        }

        private EpicLog epic;
        private string epicFile;
        private long epicRead;
        private DateTime epicAsked;

        private Wait EpicWaiting(DateTime asked)
        {
            try
            {
                var newest = new DirectoryInfo(Path.Combine(epicData, "logs")).GetFiles("EpicGamesLauncher_*.log").OrderByDescending(f => f.Name, StringComparer.Ordinal).FirstOrDefault();
                DateTime started = DateTime.MaxValue;
                Each(Process.GetProcessesByName("EpicGamesLauncher"), p => { if (p.StartTime < started) started = p.StartTime; });
                // Until a new Epic opens its own log, the newest one is from last time.
                if (newest == null || started == DateTime.MaxValue || newest.LastWriteTime < started) return null;
                if (epicFile != newest.FullName || epicAsked != asked) { epic = new EpicLog(); epicFile = newest.FullName; epicRead = 0; epicAsked = asked; }
                using (var file = new FileStream(epicFile, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                {
                    file.Position = epicRead;
                    var added = new byte[file.Length - epicRead];
                    int count = 0, read;
                    while (count < added.Length && (read = file.Read(added, count, added.Length - count)) > 0) count += read;
                    int end = Array.LastIndexOf(added, (byte)'\n', Math.Max(0, count - 1)) + 1;       // a line still being written waits for next time
                    if (count == 0) end = 0;
                    foreach (string text in Encoding.UTF8.GetString(added, 0, end).Split('\n')) epic.Read(text, asked.ToUniversalTime());
                    epicRead += end;
                }
                return epic.Waiting();
            }
            catch (IOException) { return null; }
            catch (UnauthorizedAccessException) { return null; }
        }

        private static bool InFront(string process)
        {
            uint owner;
            GetWindowThreadProcessId(GetForegroundWindow(), out owner);
            bool front = false;
            Each(Process.GetProcessesByName(process), p => front |= p.Id == owner);
            return front;
        }

        // Steam's logs reach several megabytes and only their end matters.
        private static string[] Lines(string path)
        {
            try
            {
                using (var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new StreamReader(file))
                {
                    if (file.Length > 1 << 18) file.Position = file.Length - (1 << 18);
                    return reader.ReadToEnd().Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
                }
            }
            catch (IOException) { return new string[0]; }
            catch (UnauthorizedAccessException) { return new string[0]; }
        }

        private static string ReadShared(string path)
        {
            try
            {
                using (var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                using (var reader = new StreamReader(file)) return reader.ReadToEnd();
            }
            catch (IOException) { return null; }
            catch (UnauthorizedAccessException) { return null; }
        }

        public void OpenLink(Store store, string uri)
        {
            try { using (Process.Start(new ProcessStartInfo(uri) { UseShellExecute = true })) { } }
            catch (System.ComponentModel.Win32Exception) { throw new SwitchException((store == Store.Steam ? "Steam" : "Epic Games Launcher") + " isn't installed."); }
        }

        public byte[] ReadEpicSettings() { return ReadOrNull(epicSettings); }
        public void WriteEpicSettings(byte[] content) { Save(epicSettings, content); }
        public byte[] ReadJournal() { return ReadOrNull(journal); }
        public void WriteJournal(byte[] content) { Directory.CreateDirectory(Path.GetDirectoryName(journal)); Save(journal, content); }
        public void DeleteJournal() { File.Delete(journal); }

        public bool BakkesModRunning { get { return Any(Process.GetProcessesByName(BakkesMod)); } }
        public void StopBakkesMod()
        {
            Each(Process.GetProcessesByName(BakkesMod), p => { Kill(p); p.WaitForExit(5000); });
        }
        public bool StartBakkesMod()
        {
            string path = FindBakkesMod();
            if (path == null) return false;
            // Minimized without activating, so it never takes focus from the loading game.
            ShellExecute(IntPtr.Zero, null, path, null, Path.GetDirectoryName(path), 7 /* SW_SHOWMINNOACTIVE */);
            return true;
        }

        // The game's list of loaded files. Windows can refuse it while the game is still opening.
        public bool? BakkesModLoaded
        {
            get
            {
                bool? loaded = null;
                Each(Process.GetProcessesByName("RocketLeague"), p =>
                {
                    bool found = false;
                    foreach (ProcessModule module in p.Modules) found |= string.Equals(module.ModuleName, "bakkesmod.dll", StringComparison.OrdinalIgnoreCase);
                    loaded = found;
                });
                return loaded;
            }
        }

        // Only use the current injector process's log, and its latest state transition.
        public bool BakkesModUnsupported
        {
            get
            {
                string path = Path.Combine(Path.GetTempPath(), "injectorlog.log");
                bool current = false;
                Each(Process.GetProcessesByName(BakkesMod), p => current |= File.Exists(path) && File.GetLastWriteTime(path) >= p.StartTime);
                return current && UnsupportedState(ReadShared(path) ?? "");
            }
        }
        internal static bool UnsupportedState(string log)
        {
            var state = Regex.Match(log, @"Switching from [^\r\n]*? to ([A-Z_]+) \([0-9]+\)", RegexOptions.RightToLeft);
            return state.Groups[1].Value == "OUT_OF_DATE_SAFEMODE_ENABLED";
        }

        // BakkesMod refuses to load after a Rocket League update until it has one too, and writes down what it was told.
        public bool BakkesModNeedsUpdate
        {
            get { return UpdateWanted(ReadShared(Path.Combine(Path.GetTempPath(), "injectorlog.log")) ?? ""); }
        }
        internal static bool UpdateWanted(string log)
        {
            var last = Regex.Match(log, "\"update_required\":\\s*(true|false)", RegexOptions.RightToLeft);
            return last.Groups[1].Value == "true";
        }

        private static string FindBakkesMod()
        {
            var places = new List<string>();
            using (var run = Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\Windows\CurrentVersion\Run"))
            {
                string command = run == null ? null : run.GetValue(BakkesMod) as string;
                if (command != null) places.Add(Regex.Match(command, "^\"?([^\"]+?\\.exe)", RegexOptions.IgnoreCase).Groups[1].Value);
            }
            foreach (var variable in new[] { "ProgramW6432", "ProgramFiles(x86)" })
            {
                string root = Environment.GetEnvironmentVariable(variable);
                if (!string.IsNullOrEmpty(root)) places.Add(Path.Combine(root, @"BakkesMod\BakkesMod.exe"));
            }
            return places.FirstOrDefault(File.Exists);
        }

        private static byte[] ReadOrNull(string path)
        {
            try { return File.ReadAllBytes(path); }
            catch (FileNotFoundException) { return null; }
            catch (DirectoryNotFoundException) { return null; }
        }

        // Replaces the file in one step, so neither Epic nor a crash can see half of it.
        private static void Save(string path, byte[] content)
        {
            string staged = path + ".ascend";
            for (int attempt = 0; ; attempt++)
            {
                try
                {
                    using (var file = new FileStream(staged, FileMode.Create, FileAccess.Write))
                    {
                        file.Write(content, 0, content.Length);
                        file.Flush(true);
                    }
                    if (File.Exists(path)) File.Replace(staged, path, null); else File.Move(staged, path);
                    return;
                }
                catch (IOException) { if (attempt == 20) throw; }
                Thread.Sleep(100);
            }
        }

        private static Process[] GameProcesses()
        {
            return Process.GetProcessesByName("RocketLeague").Concat(Process.GetProcessesByName("RocketLeague_EAC")).ToArray();
        }

        private static bool Any(Process[] processes)
        {
            // Being listed is enough: asking a protected game process for more can be refused.
            Each(processes, p => { });
            return processes.Length > 0;
        }

        // A process can exit or refuse access at any point, so one failure never stops the rest.
        private static void Each(Process[] processes, Action<Process> action)
        {
            foreach (var process in processes)
                using (process)
                    try { action(process); }
                    catch (InvalidOperationException) { }
                    catch (System.ComponentModel.Win32Exception) { }
        }

        private static void Kill(Process process) { process.Kill(); }

        private static string PathOf(Process process)
        {
            var path = new StringBuilder(1024);
            int size = path.Capacity;
            IntPtr handle = OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, false, process.Id);
            if (handle == IntPtr.Zero) return "";
            try { return QueryFullProcessImageName(handle, 0, path, ref size) ? path.ToString() : ""; }
            finally { CloseHandle(handle); }
        }

        private static List<IntPtr> Windows(Process[] processes)
        {
            var ids = new HashSet<uint>();
            Each(processes, p => ids.Add((uint)p.Id));
            var windows = new List<IntPtr>();
            EnumWindows((window, unused) =>
            {
                uint owner;
                GetWindowThreadProcessId(window, out owner);
                if (ids.Contains(owner) && IsWindowVisible(window) && GetWindowTextLength(window) > 0) windows.Add(window);
                return true;
            }, IntPtr.Zero);
            return windows;
        }

        private static string TitleOf(IntPtr window)
        {
            var title = new StringBuilder(256);
            GetWindowText(window, title, title.Capacity);
            return title.ToString();
        }

        private delegate bool EnumProc(IntPtr window, IntPtr unused);
        [DllImport("user32.dll")] private static extern bool EnumWindows(EnumProc callback, IntPtr unused);
        [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowText(IntPtr window, StringBuilder title, int size);
        [DllImport("user32.dll")] private static extern int GetWindowTextLength(IntPtr window);
        [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
        [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] private static extern bool PostMessage(IntPtr window, int message, IntPtr w, IntPtr l);
        [DllImport("shell32.dll", CharSet = CharSet.Unicode)] private static extern IntPtr ShellExecute(IntPtr owner, string verb, string file, string arguments, string folder, int show);
        [DllImport("kernel32.dll")] private static extern IntPtr OpenProcess(int access, bool inherit, int process);
        [DllImport("kernel32.dll")] private static extern bool CloseHandle(IntPtr handle);
        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] private static extern bool QueryFullProcessImageName(IntPtr process, int flags, StringBuilder path, ref int size);
    }
}
