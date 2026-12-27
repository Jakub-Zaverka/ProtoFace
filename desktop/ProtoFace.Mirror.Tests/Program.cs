using System.Buffers.Binary;
using System.Globalization;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json;
using ProtoFace.Mirror.Core;

static void Check(bool condition, string name) { if (!condition) throw new Exception(name); }
static ushort Pixel(byte[] image, int physicalPanel, int x, int y) => BinaryPrimitives.ReadUInt16LittleEndian(image.AsSpan((y * 128 + (physicalPanel == 0 ? 64 : 0) + x) * 2));
byte[] fixtureFrame = Enumerable.Range(0, 8192).Select(i => (byte)(i * 37 + 11)).ToArray();
string[] fixture = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "mirror-v1-vector.txt")).Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
Check(MirrorProtocol.Crc32("123456789"u8) == 0xcbf43926u, "standard CRC");
Check(MirrorProtocol.Crc32(fixtureFrame) == uint.Parse(fixture[0], NumberStyles.HexNumber), "shared CRC");
var packets = MirrorProtocol.Packetize(fixtureFrame, 0x12345678, 0x10203040);
Check(Convert.ToHexString(packets[0]).Equals(fixture[1], StringComparison.OrdinalIgnoreCase), "shared packet bytes");
Check(packets.Length == 8 && packets.All(p => p.Length == 1048), "packet boundaries");
Check(packets.SelectMany(p => p.Skip(24)).SequenceEqual(fixtureFrame), "all payload bytes");
var bgra = new byte[128 * 64 * 4];
for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) { int i = (y * 128 + x) * 4; bgra[i + (x % 2 == 0 ? 2 : 0)] = 255; }
var averaged = FrameProcessor.Process(bgra, 128, 64, 512, new());
Check(Pixel(averaged, 0, 12, 12) == 0x8010 && Pixel(averaged, 1, 12, 12) == 0x8010, "area averaging / duplicate");
var square = new byte[64 * 64 * 4]; for (int i = 2; i < square.Length; i += 4) square[i] = 255;
var fit = FrameProcessor.Process(square, 64, 64, 256, new());
Check(Pixel(fit, 0, 0, 16) == 0 && Pixel(fit, 0, 16, 16) == 0xf800, "letterbox");
Check(Pixel(FrameProcessor.Process(square, 64, 64, 256, new(Fill: true)), 0, 0, 16) == 0xf800, "fill crop");
var landscape = new byte[128 * 32 * 4];
for (int y = 0; y < 32; y++) for (int x = 0; x < 128; x++) { int i = (y * 128 + x) * 4; landscape[i + (x < 64 ? 2 : 1)] = 255; }
landscape[0] = 255; // unique magenta corner on left
var panorama = FrameProcessor.Process(landscape, 128, 32, 512, new(Panorama: true));
Check(Pixel(panorama, 0, 0, 0) == 0xf81f && Pixel(panorama, 1, 0, 0) == 0x07e0, "physical mapping");
var flipped = FrameProcessor.Process(landscape, 128, 32, 512, new(Panorama: true, LeftFlipX: true, LeftFlipY: true));
Check(Pixel(flipped, 0, 63, 31) == 0xf81f && Pixel(flipped, 1, 0, 0) == 0x07e0, "independent axes");
var swapped = FrameProcessor.Process(landscape, 128, 32, 512, new(Panorama: true, Swap: true));
Check(Pixel(swapped, 1, 0, 0) == 0xf81f && Pixel(swapped, 0, 0, 0) == 0x07e0, "swap panels");
Check(FrameProcessor.TestPattern().Length == 8192, "diagnostic pattern");
byte[] fixture888 = Enumerable.Range(0, MirrorProtocol.Rgb888Bytes).Select(i => (byte)(i * 37 + 11)).ToArray();
string[] fixture2 = File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "mirror-v2-vector.txt")).Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
var packets888 = MirrorProtocol.Packetize(fixture888, 0x12345678, 0x10203040);
Check(MirrorProtocol.Crc32(fixture888) == uint.Parse(fixture2[0], NumberStyles.HexNumber), "shared RGB888 CRC");
Check(Convert.ToHexString(packets888[0]).Equals(fixture2[1], StringComparison.OrdinalIgnoreCase), "shared RGB888 packet");
Check(packets888.Length == 12 && packets888.SelectMany(p => p.Skip(24)).SequenceEqual(fixture888), "RGB888 payload");
var fine = new byte[64 * 32 * 4];
for (int i = 0; i < 2048; i++) { fine[i * 4] = (byte)(i + 2); fine[i * 4 + 1] = (byte)(i + 1); fine[i * 4 + 2] = (byte)i; }
var fine888 = FrameProcessor.Process(fine, 64, 32, 256, new(), rgb888: true);
for (int i = 0; i < 2048; i++)
{
    int dest = ((i / 64) * 128 + 64 + i % 64) * 3;
    Check(fine888[dest] == (byte)i && fine888[dest + 1] == (byte)(i + 1) && fine888[dest + 2] == (byte)(i + 2), "all 256 source levels / RGB channel order");
}
Check(FrameProcessor.TestPattern(rgb888: true).Length == 12288, "RGB888 diagnostic pattern");
if (OperatingSystem.IsWindows())
{
    using var pacer = new ProtoFace.Mirror.PacketPacer();
    var watch = System.Diagnostics.Stopwatch.StartNew();
    for (int i = 0; i < 8; i++) pacer.Wait(CancellationToken.None);
    Check(watch.ElapsedMilliseconds < 1000, "native packet timer");
    Console.WriteLine($"Windows packet timer: 8 waits in {watch.Elapsed.TotalMilliseconds:F1} ms");
    using var cancelled = new CancellationTokenSource(); cancelled.Cancel(); bool observed = false;
    try { pacer.Wait(cancelled.Token); } catch (OperationCanceledException) { observed = true; }
    Check(observed, "packet cancellation");
}

