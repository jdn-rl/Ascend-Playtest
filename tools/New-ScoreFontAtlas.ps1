# Run with Windows PowerShell. Draws the slanted score lettering of the Freestyle HUD from the bundled Barlow Semi
# Condensed Bold: for every glyph a face, a top highlight, a smooth round outline and a soft halo, all white, so the
# HUD colors each one as it draws. Writes assets/AscendScoreFont.png and src/ScoreGlyphs.h.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Drawing.Text;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

public static class ScoreFontAtlas
{
    private const int Size = 2048;
    private const float Slant = .17f;
    private const string BigChars = "0123456789,+";

    // One set of glyph cells: the layers are stacked, each `Rows` rows of `Columns` cells.
    private sealed class Set
    {
        public string Chars;
        public int Font, Pad, CellWidth, CellHeight, Columns, Y, Layers;
        public float Outline, Spread;
        public int Blur;
        public int Rows { get { return (Chars.Length + Columns - 1) / Columns; } }
        public Rectangle Cell(int glyph, int layer)
        {
            return new Rectangle(glyph % Columns * CellWidth, Y + (layer * Rows + glyph / Columns) * CellHeight,
                                 CellWidth, CellHeight);
        }
    }

    // Unhinted horizontal metrics from the TTF, in pixels at the given size.
    private static int[] Advances(string file, string chars, int size)
    {
        var bytes = File.ReadAllBytes(file);
        Func<int, int> word = at => (bytes[at] << 8) | bytes[at + 1];
        Func<int, int> dword = at => (word(at) << 16) | word(at + 2);
        Func<string, int> table = tag => {
            for (int at = 12; at < 12 + 16 * word(4); at += 16)
                if (Encoding.ASCII.GetString(bytes, at, 4) == tag) return dword(at + 8);
            throw new InvalidDataException("Missing TTF table: " + tag);
        };
        int cmap = table("cmap"), map = 0;
        for (int i = 0; i < word(cmap + 2); ++i)
        {
            int candidate = cmap + dword(cmap + 8 + 8 * i);
            if (word(candidate) == 4) { map = candidate; break; }
        }
        if (map == 0) throw new InvalidDataException("Missing BMP character map");
        int units = word(table("head") + 18);
        int metrics = table("hmtx"), lastMetric = word(table("hhea") + 34) - 1;
        int segments = word(map + 6) / 2, end = map + 14, start = end + 2 * segments + 2;
        int delta = start + 2 * segments, range = delta + 2 * segments;
        var advances = new int[chars.Length];
        for (int i = 0; i < chars.Length; ++i)
        {
            int ch = chars[i], segment = 0;
            while (word(end + segment) < ch) segment += 2;
            int offset = word(range + segment);
            int glyph = offset == 0 ? ch : word(range + segment + offset + 2 * (ch - word(start + segment)));
            glyph = (glyph + word(delta + segment)) & 65535;
            advances[i] = (int)Math.Round(size * word(metrics + 4 * Math.Min(glyph, lastMetric)) / (double)units);
        }
        return advances;
    }

    // The coverage of a glyph grown by `grow` pixels, one byte a pixel.
    private static float[] Coverage(GraphicsPath path, int width, int height, float grow)
    {
        using (var bitmap = new Bitmap(width, height, PixelFormat.Format32bppArgb))
        {
            using (var g = Graphics.FromImage(bitmap))
            using (var pen = new Pen(Color.White, Math.Max(.01f, 2 * grow)))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                pen.LineJoin = LineJoin.Round;
                if (grow > 0) g.DrawPath(pen, path);
                g.FillPath(Brushes.White, path);
            }
            var alpha = new float[width * height];
            var data = bitmap.LockBits(new Rectangle(0, 0, width, height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
            var row = new byte[width * 4];
            for (int y = 0; y < height; ++y)
            {
                Marshal.Copy(IntPtr.Add(data.Scan0, y * data.Stride), row, 0, row.Length);
                for (int x = 0; x < width; ++x) alpha[y * width + x] = row[x * 4 + 3] / 255f;
            }
            bitmap.UnlockBits(data);
            return alpha;
        }
    }

    // Three box blurs come close to a Gaussian.
    private static void Blur(float[] alpha, int width, int height, int radius)
    {
        var next = new float[alpha.Length];
        for (int pass = 0; pass < 6; ++pass)
        {
            bool across = pass % 2 == 0;
            for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                float sum = 0;
                for (int d = -radius; d <= radius; ++d)
                {
                    int sx = across ? x + d : x, sy = across ? y : y + d;
                    if (sx >= 0 && sy >= 0 && sx < width && sy < height) sum += alpha[sy * width + sx];
                }
                next[y * width + x] = sum / (2 * radius + 1);
            }
            Array.Copy(next, alpha, alpha.Length);
        }
    }

