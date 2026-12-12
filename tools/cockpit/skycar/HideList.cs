// SPDX-License-Identifier: GPL-3.0-only
// Which triangles of the player's cutscene car v022 took away (research/130 step 3, route C): every triangle of the stock
// CIN_VEH_FlyingCar_World's LOD 0 is put where the lab's cabin sat in the taxi (turned half a circle, the fitted offset) and
// looked for among the built cabin's triangles (MEVR_Skycar_Taxi); one with no triangle on the same three corners was
// deleted, cut or reshaped. They are grouped into connected pieces with their extent, so a piece can be judged (a deleted
// surround, or the door trim v022 smoothed, which stays the game's).
//
//   mevr-skycar hide-list <built chase .pcc> <stock chase .pcc> [out.json] [tolerance] [pieces out.inc]
//
// Pieces are the gone triangles' (from 0) and the restyled ones' (kept in shape, given our material: from 100); a
// "box:x0/x1/y0/y1/z0/z1" among the pieces adds every stock triangle with its centre in that box (taxi frame, units).
// "near:<units>@<our parts .pcc>" keeps of the picked triangles only those our parts stand in for: its three corners and its
// centre within that distance of our MEVR_Skycab_Parts (research/130 5e: a triangle v022 deleted that our parts don't reach
// stays the game's, or hiding it opens a hole to the street).
//
// The tolerance is in units (0.1 default; the lab's glTF round trip moved corners by up to a few millimetres: 0.5 is the
// one research/130 5c uses). With pieces ("1,2,3,4") and an .inc, the chosen pieces' triangles go into a C++ table of ranges
// for game/SkycarHide (src/game/SkycarHideTable.inc). A last argument, a path, writes the stock mesh as an OBJ with the hidden
// triangles in their own group: a local check of the result (game data: scratch only, never committed).
//
// The json holds only triangle numbers (their place in the stock mesh's index buffer, over 3) and per-piece extents: numbers of
// ours, no positions or indices of the game's.

using System.Numerics;
using System.Text.Json;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal.BinaryConverters;

internal static class HideList
{
    private const string Built = "MEVR_Skycar_Taxi";   // the cabin pass 1 builds (the near-field export, every later pass on it)
    private const string Stock = "biog_apl_veh_ambient01_l.AsariCinematic.CIN_VEH_FlyingCar_World";
    private static readonly Vector3 Offset = new(-6.448f, -26.049f, 62.744f);   // research/130 section 5a
    private static float Tolerance = 0.1f;   // units; the 4th argument sets it

