// The Ascend logo shown over Rocket League's menus while anti-cheat is on, with Play with Ascend behind it.
// It is an ordinary window on top of the game. It never opens, reads or draws inside the game process.
// Rocket League's own Stats API says when a match is on.
using System;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.IO;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Forms;

namespace Ascend.Launcher
{
    // Decides when the player is out of the way of a match. Every doubt keeps the button hidden.
    internal sealed class MatchState
    {
        // Packets follow each other without separators. Player names sit inside an escaped string, so they cannot imitate one.
        private static readonly Regex packet = new Regex(
            @"""Event""\s*:\s*""(\w+)""\s*,\s*""Data""\s*:\s*""(?:\{\s*\\""MatchGuid\\""\s*:\s*\\""([^\\""]*)\\"")?");
        private const int LongestStart = 200;
        private readonly DateTime connected;
        private string rest = "";
        private bool inMatch, online, paused;
        private DateTime lastUpdate;

        public MatchState(DateTime now) { connected = lastUpdate = now; }

        public void Receive(string text, DateTime now)
        {
            text = rest + text;
            int done = 0;
            foreach (Match match in packet.Matches(text))
            {
                // The match ID may not have arrived yet; wait for more unless there is clearly none.
                if (!match.Groups[2].Success && text.Length - match.Index < LongestStart) break;
                Apply(match.Groups[1].Value, match.Groups[2].Value, now);
                done = match.Index + match.Length;
            }
            rest = text.Substring(Math.Max(done, text.Length - LongestStart));
        }

        public event Action<bool, DateTime> Event;
        public event Action<string> Ended;     // an online match, by its ID

        private void Apply(string name, string id, DateTime now)
        {
            if (name == "MatchDestroyed")
            {
                inMatch = online = paused = false;
                if (Event != null) Event(true, now);
                return;
            }
            inMatch = true;
            lastUpdate = now;
            if (id.Length > 0) online = true;       // only real matches have an ID
            if (name == "MatchEnded" && id.Length > 0 && Ended != null) Ended(id);
            if (name == "MatchPaused") paused = true;
            if (name == "MatchUnpaused") paused = false;
            if (Event != null) Event(false, now);
        }

        public bool PausedSilence(DateTime now)
        {
            return inMatch && paused && now > lastUpdate.AddSeconds(.25);
        }

        public bool InMenu(DateTime now)
        {
            if (online || now < connected.AddSeconds(2)) return false;
            // Freeplay keeps sending updates while paused, so silence means it has gone.
            return !inMatch || paused || now > lastUpdate.AddSeconds(1.5);
        }
    }

    // Tracks Rocket League's Launch.log so the button stays hidden on "Press Any Button" and loading screens.
    internal sealed class GameLog
    {
        private static readonly Regex mapLoad = new Regex(@"(?:DevNet:\s*Browse:|Log:\s*LoadMap:)\s*([^\s?]+)", RegexOptions.IgnoreCase);
        private bool pastStartMenu, loading, loadingMenu;
        private DateTime loadingSince, transitionUntil;

        public bool PastStartMenu { get { return pastStartMenu; } }
        public bool Loading { get { return loading; } }

        public void Reset()
        {
            pastStartMenu = loading = loadingMenu = false;
            loadingSince = transitionUntil = DateTime.MinValue;
        }

        public void ReceiveLine(string line, DateTime now)
        {
            if (string.IsNullOrEmpty(line)) return;
            if (line.IndexOf("m_uiState:StartMenu", StringComparison.Ordinal) >= 0) pastStartMenu = false;
            if (line.IndexOf("m_uiState:MainMenu", StringComparison.Ordinal) >= 0
                || line.IndexOf("bOpenedStartMenu=(True)", StringComparison.Ordinal) >= 0)
            {
                pastStartMenu = true;
                if (loading && loadingMenu) { loading = false; loadingMenu = false; }
                transitionUntil = DateTime.MinValue;
            }
            var map = mapLoad.Match(line);
            if (map.Success || line.IndexOf("SeamlessTravel", StringComparison.Ordinal) >= 0)
            {
                string target = map.Success ? map.Groups[1].Value : "";
                bool isMainMenu = target.StartsWith("MENU_Main_p", StringComparison.OrdinalIgnoreCase);
                loading = true;
                loadingMenu = isMainMenu;
                loadingSince = now;
                transitionUntil = DateTime.MinValue;
                if (!isMainMenu && target.Length > 0) pastStartMenu = true;
            }
            if (line.IndexOf("Finished loading level", StringComparison.Ordinal) >= 0)
            {
                loading = false;
                loadingMenu = false;
                transitionUntil = DateTime.MinValue;
            }
        }

        public void OnStatsPacket(bool destroyed, DateTime now)
        {
            pastStartMenu = true;
            if (destroyed)
            {
                transitionUntil = now.AddSeconds(1.5);
                return;
            }
            if (loading && !loadingMenu) { loading = false; loadingMenu = false; }
            transitionUntil = DateTime.MinValue;
        }

        public bool Ready(DateTime now)
        {
            if (!pastStartMenu || now < transitionUntil) return false;
            if (loading)
            {
                if (loadingMenu && now > loadingSince.AddSeconds(4)) { loading = false; loadingMenu = false; }
                else return false;
            }
            return true;
        }
    }

    internal sealed class StatsFeed
    {
        private static readonly string logPath = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), @"My Games\Rocket League\TAGame\Logs\Launch.log");
        private readonly object gate = new object();
        private readonly GameLog gameLog = new GameLog();
        private MatchState state;
        internal const int Button = 1, Matches = 2;     // who needs the feed
        private int wants;
        private volatile bool wanted;
        public event Action<string> MatchEnded;
        private Thread thread, logThread;
        private IntPtr gameWindow;
        private DateTime gameStarted, hungUntil;
        private long logOffset;
        private string logTail = "";

        public bool InMenu
        {
            get
            {
                var now = DateTime.UtcNow;
                lock (gate) return wanted && state != null && now >= hungUntil && !state.PausedSilence(now)
                    && state.InMenu(now) && gameLog.Ready(now);
            }
        }

        public void SetGame(IntPtr window, DateTime started)
        {
            lock (gate)
            {
                if (gameStarted != started)
                {
                    gameStarted = started;
                    logOffset = 0;
                    logTail = "";
                    gameLog.Reset();
                }
                gameWindow = window;
            }
        }

        public void Want(bool value, int who = Button)
        {
            wants = value ? wants | who : wants & ~who;
            wanted = wants != 0;
            if (!wanted) return;
            if (thread == null || !thread.IsAlive)
            {
                thread = new Thread(Read) { IsBackground = true, Name = "Stats API" };
                thread.Start();
            }
            if (logThread == null || !logThread.IsAlive)
            {
                logThread = new Thread(WatchLog) { IsBackground = true, Name = "Game Log" };
                logThread.Start();
            }
        }

        private void WatchLog()
        {
            while (wanted)
            {
                IntPtr window;
                DateTime started;
                lock (gate) { window = gameWindow; started = gameStarted; }
                bool notResponding = false;
                if (window != IntPtr.Zero)
                {
                    UIntPtr unused;
                    notResponding = SendMessageTimeout(window, 0, IntPtr.Zero, IntPtr.Zero, 0x2 /* SMTO_ABORTIFHUNG */, 40, out unused) == IntPtr.Zero;
                }
                if (notResponding) lock (gate) hungUntil = DateTime.UtcNow.AddSeconds(1.2);
                if (started != DateTime.MinValue) ReadLog(started);
                Thread.Sleep(25);
            }
        }

        private void ReadLog(DateTime started)
        {
            try
            {
                if (!File.Exists(logPath) || File.GetLastWriteTimeUtc(logPath) < started.AddSeconds(-1))
                {
                    lock (gate) { logOffset = 0; logTail = ""; gameLog.Reset(); }
                    return;
                }
                using (var file = new FileStream(logPath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
                {
                    if (file.Length < logOffset) lock (gate) { logOffset = 0; logTail = ""; gameLog.Reset(); }
                    if (file.Length == logOffset) return;
                    file.Position = logOffset;
                    var bytes = new byte[file.Length - logOffset];
                    int read = 0, n;
                    while (read < bytes.Length && (n = file.Read(bytes, read, bytes.Length - read)) > 0) read += n;
                    logOffset += read;
                    string chunk = logTail + Encoding.UTF8.GetString(bytes, 0, read);
                    int lastNewline = chunk.LastIndexOf('\n');
                    if (lastNewline < 0) { logTail = chunk; return; }
                    string complete = chunk.Substring(0, lastNewline);
                    logTail = chunk.Substring(lastNewline + 1);
                    var now = DateTime.UtcNow;
                    lock (gate)
                        foreach (string line in complete.Split('\n'))
                        {
                            string trimmed = line.TrimEnd('\r');
                            gameLog.ReceiveLine(trimmed, now);
                            if (trimmed.IndexOf("Finished loading level", StringComparison.Ordinal) >= 0) hungUntil = DateTime.MinValue;
                        }
                }
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }

        private void Read()
        {
            var buffer = new byte[65536];
            while (wanted)
            {
                try
                {
                    using (var client = new TcpClient())
                    {
                        client.Connect("127.0.0.1", StatsApi.Port());
                        client.ReceiveTimeout = 1000;
                        lock (gate)
                        {
                            state = new MatchState(DateTime.UtcNow);
                            state.Event += (destroyed, at) => gameLog.OnStatsPacket(destroyed, at);
                            state.Ended += id => { if (MatchEnded != null) MatchEnded(id); };
                        }
                        var stream = client.GetStream();
                        while (wanted)
                        {
                            int count;
                            try { count = stream.Read(buffer, 0, buffer.Length); }
                            catch (IOException e)
                            {
                                var socket = e.InnerException as SocketException;
                                if (socket != null && socket.SocketErrorCode == SocketError.TimedOut) continue;
                                throw;
                            }
                            if (count == 0) break;
                            lock (gate) state.Receive(Encoding.GetEncoding(28591).GetString(buffer, 0, count), DateTime.UtcNow);
                        }
                    }
                }
                catch (IOException) { }
                catch (SocketException) { }
                lock (gate) state = null;           // no feed, no button
                for (int i = 0; wanted && i < 20; i++) Thread.Sleep(100);
            }
        }

        [DllImport("user32.dll")] private static extern IntPtr SendMessageTimeout(IntPtr window, uint message, IntPtr w, IntPtr l, uint flags, uint timeout, out UIntPtr result);
    }

    // The player's own copy of the Stats API settings. Rocket League reads it once, when it starts.
    internal static class StatsApi
    {
        private static readonly Regex rate = new Regex(@"(?im)^(\s*PacketSendRate\s*=\s*)0(?:\.0*)?(\s*)$");

        public static int Port()
        {
            try
            {
                int port;
                var match = Regex.Match(File.ReadAllText(GameConfig.Stats), @"(?im)^\s*Port\s*=\s*(\d+)");
                if (match.Success && int.TryParse(match.Groups[1].Value, out port) && port > 0 && port < 65536) return port;
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            return 49123;
        }

        // Turns the feed on when it is off, and leaves any rate the player or another tool chose.
        public static string TurnedOn(string content) { return rate.Replace(content, "${1}10$2"); }

        public static void TurnOn() { GameConfig.Edit(GameConfig.Stats, TurnedOn); }
    }

    // The Ascend logo, where Ascend's own logo sits offline. Clicking it, or holding the Ascend menu keybind,
    // slides out Play with Ascend, which has to be held because it closes the game.
    internal sealed class InGameButton : Form
    {
        internal const double OpenSeconds = .46, SwitchSeconds = 1;     // Ascend's own menu hold, and a deliberate one
        private const double IdleSeconds = 1.5;                         // how long it stays open with nothing on it
        private static readonly Color Plate = Color.FromArgb(23, 24, 26), Edge = Color.FromArgb(63, 66, 69);     // the HUD's
        private readonly StatsFeed feed;
        private readonly Controllers controllers = new Controllers();
        private readonly System.Windows.Forms.Timer timer = new System.Windows.Forms.Timer { Interval = 200 };
        private readonly Action switchOffline;
        private readonly Image logo, share = Theme.Picture("Share.png");
        private readonly Hold openHold = new Hold(OpenSeconds, .2, .41), switchHold = new Hold(SwitchSeconds);
        private Preferences.Keybind keybind;
        private DateTime closeAt, gameStarted, nextTopMost;
        private IntPtr checkedWindow, gameWindow;
        private Rectangle lastGame;
        private bool open, hover, hoveredSinceOpen, usingPad, holdingMouse, mouseWasDown;
        private int lastEdge;
        private Point pointer;
        private float unit = 1;

        public InGameButton(Image logo, Action switchOffline, StatsFeed feed = null)
        {
            this.feed = feed ?? new StatsFeed();
            this.logo = logo;
            this.switchOffline = switchOffline;
            Text = "Ascend in-game button";
            FormBorderStyle = FormBorderStyle.None;
            AutoScaleMode = AutoScaleMode.None;
            StartPosition = FormStartPosition.Manual;
            ShowInTaskbar = false;
            DoubleBuffered = ResizeRedraw = true;
            Cursor = Cursors.Hand;
            Opacity = .82;
            timer.Tick += (s, e) => Follow(DateTime.UtcNow);
        }

        internal bool Open { get { return open; } }
        internal double Holding { get { return switchHold.Progress; } }
        internal double OpenIndicator { get { return openHold.Indicator; } }

        // On while Rocket League is running with anti-cheat on.
        public void Enable(bool on)
        {
            if (on) keybind = Preferences.MenuKeybind();
            if (timer.Enabled == on) return;
            feed.Want(on);
            timer.Enabled = on;
            if (!on) Dismiss();
        }

        private void Dismiss()
        {
            open = false;
            hoveredSinceOpen = false;
            holdingMouse = false;
            mouseWasDown = false;
            openHold.Reset();
            switchHold.Reset();
            timer.Interval = 200;
            if (Visible) Hide();
        }

        // The controller's button only shows while a controller is what the player is using.
        internal void NoteInput(bool pad, bool keyboardOrMouse)
        {
            if (pad) usingPad = true; else if (keyboardOrMouse) usingPad = false;
        }

        private bool KeyboardOrMouse()
        {
            bool moved = pointer != MousePosition;
            pointer = MousePosition;
            for (int code = 1; code < 255; code++)
                if ((code < 0xC3 || code > 0xDA /* Windows' own controller codes */) && (GetAsyncKeyState(code) & 0x8000) != 0) return true;
            return moved;
        }

        private void Follow(DateTime now)
        {
            // Watched while the logo is away too, so it appears already knowing.
            uint pad = controllers.Held(now);
            NoteInput(controllers.Active, KeyboardOrMouse());
            Rectangle game;
            bool front;
            bool found = FindGame(out game, out front);
            feed.SetGame(found ? gameWindow : IntPtr.Zero, gameStarted);
            if (!found || !feed.InMenu) { if (Visible) Dismiss(); return; }
            Place(game);
            // On another monitor the player can still see the game, so the logo stays until something covers its spot.
            if (!front && !(GameAt(Left - 3, Top + Height / 2) && GameAt(Left + Width / 2, Bottom + 3))) { if (Visible) Dismiss(); return; }
            // Keys and buttons belong to whatever the player is using now.
            uint held = front ? pad : 0;
            bool key = front && keybind.Key != 0 && (GetAsyncKeyState(keybind.Key) & 0x8000) != 0;
            bool over = Visible && Bounds.Contains(MousePosition);
            bool leftDown = MouseButtons == MouseButtons.Left;
            bool freshPress = leftDown && !mouseWasDown;
            mouseWasDown = leftDown;
            if (!leftDown) holdingMouse = false;
            else if (freshPress && over)
            {
                holdingMouse = true;
                if (!open) OpenDrawer(now, false);
            }
            bool mouse = holdingMouse && leftDown && over;
            Advance(now, key || (keybind.Button != 0 && (held & keybind.Button) != 0), mouse || (held & Controllers.Share) != 0, over);
            if (!timer.Enabled) return;         // the hold just completed
            timer.Interval = openHold.Held || switchHold.Held || open ? 10 : 33;
            Place(game);
            bool showing = !Visible;
            if (showing) Show();
            // Fullscreen-sized games put themselves on top whenever they come forward.
            if (showing || now >= nextTopMost)
            {
                SetWindowPos(Handle, new IntPtr(-1), 0, 0, 0, 0, 0x13 /* keep size and place, never activate */);
                nextTopMost = now.AddMilliseconds(400);
            }
            if (over != hover) { hover = over; UpdateBorder(); Invalidate(); }
            Opacity = hover || open ? .996 : .82;
        }

        // One step of the keybind and the Play with Ascend hold.
        internal void Advance(DateTime now, bool keybindDown, bool switchDown, bool hovering = false)
        {
            double beforeSwitch = switchHold.Progress;
            double beforeOpen = openHold.Indicator;
            // Hovering or holding the collapsed overlay opens it without cancelling the switch hold already starting.
            if (!open && !switchDown) switchHold.Update(false, now);
            if (!open && (hovering || (switchDown && !keybindDown && switchHold.Ready))) OpenDrawer(now, false);
            if (open && hovering) hoveredSinceOpen = true;
            // When one button does both, its hold belongs to Play with Ascend while that is showing.
            if (!(open && switchDown) && openHold.Update(keybindDown, now)) OpenDrawer(now, switchDown);
            if (open && switchHold.Update(switchDown, now)) { Enable(false); Dismiss(); switchOffline(); return; }
            if (open && (hovering || keybindDown || switchHold.Progress > 0)) closeAt = now.AddSeconds(IdleSeconds);
            if (open && !keybindDown && switchHold.Progress == 0
                && (hoveredSinceOpen ? !hovering : now > closeAt)) Toggle(now);
            if (switchHold.Progress != beforeSwitch || openHold.Indicator != beforeOpen)
            {
                Invalidate();
                if (IsHandleCreated) Update();
            }
        }

        internal void Toggle(DateTime now)
        {
            if (open)
            {
                open = false;
                hoveredSinceOpen = false;
                switchHold.Reset();
                if (!lastGame.IsEmpty) Place(lastGame);
                UpdateBorder();
                Invalidate();
                if (IsHandleCreated) Update();
            }
            else OpenDrawer(now, true);
        }

        private void OpenDrawer(DateTime now, bool resetSwitch)
        {
            open = true;
            hoveredSinceOpen = false;
            closeAt = now.AddSeconds(IdleSeconds);
            if (resetSwitch) switchHold.Reset();
            if (!lastGame.IsEmpty) Place(lastGame);
            UpdateBorder();
            Invalidate();
            if (IsHandleCreated) Update();
        }

        private int LogoWidth { get { return (int)Math.Round(54 * unit); } }
        private Rectangle Drawer { get { return open ? new Rectangle(0, 0, Width - LogoWidth, Height) : Rectangle.Empty; } }

        private int DrawerWidth(int h)
        {
            int side = usingPad ? (int)(h * .48f) : 0, gap = usingPad ? (int)(h * .12f) : 0;
            int pad = (int)Math.Ceiling(28 * unit);
            using (var font = Theme.Font(h * .36f, true))
            {
                int text = TextRenderer.MeasureText("Play with Ascend", font, Size.Empty, TextFormatFlags.NoPadding).Width;
                return Math.Max((int)Math.Round((usingPad ? 176 : 146) * unit), text + side + gap + pad);
            }
        }

        // The size and shape of Freeplay's minimized HUD in src/GoalOverlay.cpp, at its usual width. It sits
        // just outside the right edge of the game's news banner.
        internal void Place(Rectangle game)
        {
            lastGame = game;
            unit = 1.15f * Math.Max(.72f, Math.Min(2f, game.Height / 930f));     // hudScale in src/HudLayout.h
            int h = (int)Math.Round(50 * unit);
            int width = LogoWidth + (open ? DrawerWidth(h) : 0);
            var place = new Rectangle(game.Right - width - (int)(38 * unit), game.Y + (int)(25 * unit), width, h);
            if (Bounds != place) Bounds = place;
        }

        // The game's window, from the first time it comes to the front.
        private bool FindGame(out Rectangle area, out bool front)
        {
            area = Rectangle.Empty;
            IntPtr window = GetForegroundWindow();
            if (window != checkedWindow)
            {
                uint owner;
                GetWindowThreadProcessId(window, out owner);
                foreach (var process in Process.GetProcessesByName("RocketLeague"))
                    using (process) if (process.Id == owner)
                    {
                        gameWindow = window;
                        try { gameStarted = process.StartTime.ToUniversalTime(); }
                        catch (InvalidOperationException) { }
                        catch (System.ComponentModel.Win32Exception) { }
                    }
                checkedWindow = window;
            }
            Box box;
            var corner = new Point();
            front = window == gameWindow;
            if (IsIconic(gameWindow) || !GetClientRect(gameWindow, out box) || !ClientToScreen(gameWindow, ref corner)) return false;
            area = new Rectangle(corner, new Size(box.Right, box.Bottom));
            return area.Width > 0 && area.Height > 0;
        }

        private bool GameAt(int x, int y) { return GetAncestor(WindowFromPoint(new Point(x, y)), 2 /* its top window */) == gameWindow; }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            if (e.Button == MouseButtons.Left)
            {
                NoteInput(false, true);
                mouseWasDown = true;
                holdingMouse = true;
                var now = DateTime.UtcNow;
                if (!open) OpenDrawer(now, false);
                if (switchHold.Ready) switchHold.Update(true, now);
                Invalidate();
                if (IsHandleCreated) Update();
            }
            base.OnMouseDown(e);
        }

        protected override void OnPaintBackground(PaintEventArgs e) { }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.Clear(Plate);
            int h = Height, left = Width - LogoWidth;
            if (open)
            {
                DrawOffline(g, left, Theme.Text, Theme.Accent);
                int filled = (int)(left * switchHold.Progress);
                if (filled > 0)
                {
                    // The fill passes under the label, which turns dark as it goes.
                    g.SetClip(new Rectangle(0, 0, filled, h));
                    g.Clear(Theme.Accent);
                    DrawOffline(g, left, Theme.OnAccent, Theme.OnAccent);
                    g.ResetClip();
                }
                using (var line = new Pen(Edge)) g.DrawLine(line, left, 0, left, h);
            }
            Theme.DrawIcon(g, logo, new Rectangle(left + (int)(7 * unit), (h - (int)(24 * unit)) / 2, (int)(40 * unit), (int)(24 * unit)), Theme.Accent);
            if (!open && openHold.Indicator > 0)
            {
                float stroke = Math.Max(2f, 2.2f * unit);
                float inset = stroke * .5f + 1.2f;
                var border = new RectangleF(left + inset, inset, LogoWidth - 2 * inset, h - 2 * inset);
                TraceBorder(g, border, Math.Min(3.5f * unit, Math.Min(border.Width, border.Height) * .25f), (float)openHold.Indicator, Theme.Accent, stroke);
            }
            UpdateBorder();
        }

        private void UpdateBorder()
        {
            if (!IsHandleCreated) return;
            int edge = ColorTranslator.ToWin32(hover || open ? Theme.Accent : Edge);
            if (edge == lastEdge) return;
            lastEdge = edge;
            DwmSetWindowAttribute(Handle, 34 /* DWMWA_BORDER_COLOR */, ref edge, 4);
        }

        private static void TraceBorder(Graphics g, RectangleF rect, float radius, float fraction, Color color, float stroke)
        {
            if (fraction <= 0 || rect.Width <= 0 || rect.Height <= 0) return;
            float r = Math.Max(0, Math.Min(radius, Math.Min(rect.Width, rect.Height) * .5f));
            float topHalf = Math.Max(0, rect.Width * .5f - r);
            float hSpan = Math.Max(0, rect.Width - 2 * r);
            float vSpan = Math.Max(0, rect.Height - 2 * r);
            float corner = (float)(Math.PI * .5 * r);
            float total = 2 * hSpan + 2 * vSpan + 4 * corner;
            if (total <= 0) return;
            float leftToDraw = total * Math.Min(1f, fraction);
            float cx = rect.X + rect.Width * .5f;
            var oldMode = g.SmoothingMode;
            g.SmoothingMode = SmoothingMode.AntiAlias;
            using (var path = new GraphicsPath())
            using (var pen = new Pen(color, stroke) { StartCap = LineCap.Round, EndCap = LineCap.Round, LineJoin = LineJoin.Round })
            {
                Action<float, float, float, float> addLine = (x1, y1, x2, y2) =>
                {
                    if (leftToDraw <= 0) return;
                    float len = (float)Math.Sqrt((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1));
                    if (len <= 0) return;
                    float t = Math.Min(1f, leftToDraw / len);
                    path.AddLine(x1, y1, x1 + (x2 - x1) * t, y1 + (y2 - y1) * t);
                    leftToDraw -= len;
                };
                Action<float, float, float> addArc = (ax, ay, startAngle) =>
                {
                    if (leftToDraw <= 0 || r <= 0) return;
                    float sweep = 90f * Math.Min(1f, leftToDraw / corner);
                    path.AddArc(ax, ay, 2 * r, 2 * r, startAngle, sweep);
                    leftToDraw -= corner;
                };
                addLine(cx, rect.Y, rect.Right - r, rect.Y);
                addArc(rect.Right - 2 * r, rect.Y, -90f);
                addLine(rect.Right, rect.Y + r, rect.Right, rect.Bottom - r);
                addArc(rect.Right - 2 * r, rect.Bottom - 2 * r, 0f);
                addLine(rect.Right - r, rect.Bottom, rect.X + r, rect.Bottom);
                addArc(rect.X, rect.Bottom - 2 * r, 90f);
                addLine(rect.X, rect.Bottom - r, rect.X, rect.Y + r);
                addArc(rect.X, rect.Y, 180f);
                addLine(rect.X + r, rect.Y, cx, rect.Y);
                g.DrawPath(pen, path);
            }
            g.SmoothingMode = oldMode;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            int small = 3;
            DwmSetWindowAttribute(Handle, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, ref small, 4);
            lastEdge = 0;
            UpdateBorder();
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg == 0x0046 /* WM_WINDOWPOSCHANGING */)
            {
                var pos = (WindowPos)Marshal.PtrToStructure(m.LParam, typeof(WindowPos));
                pos.flags |= 0x0100; /* SWP_NOCOPYBITS */
                Marshal.StructureToPtr(pos, m.LParam, false);
            }
            base.WndProc(ref m);
        }

        private void DrawOffline(Graphics g, int width, Color ink, Color glyph)
        {
            int h = Height, side = usingPad ? (int)(h * .48f) : 0, gap = usingPad ? (int)(h * .12f) : 0;
            using (var font = Theme.Font(h * .36f, true))
            {
            float text = TextRenderer.MeasureText(g, "Play with Ascend", font, Size.Empty, TextFormatFlags.NoPadding).Width;
            float start = Math.Max(4f, (width - side - gap - text) * .5f);
            if (usingPad)
            {
                var place = new Rectangle((int)start, (h - side) / 2, side, side);
                if (controllers.PlayStation) Theme.DrawIcon(g, share, place, glyph);
                else
                {
                    // Xbox's View button: two overlapping windows.
                    using (var pen = new Pen(glyph, Math.Max(1.5f, h * .04f)))
                    {
                        int window = (int)(place.Width * .55f);
                        g.DrawRectangle(pen, place.X + 2, place.Y + 3, window, window);
                        g.DrawRectangle(pen, place.Right - window - 2, place.Bottom - window - 3, window, window);
                    }
                }
            }
            Theme.Write(g, "Play with Ascend", font, ink, new RectangleF(start + side + gap, 0, text, h), TextFormatFlags.VerticalCenter);
            }
        }

        protected override bool ShowWithoutActivation { get { return true; } }
        protected override CreateParams CreateParams
        {
            get
            {
                var made = base.CreateParams;
                made.ExStyle |= 0x08000000 | 0x80 | 0x8;    // never active, not in Alt+Tab, always on top
                return made;
            }
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing) { feed.Want(false); timer.Dispose(); }
            base.Dispose(disposing);
        }

        private struct Box { public int Left, Top, Right, Bottom; }
        [StructLayout(LayoutKind.Sequential)]
        private struct WindowPos { public IntPtr hwnd, hwndInsertAfter; public int x, y, cx, cy, flags; }
        [DllImport("dwmapi.dll")] private static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value, int size);
        [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
        [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
        [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr window, out Box box);
        [DllImport("user32.dll")] private static extern bool ClientToScreen(IntPtr window, ref Point point);
        [DllImport("user32.dll")] private static extern bool IsIconic(IntPtr window);
        [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(Point point);
        [DllImport("user32.dll")] private static extern IntPtr GetAncestor(IntPtr window, int which);
        [DllImport("user32.dll")] private static extern short GetAsyncKeyState(int key);
        [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, int flags);
    }
}
