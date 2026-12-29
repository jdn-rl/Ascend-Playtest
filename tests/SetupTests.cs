// Installs, updates and uninstalls into a temporary folder, then draws Setup's pages for review.
using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Windows.Forms;
using Microsoft.Win32;

namespace AscendSetup
{
    internal static class SetupTests
    {
        private static int failures;
        private static void Check(bool ok, string what)
        {
            if (!ok) failures++;
            Console.WriteLine((ok ? "ok    " : "FAIL  ") + what);
        }

        private static string Try(Action action)
        {
            try { action(); return ""; }
            catch (Exception e) { return e.Message; }
        }

        [STAThread]
        private static int Main(string[] args)
        {
            string root = args[0], mod = Path.Combine(root, "bakkesmod"), dll = Path.Combine(mod, @"plugins\AscendTraining.dll");
            string asked = Path.Combine(root, "asked.txt"), answer = Path.Combine(root, "answer.txt");
            string devRecords = Path.Combine(mod, @"data\AscendStats.txt");
#if PLAYTEST
            string records = Path.Combine(mod, @"data\AscendPlaytest\AscendStats.txt");
            Directory.CreateDirectory(Path.GetDirectoryName(records));
#else
            string records = devRecords;
#endif
            LauncherSetup.Testing = true;
            LauncherSetup.Folder = Path.Combine(root, "programs");
            LauncherSetup.DataFolder = Path.Combine(root, "local");
            LauncherSetup.SharedDataFolder = Path.Combine(root, "shared-playtest");
            LauncherSetup.ReplaysDataFolder = Path.Combine(root, "replays-playtest");
            LauncherSetup.AppKey = @"Software\Ascend\SetupTests";
            var options = new SetupOptions { Folder = mod };
            string missingMessage = Try(() => InstallerCore.Install(options, null));
            Check(missingMessage.StartsWith("BakkesMod's plugins folder") && missingMessage.Contains(Program.BakkesModDownloadUrl),
                "says so with download link when BakkesMod is missing");
            using (var form = new SetupWizardForm(new SetupOptions { Folder = @"C:\Nowhere" }, false))
            {
                form.ShowInTaskbar = false; form.StartPosition = FormStartPosition.Manual; form.Location = new Point(-4000, -4000);
                form.Show();
                var destLink = (LinkLabel)typeof(SetupWizardForm).GetField("bakkesModLink", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(form);
                var welcomeLink = (LinkLabel)typeof(SetupWizardForm).GetField("welcomeBakkesLink", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(form);
                Check(destLink.Visible && welcomeLink.Visible && destLink.VisitedLinkColor == Theme.Accent && welcomeLink.VisitedLinkColor == Theme.Accent,
                    "shows Get BakkesMod links on Welcome and Destination when BakkesMod is missing");
            }
            foreach (var folder in new[] { "plugins", "data", "cfg" }) Directory.CreateDirectory(Path.Combine(mod, folder));
            string config = Path.Combine(mod, @"cfg\plugins.cfg");
            File.WriteAllText(config, "plugin load other\r\n");
            File.WriteAllText(devRecords, "dev records");
            if (records != devRecords) File.WriteAllText(records, "my records");
            else File.WriteAllText(records, "my records");
            File.WriteAllText(dll, "older plugin");
            using (var form = new SetupWizardForm(new SetupOptions { Folder = mod }, false))
            {
                form.ShowInTaskbar = false; form.StartPosition = FormStartPosition.Manual; form.Location = new Point(-4000, -4000);
                form.Show();
                var uninstallField = typeof(SetupWizardForm).GetField("uninstallButton", BindingFlags.Instance | BindingFlags.NonPublic);
                var destLink = (LinkLabel)typeof(SetupWizardForm).GetField("bakkesModLink", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(form);
                var welcomeLink = (LinkLabel)typeof(SetupWizardForm).GetField("welcomeBakkesLink", BindingFlags.Instance | BindingFlags.NonPublic).GetValue(form);
                Check(!destLink.Visible && !welcomeLink.Visible, "hides Get BakkesMod links when BakkesMod is found");
#if PLAYTEST
                Check(!((Button)uninstallField.GetValue(form)).Visible, "hides Uninstall when only a non-playtest plugin is present");
#else
                Check(((Button)uninstallField.GetValue(form)).Visible, "shows Uninstall when Ascend is already installed");
#endif
            }
            File.Delete(dll);
            using (var form = new SetupWizardForm(new SetupOptions { Folder = mod }, false))
            {
                form.ShowInTaskbar = false; form.StartPosition = FormStartPosition.Manual; form.Location = new Point(-4000, -4000);
                form.Show();
                var uninstallField = typeof(SetupWizardForm).GetField("uninstallButton", BindingFlags.Instance | BindingFlags.NonPublic);
                Check(!((Button)uninstallField.GetValue(form)).Visible, "hides Uninstall when nothing is installed");
            }
            File.WriteAllText(dll, "older plugin");

            string retired = Path.Combine(mod, @"data\Sensei\SenseiVoice.pak");
            Directory.CreateDirectory(Path.GetDirectoryName(retired));
            File.WriteAllText(retired, "old");
            var result = InstallerCore.Install(options, null);
            Check(!File.Exists(retired), "removes files that are no longer used");
#if PLAYTEST
            Check(File.ReadAllText(dll).Contains("_PLAYTEST") && File.Exists(Path.Combine(mod, @"data\Sensei\Sensei.png")), "installs the playtest plugin and its files");
            Check(File.ReadAllText(LauncherSetup.PreviousDll) == "older plugin", "backs up the existing non-playtest plugin");
            using (var form = new SetupWizardForm(new SetupOptions { Folder = mod }, false))
            {
                form.ShowInTaskbar = false; form.StartPosition = FormStartPosition.Manual; form.Location = new Point(-4000, -4000);
                form.Show();
                var uninstallField = typeof(SetupWizardForm).GetField("uninstallButton", BindingFlags.Instance | BindingFlags.NonPublic);
                Check(((Button)uninstallField.GetValue(form)).Visible, "shows Uninstall once playtest is installed");
            }
#else
            Check(File.ReadAllText(dll).StartsWith("plugin") && File.Exists(Path.Combine(mod, @"data\Sensei\Sensei.png")), "installs the plugin and its files");
#endif
            Check(File.ReadAllText(records) == "my records", "an update keeps saved data");
            Check(File.ReadAllText(config) == "plugin load other\r\nplugin load ascendtraining\r\n", "loads with BakkesMod, beside other plugins");
            Check(File.Exists(LauncherSetup.Executable) && File.ReadAllText(asked) == "--setup\n", "installs the launcher, with no desktop shortcut or startup unless asked");
            Check(result.Warning == null, "no warning when Rocket League is found");
            using (var key = Registry.CurrentUser.OpenSubKey(LauncherSetup.AppKey))
                Check(key != null && (string)key.GetValue("DisplayVersion") == Program.ProductVersion && ((string)key.GetValue("UninstallString")).EndsWith("Setup.exe\" --uninstall")
                    && File.Exists(Path.Combine(LauncherSetup.Folder, "Setup.exe")), "Windows can list and uninstall it");
            Check(InstallerCore.ResolveBakkesModFolder() == mod, "the next Setup remembers the BakkesMod folder");

            File.WriteAllText(Path.Combine(LauncherSetup.Folder, "Setup.exe"), "another version");
            File.Delete(asked);
            File.WriteAllText(answer, "2");
            result = InstallerCore.Install(new SetupOptions { Folder = mod, DesktopShortcut = true, StartWithWindows = true }, null);
            Check(File.ReadAllText(asked) == "--setup --desktop-shortcut --startup\n", "passes on the shortcut and startup choices");
            Check(result.Warning != null && result.Warning.StartsWith("Rocket League wasn't found"), "warns, but still installs, without Rocket League");
            Check(File.ReadAllText(LauncherSetup.PreviousSetup) == "another version", "keeps the version before this one");

            File.WriteAllText(dll, "working plugin");
            string blocked = Path.Combine(mod, @"data\Ascend.png");
            using (File.Open(blocked, FileMode.Open, FileAccess.Read, FileShare.None))
                Check(Try(() => InstallerCore.Install(options, null)).Length > 0 && File.ReadAllText(dll) == "working plugin", "a failed update puts the working plugin back");

            File.WriteAllText(answer, "1");
            Check(Try(() => InstallerCore.Uninstall(mod, false, null)).Contains("Epic Games") && File.Exists(LauncherSetup.Executable) && File.Exists(dll),
                "uninstalling stops, with nothing removed, if Epic's settings can't be put back");
            File.Delete(answer);
            File.Delete(asked);
#if PLAYTEST
            InstallerCore.Uninstall(mod, false, null);
            Check(File.ReadAllText(asked) == "--remove\n" && !Directory.Exists(LauncherSetup.Folder) && File.ReadAllText(dll) == "older plugin", "uninstalling playtest restores the prior plugin");
            Check(File.ReadAllText(config) == "plugin load other\r\nplugin load ascendtraining\r\n", "keeps BakkesMod load line when restoring prior plugin");
            File.Delete(dll);
            File.Delete(asked);
            InstallerCore.Install(options, null);
            File.Delete(asked);
            InstallerCore.Uninstall(mod, false, null);
            Check(File.ReadAllText(asked) == "--remove\n" && !Directory.Exists(LauncherSetup.Folder) && !File.Exists(dll), "uninstalling playtest removes plugin when none existed before");
#else
            InstallerCore.Uninstall(mod, false, null);
            Check(File.ReadAllText(asked) == "--remove\n" && !Directory.Exists(LauncherSetup.Folder) && !File.Exists(dll), "uninstalls the plugin and launcher");
#endif
            Check(File.ReadAllText(records) == "my records" && File.ReadAllText(config) == "plugin load other\r\n", "uninstalling keeps saved data and other plugins");
            Check(Registry.CurrentUser.OpenSubKey(LauncherSetup.AppKey) == null, "Windows no longer lists it");
            InstallerCore.Install(new SetupOptions { Folder = mod, Launcher = false }, null);
            Check(!Directory.Exists(LauncherSetup.Folder), "the launcher can be left out");
            InstallerCore.Uninstall(mod, true, null);
            Check(!File.Exists(records), "saved data goes only when asked");
#if PLAYTEST
            Check(File.ReadAllText(devRecords) == "dev records", "removing playtest user data keeps dev records untouched");
#endif

            Application.EnableVisualStyles();
            var review = Directory.CreateDirectory(Path.Combine(root, "review")).FullName;
            foreach (var found in new[] { true, false })
                using (var form = new SetupWizardForm(new SetupOptions { Folder = found ? mod : @"C:\Nowhere" }, false))
                {
                    form.ShowInTaskbar = false;
                    form.StartPosition = FormStartPosition.Manual;
                    form.Location = new Point(-4000, -4000);
                    form.Show();
                    var show = typeof(SetupWizardForm).GetMethod("ShowPage", BindingFlags.Instance | BindingFlags.NonPublic);
                    var pages = typeof(SetupWizardForm).GetNestedType("Page", BindingFlags.NonPublic);
                    foreach (var page in Enum.GetValues(pages).Cast<object>())
                    {
                        show.Invoke(form, new[] { page, page.ToString() == "Finish" ? new ActionResult { AutoLoadEnabled = found, Warning = found ? null : "Rocket League wasn't found in Steam or Epic Games. Install it before you open Ascend." } : null });
                        Application.DoEvents();
                        using (var picture = new Bitmap(form.Width, form.Height))
                        {
                            form.DrawToBitmap(picture, new Rectangle(Point.Empty, form.Size));
                            picture.Save(Path.Combine(review, page + (found ? "" : "-missing") + ".png"));
                        }
                    }
                }
            Console.WriteLine(failures == 0 ? "All Setup tests passed." : failures + " failed.");
            return failures;
        }
    }
}
