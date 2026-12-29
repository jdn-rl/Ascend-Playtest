// What the player sees while Rocket League restarts: the logo, what is happening, and a loading bar.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace Ascend.Launcher
{
    internal sealed class SwitchCard : Form
    {
        private readonly Image logo;
        private readonly Label status, detail;
        private readonly LinkLabel cancelLink;
        private readonly LoadingBar bar;
        private readonly int logoHeight;

        public SwitchCard(Image logo, float scale, Action cancel)
        {
            this.logo = logo;
            Func<int, int> S = pixels => (int)Math.Round(pixels * scale);
            logoHeight = S(96);
            Text = "Ascend - switching";
            AutoScaleMode = AutoScaleMode.None;
            FormBorderStyle = FormBorderStyle.None;
            StartPosition = FormStartPosition.Manual;
            ShowInTaskbar = false;
            DoubleBuffered = true;
            BackColor = Theme.Background;
            ClientSize = new Size(S(256), S(228));
            status = new Label
            {
                Bounds = new Rectangle(S(8), S(104), S(240), S(34)), ForeColor = Theme.Text, Font = Theme.Font(S(19), true),
                TextAlign = ContentAlignment.MiddleCenter, UseCompatibleTextRendering = false, AccessibleRole = AccessibleRole.StatusBar
            };
            // Empty while the game simply loads, so the line below doesn't jump when it fills in.
            detail = new Label
            {
                Bounds = new Rectangle(S(8), S(136), S(240), S(26)), ForeColor = Theme.Secondary, Font = Theme.Font(S(16), false),
                TextAlign = ContentAlignment.MiddleCenter, UseCompatibleTextRendering = false, AccessibleRole = AccessibleRole.StatusBar
            };
            cancelLink = new LinkLabel
            {
                Text = "Cancel", Bounds = new Rectangle(S(78), S(188), S(100), S(32)), ActiveLinkColor = Theme.Text,
                LinkBehavior = LinkBehavior.HoverUnderline, Font = Theme.Font(S(17), true), TextAlign = ContentAlignment.MiddleCenter,
                UseCompatibleTextRendering = false
            };
            cancelLink.LinkClicked += (s, e) => cancel();
            bar = new LoadingBar { Bounds = new Rectangle(S(20), S(172), S(216), S(6)) };
            Controls.Add(status);
            Controls.Add(detail);
            Controls.Add(cancelLink);
            Controls.Add(bar);
        }

        public void Begin(string message)
        {
            cancelLink.LinkColor = Theme.Secondary;
            Invalidate(true);
            Say(message);
            bar.Begin();
            Theme.PlaceByTray(this);
            TopMost = true;         // stays in front of the closing game and the new one
            Show();
        }

        public void Advance(Step step, string message, string second)
        {
            bar.Advance(step);
            Say(message, second);
        }

        public void Say(string message, string second = null)
        {
            if (status.Text != message) status.Text = message;
            if (detail.Text != (second ?? "")) detail.Text = second ?? "";
        }
        public void End() { bar.End(); Hide(); }
        internal void ShowProgress(double value) { bar.Visible = true; bar.Draw(value); }

        // Windows 11 rounds the corners and draws the edge. Windows 10 leaves them square.
        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            int round = 2, edge = ColorTranslator.ToWin32(Theme.Line);
            DwmSetWindowAttribute(Handle, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, ref round, 4);
            DwmSetWindowAttribute(Handle, 34 /* DWMWA_BORDER_COLOR */, ref edge, 4);
        }
        [DllImport("dwmapi.dll")] private static extern int DwmSetWindowAttribute(IntPtr window, int attribute, ref int value, int size);

        protected override bool ShowWithoutActivation { get { return true; } }
        protected override CreateParams CreateParams
        {
            get { var made = base.CreateParams; made.ExStyle |= 0x08000000 /* never active */; return made; }
        }

        protected override void OnPaint(PaintEventArgs e)
        {
            var g = e.Graphics;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            using (var panel = new SolidBrush(Theme.Header)) g.FillRectangle(panel, 0, 0, Width, logoHeight);
            Theme.DrawIcon(g, logo, new Rectangle(0, logoHeight / 8, Width, logoHeight * 3 / 4), Theme.Accent);
            using (var line = new Pen(Theme.Line)) g.DrawLine(line, 0, logoHeight, Width, logoHeight);
            base.OnPaint(e);
        }
    }
}