    public static int Run(string builtPath, string stockPath, string? output, string? tolerance = null, string? chosen = null, string? table = null,
        string? check = null)
    {
        if (tolerance != null) Tolerance = float.Parse(tolerance, System.Globalization.CultureInfo.InvariantCulture);
        using var builtPackage = MEPackageHandler.OpenMEPackage(builtPath, forceLoadFromDisk: true);
        using var stockPackage = MEPackageHandler.OpenMEPackage(stockPath, forceLoadFromDisk: true);
        var built = ObjectBinary.From<SkeletalMesh>(builtPackage.FindExport(Built) ?? throw new InvalidDataException(Built)).LODModels[0];
        var stock = ObjectBinary.From<SkeletalMesh>(stockPackage.FindExport(Stock) ?? throw new InvalidDataException(Stock)).LODModels[0];

        // The built mesh's positions, merged within the tolerance, on a grid for the nearest search.
        var bp = built.VertexBufferGPUSkin.VertexData.Select(v => v.Position).ToArray();
        var ids = new int[bp.Length];
        var grid = new Dictionary<(int, int, int), List<(Vector3 P, int Id)>>();
        (int, int, int) Cell(Vector3 p) => ((int)MathF.Floor(p.X), (int)MathF.Floor(p.Y), (int)MathF.Floor(p.Z));
        int? Find(Vector3 p)
        {
            var (cx, cy, cz) = Cell(p);
            int? best = null; float bestD = Tolerance * Tolerance;
            for (int x = cx - 1; x <= cx + 1; ++x)
                for (int y = cy - 1; y <= cy + 1; ++y)
                    for (int z = cz - 1; z <= cz + 1; ++z)
                        if (grid.TryGetValue((x, y, z), out var list))
                            foreach (var (q, id) in list)
                            {
                                float d = Vector3.DistanceSquared(p, q);
                                if (d <= bestD) { bestD = d; best = id; }
                            }
            return best;
        }
        int next = 0;
        for (int i = 0; i < bp.Length; ++i)
        {
            int? id = Find(bp[i]);
            if (id is null)
            {
                id = next++;
                var key = Cell(bp[i]);
                if (!grid.TryGetValue(key, out var list)) grid[key] = list = new();
                list.Add((bp[i], id.Value));
            }
            ids[i] = id.Value;
        }
        // Each built triangle with the material of its section: a stock triangle found on one of ours was kept in shape but
        // given our material (restyled: the centre console's pedestal, research/130 5c).
        var triangles = new Dictionary<(int, int, int), string>();
        var builtMesh = ObjectBinary.From<SkeletalMesh>(builtPackage.FindExport(Built)!);
        var sectionOf = new string[built.IndexBuffer.Length / 3];
        foreach (var section in built.Sections)
        {
            int m = builtMesh.Materials[section.MaterialIndex];
            string name = m == 0 ? "none" : builtPackage.GetEntry(m).ObjectName.Instanced;
            for (int t = 0; t < section.NumTriangles; ++t) sectionOf[(int)section.BaseIndex / 3 + t] = name;
        }
        static (int, int, int) Sorted(int a, int b, int c)
        {
            if (a > b) (a, b) = (b, a);
            if (b > c) (b, c) = (c, b);
            if (a > b) (a, b) = (b, a);
            return (a, b, c);
        }
        for (int i = 0; i + 2 < built.IndexBuffer.Length; i += 3)
            triangles.TryAdd(Sorted(ids[built.IndexBuffer[i]], ids[built.IndexBuffer[i + 1]], ids[built.IndexBuffer[i + 2]]), sectionOf[i / 3] ?? "none");

        // The stock triangles, placed as the lab's cabin.
        var sp = stock.VertexBufferGPUSkin.VertexData.Select(v => new Vector3(-v.Position.X, -v.Position.Y, v.Position.Z) + Offset).ToArray();
        var gone = new List<int>();
        var restyled = new Dictionary<int, string>();
        var perSection = new int[stock.Sections.Length];
        var totalPerSection = new int[stock.Sections.Length];
        for (int s = 0; s < stock.Sections.Length; ++s)
        {
            var section = stock.Sections[s];
            for (int t = 0; t < section.NumTriangles; ++t)
            {
                int at = (int)section.BaseIndex + t * 3;
                totalPerSection[s]++;
                var a = Find(sp[stock.IndexBuffer[at]]);
                var b = Find(sp[stock.IndexBuffer[at + 1]]);
                var c = Find(sp[stock.IndexBuffer[at + 2]]);
                if (a is null || b is null || c is null || !triangles.TryGetValue(Sorted(a.Value, b.Value, c.Value), out var material))
                {
                    gone.Add(at / 3);
                    perSection[s]++;
                }
                else if (material.StartsWith("MEVR_", StringComparison.Ordinal))
                {
                    restyled[at / 3] = material;
                }
            }
        }
        Console.WriteLine($"built {built.IndexBuffer.Length / 3} triangles; stock {stock.IndexBuffer.Length / 3}: " +
            string.Join(", ", Enumerable.Range(0, perSection.Length).Select(s => $"section {s} {perSection[s]} of {totalPerSection[s]} gone")));

        // Connected pieces (sharing a corner position): the gone triangles' numbered from 0, the restyled ones' from 100.
        (int[] Triangles, Vector3 Min, Vector3 Max, string Kind)[] Group(IEnumerable<int> list, Func<int, string> kind)
        {
            var parent = list.ToDictionary(t => t, t => t);
            int Root(int t) { while (parent[t] != t) t = parent[t] = parent[parent[t]]; return t; }
            var byCorner = new Dictionary<(int, int, int), int>();
            foreach (int t in parent.Keys.ToArray())
                for (int k = 0; k < 3; ++k)
                {
                    var p = sp[stock.IndexBuffer[t * 3 + k]];
                    var key = ((int)MathF.Round(p.X * 20), (int)MathF.Round(p.Y * 20), (int)MathF.Round(p.Z * 20));
                    if (byCorner.TryGetValue(key, out int other)) parent[Root(t)] = Root(other); else byCorner[key] = t;
                }
            return parent.Keys.GroupBy(Root).Select(g =>
            {
                var corners = g.SelectMany(t => Enumerable.Range(0, 3).Select(k => sp[stock.IndexBuffer[t * 3 + k]])).ToArray();
                var min = corners.Aggregate(Vector3.Min); var max = corners.Aggregate(Vector3.Max);
                return (Triangles: g.OrderBy(t => t).ToArray(), Min: min, Max: max,
                    Kind: string.Join("+", g.Select(kind).Distinct().OrderBy(x => x)));
            }).OrderByDescending(p => p.Triangles.Length).ToArray();
        }
        var gonePieces = Group(gone, _ => "gone");
        var restyledPieces = Group(restyled.Keys, t => restyled[t]);
        var pieces = new Dictionary<int, (int[] Triangles, Vector3 Min, Vector3 Max, string Kind)>();
        for (int i = 0; i < gonePieces.Length; ++i) pieces[i] = gonePieces[i];
        for (int i = 0; i < restyledPieces.Length; ++i) pieces[100 + i] = restyledPieces[i];
        foreach (var (i, p) in pieces)
        {
            if (i < 40 || (i >= 100 && i < 140) || p.Triangles.Length >= 20)
                Console.WriteLine($"  piece {i} ({p.Kind}): {p.Triangles.Length} triangles, x {p.Min.X:F0}..{p.Max.X:F0}, y {p.Min.Y:F0}..{p.Max.Y:F0}, z {p.Min.Z:F0}..{p.Max.Z:F0}");
        }
        Console.WriteLine($"{gone.Count} triangles gone in {gonePieces.Length} pieces; {restyled.Count} restyled in {restyledPieces.Length} pieces");
        if (output != null)
        {
            var json = pieces.Select(kv => new Dictionary<string, object>
            {
                ["piece"] = kv.Key,
                ["kind"] = kv.Value.Kind,
                ["min"] = new[] { kv.Value.Min.X, kv.Value.Min.Y, kv.Value.Min.Z },
                ["max"] = new[] { kv.Value.Max.X, kv.Value.Max.Y, kv.Value.Max.Z },
                ["triangles"] = kv.Value.Triangles,
            });
            File.WriteAllText(output, JsonSerializer.Serialize(new { mesh = Stock, frame = "taxi component space", pieces = json }));
        }
        if (chosen != null && table != null)
        {
            // Pieces by number, and boxes ("box:x0/x1/y0/y1/z0/z1", taxi frame, units): every stock triangle whose centre lies in
            // the box, kept or not (the centre console's pedestal, which v022 kept and restyled: research/130 5c).
            var tokens = chosen.Split(',');
            string? nearToken = tokens.SingleOrDefault(t => t.StartsWith("near:", StringComparison.Ordinal));
            tokens = tokens.Where(t => t != nearToken).ToArray();
            var pick = tokens.Where(t => !t.StartsWith("box:", StringComparison.Ordinal)).Select(int.Parse).ToHashSet();
            var inBoxes = new List<int>();
            foreach (var token in tokens.Where(t => t.StartsWith("box:", StringComparison.Ordinal)))
            {
                var b = token[4..].Split('/').Select(v => float.Parse(v, System.Globalization.CultureInfo.InvariantCulture)).ToArray();
                int before = inBoxes.Count;
                for (int t = 0; t < stock.IndexBuffer.Length / 3; ++t)
                {
                    var c = (sp[stock.IndexBuffer[t * 3]] + sp[stock.IndexBuffer[t * 3 + 1]] + sp[stock.IndexBuffer[t * 3 + 2]]) / 3;
                    if (c.X >= b[0] && c.X <= b[1] && c.Y >= b[2] && c.Y <= b[3] && c.Z >= b[4] && c.Z <= b[5]) inBoxes.Add(t);
                }
                Console.WriteLine($"  {token}: {inBoxes.Count - before} triangles");
            }
            var hidden = pieces.Where(kv => pick.Contains(kv.Key)).SelectMany(kv => kv.Value.Triangles).Concat(inBoxes).Distinct().OrderBy(t => t).ToArray();
            string described = chosen;
            if (nearToken != null)
            {
                var spec = nearToken[5..];
                int split = spec.IndexOf('@');
                float reach = float.Parse(spec[..split], System.Globalization.CultureInfo.InvariantCulture);
                string partsPath = spec[(split + 1)..];
                var ours = OurTriangles(partsPath);
                var kept = hidden.Where(t =>
                {
                    var a = sp[stock.IndexBuffer[t * 3]]; var b = sp[stock.IndexBuffer[t * 3 + 1]]; var c = sp[stock.IndexBuffer[t * 3 + 2]];
                    return new[] { a, b, c, (a + b + c) / 3 }.Any(p => Nearest(ours, p, reach) > reach);
                }).ToHashSet();
                Console.WriteLine($"  {nearToken[..(5 + split)]}: {kept.Count} of {hidden.Length} picked triangles are not ours to stand in for (kept)");
                hidden = hidden.Where(t => !kept.Contains(t)).ToArray();
                // The leak check (research/130 5f): no head in any seat may see out through what the table hides. A table that
                // opens a hole is not written: the fix is in our parts (they must reach the game's faces round the hidden ones:
                // the dash's skirt, export_taxi.py), not in keeping game faces, which draw the game's dash over ours.
                var (lsp, lindices, lglass) = LeakCheck.LoadStock(stockPackage);
                int opened = LeakCheck.Cast(lsp, lindices, lglass, hidden.ToHashSet(), LeakCheck.LoadParts(partsPath), null, print: false, out var through);
                if (opened > 0)
                {
                    Console.WriteLine($"FAIL: {opened} rays from the seats see out through {through.Count} hidden triangles " +
                        $"({string.Join(", ", through.Order())}); no table written (`mevr-skycar leak-check` shows where)");
                    return 1;
                }
                Console.WriteLine("  leak check: no hole the game's car does not have");
                // The table names the package by its file name only (no local path in a committed file).
                described = chosen.Replace(partsPath, Path.GetFileName(partsPath), StringComparison.Ordinal);
            }
            var ranges = new List<(int First, int Count)>();
            foreach (int t in hidden)
                if (ranges.Count > 0 && ranges[^1].First + ranges[^1].Count == t) ranges[^1] = (ranges[^1].First, ranges[^1].Count + 1);
                else ranges.Add((t, 1));
            // The engine's index buffer as it is created (game/SkycarHide finds it by its size and this hash, plugin/IndexEdit):
            // 16-bit indices while every index fits, FNV-1a 64 over their little-endian bytes. Identifiers only.
            uint[] indices = stock.IndexBuffer.Select(i => Convert.ToUInt32(i)).ToArray();
            ulong hash = IndexHash(indices, out int indexSize);
            var lines = new List<string>
            {
                "// SPDX-License-Identifier: MIT",
                "// Generated by `mevr-skycar hide-list` (tools/cockpit/skycar/HideList.cs): do not edit. The triangles of the player's",
                $"// {Stock} (LOD 0, in index-buffer order) that our parts replace: pieces {described} at",
                $"// tolerance {Tolerance.ToString(System.Globalization.CultureInfo.InvariantCulture)}, {hidden.Length} triangles of {stock.IndexBuffer.Length / 3}. {{first triangle, count}}.",
                $"constexpr std::uint32_t kMeshTriangles = {stock.IndexBuffer.Length / 3};",
                $"constexpr std::uint32_t kIndexSize = {indexSize};",
                $"constexpr std::uint64_t kIndexHash = 0x{hash:X16}ull;  // FNV-1a 64 of the index buffer's bytes as created",
                "constexpr HideRange kHideRanges[] = {",
            };
            lines.AddRange(ranges.Select(r => $"    {{{r.First}, {r.Count}}},"));
            lines.Add("};");
            File.WriteAllText(table, string.Join("\r\n", lines) + "\r\n");
            Console.WriteLine($"wrote {table}: {hidden.Length} triangles in {ranges.Count} ranges");
            if (check != null)
            {
                // A local check, never committed or shipped (the game's geometry): the stock mesh in the taxi frame as an OBJ,
                // the kept triangles in group "kept" and the hidden ones in "hidden", to render the result as the game draws it.
                // UE3's front faces wind clockwise: reverse the faces before rendering with Blender's back-face culling.
                var set = hidden.ToHashSet();
                var obj = new System.Text.StringBuilder();
                foreach (var p in sp) obj.Append(System.FormattableString.Invariant($"v {p.X} {p.Y} {p.Z}\n"));
                foreach (var group in new[] { "kept", "hidden" })
                {
                    obj.Append($"g {group}\n");
                    for (int t = 0; t < stock.IndexBuffer.Length / 3; ++t)
                        if (set.Contains(t) == (group == "hidden"))
                            obj.Append($"f {stock.IndexBuffer[t * 3] + 1} {stock.IndexBuffer[t * 3 + 1] + 1} {stock.IndexBuffer[t * 3 + 2] + 1}\n");
                }
                File.WriteAllText(check, obj.ToString());
                Console.WriteLine($"wrote {check} (local check only)");
            }
        }
        return 0;
    }

