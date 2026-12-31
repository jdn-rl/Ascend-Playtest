using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading.Tasks;
using System.Windows.Forms;
using Microsoft.Win32;

#if PLAYTEST
[assembly: AssemblyTitle("Ascend Playtest Setup")]
[assembly: AssemblyProduct("Ascend Playtest")]
#else
[assembly: AssemblyTitle("Ascend Setup")]
[assembly: AssemblyProduct("Ascend")]
#endif
[assembly: AssemblyVersion("0.6.48.0")]
[assembly: AssemblyFileVersion("0.6.48.0")]

namespace AscendSetup
{
    internal static class Theme
    {
        // The board style from the Ascend menu and launcher.
        public static readonly Color Background = Color.FromArgb(24, 25, 26);
        public static readonly Color Panel = Color.FromArgb(36, 37, 40);
        public static readonly Color Accent = Color.FromArgb(110, 163, 255); // Ascend's default Menu Color, Blue.
        public static readonly Color OnAccent = Color.FromArgb(24, 25, 26);
        public static readonly Color Text = Color.FromArgb(240, 240, 236);
        public static readonly Color Secondary = Color.FromArgb(184, 184, 176);
        public static readonly Color Control = Color.FromArgb(46, 48, 51);
        public static readonly Color ControlHover = Color.FromArgb(62, 64, 68);
        public static readonly Color Selection = Color.FromArgb(78, 80, 84);
        public static readonly Color Border = Color.FromArgb(58, 60, 63);
        public static readonly Color PrimaryButton = Accent;
        public static readonly Color PrimaryHover = Color.FromArgb(148, 188, 255);
        public static readonly Color Danger = Color.FromArgb(255, 138, 128);
        public static readonly Color Success = Color.FromArgb(143, 214, 122);
    }

    internal static class Program
    {
        internal const string ProductVersion = "0.6.48";
        internal const string BakkesModDownloadUrl = "https://bakkesmod.com/download";
#if PLAYTEST
        internal const string ProductName = "Ascend";
        internal const string Edition = "Playtest"; // Written under the logo, as the app does.
#else
        internal const string ProductName = "Ascend";
        internal const string Edition = "";
#endif
        internal const string PayloadResourceName = "Ascend.Payload.zip";
        internal const string LauncherResourceName = "Ascend.Launcher.exe";
        internal const string LogoResourceName = "Ascend.Logo.png";

        [DllImport("user32.dll")]
        private static extern bool SetProcessDPIAware();

        [STAThread]
        private static int Main(string[] args)
        {
            var options = new SetupOptions();
            bool silent = false, uninstall = false, removeUserData = false;
            for (int i = 0; i < args.Length; i++)
            {
                string arg = args[i], name = arg.ToLowerInvariant();
                if (name == "--silent" || name == "/silent") silent = true;
                else if (name == "--uninstall" || name == "/uninstall") uninstall = true;
                else if (name == "--remove-userdata") removeUserData = true;
                else if (name == "--skip-autoload") options.AutoLoad = false;
                else if (name == "--with-launcher") options.Launcher = true;
                else if (name == "--no-launcher") options.Launcher = false;
                else if (name == "--desktop-shortcut") options.DesktopShortcut = true;
                else if (name == "--startup") options.StartWithWindows = true;
                else if (name == "--update") options.Update = true;
                else if (name == "--then=offline" || name == "--then=online") options.Then = "--" + name.Substring(7);
                else if (name.StartsWith("/dir=")) options.Folder = arg.Substring(5).Trim('"');
                else if ((name == "--dir" || name == "-bakkesmodfolder") && i + 1 < args.Length) options.Folder = args[++i];
            }
            if (string.IsNullOrWhiteSpace(options.Folder)) options.Folder = InstallerCore.ResolveBakkesModFolder();

            // Windows can't delete a program that is running, so uninstalling runs from a copy.
            if (uninstall && LauncherSetup.RunningFromInstallFolder)
            {
                string copy = Path.Combine(Path.GetTempPath(), "Ascend-Uninstall.exe");
                File.Copy(Application.ExecutablePath, copy, true);
                var again = new ProcessStartInfo(copy, string.Join(" ", args)) { UseShellExecute = false };
                using (var process = Process.Start(again))
                {
                    if (!silent) return 0;
                    process.WaitForExit();
                    return process.ExitCode;
                }
            }

            if (silent)
            {
                try
                {
                    var result = uninstall
                        ? InstallerCore.Uninstall(options.Folder, removeUserData, null)
                        : InstallerCore.Install(options, null);
                    Console.WriteLine(result.Summary);
                    if (options.Update) LauncherSetup.Open(options.Then ?? "--updated");
                    return 0;
                }
                catch (Exception ex)
                {
                    Console.Error.WriteLine(ex.Message);
                    return 1;
                }
            }

            SetProcessDPIAware();
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            Application.Run(new SetupWizardForm(options, uninstall));
            return 0;
        }
    }

    internal sealed class SetupOptions
    {
        public string Folder;               // BakkesMod's
        public bool AutoLoad = true, Launcher = true, Update;
        public bool DesktopShortcut, StartWithWindows;
        public string Then;                 // how the launcher opens after an update
    }

    // The launcher, its shortcuts, and Ascend's entry in Windows' list of installed apps.
    internal static class LauncherSetup
    {
        // Tests point these somewhere harmless.
#if PLAYTEST
        internal static string Folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Programs\Ascend Playtest");
        internal static string DataFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Ascend Playtest\Launcher");
        internal static string SharedDataFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Ascend Playtest");
        internal static string ReplaysDataFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AscendPlaytestReplays");
        internal static string AppKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\AscendPlaytest";
        private const string QuitMessageName = "Ascend.Launcher.Playtest.Quit";
        private const string LauncherMutexName = "Ascend.Launcher.Playtest";
        private const string HubMutexName = @"Local\Ascend.Hub.Playtest";
#else
        internal static string Folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Programs\Ascend");
        internal static string DataFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Ascend\Launcher");
        internal static string SharedDataFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Ascend");
        internal static string ReplaysDataFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "AscendReplays");
        internal static string AppKey = @"Software\Microsoft\Windows\CurrentVersion\Uninstall\Ascend";
        private const string QuitMessageName = "Ascend.Launcher.Quit";
        private const string LauncherMutexName = "Ascend.Launcher";
        private const string HubMutexName = @"Local\Ascend.Hub";
#endif
        internal static bool Testing = false;

        public static string Executable { get { return Path.Combine(Folder, "AscendLauncher.exe"); } }
        public static string HubExecutable { get { return Path.Combine(Folder, "Ascend.exe"); } }
        public static string EngineExecutable { get { return Path.Combine(Folder, "AscendEngine.exe"); } }
        public static string LaunchTarget { get { return File.Exists(HubExecutable) ? HubExecutable : Executable; } }
        private static string Setup { get { return Path.Combine(Folder, "Setup.exe"); } }
        // The version before this one. Running it goes back.
        internal static string PreviousSetup { get { return Path.Combine(Folder, @"Previous\Setup.exe"); } }
        internal static string PreviousDll { get { return Path.Combine(Folder, @"Previous\AscendTraining.dll"); } }

        public static bool RunningFromInstallFolder
        {
            get { return Application.ExecutablePath.StartsWith(Folder + "\\", StringComparison.OrdinalIgnoreCase); }
        }

        public static bool IsInstalled()
        {
            if (File.Exists(HubExecutable) || File.Exists(EngineExecutable) || File.Exists(Executable)) return true;
            using (var key = Registry.CurrentUser.OpenSubKey(AppKey))
                return key != null;
        }

        // Asks a running launcher or Ascend app to quit. It finishes putting Epic's settings back first.
        public static void Close()
        {
            if (Testing) return;
            PostMessage(new IntPtr(0xFFFF), RegisterWindowMessage(QuitMessageName), IntPtr.Zero, IntPtr.Zero);
            for (int i = 0; i < 100 && Running(); i++) System.Threading.Thread.Sleep(100);
            if (!Running()) return;
            // Versions before 0.6.37 don't know that message.
            string installPrefix = Path.GetFullPath(Folder).TrimEnd('\\') + "\\";
            foreach (var process in Process.GetProcesses())
                using (process)
                    if (process.ProcessName.StartsWith("AscendLauncher", StringComparison.OrdinalIgnoreCase)
                        || string.Equals(process.ProcessName, "Ascend", StringComparison.OrdinalIgnoreCase)
                        || string.Equals(process.ProcessName, "AscendEngine", StringComparison.OrdinalIgnoreCase))
                        try
                        {
#if PLAYTEST
                            string exePath = process.MainModule != null ? process.MainModule.FileName : "";
                            if (string.IsNullOrEmpty(exePath) || !Path.GetFullPath(exePath).StartsWith(installPrefix, StringComparison.OrdinalIgnoreCase))
                                continue;
#endif
                            process.Kill();
                            process.WaitForExit(5000);
                        }
                        catch (InvalidOperationException) { }
                        catch (System.ComponentModel.Win32Exception) { }
            if (Running()) throw new InvalidOperationException("Ascend is still running.\n\nQuit it from its icon by the clock, then try again.");
        }

