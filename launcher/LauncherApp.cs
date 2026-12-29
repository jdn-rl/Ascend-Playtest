// Ascend Launcher: the window, the tray icon and the --offline / --online shortcuts.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;

[assembly: AssemblyTitle("Ascend Launcher")]
[assembly: AssemblyProduct("Ascend Launcher")]

namespace Ascend.Launcher
{
    // The board style from the Ascend menu.
    internal static class Theme
    {
        public static readonly Color Background = Color.FromArgb(24, 25, 26);
        public static readonly Color Header = Color.FromArgb(36, 37, 40);
        public static readonly Color Line = Color.FromArgb(58, 60, 63);
        public static Color Accent = Preferences.MenuColor();    // follows Ascend's Menu Color
        public static readonly Color Text = Color.FromArgb(240, 240, 236);
        public static readonly Color Secondary = Color.FromArgb(184, 184, 176);
        public static readonly Color Error = Color.FromArgb(255, 138, 128);
        public static readonly Color OnAccent = Color.FromArgb(24, 25, 26);
        private static readonly PrivateFontCollection regular = LoadFont("BarlowSemiCondensed-SemiBold.ttf"), bold = LoadFont("BarlowSemiCondensed-Bold.ttf");    // the menu's fonts

        public static Font Font(float pixels, bool heavy)
        {
            var family = (heavy ? bold : regular).Families[0];
            return new Font(family, pixels, family.IsStyleAvailable(FontStyle.Regular) ? FontStyle.Regular : FontStyle.Bold, GraphicsUnit.Pixel);
        }

        // Regular face, for descriptions under a title.
        public static Font Note(float pixels)
        {
            var family = regular.Families[0];
            var style = family.IsStyleAvailable(FontStyle.Regular) ? FontStyle.Regular : FontStyle.Bold;
            return new Font(family, pixels, style, GraphicsUnit.Pixel);
        }

        // Drawn by Windows' own text engine, with ClearType, which stays sharp at these sizes.
        public static void Write(Graphics g, string text, Font font, Color color, RectangleF area, TextFormatFlags flags = TextFormatFlags.Left)
        {
            TextRenderer.DrawText(g, text, font, Rectangle.Round(area), color,
                flags | TextFormatFlags.SingleLine | TextFormatFlags.NoPadding | TextFormatFlags.NoPrefix | TextFormatFlags.PreserveGraphicsClipping);
        }

        public static Stream Resource(string name) { return Assembly.GetExecutingAssembly().GetManifestResourceStream(name); }
        public static Image Picture(string name) { return Image.FromStream(Resource(name)); }

        // Draws white artwork in a color. Its black detail lines become see-through, so it reads on any surface.
        public static void DrawIcon(Graphics g, Image icon, Rectangle area, Color color)
        {
            float fit = Math.Min((float)area.Width / icon.Width, (float)area.Height / icon.Height);
            int width = (int)(icon.Width * fit), height = (int)(icon.Height * fit);
            var target = new Rectangle(area.X + (area.Width - width) / 2, area.Y + (area.Height - height) / 2, width, height);
            using (var attributes = new ImageAttributes())
            {
                attributes.SetColorMatrix(new ColorMatrix(new[]
                {
                    new float[] { 0, 0, 0, 1, 0 }, new float[5], new float[5], new float[] { 0, 0, 0, 1, 0 },
                    new[] { color.R / 255f, color.G / 255f, color.B / 255f, -1, 1 }
                }));
                g.DrawImage(icon, target, 0, 0, icon.Width, icon.Height, GraphicsUnit.Pixel, attributes);
            }
        }

        // The bottom right corner, clear of the taskbar.
        public static void PlaceByTray(Form form)
        {
            var area = Screen.PrimaryScreen.WorkingArea;
            form.Location = new Point(area.Right - form.Width - 12, area.Bottom - form.Height - 12);
        }

        // The logo alone in the Menu Color, as wide as the icon allows. Its outlines stay solid here, only darker:
        // see-through ones would wash out the whole logo at tray size.
        public static Bitmap LogoPicture(Image logo, int side)
        {
            var picture = new Bitmap(side, side, PixelFormat.Format32bppArgb);
            using (var g = Graphics.FromImage(picture))
            using (var attributes = new ImageAttributes())
            {
                const float lines = .5f, faces = .7f;
                float r = Accent.R / 255f, b = Accent.B / 255f, green = Accent.G / 255f;
                attributes.SetColorMatrix(new ColorMatrix(new[]
                {
                    new[] { r * faces, green * faces, b * faces, 0, 0 }, new float[5], new float[5], new float[] { 0, 0, 0, 1.3f, 0 },
                    new[] { r * lines, green * lines, b * lines, 0, 1 }
                }));
                g.InterpolationMode = InterpolationMode.HighQualityBicubic;
                g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                var art = new Rectangle(165, 42, 1443, 816);      // Ascend.png without its empty edges
                int height = (int)Math.Ceiling((double)side * art.Height / art.Width);
                g.DrawImage(logo, new Rectangle(0, (side - height) / 2, side, height), art.X, art.Y, art.Width, art.Height, GraphicsUnit.Pixel, attributes);
            }
            return picture;
        }

