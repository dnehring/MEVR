// SPDX-License-Identifier: GPL-3.0-only
// The game's own console faces in our material (research/130 5g, the owner 2026-12-11: "it just looks as if our center
// console just was the default object"): the faces keep the game's shape and take the dash's material, as v022 did in its
// package, but at run time. Nothing of the game's mesh is in our package or in the repository:
//
// - `restyle-list` writes src/game/SkycarRestyleTable.inc: which triangles of the player's CIN_VEH_FlyingCar_World (their
//   numbers in its index buffer) take our material, and the size and hash of the car's skinned vertex buffer as created (the
//   mod reads the corners from it). The faces are those v022 painted with the dash's polymer on the console (a local list of
//   their corners from the v022 blend, game data, scratch only), matched to the stock car by corner position.
// - `parts-build --restyle <table>` appends to our parts mesh one section in the dash's material with three placeholder
//   vertices per listed triangle, after every other vertex: positions on an integer pattern (Placeholder) and tangents of a
//   marker (TangentMarkX/Z), UVs on the dash bake's plain patch. The host (plugin/IndexEdit, HostServices v54) fills the
//   positions and tangents from the game's vertex buffer as the package's buffers are created; the mod hides the game's own
//   copies only once the fill was done (game/SkycarHide).
// - `leak-check` fills them the same way (Fill) and hides the originals, so it judges what the game draws.
//
//   mevr-skycar restyle-list <stock chase .pcc> <faces .json> <hide table .inc> <out .inc> [tolerance]

using System.Numerics;
using System.Text.Json;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal.BinaryConverters;

internal static class Restyle
{
    private const string Stock = "biog_apl_veh_ambient01_l.AsariCinematic.CIN_VEH_FlyingCar_World";
    internal const int SkinStride = 32;   // FGPUSkinVertexFloat16Uvs: TangentX, TangentZ, bones, weights, position (floats), UV (halves)
    internal const int SkinPositionAt = 16;
    internal static readonly byte[] TangentMarkX = [0x11, 0x22, 0x33, 0x44];
    internal static readonly byte[] TangentMarkZ = [0x55, 0x66, 0x77, 0x88];

    // Placeholder triangle k of the section (k from 0): its three corners on one point (drawn as nothing until the host fills
    // them, so a fill that never came leaves no mark), integers so C# and C++ write the same bytes. The first two points are the
    // corners of the box the restyled faces lie in (taxi frame), so the mesh's bounds cover the faces before the fill.
    internal static Vector3 Placeholder(int k) => k switch
    {
        0 => new Vector3(90, -35, 88),
        1 => new Vector3(350, 20, 142),
        _ => new Vector3(100 + k % 128, -20 + k % 16, 95 + k % 32),
    };

    // A stock vertex in the taxi frame (research/130 5a): turned half a circle, then the fitted offset.
    internal static readonly Vector3 Offset = new(-6.448f, -26.049f, 62.744f);
    internal static Vector3 ToTaxi(Vector3 stock) => new Vector3(-stock.X, -stock.Y, stock.Z) + Offset;