        private static bool MutexOpen(string name)
        {
            System.Threading.Mutex mutex;
            if (!System.Threading.Mutex.TryOpenExisting(name, out mutex)) return false;
            mutex.Dispose();
            return true;
        }

        private static bool HasRunningInstallProcess()
        {
            if (!Directory.Exists(Folder)) return false;
            string installPrefix = Path.GetFullPath(Folder).TrimEnd('\\') + "\\";
            foreach (var process in Process.GetProcesses())
                using (process)
                    if (process.ProcessName.StartsWith("AscendLauncher", StringComparison.OrdinalIgnoreCase)
                        || string.Equals(process.ProcessName, "Ascend", StringComparison.OrdinalIgnoreCase)
                        || string.Equals(process.ProcessName, "AscendEngine", StringComparison.OrdinalIgnoreCase))
                        try
                        {
                            string exePath = process.MainModule != null ? process.MainModule.FileName : "";
                            if (!string.IsNullOrEmpty(exePath) && Path.GetFullPath(exePath).StartsWith(installPrefix, StringComparison.OrdinalIgnoreCase))
                                return true;
                        }
                        catch (InvalidOperationException) { }
                        catch (System.ComponentModel.Win32Exception) { }
            return false;
        }

        private static bool Running()
        {
            return MutexOpen(LauncherMutexName) || MutexOpen(HubMutexName) || HasRunningInstallProcess();
        }

        // Returns a warning for the player, or null.
        public static string Install(SetupOptions options, Action<string, byte[]> write, bool hasHub = false)
        {
            Directory.CreateDirectory(Folder);
            string runner = hasHub ? EngineExecutable : Executable;
            write(runner, InstallerCore.Resource(Program.LauncherResourceName));
            if (hasHub && File.Exists(Executable)) File.Delete(Executable);
            KeepSetup();
            int result = Run(runner, "--setup" + (options.DesktopShortcut ? " --desktop-shortcut" : "") + (options.StartWithWindows ? " --startup" : ""));
            if (result != 0 && result != 2) throw new InvalidOperationException("Ascend was installed, but its launcher didn't start. Run Setup again.");
            using (var key = Registry.CurrentUser.CreateSubKey(AppKey))
            {
                key.SetValue("DisplayName", Program.ProductName);
                key.SetValue("DisplayVersion", Program.ProductVersion);
                key.SetValue("DisplayIcon", LaunchTarget);
                key.SetValue("Publisher", "Ascend");
                key.SetValue("InstallLocation", Folder);
                key.SetValue("UninstallString", "\"" + Setup + "\" --uninstall");
                key.SetValue("QuietUninstallString", "\"" + Setup + "\" --uninstall --silent");
                key.SetValue("BakkesModPath", options.Folder);
                key.SetValue("NoModify", 1);
                key.SetValue("NoRepair", 1);
                key.SetValue("EstimatedSize", (int)(new FileInfo(Application.ExecutablePath).Length / 512));
            }
            return result == 2 ? "Rocket League wasn't found in Steam or Epic Games. Install it before you open Ascend." : null;
        }

        // Windows uninstalls with this copy, and the one it replaces stays as the way back.
        private static void KeepSetup()
        {
            string running = Application.ExecutablePath;
            if (string.Equals(running, Setup, StringComparison.OrdinalIgnoreCase)) return;
            if (string.Equals(running, PreviousSetup, StringComparison.OrdinalIgnoreCase)) { File.Copy(running, Setup, true); return; }
            if (File.Exists(Setup) && FileVersionInfo.GetVersionInfo(Setup).FileVersion != FileVersionInfo.GetVersionInfo(running).FileVersion)
            {
                Directory.CreateDirectory(Path.GetDirectoryName(PreviousSetup));
                File.Copy(Setup, PreviousSetup, true);
            }
            File.Copy(running, Setup, true);
        }

        public static void Uninstall()
        {
            string runner = File.Exists(EngineExecutable) ? EngineExecutable : Executable;
            if (File.Exists(runner))
            {
                // The launcher put these in place, and it also knows how to undo an interrupted switch.
                if (Run(runner, "--remove") != 0)
                    throw new InvalidOperationException("The launcher couldn't put Epic Games' launch options back.\n\nClose Epic Games Launcher, then try again.");
            }
            if (File.Exists(Executable)) File.Delete(Executable);
            if (File.Exists(EngineExecutable)) File.Delete(EngineExecutable);
            if (File.Exists(HubExecutable)) File.Delete(HubExecutable);
            string assets = Path.Combine(Folder, "assets");
            if (Directory.Exists(assets)) Directory.Delete(assets, true);
            if (File.Exists(Setup)) File.Delete(Setup);
            if (File.Exists(PreviousSetup)) File.Delete(PreviousSetup);
            if (File.Exists(PreviousDll)) File.Delete(PreviousDll);
            if (Directory.Exists(Folder))
                foreach (var stale in Directory.GetFiles(Folder, "*.bak")) InstallerCore.TryDelete(stale);
            foreach (var folder in new[] { Path.Combine(Folder, "Previous"), Folder })
                if (Directory.Exists(folder) && Directory.GetFileSystemEntries(folder).Length == 0) Directory.Delete(folder);
            string updates = Path.Combine(DataFolder, "Updates");
            if (Directory.Exists(updates)) Directory.Delete(updates, true);
            Registry.CurrentUser.DeleteSubKeyTree(AppKey, false);
#if PLAYTEST
            if (!Testing) Registry.CurrentUser.DeleteSubKeyTree(@"Software\Ascend Playtest", false);
#endif
        }

        public static void Open(string arguments)
        {
            string target = LaunchTarget;
            if (File.Exists(target))
                using (Process.Start(new ProcessStartInfo(target, arguments) { UseShellExecute = false, WorkingDirectory = Folder })) { }
        }

        private static int Run(string executable, string arguments)
        {
            using (var process = Process.Start(new ProcessStartInfo(executable, arguments) { UseShellExecute = false, WorkingDirectory = Folder }))
                return process.WaitForExit(60000) ? process.ExitCode : 1;
        }

        [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int RegisterWindowMessage(string name);
        [DllImport("user32.dll")] private static extern bool PostMessage(IntPtr window, int message, IntPtr w, IntPtr l);
    }

    internal sealed class ActionResult
    {
        public bool IsUninstall { get; set; }
        public string DllPath { get; set; }
        public int AssetCount { get; set; }
        public bool AutoLoadEnabled { get; set; }
        public bool UserDataRemoved { get; set; }
        public bool PriorPluginRestored { get; set; }
        public string Warning { get; set; }
        public string Summary { get; set; }
    }

    internal static class InstallerCore
    {
        // Every file Ascend saves in data\. The folder is shared with BakkesMod and other plugins,
        // so these are named one by one. Add new save files here.
        private static readonly string[] UserDataFiles =
        {
            "Ascend-benchmark-runs.backup.txt",
            "Ascend-benchmark-runs.txt",
            "Ascend-benchmarks.txt",
            "Ascend-tested-shots.txt",
            "Ascend-training-streak.txt",
            "Ascend-training-streak.unreadable.txt",
            "Ascend-training-time.txt",
            "AscendChecklistSource.txt",
            "AscendFilm.txt",
            "AscendFilmRun.txt",
            "AscendMechanicsLab-v1.txt",
            "AscendMechanicsLab-v2.txt",
            "AscendRings-records.txt",
            "AscendSenseiLines.txt",
            "AscendStats.txt",
            "AscendTraining-settings.txt",
            "BetterTraining-daily.txt",
            "BetterTraining-heatmap.txt",
            "BetterTraining-ideas.txt",
            "BetterTraining-notes.txt",
            "BetterTraining-profile.csv",
            "BetterTraining-records.txt",
            "BetterTraining-sessions.txt",
            "BetterTrainingFlags.jsonl",
            "BetterTrainingMenuVolume.txt",
            "RLPowerShots-settings.txt"
        };

        // Folders in data\ that only Ascend writes to.
        private static readonly string[] UserDataFolders =
        {
            "AscendArenaPreviews",
            "AscendChecklistResponses"
        };

        public static string ResolveBakkesModFolder()
        {
            // Where Ascend was installed last time.
            using (var key = Registry.CurrentUser.OpenSubKey(LauncherSetup.AppKey))
            {
                var last = key == null ? null : key.GetValue("BakkesModPath") as string;
                if (!string.IsNullOrEmpty(last) && Directory.Exists(Path.Combine(last, "plugins"))) return last;
            }

            string appDataDefault = Path.Combine(
                Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
                "bakkesmod", "bakkesmod");
            if (Directory.Exists(Path.Combine(appDataDefault, "plugins")))
            {
                return appDataDefault;
            }

            foreach (string subKey in new[] { @"SOFTWARE\BakkesMod\AppPath", @"Software\BakkesMod" })
            {
                using (var key = Registry.CurrentUser.OpenSubKey(subKey))
                {
                    if (key == null) continue;
                    foreach (string valueName in new[] { "BakkesModPath", "AppPath", "Path" })
                    {
                        var val = key.GetValue(valueName) as string;
                        if (!string.IsNullOrWhiteSpace(val) &&
                            Directory.Exists(Path.Combine(val, "plugins")))
                        {
                            return val;
                        }
                    }
                }
            }

            return appDataDefault;
        }