        // The same picture at every size Windows asks for, as an .ico file.
        public static byte[] IconFile(Image logo)
        {
            int[] sides = { 16, 20, 24, 32, 40, 48, 64, 256 };
            var frames = sides.Select(side => { using (var picture = LogoPicture(logo, side)) return IconFrame(picture); }).ToArray();
            using (var file = new MemoryStream())
            using (var writer = new BinaryWriter(file))
            {
                writer.Write((ushort)0); writer.Write((ushort)1); writer.Write((ushort)sides.Length);
                int offset = 6 + 16 * sides.Length;
                for (int i = 0; i < sides.Length; i++)
                {
                    writer.Write((byte)sides[i]); writer.Write((byte)sides[i]);      // 256 is written as 0
                    writer.Write((ushort)0); writer.Write((ushort)1); writer.Write((ushort)32);
                    writer.Write(frames[i].Length); writer.Write(offset);
                    offset += frames[i].Length;
                }
                foreach (var frame in frames) writer.Write(frame);
                writer.Flush();
                return file.ToArray();
            }
        }

        // Plain pixels below 256, which every reader of icons understands, and PNG at 256.
        private static byte[] IconFrame(Bitmap picture)
        {
            int side = picture.Width;
            using (var frame = new MemoryStream())
            using (var writer = new BinaryWriter(frame))
            {
                if (side >= 256) picture.Save(frame, ImageFormat.Png);
                else
                {
                    writer.Write(40); writer.Write(side); writer.Write(side * 2);       // the height counts the mask too
                    writer.Write((ushort)1); writer.Write((ushort)32);
                    writer.Write(new byte[24]);
                    for (int y = side - 1; y >= 0; y--)
                        for (int x = 0; x < side; x++) writer.Write(picture.GetPixel(x, y).ToArgb());
                    writer.Write(new byte[(side + 31) / 32 * 4 * side]);
                }
                writer.Flush();
                return frame.ToArray();
            }
        }

        // The window and taskbar take the large sizes from this, the tray the small one.
        public static Icon LogoIcon(Image logo, int side)
        {
            using (var file = new MemoryStream(IconFile(logo))) return new Icon(file, side, side);
        }

        [DllImport("gdi32.dll")] private static extern IntPtr AddFontMemResourceEx(IntPtr font, uint length, IntPtr reserved, ref uint count);
        private static PrivateFontCollection LoadFont(string name)
        {
            var fonts = new PrivateFontCollection();
            using (var stream = Resource(name))
            {
                var data = new byte[stream.Length];
                stream.Read(data, 0, data.Length);
                IntPtr memory = Marshal.AllocCoTaskMem(data.Length);    // GDI+ reads it for as long as the app runs
                Marshal.Copy(data, 0, memory, data.Length);
                fonts.AddMemoryFont(memory, data.Length);
                uint count = 0;
                AddFontMemResourceEx(memory, (uint)data.Length, IntPtr.Zero, ref count);    // and GDI, for Write
            }
            return fonts;
        }
    }

    // One full-width choice. The focused or hovered row fills with the accent, like a menu row in the game.
    internal sealed class ModeRow : Control
    {
        private readonly Image icon;
        private readonly string detail;
        public bool Current;
        public Action Unhovered = () => { };
        public Func<bool> Keyboard = () => false;     // true once the player is steering with keys
        private bool hover;

        public ModeRow(string title, string detail, Image icon)
        {
            Text = title; this.detail = detail; this.icon = icon;
            AccessibleName = title; AccessibleDescription = detail; AccessibleRole = AccessibleRole.PushButton;
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer |
                     ControlStyles.Selectable | ControlStyles.ResizeRedraw, true);
            Cursor = Cursors.Hand;
        }