    private static void Put(byte[] atlas, Rectangle cell, float[] alpha, string what)
    {
        for (int y = 0; y < cell.Height; ++y)
        for (int x = 0; x < cell.Width; ++x)
        {
            byte value = (byte)Math.Round(255 * Math.Max(0, Math.Min(1, alpha[y * cell.Width + x])));
            // A mask cut off at the edge of its cell would show as a hard line.
            if (value > 24 && (x == 0 || y == 0 || x == cell.Width - 1 || y == cell.Height - 1))
                throw new InvalidOperationException("Glyph exceeds its padded cell: " + what);
            atlas[((cell.Y + y) * Size + cell.X + x) * 4 + 3] = value;
        }
    }

    private static int[] Draw(byte[] atlas, FontFamily family, StringFormat format, string file, Set set)
    {
        var advances = Advances(file, set.Chars, set.Font);
        float capTop, capHeight;
        using (var cap = new GraphicsPath())
        {
            cap.AddString("H", family, (int)FontStyle.Bold, set.Font, PointF.Empty, format);
            var bounds = cap.GetBounds();
            capHeight = bounds.Height;
            capTop = (set.CellHeight - bounds.Height) / 2;
            capTop -= bounds.Top;
        }
        for (int i = 0; i < set.Chars.Length; ++i)
        {
            char ch = set.Chars[i];
            if (ch == ' ') continue;
            if (advances[i] + 2 * set.Pad > set.CellWidth) throw new InvalidOperationException("Glyph is too wide: " + ch);
            using (var path = new GraphicsPath())
            using (var shift = new Matrix(1, 0, -Slant, 1, set.Pad + Slant * set.CellHeight * .5f, 0))
            {
                path.AddString(ch.ToString(), family, (int)FontStyle.Bold, set.Font, new PointF(0, capTop), format);
                path.Transform(shift);
                int w = set.CellWidth, h = set.CellHeight;
                float weight = set.Font * .012f;
                var face = Coverage(path, w, h, weight);
                var shine = (float[])face.Clone();
                float top = (h - capHeight) / 2;
                for (int y = 0; y < h; ++y)
                {
                    float fade = Math.Max(0, Math.Min(1, 1 - (y - top - .12f * capHeight) / (.56f * capHeight)));
                    for (int x = 0; x < w; ++x) shine[y * w + x] *= fade;
                }
                var halo = Coverage(path, w, h, weight + set.Spread);
                Blur(halo, w, h, set.Blur);
                var what = ch.ToString();
                Put(atlas, set.Cell(i, 0), face, what);
                Put(atlas, set.Cell(i, 1), shine, what);
                Put(atlas, set.Cell(i, 2), Coverage(path, w, h, weight + set.Outline), what);
                Put(atlas, set.Cell(i, 3), halo, what);
            }
        }
        return advances;
    }

    // Halves the text set, for lettering too small to sample from the full size.
    private static void Halve(byte[] atlas, Set from, Set to)
    {
        for (int layer = 0; layer < 4; ++layer)
        {
            if (layer == 1) continue; // Small lettering has no highlight.
            int target = layer == 0 ? 0 : layer - 1;
            for (int i = 0; i < from.Chars.Length; ++i)
            {
                Rectangle a = from.Cell(i, layer), b = to.Cell(i, target);
                for (int y = 0; y < b.Height; ++y)
                for (int x = 0; x < b.Width; ++x)
                {
                    int sum = 0;
                    for (int dy = 0; dy < 2; ++dy)
                    for (int dx = 0; dx < 2; ++dx) sum += atlas[((a.Y + 2 * y + dy) * Size + a.X + 2 * x + dx) * 4 + 3];
                    atlas[((b.Y + y) * Size + b.X + x) * 4 + 3] = (byte)((sum + 2) / 4);
                }
            }
        }
    }

