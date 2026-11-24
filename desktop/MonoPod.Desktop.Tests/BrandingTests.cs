using System.Buffers.Binary;
using System.Drawing;
using System.Net;
using System.Text;
using MonoPod.Core;
using MonoPod.Desktop.Themes;
using Xunit;

namespace MonoPod.Desktop.Tests;

public sealed class BrandingTests
{
    [Fact]
    public void BootLogoIsLittleEndianAndRejectsBadDimensionsAndTiming()
    {
        var first = new ushort[BootLogoDocument.PixelCount];
        var last = new ushort[BootLogoDocument.PixelCount];
        first[0] = 0xf800;
        last[^1] = 0x001f;
        byte[] file = new BootLogoDocument([new(130, first), new(810, last)]).Encode();
        Assert.Equal("MPB1"u8.ToArray(), file[..4]);
        Assert.Equal(130, BinaryPrimitives.ReadUInt16LittleEndian(file.AsSpan(12)));
        Assert.Equal(0xf800, BinaryPrimitives.ReadUInt16LittleEndian(file.AsSpan(14)));
        var read = BootLogoDocument.Decode(file);
        Assert.Equal(0xf800, read.Frames[0].Pixels[0]);
        Assert.Equal(0x001f, read.Frames[1].Pixels[^1]);
        Assert.Throws<InvalidDataException>(() => BootLogoDocument.Decode(file[..^1]));
        BinaryPrimitives.WriteUInt16LittleEndian(file.AsSpan(12), 19);
        Assert.Throws<InvalidDataException>(() => BootLogoDocument.Decode(file));
        BinaryPrimitives.WriteUInt16LittleEndian(file.AsSpan(12), 2000);
        Assert.Throws<InvalidDataException>(() => BootLogoDocument.Decode(file));
        file[4] = 100;
        Assert.Throws<InvalidDataException>(() => BootLogoDocument.Decode(file));
    }

    [Fact]
    public void GifImportUsesOneTimelineAndClipsItToTheBootWindow()
    {
        // Two GIF frames (red 250ms, blue 5000ms) with an infinite repetition extension.
        const string gif = "R0lGODlhAgACAIEAAP8AAAAAAAAAAAAAACH/C05FVFNDQVBFMi4wAwEAAAAh+QQAGQAAACwAAAAAAgACAAAIBgABCAQQEAAh+QQB9AEBACwAAAAAAgACAIEAAP8AAAAAAAAAAAAIBgABCAQQEAA7";
        using var stream = new MemoryStream(Convert.FromBase64String(gif));
        using var image = Image.FromStream(stream);
        var doc = BootLogoRasterizer.Import(image, Color.Black);
        Assert.Equal(new[] { 250, 1600 }, doc.Frames.Select(frame => (int)frame.DelayMs));
        int center = BootLogoDocument.Width * BootLogoDocument.Height / 2 + BootLogoDocument.Width / 2;
        Assert.Equal(0xf800, doc.Frames[0].Pixels[center]);
        Assert.Equal(0x001f, doc.Frames[1].Pixels[center]);
    }

    [Fact]
    public void EveryStandardThemeContainsItsOwnPaletteFontAndBootAsset()
    {
        Assert.Equal(8, ThemePresets.Names.Length);
        Assert.Equal("iPod Classic Dark", ThemePresets.Names[7]);
        for (int i = 0; i < ThemePresets.Names.Length; i++)
        {
            var doc = ThemePresets.LoadDocument(i);
            Assert.Equal(12, doc.Colors.Length);
            Assert.NotEqual(doc.Colors[0], doc.Colors[1]);
            Assert.Contains(doc.Small, glyph => glyph.Codepoint == 'М');
            Assert.Equal(0, Assert.Single(ThemePresets.LoadLogo(i).Frames).DelayMs);
        }
        Assert.Equal(0x8679, ThemePresets.LoadDocument(7).Colors[3]);
    }

    [Fact]
    public async Task UsbDeviceNameUsesUtf8AndEmptyInputRestoresDefault()
    {
        var player = new UsbDevice { SupportsDeviceName = true };
        await using var usb = new UsbMonoPodTransport(() => player);
        Assert.True((await usb.ConnectAsync(default)).Supports("device_name"));
        await usb.StartSyncAsync(default);
        await usb.SetDeviceNameAsync(" Моно 7 ", default);
        Assert.Contains("MPOD1 X NAME " + Convert.ToHexString(Encoding.UTF8.GetBytes("Моно 7")), player.Commands);
        Assert.Equal("Моно 7", (await usb.GetDeviceInfoAsync(default)).DeviceName);
        await usb.SetDeviceNameAsync("", default);
        Assert.Contains("MPOD1 X NAME -", player.Commands);
        Assert.Equal(DeviceName.Default, (await usb.GetDeviceInfoAsync(default)).DeviceName);
        await Assert.ThrowsAsync<ArgumentException>(() => usb.SetDeviceNameAsync("1234567890123", default));
        Assert.Throws<ArgumentException>(() => DeviceName.Normalize("a\nb"));
        Assert.Equal("🎧🎵", DeviceName.Normalize("🎧🎵"));
    }

    [Fact]
    public async Task WiFiDeviceNameEscapesQuerySeparators()
    {
        using var handler = new DeviceNameHandler();
        await using var wifi = new WiFiMonoPodTransport("127.0.0.1", handler);
        await wifi.ConnectAsync(default);
        await wifi.SetDeviceNameAsync("Моно & A+B", default);
        Assert.Equal("/api/name?name=" + Uri.EscapeDataString("Моно & A+B"), handler.LastUpdate);
        await wifi.SetDeviceNameAsync("", default);
        Assert.Equal("/api/name?name=", handler.LastUpdate);
        Assert.Equal("NOT_FOUND", new DeviceException("HTTP 404: NOT_FOUND").Code);
    }

    sealed class DeviceNameHandler : HttpMessageHandler
    {
        public string? LastUpdate { get; private set; }
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken ct)
        {
            if (request.Method == HttpMethod.Get)
                return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK)
                {
                    Content = new StringContent("""{"protocol":4,"sd_ready":true,"sync_mode":"wifi","capabilities":["device_name"]}""")
                });
            LastUpdate = request.RequestUri!.PathAndQuery;
            return Task.FromResult(new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent("""{"ok":true}""") });
        }
    }
}
