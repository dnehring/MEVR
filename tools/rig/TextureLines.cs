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
            ExportEntry tex;
            using (Profile.Stage("lines: find the normal map")) tex = NormalMap(meshExport.FileRef, mesh.Materials[section], cache);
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
                var readScope = Profile.Stage("lines: read the texture");
                var t2d = new LegendaryExplorerCore.Unreal.Classes.Texture2D(tex);
                var top = t2d.GetTopMip();
                w = top.width;
                h = top.height;
                byte[] raw = LegendaryExplorerCore.Unreal.Classes.Texture2D.GetTextureData(top, tex.Game);
                string format = t2d.TextureFormat;
                readScope.Dispose();
                if (BlockDecode.Handles(format))
                {
                    int lw = w, lh = h;
                    using (Profile.Stage("lines: decode")) px = BlockDecode.ToBgra(raw, ref w, ref h, format) ?? new byte[w * h * 4];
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
            var rasterScope = Profile.Stage("lines: the faces' texels");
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
            rasterScope.Dispose();
            var steepScope = Profile.Stage("lines: steep texels");
            // Which two channels hold the normal's x and y: the pair whose tilt is smallest over the arm's area (flat is most of it).
            float Tilt(int i, int cx, int cy)
            {
                float nx = px[i * 4 + cx] / 127.5f - 1f, ny = px[i * 4 + cy] / 127.5f - 1f;
                return MathF.Sqrt(nx * nx + ny * ny);
            }
            var inside = new List<int>();
            for (int i = 0; i < faceAt.Length; ++i)
            {
                if (faceAt[i] >= 0) inside.Add(i);
            }
            if (inside.Count == 0) continue;
            // Every `every`th texel of the area's tilt, sorted.
            float[] Sorted(int every, int cx, int cy)
            {
                var sample = new float[(inside.Count + every - 1) / every];
                for (int j = 0; j < sample.Length; ++j) sample[j] = Tilt(inside[j * every], cx, cy);
                Array.Sort(sample);
                return sample;
            }
            float Median(int cx, int cy)
            {
                var sample = Sorted(97, cx, cy);
                return sample[sample.Length / 2];
            }
            (int cx, int cy) = Median(2, 1) <= Median(0, 1) ? (2, 1) : (0, 1);
            // How steep counts: this texture's steepest tenth inside the arm (ME1's bevels are softer than ME2's), at least kSteepFloor.
            var tilts = Sorted(13, cx, cy);
            float steepAt = MathF.Max(kSteepFloor, MathF.Min(kSteep, tilts[(int)(tilts.Length * kSteepShare)]));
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
            steepScope.Dispose();
            // The image work below on the arm's own part of the texture only (2026-12-03: these passes over the whole texture were
            // most of a shell's time). The same result as the whole texture's: the part reaches 2r + 2 texels past every texel of the
            // arm (r the closing's radius) or the texture's edge, so everything the closing grows stays inside it and its border
            // texels stay off, as they are in the whole texture; the traces keep the whole texture's row order and are numbered in it.
            int radius = Math.Max(1, (int)MathF.Round(2 * scale));
            int margin = 2 * radius + 2;
            int px0 = w, py0 = h, px1 = -1, py1 = -1;
            foreach (int i in inside)
            {
                int x = i % w, y = i / w;
                px0 = Math.Min(px0, x); px1 = Math.Max(px1, x); py0 = Math.Min(py0, y); py1 = Math.Max(py1, y);
            }
            px0 = Math.Max(0, px0 - margin); py0 = Math.Max(0, py0 - margin);
            px1 = Math.Min(w - 1, px1 + margin); py1 = Math.Min(h - 1, py1 + margin);
            int cw = px1 - px0 + 1, ch = py1 - py0 + 1;
            var part = new bool[cw * ch];
            for (int y = 0; y < ch; ++y) Array.Copy(steep, (y + py0) * w + px0, part, y * cw, cw);
            using (Profile.Stage("lines: close")) Close(part, cw, ch, radius);  // a bevel broken by a scratch or a rivet is one line
            using (Profile.Stage("lines: remove specks")) RemoveSmall(part, cw, ch, (int)(kMinArea * scale * scale));
            using (Profile.Stage("lines: thin")) Thin(part, cw, ch);
            List<List<int>> traces;
            using (Profile.Stage("lines: trace"))
            {
                traces = Trace(part, cw, ch).Where(t => t.Count >= kMinLength * scale).ToList();
                foreach (var t in traces)
                {
                    for (int j = 0; j < t.Count; ++j) t[j] = (t[j] / cw + py0) * w + t[j] % cw + px0;
                }
            }
            var mapScope = Profile.Stage("lines: onto the surface");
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
            mapScope.Dispose();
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

    // A morphological closing: grown by `r` texels (a square), then shrunk by the same. The growth stamps each texel that is on onto
    // its square (the same as asking every texel whether one is on in its square, without searching the empty texture).
    static void Close(bool[] m, int w, int h, int r)
    {
        bool[] Stamp(bool[] src)
        {
            var dst = (bool[])src.Clone();
            for (int y = 0; y < h; ++y)
            {
                for (int x = 0; x < w; ++x)
                {
                    if (!src[y * w + x]) continue;
                    for (int yy = Math.Max(0, y - r); yy <= Math.Min(h - 1, y + r); ++yy)
                    {
                        Array.Fill(dst, true, yy * w + Math.Max(0, x - r), Math.Min(w - 1, x + r) - Math.Max(0, x - r) + 1);
                    }
                }
            }
            return dst;
        }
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
        var closed = Grow(Stamp(m), false);  // the shrinking looks only at the texels that are on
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

    // Zhang-Suen thinning to one-texel lines. A pass decides on the image as it was and drops after, so the order it visits texels
    // in changes nothing; and a texel a pass kept is kept by that pass again until one of its neighbours drops, so each pass looks
    // only at the texels whose neighbourhood changed since it last looked (2026-12-03: thick bevels took dozens of rounds over all).
    static void Thin(bool[] m, int w, int h)
    {
        var drop = new List<int>();
        var due = new[] { new List<int>(), new List<int>() };  // per pass, the texels it must look at
        var marked = new[] { new bool[m.Length], new bool[m.Length] };
        for (int y = 1; y < h - 1; ++y)
        {
            for (int x = 1; x < w - 1; ++x)
            {
                int i = y * w + x;
                if (!m[i]) continue;
                for (int p = 0; p < 2; ++p) { due[p].Add(i); marked[p][i] = true; }
            }
        }
        bool changed = true;
        while (changed)
        {
            changed = false;
            for (int pass = 0; pass < 2; ++pass)
            {
                drop.Clear();
                var look = due[pass];
                due[pass] = new List<int>();
                foreach (int i in look)
                {
                    marked[pass][i] = false;
                    if (!m[i]) continue;
                    bool p2 = m[i - w], p3 = m[i - w + 1], p4 = m[i + 1], p5 = m[i + w + 1], p6 = m[i + w], p7 = m[i + w - 1], p8 = m[i - 1], p9 = m[i - w - 1];
                    int b = (p2 ? 1 : 0) + (p3 ? 1 : 0) + (p4 ? 1 : 0) + (p5 ? 1 : 0) + (p6 ? 1 : 0) + (p7 ? 1 : 0) + (p8 ? 1 : 0) + (p9 ? 1 : 0);
                    if (b < 2 || b > 6) continue;
                    int a = (!p2 && p3 ? 1 : 0) + (!p3 && p4 ? 1 : 0) + (!p4 && p5 ? 1 : 0) + (!p5 && p6 ? 1 : 0) + (!p6 && p7 ? 1 : 0) +
                            (!p7 && p8 ? 1 : 0) + (!p8 && p9 ? 1 : 0) + (!p9 && p2 ? 1 : 0);
                    if (a != 1) continue;
                    if (pass == 0 ? (p2 && p4 && p6) || (p4 && p6 && p8) : (p2 && p4 && p8) || (p2 && p6 && p8)) continue;
                    drop.Add(i);
                }
                foreach (int i in drop) m[i] = false;
                if (drop.Count > 0) changed = true;
                foreach (int i in drop)
                {
                    int x = i % w, y = i / w;
                    for (int d = 0; d < 8; ++d)
                    {
                        int xx = x + DX[d], yy = y + DY[d];
                        if (xx < 1 || yy < 1 || xx >= w - 1 || yy >= h - 1) continue;  // the border is never thinned
                        int j = yy * w + xx;
                        if (!m[j]) continue;
                        for (int p = 0; p < 2; ++p)
                        {
                            if (!marked[p][j]) { marked[p][j] = true; due[p].Add(j); }
                        }
                    }
                }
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
        // The steps already walked: per texel a bit for each of its eight neighbours (the step marked at both ends).
        var usedDir = new byte[m.Length];
        int DirOf(int a, int b)
        {
            int dx = b % w - a % w, dy = b / w - a / w;
            for (int d = 0; d < 8; ++d) if (DX[d] == dx && DY[d] == dy) return d;
            return -1;
        }
        void Use(int a, int b)
        {
            int d = DirOf(a, b);
            usedDir[a] |= (byte)(1 << d);
            usedDir[b] |= (byte)(1 << ((d + 4) & 7));
        }
        var traces = new List<List<int>>();
        void Walk(int start, int next)
        {
            var path = new List<int> { start };
            int prev = start, at = next;
            Use(start, next);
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
                    if (m[j] && j != prev && (usedDir[at] & (1 << d)) == 0) { onward = j; break; }
                }
                if (onward < 0) break;
                Use(at, onward);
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
                    if (m[j] && (usedDir[i] & (1 << d)) == 0) Walk(i, j);
                }
            }
        }
        return traces;
    }
}