    internal static ulong Fnv(ReadOnlySpan<byte> bytes)
    {
        ulong hash = 14695981039346656037UL;
        foreach (byte x in bytes) { hash ^= x; hash *= 1099511628211UL; }
        return hash;
    }

    // The engine's index buffer as it is created: 16-bit indices while every index fits, FNV-1a 64 over their little-endian bytes.
    internal static ulong IndexHash(uint[] indices, out int indexSize)
    {
        indexSize = indices.Max() < 65536 ? 2 : 4;
        ulong hash = 14695981039346656037UL;
        foreach (uint index in indices)
            for (int b = 0; b < indexSize; ++b)
            {
                hash ^= (index >> (8 * b)) & 0xFF;
                hash *= 1099511628211UL;
            }
        return hash;
    }

    // Our parts' triangles as the package holds them: taxi component space, units (`mevr-skycar parts-build`, research/130 5b).
    private static (Vector3 A, Vector3 B, Vector3 C, Vector3 Min, Vector3 Max)[] OurTriangles(string partsPath)
    {
        using var pcc = MEPackageHandler.OpenMEPackage(partsPath, forceLoadFromDisk: true);
        var export = pcc.Exports.FirstOrDefault(e => e.ClassName == "StaticMesh" && e.ObjectName.Name == "MEVR_Skycab_Parts")
            ?? throw new InvalidDataException("No MEVR_Skycab_Parts in " + partsPath);
        var lod = ObjectBinary.From<StaticMesh>(export).LODModels[0];
        var v = lod.PositionVertexBuffer.VertexData;
        return Enumerable.Range(0, lod.IndexBuffer.Length / 3 - Restyle.SectionTriangles(lod)).Select(t =>   // not the restyle placeholders
        {
            var a = v[lod.IndexBuffer[t * 3]]; var b = v[lod.IndexBuffer[t * 3 + 1]]; var c = v[lod.IndexBuffer[t * 3 + 2]];
            return (a, b, c, Vector3.Min(a, Vector3.Min(b, c)), Vector3.Max(a, Vector3.Max(b, c)));
        }).ToArray();
    }

