# Run with Windows PowerShell. Uses the bundled TTFs and System.Drawing.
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

public static class BoardHudAtlas
{
    private const int CellWidth = 96, CellHeight = 120, Columns = 16, Rows = 6;
    private const int FontPixels = 96, Padding = 8;
    private const int PlatesY = 2 * Rows * CellHeight;
    private const int PlateCellWidth = 508, PlateRowHeight = 240, PlateSize = 48;
    private const int TabWidth = 500, TabHeight = 184;
    private const int MidColumns = 10, MidRows = 10, MidY = 0;
    private const int SmallColumns = 20, SmallRows = 5, SmallY = MidRows * CellHeight;

    private static void Downsample(Graphics g, Bitmap source, int divisor, int columns, int rows, int y)
    {
        g.InterpolationMode = InterpolationMode.HighQualityBicubic;
        g.CompositingMode = CompositingMode.SourceCopy;
        int w = CellWidth / divisor, h = CellHeight / divisor;
        for (int weight = 0; weight < 2; ++weight)
        for (int i = 0; i < 95; ++i)
        {
            var dst = new Rectangle(Columns * CellWidth + i % columns * w, y + (weight * rows + i / columns) * h, w, h);
            g.DrawImage(source, dst, i % Columns * CellWidth, (weight * Rows + i / Columns) * CellHeight,
                        CellWidth, CellHeight, GraphicsUnit.Pixel);
        }
        g.CompositingMode = CompositingMode.SourceOver;
    }

    // Bilinear sampling also looks at fully transparent texels. Keep the white
    // mask's RGB in those texels so filtering changes its coverage only.
    private static void WhitenMask(Bitmap bitmap, Rectangle region)
    {
        var data = bitmap.LockBits(region, ImageLockMode.ReadWrite, PixelFormat.Format32bppArgb);
        try
        {
            var row = new byte[region.Width * 4];
            for (int y = 0; y < region.Height; ++y)
            {
                IntPtr at = IntPtr.Add(data.Scan0, y * data.Stride);
                Marshal.Copy(at, row, 0, row.Length);
                for (int i = 0; i < row.Length; i += 4) row[i] = row[i + 1] = row[i + 2] = 255;
                Marshal.Copy(row, 0, at, row.Length);
            }
        }
        finally { bitmap.UnlockBits(data); }
    }

    private static GraphicsPath Glyph(char ch, FontFamily family, FontStyle style, StringFormat format)
    {
        var path = new GraphicsPath();
        path.AddString(ch.ToString(), family, (int)style, FontPixels, PointF.Empty, format);
        return path;
    }

