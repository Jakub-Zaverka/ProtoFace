using System;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using ProtoFace.Mirror.Core;
using Rectangle = System.Drawing.Rectangle;
using Screen = System.Windows.Forms.Screen;

namespace ProtoFace.Mirror;
public partial class MainWindow : Window
{
    private readonly LocalSettings settings = LocalSettings.Load();
    private readonly Screen[] screens = Screen.AllScreens;
    private Rectangle? crop;
    private MirrorClient? client;
    private CancellationTokenSource? cancellation;
    private Task? running;
    private bool closing, allowClose, busy;
    public MainWindow()
    {
        InitializeComponent(); Address.Text = settings.Address;
        foreach (var screen in screens) Monitors.Items.Add($"{screen.DeviceName} · {screen.Bounds.Width} × {screen.Bounds.Height}{(screen.Primary ? " · hlavní" : "")}");
        Monitors.SelectedIndex = Math.Max(0, Array.FindIndex(screens, s => s.DeviceName == settings.Monitor));
        Layout.SelectedIndex = Math.Clamp(settings.Layout, 0, 1); Fit.SelectedIndex = Math.Clamp(settings.Fit, 0, 1); Fps.SelectedIndex = Math.Clamp(settings.Fps, 0, 2);
        Swap.IsChecked = settings.Swap; LeftX.IsChecked = settings.LeftX; LeftY.IsChecked = settings.LeftY; RightX.IsChecked = settings.RightX; RightY.IsChecked = settings.RightY;
        if (settings.Monitor == SelectedScreen.DeviceName && settings.Width > 0 && settings.Height > 0)
        {
            var candidate = Rectangle.Intersect(new Rectangle(settings.X, settings.Y, settings.Width, settings.Height), new Rectangle(0, 0, SelectedScreen.Bounds.Width, SelectedScreen.Bounds.Height));
            if (candidate.Width > 0 && candidate.Height > 0) crop = candidate;
        }
        UpdateCrop(); ShowPreview(FrameProcessor.TestPattern());
        RefreshWindows(); SourceKind.SelectedIndex = settings.SourceKind == "window" ? 1 : 0;
        UpdateSourceControls();
        Address.TextChanged += (_, _) => { if (!busy && cancellation is null) { client?.Dispose(); client = null; StartButton.IsEnabled = false; StatusText.Text = "Adresa změněna. Připojte se znovu."; } };
    }
    private Screen SelectedScreen => screens[Math.Clamp(Monitors.SelectedIndex, 0, screens.Length - 1)];
    private void SourceChanged(object sender, SelectionChangedEventArgs e) => UpdateSourceControls();
    private void UpdateSourceControls()
    {
        if (MonitorControls is null || WindowControls is null) return;
        MonitorControls.Visibility = SourceKind.SelectedIndex == 1 ? Visibility.Collapsed : Visibility.Visible;
        WindowControls.Visibility = SourceKind.SelectedIndex == 1 ? Visibility.Visible : Visibility.Collapsed;
    }
    private void RefreshWindows_Click(object sender, RoutedEventArgs e) => RefreshWindows();
    private void RefreshWindows()
    {
        var selected = WindowsList.SelectedItem as WindowTarget;
        var windows = WindowTargets.List(); WindowsList.ItemsSource = windows;
        WindowsList.SelectedItem = selected is null ? null : windows.FirstOrDefault(w => w.Handle == selected.Handle && w.ProcessId == selected.ProcessId);
    }
    private void MonitorChanged(object sender, SelectionChangedEventArgs e) { crop = null; if (CropText is not null) UpdateCrop(); }
    private void UpdateCrop() => CropText.Text = crop is Rectangle r ? $"{r.Width} × {r.Height} na [{r.X}, {r.Y}]" : "Celý monitor";
    private void Crop_Click(object sender, RoutedEventArgs e)
    {
        var picker = new CropWindow(SelectedScreen.Bounds);
        if (picker.ShowDialog() == true) { crop = picker.Selection; UpdateCrop(); }
    }
    private void ClearCrop_Click(object sender, RoutedEventArgs e) { crop = null; UpdateCrop(); }
    private void SaveSettings()
    {
        settings.Address = Address.Text.Trim(); settings.Monitor = SelectedScreen.DeviceName;
        settings.SourceKind = SourceKind.SelectedIndex == 1 ? "window" : "monitor";
        settings.X = crop?.X ?? 0; settings.Y = crop?.Y ?? 0; settings.Width = crop?.Width ?? 0; settings.Height = crop?.Height ?? 0;
        settings.Layout = Layout.SelectedIndex; settings.Fit = Fit.SelectedIndex; settings.Fps = Fps.SelectedIndex;
        settings.Swap = Swap.IsChecked == true; settings.LeftX = LeftX.IsChecked == true; settings.LeftY = LeftY.IsChecked == true; settings.RightX = RightX.IsChecked == true; settings.RightY = RightY.IsChecked == true;
        settings.Save();
    }
    private async void Connect_Click(object sender, RoutedEventArgs e)
    {
        busy = true; ConnectButton.IsEnabled = Address.IsEnabled = false; StartButton.IsEnabled = false;
        try
        {
            client?.Dispose(); client = new MirrorClient(Address.Text);
            var status = await client.StatusAsync();
            if (!status.Available) throw new IOException("Přijímač obrazu není připraven. Zkuste připojení znovu.");
            StatusText.Text = status.Active ? "Zařízení je připojené, ale má aktivní relaci. Zastavte předchozí přenos." : $"MatrixPortal připojen · {(status.Rgb888 ? "RGB888 / 24 bitů" : "RGB565")} · {status.PanelBits} bitů na kanál · 128 × 32.";
            StartButton.IsEnabled = !status.Active; SaveSettings();
        }
        catch (Exception ex) { client?.Dispose(); client = null; StatusText.Text = "Připojení selhalo: " + ex.Message; }
        finally { busy = false; ConnectButton.IsEnabled = Address.IsEnabled = true; }
    }
    private async void Start_Click(object sender, RoutedEventArgs e)
    {
        if (client is null || cancellation is not null) return;
        WindowTarget? window = SourceKind.SelectedIndex == 1 ? WindowsList.SelectedItem as WindowTarget : null;
        if (SourceKind.SelectedIndex == 1 && window is null && TestImage.IsChecked != true)
        { StatusText.Text = "Vyberte konkrétní okno aplikace. Případně obnovte seznam oken."; return; }
        try { SaveSettings(); } catch (Exception ex) { StatusText.Text = "Nelze uložit nastavení: " + ex.Message; return; }
        var options = new MirrorOptions(Layout.SelectedIndex == 1, Fit.SelectedIndex == 1, Swap.IsChecked == true, LeftX.IsChecked == true, LeftY.IsChecked == true, RightX.IsChecked == true, RightY.IsChecked == true);
        var bounds = SelectedScreen.Bounds; var region = crop ?? new Rectangle(0, 0, bounds.Width, bounds.Height);
        region.Offset(bounds.Location); bool test = TestImage.IsChecked == true; int fps = new[] { 10, 20, 30 }[Fps.SelectedIndex];
        cancellation = new CancellationTokenSource(); SetRunning(true);
        running = StreamAsync(client, region, window, options, fps, test, cancellation.Token);
        await running;
    }
    private void SetRunning(bool value)
    {
        Configuration.IsEnabled = Address.IsEnabled = ConnectButton.IsEnabled = !value;
        StartButton.IsEnabled = !value && client is not null; StopButton.IsEnabled = value;
    }
    private async Task StreamAsync(MirrorClient connection, Rectangle region, WindowTarget? window, MirrorOptions options, int fps, bool test, CancellationToken token)
    {
        string outcome = "Přenos zastaven.";
        try
        {
            StatusText.Text = "Připravuji obraz a zahajuji přenos…";
            using var windowCapture = window is null || test ? null : new WindowCapture(window);
            // Capture before reserving the one-second startup lease.
            byte[] frame = await Task.Run(() => CaptureFrame(region, windowCapture, options, test, connection.Rgb888, token), token);
            using var pacer = new PacketPacer();
            await connection.StartAsync(token);
            await using var statusPoller = new MirrorStatusPoller(connection.StatusAsync, token);
            var clock = Stopwatch.StartNew(); long frames = 0;
            while (true)
            {
                token.ThrowIfCancellationRequested(); double start = clock.Elapsed.TotalMilliseconds;
                await connection.SendAsync(frame, token, pacer.Wait); frames++; ShowPreview(frame);
                StatusText.Text = test ? "Přenáším testovací obraz L/R." : window is null ? "Zrcadlení monitoru běží." : $"Sdílím okno: {window.Title}";
                if (statusPoller.Poll() is { } state)
                {
                    if (!state.Active || state.Session != connection.Session) throw new IOException("Relace skončila. Připojte zařízení a spusťte přenos znovu.");
                    Metrics.Text = $"Odesláno: {frames} · průměr: {frames / Math.Max(.001, clock.Elapsed.TotalSeconds):F1} FPS\nZařízení: {state.Received} kompletních · odmítnuté pakety: {state.Rejected} · stáří: {state.AgeMs} ms";
                }
                if (statusPoller.Error is { } statusError)
                    Metrics.Text = "Kontrola stavu dočasně nedostupná; obraz se odesílá dál. " + statusError;
                // One frame in flight, no backlog/catch-up after a slow capture or network call.
                frame = await Task.Run(() => CaptureFrame(region, windowCapture, options, test, connection.Rgb888, token), token);
                double remaining = 1000.0 / fps - (clock.Elapsed.TotalMilliseconds - start);
                if (remaining > 0) await Task.Delay(TimeSpan.FromMilliseconds(remaining), token);
            }
        }
        catch (OperationCanceledException) when (token.IsCancellationRequested) { }
        catch (Exception ex) { outcome = "Přenos selhal: " + ex.Message; }
        finally
        {
            try { await connection.StopAsync(); }
            catch (Exception ex) { outcome += " Ukončení nepotvrzeno; zařízení použije timeout. " + ex.Message; }
            cancellation?.Dispose(); cancellation = null; SetRunning(false); StatusText.Text = outcome;
        }
    }
    private static byte[] CaptureFrame(Rectangle region, WindowCapture? window, MirrorOptions options, bool test, bool rgb888, CancellationToken token)
    {
        if (test) return FrameProcessor.TestPattern(options, rgb888);
        if (window is not null)
        {
            var captured = window.Capture(token);
            return FrameProcessor.Process(captured.Pixels, captured.Width, captured.Height, captured.Width * 4, options, rgb888);
        }
        byte[] image = ScreenCapture.Capture(region);
        return FrameProcessor.Process(image, region.Width, region.Height, region.Width * 4, options, rgb888);
    }
    private void Stop_Click(object sender, RoutedEventArgs e) { cancellation?.Cancel(); StopButton.IsEnabled = false; }
    private void ShowPreview(byte[] frame)
    {
        ImageSource Panel(int offset)
        {
            var pixels = new byte[64 * 32 * 3];
            for (int y = 0; y < 32; y++) for (int x = 0; x < 64; x++)
            {
                int dest = (y * 64 + x) * 3;
                if (frame.Length == MirrorProtocol.Rgb888Bytes)
                {
                    int source = (y * 128 + offset + x) * 3;
                    pixels[dest] = frame[source + 2]; pixels[dest + 1] = frame[source + 1]; pixels[dest + 2] = frame[source]; continue;
                }
                int i = (y * 128 + offset + x) * 2;
                int color = frame[i] | frame[i + 1] << 8;
                pixels[dest] = (byte)((color & 31) * 255 / 31); pixels[dest + 1] = (byte)(((color >> 5) & 63) * 255 / 63); pixels[dest + 2] = (byte)((color >> 11) * 255 / 31);
            }
            var result = BitmapSource.Create(64, 32, 96, 96, PixelFormats.Bgr24, null, pixels, 64 * 3); result.Freeze(); return result;
        }
        LeftPreview.Source = Panel(64); RightPreview.Source = Panel(0);
    }
    private async void OnClosing(object? sender, CancelEventArgs e)
    {
        if (allowClose) return;
        e.Cancel = true; if (closing) return; closing = true;
        cancellation?.Cancel(); if (running is not null) await running;
        // A pending connect only changes local state; wait for its bounded HTTP timeout.
        while (busy) await Task.Delay(50);
        try { SaveSettings(); } catch (Exception) { /* Closing must remain possible if settings are read-only. */ }
        client?.Dispose(); allowClose = true; Close();
    }
}
