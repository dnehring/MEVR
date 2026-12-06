// SPDX-License-Identifier: GPL-3.0-only
using System.Buffers.Binary;
using LegendaryExplorerCore.GameFilesystem;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Textures;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using System.Drawing;
using System.Runtime.InteropServices;
using Image = LegendaryExplorerCore.Textures.Image;
using NativeTexture = LegendaryExplorerCore.Unreal.Classes.Texture2D;

internal static class FloorPatch
{
    public static int Build(IMEPackage package, string source, string maps, string output, string gamePath)
    {
        if (package.Game != MEGame.LE2 || File.Exists(output) ||
            !Path.GetFileName(output).Equals(Path.GetFileName(source), StringComparison.OrdinalIgnoreCase))
            throw new IOException("Use a fresh output path with the original LE2 package filename.");

        LE2Directory.DefaultGamePath = gamePath;
        var floorBytes = new Dictionary<int, List<byte[]>>();
        floorBytes[22534] = ChangeAtlas(package, 22534, "Car_Cinematic_Player_Diff", "Floor_Diffuse", maps, gamePath, specular: false);
        floorBytes[22525] = ChangeAtlas(package, 22525, "Car_Cinematic_Spec", "Floor_Specular", maps, gamePath, specular: true);
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        package.Save(output, compress: true);

        using var original = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk: true);
        using var saved = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        if (original.ExportCount != saved.ExportCount || original.ImportCount != saved.ImportCount)
            throw new InvalidDataException("Package object counts changed.");
        var unexpected = original.Exports.Where(entry =>
            entry.ClassName != "ShaderCache" && !floorBytes.ContainsKey(entry.UIndex)
            && !entry.Data.AsSpan().SequenceEqual(saved.GetUExport(entry.UIndex).Data))
            .Select(entry => entry.UIndex).ToArray();
        if (unexpected.Length != 0)
            throw new InvalidDataException($"Unexpected export changes: {string.Join(", ", unexpected)}");
        foreach (var originalCache in original.Exports.Where(entry => entry.ClassName == "ShaderCache"))
        {
            var left = ObjectBinary.From<ShaderCache>(originalCache);
            var right = ObjectBinary.From<ShaderCache>(saved.GetUExport(originalCache.UIndex));
            if (left.Shaders.Count != right.Shaders.Count ||
                !left.Shaders.Zip(right.Shaders).All(pair => pair.First.Key == pair.Second.Key &&
                    pair.First.Value.ShaderByteCode.AsSpan().SequenceEqual(pair.Second.Value.ShaderByteCode)) ||
                !left.MaterialShaderMaps.Select(x => x.Value.ID).SequenceEqual(right.MaterialShaderMaps.Select(x => x.Value.ID)))
                throw new InvalidDataException("Shader program or material map changed.");
        }
        foreach (var (index, expected) in floorBytes)
        {
            var binary = ObjectBinary.From<UTexture2D>(saved.GetUExport(index));
            var mips = binary.Mips.Where(mip => mip.StorageType != StorageTypes.empty).ToArray();
            if (mips.Length != expected.Count || mips.Where((mip, i) =>
                !mip.IsLocallyStored || !mip.Mip.AsSpan().SequenceEqual(expected[i])).Any())
                throw new InvalidDataException($"Texture {index} failed mip readback.");
        }
        Console.WriteLine($"Verified {saved.ExportCount} exports. Only the two floor atlases changed; shader bytecode and material map IDs match.");
        return 0;
    }

    private static List<byte[]> ChangeAtlas(IMEPackage package, int index, string objectName, string map,
        string folder, string gamePath, bool specular)
    {
        var export = package.GetUExport(index);
        var texture = new NativeTexture(export);
        if (export.ObjectName.Name != objectName || Image.getPixelFormatType(texture.TextureFormat) != PixelFormat.DXT1)
            throw new InvalidDataException($"Unexpected texture identity at {index}.");

        var image = specular ? null : LoadAtlas(Path.Combine(folder, map + ".png"));
        int size = texture.GetTopMip().width;
        var mask = File.ReadAllBytes(Path.Combine(folder, map + "-mask.bin"));
        if (mask.Length != size * size || texture.GetTopMip().height != size ||
            (image is not null && (image.mipMaps[0].origWidth != size || image.mipMaps[0].origHeight != size)))
            throw new InvalidDataException($"Size mismatch for {map}.");

        image?.correctMips(PixelFormat.DXT1);
        var sums = new int[(size + 1) * (size + 1)];
        int stride = size + 1;
        for (int y = 0; y < size; y++)
        {
            int count = 0;
            for (int x = 0; x < size; x++)
            {
                count += mask[y * size + x];
                sums[(y + 1) * stride + x + 1] = sums[y * stride + x + 1] + count;
            }
        }

        var binary = ObjectBinary.From<UTexture2D>(export);
        var expected = new List<byte[]>();
        const int blockSize = 8;
        int changedBlocks = 0;
        for (int i = 0; i < binary.Mips.Count; i++)
        {
            var mip = binary.Mips[i];
            if (mip.StorageType == StorageTypes.empty) continue;
            var raw = texture.GetImageBytesForMip(texture.Mips[i], package.Game, false, out _, gamePath).ToArray();
            if (mip.SizeX >= 32)
            {
                var encoded = image?.mipMaps.Single(m => m.origWidth == mip.SizeX && m.origHeight == mip.SizeY);
                int blocks = mip.SizeX / 4;
                int span = size / blocks;
                if ((encoded is not null && raw.Length != encoded.data.Length) || raw.Length != blocks * blocks * blockSize)
                    throw new InvalidDataException($"Encoded block size mismatch for {map} mip {i}.");
                for (int by = 0; by < blocks; by++)
                {
                    int top = by * span * stride;
                    int bottom = (by + 1) * span * stride;
                    for (int bx = 0; bx < blocks; bx++)
                    {
                        int left = bx * span;
                        int right = left + span;
                        int covered = sums[bottom + right] - sums[bottom + left] - sums[top + right] + sums[top + left];
                        if (covered == 0)
                            continue;
                        int offset = (by * blocks + bx) * blockSize;
                        var block = raw.AsSpan(offset, blockSize);
                        if (encoded is null)
                        {
                            if (covered * 2 >= span * span && ReduceGreen(block)) changedBlocks++;
                        }
                        else
                        {
                            var replacement = encoded.data.AsSpan(offset, blockSize);
                            if (!block.SequenceEqual(replacement)) changedBlocks++;
                            replacement.CopyTo(block);
                        }
                    }
                }
            }
            binary.Mips[i] = new UTexture2D.Texture2DMipMap(raw, mip.SizeX, mip.SizeY);
            expected.Add(raw);
        }
        if (changedBlocks == 0) throw new InvalidDataException($"No encoded floor blocks changed for {map}.");
        var properties = export.GetProperties();
        properties.RemoveNamedProperty("TextureFileCacheName");
        properties.RemoveNamedProperty("TFCFileGuid");
        properties.RemoveNamedProperty("TFCFileGuidHiRes");
        properties.AddOrReplaceProp(new BoolProperty(true, "NeverStream"));
        export.WritePropertiesAndBinary(properties, binary);
        Console.WriteLine($"{objectName} DXT1: {changedBlocks} changed blocks in the floor footprint.");
        return expected;
    }

    // Keep the DXT1 selector table, interpolation mode, red and blue channels intact.
    private static bool ReduceGreen(Span<byte> block)
    {
        static ushort Darker(ushort rgb)
        {
            int green = (rgb >> 5) & 63;
            return (ushort)((rgb & ~0x07E0) | ((int)Math.Round(green * .29) << 5));
        }
        ushort a = BinaryPrimitives.ReadUInt16LittleEndian(block);
        ushort b = BinaryPrimitives.ReadUInt16LittleEndian(block[2..]);
        ushort darkA = Darker(a);
        ushort darkB = Darker(b);
        // Quantizing the scaled endpoints can tie their green values. Break
        // that tie one step up so the four-color/three-color mode stays intact.
        if (a > b && darkA <= darkB) darkA += 1 << 5;
        if (a <= b && darkA > darkB) darkB += 1 << 5;
        if ((a > b) != (darkA > darkB))
            throw new InvalidDataException("Specular block changed its DXT1 interpolation mode.");
        if (a == darkA && b == darkB) return false;
        BinaryPrimitives.WriteUInt16LittleEndian(block, darkA);
        BinaryPrimitives.WriteUInt16LittleEndian(block[2..], darkB);
        return true;
    }

    internal static Image LoadAtlas(string path)
    {
        using var bitmap = new Bitmap(path);
        int rowBytes = bitmap.Width * 4;
        var argb = new byte[rowBytes * bitmap.Height];
        var bounds = new Rectangle(0, 0, bitmap.Width, bitmap.Height);
        var rows = bitmap.LockBits(bounds, System.Drawing.Imaging.ImageLockMode.ReadOnly,
            System.Drawing.Imaging.PixelFormat.Format32bppArgb);
        try
        {
            for (int y = 0; y < bitmap.Height; y++)
                Marshal.Copy(rows.Scan0 + y * rows.Stride, argb, y * rowBytes, rowBytes);
        }
        finally
        {
            bitmap.UnlockBits(rows);
        }
        return new Image([new MipMap(argb, bitmap.Width, bitmap.Height, PixelFormat.ARGB)], PixelFormat.ARGB);
    }
}