    private static string List(int[] values)
    {
        var text = new StringBuilder();
        for (int i = 0; i < values.Length; ++i)
        {
            if (i % 16 == 0) text.Append("    ");
            text.Append(values[i]).Append(',');
            text.Append((i + 1) % 16 == 0 || i == values.Length - 1 ? "\n" : " ");
        }
        return text.ToString();
    }

    public static void Build(string root)
    {
        var assets = Path.Combine(root, "assets");
        var file = Path.Combine(assets, "BarlowSemiCondensed-Bold.ttf");
        var chars = new StringBuilder();
        for (int ch = 32; ch < 96; ++ch) chars.Append((char)ch);
        var big = new Set { Chars = BigChars, Font = 112, Pad = 30, CellWidth = 128, CellHeight = 160, Columns = 16,
                            Y = 0, Layers = 4, Outline = 4.6f, Spread = 8f, Blur = 5 };
        var text = new Set { Chars = chars.ToString(), Font = 56, Pad = 16, CellWidth = 80, CellHeight = 88, Columns = 25,
                             Y = 640, Layers = 4, Outline = 2.8f, Spread = 4.5f, Blur = 2 };
        var tiny = new Set { Chars = text.Chars, Font = 28, Pad = 8, CellWidth = 40, CellHeight = 44, Columns = 50,
                              Y = 1696, Layers = 3 };

        var atlas = new byte[Size * Size * 4];
        for (int i = 0; i < atlas.Length; i += 4) atlas[i] = atlas[i + 1] = atlas[i + 2] = 255;
        int[] bigAdvances, textAdvances;
        using (var collection = new PrivateFontCollection())
        {
            collection.AddFontFile(file);
            using (var family = collection.Families[0])
            using (var format = (StringFormat)StringFormat.GenericTypographic.Clone())
            {
                bigAdvances = Draw(atlas, family, format, file, big);
                textAdvances = Draw(atlas, family, format, file, text);
            }
        }
        Halve(atlas, text, tiny);

        using (var bitmap = new Bitmap(Size, Size, PixelFormat.Format32bppArgb))
        {
            var data = bitmap.LockBits(new Rectangle(0, 0, Size, Size), ImageLockMode.WriteOnly, PixelFormat.Format32bppArgb);
            Marshal.Copy(atlas, 0, data.Scan0, atlas.Length);
            bitmap.UnlockBits(data);
            bitmap.Save(Path.Combine(assets, "AscendScoreFont.png"), ImageFormat.Png);
        }

        var header = new StringBuilder(
            "#pragma once\n#include <array>\n\n" +
            "// Generated by tools/New-ScoreFontAtlas.ps1. The slanted lettering of the Freestyle score.\n" +
            "namespace training::score::atlas {\n" +
            "inline constexpr char filename[] = \"AscendScoreFont.png\";\n" +
            "// Layers of a full size set, in order. The halved set leaves out the shine.\n" +
            "enum Layer { face, shine, outline, halo };\n" +
            "struct GlyphSet { int fontPixels, pad, cellWidth, cellHeight, columns, rows, y; bool shines; };\n");
        foreach (var named in new[] { Tuple.Create("big", big), Tuple.Create("text", text), Tuple.Create("tiny", tiny) })
        {
            var set = named.Item2;
            header.AppendLine("inline constexpr GlyphSet " + named.Item1 + "{" + set.Font + ", " + set.Pad + ", " +
                set.CellWidth + ", " + set.CellHeight + ", " + set.Columns + ", " + set.Rows + ", " + set.Y + ", " +
                (set.Layers == 4 ? "true" : "false") + "};");
        }
        header.Append("// The big set holds only these, for the score.\n");
        header.Append("inline constexpr char bigChars[] = \"" + BigChars + "\";\n");
        header.Append("inline constexpr std::array bigAdvances{\n" + List(bigAdvances) + "};\n");
        header.Append("// The other sets hold ASCII 32 through 95, so no lower case.\n");
        header.Append("inline constexpr std::array textAdvances{\n" + List(textAdvances) + "};\n");
        header.Append("} // namespace training::score::atlas\n");
        File.WriteAllText(Path.Combine(root, "src", "ScoreGlyphs.h"), header.ToString().Replace("\r\n", "\n"));
    }
}
'@
[ScoreFontAtlas]::Build((Split-Path -Parent $PSScriptRoot))
