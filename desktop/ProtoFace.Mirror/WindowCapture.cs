using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using Vortice.Direct3D;
using Vortice.Direct3D11;
using Vortice.DXGI;
using Windows.Graphics;
using Windows.Graphics.Capture;
using Windows.Graphics.DirectX;
using Windows.Graphics.DirectX.Direct3D11;
using WinRT;

namespace ProtoFace.Mirror;
internal sealed record CapturedImage(byte[] Pixels, int Width, int Height);

// Created on the WPF thread; free-threaded frame pool and D3D readback are
// consumed by one background capture call at a time. No screen-region fallback.
internal sealed class WindowCapture : IDisposable
{
    private readonly WindowTarget target;
    private readonly GraphicsCaptureItem item;
    private readonly ID3D11Device device;
    private readonly ID3D11DeviceContext context;
    private readonly IDirect3DDevice winrtDevice;
    private readonly Direct3D11CaptureFramePool pool;
    private readonly GraphicsCaptureSession session;
    private ID3D11Texture2D? staging;
    private SizeInt32 size;
    private CapturedImage? lastFrame;
    private int closed;

    public WindowCapture(WindowTarget target)
    {
        if (!GraphicsCaptureSession.IsSupported()) throw new IOException("Windows Graphics Capture není na tomto počítači podporováno.");
        Validate(target);
        this.target = target;
        item = CreateItem(target.Handle);
        ID3D11Device? createdDevice = null; ID3D11DeviceContext? createdContext = null;
        IDirect3DDevice? createdWinrtDevice = null; Direct3D11CaptureFramePool? createdPool = null; GraphicsCaptureSession? createdSession = null;
        try
        {
            createdDevice = D3D11.D3D11CreateDevice(DriverType.Hardware, DeviceCreationFlags.BgraSupport, FeatureLevel.Level_11_1, FeatureLevel.Level_11_0);
            createdContext = createdDevice.ImmediateContext;
            device = createdDevice ?? throw new IOException("Nelze vytvořit grafické zařízení pro snímání okna.");
            context = createdContext ?? throw new IOException("Nelze vytvořit grafický kontext pro snímání okna.");
            using (var multithread = context.QueryInterface<ID3D11Multithread>()) multithread.SetMultithreadProtected(true);
            using var dxgi = device.QueryInterface<IDXGIDevice>();
            Marshal.ThrowExceptionForHR(CreateDirect3D11DeviceFromDXGIDevice(dxgi.NativePointer, out IntPtr pointer));
            try { createdWinrtDevice = MarshalInterface<IDirect3DDevice>.FromAbi(pointer); }
            finally { Marshal.Release(pointer); }
            winrtDevice = createdWinrtDevice;
            size = item.Size;
            createdPool = Direct3D11CaptureFramePool.CreateFreeThreaded(winrtDevice, DirectXPixelFormat.B8G8R8A8UIntNormalized, 2, size);
            pool = createdPool; createdSession = pool.CreateCaptureSession(item); session = createdSession;
            session.IsCursorCaptureEnabled = false;
            item.Closed += ItemClosed;
            session.StartCapture();
        }
        catch
        {
            item.Closed -= ItemClosed;
            createdSession?.Dispose(); createdPool?.Dispose(); createdWinrtDevice?.Dispose(); createdContext?.Dispose(); createdDevice?.Dispose();
            throw;
        }
    }
    private void ItemClosed(GraphicsCaptureItem sender, object args) => Interlocked.Exchange(ref closed, 1);
    private static void Validate(WindowTarget target)
    {
        if (!WindowTargets.Matches(target)) throw new IOException("Vybrané okno bylo zavřeno. Obnovte seznam a vyberte okno znovu.");
        if (WindowTargets.IsIconic(target.Handle)) throw new IOException("Vybrané okno je minimalizované. Obnovte jej a spusťte přenos znovu.");
    }
    public CapturedImage Capture(CancellationToken token)
    {
        var wait = Stopwatch.StartNew();
        while (true)
        {
            token.ThrowIfCancellationRequested();
            if (Volatile.Read(ref closed) != 0) throw new IOException("Sdílené okno bylo zavřeno.");
            Validate(target);
            bool recreate = false;
            using (var frame = pool.TryGetNextFrame())
            {
                if (frame is not null)
                {
                    SizeInt32 contentSize = frame.ContentSize;
                    if (contentSize.Width <= 0 || contentSize.Height <= 0) throw new IOException("Okno nemá dostupný obraz. Obnovte jej a spusťte přenos znovu.");
                    if (contentSize.Width != size.Width || contentSize.Height != size.Height)
                    {
                        size = contentSize; recreate = true; lastFrame = null;
                    }
                    else
                    {
                        var access = frame.Surface.As<IDirect3DDxgiInterfaceAccess>();
                        Guid textureId = typeof(ID3D11Texture2D).GUID;
                        Marshal.ThrowExceptionForHR(access.GetInterface(ref textureId, out IntPtr pointer));
                        using var texture = new ID3D11Texture2D(pointer);
                        var sourceDescription = texture.Description;
                        int width = Math.Min(size.Width, checked((int)sourceDescription.Width));
                        int height = Math.Min(size.Height, checked((int)sourceDescription.Height));
                        if (width <= 0 || height <= 0) throw new IOException("Windows poskytl prázdnou texturu okna.");
                        if (staging is not null && (staging.Description.Width != sourceDescription.Width || staging.Description.Height != sourceDescription.Height))
                        { staging.Dispose(); staging = null; }
                        if (staging is null)
                        {
                            var description = sourceDescription;
                            description.Usage = ResourceUsage.Staging; description.BindFlags = BindFlags.None;
                            description.CPUAccessFlags = CpuAccessFlags.Read; description.MiscFlags = ResourceOptionFlags.None;
                            staging = device.CreateTexture2D(description);
                        }
                        context.CopyResource(staging, texture);
                        var mapped = context.Map(staging, 0, MapMode.Read, Vortice.Direct3D11.MapFlags.None);
                        try
                        {
                            int rowBytes = checked(width * 4);
                            if (mapped.DataPointer == IntPtr.Zero || mapped.RowPitch < rowBytes)
                                throw new IOException($"Neplatná textura snímání: {width} × {height}, stride {mapped.RowPitch}.");
                            var pixels = new byte[checked(rowBytes * height)];
                            for (int row = 0; row < height; row++)
                                Marshal.Copy(IntPtr.Add(mapped.DataPointer, checked(row * (int)mapped.RowPitch)), pixels, row * rowBytes, rowBytes);
                            lastFrame = new(pixels, width, height);
                        }
                        finally { context.Unmap(staging, 0); }
                    }
                }
            }
            if (recreate)
            {
                staging?.Dispose(); staging = null;
                pool.Recreate(winrtDevice, DirectXPixelFormat.B8G8R8A8UIntNormalized, 2, size);
            }
            if (lastFrame is not null) return lastFrame;
            if (wait.Elapsed > TimeSpan.FromSeconds(2)) throw new IOException("Windows neposkytl obraz vybraného okna. Zkontrolujte, že okno není minimalizované nebo chráněné proti snímání.");
            if (token.WaitHandle.WaitOne(10)) token.ThrowIfCancellationRequested();
        }
    }
    public void Dispose()
    {
        item.Closed -= ItemClosed;
        session.Dispose(); pool.Dispose(); staging?.Dispose(); winrtDevice.Dispose(); context.Dispose(); device.Dispose();
    }

