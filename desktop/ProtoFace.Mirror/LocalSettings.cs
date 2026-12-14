using System;
using System.IO;
using System.Text.Json;

namespace ProtoFace.Mirror;
internal sealed class LocalSettings
{
    public string Address { get; set; } = "192.168.4.1";
    public string Monitor { get; set; } = "";
    public string SourceKind { get; set; } = "monitor";
    public int X { get; set; } public int Y { get; set; } public int Width { get; set; } public int Height { get; set; }
    public int Layout { get; set; } public int Fit { get; set; } public int Fps { get; set; } = 1;
    public bool Swap { get; set; } public bool LeftX { get; set; } public bool LeftY { get; set; } public bool RightX { get; set; } public bool RightY { get; set; }
    private static string PathName => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "ProtoFace", "mirror.json");
    public static LocalSettings Load()
    {
        try { return JsonSerializer.Deserialize<LocalSettings>(File.ReadAllText(PathName)) ?? new(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException) { return new(); }
    }
    public void Save() { Directory.CreateDirectory(Path.GetDirectoryName(PathName)!); File.WriteAllText(PathName, JsonSerializer.Serialize(this, new JsonSerializerOptions { WriteIndented = true })); }
}
