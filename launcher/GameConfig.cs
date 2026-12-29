// Rocket League's match feed setting, adjusted only while the game is closed.
using System;
using System.IO;
using System.Text;

namespace Ascend.Launcher
{
    internal static class GameConfig
    {
        private static readonly string folder = Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments), @"My Games\Rocket League\TAGame\Config");
        public static readonly string Stats = Path.Combine(folder, "TAStatsAPI.ini");

        // Every byte the change doesn't touch stays as it was. A file that can't be changed is left alone.
        public static void Edit(string file, Func<string, string> change)
        {
            try
            {
                byte[] bytes = File.ReadAllBytes(file);
                var encoding = bytes.Length > 1 && bytes[0] == 0xFF && bytes[1] == 0xFE ? Encoding.Unicode : Encoding.GetEncoding(28591);
                string content = encoding.GetString(bytes), changed = change(content);
                if (changed != content) File.WriteAllBytes(file, encoding.GetBytes(changed));
            }
            catch (IOException) { }
            catch (UnauthorizedAccessException) { }
        }
    }
}
