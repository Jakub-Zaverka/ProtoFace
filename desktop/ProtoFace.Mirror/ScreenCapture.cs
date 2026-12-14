using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

namespace ProtoFace.Mirror;
internal static class ScreenCapture
{
    public static byte[] Capture(Rectangle rectangle)
    {
        using var bitmap = new Bitmap(rectangle.Width, rectangle.Height, PixelFormat.Format32bppArgb);
        using (var graphics = Graphics.FromImage(bitmap))
            // CopyFromScreen validates named enum values and rejects SourceCopy | CaptureBlt.
            graphics.CopyFromScreen(rectangle.Location, Point.Empty, rectangle.Size, CopyPixelOperation.SourceCopy);
        var bits = bitmap.LockBits(new Rectangle(0, 0, bitmap.Width, bitmap.Height), ImageLockMode.ReadOnly, PixelFormat.Format32bppArgb);
        try
        {
            var result = new byte[checked(rectangle.Width * rectangle.Height * 4)];
            for (int row = 0; row < rectangle.Height; row++)
                Marshal.Copy(IntPtr.Add(bits.Scan0, row * bits.Stride), result, row * rectangle.Width * 4, rectangle.Width * 4);
            return result;
        }
        finally { bitmap.UnlockBits(bits); }
    }
}