        public static bool IsRocketLeagueRunning()
        {
            return !LauncherSetup.Testing && Process.GetProcessesByName("RocketLeague").Length > 0;
        }

        public static bool HasPreviousDll() { return File.Exists(LauncherSetup.PreviousDll); }

        public static bool IsInstalled(string bakkesModFolder)
        {
            if (string.IsNullOrWhiteSpace(bakkesModFolder)) return false;
            string dll = Path.Combine(bakkesModFolder, "plugins", "AscendTraining.dll");
#if PLAYTEST
            if (!File.Exists(dll)) return false;
            return ContainsAsciiText(File.ReadAllBytes(dll), "_PLAYTEST\0");
#else
            if (File.Exists(dll)) return true;

            string dataDir = Path.Combine(bakkesModFolder, "data");
            if (File.Exists(Path.Combine(dataDir, "AscendTraining-packs-066.txt")) ||
                File.Exists(Path.Combine(dataDir, "AerialShots.txt")) ||
                File.Exists(Path.Combine(dataDir, "DoubleTapShots.txt")))
            {
                return true;
            }

            string pluginsCfg = Path.Combine(bakkesModFolder, "cfg", "plugins.cfg");
            if (File.Exists(pluginsCfg))
            {
                string content = File.ReadAllText(pluginsCfg);
                if (Regex.IsMatch(content, @"(?m)^\s*plugin\s+load\s+ascendtraining\s*(?:$|//|#)"))
                {
                    return true;
                }
            }
            return false;
#endif
        }

        internal static byte[] Resource(string name)
        {
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(name))
            {
                if (stream == null) throw new InvalidOperationException("This Setup file is incomplete. Download it again.");
                using (var bytes = new MemoryStream()) { stream.CopyTo(bytes); return bytes.ToArray(); }
            }
        }

        public static ActionResult Install(SetupOptions options, Action<int, string> reportProgress)
        {
            string bakkesModFolder = options.Folder;
            bool enableAutoLoad = options.AutoLoad;
            if (string.IsNullOrWhiteSpace(bakkesModFolder))
            {
                throw new InvalidOperationException("Select a valid BakkesMod folder.");
            }

            string pluginsDir = Path.Combine(bakkesModFolder, "plugins");
            string dataDir = Path.Combine(bakkesModFolder, "data");
            string cfgDir = Path.Combine(bakkesModFolder, "cfg");
            if (!Directory.Exists(pluginsDir))
            {
                throw new DirectoryNotFoundException(
                    "BakkesMod's plugins folder was not found at:\n" + pluginsDir +
                    "\n\nInstall BakkesMod from " + Program.BakkesModDownloadUrl + " and open it once, or choose its folder. In BakkesMod, open File, then Open BakkesMod folder.");
            }

            if (IsRocketLeagueRunning())
            {
                throw new InvalidOperationException(
                    "Rocket League is currently running.\n\nClose Rocket League completely, then try again.");
            }

            if (options.Launcher)
            {
                Report(reportProgress, 2, "Closing Ascend Launcher...");
                LauncherSetup.Close();
            }
            Report(reportProgress, 5, "Reading the installer...");
            Stream payloadStream = Assembly.GetExecutingAssembly().GetManifestResourceStream(Program.PayloadResourceName);
            if (payloadStream == null)
            {
                throw new InvalidOperationException("Installer payload resource is missing.");
            }

            using (payloadStream)
            using (var archive = new ZipArchive(payloadStream, ZipArchiveMode.Read))
            {
                ZipArchiveEntry dllEntry = FindEntry(archive, "AscendTraining.dll");
                if (dllEntry == null)
                {
                    throw new InvalidOperationException("Installer payload is missing AscendTraining.dll.");
                }

                byte[] dllBytes = ReadEntryBytes(dllEntry);
                if (!ContainsVersionTag(dllBytes, Program.ProductVersion))
                {
                    throw new InvalidOperationException("Embedded AscendTraining.dll does not match version " + Program.ProductVersion + ".");
                }

                Report(reportProgress, 20, "Installing AscendTraining.dll...");
                string dllDest = Path.Combine(pluginsDir, "AscendTraining.dll");
                var assetEntries = CollectAssetEntries(archive);
                if (assetEntries.Count == 0)
                {
                    throw new InvalidOperationException("Installer payload contains no assets.");
                }
                byte[] previousDll = File.Exists(dllDest) ? File.ReadAllBytes(dllDest) : null;
                string warning = null;
                try
                {
#if PLAYTEST
                if (previousDll != null && !ContainsAsciiText(previousDll, "_PLAYTEST\0") && !File.Exists(LauncherSetup.PreviousDll))
                {
                    Directory.CreateDirectory(Path.GetDirectoryName(LauncherSetup.PreviousDll));
                    WriteFileAtomicVerified(LauncherSetup.PreviousDll, previousDll, "Could not back up the previous Ascend plugin.");
                }
#endif
                WriteFileAtomicVerified(dllDest, dllBytes, "Could not replace " + dllDest + ". Close Rocket League completely and try again.");

                Directory.CreateDirectory(dataDir);
                for (int i = 0; i < assetEntries.Count; i++)
                {
                    ZipArchiveEntry entry = assetEntries[i].Key;
                    string relPath = assetEntries[i].Value.Replace('/', Path.DirectorySeparatorChar);
                    string destPath = Path.Combine(dataDir, relPath);
                    string destParent = Path.GetDirectoryName(destPath);
                    if (!string.IsNullOrEmpty(destParent))
                    {
                        Directory.CreateDirectory(destParent);
                    }

                    int pct = 25 + (int)Math.Round(65.0 * (i + 1) / assetEntries.Count);
                    Report(reportProgress, pct, "Installing " + assetEntries[i].Value + "...");
                    byte[] bytes = ReadEntryBytes(entry);
                    WriteFileAtomicVerified(destPath, bytes, "Failed to install asset " + destPath + ".");
                }

                if (enableAutoLoad)
                {
                    // The plugin's old name. Left in place, both versions would load.
                    TryDelete(Path.Combine(pluginsDir, "RLPowerShots.dll"));
                    Report(reportProgress, 95, "Enabling BakkesMod auto-load in cfg\\plugins.cfg...");
                    EnsureAutoLoad(cfgDir, true);
                }

                if (options.Launcher)
                {
                    Report(reportProgress, 96, "Installing Ascend app...");
                    ZipArchiveEntry hubEntry = FindEntry(archive, "Ascend.exe");
                    bool hasHub = hubEntry != null;
                    if (hasHub)
                    {
                        Directory.CreateDirectory(LauncherSetup.Folder);
                        byte[] hubBytes = ReadEntryBytes(hubEntry);
                        WriteFileAtomicVerified(LauncherSetup.HubExecutable, hubBytes,
                            "Could not replace " + LauncherSetup.HubExecutable + ". Quit Ascend and try again.");
                        string hubAssetsDir = Path.Combine(LauncherSetup.Folder, "assets");
                        for (int i = 0; i < assetEntries.Count; i++)
                        {
                            string rel = assetEntries[i].Value;
                            if (!IsHubAsset(rel)) continue;
                            string dst = Path.Combine(hubAssetsDir, rel.Replace('/', Path.DirectorySeparatorChar));
                            Directory.CreateDirectory(Path.GetDirectoryName(dst));
                            WriteFileAtomicVerified(dst, ReadEntryBytes(assetEntries[i].Key), "Failed to install app asset " + dst + ".");
                        }
                    }
                    warning = LauncherSetup.Install(options, (path, bytes) =>
                        WriteFileAtomicVerified(path, bytes, "Could not replace " + path + ". Quit Ascend and try again."), hasHub);
                }
                }
                catch
                {
                    // Half an update is worse than none, so the plugin that worked goes back.
                    if (previousDll != null)
                        try { WriteFileAtomicVerified(dllDest, previousDll, "The previous version couldn't be put back."); } catch (IOException) { }
                    throw;
                }

                RemoveRetired(dataDir);

                Report(reportProgress, 100, "Installation complete.");
                string summary = "Installed and verified " + Program.ProductName + " v" + Program.ProductVersion +
                                 " (" + assetEntries.Count + " assets) at " + dllDest + ".";
                return new ActionResult
                {
                    IsUninstall = false,
                    DllPath = dllDest,
                    AssetCount = assetEntries.Count,
                    AutoLoadEnabled = enableAutoLoad,
                    Warning = warning,
                    Summary = summary
                };
            }
        }

        // Files that earlier versions installed and nothing uses now.
        private static int RemoveRetired(string dataDir)
        {
            int removed = 0;
            foreach (string name in new[] { @"Sensei\SenseiVoice.pak", @"Sensei\SenseiVoice-ATTRIBUTION.txt", @"Sensei\SenseiTalk.png",
                "BetterTrainingFireEmoji.png", "BetterTrainingIceEmoji.png", "Twemoji-ATTRIBUTION.txt", "Lucide-LICENSE.txt", "BootstrapIcons-LICENSE.txt" })
            {
                string path = Path.Combine(dataDir, name);
                if (!File.Exists(path)) continue;
                TryDelete(path);
                if (!File.Exists(path)) removed++;
            }
            return removed;
        }