// Real HTTP + UDP loopback, without hardware or third-party test packages.
async Task Loopback(bool useRgb888)
{
using var udp = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
var listener = new TcpListener(IPAddress.Loopback, 0); listener.Start();
int port = ((IPEndPoint)listener.LocalEndpoint).Port;
using var deadline = new CancellationTokenSource(TimeSpan.FromSeconds(10));
bool started = false, stopped = false;
Task server = Task.Run(async () =>
{
    for (int request = 0; request < 4; request++)
    {
        using var tcp = await listener.AcceptTcpClientAsync(deadline.Token); using var stream = tcp.GetStream();
        using var reader = new StreamReader(stream, Encoding.ASCII, false, 1024, leaveOpen: true);
        string line = await reader.ReadLineAsync(deadline.Token) ?? ""; int contentLength = 0;
        while (await reader.ReadLineAsync(deadline.Token) is string header && header.Length > 0)
            if (header.StartsWith("Content-Length:", StringComparison.OrdinalIgnoreCase)) contentLength = int.Parse(header[15..], CultureInfo.InvariantCulture);
        var body = new char[contentLength]; int read = 0;
        while (read < body.Length)
        {
            int count = await reader.ReadAsync(body.AsMemory(read), deadline.Token);
            if (count == 0) throw new EndOfStreamException();
            read += count;
        }
        object response;
        if (line.Contains("/start "))
        {
            Check(new string(body) == (useRgb888 ? "version=2" : "version=1"), "format negotiation");
            started = true; response = new { session = 123u, version = useRgb888 ? 2 : 1, port = ((IPEndPoint)udp.Client.LocalEndPoint!).Port };
        }
        else if (line.Contains("/stop ")) { stopped = new string(body) == "session=123"; response = new { ok = true }; }
        else response = new { version = 1, width = 128, height = 32, format = "rgb565le", rgb888 = useRgb888, panel_bits = 8, available = true, active = started, session = started ? 123u : 0u };
        byte[] json = JsonSerializer.SerializeToUtf8Bytes(response);
        byte[] head = Encoding.ASCII.GetBytes($"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: {json.Length}\r\nConnection: close\r\n\r\n");
        await stream.WriteAsync(head, deadline.Token); await stream.WriteAsync(json, deadline.Token);
    }
}, deadline.Token);
try
{
    using var client = new MirrorClient("127.0.0.1", port);
    Check((await client.StatusAsync(deadline.Token)).Available, "HTTP capability negotiation");
    Check(client.Rgb888 == useRgb888, "RGB888 capability detection");
    await client.StartAsync(deadline.Token);
    var receiving = Task.Run(async () => { var result = new List<byte[]>(); for (int i = 0; i < (useRgb888 ? 12 : 8); i++) result.Add((await udp.ReceiveAsync(deadline.Token)).Buffer); return result; });
    var payload = useRgb888 ? fixture888 : fixtureFrame;
    await client.SendAsync(payload, deadline.Token); var actual = await receiving;
    Check(actual.SelectMany(p => p.Skip(24)).SequenceEqual(payload), "UDP live transfer");
    Check(actual.All(p => BinaryPrimitives.ReadUInt32LittleEndian(p.AsSpan(8)) == 123 && BinaryPrimitives.ReadUInt32LittleEndian(p.AsSpan(12)) == 0), "one session/sequence per frame");
    Check((await client.StatusAsync(deadline.Token)).Session == 123, "HTTP active session");
    await client.StopAsync(); await server; Check(stopped, "HTTP session stop");
}
finally { listener.Stop(); }
}
await Loopback(false);
await Loopback(true);
// Reproduce a status request lasting longer than the firmware's one-second lease.
// The caller must remain free to send frames, with only one HTTP request in flight.
var delayedStatus = new TaskCompletionSource<MirrorStatus>(TaskCreationOptions.RunContinuationsAsynchronously);
int statusRequests = 0;
await using (var poller = new MirrorStatusPoller(token =>
{
    statusRequests++;
    return statusRequests == 1 ? delayedStatus.Task.WaitAsync(token) : Task.FromResult(new MirrorStatus { Active = true, Session = 123 });
}, CancellationToken.None))
{
    var watch = System.Diagnostics.Stopwatch.StartNew();
    int frameOpportunities = 0;
    while (watch.Elapsed < TimeSpan.FromSeconds(3.1))
    {
        Check(poller.Poll() is null, "pending HTTP does not block the frame loop");
        frameOpportunities++;
        await Task.Delay(20);
    }
    Check(frameOpportunities >= 50 && statusRequests == 1, "frames continue throughout HTTP timeout without request backlog");
    delayedStatus.SetException(new TaskCanceledException("HTTP timeout 3s"));
    for (int i = 0; i < 50 && poller.Error is null; i++)
    {
        poller.Poll();
        await Task.Delay(10);
    }
    Check(poller.Poll() is null && poller.Error is not null, "HTTP timeout is diagnostic, not a stream failure");
    await Task.Delay(550);
    poller.Poll();
    Check(poller.Poll() is { Active: true, Session: 123 } && poller.Error is null, "status recovers after timeout");
}
using (var cancelled = new CancellationTokenSource())
{
    var poller = new MirrorStatusPoller(async token => { await Task.Delay(Timeout.Infinite, token); return new MirrorStatus(); }, cancelled.Token);
    poller.Poll();
    await poller.DisposeAsync().AsTask().WaitAsync(TimeSpan.FromSeconds(1));
}
Console.WriteLine("C# mirror tests passed: RGB565/RGB888 shared protocol, all 256 levels, resize, mapping, flips, fit/fill, live HTTP/UDP lifecycle.");
