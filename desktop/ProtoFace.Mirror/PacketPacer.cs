using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Threading;
using Microsoft.Win32.SafeHandles;

namespace ProtoFace.Mirror;
// Per-handle high-resolution waits, without changing the system timer resolution.
// Invoked only by the background sender; never blocks the WPF thread.
internal sealed class PacketPacer : IDisposable
{
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern SafeWaitHandle CreateWaitableTimerExW(IntPtr attributes, string? name, uint flags, uint access);
    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool SetWaitableTimer(SafeWaitHandle timer, ref long due, int period, IntPtr callback, IntPtr argument, bool resume);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint WaitForSingleObject(SafeWaitHandle handle, uint timeout);
    private readonly SafeWaitHandle timer;
    public PacketPacer()
    {
        timer = CreateWaitableTimerExW(IntPtr.Zero, null, 2, 0x1f0003);
        if (timer.IsInvalid) { timer.Dispose(); timer = CreateWaitableTimerExW(IntPtr.Zero, null, 0, 0x1f0003); }
        if (timer.IsInvalid) throw new Win32Exception(Marshal.GetLastWin32Error());
    }
    public void Wait(CancellationToken token)
    {
        token.ThrowIfCancellationRequested();
        long due = -10000; // Relative 1 ms, in 100 ns units.
        if (!SetWaitableTimer(timer, ref due, 0, IntPtr.Zero, IntPtr.Zero, false)) throw new Win32Exception(Marshal.GetLastWin32Error());
        if (WaitForSingleObject(timer, 1000) != 0) throw new Win32Exception("Časování UDP přenosu selhalo.");
        token.ThrowIfCancellationRequested();
    }
    public void Dispose() => timer.Dispose();
}