        public static ActionResult Uninstall(string bakkesModFolder, bool removeUserData, Action<int, string> reportProgress)
        {
            if (string.IsNullOrWhiteSpace(bakkesModFolder))
            {
                throw new InvalidOperationException("Select a valid BakkesMod folder.");
            }
            if (IsRocketLeagueRunning())
            {
                throw new InvalidOperationException(
                    "Rocket League is currently running.\n\nClose Rocket League completely, then try again.");
            }

            Report(reportProgress, 5, "Removing " + Program.ProductName + "...");
            LauncherSetup.Close();

            string pluginsDir = Path.Combine(bakkesModFolder, "plugins");
            string dataDir = Path.Combine(bakkesModFolder, "data");
            string cfgDir = Path.Combine(bakkesModFolder, "cfg");
            int removedFiles = 0;
            string dllPath = Path.Combine(pluginsDir, "AscendTraining.dll");

#if PLAYTEST
            if (File.Exists(LauncherSetup.PreviousDll))
            {
                Report(reportProgress, 45, "Restoring previous Ascend plugin...");
                byte[] prior = File.ReadAllBytes(LauncherSetup.PreviousDll);
                WriteFileAtomicVerified(dllPath, prior, "Could not restore " + dllPath + ". Close Rocket League completely and try again.");
                LauncherSetup.Uninstall();
                if (removeUserData) removedFiles += RemoveUserData(dataDir);
                Report(reportProgress, 100, "Uninstall complete.");
                return new ActionResult
                {
                    IsUninstall = true,
                    DllPath = dllPath,
                    AssetCount = removedFiles,
                    UserDataRemoved = removeUserData,
                    PriorPluginRestored = true,
                    Summary = "Removed Ascend and restored your previous Ascend plugin at " + dllPath + "."
                };
            }
#endif
            LauncherSetup.Uninstall();

            Report(reportProgress, 15, "Removing AscendTraining.dll...");
            if (File.Exists(dllPath))
            {
                try
                {
                    File.Delete(dllPath);
                    removedFiles++;
                }
                catch (Exception ex)
                {
                    throw new IOException("Could not remove " + dllPath + ". Close Rocket League completely and try again.\n\n" + ex.Message, ex);
                }
            }

            string legacyDll = Path.Combine(pluginsDir, "RLPowerShots.dll");
            if (File.Exists(legacyDll))
            {
                TryDelete(legacyDll);
                if (!File.Exists(legacyDll)) removedFiles++;
            }

            Report(reportProgress, 45, "Removing Ascend assets...");
            if (Directory.Exists(dataDir))
            {
                Stream payloadStream = Assembly.GetExecutingAssembly().GetManifestResourceStream(Program.PayloadResourceName);
                if (payloadStream != null)
                {
                    using (payloadStream)
                    using (var archive = new ZipArchive(payloadStream, ZipArchiveMode.Read))
                    {
                        foreach (var pair in CollectAssetEntries(archive))
                        {
                            string destPath = Path.Combine(dataDir, pair.Value.Replace('/', Path.DirectorySeparatorChar));
                            if (File.Exists(destPath))
                            {
                                File.Delete(destPath);
                                removedFiles++;
                            }
                        }
                    }
                }

                foreach (string legacyFile in Directory.GetFiles(dataDir, "AscendTraining-packs-*.txt"))
                {
                    File.Delete(legacyFile);
                    removedFiles++;
                }
                removedFiles += RemoveRetired(dataDir);
                string legacyScore = Path.Combine(dataDir, "PowerShotsScore.wav");
                if (File.Exists(legacyScore))
                {
                    File.Delete(legacyScore);
                    removedFiles++;
                }

                if (removeUserData)
                {
                    removedFiles += RemoveUserData(dataDir);
                }

                foreach (string subDir in new[] { "AscendArenaArtwork", "KenneyPlayStation", "ControllerDpad", "BetterTrainingMenuSounds", "BetterTrainingRanks", "Sensei", "MechanicsLab", "MechanicsLabStick", "Benchmark", "bots" })
                {
                    string fullSub = Path.Combine(dataDir, subDir);
                    if (Directory.Exists(fullSub) && Directory.GetFileSystemEntries(fullSub).Length == 0)
                    {
                        Directory.Delete(fullSub);
                    }
                }
            }

            Report(reportProgress, 85, "Updating cfg\\plugins.cfg...");
            EnsureAutoLoad(cfgDir, false);

            Report(reportProgress, 100, "Uninstall complete.");
            return new ActionResult
            {
                IsUninstall = true,
                DllPath = dllPath,
                AssetCount = removedFiles,
                UserDataRemoved = removeUserData,
                Summary = "Uninstalled Ascend (" + removedFiles + " files removed) from " + bakkesModFolder + "."
            };
        }

        private static int RemoveUserData(string dataDir)
        {
#if PLAYTEST
            int playtestRemoved = 0;
            foreach (string folder in new[] { Path.Combine(dataDir, "AscendPlaytest"), LauncherSetup.SharedDataFolder, LauncherSetup.ReplaysDataFolder, LauncherSetup.DataFolder })
            {
                if (string.IsNullOrEmpty(folder) || !Directory.Exists(folder)) continue;
                playtestRemoved += Directory.GetFiles(folder, "*", SearchOption.AllDirectories).Length;
                Directory.Delete(folder, true);
            }
            return playtestRemoved;
#else
            var paths = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
            foreach (string userFile in UserDataFiles)
            {
                string path = Path.Combine(dataDir, userFile);
                paths.Add(path);
                // Copies left by interrupted saves and by the plugin's own backups.
                paths.Add(path + ".tmp");
                paths.Add(path + ".bak");
                foreach (string extension in new[] { ".tmp", ".bak", ".damaged" })
                {
                    paths.Add(Path.ChangeExtension(path, extension));
                }
            }

            int removed = 0;
            foreach (string path in paths)
            {
                if (File.Exists(path))
                {
                    File.Delete(path);
                    removed++;
                }
            }
            foreach (string folder in UserDataFolders)
            {
                string path = Path.Combine(dataDir, folder);
                if (!Directory.Exists(path)) continue;
                removed += Directory.GetFiles(path, "*", SearchOption.AllDirectories).Length;
                Directory.Delete(path, true);
            }
            foreach (string folder in new[] { LauncherSetup.SharedDataFolder, LauncherSetup.ReplaysDataFolder, LauncherSetup.DataFolder })
            {
                if (string.IsNullOrEmpty(folder) || !Directory.Exists(folder)) continue;
                removed += Directory.GetFiles(folder, "*", SearchOption.AllDirectories).Length;
                Directory.Delete(folder, true);
            }
            return removed;
#endif
        }

        private static bool IsHubAsset(string relativeAsset)
        {
            foreach (string folder in new[] { "BetterTrainingRanks/", "ControllerDpad/", "KenneyPlayStation/", "AscendArenaArtwork/" })
                if (relativeAsset.StartsWith(folder, StringComparison.OrdinalIgnoreCase)) return true;
            foreach (string file in new[] {
                "AscendAccent.png", "BetterTrainingCustomTraining.png", "BetterTrainingOffence.png", "BetterTrainingSettings.png",
                "BetterTrainingLeftStick.png", "BetterTrainingRightStick.png", "BarlowSemiCondensed-Bold.ttf",
                "BarlowSemiCondensed-SemiBold.ttf", "Barlow-OFL.txt", "Kenney-CC0.txt"
            })
                if (string.Equals(relativeAsset, file, StringComparison.OrdinalIgnoreCase)) return true;
            return false;
        }

        private static List<KeyValuePair<ZipArchiveEntry, string>> CollectAssetEntries(ZipArchive archive)
        {
            var list = new List<KeyValuePair<ZipArchiveEntry, string>>();
            foreach (ZipArchiveEntry entry in archive.Entries)
            {
                if (string.IsNullOrEmpty(entry.Name)) continue;
                string normalized = entry.FullName.Replace('\\', '/');
                int idx = normalized.IndexOf("assets/", StringComparison.OrdinalIgnoreCase);
                if (idx < 0) continue;
                string relativeAsset = normalized.Substring(idx + "assets/".Length);
                if (string.IsNullOrEmpty(relativeAsset)) continue;
                list.Add(new KeyValuePair<ZipArchiveEntry, string>(entry, relativeAsset));
            }
            return list;
        }

        private static void Report(Action<int, string> callback, int percent, string message)
        {
            if (callback != null) callback(percent, message);
        }

        private static ZipArchiveEntry FindEntry(ZipArchive archive, string fileName)
        {
            foreach (ZipArchiveEntry entry in archive.Entries)
            {
                if (string.IsNullOrEmpty(entry.Name)) continue;
                string normalized = entry.FullName.Replace('\\', '/');
                if (normalized.EndsWith("/" + fileName, StringComparison.OrdinalIgnoreCase) ||
                    normalized.Equals(fileName, StringComparison.OrdinalIgnoreCase))
                {
                    return entry;
                }
            }
            return null;
        }

