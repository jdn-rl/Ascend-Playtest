// The launcher without its window. The Ascend app runs it hidden and talks to it over stdin and stdout, one line per
// message with tabs between the parts. It ends when Ascend does, after putting Epic's settings back.
//
// In:  offline, online, cancel, color RRGGBB, button 0/1, matches 0/1, steam 0/1, card <title> <line>,
//      shortcuts <Ascend.exe>, desktop <Ascend.exe>, quit
// Out: stores <Epic 0/1> <Steam 0/1>, mode offline/online/closed/unknown, icon <file>, desktop 0/1,
//      switching offline/online, step <title> <detail>, done <message>, cancelled, failed <message>, match <id>
using System;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

namespace Ascend.Launcher
{
    internal sealed class Engine : Form
    {
        // Set while Ascend counts matches, so the feed is turned on even without the in-game button.
        internal static volatile bool WantsMatches;
        private readonly IHost host;
        private readonly TextReader input;
        private readonly TextWriter output;
        private readonly Image logo = Theme.Picture("Ascend.png");
        private readonly SwitchCard card;
        private readonly MatchCard message = new MatchCard();
        private readonly StatsFeed feed = new StatsFeed();
        private readonly InGameButton inGame;
        private readonly System.Windows.Forms.Timer watch = new System.Windows.Forms.Timer { Interval = 2000 };
        private CancellationTokenSource running;
        private string mode, app;
        private bool checking, quitting;
        private DateTime nextUpdateLook;
        // Tests replace these, so they never reach the download page or start an installer.
        internal Updater Updates = Updater.Create();
        internal Action<string, string> RunSetup = LauncherForm.StartSetup;
        internal Action<string> Remember = version => Preferences.AvailableUpdate = version;
#if PLAYTEST
        internal string Icons = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Ascend Playtest\Launcher");
#else
        internal string Icons = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Ascend\Launcher");
#endif
        internal string Desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        internal string Programs = Environment.GetFolderPath(Environment.SpecialFolder.Programs);

        public Engine(IHost host, TextReader input, TextWriter output)
        {
            this.host = host;
            this.input = input;
            this.output = output;
            ShowInTaskbar = false;
            float scale;
            using (var g = CreateGraphics()) scale = g.DpiX / 96f * .88f;
            card = new SwitchCard(logo, scale, Cancel);
            inGame = new InGameButton(logo, () => Start(Mode.Offline), feed);
            feed.MatchEnded += id => Tell("match", id);
            watch.Tick += (s, e) => { Look(); LookForUpdate(); };
        }

        public void Begin()
        {
            var unused = Handle;
            Tell("stores", host.Installed(Store.Epic) ? "1" : "0", host.Installed(Store.Steam) ? "1" : "0");
            try { new Switcher(host, (step, title, detail) => { }).RestoreEpicSettings(); }
            catch (Exception e) { Tell("failed", Explain(e)); }
            watch.Start();
            Look();
            LookForUpdate();
            new Thread(Listen) { IsBackground = true, Name = "Ascend" }.Start();
        }

        private void Listen()
        {
            string line;
            try
            {
                while ((line = input.ReadLine()) != null)
                {
                    string said = line;
                    BeginInvoke((Action)(() => Do(said)));
                }
                BeginInvoke((Action)Quit);      // Ascend has gone
            }
            catch (IOException) { Application.Exit(); }
            catch (InvalidOperationException) { }
        }

        internal void Do(string line)
        {
            var parts = line.Split('\t');
            string first = parts.Length > 1 ? parts[1] : "";
            bool on = first == "1";
            switch (parts[0])
            {
                case "offline": Start(Mode.Offline); break;
                case "online": Start(Mode.Online); break;
                case "cancel": Cancel(); break;
                case "update": InstallUpdate(); break;
                case "look": nextUpdateLook = DateTime.MinValue; LookForUpdate(); break;
                case "button": Preferences.ButtonInGame = on; Look(); break;
                case "steam": Preferences.PlayThroughSteam = on; break;
                case "matches": WantsMatches = on; Look(); break;
                case "card": message.Say(first, parts.Length > 2 ? parts[2] : ""); break;
                case "color": Recolor(first); break;
                case "shortcuts": app = first; Publish(); break;
                case "desktop": CreateDesktopShortcut(first); break;
                case "quit": Quit(); break;
            }
        }

        private void Tell(params string[] parts)
        {
            for (int i = 0; i < parts.Length; i++) parts[i] = (parts[i] ?? "").Replace('\t', ' ').Replace("\r", "").Replace('\n', ' ');
            lock (output)
                try { output.Write(string.Join("\t", parts) + "\n"); output.Flush(); }
                catch (IOException) { }                 // Listen notices too
                catch (ObjectDisposedException) { }
        }

        private void Start(Mode wanted)
        {
            if (running != null || quitting) return;
            running = new CancellationTokenSource();
            Follow(null);
            Tell("switching", wanted == Mode.Offline ? "offline" : "online");
            card.Begin(wanted == Mode.Offline ? "Switching to offline" : "Switching to online");
            var cancel = running.Token;
            var switcher = new Switcher(host, Progress(cancel));
            Task.Run(() => switcher.Run(wanted, cancel)).ContinueWith(task => Finished(task), TaskScheduler.FromCurrentSynchronizationContext());
        }

        private Action<Step, string, string> Progress(CancellationToken cancel)
        {
            return (step, title, detail) =>
            {
                try
                {
                    BeginInvoke((Action)(() =>
                    {
                        if (cancel.IsCancellationRequested) return;
                        card.Advance(step, title, detail);
                        Tell("step", title, detail);
                    }));
                }
                catch (InvalidOperationException) { }
            };
        }

