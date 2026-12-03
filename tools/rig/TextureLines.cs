// SPDX-License-Identifier: GPL-3.0-only
// The plate lines an armour has only in its textures (research/106 section 10, stage 1b): most of ME1's and every ME2 armour
// checked model their forearm as smooth faces and draw the plates, their bevels and grooves in the normal map. Per material section
// of the arm: the normal map's steepness inside the arm's own texture area, thresholded, its specks removed, thinned to centre
// lines, traced into polylines, and each line point tied to the face it lies in (the face and its barycentric weights), so the line
// rides the posed surface. Uses Legendary Explorer's library (GPL-3.0). Everything it reads is the player's game data.
using System;
using System.Collections.Generic;
using System.Linq;
using System.Numerics;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Textures;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.Rig;

internal static class TextureLines
{
    public readonly record struct Sample(int Face, float B0, float B1);  // the face's corners a, b get B0, B1; c the rest

    public sealed class Result
    {
        public List<List<Sample>> Lines = new();
        public List<string> Notes = new();
    }

    const float kSteep = 0.35f;    // the normal's tilt (|xy|) that always counts as a bevel or a groove's wall ...
    const float kSteepFloor = 0.15f;  // ... the least that may (a texture's steepest tenth decides between them)
    const float kSteepShare = 0.90f;
    const int kBorder = 3;         // texels inside the arm's texture area (an island's padded edge isn't a plate line)
    const float kMinArea = 60f;    // texels at 2048 (scaled with the texture): smaller patches are rivets and fabric
    const float kMinLength = 25f;  // texels at 2048: shorter traces are noise
    const int kStep = 3;           // keep every third texel of a trace