    // Use the outline's unhinted horizontal metrics from the TTF.
    private static int[] Advances(string file)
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
        var advances = new int[95];
        for (int ch = 32; ch < 127; ++ch)
        {
            int segment = 0;
            while (word(end + segment) < ch) segment += 2;
            int offset = word(range + segment);
            int glyph = offset == 0 ? ch : word(range + segment + offset + 2 * (ch - word(start + segment)));
            glyph = (glyph + word(delta + segment)) & 65535;
            advances[ch - 32] = (int)Math.Round(FontPixels * word(metrics + 4 * Math.Min(glyph, lastMetric)) / (double)units);
        }
        return advances;
    }

    private static void DrawFont(Graphics g, string fonts, FontStyle style, int firstRow, StringBuilder header)
    {
        // The atlas keeps a "regular" and a "bold" set; the regular one is drawn with SemiBold.
        var name = style == FontStyle.Bold ? "Bold" : "Regular";
        var face = style == FontStyle.Bold ? "Bold" : "SemiBold";
        var file = Path.Combine(fonts, "BarlowSemiCondensed-" + face + ".ttf");
        var advances = Advances(file);
        using (var collection = new PrivateFontCollection())
        {
            collection.AddFontFile(file);
            using (var family = collection.Families[0])
            using (var format = (StringFormat)StringFormat.GenericTypographic.Clone())
            using (var cap = Glyph('H', family, style, format))
            {
                var capBounds = cap.GetBounds();
                float top = (CellHeight - capBounds.Height) / 2 - capBounds.Top;
                header.AppendLine("inline constexpr std::array " + name.ToLowerInvariant() + "Advances{");
                for (int i = 0; i < 95; ++i)
                {
                    char ch = (char)(32 + i);
                    // Archivo gives the grave accent zero width. In a key binding
                    // it is a standalone character, so center it in a short cell.
                    int advance = ch == (char)96 ? 28 : advances[i];
                    if (advance <= 0) throw new InvalidOperationException("Missing glyph advance: " + ch);
                    if (i % Columns == 0) header.Append("    ");
                    header.Append(advance).Append(',');
                    header.Append((i + 1) % Columns == 0 || i == 94 ? Environment.NewLine : " ");
                    if (ch == ' ') continue;
                    using (var path = Glyph(ch, family, style, format))
                    using (var shift = new Matrix())
                    {
                        var bounds = path.GetBounds();
                        float left = ch == (char)96 ? (advance - bounds.Width) / 2 - bounds.Left : 0;
                        if (bounds.Left + left + Padding < 1 || bounds.Right + left > advance + Padding - 1 ||
                            bounds.Top + top < 1 || bounds.Bottom + top > CellHeight - 1)
                            throw new InvalidOperationException("Glyph exceeds its padded cell: " + ch);
                        shift.Translate(i % Columns * CellWidth + Padding + left, (firstRow + i / Columns) * CellHeight + top);
                        path.Transform(shift);
                        g.FillPath(Brushes.White, path);
                    }
                }
                header.AppendLine("};");
            }
        }
    }

    private static GraphicsPath Rounded(PointF[] corners, float radius)
    {
        var path = new GraphicsPath();
        for (int i = 0; i < corners.Length; ++i)
        {
            PointF corner = corners[i], before = corners[(i + 3) % 4], after = corners[(i + 1) % 4];
            var start = Toward(corner, before, radius);
            var end = Toward(corner, after, radius);
            path.AddBezier(start, Toward(corner, before, radius * .45f),
                           Toward(corner, after, radius * .45f), end);
        }
        path.CloseFigure();
        return path;
    }

    private static PointF Toward(PointF from, PointF to, float distance)
    {
        var dx = to.X - from.X;
        var dy = to.Y - from.Y;
        var t = distance / (float)Math.Sqrt(dx * dx + dy * dy);
        return new PointF(from.X + t * dx, from.Y + t * dy);
    }

    private static void DrawPlate(Graphics g, float x, float y, float w, float h,
                                  float slant, Color face, Color edge)
    {
        const float border = 4;
        var innerRight = border * (float)Math.Sqrt(1 + slant * slant / (h * h));
        using (var frame = Rounded(new[] { new PointF(x, y), new PointF(x + w - slant, y),
            new PointF(x + w, y + h), new PointF(x, y + h) }, 12))
        using (var inset = Rounded(new[] { new PointF(x + border, y + border),
            new PointF(x + w - slant - innerRight + border * slant / h, y + border),
            new PointF(x + w - innerRight - border * slant / h, y + h - border),
            new PointF(x + border, y + h - border) }, 8))
        using (var edgeBrush = new SolidBrush(edge))
        using (var faceBrush = new SolidBrush(face))
        {
            g.FillPath(edgeBrush, frame);
            g.FillPath(faceBrush, inset);
        }
    }

    // Controller buttons, so the HUD depends on one image that is known to load in game. Each has a large and
    // a small prefiltered copy. Slots follow training::controllerButtons, then the plain sticks and an empty ring.
    private const int PadX = 520, PadY = 1800, PadLarge = 64, PadSmall = 32, PadGap = 4;
    private static readonly string[] Pads = { null,
        "KenneyPlayStation/playstation4_button_share.png", "KenneyPlayStation/playstation4_button_options.png",
        "KenneyPlayStation/playstation_button_l3.png", "KenneyPlayStation/playstation_button_r3.png",
        "ControllerDpad/dpad_up.png", "ControllerDpad/dpad_down.png", "ControllerDpad/dpad_left.png", "ControllerDpad/dpad_right.png",
        "KenneyPlayStation/playstation_trigger_l1.png", "KenneyPlayStation/playstation_trigger_r1.png",
        "KenneyPlayStation/playstation_button_color_cross.png", "KenneyPlayStation/playstation_button_color_circle.png",
        "KenneyPlayStation/playstation_button_color_square.png", "KenneyPlayStation/playstation_button_color_triangle.png",
        "KenneyPlayStation/playstation_trigger_l2.png", "KenneyPlayStation/playstation_trigger_r2.png",
        "BetterTrainingLeftStick.png", "BetterTrainingRightStick.png", "ring" };

    private static Rectangle PadCell(int slot, bool large)
    {
        return new Rectangle(PadX + slot * (PadLarge + PadGap), PadY + (large ? 0 : PadLarge + PadGap),
                             large ? PadLarge : PadSmall, large ? PadLarge : PadSmall);
    }

    // Halving first keeps thin strokes when a 128 pixel source becomes a 32 pixel copy.
    private static Bitmap Scaled(Bitmap source, int size)
    {
        var current = new Bitmap(source);
        while (current.Width > 2 * size)
        {
            var half = Resized(current, current.Width / 2);
            current.Dispose();
            current = half;
        }
        var result = Resized(current, size);
        current.Dispose();
        return result;
    }

    private static Bitmap Resized(Bitmap source, int size)
    {
        var result = new Bitmap(size, size, PixelFormat.Format32bppArgb);
        using (var g = Graphics.FromImage(result))
        using (var edges = new ImageAttributes())
        {
            edges.SetWrapMode(WrapMode.TileFlipXY);
            g.CompositingMode = CompositingMode.SourceCopy;
            g.InterpolationMode = InterpolationMode.HighQualityBicubic;
            g.PixelOffsetMode = PixelOffsetMode.HighQuality;
            g.DrawImage(source, new Rectangle(0, 0, size, size), 0, 0, source.Width, source.Height, GraphicsUnit.Pixel, edges);
        }
        return result;
    }

    // Give clear pixels beside an edge the edge's own color, or sampling darkens the outline.
    private static void Bleed(Bitmap icon)
    {
        for (int pass = 0; pass < 2; ++pass)
        using (var before = new Bitmap(icon))
        for (int y = 0; y < icon.Height; ++y)
        for (int x = 0; x < icon.Width; ++x)
        {
            if (before.GetPixel(x, y).A > 0) continue;
            int r = 0, g = 0, b = 0, weight = 0;
            for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
                int sx = x + dx, sy = y + dy;
                if (sx < 0 || sy < 0 || sx >= icon.Width || sy >= icon.Height) continue;
                var c = before.GetPixel(sx, sy);
                r += c.R * c.A; g += c.G * c.A; b += c.B * c.A; weight += c.A;
            }
            // Alpha 1 is invisible and survives the second pass and the PNG.
            if (weight > 0) icon.SetPixel(x, y, Color.FromArgb(1, r / weight, g / weight, b / weight));
        }
    }

    private static void DrawPads(Bitmap atlas, string assets)
    {
        for (int slot = 1; slot < Pads.Length; ++slot)
        {
            Bitmap source;
            if (Pads[slot] == "ring")
            {
                source = new Bitmap(128, 128, PixelFormat.Format32bppArgb);
                using (var g = Graphics.FromImage(source))
                using (var pen = new Pen(Color.White, 7))
                {
                    g.SmoothingMode = SmoothingMode.AntiAlias;
                    g.DrawEllipse(pen, 18, 18, 92, 92);
                }
            }
            else source = new Bitmap(Path.Combine(assets, Pads[slot]));
            using (source)
            foreach (bool large in new[] { true, false })
            {
                var cell = PadCell(slot, large);
                using (var icon = Scaled(source, cell.Width))
                {
                    Bleed(icon);
                    for (int y = 0; y < cell.Height; ++y)
                    for (int x = 0; x < cell.Width; ++x) atlas.SetPixel(cell.X + x, cell.Y + y, icon.GetPixel(x, y));
                }
                // These take a color when drawn.
                if (slot >= 17) WhitenMask(atlas, cell);
            }
        }
    }

    public static void Build(string root)
    {
        var fonts = Path.Combine(root, "assets");
        var header = new StringBuilder(
            "#pragma once\n#include <array>\n\n" +
            "// Generated by tools/New-BoardHudAtlas.ps1. Advances cover ASCII 32 through 126.\n" +
            "namespace training::board::atlas {\n" +
            "inline constexpr char filename[] = \"AscendBoardHUD.png\";\n");
        header.AppendLine("inline constexpr int cellWidth = " + CellWidth + ", cellHeight = " + CellHeight +
            ", fontPixels = " + FontPixels + ", padding = " + Padding + ";");
        header.AppendLine("struct GlyphLevel { int divisor, columns, rows, x, y; };");
        header.AppendLine("inline constexpr GlyphLevel high{1, " + Columns + ", " + Rows + ", 0, 0};");
        header.AppendLine("inline constexpr GlyphLevel mid{2, " + MidColumns + ", " + MidRows + ", " +
            Columns * CellWidth + ", " + MidY + "};");
        header.AppendLine("inline constexpr GlyphLevel lowResolution{4, " + SmallColumns + ", " + SmallRows + ", " +
            Columns * CellWidth + ", " + SmallY + "};");
        header.AppendLine("inline constexpr int platesY = " + PlatesY + ", plateCellWidth = " + PlateCellWidth +
            ", plateRowHeight = " + PlateRowHeight + ", plateSize = " + PlateSize +
            ", tabWidth = " + TabWidth + ", tabHeight = " + TabHeight + ";");
        header.AppendLine("// Controller buttons by training::controllerButtons index, then the plain sticks and an empty ring.");
        header.AppendLine("inline constexpr int padX = " + PadX + ", padY = " + PadY + ", padLarge = " + PadLarge +
            ", padSmall = " + PadSmall + ", padGap = " + PadGap + ", padStick = 17, padRing = 19;");
        using (var bitmap = new Bitmap(2048, 2048, PixelFormat.Format32bppArgb))
        {
            using (var g = Graphics.FromImage(bitmap))
            {
                g.SmoothingMode = SmoothingMode.AntiAlias;
                g.PixelOffsetMode = PixelOffsetMode.HighQuality;
                g.TextRenderingHint = TextRenderingHint.AntiAlias;
                DrawFont(g, fonts, FontStyle.Regular, 0, header);
                DrawFont(g, fonts, FontStyle.Bold, Rows, header);
                using (var source = bitmap.Clone(new Rectangle(0, 0, Columns * CellWidth, PlatesY), PixelFormat.Format32bppArgb))
                {
                    Downsample(g, source, 2, MidColumns, MidRows, MidY);
                    Downsample(g, source, 4, SmallColumns, SmallRows, SmallY);
                }
                var faces = new[] { Color.FromArgb(23, 24, 26), Color.FromArgb(22, 56, 42), Color.FromArgb(66, 29, 31),
                    Color.FromArgb(42, 44, 47), Color.FromArgb(74, 57, 18) };
                var edges = new[] { Color.FromArgb(63, 66, 69), Color.FromArgb(60, 156, 101), Color.FromArgb(176, 74, 72),
                    Color.FromArgb(58, 61, 65), Color.FromArgb(250, 189, 71) };
                for (int i = 0; i < faces.Length; ++i)
                {
                    // Leave gutters for bilinear sampling and keep the panel corners at 4x.
                    float x = (i % 3) * PlateCellWidth + 2, y = PlatesY + (i / 3) * PlateRowHeight + 2;
                    DrawPlate(g, x, y, PlateSize, PlateSize, 0, faces[i], edges[i]);
                    // The angled clock tab has no active face.
                    if (i != 3) DrawPlate(g, x, y + PlateSize + 4, TabWidth, TabHeight, TabWidth * .13f, faces[i], edges[i]);
                }
            }
            WhitenMask(bitmap, new Rectangle(0, 0, Columns * CellWidth, PlatesY));
            WhitenMask(bitmap, new Rectangle(Columns * CellWidth, 0, MidColumns * CellWidth / 2, PlatesY));
            WhitenMask(bitmap, new Rectangle(Columns * CellWidth, PlatesY, SmallColumns * CellWidth / 4, SmallY + 2 * SmallRows * CellHeight / 4 - PlatesY));
            DrawPads(bitmap, fonts);
            bitmap.Save(Path.Combine(fonts, "AscendBoardHUD.png"), ImageFormat.Png);
        }
        header.AppendLine("} // namespace training::board::atlas");
        File.WriteAllText(Path.Combine(root, "src", "BoardGlyphs.h"), header.ToString().Replace("\r\n", "\n"));
    }
}
'@
[BoardHudAtlas]::Build((Split-Path -Parent $PSScriptRoot))