        // Every 15 minutes, and whenever Ascend or the game is opened. It is one tiny file. A failed look is quiet.
        private void LookForUpdate()
        {
            if (!Updates.Enabled || running != null || quitting || DateTime.Now < nextUpdateLook) return;
            nextUpdateLook = DateTime.Now.AddMinutes(15);
            Task.Run(() => Updates.Look()).ContinueWith(task =>
            {
                if (task.IsFaulted) { var seen = task.Exception; nextUpdateLook = DateTime.Now.AddMinutes(5); return; }
                if (IsDisposed) return;
                string version = task.Result == null ? null : task.Result.Version.ToString(3);
                Remember(version);          // the game's menu offers it too
                Tell("update", version ?? "");
            }, TaskScheduler.FromCurrentSynchronizationContext());
        }

        // Setup closes Ascend itself, so this stays open in case Setup is cancelled or fails.
        private void InstallUpdate()
        {
            if (running != null || quitting) return;
            running = new CancellationTokenSource();
            Follow(null);
            Tell("switching", "update");
            card.Begin("Updating Ascend");
            var cancel = running.Token;
            var report = Progress(cancel);
            Task.Run(() => Updates.Install(host, report, RunSetup, cancel) ? "Installing the update." : "Ascend is up to date.")
                .ContinueWith(task => Finished(task), TaskScheduler.FromCurrentSynchronizationContext());
        }

        private void Finished(Task<string> task)
        {
            running.Dispose();
            running = null;
            card.End();
            if (task.IsCanceled) Tell("cancelled");
            else if (task.IsFaulted) Tell("failed", Explain(task.Exception.GetBaseException()));
            else Tell("done", task.Result);
            if (quitting) { Application.Exit(); return; }
            mode = null;
            Look();
        }

        private static string Explain(Exception e) { return e is SwitchException ? e.Message : "Something went wrong: " + e.Message; }

        private void Cancel()
        {
            if (running == null) return;
            running.Cancel();
            card.Say("Cancelling");
        }

        private void Quit()
        {
            quitting = true;
            // Finished ends it once the switch has put Epic's settings back.
            if (running != null) Cancel(); else Application.Exit();
        }

        private void Look()
        {
            if (checking || running != null || quitting) return;
            checking = true;
            Task.Run(() => { bool open = host.GameRunning; return Tuple.Create(open, open ? host.GameAntiCheat() : null); }).ContinueWith(task =>
            {
                checking = false;
                if (task.IsFaulted) { var seen = task.Exception; return; }
                if (IsDisposed || running != null || quitting) return;
                Follow(task.Result.Item2);
                string now = !task.Result.Item1 ? "closed" : task.Result.Item2 == null ? "unknown" : task.Result.Item2.Value ? "online" : "offline";
                if (now != mode) Tell("mode", mode = now);
            }, TaskScheduler.FromCurrentSynchronizationContext());
        }

        // The button and the match count both belong to a game with anti-cheat on.
        private void Follow(bool? antiCheat)
        {
            inGame.Enable(antiCheat == true && Preferences.ButtonInGame);
            feed.Want(antiCheat == true && WantsMatches, StatsFeed.Matches);
        }

        private void Recolor(string hex)
        {
            int value;
            if (!int.TryParse(hex, System.Globalization.NumberStyles.HexNumber, null, out value)) return;
            var color = Color.FromArgb(255, Color.FromArgb(value));
            if (color == Theme.Accent && app == null) return;
            Theme.Accent = color;
            card.Invalidate(true);
            inGame.Invalidate();
            Publish();
        }

        // The Start menu entry, with its icon in the Menu Color. The tray and window use the same file.
        private void Publish()
        {
            if (app == null) return;
            Try(() =>
            {
                using (var picture = Theme.LogoPicture(logo, 64))
                {
                    string image = StartMenu.Publish(Programs, Icons, app, Theme.Accent, Theme.IconFile(logo), picture, Desktop);
                    StartMenu.NameNotifications(image);
                    Tell("icon", Path.ChangeExtension(image, ".ico"));
                }
            });
            Tell("desktop", File.Exists(Path.Combine(Desktop, StartMenu.Name)) ? "1" : "0");
        }

        private void CreateDesktopShortcut(string target)
        {
            string problem = Try(() => StartMenu.PublishDesktop(Desktop, Icons, target, Theme.Accent, Theme.IconFile(logo)));
            if (problem == null) Tell("desktop", "1"); else Tell("failed", "Couldn't create the desktop shortcut: " + problem);
        }

        private static string Try(Action action)
        {
            try { action(); return null; }
            catch (IOException e) { return e.Message; }
            catch (UnauthorizedAccessException e) { return e.Message; }
            catch (COMException e) { return e.Message; }
            catch (TargetInvocationException e) { return e.Message; }
        }

        protected override void SetVisibleCore(bool visible) { base.SetVisibleCore(false); }

        protected override void Dispose(bool disposing)
        {
            if (disposing) { inGame.Dispose(); card.Dispose(); message.Dispose(); watch.Dispose(); feed.Want(false, StatsFeed.Matches); logo.Dispose(); }
            base.Dispose(disposing);
        }

        // Quit can come while the launch is still being undone, so the message loop runs without a main window.
        public static int Run()
        {
            StartMenu.UseHub();
            var utf8 = new UTF8Encoding(false);
            using (var input = new StreamReader(Console.OpenStandardInput(), utf8))
            using (var output = new StreamWriter(Console.OpenStandardOutput(), utf8))
            using (var engine = new Engine(new WindowsHost(), input, output))
            {
                engine.Begin();
                Application.Run();
            }
            return 0;
        }
    }
}
