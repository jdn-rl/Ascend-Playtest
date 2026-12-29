// What the launcher remembers, and the Menu Color and menu keybind it borrows from Ascend.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Windows.Forms;
using Microsoft.Win32;

namespace Ascend.Launcher
{
    internal static class Preferences
    {
#if PLAYTEST
        private const string Run = @"Software\Microsoft\Windows\CurrentVersion\Run", Name = "AscendPlaytestLauncher", HubName = "Ascend Playtest";
        private const string Own = @"Software\Ascend Playtest\Launcher";
#else
        private const string Run = @"Software\Microsoft\Windows\CurrentVersion\Run", Name = "AscendLauncher", HubName = "Ascend";
        private const string Own = @"Software\Ascend\Launcher";
#endif
        private const string Approved = @"Software\Microsoft\Windows\CurrentVersion\Explorer\StartupApproved\Run";

        // Windows' own startup list is the setting, so Task Manager and the launcher never disagree.
        public static bool StartWithWindows
        {
            get
            {
                if (Read(Run, Name) == null) return false;
                var approved = Read(Approved, Name) as byte[];
                return approved == null || approved.Length == 0 || (approved[0] & 1) == 0;
            }
            set
            {
                Write(Approved, Name, null);
                Write(Run, Name, value ? "\"" + Application.ExecutablePath + "\" --tray" : null);
            }
        }

        public static void SetHubStartup(string hubPath, bool value)
        {
#if !PLAYTEST
            Write(Approved, Name, null);
            Write(Run, Name, null);
#endif
            Write(Approved, HubName, null);
            Write(Run, HubName, value ? "\"" + hubPath + "\" --tray" : null);
        }

        public static bool ButtonInGame
        {
            get { return !0.Equals(Read(Own, "ButtonInGame")); }
            set { Write(Own, "ButtonInGame", value ? 1 : 0); }
        }

        // Only matters when both stores have the game.
        public static bool PlayThroughSteam
        {
            get { return 1.Equals(Read(Own, "PlayThroughSteam")); }
            set { Write(Own, "PlayThroughSteam", value ? 1 : 0); }
        }

        // Ascend's menu reads this to offer Play Online.
        public static void RememberLocation(string path = null)
        {
            Write(Own, "Path", path ?? Application.ExecutablePath);
            Write(Own, "Version", typeof(Preferences).Assembly.GetName().Version.ToString(3));     // so Ascend knows what it can ask for
        }

        // The newest version found, for the Update button in Ascend's menu.
        public static string AvailableUpdate { set { Write(Own, "Available", value); } }

        // Everything the launcher ever wrote outside its own folder, for uninstalling.
        public static void Forget()
        {
            StartWithWindows = false;
            Write(Approved, HubName, null);
            Write(Run, HubName, null);
            Registry.CurrentUser.DeleteSubKeyTree(Own, false);
        }

        // The same order and colors as accentPalettes in src/MenuPreferences.h.
        private static readonly int[] accents =
            { 0x6EA3FF, 0xB894FF, 0xFA87BD, 0xFF9C61, 0x8FD67A, 0x63D6E3, 0xEF5B5D, 0xA38575, 0xFFB000 };
        private const int Blue = 0;

        public static Color MenuColor() { return MenuColor(AscendSettings()); }
        public static Keybind MenuKeybind() { return MenuKeybind(AscendSettings()); }

        private static string AscendSettings()
        {
            try
            {
                return File.ReadAllText(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),
#if PLAYTEST
                    @"bakkesmod\bakkesmod\data\AscendPlaytest\AscendTraining-settings.txt"));
#else
                    @"bakkesmod\bakkesmod\data\AscendTraining-settings.txt"));
