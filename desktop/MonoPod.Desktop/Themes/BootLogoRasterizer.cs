using System.Buffers.Binary;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using MonoPod.Core;

namespace MonoPod.Desktop.Themes;

public static class BootLogoRasterizer
{
    public static BootLogoDocument Import(Image image, Color background)
    {
        if (image.Width > 4096 || image.Height > 4096)
            throw new InvalidDataException("The source image is larger than 4096 × 4096.");
        int frameCount = image.FrameDimensionsList.Contains(FrameDimension.Time.Guid)
            ? image.GetFrameCount(FrameDimension.Time)
            : 1;
        if (frameCount == 1)
            return new([Render(image, background, 0)]);

        byte[] delays = image.PropertyIdList.Contains(0x5100)
            ? image.GetPropertyItem(0x5100)?.Value ?? []
            : [];
        var frames = new List<BootLogoFrame>();
        int remaining = BootLogoDocument.MaxDurationMs;
        int limit = Math.Min(frameCount, BootLogoDocument.MaxFrames);
        for (int i = 0; i < limit && remaining >= BootLogoDocument.MinFrameDelayMs; i++)
        {
            uint ticks = delays.Length >= (i + 1) * 4
                ? BinaryPrimitives.ReadUInt32LittleEndian(delays.AsSpan(i * 4))
                : 10;
            int delay = (int)Math.Clamp(ticks * 10L, BootLogoDocument.MinFrameDelayMs, remaining);
            image.SelectActiveFrame(FrameDimension.Time, i);
            frames.Add(Render(image, background, (ushort)delay));
            remaining -= delay;
        }
        if (frames.Count == 1)
            frames[0] = frames[0] with { DelayMs = 0 };
        return new(frames);
    }

    static BootLogoFrame Render(Image image, Color background, ushort delay)
    {
        using var bitmap = new Bitmap(BootLogoDocument.Width, BootLogoDocument.Height);
        var fit = Math.Min((double)bitmap.Width / image.Width, (double)bitmap.Height / image.Height);
        int width = Math.Max(1, (int)Math.Round(image.Width * fit));
        int height = Math.Max(1, (int)Math.Round(image.Height * fit));
        using (var canvas = Graphics.FromImage(bitmap))
        {
            canvas.Clear(background);
            canvas.InterpolationMode = InterpolationMode.HighQualityBicubic;
            canvas.PixelOffsetMode = PixelOffsetMode.HighQuality;
            canvas.DrawImage(image, new Rectangle((bitmap.Width - width) / 2, (bitmap.Height - height) / 2, width, height),
                0, 0, image.Width, image.Height, GraphicsUnit.Pixel);
        }
        var pixels = new ushort[BootLogoDocument.PixelCount];
        for (int y = 0; y < bitmap.Height; y++)
            for (int x = 0; x < bitmap.Width; x++)
            {
                var c = bitmap.GetPixel(x, y);
                pixels[y * bitmap.Width + x] = ThemeDocument.Rgb565(c.R, c.G, c.B);
            }
        return new(delay, pixels);
    }

    public static Bitmap Preview(BootLogoFrame frame)
    {
        var preview = new Bitmap(BootLogoDocument.Width, BootLogoDocument.Height);
        for (int y = 0; y < preview.Height; y++)
            for (int x = 0; x < preview.Width; x++)
                preview.SetPixel(x, y, ThemeRasterizer.Color565(frame.Pixels[y * preview.Width + x]));
        return preview;
    }
}