        protected override void OnMouseEnter(EventArgs e)
        {
            hover = true; Invalidate();
            if (Form.ActiveForm == FindForm()) Focus();     // never pull the launcher in front on hover
            base.OnMouseEnter(e);
        }
        protected override void OnMouseLeave(EventArgs e) { hover = false; Invalidate(); base.OnMouseLeave(e); Unhovered(); }
        protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
        protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
        protected override void OnEnabledChanged(EventArgs e) { Invalidate(); base.OnEnabledChanged(e); }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if (e.KeyCode == Keys.Enter || e.KeyCode == Keys.Space) { e.Handled = true; OnClick(EventArgs.Empty); }
            base.OnKeyDown(e);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            bool selected = Enabled && (hover || (Focused && Keyboard()));     // a row never lights just because it holds focus
            g.Clear(selected ? Theme.Accent : Theme.Background);
            Color ink = selected ? Theme.OnAccent : Enabled ? Theme.Text : Theme.Secondary;
            int h = Height, left = (int)(h * 1.15f);
            Theme.DrawIcon(g, icon, new Rectangle((int)(h * .25f), (int)(h * .19f), (int)(h * .66f), (int)(h * .62f)),
                selected ? Theme.OnAccent : Enabled ? Theme.Accent : Theme.Secondary);
            using (var title = Theme.Font(h * .31f, true))
            using (var body = Theme.Font(h * .23f, false))
            using (var note = Theme.Note(h * .2f))
            using (var line = new Pen(Theme.Line))
            {
                Color quiet = selected ? Theme.OnAccent : Theme.Secondary;
                Theme.Write(g, Text, title, ink, new RectangleF(left, h * .15f, Width - left, h * .4f));
                Theme.Write(g, detail, note, quiet, new RectangleF(left, h * .55f, Width - left, h * .32f));
                if (Current)
                    // Beside the title, clear of the description under it.
                    Theme.Write(g, "Now playing", body, quiet, new RectangleF(0, h * .15f, Width - h * .2f, h * .4f),
                        TextFormatFlags.Right | TextFormatFlags.VerticalCenter);
                if (!selected) g.DrawLine(line, 0, h - 1, Width, h - 1);
            }
        }
    }

    internal sealed class LauncherForm : Form
    {
        private readonly IHost host;
        private readonly ModeRow offline, online;
        private readonly Label status;
        private bool keyboardNav;
        private readonly Control focusSink;     // holds focus so no row is selected by default
        private readonly List<OptionRow> options = new List<OptionRow>();
        private readonly ActionButton desktopShortcut, updateButton;
        private readonly GearButton gear;
        private readonly Image logo = Theme.Picture("Ascend.png"), wordmark = Theme.Picture("Wordmark.png");
        private readonly SwitchCard card;
        private readonly InGameButton inGame;
        private readonly NotifyIcon tray = new NotifyIcon();
        private readonly MenuItem trayOffline, trayOnline;
        private readonly System.Windows.Forms.Timer watch = new System.Windows.Forms.Timer { Interval = 2000 };
        private readonly float scale;
        private readonly int settingsStatusTop, settingsHeight;
#if PLAYTEST
        private static readonly string LauncherDataFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Ascend Playtest\Launcher");
#else
        private static readonly string LauncherDataFolder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), @"Ascend\Launcher");
