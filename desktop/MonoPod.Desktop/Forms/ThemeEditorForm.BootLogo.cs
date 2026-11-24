using System.Diagnostics;
using MonoPod.Core;
using MonoPod.Desktop.Themes;

namespace MonoPod.Desktop.Forms;

public sealed partial class ThemeEditorForm
{
    const int BootScreen = 4;
    readonly Button importBootButton = new() { Text = "Open image or GIF…", AutoSize = true };
    readonly Button uploadBootButton = new() { Text = "Install boot logo", AutoSize = true };
    readonly Button readBootButton = new() { Text = "Read boot logo", AutoSize = true };
    readonly Button restoreBootButton = new() { Text = "Restore built-in logo", AutoSize = true };
    readonly Label bootInfo = new() { AutoSize = true };
    readonly System.Windows.Forms.Timer bootTimer = new() { Interval = 20 };
    readonly Stopwatch bootClock = new();
    BootLogoDocument? bootLogo, activeBoot;
    bool canUseBootLogo;
    int bootFrame;
    string deviceName = DeviceName.Default;

    public void SetDeviceName(string name)
    {
        if (deviceName == name)
            return;
        deviceName = name;
        Queue(false);
    }

    Control BootControls(Func<byte[]?, Task<bool>>? write, Func<Task<(bool Read, byte[]? Data)>>? read)
    {
        var panel = new FlowLayoutPanel { AutoSize = true, MaximumSize = new(465, 0) };
        var replay = new Button { Text = "Preview boot logo", AutoSize = true };
        var export = new Button { Text = "Export MPB…", AutoSize = true };
        panel.Controls.AddRange([importBootButton, replay, export, uploadBootButton, readBootButton, restoreBootButton, bootInfo]);
        canUseBootLogo = false;
        UpdateDeviceButtons();
        bootInfo.Text = "160 × 128 · static image or GIF up to 1.85 seconds";

        importBootButton.Click += async (_, _) => await BootAction(async () =>
        {
            using var dialog = new OpenFileDialog
            {
                Filter = "Boot logo files|*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.mpb|All files|*.*"
            };
            if (dialog.ShowDialog(this) != DialogResult.OK)
                return;
            string path = dialog.FileName;
            var background = ParseColor(colorBoxes[0].Text) ?? Color.Black;
            var logo = await Task.Run(() =>
            {
                var file = new FileInfo(path);
                if (file.Extension.Equals(".mpb", StringComparison.OrdinalIgnoreCase))
                {
                    if (file.Length > BootLogoDocument.MaxFileSize)
                        throw new InvalidDataException("Boot logo exceeds the device file size limit.");
                    return BootLogoDocument.Decode(File.ReadAllBytes(path));
                }
                if (file.Length > 64 * 1024 * 1024)
                    throw new InvalidDataException("Choose an image smaller than 64 MiB.");
                using var image = Image.FromFile(path);
                return BootLogoRasterizer.Import(image, background);
            });
            if (!IsDisposed && !Disposing)
            {
                SetBootLogo(logo);
                if (screen.SelectedIndex != BootScreen)
                    screen.SelectedIndex = BootScreen;
            }
        });
        replay.Click += (_, _) =>
        {
            if (screen.SelectedIndex == BootScreen)
                StartBootPreview();
            else
                screen.SelectedIndex = BootScreen;
        };
        export.Click += async (_, _) => await BootAction(() =>
        {
            using var dialog = new SaveFileDialog { Filter = "MonoPod boot logo|*.mpb", FileName = "bootlogo.mpb" };
            if (dialog.ShowDialog(this) == DialogResult.OK)
                File.WriteAllBytes(dialog.FileName, CurrentBootLogo().Encode());
            return Task.CompletedTask;
        });
        uploadBootButton.Click += async (_, _) => await BootAction(async () =>
        {
            if (write != null)
                await write(CurrentBootLogo().Encode());
        });
        readBootButton.Click += async (_, _) => await BootAction(async () =>
        {
            if (read == null)
                return;
            var result = await read();
            if (!result.Read || IsDisposed || Disposing)
                return;
            SetBootLogo(result.Data == null ? null : BootLogoDocument.Decode(result.Data));
            if (screen.SelectedIndex != BootScreen)
                screen.SelectedIndex = BootScreen;
        });
        restoreBootButton.Click += async (_, _) => await BootAction(async () =>
        {
            if (write != null && MessageBox.Show(this, "Restore the built-in boot logo on the player?", "Boot logo",
                    MessageBoxButtons.OKCancel, MessageBoxIcon.Question) == DialogResult.OK &&
                await write(null) && !IsDisposed && !Disposing)
                SetBootLogo(null);
        });
        bootTimer.Tick += (_, _) =>
        {
            var frames = activeBoot!.Frames;
            int next = 0, elapsed = 0;
            while (next < frames.Count - 1 && bootClock.ElapsedMilliseconds >= elapsed + frames[next].DelayMs)
                elapsed += frames[next++].DelayMs;
            if (next != bootFrame)
            {
                bootFrame = next;
                ShowPreview(BootLogoRasterizer.Preview(frames[bootFrame]));
            }
            if (bootFrame == frames.Count - 1)
                StopBootPreview();
        };
        return panel;
    }

    async Task BootAction(Func<Task> run)
    {
        if (actionBusy)
            return;
        actionBusy = true;
        UpdateDeviceButtons();
        try { await run(); }
        catch (Exception error)
        {
            if (!IsDisposed && !Disposing)
                MessageBox.Show(this, error.Message, "Boot logo", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
        finally
        {
            actionBusy = false;
            if (!IsDisposed && !Disposing)
                UpdateDeviceButtons();
        }
    }

    void SetBootLogo(BootLogoDocument? logo)
    {
        bootLogo = logo;
        if (screen.SelectedIndex == BootScreen)
            StartBootPreview();
    }

    BootLogoDocument CurrentBootLogo() => bootLogo ??
        ThemePresets.LoadLogo(ThemePresets.IsValid(preset.SelectedIndex) ? preset.SelectedIndex : 0);

    void StartBootPreview()
    {
        StopBootPreview();
        activeBoot = CurrentBootLogo();
        bootFrame = 0;
        var frames = activeBoot.Frames;
        bootInfo.Text = frames.Count == 1
            ? "160 × 128 · static"
            : $"160 × 128 · {frames.Count} frames · {frames.Sum(frame => frame.DelayMs) / 1000d:0.##} s";
        ShowPreview(BootLogoRasterizer.Preview(frames[0]));
        if (frames.Count > 1)
        {
            bootClock.Restart();
            bootTimer.Start();
        }
    }

    void StopBootPreview()
    {
        bootTimer.Stop();
        bootClock.Stop();
        activeBoot = null;
    }

    void ShowPreview(Bitmap image)
    {
        var old = preview.Image;
        preview.Image = image;
        old?.Dispose();
    }
}
