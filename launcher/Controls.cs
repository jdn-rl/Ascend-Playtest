// The launcher window's setting switches and loading bar.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;

namespace Ascend.Launcher
{
    // A setting with a checkbox, and a line below it that may depend on the setting.
    internal sealed class OptionRow : Control
    {
        private readonly Func<bool> read;
        private readonly Action<bool> write;
        private readonly Func<bool, string> detail;
        private readonly int line;

        public OptionRow(string text, Func<bool> read, Action<bool> write, int line, Func<bool, string> detail = null)
        {
            this.line = line; this.detail = detail;
            Text = text; this.read = read; this.write = write;
            AccessibleName = text; AccessibleRole = AccessibleRole.CheckButton;
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Selectable, true);
            Cursor = Cursors.Hand;
        }

        protected override void OnClick(EventArgs e) { Focus(); write(!read()); Invalidate(); base.OnClick(e); }
        protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
        protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if (e.KeyCode == Keys.Enter || e.KeyCode == Keys.Space) { e.Handled = true; OnClick(EventArgs.Empty); }
            base.OnKeyDown(e);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.Clear(Theme.Background);
            int h = line, side = (int)(h * .48f);
            bool on = read();
            var box = new Rectangle((int)(h * .2f), (h - side) / 2, side, side);
            float left = box.Right + h * .24f;
            using (var font = Theme.Font(h * .44f, false))
            using (var small = Theme.Note(h * .34f))
            using (var fill = new SolidBrush(Theme.Accent))
            using (var edge = new Pen(Focused ? Theme.Text : Theme.Secondary, Math.Max(1, h / 24)))
            using (var mark = new Pen(Theme.OnAccent, Math.Max(2, h / 14f)))
            using (var focus = new Pen(Theme.Accent))
            {
                if (on) g.FillRectangle(fill, box); else g.DrawRectangle(edge, box);
                if (on)
                {
                    g.SmoothingMode = SmoothingMode.AntiAlias;
                    g.DrawLines(mark, new[]
                    {
                        new PointF(box.X + side * .22f, box.Y + side * .52f), new PointF(box.X + side * .42f, box.Y + side * .72f),
                        new PointF(box.X + side * .8f, box.Y + side * .28f)
                    });
                    g.SmoothingMode = SmoothingMode.None;
                }
                Theme.Write(g, Text, font, Theme.Text, new RectangleF(left, 0, Width - left, h), TextFormatFlags.VerticalCenter);
                if (detail != null)
                    Theme.Write(g, detail(on), small, Theme.Secondary, new RectangleF(left, h * .84f, Width - left, h * .6f), TextFormatFlags.VerticalCenter);
                if (Focused) g.DrawRectangle(focus, 0, 0, Width - 1, Height - 1);
            }
        }
    }

    // A compact action button for one-off commands in settings.
    internal sealed class ActionButton : Control
    {
        private bool hover, pressed;

        public ActionButton(string text)
        {
            Text = text;
            AccessibleName = text; AccessibleRole = AccessibleRole.PushButton;
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Selectable, true);
            Cursor = Cursors.Hand;
        }

        public void PerformClick() { OnClick(EventArgs.Empty); }

        protected override void OnClick(EventArgs e) { Focus(); base.OnClick(e); }
        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = false; pressed = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnMouseDown(MouseEventArgs e) { if (e.Button == MouseButtons.Left) { pressed = true; Invalidate(); } base.OnMouseDown(e); }
        protected override void OnMouseUp(MouseEventArgs e) { if (pressed) { pressed = false; Invalidate(); } base.OnMouseUp(e); }
        protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
        protected override void OnLostFocus(EventArgs e) { pressed = false; Invalidate(); base.OnLostFocus(e); }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if (e.KeyCode == Keys.Enter || e.KeyCode == Keys.Space) { e.Handled = true; OnClick(EventArgs.Empty); }
            base.OnKeyDown(e);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            Color fill = pressed ? Theme.Line : hover ? Color.FromArgb(46, 48, 52) : Theme.Header;
            g.Clear(fill);
            using (var border = new Pen(Focused ? Theme.Accent : Theme.Line))
            using (var font = Theme.Font(Height * .46f, false))
            {
                g.DrawRectangle(border, 0, 0, Width - 1, Height - 1);
                Theme.Write(g, Text, font, Theme.Text, new RectangleF(0, 0, Width, Height),
                    TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter);
            }
        }
    }

    // The gear in the window's header. It stays lit while the settings are open.
    internal sealed class GearButton : Control
    {
        private readonly Image icon;
        private bool lit, hover;

        public GearButton(Image icon)
        {
            this.icon = icon;
            AccessibleName = "Settings"; AccessibleRole = AccessibleRole.PushButton;
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.Selectable, true);
            Cursor = Cursors.Hand;
        }

        public bool Lit { set { lit = value; Invalidate(); } }
        protected override void OnMouseEnter(EventArgs e) { hover = true; Invalidate(); base.OnMouseEnter(e); }
        protected override void OnMouseLeave(EventArgs e) { hover = false; Invalidate(); base.OnMouseLeave(e); }
        protected override void OnGotFocus(EventArgs e) { Invalidate(); base.OnGotFocus(e); }
        protected override void OnLostFocus(EventArgs e) { Invalidate(); base.OnLostFocus(e); }
        protected override void OnKeyDown(KeyEventArgs e)
        {
            if (e.KeyCode == Keys.Enter || e.KeyCode == Keys.Space) { e.Handled = true; OnClick(EventArgs.Empty); }
            base.OnKeyDown(e);
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.Clear(Theme.Header);
            int edge = Height / 5;
            Theme.DrawIcon(g, icon, new Rectangle(edge, edge, Width - 2 * edge, Height - 2 * edge),
                lit ? Theme.Accent : hover || Focused ? Theme.Text : Theme.Secondary);
            if (Focused && !lit) using (var line = new Pen(Theme.Accent)) g.DrawRectangle(line, 0, 0, Width - 1, Height - 1);
        }
    }

    // Windows can't report real progress, so each step fills at its usual pace and eases off when it runs long.
    internal sealed class LoadingBar : Control
    {
        private static readonly double[] starts = { 0, .25, .55, 1 }, seconds = { 4, 6, 10 };
        private readonly Timer timer = new Timer { Interval = 33 };
        private Step step;
        private DateTime began;
        private double value;

        public LoadingBar()
        {
            SetStyle(ControlStyles.UserPaint | ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer, true);
            SetStyle(ControlStyles.Selectable, false);
            TabStop = false;
            AccessibleRole = AccessibleRole.ProgressBar;
            Visible = false;
            timer.Tick += (s, e) => Draw(At(step, (DateTime.UtcNow - began).TotalSeconds));
        }

        public static double At(Step step, double elapsed)
        {
            double from = starts[(int)step], to = starts[(int)step + 1];
            return from + (to - from) * (1 - Math.Exp(-2 * elapsed / seconds[(int)step]));
        }

        public void Begin() { value = 0; step = Step.Closing; began = DateTime.UtcNow; Visible = true; timer.Start(); }
        public void Advance(Step next) { if (next != step) { step = next; began = DateTime.UtcNow; } }
        public void End() { timer.Stop(); Visible = false; }
        internal void Draw(double next) { value = Math.Max(value, next); Invalidate(); }
        protected override void Dispose(bool disposing) { if (disposing) timer.Dispose(); base.Dispose(disposing); }

        protected override void OnPaint(PaintEventArgs e)
        {
            e.Graphics.Clear(Theme.Line);
            using (var fill = new SolidBrush(Theme.Accent)) e.Graphics.FillRectangle(fill, 0, 0, (int)(Width * value), Height);
        }
    }
}
