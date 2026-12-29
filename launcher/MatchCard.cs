// The small card in the game's top right corner: a title, a line under it and a bar that shows how long it stays.
// An ordinary window that never takes focus or clicks, like the in-game button.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace Ascend.Launcher
{
    internal sealed class MatchCard : Form
    {
        internal const double Seconds = 5;
        private const double SlideSeconds = .2;
        private const int CardWidth = 360, CardHeight = 96, Corner = 12, Cut = 23;
        private readonly Timer timer = new Timer { Interval = 15 };
        private DateTime began;
        private string title = "", detail = "";
        private float unit = 1;
        private Point place;

        public MatchCard()
        {
            Text = "Ascend message";
            FormBorderStyle = FormBorderStyle.None;
            AutoScaleMode = AutoScaleMode.None;
            StartPosition = FormStartPosition.Manual;
            ShowInTaskbar = false;
            timer.Tick += (s, e) => Step((DateTime.UtcNow - began).TotalSeconds);
        }

        public void Say(string heading, string line)
        {
            title = heading;
            detail = line;
            began = DateTime.UtcNow;
            var area = Area();
            unit = Math.Max(.8f, Math.Min(2f, area.Height / 1080f));
            place = new Point(area.Right - (int)((CardWidth + 24) * unit), area.Top + (int)(24 * unit));
            Size = new Size((int)Math.Ceiling(CardWidth * unit), (int)Math.Ceiling(CardHeight * unit));
            Location = place;
            if (!Visible) Show();
            Step(0);
            timer.Start();
        }

        private void Step(double elapsed)
        {
            if (elapsed >= Seconds) { timer.Stop(); Hide(); return; }
            // In from the side, out by fading.
            double shown = 1 - Math.Pow(1 - Math.Min(1, elapsed / SlideSeconds), 3);
            double leaving = Math.Min(1, (Seconds - elapsed) / SlideSeconds);
            using (var picture = Picture(title, detail, 1 - elapsed / Seconds, unit))
                Put(picture, new Point(place.X + (int)((1 - shown) * 40 * unit), place.Y), (byte)(255 * shown * leaving));
        }

        // Rounded, with the bottom left corner cut off.
        internal static GraphicsPath Outline(float width, float height, float unit)
        {
            float round = Corner * 2 * unit, cut = Cut * unit, soft = 4 * unit;
            var path = new GraphicsPath();
            path.AddArc(0, 0, round, round, 180, 90);
            path.AddArc(width - round, 0, round, round, 270, 90);
            path.AddArc(width - round, height - round, round, round, 0, 90);
            path.AddBezier(cut + 2 * soft, height, cut + soft, height, cut + soft * .6f, height, cut, height - soft * .8f);
            path.AddBezier(soft * .8f, height - cut, 0, height - cut - soft * .6f, 0, height - cut - soft, 0, height - cut - 2 * soft);
            path.CloseFigure();
            return path;
        }

        internal static Bitmap Picture(string title, string detail, double left, float unit)
        {
            int width = (int)Math.Ceiling(CardWidth * unit), height = (int)Math.Ceiling(CardHeight * unit);
            var picture = new Bitmap(width, height, PixelFormat.Format32bppPArgb);
            using (var g = Graphics.FromImage(picture))
            using (var outline = Outline(width - 1, height - 1, unit))
            using (var fill = new SolidBrush(Theme.Background))
            using (var edge = new Pen(Theme.Line, Math.Max(1f, unit)))
            using (var track = new SolidBrush(Theme.Line))
            using (var bar = new SolidBrush(Theme.Accent))
            using (var white = new SolidBrush(Theme.Text))
            using (var quiet = new SolidBrush(Theme.Secondary))
            using (var heavy = Theme.Font(23 * unit, true))
            using (var body = Theme.Font(17 * unit, false))
            using (var format = new StringFormat(StringFormat.GenericTypographic) { FormatFlags = StringFormatFlags.NoWrap, Trimming = StringTrimming.EllipsisCharacter })
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
                g.TranslateTransform(.5f, .5f);
                g.FillPath(fill, outline);
                g.DrawPath(edge, outline);
                float x = 22 * unit, wide = (CardWidth - 44) * unit;
                g.DrawString(title, heavy, white, new RectangleF(x, 13 * unit, wide, 30 * unit), format);
                g.DrawString(detail, body, quiet, new RectangleF(x, 43 * unit, wide, 24 * unit), format);
                float start = 40 * unit, long_ = (CardWidth - 60) * unit, y = 78 * unit, thick = 4 * unit;
                Pill(g, track, start, y, long_, thick);
                if (left > 0) Pill(g, bar, start, y, Math.Max(thick, (float)(long_ * left)), thick);
            }
            return picture;
        }

        private static void Pill(Graphics g, Brush brush, float x, float y, float width, float height)
        {
            using (var path = new GraphicsPath())
            {
                path.AddArc(x, y, height, height, 90, 180);
                path.AddArc(x + width - height, y, height, height, 270, 180);
                path.CloseFigure();
                g.FillPath(brush, path);
            }
        }

        // Over the game while it is open, otherwise the main screen.
        private static Rectangle Area()
        {
            foreach (var process in System.Diagnostics.Process.GetProcessesByName("RocketLeague"))
                using (process)
                {
                    Box box;
                    var corner = new Point();
                    IntPtr window = process.MainWindowHandle;
                    if (window != IntPtr.Zero && !IsIconic(window) && GetClientRect(window, out box) && ClientToScreen(window, ref corner)
                        && box.Right > 0 && box.Bottom > 0) return new Rectangle(corner, new Size(box.Right, box.Bottom));
                }
            return Screen.PrimaryScreen.WorkingArea;
        }

        private void Put(Bitmap picture, Point where, byte opacity)
        {
            if (!IsHandleCreated) return;
            IntPtr screen = GetDC(IntPtr.Zero), memory = CreateCompatibleDC(screen), bitmap = picture.GetHbitmap(Color.FromArgb(0));
            IntPtr old = SelectObject(memory, bitmap);
            var size = picture.Size;
            var origin = Point.Empty;
            var blend = new Blend { Alpha = opacity, Format = 1 /* AC_SRC_ALPHA */ };
            UpdateLayeredWindow(Handle, screen, ref where, ref size, memory, ref origin, 0, ref blend, 2 /* ULW_ALPHA */);
            SetWindowPos(Handle, new IntPtr(-1), 0, 0, 0, 0, 0x13 /* keep size and place, never activate */);
            SelectObject(memory, old);
            DeleteObject(bitmap);
            DeleteDC(memory);
            ReleaseDC(IntPtr.Zero, screen);
        }

        protected override bool ShowWithoutActivation { get { return true; } }
        protected override CreateParams CreateParams
        {
            get
            {
                var made = base.CreateParams;
                made.ExStyle |= 0x08000000 | 0x80 | 0x8 | 0x20 | 0x80000;  // never active, not in Alt+Tab, on top, clicks pass through, layered
                return made;
            }
        }

        protected override void Dispose(bool disposing) { if (disposing) timer.Dispose(); base.Dispose(disposing); }

        private struct Box { public int Left, Top, Right, Bottom; }
        [StructLayout(LayoutKind.Sequential, Pack = 1)]
        private struct Blend { public byte Operation, Flags, Alpha, Format; }
        [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr window, out Box box);
        [DllImport("user32.dll")] private static extern bool ClientToScreen(IntPtr window, ref Point point);
        [DllImport("user32.dll")] private static extern bool IsIconic(IntPtr window);
        [DllImport("user32.dll")] private static extern IntPtr GetDC(IntPtr window);
        [DllImport("user32.dll")] private static extern int ReleaseDC(IntPtr window, IntPtr dc);
        [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, int flags);
        [DllImport("user32.dll")]
        private static extern bool UpdateLayeredWindow(IntPtr window, IntPtr target, ref Point place, ref Size size, IntPtr source, ref Point origin, int key, ref Blend blend, int flags);
        [DllImport("gdi32.dll")] private static extern IntPtr CreateCompatibleDC(IntPtr dc);
        [DllImport("gdi32.dll")] private static extern bool DeleteDC(IntPtr dc);
        [DllImport("gdi32.dll")] private static extern IntPtr SelectObject(IntPtr dc, IntPtr item);
        [DllImport("gdi32.dll")] private static extern bool DeleteObject(IntPtr item);
    }
}
