using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using System.Windows.Forms;
using ProtoFace.Mirror;

internal static class Program
{
    private static void Check(bool condition, string name) { if (!condition) throw new Exception(name); }
    [STAThread]
    private static void Main()
    {
        // The only captured surface is this test's own synthetic color fixture.
        var ready = new TaskCompletionSource<Form>(TaskCreationOptions.RunContinuationsAsynchronously);
        var ui = new Thread(() =>
        {
            Application.SetHighDpiMode(HighDpiMode.PerMonitorV2);
            using var form = new Form { Text = "ProtoFace capture test fixture", BackColor = Color.FromArgb(210, 35, 90), StartPosition = FormStartPosition.Manual, Location = new Point(40, 40), ClientSize = new Size(320, 240) };
            form.Shown += (_, _) => ready.SetResult(form);
            Application.Run(form);
        });
        ui.SetApartmentState(ApartmentState.STA); ui.Start();
        Form fixture = ready.Task.WaitAsync(TimeSpan.FromSeconds(5)).GetAwaiter().GetResult();
        Form? cover = null;
        void Change(Action action) => fixture.Invoke(action);
        IntPtr handle = (IntPtr)fixture.Invoke(() => fixture.Handle);
        var target = new WindowTarget(handle, (uint)Environment.ProcessId, "Test fixture", "Synthetic");
        try
        {
            Check(WindowTargets.Matches(target), "valid HWND/PID");
            Check(!WindowTargets.Matches(target with { ProcessId = uint.MaxValue }), "mismatched PID is rejected");
            Check(WindowTargets.List().All(w => w.ProcessId != Environment.ProcessId), "source list excludes own windows");
            using var capture = new WindowCapture(target);
            CapturedImage Read(CancellationToken token = default) => Task.Run(() => capture.Capture(token)).GetAwaiter().GetResult();
            CapturedImage image = Read();
            Console.WriteLine($"Initial capture: {image.Width} x {image.Height}");
            static void CheckColor(CapturedImage image)
            {
                int i = ((image.Height / 2) * image.Width + image.Width / 2) * 4;
                Check(Math.Abs(image.Pixels[i] - 90) <= 1 && Math.Abs(image.Pixels[i + 1] - 35) <= 1 && Math.Abs(image.Pixels[i + 2] - 210) <= 1, "captured BGRA colors");
            }
            CheckColor(image);
            int initialWidth = image.Width;
            Change(() =>
            {
                cover = new Form { Text = "ProtoFace occlusion fixture", BackColor = Color.Lime, StartPosition = FormStartPosition.Manual, Bounds = Rectangle.Inflate(fixture.Bounds, 20, 20), TopMost = true };
                cover.Show();
            });
            Thread.Sleep(150); CheckColor(Read());
            Console.WriteLine("Occluded capture passed");
            Change(() => { cover!.Close(); cover.Dispose(); cover = null; fixture.ClientSize = new Size(480, 300); });
            var resize = Stopwatch.StartNew();
            do { image = Read(); if (image.Width != initialWidth) break; Thread.Sleep(20); }
            while (resize.Elapsed < TimeSpan.FromSeconds(3));
            Check(image.Width > initialWidth, "window resizing recreates frame pool"); CheckColor(image);
            Console.WriteLine($"Resized capture: {image.Width} x {image.Height}");
            using var cancellation = new CancellationTokenSource(); cancellation.Cancel(); bool cancelled = false;
            try { Read(cancellation.Token); } catch (OperationCanceledException) { cancelled = true; }
            Check(cancelled, "capture cancellation");
            Change(() => fixture.WindowState = FormWindowState.Minimized);
            bool minimized = false;
            try { Read(); } catch (IOException e) { minimized = e.Message.Contains("minimaliz"); }
            Check(minimized, "minimized window stops capture explicitly");
            Change(() => fixture.Close());
            bool closed = false;
            try { Read(); } catch (IOException) { closed = true; }
            Check(closed, "closed window stops capture");
            Console.WriteLine("Windows capture passed: HWND/PID, source filtering, BGRA colors, occlusion, resize, cancellation, minimize, close.");
        }
        finally
        {
            if (!fixture.IsDisposed) Change(() => { cover?.Close(); cover?.Dispose(); fixture.Close(); });
            Check(ui.Join(TimeSpan.FromSeconds(5)), "fixture cleanup");
        }
    }
}
