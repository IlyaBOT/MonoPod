using System.Globalization;
using System.Text;

namespace MonoPod.Core;

public interface IDeviceNameTransport
{
    Task SetDeviceNameAsync(string name, CancellationToken ct);
}

public static class DeviceName
{
    public const string Default = "MonoPod";
    public const int MaxCharacters = 12;

    public static string Normalize(string name)
    {
        name = name.Trim();
        int count = 0;
        foreach (var rune in name.EnumerateRunes())
        {
            var category = Rune.GetUnicodeCategory(rune);
            if (++count > MaxCharacters || rune == Rune.ReplacementChar ||
                category is UnicodeCategory.Control or UnicodeCategory.Format or UnicodeCategory.LineSeparator or UnicodeCategory.ParagraphSeparator)
                throw new ArgumentException($"Enter up to {MaxCharacters} printable characters for the device name.");
        }
        return name;
    }
}