#endif
        internal string DesktopFolder = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        internal string IconDirectory = LauncherDataFolder;
        internal ActionButton DesktopShortcutButton { get { return desktopShortcut; } }
        internal bool ShowingSettings { get { return showingSettings; } }
        private CancellationTokenSource running;
        internal Updater Updates = Updater.Create();
        internal Action<string, string> RunSetup = StartSetup;
        internal Action<string> Remember = version => Preferences.AvailableUpdate = version;
        internal ActionButton UpdateButton { get { return updateButton; } }
        private Release update;
        private DateTime nextLook = DateTime.MinValue;
        private bool quitting, checking, toldAboutTray, startHidden, showQuietly, showingSettings;

        public LauncherForm(IHost host, bool startHidden)
        {
            this.host = host;
            this.startHidden = startHidden;
            using (var g = CreateGraphics()) scale = g.DpiX / 96f * .88f;
            Text = "Ascend Launcher";
            AutoScaleMode = AutoScaleMode.None;
            FormBorderStyle = FormBorderStyle.FixedSingle;
            MaximizeBox = false;
            StartPosition = FormStartPosition.Manual;
            BackColor = Theme.Background;
            ClientSize = new Size(S(520), S(284));
            DoubleBuffered = true;
            Icon = Theme.LogoIcon(logo, SystemInformation.IconSize.Width);

            focusSink = new Control { Bounds = new Rectangle(0, 0, 1, 1), BackColor = Theme.Background };
            Controls.Add(focusSink);
            offline = Row("Play with Ascend", "Train with Ascend. Anti-cheat off, BakkesMod on.", "Offline.png", 74, Mode.Offline);
            online = Row("Play Online", "Anti-cheat on. BakkesMod closes.", "Online.png", 154, Mode.Online);
            int nextTop = 78;
            Option("Start with Windows", nextTop, () => Preferences.StartWithWindows, on => Preferences.StartWithWindows = on);
            nextTop += 40;
            Option("Enable launcher overlay in pause menus (requires borderless mode)", nextTop, () => Preferences.ButtonInGame, on =>
            {
                Preferences.ButtonInGame = on;
                ShowCurrentMode();
            }, on => on ? "Allows you to switch to offline mode easily." : "To switch, click the launcher in the tray, then click Play with Ascend.");
            nextTop += 60;
            if (host.Installed(Store.Epic) && host.Installed(Store.Steam))
            {
                Option("Play through Steam", nextTop, () => Preferences.PlayThroughSteam, on => Preferences.PlayThroughSteam = on);
                nextTop += 40;
            }
            desktopShortcut = new ActionButton("Create desktop shortcut")
            {
                Bounds = new Rectangle(S(18), S(nextTop + 8), S(212), S(36)),
                Visible = false
            };
            desktopShortcut.Click += (s, e) => CreateDesktopShortcut();
            Controls.Add(desktopShortcut);
            settingsStatusTop = Math.Max(232, nextTop + 52);
            settingsHeight = settingsStatusTop + 52;
            updateButton = new ActionButton("Update") { Bounds = new Rectangle(S(300), S(14), S(152), S(36)), Visible = false };
            updateButton.Click += (s, e) => InstallUpdate();
            Controls.Add(updateButton);
            gear = new GearButton(Theme.Picture("Settings.png")) { Bounds = new Rectangle(S(464), S(10), S(44), S(44)) };
            gear.Click += (s, e) => ShowSettings(!showingSettings);
            Controls.Add(gear);
            card = new SwitchCard(logo, scale, CancelSwitch);
            inGame = new InGameButton(logo, () => Start(Mode.Offline));
            status = new Label
            {
                Bounds = new Rectangle(S(16), S(232), S(488), S(50)), ForeColor = Theme.Secondary, Font = Theme.Font(S(18), false),
                TextAlign = ContentAlignment.MiddleLeft, UseCompatibleTextRendering = false, AccessibleRole = AccessibleRole.StatusBar
            };
            Controls.Add(status);

            trayOffline = new MenuItem("Play with Ascend", (s, e) => Start(Mode.Offline));
            trayOnline = new MenuItem("Play Online", (s, e) => Start(Mode.Online));
            tray.Icon = Theme.LogoIcon(logo, SystemInformation.SmallIconSize.Width);
            tray.Text = "Ascend Launcher";
            tray.ContextMenu = new ContextMenu(new[]
            {
                trayOffline, trayOnline, new MenuItem("-"),
                new MenuItem("Open Ascend Launcher", (s, e) => OpenFromTray()), new MenuItem("Quit", (s, e) => Quit())
            });
            tray.MouseClick += (s, e) => { if (e.Button == MouseButtons.Left) OpenFromTray(); };
            tray.BalloonTipClicked += (s, e) => Reveal();
            watch.Tick += (s, e) => { ShowCurrentMode(); LookForUpdate(); };
        }

        // The tray and timer start here rather than in the constructor, so tests can draw the window alone.
        public void Begin()
        {
            var unused = Handle;    // shortcuts reach the launcher through this window even while it is hidden
            tray.Visible = true;
            watch.Start();
            Preferences.RememberLocation();
            AddToStartMenu();
            ShowCurrentMode();
            try { new Switcher(host, (step, message, detail) => { }).RestoreEpicSettings(); }
            catch (Exception e) { ShowStatus(Explain(e), true); startHidden = false; }
        }

        public void Start(Mode mode)
        {
            if (running != null || quitting) return;
            running = new CancellationTokenSource();
            inGame.Enable(false);
            trayOffline.Enabled = trayOnline.Enabled = false;
            // Only the loading card shows during a switch, and it never takes focus.
            bool wasOpen = Visible;
            card.Begin(mode == Mode.Offline ? "Switching to offline" : "Switching to online");
            Hide();
            var cancel = running.Token;
            var switcher = new Switcher(host, (step, message, detail) =>
            {
                try { BeginInvoke((Action)(() => { if (!cancel.IsCancellationRequested) card.Advance(step, message, detail); })); }
                catch (InvalidOperationException) { }
            });
            Task.Run(() => switcher.Run(mode, cancel)).ContinueWith(task => Finished(task, wasOpen), TaskScheduler.FromCurrentSynchronizationContext());
        }

        // Looks every six hours. A failed look is quiet, because nobody asked for it.
        private void LookForUpdate()
        {
            if (!Updates.Enabled || running != null || DateTime.Now < nextLook) return;
            nextLook = DateTime.Now.AddHours(6);
            Task.Run(() => Updates.Look()).ContinueWith(task =>
            {
                if (task.IsFaulted) { var seen = task.Exception; nextLook = DateTime.Now.AddMinutes(30); return; }
                if (!IsDisposed) OfferUpdate(task.Result);
            }, TaskScheduler.FromCurrentSynchronizationContext());
        }

        internal void OfferUpdate(Release found)
        {
            update = found;
            Remember(found == null ? null : found.Version.ToString(3));
            updateButton.Visible = found != null;
            if (found == null) return;
            updateButton.Text = updateButton.AccessibleName = "Update to " + found.Version.ToString(3);
            updateButton.Invalidate();
        }

        // Downloads, closes the game, then hands over to Setup, which opens this launcher again in the same mode.
        public void InstallUpdate()
        {
            if (running != null || quitting) return;
            running = new CancellationTokenSource();
            inGame.Enable(false);
            trayOffline.Enabled = trayOnline.Enabled = false;
            card.Begin("Updating Ascend");
            Hide();
            var cancel = running.Token;
            Action<Step, string, string> report = (step, message, detail) =>
            {
                try { BeginInvoke((Action)(() => { if (!cancel.IsCancellationRequested) card.Advance(step, message, detail); })); }
                catch (InvalidOperationException) { }
            };
            bool handedOver = false;
            Task.Run(() =>
            {
                handedOver = Updates.Install(host, report, RunSetup, cancel);
                return handedOver ? "" : "Ascend is up to date.";
            }).ContinueWith(task =>
            {
                if (handedOver) quitting = true;
                Finished(task, true);
            }, TaskScheduler.FromCurrentSynchronizationContext());
        }

        internal static void StartSetup(string setup, string arguments)
        {
            using (System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo(setup, arguments) { UseShellExecute = false })) { }
        }

        private void Finished(Task<string> task, bool wasOpen)
        {
            running.Dispose();
            running = null;
            trayOffline.Enabled = trayOnline.Enabled = true;
            card.End();
            if (quitting) { var seen = task.Exception; Close(); return; }
            ShowSettings(false);
            if (task.IsCanceled) { ShowStatus("Cancelled.", false); ShowQuietly(); }
            else if (task.IsFaulted)
            {
                // The game may have the screen, so point to the problem without taking focus from it.
                string message = Explain(task.Exception.GetBaseException());
                ShowStatus(message, true);
                ShowQuietly();
                if (ActiveForm != this) tray.ShowBalloonTip(10000, "Ascend Launcher", message, ToolTipIcon.Warning);
            }
            else
            {
                ShowStatus(task.Result, false);
                // Nothing opened, so the player still needs an answer.
                if (wasOpen && (task.Result.StartsWith("Already") || task.Result == "Ascend is up to date.")) ShowQuietly();
            }
            ShowCurrentMode();
        }

        private static string Explain(Exception e)
        {
            return e is SwitchException ? e.Message : "Something went wrong: " + e.Message;
        }

        private void CancelSwitch()
        {
            if (running == null) return;
            running.Cancel();
            card.Say("Cancelling");
        }

        private void ShowQuietly()
        {
            ShowSettings(false);
            startHidden = false;
            showQuietly = true;
            Show();
            showQuietly = false;
        }

        internal void ShowSettings(bool show)
        {
            if (showingSettings == show) return;
            showingSettings = show;
            offline.Visible = online.Visible = !show;
            foreach (var option in options) option.Visible = show;
            int targetHeight = S(show ? settingsHeight : 284);
            int delta = targetHeight - ClientSize.Height;
            if (delta != 0)
            {
                if (Visible)
                {
                    var area = Screen.FromControl(this).WorkingArea;
                    int nextTop = Top - delta;
                    Top = Bounds.IntersectsWith(area) ? Math.Max(area.Top, nextTop) : nextTop;
                }
                ClientSize = new Size(S(520), targetHeight);
            }
            status.Top = S(show ? settingsStatusTop : 232);
            gear.Lit = show;
            desktopShortcut.Visible = show && !HasDesktopShortcut();
            if (show) options[0].Focus(); else focusSink.Focus();     // nothing highlighted until the player picks
        }

        internal void ShowStatus(string message, bool error)
        {
            if (status.Text == message) return;
            status.ForeColor = error ? Theme.Error : Theme.Secondary;
            status.Text = message;
        }

        internal void SetCurrent(bool? antiCheat)
        {
            if (offline.Current == (antiCheat == false) && online.Current == (antiCheat == true)) return;
            offline.Current = antiCheat == false;
            online.Current = antiCheat == true;
            offline.Invalidate();
            online.Invalidate();
        }

        private void ShowCurrentMode()
        {
            if (checking || running != null) return;
            checking = true;
            Task.Run(() => host.GameRunning ? host.GameAntiCheat() : null).ContinueWith(task =>
            {
                checking = false;
                if (task.IsFaulted || IsDisposed || running != null) return;
                FollowMenuColor();
                SetCurrent(task.Result);
                inGame.Enable(task.Result == true && Preferences.ButtonInGame);
            }, TaskScheduler.FromCurrentSynchronizationContext());
        }

        protected override void OnActivated(EventArgs e)
        {
            base.OnActivated(e);
            keyboardNav = false;
            if (!showingSettings && !offline.ClientRectangle.Contains(offline.PointToClient(Cursor.Position)) && !online.ClientRectangle.Contains(online.PointToClient(Cursor.Position)))
                focusSink.Focus();
        }

        protected override bool ShowWithoutActivation { get { return showQuietly; } }

        private void Option(string text, int top, Func<bool> read, Action<bool> write, Func<bool, string> detail = null)
        {
            var row = new OptionRow(text, read, write, S(38), detail) { Bounds = new Rectangle(S(12), S(top), S(496), S(detail == null ? 38 : 58)), Visible = false };
            options.Add(row);
            Controls.Add(row);
        }

        private void FollowMenuColor()
        {
            var color = Preferences.MenuColor();
            if (color == Theme.Accent) return;
            Theme.Accent = color;
            Invalidate(true);
            inGame.Invalidate();
            var previous = tray.Icon;
            tray.Icon = Theme.LogoIcon(logo, SystemInformation.SmallIconSize.Width);
            previous.Dispose();
            previous = Icon;
            Icon = Theme.LogoIcon(logo, SystemInformation.IconSize.Width);
            previous.Dispose();
            AddToStartMenu();
        }

        // So a Windows search for "Ascend" opens the launcher, with its icon in the Menu Color.
        private void AddToStartMenu()
        {
            try
            {
                using (var picture = Theme.LogoPicture(logo, 64))
                StartMenu.NameNotifications(StartMenu.Publish(Environment.GetFolderPath(Environment.SpecialFolder.Programs),
                    IconDirectory, Application.ExecutablePath, Theme.Accent, Theme.IconFile(logo), picture, DesktopFolder));
            }
            catch (IOException) { }                     // the launcher works without its shortcut
            catch (UnauthorizedAccessException) { }
            catch (COMException) { }
            catch (TargetInvocationException) { }
        }

        // Setup's own steps, run by the launcher so there is one place that knows where everything goes.
        internal static void SetUp(bool desktop, bool startup)
        {
            string hub = Path.Combine(Path.GetDirectoryName(Application.ExecutablePath), "Ascend.exe");
            if (File.Exists(hub))
            {
                StartMenu.UseHub();
                Preferences.RememberLocation(hub);
                if (startup) Preferences.SetHubStartup(hub, true);
                try
                {
                    using (var picture = Theme.LogoPicture(Theme.Picture("Ascend.png"), 64))
                    {
                        var icon = Theme.IconFile(Theme.Picture("Ascend.png"));
                        StartMenu.NameNotifications(StartMenu.Publish(Environment.GetFolderPath(Environment.SpecialFolder.Programs),
                            LauncherDataFolder, hub, Theme.Accent, icon, picture, Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory)));
                        if (desktop)
                            StartMenu.PublishDesktop(Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory),
                                LauncherDataFolder, hub, Theme.Accent, icon);
                    }
                }
                catch (IOException) { }
                catch (UnauthorizedAccessException) { }
                catch (COMException) { }
                catch (TargetInvocationException) { }
                return;
            }
            Preferences.RememberLocation();
            if (startup || Preferences.StartWithWindows) Preferences.StartWithWindows = true;    // again even if it was on: the launcher may have moved
            using (var form = new LauncherForm(new WindowsHost(), true))
            {
                form.AddToStartMenu();
                if (desktop) form.CreateDesktopShortcut();
            }
        }

        internal static void Remove()
        {
            new Switcher(new WindowsHost(), (step, message, detail) => { }).RestoreEpicSettings();
            Preferences.Forget();
            string programs = Environment.GetFolderPath(Environment.SpecialFolder.Programs);
            string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
            StartMenu.Remove(programs, desktop, LauncherDataFolder);
            StartMenu.UseHub();
            StartMenu.Remove(programs, desktop, LauncherDataFolder);
        }

        private bool HasDesktopShortcut()
        {
            return File.Exists(Path.Combine(DesktopFolder, StartMenu.Name));
        }

        private void CreateDesktopShortcut()
        {
            try
            {
                StartMenu.PublishDesktop(DesktopFolder, IconDirectory, Application.ExecutablePath, Theme.Accent, Theme.IconFile(logo));
                ShowStatus("Desktop shortcut created.", false);
                desktopShortcut.Visible = !HasDesktopShortcut();
            }
            catch (IOException e) { ShowStatus("Couldn't create desktop shortcut: " + e.Message, true); }
            catch (UnauthorizedAccessException e) { ShowStatus("Couldn't create desktop shortcut: " + e.Message, true); }
            catch (COMException e) { ShowStatus("Couldn't create desktop shortcut: " + e.Message, true); }
            catch (TargetInvocationException e) { ShowStatus("Couldn't create desktop shortcut: " + e.Message, true); }
        }

        private ModeRow Row(string title, string detail, string icon, int top, Mode mode)
        {
            var row = new ModeRow(title, detail, Theme.Picture(icon)) { Bounds = new Rectangle(S(12), S(top), S(496), S(78)) };
            row.Click += (s, e) => Start(mode);
            row.Keyboard = () => keyboardNav;
            row.Unhovered = () => { if (!showingSettings && row.Focused) focusSink.Focus(); };     // highlight only while hovered
            Controls.Add(row);
            return row;
        }

        private int S(int pixels) { return (int)Math.Round(pixels * scale); }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            using (var header = new SolidBrush(Theme.Header)) g.FillRectangle(header, 0, 0, ClientSize.Width, S(64));
            // The logo is centered over the rows' icons and the name starts where their titles do.
            Theme.DrawIcon(g, logo, new Rectangle(S(21), S(14), S(72), S(36)), Theme.Accent);
            g.DrawImage(wordmark, new Rectangle(S(105), S(21), S(131), S(22)));
            base.OnPaint(e);
        }

        protected override bool ProcessCmdKey(ref Message message, Keys key)
        {
            if (key == Keys.Escape) { if (showingSettings) ShowSettings(false); else Hide(); return true; }
            if (key == Keys.Down || key == Keys.Up || key == Keys.Tab) keyboardNav = true;
            if (key == Keys.Down || key == Keys.Up) { SelectNextControl(ActiveControl, key == Keys.Down, true, false, true); return true; }
            return base.ProcessCmdKey(ref message, key);
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            int dark = 1;
            DwmSetWindowAttribute(Handle, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, ref dark, 4);
        }

        protected override void SetVisibleCore(bool visible)
        {
            if (startHidden) { startHidden = false; visible = false; }
            if (visible && !Visible)
                Theme.PlaceByTray(this);
            base.SetVisibleCore(visible);
        }

        protected override void OnFormClosing(FormClosingEventArgs e)
        {
            if (e.CloseReason == CloseReason.UserClosing && !quitting)
            {
                e.Cancel = true;
                Hide();
                if (!toldAboutTray)
                    tray.ShowBalloonTip(5000, "Ascend Launcher is still running", "Right-click its tray icon to switch modes or quit.", ToolTipIcon.None);
                toldAboutTray = true;
            }
            base.OnFormClosing(e);
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing) { inGame.Dispose(); card.Dispose(); tray.Dispose(); watch.Dispose(); }
            base.Dispose(disposing);
        }

        internal void Reveal()
        {
            if (running != null) return;        // the loading card is already showing
            ShowSettings(false);
            Show();
            WindowState = FormWindowState.Normal;
            Activate();
            ShowCurrentMode();
        }

        // Windows leaves its hidden-icons popup open over the launcher, even after losing focus to it.
        // Escape is what closes it, so hand it the focus and press that.
        private async void OpenFromTray()
        {
            Reveal();
            var popup = FindWindow("TopLevelWindowForOverflowXamlIsland" /* Windows 11 */, null);
            if (!Visible || popup == IntPtr.Zero || !IsWindowVisible(popup)) return;
            await Task.Delay(100);                  // Windows is still handling the click
            SetForegroundWindow(popup);
            await Task.Delay(150);
            if (GetForegroundWindow() != popup) return;     // never send Escape anywhere else
            keybd_event(0x1B, 0, 0, IntPtr.Zero);
            keybd_event(0x1B, 0, 2 /* KEYEVENTF_KEYUP */, IntPtr.Zero);
        }

        private void Quit()
        {
            quitting = true;
            // Finished closes the window once the switch has put Epic's settings back.
            if (running != null) CancelSwitch(); else Close();
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg == Program.QuitMessage) Quit();
            if (m.Msg == Program.Message)
            {
                int action = m.WParam.ToInt32();
                if (action == 0) Reveal(); else if (action == 3) InstallUpdate(); else Start(action == 1 ? Mode.Offline : Mode.Online);
            }
            base.WndProc(ref m);
        }

        [DllImport("dwmapi.dll")] private static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value, int size);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern IntPtr FindWindow(string type, string title);
        [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
        [DllImport("user32.dll")] private static extern bool SetForegroundWindow(IntPtr window);
        [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] private static extern void keybd_event(byte key, byte scan, int flags, IntPtr extra);
    }

    internal static class Program
    {
#if PLAYTEST
        public static readonly int Message = RegisterWindowMessage("Ascend.Launcher.Playtest.Action");
        public static readonly int QuitMessage = RegisterWindowMessage("Ascend.Launcher.Playtest.Quit");     // from Setup
        private const string MutexName = "Ascend.Launcher.Playtest";
#else
        public static readonly int Message = RegisterWindowMessage("Ascend.Launcher.Action");
        public static readonly int QuitMessage = RegisterWindowMessage("Ascend.Launcher.Quit");     // from Setup
        private const string MutexName = "Ascend.Launcher";
#endif

        // --offline and --online switch straight away, --update installs the newest version, and --tray starts without a window.
        // --look, --setup and --remove do one job without a window: Ascend and its Setup use them.
        [STAThread]
        private static int Main(string[] args)
        {
            if (args.Contains("--engine"))
            {
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                return Engine.Run();
            }
            if (args.Contains("--setup") || args.Contains("--remove") || args.Contains("--look")) return RunJob(args);
            int action = args.Contains("--offline") ? 1 : args.Contains("--online") ? 2 : args.Contains("--update") ? 3 : 0;
            bool first;
            using (new Mutex(true, MutexName, out first))
            {
                if (!first)
                {
                    AllowSetForegroundWindow(-1);
                    if (!args.Contains("--tray")) PostMessage(new IntPtr(0xFFFF), Message, new IntPtr(action), IntPtr.Zero);
                    return 0;
                }
                SetCurrentProcessExplicitAppUserModelID(StartMenu.Id);
                Application.EnableVisualStyles();
                Application.SetCompatibleTextRenderingDefault(false);
                var form = new LauncherForm(new WindowsHost(), action != 0 || args.Contains("--tray"));
                form.Begin();
                if (action == 3) form.InstallUpdate();
                else if (action != 0) form.Start(action == 1 ? Mode.Offline : Mode.Online);
                if (args.Contains("--updated")) form.ShowStatus("Ascend was updated.", false);
                Application.Run(form);
                return 0;
            }
        }

        private static int RunJob(string[] args)
        {
            try
            {
                if (args.Contains("--remove")) LauncherForm.Remove();
                else if (args.Contains("--setup"))
                {
                    LauncherForm.SetUp(args.Contains("--desktop-shortcut"), args.Contains("--startup"));
                    var host = new WindowsHost();
                    return host.Installed(Store.Epic) || host.Installed(Store.Steam) ? 0 : 2;     // Setup mentions a missing game
                }
                else
                {
                    var found = Updater.Create().Look();
                    Preferences.AvailableUpdate = found == null ? null : found.Version.ToString(3);
                }
                return 0;
            }
            catch (SwitchException) { return 1; }
            catch (IOException) { return 1; }
            catch (UnauthorizedAccessException) { return 1; }
        }

        [DllImport("shell32.dll", CharSet = CharSet.Unicode)] private static extern int SetCurrentProcessExplicitAppUserModelID(string id);
        [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int RegisterWindowMessage(string name);
        [DllImport("user32.dll")] private static extern bool PostMessage(IntPtr window, int message, IntPtr w, IntPtr l);
        [DllImport("user32.dll")] private static extern bool AllowSetForegroundWindow(int process);
    }
}
