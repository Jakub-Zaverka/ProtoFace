using System.Buffers.Binary;

namespace ProtoFace.Mirror.Core;

public static class MirrorProtocol
{
    public const int Width = 128, Height = 32, FrameBytes = 8192, ChunkBytes = 1024, HeaderBytes = 24;
    public const int Rgb888Bytes = 12288;
    public static uint Crc32(ReadOnlySpan<byte> bytes)
    {
        uint c = uint.MaxValue;
        foreach (byte value in bytes)
        {
            c ^= value;
            for (int bit = 0; bit < 8; bit++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
        }
        return ~c;
    }
    public static byte[][] Packetize(byte[] frame, uint session, uint sequence)
    {
        if ((frame.Length != FrameBytes && frame.Length != Rgb888Bytes) || session == 0) throw new ArgumentException("Invalid frame/session");
        byte version = frame.Length == Rgb888Bytes ? (byte)2 : (byte)1;
        uint crc = Crc32(frame);
        int count = frame.Length / ChunkBytes;
        var packets = new byte[count][];
        for (int index = 0; index < count; index++)
        {
            var packet = packets[index] = new byte[HeaderBytes + ChunkBytes];
            (version == 2 ? "PFM2"u8 : "PFM1"u8).CopyTo(packet);
            packet[4] = version; packet[5] = HeaderBytes; packet[6] = (byte)index; packet[7] = (byte)count;
            BinaryPrimitives.WriteUInt32LittleEndian(packet.AsSpan(8), session);
            BinaryPrimitives.WriteUInt32LittleEndian(packet.AsSpan(12), sequence);
            BinaryPrimitives.WriteUInt32LittleEndian(packet.AsSpan(16), crc);
            BinaryPrimitives.WriteUInt32LittleEndian(packet.AsSpan(20), (uint)frame.Length);
            frame.AsSpan(index * ChunkBytes, ChunkBytes).CopyTo(packet.AsSpan(HeaderBytes));
        }
        return packets;
    }
}