#endif
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
            return null;
        }

        // Ascend only ever adds to the end of its settings. The menu key, menu button and Menu Color have been
        // the tenth, eleventh and twelfth values since version 10.
        internal static Color MenuColor(string settings)
        {
            var parts = (settings ?? "").Split((char[])null, StringSplitOptions.RemoveEmptyEntries);
            int version;
            if (parts.Length >= 21 && int.TryParse(parts[0], out version) && version == 31)
            {
                // Version 31 ends with two enabled/R/G/B tuples. The Menu Color comes first.
                int start = parts.Length - 8, red, green, blue;
                if (parts[start] == "1" && int.TryParse(parts[start + 1], out red)
                    && int.TryParse(parts[start + 2], out green) && int.TryParse(parts[start + 3], out blue)
                    && red >= 0 && red <= 255 && green >= 0 && green <= 255 && blue >= 0 && blue <= 255)
                {
                    return ReadableAccent(red, green, blue);
                }
            }
            return Color.FromArgb(255, Color.FromArgb(accents[Setting(settings, 11, accents.Length, Blue)]));
        }

        private static Color ReadableAccent(int red, int green, int blue)
        {
            // Match the game menu's minimum accent luminance for dark text.
            Func<double, double> linear = c => c <= .04045 ? c / 12.92 : Math.Pow((c + .055) / 1.055, 2.4);
            Func<int, double, double> blend = (c, amount) => (c + (255 - c) * amount) / 255;
            Func<double, double> luminance = amount => .2126 * linear(blend(red, amount))
                + .7152 * linear(blend(green, amount)) + .0722 * linear(blend(blue, amount));
            if (luminance(0) >= .22) return Color.FromArgb(red, green, blue);
            double lo = 0, hi = 1;
            for (int i = 0; i < 18; ++i)
            {
                double mid = (lo + hi) / 2;
                if (luminance(mid) < .22) lo = mid;
                else hi = mid;
            }
            return Color.FromArgb((int)Math.Round(255 * blend(red, hi)),
                                  (int)Math.Round(255 * blend(green, hi)),
                                  (int)Math.Round(255 * blend(blue, hi)));
        }

        internal struct Keybind { public int Key; public uint Button; }     // a Windows key code and Controllers' button bits

        // The same order as menuKeys in src/MenuPreferences.h.
        private static readonly int[] keys = Codes();
        private const int F4 = 3, DpadUp = 5;

        internal static Keybind MenuKeybind(string settings)
        {
            return new Keybind
            {
                Key = keys[Setting(settings, 9, keys.Length, F4)],
                Button = Controllers.Buttons[Setting(settings, 10, Controllers.Buttons.Length, DpadUp)]
            };
        }

        private static int[] Codes()
        {
            var codes = new List<int>();
            Action<int, int> range = (first, count) => codes.AddRange(Enumerable.Range(first, count));
            range(0x70, 12);                                                // F1 to F12
            codes.AddRange(new[] { 0x24, 0x23, 0x2D, 0x21, 0x22 });         // Home, End, Insert, Page Up, Page Down
            range(0x7C, 12);                                                // F13 to F24
            range('A', 26);
            range('0', 10);
            codes.AddRange(new[] { 0x20, 0x09, 0x0D, 0x08, 0x2E });         // Space, Tab, Enter, Backspace, Delete
            codes.AddRange(new[] { 0x25, 0x27, 0x26, 0x28 });               // Left, Right, Up, Down
            range(0x60, 10);                                                // Num 0 to Num 9
            codes.AddRange(new[] { 0x6B, 0x6D, 0x6A, 0x6F, 0x6E });         // Num + - * / .
            codes.AddRange(new[] { 0xC0, 0xBD, 0xBB, 0xDB, 0xDD, 0xDC, 0xBA, 0xDE, 0xBC, 0xBE, 0xBF });  // ` - = [ ] \ ; ' , . /
            return codes.ToArray();
        }

        private static int Setting(string settings, int index, int count, int otherwise)
        {
            var values = (settings ?? "").Split(new[] { ' ', '\r', '\n' }, 13, StringSplitOptions.RemoveEmptyEntries);
            int version, value;
            return values.Length > 11 && int.TryParse(values[0], NumberStyles.None, CultureInfo.InvariantCulture, out version) && version >= 10
                && int.TryParse(values[index], NumberStyles.None, CultureInfo.InvariantCulture, out value) && value < count ? value : otherwise;
        }

        private static object Read(string key, string name)
        {
            using (var opened = Registry.CurrentUser.OpenSubKey(key)) return opened == null ? null : opened.GetValue(name);
        }

        private static void Write(string key, string name, object value)
        {
            using (var opened = Registry.CurrentUser.CreateSubKey(key))
                if (value == null) opened.DeleteValue(name, false); else opened.SetValue(name, value);
        }
    }
}
