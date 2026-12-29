// The Start menu entry that Windows search finds, and the name and icon Windows puts on notifications.
using System;
using System.Drawing;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
#if PLAYTEST
using System.Windows.Forms;
#endif
using Microsoft.Win32;

namespace Ascend.Launcher
{
    internal static class StartMenu
    {
        private const string LauncherName = "Ascend Launcher.lnk", HubName = "Ascend.lnk";
        public static string Name = LauncherName, Id = "Ascend.Launcher", Title = "Ascend Launcher"; // Id ties the shortcut, window and notifications together.

        // The Ascend app replaces the launcher's entry with its own.
#if PLAYTEST
        // Playtest is "Ascend" too. Where another copy holds that name, such as a developer's own build,
        // it keeps it and Playtest's entry says which one it is.
        private const string SecondName = "Ascend Playtest.lnk";

        public static void UseHub() { UseHub(Path.GetDirectoryName(Application.ExecutablePath), Folders()); }

        public static void UseHub(string own, params string[] folders)
        {
            Name = HubName; Id = "Ascend.Hub.Playtest"; Title = "Ascend";
            foreach (var folder in folders)
            {
                string target = TargetOf(Path.Combine(folder, HubName));
                if (target != null && File.Exists(target) && !IsIn(target, own)) Name = SecondName;
            }
        }

        private static string[] Folders()
        {
            return new[] { Environment.GetFolderPath(Environment.SpecialFolder.Programs), Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory) };
        }

        private static bool IsIn(string file, string folder)
        {
            return file.StartsWith(folder.TrimEnd('\\') + "\\", StringComparison.OrdinalIgnoreCase);
        }

        private static string TargetOf(string shortcut)
        {
            if (!File.Exists(shortcut)) return null;
            var shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
            return Call(Call(shell, "CreateShortcut", BindingFlags.InvokeMethod, shortcut), "TargetPath", BindingFlags.GetProperty) as string;
        }
#else
        public static void UseHub() { Name = HubName; Id = "Ascend.Hub"; Title = "Ascend"; }
#endif

        // Windows caches an icon by its file name, so each color gets its own file.
        // Returns the picture for notifications.
        public static string Publish(string programs, string icons, string executable, Color color, byte[] icon, Image picture, string desktop = null)
        {
            Directory.CreateDirectory(programs);
            string file = WriteIcon(icons, color, icon);
            string image = Path.ChangeExtension(file, ".png");
            picture.Save(image, System.Drawing.Imaging.ImageFormat.Png);
            var shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
            WriteShortcut(shell, Path.Combine(programs, Name), executable, file);
            if (!string.IsNullOrEmpty(desktop) && File.Exists(Path.Combine(desktop, Name)))
                WriteShortcut(shell, Path.Combine(desktop, Name), executable, file);
            if (Name != LauncherName)
            {
#if PLAYTEST
                // Releases before this one called the entry "Ascend Playtest".
                if (Name == HubName)
                    foreach (var folder in new[] { programs, desktop })
                    {
                        if (string.IsNullOrEmpty(folder)) continue;
                        string before = Path.Combine(folder, SecondName), target = TargetOf(before);
                        if (target == null || !IsIn(target, Path.GetDirectoryName(executable))) continue;
                        if (folder == desktop) WriteShortcut(shell, Path.Combine(folder, Name), executable, file);
                        File.Delete(before);
                    }
#endif
                string old = Path.Combine(programs, LauncherName), oldDesktop = string.IsNullOrEmpty(desktop) ? null : Path.Combine(desktop, LauncherName);
                File.Delete(old);
                if (oldDesktop != null && File.Exists(oldDesktop))
                {
                    WriteShortcut(shell, Path.Combine(desktop, Name), executable, file);
                    File.Delete(oldDesktop);
                }
            }
            else
            {
                string legacy = Path.Combine(programs, HubName);
                if (File.Exists(legacy))
                {
                    var previous = Call(shell, "CreateShortcut", BindingFlags.InvokeMethod, legacy);
                    var previousTarget = Call(previous, "TargetPath", BindingFlags.GetProperty) as string;
                    if (string.Equals(previousTarget, executable, StringComparison.OrdinalIgnoreCase)) File.Delete(legacy);
                }
            }
            foreach (var old in Directory.GetFiles(icons, "Ascend-*.*"))
                if (!string.Equals(old, file, StringComparison.OrdinalIgnoreCase) && !string.Equals(old, image, StringComparison.OrdinalIgnoreCase))
                    File.Delete(old);
            SHChangeNotify(0x08000000 /* SHCNE_ASSOCCHANGED: redraw icons */, 0, IntPtr.Zero, IntPtr.Zero);
            return image;
        }

