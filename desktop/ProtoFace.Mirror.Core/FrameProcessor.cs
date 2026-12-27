namespace ProtoFace.Mirror.Core;

public sealed record MirrorOptions(bool Panorama = false, bool Fill = false, bool Swap = false,
    bool LeftFlipX = false, bool LeftFlipY = false, bool RightFlipX = false, bool RightFlipY = false);

public static class FrameProcessor
{
    // Input is top-down BGRA. Output uses physical RIGHT in columns 0..63, LEFT in 64..127.
    public static byte[] Process(byte[] bgra, int width, int height, int stride, MirrorOptions options, bool rgb888 = false)
    {
        if (width <= 0 || height <= 0 || stride < width * 4 || bgra.Length < (long)stride * height)
            throw new ArgumentException("Invalid BGRA image");
        int targetWidth = options.Panorama ? 128 : 64;
        var scaled = new uint[targetWidth * 32];
        double scale = options.Fill ? Math.Max(targetWidth / (double)width, 32.0 / height)
                                    : Math.Min(targetWidth / (double)width, 32.0 / height);
        double offsetX = (targetWidth - width * scale) / 2, offsetY = (32 - height * scale) / 2;
        for (int y = 0; y < 32; y++)
        for (int x = 0; x < targetWidth; x++)
        {
            // Box area integration, with fractional edge weights and black letterboxing.
            double x0 = Math.Clamp((x - offsetX) / scale, 0, width), x1 = Math.Clamp((x + 1 - offsetX) / scale, 0, width);
            double y0 = Math.Clamp((y - offsetY) / scale, 0, height), y1 = Math.Clamp((y + 1 - offsetY) / scale, 0, height);
            if (x1 <= x0 || y1 <= y0) continue;
            double r = 0, g = 0, b = 0;
            for (int sy = (int)y0; sy < Math.Ceiling(y1); sy++)
            {
                double wy = Math.Min(sy + 1, y1) - Math.Max(sy, y0);
                for (int sx = (int)x0; sx < Math.Ceiling(x1); sx++)
                {
                    double weight = wy * (Math.Min(sx + 1, x1) - Math.Max(sx, x0));
                    int i = sy * stride + sx * 4;
                    b += bgra[i] * weight; g += bgra[i + 1] * weight; r += bgra[i + 2] * weight;
                }
            }
            double area = 1 / (scale * scale);
            int red = Math.Clamp((int)Math.Round(r / area), 0, 255), green = Math.Clamp((int)Math.Round(g / area), 0, 255), blue = Math.Clamp((int)Math.Round(b / area), 0, 255);
            scaled[y * targetWidth + x] = (uint)((red << 16) | (green << 8) | blue);
        }
        int pixelBytes = rgb888 ? 3 : 2;
        var result = new byte[rgb888 ? MirrorProtocol.Rgb888Bytes : MirrorProtocol.FrameBytes];
        for (int physicalPanel = 0; physicalPanel < 2; physicalPanel++) // 0=left, 1=right
        {
            bool flipX = physicalPanel == 0 ? options.LeftFlipX : options.RightFlipX;
            bool flipY = physicalPanel == 0 ? options.LeftFlipY : options.RightFlipY;
            int sourcePanel = options.Swap ? 1 - physicalPanel : physicalPanel;
            for (int y = 0; y < 32; y++) for (int x = 0; x < 64; x++)
            {
                int sx = flipX ? 63 - x : x, sy = flipY ? 31 - y : y;
                uint color = scaled[sy * targetWidth + sx + (options.Panorama ? sourcePanel * 64 : 0)];
                int destination = (y * 128 + (physicalPanel == 0 ? 64 : 0) + x) * pixelBytes;
                if (rgb888)
                {
                    result[destination] = (byte)(color >> 16); result[destination + 1] = (byte)(color >> 8); result[destination + 2] = (byte)color;
                }
                else
                {
                    ushort packed = (ushort)(((color >> 8) & 0xf800) | ((color >> 5) & 0x07e0) | ((color >> 3) & 31));
                    result[destination] = (byte)packed; result[destination + 1] = (byte)(packed >> 8);
                }
            }
        }
        return result;
    }
    public static byte[] TestPattern(MirrorOptions? options = null, bool rgb888 = false)
    {
        var pixels = new byte[128 * 32 * 4];
        for (int y = 0; y < 32; y++) for (int x = 0; x < 128; x++)
        {
            int i = (y * 128 + x) * 4;
            pixels[i] = (byte)(y >= 16 ? 255 : 0);
            pixels[i + 1] = (byte)(x >= 64 ? 255 : 0);
            pixels[i + 2] = (byte)(x < 64 ? 255 : 0); pixels[i + 3] = 255;
            // L and R, white, at physical left/right before mapping.
            int lx = x % 64;
            bool glyph = x < 64 ? (lx == 5 && y >= 5 && y <= 12) || (y == 12 && lx >= 5 && lx <= 10)
                : (lx == 5 && y >= 5 && y <= 12) || ((y == 5 || y == 8) && lx >= 5 && lx <= 9)
                  || (lx == 10 && y >= 6 && y <= 7) || (y >= 9 && y <= 12 && lx == y - 3);
            if (glyph) pixels[i] = pixels[i + 1] = pixels[i + 2] = 255;
        }
        return Process(pixels, 128, 32, 512, (options ?? new()) with { Panorama = true, Fill = false }, rgb888);
    }
}
