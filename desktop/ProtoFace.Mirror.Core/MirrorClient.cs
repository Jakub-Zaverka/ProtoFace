using System.Net;
using System.Net.Http.Json;
using System.Net.Sockets;
using System.Text.Json.Serialization;

namespace ProtoFace.Mirror.Core;

public sealed class MirrorStatus
{
    public int Version { get; set; }
    public int Width { get; set; }
    public int Height { get; set; }
    public string Format { get; set; } = "";
    public bool Available { get; set; }
    public bool Rgb888 { get; set; }
    [JsonPropertyName("panel_bits")] public int PanelBits { get; set; }
    public bool Active { get; set; }
    public bool Streaming { get; set; }
    public uint Session { get; set; }
    public uint Received { get; set; }
    public uint Rejected { get; set; }
    [JsonPropertyName("age_ms")] public uint AgeMs { get; set; }
}
public sealed class MirrorClient : IDisposable
{
    private readonly HttpClient http;
    private readonly IPAddress address;
    private UdpClient? udp;
    public uint Session { get; private set; }
    public bool Rgb888 { get; private set; }
    private uint sequence;
    public MirrorClient(string host, int httpPort = 80)
    {
        // Literal IPv4 keeps HTTP and UDP on exactly the same endpoint/interface.
        if (!IPAddress.TryParse(host.Trim(), out var parsed) || parsed.AddressFamily != AddressFamily.InterNetwork)
            throw new ArgumentException("Zadejte IPv4 adresu z OLED, například 192.168.1.50.");
        address = parsed;
        http = new HttpClient(new HttpClientHandler { UseProxy = false }) { BaseAddress = new UriBuilder("http", address.ToString(), httpPort).Uri, Timeout = TimeSpan.FromSeconds(3) };
    }
    public async Task<MirrorStatus> StatusAsync(CancellationToken token = default)
    {
        var status = await http.GetFromJsonAsync<MirrorStatus>("api/mirror", token) ?? throw new IOException("Prázdná odpověď zařízení.");
        if (status.Version != 1 || status.Width != 128 || status.Height != 32 || status.Format != "rgb565le")
            throw new IOException("Zařízení nepodporuje protokol zrcadlení v1. Aktualizujte firmware.");
        if (Session == 0) Rgb888 = status.Rgb888;
        return status;
    }
    private sealed class StartResponse { public uint Session { get; set; } public int Version { get; set; } public int Port { get; set; } }
    public async Task StartAsync(CancellationToken token)
    {
        using var response = await http.PostAsync("api/mirror/start", new FormUrlEncodedContent(new Dictionary<string, string> { ["version"] = Rgb888 ? "2" : "1" }), token);
        if (response.StatusCode == HttpStatusCode.Conflict) throw new IOException("MatrixPortal už přijímá obraz jiného klienta. Zastavte jej nebo počkejte na timeout.");
        response.EnsureSuccessStatusCode();
        var value = await response.Content.ReadFromJsonAsync<StartResponse>(cancellationToken: token) ?? throw new IOException("Neplatná relace.");
        Session = value.Session;
        if (Session == 0 || value.Version != (Rgb888 ? 2 : 1) || value.Port is < 1 or > 65535) throw new IOException("Neplatný protokol zařízení.");
        udp = new UdpClient(AddressFamily.InterNetwork); udp.Connect(address, value.Port); sequence = 0;
    }
    public Task SendAsync(byte[] frame, CancellationToken token, Action<CancellationToken>? packetPacer = null)
    {
        if (udp is null) throw new InvalidOperationException("Relace není spuštěna.");
        if (frame.Length != (Rgb888 ? MirrorProtocol.Rgb888Bytes : MirrorProtocol.FrameBytes)) throw new ArgumentException("Obraz neodpovídá vyjednanému formátu.");
        var sender = udp;
        var packets = MirrorProtocol.Packetize(frame, Session, sequence++);
        return Task.Run(async () =>
        {
            foreach (var packet in packets)
            {
                await sender.SendAsync(packet.AsMemory(), token);
                // Pace chunks so the S3 receiver can drain its small UDP mailbox.
                if (packetPacer is not null) packetPacer(token);
                else await Task.Delay(1, token);
            }
        }, token);
    }
    public async Task StopAsync()
    {
        uint session = Session; Session = 0; udp?.Dispose(); udp = null;
        if (session == 0) return;
        using var response = await http.PostAsync("api/mirror/stop", new FormUrlEncodedContent(new Dictionary<string, string> { ["session"] = session.ToString(System.Globalization.CultureInfo.InvariantCulture) }));
        response.EnsureSuccessStatusCode();
    }
    public void Dispose() { udp?.Dispose(); http.Dispose(); }
}