        public static void PublishDesktop(string desktop, string icons, string executable, Color color, byte[] icon)
        {
            Directory.CreateDirectory(desktop);
            string file = WriteIcon(icons, color, icon);
            var shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell"));
            WriteShortcut(shell, Path.Combine(desktop, Name), executable, file);
            SHChangeNotify(0x08000000 /* SHCNE_ASSOCCHANGED: redraw icons */, 0, IntPtr.Zero, IntPtr.Zero);
        }

        public static void Remove(string programs, string desktop, string icons)
        {
            File.Delete(Path.Combine(programs, Name));
            File.Delete(Path.Combine(desktop, Name));
            if (Directory.Exists(icons)) foreach (var file in Directory.GetFiles(icons, "Ascend-*.*")) File.Delete(file);
            Registry.CurrentUser.DeleteSubKeyTree(@"Software\Classes\AppUserModelId\" + Id, false);
        }

        private static string WriteIcon(string icons, Color color, byte[] icon)
        {
            Directory.CreateDirectory(icons);
            string file = Path.Combine(icons, string.Format("Ascend-{0:X6}.ico", color.ToArgb() & 0xFFFFFF));
            File.WriteAllBytes(file, icon);
            return file;
        }

        private static void WriteShortcut(object shell, string shortcut, string executable, string iconFile)
        {
            var link = Call(shell, "CreateShortcut", BindingFlags.InvokeMethod, shortcut);
            Call(link, "TargetPath", BindingFlags.SetProperty, executable);
            Call(link, "WorkingDirectory", BindingFlags.SetProperty, Path.GetDirectoryName(executable));
            Call(link, "IconLocation", BindingFlags.SetProperty, iconFile + ",0");
            Call(link, "Description", BindingFlags.SetProperty, Title);
            Call(link, "Save", BindingFlags.InvokeMethod);
            SetId(shortcut);
        }

        // Without this, Windows keeps the first icon it ever saw for the launcher's notifications.
        public static void NameNotifications(string image)
        {
            using (var key = Registry.CurrentUser.CreateSubKey(@"Software\Classes\AppUserModelId\" + Id))
            {
                key.SetValue("DisplayName", Title);
                key.SetValue("IconUri", image);
            }
        }

        private static void SetId(string shortcut)
        {
            var store = typeof(IPropertyStore).GUID;
            IPropertyStore properties;
            SHGetPropertyStoreFromParsingName(shortcut, IntPtr.Zero, 2 /* read and write */, ref store, out properties);
            var key = new PropertyKey { Format = new Guid("9F4C2855-9F79-4B39-A8D0-E1D42DE1D5F3"), Id = 5 };    // AppUserModel.ID
            var value = new PropertyValue { Type = 31 /* text */, Text = Marshal.StringToCoTaskMemUni(Id) };
            try { properties.SetValue(ref key, ref value); properties.Commit(); }
            finally { Marshal.FreeCoTaskMem(value.Text); Marshal.ReleaseComObject(properties); }
        }

        private static object Call(object target, string member, BindingFlags kind, params object[] args)
        {
            return target.GetType().InvokeMember(member, kind, null, target, args);
        }

        [StructLayout(LayoutKind.Sequential, Pack = 4)] private struct PropertyKey { public Guid Format; public int Id; }
        [StructLayout(LayoutKind.Sequential)] private struct PropertyValue { public ushort Type, A, B, C; public IntPtr Text, Rest; }

        [ComImport, Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
        private interface IPropertyStore
        {
            void GetCount(out int count);
            void GetAt(int index, out PropertyKey key);
            void GetValue(ref PropertyKey key, out PropertyValue value);
            void SetValue(ref PropertyKey key, ref PropertyValue value);
            void Commit();
        }

        [DllImport("shell32.dll", CharSet = CharSet.Unicode, PreserveSig = false)]
        private static extern void SHGetPropertyStoreFromParsingName(string path, IntPtr context, int flags, ref Guid id, out IPropertyStore store);
        [DllImport("shell32.dll")] private static extern void SHChangeNotify(int change, uint flags, IntPtr first, IntPtr second);
    }
}