    // The normal map of a material (its instance chain followed): the first texture parameter whose name holds "Norm".
    static ExportEntry NormalMap(IMEPackage package, int materialRef, PackageCache cache)
    {
        IEntry material = package.GetEntry(materialRef);
        for (int depth = 0; material != null && depth < 6; ++depth)
        {
            ExportEntry m = material as ExportEntry ?? (material is ImportEntry imp ? EntryImporter.ResolveImport(imp, cache) : null);
            if (m == null) return null;
            foreach (var p in m.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues") ?? new ArrayProperty<StructProperty>("TextureParameterValues"))
            {
                string name = p.GetProp<NameProperty>("ParameterName")?.Value.Instanced ?? "";
                var value = p.GetProp<ObjectProperty>("ParameterValue");
                if (value == null || value.Value == 0 || name.IndexOf("Norm", StringComparison.OrdinalIgnoreCase) < 0) continue;
                IEntry t = m.FileRef.GetEntry(value.Value);
                return t as ExportEntry ?? (t is ImportEntry ti ? EntryImporter.ResolveImport(ti, cache) : null);
            }
            material = m.ClassName == "MaterialInstanceConstant" && m.GetProperty<ObjectProperty>("Parent") is { } parent && parent.Value != 0
                ? m.FileRef.GetEntry(parent.Value)
                : null;
        }
        return null;
    }

    // Legendary Explorer's conversion, kept out of Find (never inlined): compiling it loads its image libraries, which only a
    // development build has.
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    static byte[] LexDecode(byte[] raw, ref int w, ref int h, string format) =>
        Image.convertRawToARGB(raw, ref w, ref h, Image.getPixelFormatType(format));

    // MEVR_RIG_DECODE_CHECK=1: BlockDecode's pixels against Legendary Explorer's for the same mip, the largest channel difference.
    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    static void DecodeCheck(string name, string format, byte[] raw, int w, int h, byte[] ours)
    {
        byte[] theirs = LexDecode(raw, ref w, ref h, format);
        int worst = 0, differ = 0;
        for (int i = 0; i < Math.Min(theirs.Length, ours.Length); ++i)
        {
            int d = Math.Abs(theirs[i] - ours[i]);
            worst = Math.Max(worst, d);
            differ += d != 0 ? 1 : 0;
        }
        Console.WriteLine($"decode check {name} {format} {w}x{h}: {(theirs.Length == ours.Length ? "" : "LENGTHS DIFFER, ")}largest difference {worst}, {differ} bytes differ");
    }

    // `faces`: the arm's faces (GPU vertex corners) with each one's index in the result's numbering.
    public static Result Find(ExportEntry meshExport, SkeletalMesh mesh, IReadOnlyList<(int a, int b, int c, int id)> faces, PackageCache cache)
    {
        var result = new Result();
        var lod = mesh.LODModels[0];
        var data = lod.VertexBufferGPUSkin.VertexData;
        // Each arm face's section, by its first index.
        var bySection = new Dictionary<int, List<(int a, int b, int c, int id)>>();
        var faceSection = new Dictionary<(int, int, int), int>();
        foreach (var s in lod.Sections)
        {
            for (int t = 0; t < s.NumTriangles; ++t)
            {
                int i0 = (int)s.BaseIndex + t * 3;
                faceSection[((int)lod.IndexBuffer[i0], (int)lod.IndexBuffer[i0 + 1], (int)lod.IndexBuffer[i0 + 2])] = s.MaterialIndex;
            }
        }
        foreach (var f in faces)
        {
            if (!faceSection.TryGetValue((f.a, f.b, f.c), out int section)) continue;
            if (!bySection.TryGetValue(section, out var list)) bySection[section] = list = new();
            list.Add(f);
        }
        foreach (var (section, list) in bySection)
        {
            if (section >= mesh.Materials.Length) continue;
            ExportEntry tex = NormalMap(meshExport.FileRef, mesh.Materials[section], cache);
            if (tex == null)
            {
                result.Notes.Add($"section {section}: no normal map");
                continue;
            }
            int w, h;
            byte[] px;
            try
            {
                // The top mip decoded to 32-bit pixels (B, G, R, A), as the PNG export does it (Texture2D.ToImage's conversion refused
                // these): by BlockDecode for the block formats (the players' build has no Legendary Explorer image code), else by
                // Legendary Explorer's conversion (a development build; the players' notes the section and goes on).
                var t2d = new LegendaryExplorerCore.Unreal.Classes.Texture2D(tex);
                var top = t2d.GetTopMip();
                w = top.width;
                h = top.height;
                byte[] raw = LegendaryExplorerCore.Unreal.Classes.Texture2D.GetTextureData(top, tex.Game);
                string format = t2d.TextureFormat;
                if (BlockDecode.Handles(format))
                {
                    int lw = w, lh = h;
                    px = BlockDecode.ToBgra(raw, ref w, ref h, format) ?? new byte[w * h * 4];
                    if (Environment.GetEnvironmentVariable("MEVR_RIG_DECODE_CHECK") == "1")
                    {
                        DecodeCheck(tex.InstancedFullPath, format, raw, lw, lh, px);
                    }
                }
                else
                {
                    px = LexDecode(raw, ref w, ref h, format);
                }
            }
            catch (Exception ex)
            {
                result.Notes.Add($"section {section}: {tex.InstancedFullPath}: {ex.GetType().Name}: {ex.Message}");
                continue;
            }
            float scale = w / 2048f;
            // The arm's texture area, each texel's face.
            var faceAt = new int[w * h];
            Array.Fill(faceAt, -1);
            for (int k = 0; k < list.Count; ++k)
            {
                var (a, b, c, _) = list[k];
                Vector2 A = Uv(data[a].UV, w, h), B = Uv(data[b].UV, w, h), C = Uv(data[c].UV, w, h);
                int x0 = Math.Max(0, (int)MathF.Floor(MathF.Min(A.X, MathF.Min(B.X, C.X)))), x1 = Math.Min(w - 1, (int)MathF.Ceiling(MathF.Max(A.X, MathF.Max(B.X, C.X))));
                int y0 = Math.Max(0, (int)MathF.Floor(MathF.Min(A.Y, MathF.Min(B.Y, C.Y)))), y1 = Math.Min(h - 1, (int)MathF.Ceiling(MathF.Max(A.Y, MathF.Max(B.Y, C.Y))));
                for (int y = y0; y <= y1; ++y)
                {
                    for (int x = x0; x <= x1; ++x)
                    {
                        var (u, v, ok) = Bary(new Vector2(x + 0.5f, y + 0.5f), A, B, C);
                        if (ok) faceAt[y * w + x] = k;
                    }
                }
            }
            // Which two channels hold the normal's x and y: the pair whose tilt is smallest over the arm's area (flat is most of it).
            float Tilt(int i, int cx, int cy)
            {
                float nx = px[i * 4 + cx] / 127.5f - 1f, ny = px[i * 4 + cy] / 127.5f - 1f;
                return MathF.Sqrt(nx * nx + ny * ny);
            }
            var inside = Enumerable.Range(0, w * h).Where(i => faceAt[i] >= 0).ToList();
            if (inside.Count == 0) continue;
            float Median(int cx, int cy)
            {
                var sample = inside.Where((_, j) => j % 97 == 0).Select(i => Tilt(i, cx, cy)).OrderBy(t => t).ToList();
                return sample[sample.Count / 2];
            }
            (int cx, int cy) = Median(2, 1) <= Median(0, 1) ? (2, 1) : (0, 1);
            // How steep counts: this texture's steepest tenth inside the arm (ME1's bevels are softer than ME2's), at least kSteepFloor.
            var tilts = inside.Where((_, j) => j % 13 == 0).Select(i => Tilt(i, cx, cy)).OrderBy(t => t).ToList();
            float steepAt = MathF.Max(kSteepFloor, MathF.Min(kSteep, tilts[(int)(tilts.Count * kSteepShare)]));
            // Steep texels deep enough inside the area.
            var steep = new bool[w * h];
            foreach (int i in inside)
            {
                int x = i % w, y = i / w;
                bool deep = true;
                for (int d = -kBorder; d <= kBorder && deep; d += kBorder)
                {
                    for (int e = -kBorder; e <= kBorder && deep; e += kBorder)
                    {
                        int xx = x + d, yy = y + e;
                        deep = xx >= 0 && yy >= 0 && xx < w && yy < h && faceAt[yy * w + xx] >= 0;
                    }
                }
                steep[i] = deep && Tilt(i, cx, cy) > steepAt;
            }
            Close(steep, w, h, Math.Max(1, (int)MathF.Round(2 * scale)));  // a bevel broken by a scratch or a rivet is one line
            RemoveSmall(steep, w, h, (int)(kMinArea * scale * scale));
            Thin(steep, w, h);
            var traces = Trace(steep, w, h).Where(t => t.Count >= kMinLength * scale).ToList();
            // MEVR_SHELL_DEBUG=<folder>: the traces in texels (x y x y ... a line) beside the texture's name, to lay over the picture.
            string debugDir = Environment.GetEnvironmentVariable("MEVR_SHELL_DEBUG");
            if (!string.IsNullOrEmpty(debugDir))
            {
                System.IO.Directory.CreateDirectory(debugDir);
                System.IO.File.WriteAllLines(System.IO.Path.Combine(debugDir, $"{meshExport.ObjectName.Instanced}-s{section}-{tex.ObjectName.Instanced}.lines.txt"),
                    traces.Select(t => string.Join(" ", t.Select(i => $"{i % w} {i / w}"))));
            }
            // Each trace onto the surface: a texel's face and weights; split where it leaves the faces or jumps across the arm.
            int kept = 0;
            foreach (var trace in traces)
            {
                var line = new List<Sample>();
                Vector3 last = default;
                for (int j = 0; j < trace.Count; j += kStep)
                {
                    int i = trace[j];
                    int k = faceAt[i];
                    if (k < 0)
                    {
                        Flush(result.Lines, ref line);
                        continue;
                    }
                    var (a, b, c, id) = list[k];
                    var (u, v, _) = Bary(new Vector2(i % w + 0.5f, i / w + 0.5f), Uv(data[a].UV, w, h), Uv(data[b].UV, w, h), Uv(data[c].UV, w, h));
                    var p = data[a].Position * u + data[b].Position * v + data[c].Position * (1f - u - v);
                    if (line.Count > 0 && Vector3.Distance(p, last) > 1.5f)  // 1.5 cm between kept texels: another island's texel
                    {
                        Flush(result.Lines, ref line);
                    }
                    line.Add(new Sample(id, u, v));
                    last = p;
                }
                Flush(result.Lines, ref line);
                ++kept;
            }
            result.Notes.Add($"section {section}: {tex.ObjectName.Instanced} {w}x{h}, channels ({cx},{cy}), {inside.Count} texels of arm, steep from {steepAt:0.00}, {traces.Count} traces");
        }
        return result;
    }

    static void Flush(List<List<Sample>> lines, ref List<Sample> line)
    {
        if (line.Count >= 2) lines.Add(line);
        line = new List<Sample>();
    }

    static Vector2 Uv(LegendaryExplorerCore.Unreal.BinaryConverters.Vector2DHalf uv, int w, int h) => new((float)uv.X * w, (float)uv.Y * h);

    // Barycentric weights of `p` for corners a and b (c the rest), and whether it's inside.
    static (float u, float v, bool inside) Bary(Vector2 p, Vector2 a, Vector2 b, Vector2 c)
    {
        Vector2 v0 = a - c, v1 = b - c, v2 = p - c;
        float det = v0.X * v1.Y - v1.X * v0.Y;
        if (MathF.Abs(det) < 1e-9f) return (0f, 0f, false);
        float u = (v2.X * v1.Y - v1.X * v2.Y) / det;
        float v = (v0.X * v2.Y - v2.X * v0.Y) / det;
        return (u, v, u >= -1e-4f && v >= -1e-4f && u + v <= 1f + 1e-4f);
    }

    static readonly int[] DX = { 1, 1, 0, -1, -1, -1, 0, 1 };
    static readonly int[] DY = { 0, 1, 1, 1, 0, -1, -1, -1 };

    // A morphological closing: grown by `r` texels (a square), then shrunk by the same.
    static void Close(bool[] m, int w, int h, int r)
    {
        bool[] Grow(bool[] src, bool value)
        {
            var dst = (bool[])src.Clone();
            for (int y = 0; y < h; ++y)
            {
                for (int x = 0; x < w; ++x)
                {
                    if (src[y * w + x] == value) continue;
                    for (int dy = -r; dy <= r; ++dy)
                    {
                        int yy = y + dy;
                        if (yy < 0 || yy >= h) continue;
                        for (int dx = -r; dx <= r; ++dx)
                        {
                            int xx = x + dx;
                            if (xx >= 0 && xx < w && src[yy * w + xx] == value) { dst[y * w + x] = value; dy = r + 1; break; }
                        }
                    }
                }
            }
            return dst;
        }
        var closed = Grow(Grow(m, true), false);
        Array.Copy(closed, m, m.Length);
    }

    static void RemoveSmall(bool[] m, int w, int h, int minArea)
    {
        var seen = new bool[m.Length];
        var stack = new Stack<int>();
        var part = new List<int>();
        for (int s = 0; s < m.Length; ++s)
        {
            if (!m[s] || seen[s]) continue;
            part.Clear();
            stack.Push(s);
            seen[s] = true;
            while (stack.Count > 0)
            {
                int i = stack.Pop();
                part.Add(i);
                int x = i % w, y = i / w;
                for (int d = 0; d < 8; ++d)
                {
                    int xx = x + DX[d], yy = y + DY[d];
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    int j = yy * w + xx;
                    if (m[j] && !seen[j]) { seen[j] = true; stack.Push(j); }
                }
            }
            if (part.Count < minArea) foreach (int i in part) m[i] = false;
        }
    }

    // Zhang-Suen thinning to one-texel lines.
    static void Thin(bool[] m, int w, int h)
    {
        var drop = new List<int>();
        bool changed = true;
        while (changed)
        {
            changed = false;
            for (int pass = 0; pass < 2; ++pass)
            {
                drop.Clear();
                for (int y = 1; y < h - 1; ++y)
                {
                    for (int x = 1; x < w - 1; ++x)
                    {
                        int i = y * w + x;
                        if (!m[i]) continue;
                        bool p2 = m[i - w], p3 = m[i - w + 1], p4 = m[i + 1], p5 = m[i + w + 1], p6 = m[i + w], p7 = m[i + w - 1], p8 = m[i - 1], p9 = m[i - w - 1];
                        int b = (p2 ? 1 : 0) + (p3 ? 1 : 0) + (p4 ? 1 : 0) + (p5 ? 1 : 0) + (p6 ? 1 : 0) + (p7 ? 1 : 0) + (p8 ? 1 : 0) + (p9 ? 1 : 0);
                        if (b < 2 || b > 6) continue;
                        bool[] ring = { p2, p3, p4, p5, p6, p7, p8, p9, p2 };
                        int a = 0;
                        for (int k = 0; k < 8; ++k) if (!ring[k] && ring[k + 1]) ++a;
                        if (a != 1) continue;
                        if (pass == 0 ? (p2 && p4 && p6) || (p4 && p6 && p8) : (p2 && p4 && p8) || (p2 && p6 && p8)) continue;
                        drop.Add(i);
                    }
                }
                foreach (int i in drop) m[i] = false;
                changed |= drop.Count > 0;
            }
        }
    }

    // The thinned lines as texel paths, from their ends and junctions (then closed loops).
    static List<List<int>> Trace(bool[] m, int w, int h)
    {
        int Degree(int i)
        {
            int x = i % w, y = i / w, n = 0;
            for (int d = 0; d < 8; ++d)
            {
                int xx = x + DX[d], yy = y + DY[d];
                if (xx >= 0 && yy >= 0 && xx < w && yy < h && m[yy * w + xx]) ++n;
            }
            return n;
        }
        var used = new HashSet<long>();
        long Key(int a, int b) => a < b ? ((long)a << 32) | (uint)b : ((long)b << 32) | (uint)a;
        var traces = new List<List<int>>();
        void Walk(int start, int next)
        {
            var path = new List<int> { start };
            int prev = start, at = next;
            used.Add(Key(start, next));
            while (true)
            {
                path.Add(at);
                if (Degree(at) != 2) break;
                int onward = -1;
                int x = at % w, y = at / w;
                for (int d = 0; d < 8; ++d)
                {
                    int xx = x + DX[d], yy = y + DY[d];
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    int j = yy * w + xx;
                    if (m[j] && j != prev && !used.Contains(Key(at, j))) { onward = j; break; }
                }
                if (onward < 0) break;
                used.Add(Key(at, onward));
                prev = at;
                at = onward;
            }
            traces.Add(path);
        }
        for (int round = 0; round < 2; ++round)
        {
            for (int i = 0; i < m.Length; ++i)
            {
                if (!m[i] || (round == 0 && Degree(i) == 2)) continue;
                int x = i % w, y = i / w;
                for (int d = 0; d < 8; ++d)
                {
                    int xx = x + DX[d], yy = y + DY[d];
                    if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                    int j = yy * w + xx;
                    if (m[j] && !used.Contains(Key(i, j))) Walk(i, j);
                }
            }
        }
        return traces;
    }
}
