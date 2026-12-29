// Reads controllers the way Ascend does, so its menu keybind also works from the launcher's in-game logo.
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;

namespace Ascend.Launcher
{
    internal sealed class Controllers
    {
        // controllerButtons in src/MenuPreferences.h, in the same order, as Xbox button bits. Triggers use spare bits.
        public const uint Share = 0x20, LeftTrigger = 0x10000, RightTrigger = 0x20000;
        public static readonly uint[] Buttons =
            { 0, Share, 0x10, 0x40, 0x80, 0x1, 0x2, 0x4, 0x8, 0x100, 0x200, 0x1000, 0x2000, 0x4000, 0x8000, LeftTrigger, RightTrigger };
        // The button order PlayStation controllers report to Windows.
        private static readonly uint[] sony =
            { 0x4000, 0x1000, 0x2000, 0x8000, 0x100, 0x200, LeftTrigger, RightTrigger, Share, 0x10, 0x40, 0x80 };

        private readonly List<int> xbox = new List<int>(), playStation = new List<int>();
        private DateTime nextSearch;

        public bool Connected { get { return xbox.Count + playStation.Count > 0; } }
        public bool PlayStation { get { return xbox.Count == 0 && playStation.Count > 0; } }
        public bool Active { get; private set; }       // a button, trigger or stick was in use at the last read

        public uint Held(DateTime now)
        {
            // Asking about an empty slot is slow, so only look for new controllers now and then.
            if (now >= nextSearch) { Search(); nextSearch = now.AddSeconds(2); }
            uint held = 0;
            Active = false;
            foreach (int slot in xbox)
            {
                XInput state;
                if (XInputGetState(slot, out state) != 0) continue;
                held |= state.Buttons;
                if (state.LeftTrigger > 30) held |= LeftTrigger;
                if (state.RightTrigger > 30) held |= RightTrigger;
                Active |= Pushed(state.Lx) || Pushed(state.Ly) || Pushed(state.Rx) || Pushed(state.Ry);
            }
            Active |= held != 0;
            if (xbox.Count > 0) return held;
            foreach (int id in playStation)
            {
                var state = new Joystick { Size = Marshal.SizeOf(typeof(Joystick)), Flags = 0xC3 /* left stick, buttons and D-pad */ };
                if (joyGetPosEx(id, ref state) != 0) continue;
                held |= FromPlayStation(state.Buttons, state.Pov);
                Active |= Pushed((int)state.X - 32767) || Pushed((int)state.Y - 32767);
            }
            Active |= held != 0;
            return held;
        }

        private static bool Pushed(int axis) { return Math.Abs(axis) > 12000; }     // past a resting stick's drift

        internal static uint FromPlayStation(uint buttons, uint angle)
        {
            uint held = 0;
            for (int i = 0; i < sony.Length; i++) if ((buttons & 1u << i) != 0) held |= sony[i];
            if (angle >= 36000) return held;
            uint sector = (angle + 2250) / 4500 % 8;
            if (sector == 7 || sector <= 1) held |= 0x1;
            if (sector >= 3 && sector <= 5) held |= 0x2;
            if (sector >= 5 && sector <= 7) held |= 0x4;
            if (sector >= 1 && sector <= 3) held |= 0x8;
            return held;
        }

        private void Search()
        {
            xbox.Clear();
            playStation.Clear();
            XInput state;
            for (int slot = 0; slot < 4; slot++) if (XInputGetState(slot, out state) == 0) xbox.Add(slot);
            if (xbox.Count > 0) return;
            for (int id = 0; id < joyGetNumDevs(); id++)
            {
                var position = new Joystick { Size = Marshal.SizeOf(typeof(Joystick)), Flags = 0x80 };
                if (joyGetPosEx(id, ref position) != 0) continue;
                var details = new byte[728];        // JOYCAPSW; the maker's ID comes first
                if (joyGetDevCapsW((IntPtr)id, details, details.Length) == 0 && BitConverter.ToUInt16(details, 0) == 0x054C) playStation.Add(id);
            }
        }

        [StructLayout(LayoutKind.Sequential)]
        private struct XInput { public uint Packet; public ushort Buttons; public byte LeftTrigger, RightTrigger; public short Lx, Ly, Rx, Ry; }
        [StructLayout(LayoutKind.Sequential)]
        private struct Joystick { public int Size, Flags; public uint X, Y, Z, R, U, V, Buttons, ButtonNumber, Pov, Reserved1, Reserved2; }
        [DllImport("xinput9_1_0.dll")] private static extern int XInputGetState(int slot, out XInput state);
        [DllImport("winmm.dll")] private static extern int joyGetNumDevs();
        [DllImport("winmm.dll")] private static extern int joyGetPosEx(int id, ref Joystick state);
        [DllImport("winmm.dll")] private static extern int joyGetDevCapsW(IntPtr id, byte[] details, int size);
    }

    // Fills while something is held. It needs a fresh press, so a button that was already down never counts.
    internal sealed class Hold
    {
        private readonly double seconds, indicatorDelay, indicatorEnd;
        private DateTime? since;
        private bool ready;

        public Hold(double seconds, double indicatorDelay = 0, double indicatorEnd = 0)
        {
            this.seconds = seconds;
            this.indicatorDelay = indicatorDelay;
            this.indicatorEnd = indicatorEnd > indicatorDelay ? indicatorEnd : seconds;
        }
        public double Progress { get; private set; }
        public double Indicator { get; private set; }
        public bool Held { get { return since != null; } }
        public bool Ready { get { return ready; } }

        // True once, when the hold completes.
        public bool Update(bool down, DateTime now)
        {
            if (!down) { ready = true; since = null; Progress = 0; Indicator = 0; return false; }
            if (!ready) return false;
            if (since == null) since = now;
            double held = (now - since.Value).TotalSeconds;
            Progress = Math.Min(1, held / seconds);
            Indicator = indicatorDelay >= indicatorEnd ? Progress
                : Math.Max(0, Math.Min(1, (held - indicatorDelay) / (indicatorEnd - indicatorDelay)));
            if (Progress < 1) return false;
            Reset();
            return true;
        }

        public void Reset() { ready = false; since = null; Progress = 0; Indicator = 0; }
    }
}
