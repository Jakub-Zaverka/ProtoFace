using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;

namespace ProtoFace.Mirror;
internal sealed record WindowTarget(IntPtr Handle, uint ProcessId, string Title, string ProcessName)
{
    public string DisplayName => $"{ProcessName} · {Title}";
}
internal static class WindowTargets
{
    private delegate bool EnumCallback(IntPtr window, IntPtr context);
    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumCallback callback, IntPtr context);
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr window);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr window);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowTextW(IntPtr window, StringBuilder text, int length);
    [DllImport("user32.dll")] private static extern int GetWindowTextLengthW(IntPtr window);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("dwmapi.dll")] private static extern int DwmGetWindowAttribute(IntPtr window, uint attribute, out int value, uint size);
    public static bool Matches(WindowTarget target)
    {
        return IsWindow(target.Handle) && GetWindowThreadProcessId(target.Handle, out uint pid) != 0 && pid == target.ProcessId;
    }
    public static IReadOnlyList<WindowTarget> List()
    {
        var result = new List<WindowTarget>();
        EnumWindows((window, _) =>
        {
            if (!IsWindowVisible(window) || GetWindowTextLengthW(window) == 0) return true;
            GetWindowThreadProcessId(window, out uint pid);
            if (pid == 0 || pid == Environment.ProcessId) return true;
            if (DwmGetWindowAttribute(window, 14, out int cloaked, 4) == 0 && cloaked != 0) return true;
            var title = new StringBuilder(GetWindowTextLengthW(window) + 1);
            GetWindowTextW(window, title, title.Capacity);
            if (string.IsNullOrWhiteSpace(title.ToString())) return true;
            string processName = $"PID {pid}";
            try { using var process = Process.GetProcessById((int)pid); processName = process.ProcessName; }
            catch (Exception e) when (e is ArgumentException or InvalidOperationException or System.ComponentModel.Win32Exception) { }
            result.Add(new(window, pid, title.ToString(), processName));
            return true;
        }, IntPtr.Zero);
        return result.OrderBy(w => w.ProcessName, StringComparer.CurrentCultureIgnoreCase).ThenBy(w => w.Title, StringComparer.CurrentCultureIgnoreCase).ToArray();
    }
}