    public static int List(string stockPath, string facesPath, string hideTable, string output, string? tolerance)
    {
        float tol = tolerance is null ? 0.5f : float.Parse(tolerance, System.Globalization.CultureInfo.InvariantCulture);
        using var stockPackage = MEPackageHandler.OpenMEPackage(stockPath, forceLoadFromDisk: true);
        var export = stockPackage.FindExport(Stock) ?? throw new InvalidDataException(Stock);
        var (sp, indices, glass) = LeakCheck.LoadStock(stockPackage);
        var hidden = HiddenOf(hideTable, indices);

        // The faces' corners, merged on a grid; a stock triangle is listed when its three corners are one face's.
        var faces = JsonSerializer.Deserialize<float[][][]>(File.ReadAllText(facesPath)) ?? throw new InvalidDataException(facesPath);
        var wanted = new HashSet<(int, int, int, int, int, int, int, int, int)>();
        (int, int, int) Q(Vector3 p) => ((int)MathF.Round(p.X / tol), (int)MathF.Round(p.Y / tol), (int)MathF.Round(p.Z / tol));
        static (int, int, int, int, int, int, int, int, int) Key((int, int, int) a, (int, int, int) b, (int, int, int) c)
        {
            var s = new[] { a, b, c }.OrderBy(t => t).ToArray();
            return (s[0].Item1, s[0].Item2, s[0].Item3, s[1].Item1, s[1].Item2, s[1].Item3, s[2].Item1, s[2].Item2, s[2].Item3);
        }
        IEnumerable<(int, int, int)> Near((int, int, int) q)
        {
            for (int x = -1; x <= 1; ++x) for (int y = -1; y <= 1; ++y) for (int z = -1; z <= 1; ++z) yield return (q.Item1 + x, q.Item2 + y, q.Item3 + z);
        }
        foreach (var f in faces)
        {
            var c = f.Select(p => Q(new Vector3(p[0], p[1], p[2]))).ToArray();
            foreach (var a in Near(c[0])) foreach (var b in Near(c[1])) foreach (var d in Near(c[2])) wanted.Add(Key(a, b, d));
        }
        var list = new List<int>();
        int skippedHidden = 0;
        for (int t = 0; t < indices.Length / 3; ++t)
        {
            if (glass[t]) continue;
            if (!wanted.Contains(Key(Q(sp[indices[t * 3]]), Q(sp[indices[t * 3 + 1]]), Q(sp[indices[t * 3 + 2]])))) continue;
            if (hidden.Contains(t)) { ++skippedHidden; continue; }
            list.Add(t);
        }
        if (list.Count == 0) throw new InvalidDataException("No stock triangle matched the faces.");
        var at = list.SelectMany(t => new[] { sp[indices[t * 3]], sp[indices[t * 3 + 1]], sp[indices[t * 3 + 2]] }).ToArray();
        Console.WriteLine($"{faces.Length} faces -> {list.Count} stock triangles ({skippedHidden} more already hidden), " +
            $"x {at.Min(p => p.X):F0}..{at.Max(p => p.X):F0}, y {at.Min(p => p.Y):F0}..{at.Max(p => p.Y):F0}, z {at.Min(p => p.Z):F0}..{at.Max(p => p.Z):F0}");
        var box0 = Placeholder(0); var box1 = Placeholder(1);
        if (at.Any(p => p.X < box0.X || p.Y < box0.Y || p.Z < box0.Z || p.X > box1.X || p.Y > box1.Y || p.Z > box1.Z))
            throw new InvalidDataException("A restyled face lies outside the placeholder box: widen Placeholder(0)/(1) (and the C++ copy).");

        // The skinned vertex buffer as the game creates it: the serialized vertex array (count, then the vertices).
        var (vertexBytes, vertexCount) = SkinVertexBytes(export);
        ulong vertexHash = HideList.Fnv(vertexBytes);
        ulong indexHash = HideList.IndexHash(indices, out int indexSize);

        using var w = new StreamWriter(output) { NewLine = "\n" };
        w.WriteLine("// SPDX-License-Identifier: MIT");
        w.WriteLine("// Generated by `mevr-skycar restyle-list` (tools/cockpit/skycar/Restyle.cs): do not edit. The triangles of the player's");
        w.WriteLine($"// {Stock} (LOD 0, in index-buffer order) drawn in our material (research/130 5g):");
        w.WriteLine($"// {list.Count} triangles, the console's faces v022 gave the dash's polymer, those the hide table hides left out.");
        w.WriteLine($"constexpr std::uint64_t kRestyleIndexHash = 0x{indexHash:X16}ull;  // the hide table's mesh");
        w.WriteLine($"constexpr std::uint32_t kSkinVertexCount = {vertexCount};");
        w.WriteLine($"constexpr std::uint32_t kSkinVertexStride = {SkinStride};");
        w.WriteLine($"constexpr std::uint64_t kSkinVertexHash = 0x{vertexHash:X16}ull;  // FNV-1a 64 of the vertex buffer's bytes as created");
        w.WriteLine("constexpr std::uint32_t kRestyleTriangles[] = {");
        for (int i = 0; i < list.Count; i += 12) w.WriteLine("    " + string.Join(", ", list.Skip(i).Take(12)) + ",");
        w.WriteLine("};");
        Console.WriteLine($"wrote {output}: {list.Count} triangles; skinned vertex buffer {vertexCount} x {SkinStride} bytes, hash 0x{vertexHash:X16}; index size {indexSize}");
        return 0;
    }

    internal static HashSet<int> HiddenOf(string tablePath, uint[] indices)
    {
        var text = File.ReadAllText(tablePath);
        ulong tableHash = Convert.ToUInt64(System.Text.RegularExpressions.Regex.Match(text, @"kIndexHash = 0x([0-9A-F]+)ull").Groups[1].Value, 16);
        if (HideList.IndexHash(indices, out _) != tableHash)
            throw new InvalidDataException($"{Path.GetFileName(tablePath)} is not for this mesh (its index hash differs)");
        var hidden = new HashSet<int>();
        foreach (System.Text.RegularExpressions.Match m in System.Text.RegularExpressions.Regex.Matches(
            text[text.IndexOf("kHideRanges", StringComparison.Ordinal)..], @"\{(\d+), (\d+)\}"))
            for (int t = int.Parse(m.Groups[1].Value), n = int.Parse(m.Groups[2].Value); n > 0; --n, ++t) hidden.Add(t);
        return hidden;
    }

    internal static int[] TrianglesOf(string restyleTable) =>
        System.Text.RegularExpressions.Regex.Matches(
            File.ReadAllText(restyleTable)[File.ReadAllText(restyleTable).IndexOf("kRestyleTriangles", StringComparison.Ordinal)..], @"\d+")
            .Select(m => int.Parse(m.Value)).ToArray();

