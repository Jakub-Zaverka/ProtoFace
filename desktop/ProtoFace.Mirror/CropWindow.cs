using System;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using Rectangle = System.Drawing.Rectangle;

namespace ProtoFace.Mirror;
internal sealed class CropWindow : Window
{
    [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr window, IntPtr after, int x, int y, int width, int height, uint flags);
    private readonly Canvas canvas = new() { Background = new SolidColorBrush(Color.FromArgb(95, 0, 0, 0)) };
    private readonly System.Windows.Shapes.Rectangle outline = new() { Stroke = Brushes.Cyan, StrokeThickness = 2, Fill = new SolidColorBrush(Color.FromArgb(35, 0, 255, 255)) };
    private Point? origin;
    public Rectangle? Selection { get; private set; }
    public CropWindow(Rectangle bounds)
    {
        WindowStyle = WindowStyle.None; ResizeMode = ResizeMode.NoResize; AllowsTransparency = true;
        Background = Brushes.Transparent; Topmost = true; ShowInTaskbar = false; Cursor = Cursors.Cross; Content = canvas;
        canvas.Children.Add(new TextBlock { Text = "Táhnutím vyberte výřez · Esc zruší výběr", Foreground = Brushes.White, Background = Brushes.Black, Padding = new Thickness(12), FontSize = 20 });
        canvas.Children.Add(outline);
        Loaded += (_, _) => SetWindowPos(new WindowInteropHelper(this).Handle, new IntPtr(-1), bounds.X, bounds.Y, bounds.Width, bounds.Height, 0x0040);
        KeyDown += (_, e) => { if (e.Key == Key.Escape) DialogResult = false; };
        MouseLeftButtonDown += (_, e) => { origin = e.GetPosition(canvas); canvas.CaptureMouse(); };
        MouseMove += (_, e) =>
        {
            if (origin is not Point start) return;
            Point end = e.GetPosition(canvas);
            Canvas.SetLeft(outline, Math.Min(start.X, end.X)); Canvas.SetTop(outline, Math.Min(start.Y, end.Y));
            outline.Width = Math.Abs(end.X - start.X); outline.Height = Math.Abs(end.Y - start.Y);
        };
        MouseLeftButtonUp += (_, e) =>
        {
            if (origin is not Point start) return;
            canvas.ReleaseMouseCapture(); Point end = e.GetPosition(canvas);
            int x0 = (int)(Math.Clamp(Math.Min(start.X, end.X), 0, canvas.ActualWidth) * bounds.Width / canvas.ActualWidth);
            int y0 = (int)(Math.Clamp(Math.Min(start.Y, end.Y), 0, canvas.ActualHeight) * bounds.Height / canvas.ActualHeight);
            int x1 = (int)(Math.Clamp(Math.Max(start.X, end.X), 0, canvas.ActualWidth) * bounds.Width / canvas.ActualWidth);
            int y1 = (int)(Math.Clamp(Math.Max(start.Y, end.Y), 0, canvas.ActualHeight) * bounds.Height / canvas.ActualHeight);
            if (x1 > x0 && y1 > y0) { Selection = Rectangle.FromLTRB(x0, y0, x1, y1); DialogResult = true; }
            else origin = null;
        };
    }
}