        private static byte[] ReadEntryBytes(ZipArchiveEntry entry)
        {
            int capacity = entry.Length > 0 && entry.Length <= int.MaxValue ? (int)entry.Length : 0;
            using (var src = entry.Open())
            using (var ms = capacity > 0 ? new MemoryStream(capacity) : new MemoryStream())
            {
                src.CopyTo(ms);
                return ms.ToArray();
            }
        }

        private static bool ContainsVersionTag(byte[] dllBytes, string version)
        {
            return ContainsAsciiText(dllBytes, version + "\0");
        }

        private static bool ContainsAsciiText(byte[] bytes, string text)
        {
            byte[] tag = Encoding.ASCII.GetBytes(text);
            for (int i = 0; i <= bytes.Length - tag.Length; i++)
            {
                bool match = true;
                for (int j = 0; j < tag.Length; j++)
                {
                    if (bytes[i + j] != tag[j])
                    {
                        match = false;
                        break;
                    }
                }
                if (match) return true;
            }
            return false;
        }

        private static void WriteFileAtomicVerified(string destination, byte[] expectedBytes, string lockedMessage)
        {
            string parent = Path.GetDirectoryName(destination);
            string staged = Path.Combine(parent, Path.GetRandomFileName());
            string backup = staged + ".bak";
            try
            {
                File.WriteAllBytes(staged, expectedBytes);
                try
                {
                    if (File.Exists(destination))
                    {
                        File.Replace(staged, destination, backup);
                    }
                    else
                    {
                        File.Move(staged, destination);
                    }
                }
                catch (Exception ex)
                {
                    throw new IOException(lockedMessage + "\n\n" + ex.Message, ex);
                }

                using (var sha = SHA256.Create())
                {
                    byte[] expectedHash = sha.ComputeHash(expectedBytes);
                    byte[] actualHash;
                    using (var actualStream = File.OpenRead(destination))
                    {
                        actualHash = sha.ComputeHash(actualStream);
                    }
                    if (!HashesEqual(expectedHash, actualHash))
                    {
                        throw new IOException("Checksum verification failed for " + destination + ".");
                    }
                }
            }
            finally
            {
                TryDelete(staged);
                TryDelete(backup);
            }
        }

        private static bool HashesEqual(byte[] a, byte[] b)
        {
            if (a.Length != b.Length) return false;
            for (int i = 0; i < a.Length; i++)
            {
                if (a[i] != b[i]) return false;
            }
            return true;
        }

        internal static void TryDelete(string path)
        {
            try
            {
                if (File.Exists(path)) File.Delete(path);
            }
            catch
            {
            }
        }

        private static void EnsureAutoLoad(string cfgDir, bool enable)
        {
            string pluginsCfg = Path.Combine(cfgDir, "plugins.cfg");
            var utf8NoBom = new UTF8Encoding(false);
            if (!enable && !File.Exists(pluginsCfg)) return;

            Directory.CreateDirectory(cfgDir);
            string existing = File.Exists(pluginsCfg) ? File.ReadAllText(pluginsCfg, utf8NoBom) : string.Empty;
            string updated = RemoveLoadLine(existing, "rlpowershots");
            if (!enable)
            {
                updated = RemoveLoadLine(updated, "ascendtraining");
            }
            else if (!Regex.IsMatch(updated, @"(?m)^[ \t]*plugin[ \t]+load[ \t]+ascendtraining[ \t]*(?:\r?$|//|#)", RegexOptions.IgnoreCase))
            {
                string separator = (updated.Length == 0 || updated.EndsWith("\n", StringComparison.Ordinal))
                    ? string.Empty
                    : "\r\n";
                updated += separator + "plugin load ascendtraining\r\n";
            }
            if (updated != existing) File.WriteAllText(pluginsCfg, updated, utf8NoBom);
        }

