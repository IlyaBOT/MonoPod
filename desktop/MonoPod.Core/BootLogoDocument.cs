using System.Buffers.Binary;
using System.Runtime.InteropServices;

namespace MonoPod.Core;

public sealed record BootLogoFrame(ushort DelayMs, ushort[] Pixels);

public sealed class BootLogoDocument
{
    public const string RemotePath = "/MonoPod/bootlogo.mpb";
    public const int Width = 160;
    public const int Height = 128;
    public const int PixelCount = Width * Height;
    public const int MaxFrames = 60;
    public const int MaxDurationMs = 1850;
    public const int MinFrameDelayMs = 20;
    const int HeaderSize = 12;
    const int FrameSize = 2 + PixelCount * 2;
    public const int MaxFileSize = HeaderSize + MaxFrames * FrameSize;

    public IReadOnlyList<BootLogoFrame> Frames { get; }

    public BootLogoDocument(IReadOnlyList<BootLogoFrame> frames)
    {
        Validate(frames);
        Frames = frames.ToArray();
    }

    static void Validate(IReadOnlyList<BootLogoFrame> frames)
    {
        if (frames.Count is < 1 or > MaxFrames ||
            frames.Any(frame => frame.Pixels.Length != PixelCount ||
                (frames.Count > 1 && frame.DelayMs < MinFrameDelayMs)) ||
            frames.Sum(frame => (int)frame.DelayMs) > MaxDurationMs)
            throw new InvalidDataException("Invalid boot logo frames or duration.");
    }

    public byte[] Encode()
    {
        var bytes = new byte[HeaderSize + Frames.Count * FrameSize];
        "MPB1"u8.CopyTo(bytes);
        BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(4), Width);
        BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(6), Height);
        BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(8), (ushort)Frames.Count);
        int offset = HeaderSize;
        foreach (var frame in Frames)
        {
            BinaryPrimitives.WriteUInt16LittleEndian(bytes.AsSpan(offset), frame.DelayMs);
            var pixels = bytes.AsSpan(offset + 2, PixelCount * 2);
            if (BitConverter.IsLittleEndian)
                MemoryMarshal.AsBytes(frame.Pixels.AsSpan()).CopyTo(pixels);
            else
                for (int i = 0; i < PixelCount; i++)
                    BinaryPrimitives.WriteUInt16LittleEndian(pixels[(i * 2)..], frame.Pixels[i]);
            offset += FrameSize;
        }
        return bytes;
    }

    public static BootLogoDocument Decode(ReadOnlySpan<byte> bytes)
    {
        if (bytes.Length < HeaderSize || !bytes[..4].SequenceEqual("MPB1"u8) ||
            BinaryPrimitives.ReadUInt16LittleEndian(bytes[4..]) != Width ||
            BinaryPrimitives.ReadUInt16LittleEndian(bytes[6..]) != Height ||
            BinaryPrimitives.ReadUInt16LittleEndian(bytes[10..]) != 0)
            throw new InvalidDataException("Invalid boot logo header.");
        int count = BinaryPrimitives.ReadUInt16LittleEndian(bytes[8..]);
        if (count is < 1 or > MaxFrames || bytes.Length != HeaderSize + count * FrameSize)
            throw new InvalidDataException("Invalid boot logo size.");

        var frames = new BootLogoFrame[count];
        for (int i = 0; i < count; i++)
        {
            int offset = HeaderSize + i * FrameSize;
            var delay = BinaryPrimitives.ReadUInt16LittleEndian(bytes[offset..]);
            var source = bytes.Slice(offset + 2, PixelCount * 2);
            var pixels = new ushort[PixelCount];
            if (BitConverter.IsLittleEndian)
                source.CopyTo(MemoryMarshal.AsBytes(pixels.AsSpan()));
            else
                for (int pixel = 0; pixel < PixelCount; pixel++)
                    pixels[pixel] = BinaryPrimitives.ReadUInt16LittleEndian(source[(pixel * 2)..]);
            frames[i] = new(delay, pixels);
        }
        return new(frames);
    }
}
