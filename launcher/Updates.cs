// Finds, checks and starts updates. An update is only accepted when it carries Ascend's own signature,
// so nobody else can hand the launcher a file, even from the same download page.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Net;
using System.Security.Cryptography;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;

namespace Ascend.Launcher
{
    // The signed description of the newest version. tools\New-Update.ps1 writes it.
    internal sealed class Release
    {
        internal const string Heading = "Ascend update 1";
        public Version Version;
        public string File, Hash, Notes = "";
        public long Size;

        // Throws SwitchException for anything that isn't exactly what Ascend signed.
        public static Release Read(string text, string publicKey)
        {
            text = text.Replace("\r\n", "\n");
            int at = text.LastIndexOf("\nsignature=", StringComparison.Ordinal);
            if (at < 0) throw Untrusted();
            string signed = text.Substring(0, at + 1);
            byte[] signature;
            try { signature = Convert.FromBase64String(text.Substring(at + 11).Trim()); }
            catch (FormatException) { throw Untrusted(); }
            using (var rsa = new RSACryptoServiceProvider())
            using (var sha = new SHA256CryptoServiceProvider())
            {
                rsa.PersistKeyInCsp = false;
                rsa.FromXmlString(publicKey);
                if (!rsa.VerifyData(Encoding.UTF8.GetBytes(signed), sha, signature)) throw Untrusted();
            }

            var lines = signed.Split('\n');
            if (lines[0] != Heading) throw new SwitchException("This update needs a newer launcher. Download Ascend again to update.");
            var values = new Dictionary<string, string>();
            foreach (var line in lines)
            {
                int equals = line.IndexOf('=');
                if (equals > 0) values[line.Substring(0, equals)] = line.Substring(equals + 1);
            }
            var update = new Release();
            string value;
            if (!values.TryGetValue("version", out value) || !Version.TryParse(value, out update.Version)
                || !values.TryGetValue("file", out update.File) || !Regex.IsMatch(update.File, @"\A[A-Za-z0-9][A-Za-z0-9.\-]*\.exe\z")
                || !values.TryGetValue("sha256", out update.Hash) || !Regex.IsMatch(update.Hash, @"\A[0-9a-fA-F]{64}\z")
                || !values.TryGetValue("size", out value) || !long.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out update.Size))
                throw Untrusted();
            if (values.TryGetValue("notes", out value)) update.Notes = value;
            return update;
        }

        internal static SwitchException Untrusted()
        {
            return new SwitchException("The update didn't pass Ascend's safety check, so it wasn't installed.");
        }
    }

    internal sealed class Updater
    {
        private readonly string address, publicKey, folder;
        private readonly Version installed;

        public Updater(string address, string publicKey, Version installed, string folder)
        {
            this.address = address; this.publicKey = publicKey; this.installed = installed; this.folder = folder;
        }

#if PLAYTEST
        private const string Downloads = @"Ascend Playtest\Launcher\Updates";
#else
        private const string Downloads = @"Ascend\Launcher\Updates";
#endif

        public static Updater Create()
        {
            return new Updater(UpdateSource.Address, UpdateSource.Key, typeof(Updater).Assembly.GetName().Version,
                Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), Downloads));
        }

        // No download place is set yet, so there is nothing to look for.
        public bool Enabled { get { return address.Length > 0; } }

        // The newest version, or null when this is it. An older one is never offered, even when it is signed.
        public Release Look()
        {
            if (!Enabled) return null;
            Release update;
            using (var response = Open("update.txt"))
            using (var stream = response.GetResponseStream())
            {
                var text = new byte[64 * 1024];
                int length = 0, read;
                while (length < text.Length && (read = stream.Read(text, length, text.Length - length)) > 0) length += read;
                update = Release.Read(Encoding.UTF8.GetString(text, 0, length), publicKey);
            }
            return Same(update.Version) > Same(installed) ? update : null;
        }

        // Downloads the installer and returns its path once every byte is the signed one.
        public string Download(Release update, Action<int> percent, CancellationToken cancel)
        {
            Directory.CreateDirectory(folder);
            string path = Path.Combine(folder, update.File), part = path + ".part";
            if (System.IO.File.Exists(path) && Matches(path, update)) return path;
            foreach (var old in Directory.GetFiles(folder)) System.IO.File.Delete(old);
            using (var response = Open(update.File))
            using (var from = response.GetResponseStream())
            using (var to = System.IO.File.Create(part))
            {
                var buffer = new byte[128 * 1024];
                long done = 0;
                int read;
                while ((read = from.Read(buffer, 0, buffer.Length)) > 0)
                {
                    cancel.ThrowIfCancellationRequested();
                    done += read;
                    if (done > update.Size) break;      // never fill the disk with something that can't be right
                    to.Write(buffer, 0, read);
                    percent((int)(100 * done / Math.Max(1, update.Size)));
                }
            }
            if (!Matches(part, update)) { System.IO.File.Delete(part); throw Release.Untrusted(); }
            System.IO.File.Move(part, path);
            return path;
        }

        // Downloads the newest version, closes the game and starts its Setup, which reopens Ascend the same way.
        // False when this already is the newest. It looks again rather than trusting an earlier look, because a
        // newer release may have replaced the file since.
        public bool Install(IHost host, Action<Step, string, string> report, Action<string, string> run, CancellationToken cancel)
        {
            var next = Look();
            if (next == null) return false;
            int last = -1;
            string setup = Download(next, percent =>
            {
                if (percent != last) report(Step.Closing, "Downloading " + next.Version.ToString(3), percent + "%");
                last = percent;
            }, cancel);
            var mode = host.GameRunning ? host.GameAntiCheat() : null;
            new Switcher(host, report).CloseGame(cancel);
            cancel.ThrowIfCancellationRequested();
            // Held open so the file that was checked is the file that runs.
            using (var held = System.IO.File.Open(setup, FileMode.Open, FileAccess.Read, FileShare.Read))
            {
                if (!Matches(setup, next)) throw Release.Untrusted();
                run(setup, "--update" + (mode == null ? "" : mode.Value ? " --then=online" : " --then=offline"));
            }
            return true;
        }

        internal static bool Matches(string path, Release update)
        {
            using (var file = System.IO.File.OpenRead(path))
            using (var sha = SHA256.Create())
                return file.Length == update.Size
                    && BitConverter.ToString(sha.ComputeHash(file)).Replace("-", "").Equals(update.Hash, StringComparison.OrdinalIgnoreCase);
        }

        private WebResponse Open(string file)
        {
            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12 | (SecurityProtocolType)12288 /* TLS 1.3 */;
            try
            {
                var request = WebRequest.Create(new Uri(address + file));
                request.Timeout = 20000;
                var web = request as HttpWebRequest;
                if (web != null) { web.UserAgent = "AscendLauncher"; web.ReadWriteTimeout = 30000; }
                return request.GetResponse();
            }
            catch (WebException) { throw new SwitchException("Couldn't reach the update page. Check your connection, then try again."); }
        }

        // 0.6.38 and 0.6.38.0 are the same version.
        private static Version Same(Version v) { return new Version(v.Major, v.Minor, Math.Max(0, v.Build), Math.Max(0, v.Revision)); }
    }
}