    // The distance from p to the nearest of our triangles, or more than reach when none is within it.
    private static float Nearest((Vector3 A, Vector3 B, Vector3 C, Vector3 Min, Vector3 Max)[] ours, Vector3 p, float reach)
    {
        float best = float.MaxValue;
        foreach (var (a, b, c, min, max) in ours)
        {
            var outside = Vector3.Max(Vector3.Max(min - p, p - max), Vector3.Zero);
            if (outside.Length() > Math.Min(best, reach)) continue;
            best = Math.Min(best, Vector3.Distance(p, ClosestOnTriangle(p, a, b, c)));
        }
        return best;
    }

    // Ericson, Real-Time Collision Detection 5.1.5: the point of triangle abc closest to p.
    private static Vector3 ClosestOnTriangle(Vector3 p, Vector3 a, Vector3 b, Vector3 c)
    {
        Vector3 ab = b - a, ac = c - a, ap = p - a;
        float d1 = Vector3.Dot(ab, ap), d2 = Vector3.Dot(ac, ap);
        if (d1 <= 0 && d2 <= 0) return a;
        Vector3 bp = p - b;
        float d3 = Vector3.Dot(ab, bp), d4 = Vector3.Dot(ac, bp);
        if (d3 >= 0 && d4 <= d3) return b;
        float vc = d1 * d4 - d3 * d2;
        if (vc <= 0 && d1 >= 0 && d3 <= 0) return a + ab * (d1 / (d1 - d3));
        Vector3 cp = p - c;
        float d5 = Vector3.Dot(ab, cp), d6 = Vector3.Dot(ac, cp);
        if (d6 >= 0 && d5 <= d6) return c;
        float vb = d5 * d2 - d1 * d6;
        if (vb <= 0 && d2 >= 0 && d6 <= 0) return a + ac * (d2 / (d2 - d6));
        float va = d3 * d6 - d5 * d4;
        if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
        float denom = 1 / (va + vb + vc);
        return a + ab * (vb * denom) + ac * (vc * denom);
    }
}