        private static string RemoveLoadLine(string config, string plugin)
        {
            return Regex.Replace(config,
                @"(?m)^[ \t]*plugin[ \t]+load[ \t]+" + plugin + @"[ \t]*(?:(?://|#)[^\r\n]*)?\r?(?:\n|\z)",
                string.Empty, RegexOptions.IgnoreCase);
        }
    }

    internal sealed class DarkProgressBar : Control
    {
        private int percent;
        public int Value
        {
            get { return percent; }
            set
            {
                int clamped = Math.Max(0, Math.Min(100, value));
                if (clamped != percent)
                {
                    percent = clamped;
                    Invalidate();
                }
            }
        }

        public DarkProgressBar()
        {
            SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint, true);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            var rect = new Rectangle(0, 0, Width - 1, Height - 1);
            using (var bg = new SolidBrush(Theme.Background))
            using (var border = new Pen(Theme.Border))
            {
                g.FillRectangle(bg, rect);
                g.DrawRectangle(border, rect);
            }
            if (percent > 0 && Width > 4 && Height > 4)
            {
                int fillWidth = (int)Math.Round((Width - 4) * (percent / 100.0));
                if (fillWidth > 0)
                {
                    using (var accent = new SolidBrush(Theme.Accent))
                    {
                        g.FillRectangle(accent, 2, 2, fillWidth, Height - 4);
                    }
                }
            }
        }
    }

    internal sealed class SetupWizardForm : Form
    {
        private enum Page { Welcome, Destination, Working, Finish }

        [DllImport("dwmapi.dll")]
        private static extern int DwmSetWindowAttribute(IntPtr hwnd, int attr, ref int attrValue, int attrSize);

        private Page currentPage = Page.Welcome;
        private readonly Label headerTitle;
        private readonly Label headerSubtitle;
        private readonly Panel contentPanel;
        private readonly Button uninstallButton;
        private readonly Button backButton;
        private readonly Button nextButton;
        private readonly Button cancelButton;

        private TextBox folderBox;
        private Label folderStatusLabel;
        private CheckBox autoLoadCheck;
        private CheckBox removeUserDataCheck, launcherCheck, desktopCheck, startupCheck, openCheck;
        private LinkLabel bakkesModLink;
        private Label welcomeBakkesLabel;
        private LinkLabel welcomeBakkesLink;
        private readonly SetupOptions options;
        private const int CardHeight = 300;

        private DarkProgressBar progressBar;
        private Label progressLabel;

        public SetupWizardForm(SetupOptions options, bool uninstall)
        {
            this.options = options;
            Text = Program.ProductName + " " + (Program.Edition + " v").TrimStart() + Program.ProductVersion + " Setup";
            FormBorderStyle = FormBorderStyle.FixedDialog;
            MaximizeBox = false;
            MinimizeBox = true;
            StartPosition = FormStartPosition.CenterScreen;
            ClientSize = new Size(580, 478);
            Font = new Font("Segoe UI", 9.5f);
            BackColor = Theme.Background;
            ForeColor = Theme.Text;

            try
            {
                Icon exeIcon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
                if (exeIcon != null) Icon = exeIcon;
            }
            catch
            {
            }

            var headerPanel = new Panel
            {
                Dock = DockStyle.Top,
                Height = 82,
                BackColor = Theme.Panel
            };

            var logoBox = new PictureBox
            {
                Location = new Point(22, Program.Edition.Length > 0 ? 8 : 17),
                Size = new Size(48, 48),
                SizeMode = PictureBoxSizeMode.Zoom,
                BackColor = Color.Transparent,
                Image = LoadBrandLogo()
            };
            headerPanel.Controls.Add(logoBox);
            if (Program.Edition.Length > 0)
                headerPanel.Controls.Add(new Label
                {
                    Text = Program.Edition,
                    Font = new Font("Segoe UI", 8.5f),
                    ForeColor = Theme.Secondary,
                    BackColor = Color.Transparent,
                    TextAlign = ContentAlignment.MiddleCenter,
                    Location = new Point(12, 56),
                    Size = new Size(68, 18)
                });

            headerTitle = new Label
            {
                AutoSize = true,
                Font = new Font("Segoe UI", 13f, FontStyle.Bold),
                ForeColor = Theme.Text,
                BackColor = Color.Transparent,
                Location = new Point(82, 16)
            };
            headerSubtitle = new Label
            {
                AutoSize = true,
                Font = new Font("Segoe UI", 9f),
                ForeColor = Theme.Secondary,
                BackColor = Color.Transparent,
                Location = new Point(84, 45)
            };
            headerPanel.Controls.Add(headerTitle);
            headerPanel.Controls.Add(headerSubtitle);

            var topDivider = new Panel
            {
                Dock = DockStyle.Top,
                Height = 1,
                BackColor = Theme.Border
            };

            var footerPanel = new Panel
            {
                Dock = DockStyle.Bottom,
                Height = 58,
                BackColor = Theme.Panel
            };
            var bottomDivider = new Panel
            {
                Dock = DockStyle.Top,
                Height = 1,
                BackColor = Theme.Border
            };
            footerPanel.Controls.Add(bottomDivider);

            uninstallButton = CreateStyledButton("Uninstall", 102, 32, false);
            uninstallButton.Location = new Point(22, 14);
            uninstallButton.Visible = false;
            uninstallButton.Enabled = false;
            uninstallButton.ForeColor = Theme.Danger;
            uninstallButton.FlatAppearance.BorderColor = Color.FromArgb(120, 62, 72);

            backButton = CreateStyledButton("< Back", 92, 32, false);
            backButton.Location = new Point(262, 14);

            nextButton = CreateStyledButton("Next >", 96, 32, true);
            nextButton.Location = new Point(362, 14);

            cancelButton = CreateStyledButton("Cancel", 92, 32, false);
            cancelButton.Location = new Point(466, 14);

            uninstallButton.Click += (s, e) => OnUninstall();
            backButton.Click += (s, e) => OnBack();
            nextButton.Click += (s, e) => OnNext();
            cancelButton.Click += (s, e) => Close();

            footerPanel.Controls.Add(uninstallButton);
            footerPanel.Controls.Add(backButton);
            footerPanel.Controls.Add(nextButton);
            footerPanel.Controls.Add(cancelButton);
            AcceptButton = nextButton;

            contentPanel = new Panel
            {
                Dock = DockStyle.Fill,
                BackColor = Theme.Background
            };

            Controls.Add(contentPanel);
            Controls.Add(topDivider);
            Controls.Add(headerPanel);
            Controls.Add(footerPanel);

            BuildDestinationControls(options.Folder);

            Activated += (s, e) =>
            {
                if (currentPage == Page.Welcome || currentPage == Page.Destination) RefreshFolderStatus();
            };

            ShowPage(uninstall ? Page.Destination : Page.Welcome);
            // An update already has every answer it needs.
            if (options.Update) Shown += (s, e) => InstallNow();
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            try
            {
                int dark = 1;
                DwmSetWindowAttribute(Handle, 20, ref dark, sizeof(int));
            }
            catch
            {
            }
        }

        private static Button CreateStyledButton(string text, int width, int height, bool primary)
        {
            var btn = new Button
            {
                Text = text,
                Size = new Size(width, height),
                FlatStyle = FlatStyle.Flat,
                BackColor = primary ? Theme.PrimaryButton : Theme.Control,
                ForeColor = primary ? Theme.OnAccent : Theme.Text,
                Cursor = Cursors.Hand,
                UseVisualStyleBackColor = false
            };
            btn.FlatAppearance.BorderSize = 1;
            btn.FlatAppearance.BorderColor = primary ? Theme.Accent : Theme.Border;
            btn.FlatAppearance.MouseOverBackColor = primary ? Theme.PrimaryHover : Theme.ControlHover;
            btn.FlatAppearance.MouseDownBackColor = primary ? Theme.PrimaryHover : Theme.Selection;
            return btn;
        }

        // Given the form's font here, so its height is right before it is on screen.
        private Label SummaryText(string text)
        {
            return new Label { Text = text, Font = Font, AutoSize = true, MaximumSize = new Size(494, 0), ForeColor = Theme.Text, Margin = Padding.Empty, UseMnemonic = false };
        }

        // "Press F4 or hold [picture] D-pad Up to open the menu", with the app's own picture of the button.
        private Control MenuStep()
        {
            var row = new FlowLayoutPanel { AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, WrapContents = false };
            row.Controls.Add(SummaryText("  2.  Press F4 or hold"));
            Image picture = PayloadPicture("KenneyPlayStation/playstation_dpad_up.png");
            if (picture != null) // As tall as the letters beside it, and centred on them.
                row.Controls.Add(new PictureBox { Image = ButtonArt(picture, 14), Size = new Size(14, 14), Margin = new Padding(4, 2, 1, 0) });
            row.Controls.Add(SummaryText("D-pad Up to open the menu."));
            return row;
        }

        // The button without the empty edge around it, its pressed arm in the Menu Color, scaled cleanly to size.
        private static Image ButtonArt(Image picture, int side)
        {
            using (var source = new Bitmap(picture))
            {
                int left = source.Width, top = source.Height, right = -1, bottom = -1;
                for (int y = 0; y < source.Height; ++y)
                    for (int x = 0; x < source.Width; ++x)
                    {
                        Color pixel = source.GetPixel(x, y);
                        if (pixel.A <= 16) continue;
                        left = Math.Min(left, x); top = Math.Min(top, y);
                        right = Math.Max(right, x); bottom = Math.Max(bottom, y);
                        if (pixel.R > pixel.G + 40 && pixel.R > pixel.B + 40) source.SetPixel(x, y, Color.FromArgb(pixel.A, Theme.Accent));
                    }
                var art = new Bitmap(side, side);
                if (right < 0) return art;
                using (var g = Graphics.FromImage(art))
                {
                    g.InterpolationMode = System.Drawing.Drawing2D.InterpolationMode.HighQualityBicubic;
                    g.PixelOffsetMode = System.Drawing.Drawing2D.PixelOffsetMode.HighQuality;
                    g.DrawImage(source, new Rectangle(0, 0, side, side), Rectangle.FromLTRB(left, top, right + 1, bottom + 1), GraphicsUnit.Pixel);
                }
                return art;
            }
        }

        private static Image PayloadPicture(string name)
        {
            using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(Program.PayloadResourceName))
            {
                if (stream == null) return null;
                using (var archive = new ZipArchive(stream, ZipArchiveMode.Read))
                    foreach (var entry in archive.Entries)
                        if (entry.FullName.Replace('\\', '/').EndsWith(name, StringComparison.OrdinalIgnoreCase))
                            using (var file = entry.Open())
                            using (var copy = new MemoryStream())
                            {
                                file.CopyTo(copy);
                                copy.Position = 0;
                                using (var source = new Bitmap(copy)) return new Bitmap(source);
                            }
            }
            return null;
        }

        private static Image LoadBrandLogo()
        {
            try
            {
                Stream stream = Assembly.GetExecutingAssembly().GetManifestResourceStream(Program.LogoResourceName);
                if (stream == null) return null;
                using (stream)
                using (var src = new Bitmap(stream))
                {
                    // The white artwork in the Menu Color with darker outlines, as on the app's icon.
                    var picture = new Bitmap(src.Width, src.Height);
                    using (var g = Graphics.FromImage(picture))
                    using (var attributes = new System.Drawing.Imaging.ImageAttributes())
                    {
                        const float lines = .5f, faces = .7f;
                        float r = Theme.Accent.R / 255f, green = Theme.Accent.G / 255f, b = Theme.Accent.B / 255f;
                        attributes.SetColorMatrix(new System.Drawing.Imaging.ColorMatrix(new[]
                        {
                            new[] { r * faces, green * faces, b * faces, 0, 0 }, new float[5], new float[5], new float[] { 0, 0, 0, 1, 0 },
                            new[] { r * lines, green * lines, b * lines, 0, 1 }
                        }));
                        g.DrawImage(src, new Rectangle(0, 0, src.Width, src.Height), 0, 0, src.Width, src.Height, GraphicsUnit.Pixel, attributes);
                    }
                    return picture;
                }
            }
            catch
            {
                return null;
            }
        }
        private void BuildDestinationControls(string detectedPath)
        {
            folderBox = new TextBox
            {
                Text = detectedPath,
                Location = new Point(16, 48),
                Size = new Size(412, 24),
                BackColor = Theme.Background,
                ForeColor = Theme.Text,
                BorderStyle = BorderStyle.FixedSingle
            };
            folderBox.TextChanged += (s, e) => RefreshFolderStatus();

            autoLoadCheck = new CheckBox
            {
                Text = "Load Ascend when Rocket League starts",
                Checked = true,
                AutoSize = true,
                ForeColor = Theme.Text,
                Location = new Point(16, 122)
            };
            Func<string, int, int, bool, CheckBox> check = (text, x, y, on) => new CheckBox
            {
                Text = text, Checked = on, AutoSize = true, ForeColor = Theme.Text, Location = new Point(x, y)
            };
            launcherCheck = check("Install Ascend app (switch modes and save online replays)", 16, 148, options.Launcher);
            desktopCheck = check("Add a desktop shortcut", 36, 174, options.DesktopShortcut);
            startupCheck = check("Start Ascend with Windows", 36, 200, options.StartWithWindows);
            launcherCheck.CheckedChanged += (s, e) => desktopCheck.Enabled = startupCheck.Enabled = launcherCheck.Checked;
            openCheck = check("Open Ascend app", 18, CardHeight - 34, true);
            bakkesModLink = CreateBakkesModLink(418, 78);
            welcomeBakkesLink = CreateBakkesModLink(418, 250);

            removeUserDataCheck = new CheckBox
            {
                Text = "Also remove all " + Program.ProductName + " files (settings, records, stats and progress)",
                Checked = false,
                AutoSize = true,
                ForeColor = Theme.Secondary,
                Location = new Point(16, 240)
            };

            folderStatusLabel = new Label
            {
                Location = new Point(16, 78),
                Size = new Size(396, 38),
                ForeColor = Theme.Secondary
            };
            welcomeBakkesLabel = new Label
            {
                Location = new Point(18, 250),
                Size = new Size(394, 38),
                ForeColor = Theme.Danger,
                Text = "BakkesMod wasn't found. Install it and open it once first,\nor choose its folder on the next step.",
                Visible = false
            };
        }

        private LinkLabel CreateBakkesModLink(int x, int y)
        {
            var link = new LinkLabel
            {
                Text = "Get BakkesMod",
                AutoSize = true,
                LinkColor = Theme.Accent,
                ActiveLinkColor = Theme.Text,
                VisitedLinkColor = Theme.Accent,
                Location = new Point(x, y),
                Visible = false
            };
            link.LinkClicked += (s, e) => OpenBakkesModDownload(this);
            return link;
        }

        private static void OpenBakkesModDownload(IWin32Window owner)
        {
            try
            {
                using (Process.Start(new ProcessStartInfo(Program.BakkesModDownloadUrl) { UseShellExecute = true })) { }
            }
            catch (Exception ex)
            {
                MessageBox.Show(owner,
                    "Open " + Program.BakkesModDownloadUrl + " in your browser to install BakkesMod.\n\n" + ex.Message,
                    Program.ProductName + " Setup", MessageBoxButtons.OK, MessageBoxIcon.Information);
            }
        }

        private void RefreshFolderStatus()
        {
            if (folderStatusLabel == null || folderBox == null) return;
            string path = folderBox.Text.Trim();
            string plugins = Path.Combine(path, "plugins");
            bool hasPlugins = Directory.Exists(plugins);
            bool pluginInstalled = InstallerCore.IsInstalled(path);
            bool installed = pluginInstalled || LauncherSetup.IsInstalled();

            if (hasPlugins)
            {
                folderStatusLabel.ForeColor = Theme.Success;
#if PLAYTEST
                bool hasOtherAscend = !pluginInstalled && File.Exists(Path.Combine(plugins, "AscendTraining.dll"));
                folderStatusLabel.Text = pluginInstalled
                    ? "BakkesMod found. " + Program.ProductName + " is already installed here."
                    : hasOtherAscend
                        ? "BakkesMod found. Your existing Ascend plugin will be backed up."
                        : "BakkesMod found.";
#else
                folderStatusLabel.Text = pluginInstalled
                    ? "BakkesMod found. Ascend is already installed here."
                    : "BakkesMod found.";
#endif
            }
            else
            {
                folderStatusLabel.ForeColor = Theme.Danger;
                folderStatusLabel.Text = "BakkesMod isn't in this folder. Ascend needs it to run.\nInstall it and open it once, or choose its folder.";
            }

            bakkesModLink.Visible = !hasPlugins;
            if (welcomeBakkesLabel != null) welcomeBakkesLabel.Visible = !hasPlugins;
            if (welcomeBakkesLink != null) welcomeBakkesLink.Visible = !hasPlugins;

            if (currentPage == Page.Welcome || currentPage == Page.Destination)
            {
                uninstallButton.Visible = installed;
                uninstallButton.Enabled = installed;
                if (removeUserDataCheck != null)
                {
                    removeUserDataCheck.Visible = installed;
                }
            }
        }

        private Panel CreateCard(int x, int y, int width, int height)
        {
            var card = new Panel
            {
                Location = new Point(x, y),
                Size = new Size(width, height),
                BackColor = Theme.Panel
            };
            card.Paint += (s, e) =>
            {
                using (var pen = new Pen(Theme.Border))
                {
                    e.Graphics.DrawRectangle(pen, 0, 0, card.Width - 1, card.Height - 1);
                }
            };
            return card;
        }

        private void ShowPage(Page page, ActionResult result = null)
        {
            currentPage = page;
            contentPanel.Controls.Clear();

            if (page == Page.Welcome)
            {
                headerTitle.Text = Program.ProductName;
                headerSubtitle.Text = "Version " + Program.ProductVersion;

                var card = CreateCard(22, 18, 536, CardHeight);
                var intro = new Label
                {
                    Location = new Point(18, 16),
                    Size = new Size(500, 224),
                    ForeColor = Theme.Text,
                    Text =
                        Program.ProductName + " is a training plugin for Rocket League. It runs through BakkesMod in offline play.\n\n" +
                        "This installs:\n" +
                        "  -  The " + Program.ProductName + " plugin, with its shots, lessons and artwork\n" +
                        "  -  The " + Program.ProductName + " app, to switch modes and save online replays\n\n" +
                        "Updating keeps your settings, records and progress.\n\n" +
                        "Close Rocket League first."
                };
                card.Controls.Add(intro);
                card.Controls.Add(welcomeBakkesLabel);
                card.Controls.Add(welcomeBakkesLink);
                contentPanel.Controls.Add(card);

                backButton.Enabled = false;
                nextButton.Enabled = true;
                nextButton.Text = "Next >";
                cancelButton.Enabled = true;
                cancelButton.Text = "Cancel";
                RefreshFolderStatus();
            }
            else if (page == Page.Destination)
            {
                headerTitle.Text = "Install " + Program.ProductName;
                headerSubtitle.Text = "Choose where BakkesMod is and what to install.";

                var card = CreateCard(22, 18, 536, CardHeight);
                var label = new Label
                {
                    Location = new Point(16, 22),
                    Size = new Size(504, 22),
                    ForeColor = Theme.Text,
                    Text =
                        "BakkesMod folder"
                };
                var browseBtn = CreateStyledButton("Browse...", 88, 26, false);
                browseBtn.Location = new Point(432, 47);
                browseBtn.Click += (s, e) =>
                {
                    using (var dlg = new FolderBrowserDialog())
                    {
                        dlg.Description = "Select your BakkesMod folder (contains plugins and data folders)";
                        if (Directory.Exists(folderBox.Text)) dlg.SelectedPath = folderBox.Text;
                        if (dlg.ShowDialog(this) == DialogResult.OK)
                        {
                            folderBox.Text = dlg.SelectedPath;
                        }
                    }
                };

                card.Controls.Add(label);
                card.Controls.Add(folderBox);
                card.Controls.Add(browseBtn);
                card.Controls.Add(folderStatusLabel);
                card.Controls.Add(bakkesModLink);
                card.Controls.Add(autoLoadCheck);
                card.Controls.Add(launcherCheck);
                card.Controls.Add(desktopCheck);
                card.Controls.Add(startupCheck);
                card.Controls.Add(removeUserDataCheck);
                contentPanel.Controls.Add(card);

                backButton.Enabled = true;
                nextButton.Enabled = true;
                nextButton.Text = "Install";
                cancelButton.Enabled = true;
                cancelButton.Text = "Cancel";
                RefreshFolderStatus();
            }
            else if (page == Page.Working)
            {
                headerTitle.Text = "Applying Changes";
                headerSubtitle.Text = "Please wait while Ascend updates your BakkesMod folder.";

                var card = CreateCard(22, 18, 536, CardHeight);
                progressLabel = new Label
                {
                    Location = new Point(18, 72),
                    Size = new Size(500, 26),
                    ForeColor = Theme.Text,
                    Text = "Preparing..."
                };
                progressBar = new DarkProgressBar
                {
                    Location = new Point(18, 108),
                    Size = new Size(500, 22),
                    Value = 0
                };
                card.Controls.Add(progressLabel);
                card.Controls.Add(progressBar);
                contentPanel.Controls.Add(card);

                uninstallButton.Visible = false;
                backButton.Enabled = false;
                nextButton.Enabled = false;
                cancelButton.Enabled = false;
            }
            else if (page == Page.Finish)
            {
                bool uninstalled = result != null && result.IsUninstall;
                headerTitle.Text = uninstalled ? "Uninstall Complete" : "Installation Complete";
                headerSubtitle.Text = uninstalled
                    ? Program.ProductName + " was removed."
                    : Program.ProductName + " v" + Program.ProductVersion + " is ready to play.";

                var card = CreateCard(22, 18, 536, CardHeight);
                string body, after = "";
                if (uninstalled)
                {
                    bool restored = result != null && result.PriorPluginRestored;
                    body = restored
                        ? Program.ProductName + " has been uninstalled:\n\n" +
                          "  - Removed " + Program.ProductName + " app and shortcuts\n" +
                          "  - Restored your previous Ascend plugin in BakkesMod\n" +
                          (result.UserDataRemoved
                              ? "  - Removed all saved " + Program.ProductName + " files (settings, records, stats, progress and workshop maps).\n"
                              : "  - Kept your saved settings, records, stats and progress.\n")
                        : Program.ProductName + " has been uninstalled:\n\n" +
                          "  - Files removed: " + result.AssetCount + "\n" +
                          "  - Removed plugin load entry from cfg\\plugins.cfg\n" +
                          (result.UserDataRemoved
                              ? "  - Removed all saved " + Program.ProductName + " files (settings, records, stats and progress).\n"
                              : "  - Kept your saved settings, records, stats and progress.\n");
                }
                else
                {
                    bool launcher = File.Exists(LauncherSetup.LaunchTarget);
                    body = (result != null && result.Warning != null ? result.Warning + "\n\n" : "") +
                        (result != null && !result.AutoLoadEnabled ? "Ascend won't load by itself. In BakkesMod's console, enter: plugin load ascendtraining\n\n" : "") +
                        "To train:\n" +
                        (launcher
                            ? "  1.  Open Ascend app and choose Play with Ascend."
                            : "  1.  Open BakkesMod, then start Rocket League without Easy Anti-Cheat.");
                    after = launcher ? "\nChoose Play Online in Ascend app when you want to queue." : "";
                }

                var summary = SummaryText(body);
                summary.Location = new Point(18, 18);
                card.Controls.Add(summary);
                if (!uninstalled)
                {
                    // A label keeps a few spare pixels under its writing. Each part overlaps them,
                    // so both steps sit one line apart.
                    const int spare = 5;
                    Control step = MenuStep();
                    step.Location = new Point(18, summary.Top + summary.PreferredHeight - spare);
                    card.Controls.Add(step);
                    step.BringToFront();
                    Label rest = SummaryText(after);
                    rest.Location = new Point(18, step.Top + step.PreferredSize.Height - spare);
                    card.Controls.Add(rest);
                }
                openCheck.Visible = !uninstalled && File.Exists(LauncherSetup.LaunchTarget);
                card.Controls.Add(openCheck);
                openCheck.BringToFront();
                contentPanel.Controls.Add(card);

                uninstallButton.Visible = false;
                backButton.Enabled = false;
                nextButton.Enabled = true;
                nextButton.Text = "Finish";
                cancelButton.Enabled = false;
            }
        }

        private void OnBack()
        {
            if (currentPage == Page.Destination)
            {
                ShowPage(Page.Welcome);
            }
        }

        private async void OnUninstall()
        {
            string targetFolder = folderBox.Text.Trim();
            bool removeUserData = removeUserDataCheck.Checked;
            if (!ConfirmUninstall(targetFolder, ref removeUserData))
            {
                return;
            }
            removeUserDataCheck.Checked = removeUserData;

            ShowPage(Page.Working);
            try
            {
                ActionResult result = await Task.Run(() =>
                    InstallerCore.Uninstall(targetFolder, removeUserData, ReportProgress));
                ShowPage(Page.Finish, result);
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message, Program.ProductName + " Setup", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                ShowPage(Page.Destination);
            }
        }

        private Form CreateDarkDialog(string title, int width, int height)
        {
            var dialog = new Form();
            dialog.Text = title;
            dialog.FormBorderStyle = FormBorderStyle.FixedDialog;
            dialog.MaximizeBox = false;
            dialog.MinimizeBox = false;
            dialog.ShowInTaskbar = false;
            dialog.StartPosition = FormStartPosition.CenterParent;
            dialog.ClientSize = new Size(width, height);
            dialog.Font = Font;
            dialog.BackColor = Theme.Background;
            dialog.ForeColor = Theme.Text;
            dialog.Icon = Icon;
            dialog.HandleCreated += (s, e) =>
            {
                try { int dark = 1; DwmSetWindowAttribute(dialog.Handle, 20, ref dark, sizeof(int)); }
                catch { }
            };
            return dialog;
        }

        private void ShowMissingBakkesModDialog(string pluginsDir)
        {
            using (var dialog = CreateDarkDialog("BakkesMod Required", 490, 206))
            {
                var messageLabel = new Label
                {
                    Location = new Point(20, 18),
                    Size = new Size(450, 118),
                    ForeColor = Theme.Text,
                    Text =
                        "BakkesMod's plugins folder was not found at:\n" + pluginsDir +
                        "\n\nInstall BakkesMod from " + Program.BakkesModDownloadUrl +
                        " and open it once first, or click Browse to select your BakkesMod folder."
                };

                var getBtn = CreateStyledButton("Get BakkesMod", 128, 32, true);
                getBtn.Location = new Point(240, 158);
                getBtn.Click += (s, e) =>
                {
                    OpenBakkesModDownload(dialog);
                    dialog.DialogResult = DialogResult.OK;
                    dialog.Close();
                };

                var closeBtn = CreateStyledButton("Close", 92, 32, false);
                closeBtn.Location = new Point(378, 158);
                closeBtn.DialogResult = DialogResult.Cancel;

                dialog.Controls.Add(messageLabel);
                dialog.Controls.Add(getBtn);
                dialog.Controls.Add(closeBtn);
                dialog.AcceptButton = getBtn;
                dialog.CancelButton = closeBtn;
                dialog.ShowDialog(this);
            }
        }

        private bool ConfirmUninstall(string targetFolder, ref bool removeUserData)
        {
            using (var dialog = CreateDarkDialog("Uninstall " + Program.ProductName, 490, 212))
            {

                string summary = "Uninstall " + Program.ProductName + " from:\n" + targetFolder;
#if PLAYTEST
                if (InstallerCore.HasPreviousDll())
                    summary += "\n\nYour previous Ascend plugin will be restored.";
#endif
                var messageLabel = new Label
                {
                    Location = new Point(20, 18),
                    Size = new Size(450, 74),
                    ForeColor = Theme.Text,
                    Text = summary
                };

                var removeAllCheck = new CheckBox
                {
                    Text = "Remove all " + Program.ProductName + " files (settings, records, stats, and maps)",
                    Checked = removeUserData,
                    AutoSize = true,
                    ForeColor = Theme.Text,
                    Location = new Point(20, 104)
                };
                var noteLabel = new Label
                {
                    Location = new Point(38, 128),
                    Size = new Size(432, 24)
                };
                Action updateNote = () =>
                {
                    noteLabel.ForeColor = removeAllCheck.Checked ? Theme.Danger : Theme.Secondary;
                    noteLabel.Text = removeAllCheck.Checked
                        ? "This deletes all saved data for " + Program.ProductName + " and can't be undone."
                        : "Unchecked keeps your saved settings, stats, and records.";
                };
                updateNote();
                removeAllCheck.CheckedChanged += (s, e) => updateNote();

                var confirmBtn = CreateStyledButton("Uninstall", 104, 32, false);
                confirmBtn.ForeColor = Theme.Danger;
                confirmBtn.FlatAppearance.BorderColor = Color.FromArgb(120, 62, 72);
                confirmBtn.Location = new Point(266, 164);
                confirmBtn.DialogResult = DialogResult.OK;

                var abortBtn = CreateStyledButton("Cancel", 92, 32, false);
                abortBtn.Location = new Point(378, 164);
                abortBtn.DialogResult = DialogResult.Cancel;

                dialog.Controls.Add(messageLabel);
                dialog.Controls.Add(removeAllCheck);
                dialog.Controls.Add(noteLabel);
                dialog.Controls.Add(confirmBtn);
                dialog.Controls.Add(abortBtn);
                dialog.AcceptButton = abortBtn;
                dialog.CancelButton = abortBtn;

                if (dialog.ShowDialog(this) != DialogResult.OK) return false;
                removeUserData = removeAllCheck.Checked;
                return true;
            }
        }

        private void OnNext()
        {
            if (currentPage == Page.Welcome)
            {
                ShowPage(Page.Destination);
                return;
            }
            if (currentPage == Page.Finish)
            {
                if (openCheck.Visible && openCheck.Checked) LauncherSetup.Open("");
                Close();
                return;
            }
            if (currentPage == Page.Destination)
            {
                string target = folderBox.Text.Trim();
                string pluginsDir = Path.Combine(target, "plugins");
                if (string.IsNullOrWhiteSpace(target) || !Directory.Exists(pluginsDir))
                {
                    RefreshFolderStatus();
                    ShowMissingBakkesModDialog(string.IsNullOrWhiteSpace(target) ? "(no folder selected)" : pluginsDir);
                    return;
                }
                options.Folder = target;
                options.AutoLoad = autoLoadCheck.Checked;
                options.Launcher = launcherCheck.Checked;
                options.DesktopShortcut = desktopCheck.Checked;
                options.StartWithWindows = startupCheck.Checked;
                InstallNow();
            }
        }

        private async void InstallNow()
        {
            ShowPage(Page.Working);
            try
            {
                ActionResult result = await Task.Run(() => InstallerCore.Install(options, ReportProgress));
                if (options.Update)
                {
                    LauncherSetup.Open(options.Then ?? "--updated");
                    Close();
                }
                else ShowPage(Page.Finish, result);
            }
            catch (DirectoryNotFoundException ex)
            {
                if (ex.Message.StartsWith("BakkesMod's plugins folder", StringComparison.Ordinal))
                {
                    string target = string.IsNullOrWhiteSpace(options.Folder) ? "(no folder selected)" : Path.Combine(options.Folder, "plugins");
                    ShowMissingBakkesModDialog(target);
                }
                else
                {
                    MessageBox.Show(this, ex.Message, Program.ProductName + " Setup", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                }
                ShowPage(Page.Destination);
            }
            catch (Exception ex)
            {
                MessageBox.Show(this, ex.Message, Program.ProductName + " Setup", MessageBoxButtons.OK, MessageBoxIcon.Warning);
                ShowPage(Page.Destination);
            }
        }

        private void ReportProgress(int pct, string msg)
        {
            if (IsDisposed) return;
            BeginInvoke((Action)(() =>
            {
                if (progressBar != null) progressBar.Value = pct;
                if (progressLabel != null) progressLabel.Text = msg;
            }));
        }
    }
}
