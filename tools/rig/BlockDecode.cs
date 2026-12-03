// SPDX-License-Identifier: MIT
// The armour's normal maps decoded to 32-bit pixels without Legendary Explorer's image code (TextureLines, the arm shells' plate
// lines): its Image.convertRawToARGB decodes the block formats through CompressionWrappers.dll (a native build we don't ship) and
// loads ImageSharp, so the players' build (MEVR Setup's payload\rig) couldn't trace the lines. The same layout as that conversion:
// per texel B, G, R, A; DXT1/DXT3/DXT5 the colour blocks, ATI2 the second block's channel in R and the first's in G, BC5 swapped.
// `MEVR_RIG_DECODE_CHECK=1` (a development build, which has Legendary Explorer's decode too) compares the two on every texture
// TextureLines decodes and prints the largest difference (tools/rig/README.md "Arm shells").
using System;

namespace Mevr.Rig;

internal static class BlockDecode
{
    // The formats decoded here, by Texture2D.TextureFormat's name.
    public static bool Handles(string format) => format is "PF_DXT1" or "PF_DXT3" or "PF_DXT5" or "PF_ATI2" or "PF_BC5" or "PF_A8R8G8B8";

    // `w`, `h` as the mip says (raised to one block like Legendary Explorer's); null when `src` is short of the blocks.
    public static byte[] ToBgra(byte[] src, ref int w, ref int h, string format)
    {
        if (format == "PF_A8R8G8B8")
        {
            return src.Length >= w * h * 4 ? src : null;
        }
        w = Math.Max(w, 4);
        h = Math.Max(h, 4);
        int blockBytes = format == "PF_DXT1" ? 8 : 16;
        int bw = w / 4, bh = h / 4;
        if (src.Length < bw * bh * blockBytes)
        {
            return null;
        }
        var dst = new byte[w * h * 4];
        Span<byte> a = stackalloc byte[16];
        Span<byte> b = stackalloc byte[16];
        Span<byte> rgb = stackalloc byte[64];
        for (int by = 0; by < bh; ++by)
        {
            for (int bx = 0; bx < bw; ++bx)
            {
                int at = (by * bw + bx) * blockBytes;
                switch (format)
                {
                    case "PF_DXT1":
                        Colour(src.AsSpan(at, 8), rgb, true);
                        Put(rgb, dst, w, bx, by);
                        break;
                    case "PF_DXT3":
                        Colour(src.AsSpan(at + 8, 8), rgb, false);
                        for (int i = 0; i < 16; ++i)
                        {
                            int nib = (src[at + i / 2] >> (4 * (i & 1))) & 0xF;
                            rgb[i * 4 + 3] = (byte)(nib * 17);
                        }
                        Put(rgb, dst, w, bx, by);
                        break;
                    case "PF_DXT5":
                        Colour(src.AsSpan(at + 8, 8), rgb, false);
                        Alpha(src.AsSpan(at, 8), a);
                        for (int i = 0; i < 16; ++i)
                        {
                            rgb[i * 4 + 3] = a[i];
                        }
                        Put(rgb, dst, w, bx, by);
                        break;
                    default:  // ATI2, BC5: two one-channel blocks
                        Alpha(src.AsSpan(at + 8, 8), a);  // R
                        Alpha(src.AsSpan(at, 8), b);      // G
                        for (int y = 0; y < 4; ++y)
                        {
                            for (int x = 0; x < 4; ++x)
                            {
                                int d = ((by * 4 + y) * w + bx * 4 + x) * 4;
                                bool bc5 = format == "PF_BC5";
                                dst[d + 0] = 255;
                                dst[d + 1] = bc5 ? a[y * 4 + x] : b[y * 4 + x];
                                dst[d + 2] = bc5 ? b[y * 4 + x] : a[y * 4 + x];
                                dst[d + 3] = 255;
                            }
                        }
                        break;
                }
            }
        }
        return dst;
    }

    // A 4x4 block of B, G, R, A into the image.
    static void Put(ReadOnlySpan<byte> block, byte[] dst, int w, int bx, int by)
    {
        for (int y = 0; y < 4; ++y)
        {
            block.Slice(y * 16, 16).CopyTo(dst.AsSpan(((by * 4 + y) * w + bx * 4) * 4, 16));
        }
    }

    // The colour block (two RGB565 ends and 2-bit indices) into B, G, R, A per texel; alpha 255 (0 for DXT1's transparent texel).
    static void Colour(ReadOnlySpan<byte> s, Span<byte> outBgra, bool dxt1)
    {
        int c0 = s[0] | (s[1] << 8), c1 = s[2] | (s[3] << 8);
        Span<int> r = stackalloc int[4];
        Span<int> g = stackalloc int[4];
        Span<int> b = stackalloc int[4];
        Span<int> al = stackalloc int[4];
        Expand(c0, out r[0], out g[0], out b[0]);
        Expand(c1, out r[1], out g[1], out b[1]);
        al[0] = al[1] = al[2] = al[3] = 255;
        if (!dxt1 || c0 > c1)
        {
            r[2] = (2 * r[0] + r[1] + 1) / 3; g[2] = (2 * g[0] + g[1] + 1) / 3; b[2] = (2 * b[0] + b[1] + 1) / 3;
            r[3] = (r[0] + 2 * r[1] + 1) / 3; g[3] = (g[0] + 2 * g[1] + 1) / 3; b[3] = (b[0] + 2 * b[1] + 1) / 3;
        }
        else
        {
            r[2] = (r[0] + r[1]) / 2; g[2] = (g[0] + g[1]) / 2; b[2] = (b[0] + b[1]) / 2;
            r[3] = g[3] = b[3] = 0;
            al[3] = 0;
        }
        uint bits = (uint)(s[4] | (s[5] << 8) | (s[6] << 16) | (s[7] << 24));
        for (int i = 0; i < 16; ++i)
        {
            int k = (int)((bits >> (2 * i)) & 3);
            outBgra[i * 4 + 0] = (byte)b[k];
            outBgra[i * 4 + 1] = (byte)g[k];
            outBgra[i * 4 + 2] = (byte)r[k];
            outBgra[i * 4 + 3] = (byte)al[k];
        }
    }

    static void Expand(int c, out int r, out int g, out int b)
    {
        int r5 = (c >> 11) & 31, g6 = (c >> 5) & 63, b5 = c & 31;
        r = (r5 << 3) | (r5 >> 2);
        g = (g6 << 2) | (g6 >> 4);
        b = (b5 << 3) | (b5 >> 2);
    }

    // The one-channel block (DXT5's alpha, each half of ATI2/BC5): two ends and 3-bit indices, 8 or 6 steps between.
    static void Alpha(ReadOnlySpan<byte> s, Span<byte> out16)
    {
        int a0 = s[0], a1 = s[1];
        Span<int> v = stackalloc int[8];
        v[0] = a0;
        v[1] = a1;
        if (a0 > a1)
        {
            for (int i = 1; i < 7; ++i)
            {
                v[i + 1] = ((7 - i) * a0 + i * a1 + 3) / 7;
            }
        }
        else
        {
            for (int i = 1; i < 5; ++i)
            {
                v[i + 1] = ((5 - i) * a0 + i * a1 + 2) / 5;
            }
            v[6] = 0;
            v[7] = 255;
        }
        ulong bits = 0;
        for (int i = 0; i < 6; ++i)
        {
            bits |= (ulong)s[2 + i] << (8 * i);
        }
        for (int i = 0; i < 16; ++i)
        {
            out16[i] = (byte)v[(int)((bits >> (3 * i)) & 7)];
        }
    }
}