    [ComImport, Guid("3628e81b-3cac-4c60-b7f4-23ce0e0c3356"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IGraphicsCaptureItemInterop
    {
        [PreserveSig] int CreateForWindow(IntPtr window, ref Guid iid, out IntPtr item);
        [PreserveSig] int CreateForMonitor(IntPtr monitor, ref Guid iid, out IntPtr item);
    }
    [ComImport, Guid("a9b3d012-3df2-4ee3-b8d1-8695f457d3c1"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IDirect3DDxgiInterfaceAccess
    {
        [PreserveSig] int GetInterface(ref Guid iid, out IntPtr result);
    }
    [DllImport("d3d11.dll", ExactSpelling = true)]
    private static extern int CreateDirect3D11DeviceFromDXGIDevice(IntPtr device, out IntPtr result);
    [DllImport("combase.dll", ExactSpelling = true, CharSet = CharSet.Unicode)]
    private static extern int WindowsCreateString(string text, int length, out IntPtr value);
    [DllImport("combase.dll", ExactSpelling = true)] private static extern int WindowsDeleteString(IntPtr value);
    [DllImport("combase.dll", ExactSpelling = true)] private static extern int RoGetActivationFactory(IntPtr name, ref Guid iid, out IntPtr factory);
    private static GraphicsCaptureItem CreateItem(IntPtr window)
    {
        const string name = "Windows.Graphics.Capture.GraphicsCaptureItem";
        Marshal.ThrowExceptionForHR(WindowsCreateString(name, name.Length, out IntPtr text));
        try
        {
            Guid interopId = typeof(IGraphicsCaptureItemInterop).GUID;
            Marshal.ThrowExceptionForHR(RoGetActivationFactory(text, ref interopId, out IntPtr pointer));
            object factory = Marshal.GetObjectForIUnknown(pointer); Marshal.Release(pointer);
            try
            {
                Guid itemId = new("79c3f95b-31f7-4ec2-a464-632ef5d30760");
                Marshal.ThrowExceptionForHR(((IGraphicsCaptureItemInterop)factory).CreateForWindow(window, ref itemId, out IntPtr itemPointer));
                try { return MarshalInterface<GraphicsCaptureItem>.FromAbi(itemPointer); }
                finally { Marshal.Release(itemPointer); }
            }
            finally { Marshal.ReleaseComObject(factory); }
        }
        finally { WindowsDeleteString(text); }
    }
}