    // The serialized vertex array of the skinned mesh's LOD 0 inside the export's bytes: found by the first vertex's position
    // (12 bytes at SkinPositionAt), its count before it.
    private static (byte[] Bytes, int Count) SkinVertexBytes(LegendaryExplorerCore.Packages.ExportEntry export)
    {
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var data = mesh.LODModels[0].VertexBufferGPUSkin.VertexData;
        var raw = export.Data;
        var first = new byte[12];
        BitConverter.GetBytes(data[0].Position.X).CopyTo(first, 0);
        BitConverter.GetBytes(data[0].Position.Y).CopyTo(first, 4);
        BitConverter.GetBytes(data[0].Position.Z).CopyTo(first, 8);
        for (int i = SkinPositionAt + 4; i + 12 <= raw.Length; ++i)
        {
            if (!raw.AsSpan(i, 12).SequenceEqual(first)) continue;
            int start = i - SkinPositionAt;
            if (BitConverter.ToInt32(raw, start - 4) != data.Length || start + data.Length * SkinStride > raw.Length) continue;
            // The last vertex's position must be where the stride puts it.
            int last = start + (data.Length - 1) * SkinStride + SkinPositionAt;
            if (BitConverter.ToSingle(raw, last) != data[^1].Position.X) continue;
            return (raw.AsSpan(start, data.Length * SkinStride).ToArray(), data.Length);
        }
        throw new InvalidDataException("The skinned vertex array was not found in the mesh's bytes (not 32-byte vertices?).");
    }

    // How many triangles the parts' restyle section holds: its last section, when its vertices are the placeholders at the end
    // of the vertex buffer (0 for parts built without --restyle).
    internal static int SectionTriangles(StaticMeshRenderData lod)
    {
        if (lod.Elements.Length == 0) return 0;
        int n = (int)lod.Elements[^1].NumTriangles;
        var v = lod.PositionVertexBuffer.VertexData;
        int first = v.Length - 3 * n;
        if (n == 0 || first < 0 || lod.Elements[^1].FirstIndex != lod.IndexBuffer.Length - 3 * n) return 0;
        for (int j = 0; j < Math.Min(3 * n, 16); ++j)
            if (v[first + j] != Placeholder(j / 3)) return 0;
        return n;
    }

    // parts-build --restyle: the section appended (see the file's head). `dash` is the dash's instance, `uv` the plain patch.
    internal static void AppendSection(StaticMesh mesh, int dash, int count, Vector2 uv)
    {
        var lod = mesh.LODModels[0];
        int baseVertex = lod.PositionVertexBuffer.VertexData.Length;
        if (baseVertex + 3 * count > 65535) throw new InvalidDataException("The parts' 16-bit indices can't reach the restyle section.");
        var positions = lod.PositionVertexBuffer.VertexData.ToList();
        var full = lod.VertexBuffer.VertexData.ToList();
        for (int j = 0; j < 3 * count; ++j)
        {
            positions.Add(Placeholder(j / 3));
            full.Add(new StaticMeshVertexBuffer.StaticMeshFullVertex
            {
                TangentX = new PackedNormal(TangentMarkX[0], TangentMarkX[1], TangentMarkX[2], TangentMarkX[3]),
                TangentZ = new PackedNormal(TangentMarkZ[0], TangentMarkZ[1], TangentMarkZ[2], TangentMarkZ[3]),
                HalfPrecisionUVs = [new Vector2DHalf(uv.X, uv.Y)],
            });
        }
        lod.PositionVertexBuffer.VertexData = positions.ToArray();
        lod.PositionVertexBuffer.NumVertices = (uint)positions.Count;
        lod.VertexBuffer.VertexData = full.ToArray();
        lod.VertexBuffer.NumVertices = (uint)full.Count;
        lod.NumVertices = (uint)positions.Count;
        uint firstIndex = (uint)lod.IndexBuffer.Length;
        lod.IndexBuffer = lod.IndexBuffer.Concat(Enumerable.Range(0, 3 * count).Select(j => (ushort)(baseVertex + j))).ToArray();
        lod.Elements = lod.Elements.Append(new StaticMeshElement
        {
            Material = dash,
            EnableCollision = false,
            OldEnableCollision = false,
            bEnableShadowCasting = true,
            FirstIndex = firstIndex,
            NumTriangles = (uint)count,
            MinVertexIndex = (uint)baseVertex,
            MaxVertexIndex = (uint)(baseVertex + 3 * count - 1),
            MaterialIndex = lod.Elements.Length,
            Fragments = [new FragmentRange((int)firstIndex, count)],
        }).ToArray();
        var min = positions.Aggregate(Vector3.Min); var max = positions.Aggregate(Vector3.Max);
        mesh.Bounds = new BoxSphereBounds(new Box { Min = min, Max = max, IsValid = 1 });
    }

    // The fill, as the host does it: the placeholder section's triangles take the listed stock triangles' corners (taxi frame).
    // `parts` are our triangles in index order; the restyle section is the last `count` of them.
    internal static void Fill(List<(Vector3 A, Vector3 B, Vector3 C)> parts, int[] restyled, Vector3[] stockTaxi, uint[] indices)
    {
        int start = parts.Count - restyled.Length;
        for (int k = 0; k < restyled.Length; ++k)
        {
            int t = restyled[k];
            parts[start + k] = (stockTaxi[indices[t * 3]], stockTaxi[indices[t * 3 + 1]], stockTaxi[indices[t * 3 + 2]]);
        }
    }
}
