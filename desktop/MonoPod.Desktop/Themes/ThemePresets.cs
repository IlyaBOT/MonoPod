using MonoPod.Core;

namespace MonoPod.Desktop.Themes;

public static class ThemePresets
{
    sealed record Preset(string Name, string Logo, ushort[]? Palette = null);

    static readonly Preset[] Items =
    [
        new("Light Color", "light-color", [0xf7de, 0x1885, 0x4930, 0x7bae, 0xffff, 0x4930, 0xffff, 0x6118, 0x1885, 0x31e8, 0x6118, 0x6b90]),
        new("Light Gray", "light-gray", [0xef7d, 0x18c3, 0x52aa, 0x7bef, 0xffff, 0x4208, 0xffff, 0x2945, 0x18c3, 0x2945, 0x52aa, 0x7bef]),
        new("Light Mono", "light-mono", [0xffff, 0, 0, 0, 0xffff, 0, 0xffff, 0, 0, 0, 0, 0]),
        new("Dark Color", "dark-color", [0x0843, 0xf71f, 0x5812, 0xad55, 0xffff, 0xe4bf, 0xffff, 0xf28f, 0xf71f, 0x7fee, 0xf3f3, 0x9c79]),
        new("Dark Gray", "dark-gray", [0x1082, 0xef7d, 0x4208, 0x9cd3, 0xffff, 0xbdf7, 0xffff, 0xef7d, 0xef7d, 0xef7d, 0xbdf7, 0x9cd3]),
        new("Dark Mono", "dark-mono", [0, 0xffff, 0xffff, 0xffff, 0, 0xffff, 0, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff]),
        new("iPod Classic", "light-mono", [0xce59, 0x2104, 0x2945, 0x8c71, 0xce59, 0x2104, 0xce59, 0x2104, 0x2104, 0x2104, 0x2104, 0x2104]),
        new("iPod Classic Dark", "dark-mono")
    ];

    public static string[] Names => Items.Select(item => item.Name).ToArray();

    static Stream Resource(string name) =>
        typeof(ThemePresets).Assembly.GetManifestResourceStream("MonoPod.Presets." + name)
        ?? throw new InvalidOperationException("Missing standard theme resource: " + name);

    public static bool IsValid(int index) => index >= 0 && index < Items.Length;

    public static ThemeDocument LoadDocument(int index)
    {
        var preset = Items[index];
        using var theme = Resource(preset.Palette == null ? "classic-dark.mpt" : "factory-font.mpt");
        using var bytes = new MemoryStream();
        theme.CopyTo(bytes);
        var doc = ThemeDocument.Decode(bytes.ToArray());
        if (preset.Palette != null)
            doc.Colors = (ushort[])preset.Palette.Clone();
        return doc;
    }

    public static BootLogoDocument LoadLogo(int index)
    {
        using var source = Resource(Items[index].Logo + ".png");
        using var image = new Bitmap(source);
        return BootLogoRasterizer.Import(image, image.GetPixel(0, 0));
    }
}
