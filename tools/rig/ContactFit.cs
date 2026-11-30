// SPDX-License-Identifier: GPL-3.0-only
// Tier A of research/104 (hand collision): capsules fitted just under a character mesh's skin, each carried by the bone its
// vertices follow, from the player's own game files (Legendary Explorer's library, GPL-3.0). The result is the player's game
// data's: local, never committed or shipped.
//
// The fit, per mesh (LOD 0):
//  1. Each vertex's carrier is its heaviest bone through the chunk's bone map, folded: fingers to the wrist, toes to the ankle,
//     twist bones to their parent, everything under the head bone to the head (a fixed mitt, foot and skull: the hand's own
//     fingers are another matter). Soft-tissue bones (Breast, Glute, Butt, Belly) carry their own vertices.
//  2. The surface is a point cloud (vertices, edge midpoints, triangle centres: about 4 mm). At a vertex the LARGEST SPHERE
//     TANGENT TO THE SKIN THERE THAT HOLDS NO POINT OF THE MESH is the minimum, over the points u more than 1.5 cm away, of
//     |d|^2 / (-2 n.d) (d = u - v, n the outward normal) and the radius cap: the medial ball, exact for a cylinder and a sphere.
//     Not outside the model by construction, so a hand never stops in the air.
//  3. The ball must belong to its carrier (at least `Owned` of the points near its centre follow that carrier), else it is
//     shrunk (still tangent) or dropped: a ball under the armpit moves with the chest, not with the arm.
//  4. Largest first, a ball is kept when its vertex is not yet covered; a kept ball covers the carrier's vertices within `Cover`
//     of its surface. Every vertex ends covered, or has no ball of at least `MinRadius`.
//  5. Balls of one carrier that lie on a line with radii within 12% merge into one capsule when the capsule still holds no
//     point of the mesh.
// The shapes are written in each bone's own bind frame (so the game needs no bind step) as JSON for the bench and, later, as
// the binary the mod reads.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Numerics;
using System.Text;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.Rig;

internal static class ContactFit
{
    public readonly record struct Shape(int Bone, Vector3 A, Vector3 B, float Radius);  // component space, the mesh's bind pose

    public sealed class Options
    {
        public float MaxRadius = 14f;   // cm
        public float MinRadius = 1.5f;
        public float Cover = 1.5f;      // a vertex is covered within this of a shape's surface (1.0: 1.5 times the shapes, sink 95th percentile 1.5 cm)
        public float Owned = 0.6f;      // share of the points near a ball's centre that must follow its carrier
        public float Near = 2.5f;       // points closer than this to the tangent vertex don't bound the ball (the skin's own noise)
        public float Smooth = 1.5f;     // a vertex's normal averages those of the vertices within this (cm): the skin's noise out
        public int MaxCandidates = 6000;
        public float MaxSize = 1200f;   // cm: a mesh larger than this in any direction is a ship or a set piece, not fitted
        public float MergeTol = 0.25f;  // balls merge into one capsule when their radii differ by at most this share
        public bool Merge = true;
        public bool Parity = false;
    }

    // A uniform grid over points (CSR layout).
    sealed class Grid
    {
        readonly Vector3 min;
        readonly float cell;
        readonly int nx, ny, nz;
        readonly int[] start;
        readonly int[] items;

        public Grid(Vector3[] points, float cellSize)
        {
            var lo = new Vector3(float.MaxValue);
            var hi = new Vector3(float.MinValue);
            foreach (var p in points) { lo = Vector3.Min(lo, p); hi = Vector3.Max(hi, p); }
            cell = cellSize;
            while (true)
            {
                nx = (int)((hi.X - lo.X) / cell) + 1; ny = (int)((hi.Y - lo.Y) / cell) + 1; nz = (int)((hi.Z - lo.Z) / cell) + 1;
                if ((long)nx * ny * nz <= 3_000_000) break;
                cell *= 1.5f;
            }
            min = lo;
            start = new int[nx * ny * nz + 1];
            var which = new int[points.Length];
            for (int i = 0; i < points.Length; ++i) { which[i] = Index(points[i]); ++start[which[i] + 1]; }
            for (int i = 0; i < nx * ny * nz; ++i) start[i + 1] += start[i];
            items = new int[points.Length];
            var fill = new int[nx * ny * nz];
            for (int i = 0; i < points.Length; ++i) items[start[which[i]] + fill[which[i]]++] = i;
        }

        int Index(Vector3 p)
        {
            int x = Math.Clamp((int)((p.X - min.X) / cell), 0, nx - 1);
            int y = Math.Clamp((int)((p.Y - min.Y) / cell), 0, ny - 1);
            int z = Math.Clamp((int)((p.Z - min.Z) / cell), 0, nz - 1);
            return (z * ny + y) * nx + x;
        }

        // The cell range covering a ball of `reach` round `c`.
        public void Range(Vector3 c, float reach, out int x0, out int x1, out int y0, out int y1, out int z0, out int z1)
        {
            x0 = Math.Clamp((int)MathF.Floor((c.X - reach - min.X) / cell), 0, nx - 1);
            x1 = Math.Clamp((int)MathF.Floor((c.X + reach - min.X) / cell), 0, nx - 1);
            y0 = Math.Clamp((int)MathF.Floor((c.Y - reach - min.Y) / cell), 0, ny - 1);
            y1 = Math.Clamp((int)MathF.Floor((c.Y + reach - min.Y) / cell), 0, ny - 1);
            z0 = Math.Clamp((int)MathF.Floor((c.Z - reach - min.Z) / cell), 0, nz - 1);
            z1 = Math.Clamp((int)MathF.Floor((c.Z + reach - min.Z) / cell), 0, nz - 1);
        }

        public ReadOnlySpan<int> Cell(int x, int y, int z)
        {
            int i = (z * ny + y) * nx + x;
            return new ReadOnlySpan<int>(items, start[i], start[i + 1] - start[i]);
        }
    }

    // A bone that only moves a finer part of a bigger one: its vertices belong to the part.
    static bool Minor(string lower) =>
        lower.Contains("finger") || lower.Contains("thumb") || lower.Contains("toe") || lower.Contains("twist") ||
        lower.StartsWith("index") || lower.StartsWith("middle") || lower.StartsWith("ring") || lower.StartsWith("pink") ||
        lower.StartsWith("prop") || lower.Contains("swivel");

    static bool Soft(string lower) =>
        lower.StartsWith("breast") || lower.StartsWith("glute") || lower.StartsWith("butt") || lower.StartsWith("belly");

    public static List<Shape> Fit(SkeletalMesh mesh, Report report, Options o)
    {
        var watch = Stopwatch.StartNew();
        var lod = mesh.LODModels[0];
        var data = lod.VertexBufferGPUSkin.VertexData;
        int count = data.Length;
        var skeleton = mesh.RefSkeleton;
        var lower = skeleton.Select(b => b.Name.Instanced.ToLowerInvariant()).ToArray();
        // The folded carrier of each bone.
        var fold = new int[skeleton.Length];
        int head = Array.FindIndex(lower, n => n == "head");
        for (int b = 0; b < skeleton.Length; ++b)
        {
            int x = b;
            for (int guard = 0; guard < 64 && x > 0 && Minor(lower[x]) && !Soft(lower[x]); ++guard) x = skeleton[x].ParentIndex;
            if (head >= 0 && x != head)
            {
                for (int a = skeleton[x].ParentIndex, guard = 0; a > 0 && guard < 64; a = skeleton[a].ParentIndex, ++guard)
                {
                    if (a == head) { x = head; break; }
                }
            }
            fold[b] = x;
        }
        var positions = new Vector3[count];
        var carrier = new int[count];
        for (int v = 0; v < count; ++v)
        {
            positions[v] = new Vector3(data[v].Position.X, data[v].Position.Y, data[v].Position.Z);
            carrier[v] = -1;
        }
        foreach (var chunk in lod.Chunks)
        {
            for (int i = 0; i < chunk.NumRigidVertices + chunk.NumSoftVertices; ++i)
            {
                int v = (int)chunk.BaseVertexIndex + i;
                if (v >= count) continue;
                var g = data[v];
                int best = 0;
                for (int k = 1; k < 4; ++k) if (g.InfluenceWeights[k] > g.InfluenceWeights[best]) best = k;
                int local = g.InfluenceBones[best];
                int bone = local < chunk.BoneMap.Length ? chunk.BoneMap[local] : -1;
                // A vertex a soft-tissue bone moves by 40/255 or more is that bone's (its shape jiggles with it).
                for (int k = 0; k < 4; ++k)
                {
                    int b = g.InfluenceBones[k] < chunk.BoneMap.Length ? chunk.BoneMap[g.InfluenceBones[k]] : -1;
                    if (b >= 0 && g.InfluenceWeights[k] >= 40 && Soft(lower[b])) { bone = b; break; }
                }
                carrier[v] = bone < 0 ? -1 : (Soft(lower[bone]) ? bone : fold[bone]);
            }
        }
        return FitSurface(new Surface(positions, lod.IndexBuffer.Select(i => (int)i).ToArray(), carrier,
                                      skeleton.Select((b, i) => i == 0 ? -1 : b.ParentIndex).ToArray(), Skeleton.Rest(mesh)), report, o, watch);
    }

    // What the fit needs of a mesh: its vertices, triangles, each vertex's carrier bone, the skeleton's parents and rest pose.
    // (The self-test builds one by hand: a cylinder and a sphere.)
    public sealed record Surface(Vector3[] Positions, int[] Index, int[] Carrier, int[] Parent, List<Skeleton.Pose> Rest);

    public static List<Shape> FitSurface(Surface surface, Report report, Options o, Stopwatch watch)
    {
        var positions = surface.Positions;
        var carrier = surface.Carrier;
        int count = positions.Length;
        var rest = surface.Rest;
        var parent = surface.Parent;
        // A ship or a set piece is not somebody's body (the ME3 run: a dreadnought's model took 22 minutes of a 28-minute build):
        // past 12 m nothing is fitted. A big creature (a brute, an Atlas) is covered to a share of its size, not 1.5 cm of 4 m.
        Vector3 lo = new(float.MaxValue), hi = new(float.MinValue);
        foreach (var p in positions) { lo = Vector3.Min(lo, p); hi = Vector3.Max(hi, p); }
        float size = count == 0 ? 0f : MathF.Max(hi.X - lo.X, MathF.Max(hi.Y - lo.Y, hi.Z - lo.Z));
        if (size > o.MaxSize)
        {
            report.Line($"contact shapes: {size / 100f:F0} m across: not a character, no shapes");
            return new List<Shape>();
        }
        float cover = o.Cover * Math.Clamp(size / 220f, 1f, 4f);  // 220 cm: a tall human's height
        // The surface as points: vertices first (index = vertex), then edge midpoints and triangle centres.
        var index = surface.Index;
        int tris = index.Length / 3;
        var points = new List<Vector3>(count + tris * 4);
        var pointCarrier = new List<int>(count + tris * 4);
        points.AddRange(positions);
        pointCarrier.AddRange(carrier);
        var normals = new Vector3[count];
        for (int t = 0; t < tris; ++t)
        {
            int a = (int)index[t * 3], b = (int)index[t * 3 + 1], c = (int)index[t * 3 + 2];
            if (a >= count || b >= count || c >= count) continue;
            Vector3 p0 = positions[a], p1 = positions[b], p2 = positions[c];
            Vector3 n = Vector3.Cross(p1 - p0, p2 - p0);
            normals[a] += n; normals[b] += n; normals[c] += n;
            points.Add((p0 + p1) * 0.5f); pointCarrier.Add(carrier[a]);
            points.Add((p1 + p2) * 0.5f); pointCarrier.Add(carrier[b]);
            points.Add((p2 + p0) * 0.5f); pointCarrier.Add(carrier[c]);
            points.Add((p0 + p1 + p2) / 3f); pointCarrier.Add(carrier[a]);
        }
        var child = new int[parent.Length];
        Array.Fill(child, -1);
        for (int i = 1; i < parent.Length; ++i)  // the farthest child: a limb's axis, not its twist bone's
        {
            int p = parent[i];
            if (p >= 0 && (child[p] < 0 || Vector3.Distance(rest[i].Position, rest[p].Position) > Vector3.Distance(rest[child[p]].Position, rest[p].Position))) child[p] = i;
        }
        // From the bone's axis (it to its farthest child) to a point: the skeleton lies inside the body.
        // The axis of a carrier: its bone's point through the centroid of the vertices it carries and as far again (a blob's centre
        // for a head or a trunk, along the limb for an arm), else the bone to its farthest child.
        var centroid = new Vector3[parent.Length];
        var carried = new int[parent.Length];
        for (int v = 0; v < count; ++v)
        {
            if (carrier[v] < 0) continue;
            centroid[carrier[v]] += positions[v];
            ++carried[carrier[v]];
        }
        Vector3 AwayFromAxis(int bone, Vector3 point)
        {
            Vector3 b0 = rest[bone].Position, b1 = child[bone] >= 0 ? rest[child[bone]].Position : b0;
            if (carried[bone] > 0)
            {
                Vector3 mean = centroid[bone] / carried[bone];
                if (Vector3.Distance(mean, b0) > 1f) b1 = b0 + (mean - b0) * 2f;
            }
            Vector3 ab = b1 - b0;
            float l2 = ab.LengthSquared();
            float t = l2 < 1e-9f ? 0f : Math.Clamp(Vector3.Dot(point - b0, ab) / l2, 0f, 1f);
            return point - (b0 + ab * t);
        }
        // Which way is out, per connected piece of the mesh (a head, a plate and a body can each be wound the other way): by a vote
        // of the piece's vertices on which side of their carrier bone's axis (the skeleton lies inside) the winding's normal is;
        // a piece with too few votes by its signed volume (positive when the cross-product normals point outward).
        {
            var root = Enumerable.Range(0, count).ToArray();
            int Find(int x) { while (root[x] != x) { root[x] = root[root[x]]; x = root[x]; } return x; }
            for (int t = 0; t < tris; ++t)
            {
                int a0 = (int)index[t * 3], b0 = (int)index[t * 3 + 1], c0 = (int)index[t * 3 + 2];
                if (a0 >= count || b0 >= count || c0 >= count) continue;
                root[Find(b0)] = Find(a0);
                root[Find(c0)] = Find(a0);
            }
            var volumeOf = new double[count];
            var votes = new int[count];
            for (int t = 0; t < tris; ++t)
            {
                int a0 = (int)index[t * 3], b0 = (int)index[t * 3 + 1], c0 = (int)index[t * 3 + 2];
                if (a0 >= count || b0 >= count || c0 >= count) continue;
                volumeOf[Find(a0)] += Vector3.Dot(positions[a0], Vector3.Cross(positions[b0], positions[c0]));
            }
            for (int v = 0; v < count; ++v)
            {
                int bone = carrier[v];
                if (bone < 0 || normals[v].LengthSquared() < 1e-12f) continue;
                Vector3 away = AwayFromAxis(bone, positions[v]);
                if (away.LengthSquared() < 1e-6f) continue;
                float d = Vector3.Dot(Vector3.Normalize(normals[v]), Vector3.Normalize(away));
                if (d > 0.3f) ++votes[Find(v)];
                else if (d < -0.3f) --votes[Find(v)];
            }
            // The mesh's winding by the vote of all its vertices; a vertex that plainly faces its bone is turned back to face away.
            long allVotes = 0;
            for (int v = 0; v < count; ++v) if (Find(v) == v) allVotes += votes[v];
            float wound = allVotes >= 0 ? 1f : -1f;
            int turned = 0;
            for (int v = 0; v < count; ++v)
            {
                normals[v] = normals[v].LengthSquared() < 1e-12f ? Vector3.Zero : Vector3.Normalize(normals[v]) * wound;
                int bone = carrier[v];
                if (bone < 0 || normals[v] == Vector3.Zero) continue;
                float d = Vector3.Dot(normals[v], Vector3.Normalize(AwayFromAxis(bone, positions[v])));
                if (d < -0.3f) { normals[v] = -normals[v]; ++turned; }
            }
            report.Line($"normals: winding {(wound > 0 ? "as wound" : "turned over")}, {turned} of {count} turned back by their bones");
        }
        var pts = points.ToArray();
        var owner = pointCarrier.ToArray();
        var grid = new Grid(pts, 4f);
        if (o.Smooth > 0f)
        {
            // Each vertex's normal: the mean of the unit normals of the vertices within `Smooth` that follow the same carrier.
            var smooth = new Vector3[count];
            for (int v = 0; v < count; ++v)
            {
                Vector3 sum = normals[v];
                grid.Range(positions[v], o.Smooth, out int x0, out int x1, out int y0, out int y1, out int z0, out int z1);
                for (int z = z0; z <= z1; ++z)
                    for (int y = y0; y <= y1; ++y)
                        for (int x = x0; x <= x1; ++x)
                            foreach (int u in grid.Cell(x, y, z))
                            {
                                if (u >= count || u == v || carrier[u] != carrier[v]) continue;
                                if ((positions[u] - positions[v]).LengthSquared() <= o.Smooth * o.Smooth &&
                                    Vector3.Dot(normals[u], normals[v]) > 0.5f) sum += normals[u];
                            }
                smooth[v] = sum.LengthSquared() < 1e-12f ? Vector3.Zero : Vector3.Normalize(sum);
            }
            normals = smooth;
        }

        // The largest ball tangent at vertex v (inward along -n) that holds no point, owned by v's carrier; radius 0 if none.
        (Vector3 centre, float radius) Ball(int v)
        {
            Vector3 p = positions[v], n = normals[v];
            int me = carrier[v];
            if (me < 0 || n == Vector3.Zero) return (p, 0f);
            float r = o.MaxRadius;
            float near2 = o.Near * o.Near;
            int x0, x1, y0, y1, z0, z1;
            // A point farther than twice the radius found so far cannot lower it (r_u >= |d| / 2): look 8 cm round first, wider
            // only while the radius is still more than half the reach (the same result as looking 2 * MaxRadius, a fraction of the work).
            for (float reach = Math.Min(8f, 2f * o.MaxRadius); ; )
            {
                grid.Range(p, reach, out x0, out x1, out y0, out y1, out z0, out z1);
                for (int z = z0; z <= z1; ++z)
                    for (int y = y0; y <= y1; ++y)
                        for (int x = x0; x <= x1; ++x)
                            foreach (int u in grid.Cell(x, y, z))
                            {
                                Vector3 d = pts[u] - p;
                                float l2 = d.LengthSquared();
                                if (l2 < near2 || l2 > reach * reach) continue;
                                float nd = Vector3.Dot(n, d);
                                if (nd >= -1e-4f) continue;
                                float ru = l2 / (-2f * nd);
                                if (ru < r) r = ru;
                            }
                if (2f * r <= reach || reach >= 2f * o.MaxRadius) break;
                reach = Math.Min(2f * r, 2f * o.MaxRadius);
            }
            // Owned: most points around the centre follow this carrier.
            for (int attempt = 0; attempt < 8 && r >= o.MinRadius; ++attempt)
            {
                Vector3 c = p - n * r;
                float look = 1.3f * r + 1f;
                grid.Range(c, look, out x0, out x1, out y0, out y1, out z0, out z1);
                int total = 0, mine = 0;
                for (int z = z0; z <= z1; ++z)
                    for (int y = y0; y <= y1; ++y)
                        for (int x = x0; x <= x1; ++x)
                            foreach (int u in grid.Cell(x, y, z))
                            {
                                if ((pts[u] - c).LengthSquared() > look * look) continue;
                                ++total;
                                if (owner[u] == me) ++mine;
                            }
                bool inward = AwayFromAxis(me, c).Length() <= AwayFromAxis(me, p).Length() + 0.1f * r;  // not a ball outside the skin
                if (inward && (total == 0 || mine >= o.Owned * total)) return (c, r);
                r *= 0.85f;
            }
            return (p, 0f);
        }

        // Candidates: a share of the vertices first (largest ball first), the rest on demand.
        int stride = Math.Max(1, count / o.MaxCandidates);
        var order = new List<(int v, Vector3 c, float r)>();
        for (int v = 0; v < count; v += stride)
        {
            var (c, r) = Ball(v);
            if (r >= o.MinRadius) order.Add((v, c, r));
        }
        order.Sort((a, b) => b.r.CompareTo(a.r));
        var covered = new bool[count];
        var kept = new List<(int bone, Vector3 c, float r)>();
        void Keep(int v, Vector3 c, float r)
        {
            int bone = carrier[v];
            kept.Add((bone, c, r));
            float reach = r + cover;
            grid.Range(c, reach, out int x0, out int x1, out int y0, out int y1, out int z0, out int z1);
            for (int z = z0; z <= z1; ++z)
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                        foreach (int u in grid.Cell(x, y, z))
                        {
                            if (u >= count || carrier[u] != bone) continue;
                            float d = Vector3.Distance(positions[u], c);
                            if (d <= reach && d >= r - cover) covered[u] = true;
                        }
            covered[v] = true;
        }
        foreach (var (v, c, r) in order)
        {
            if (!covered[v]) Keep(v, c, r);
        }
        int viaStride = kept.Count;
        int uncovered = 0, noBall = 0;
        for (int v = 0; v < count; ++v)
        {
            if (covered[v] || carrier[v] < 0) continue;
            var (c, r) = Ball(v);
            if (r >= o.MinRadius) Keep(v, c, r);
            else { ++noBall; covered[v] = true; }  // too thin here for a ball (a lip, a fingertip): left to its neighbours
        }
        for (int v = 0; v < count; ++v) if (!covered[v] && carrier[v] >= 0) ++uncovered;

        // A ball's centre must be inside the model: three rays from it, each crossing the mesh an odd number of times (an even
        // count is outside). A ball whose normal was turned the wrong way sits outside the skin and stops a hand in the air.
        int outsideDropped = 0;
        {
            Vector3[] rays = { Vector3.Normalize(new Vector3(1f, 0.013f, 0.007f)), Vector3.Normalize(new Vector3(0.011f, 1f, 0.005f)),
                               Vector3.Normalize(new Vector3(0.006f, 0.009f, 1f)) };
            bool Inside(Vector3 c)
            {
                int odd = 0;
                foreach (var dir in rays)
                {
                    int crossings = 0;
                    for (int t = 0; t < tris; ++t)
                    {
                        int ia = (int)index[t * 3], ib = (int)index[t * 3 + 1], ic = (int)index[t * 3 + 2];
                        if (ia >= count || ib >= count || ic >= count) continue;
                        Vector3 e1 = positions[ib] - positions[ia], e2 = positions[ic] - positions[ia];
                        Vector3 pv = Vector3.Cross(dir, e2);
                        float det = Vector3.Dot(e1, pv);
                        if (MathF.Abs(det) < 1e-9f) continue;
                        float inv = 1f / det;
                        Vector3 tv = c - positions[ia];
                        float u = Vector3.Dot(tv, pv) * inv;
                        if (u < 0f || u > 1f) continue;
                        Vector3 qv = Vector3.Cross(tv, e1);
                        float w = Vector3.Dot(dir, qv) * inv;
                        if (w < 0f || u + w > 1f) continue;
                        if (Vector3.Dot(e2, qv) * inv > 0f) ++crossings;
                    }
                    if ((crossings & 1) == 1) ++odd;
                }
                return odd >= 2;
            }
            var inside = new List<(int bone, Vector3 c, float r)>();
            foreach (var k in kept)
            {
                if (!o.Parity || Inside(k.c)) inside.Add(k); else ++outsideDropped;  // the ray test is off by default: open meshes fool it
            }
            kept = inside;
        }

        // Capsules: balls of one carrier on a line, radii within 12%, still holding no point.
        var shapes = new List<Shape>();
        if (!o.Merge)
        {
            foreach (var k in kept) shapes.Add(new Shape(k.bone, k.c, k.c, k.r));
        }
        else
        {
            bool Holds(Vector3 a, Vector3 b, float r)
            {
                float len = Vector3.Distance(a, b);
                int steps = Math.Max(1, (int)MathF.Ceiling(len / 0.75f));
                float limit = r * 0.985f;
                for (int s = 0; s <= steps; ++s)
                {
                    Vector3 c = Vector3.Lerp(a, b, (float)s / steps);
                    grid.Range(c, limit, out int x0, out int x1, out int y0, out int y1, out int z0, out int z1);
                    for (int z = z0; z <= z1; ++z)
                        for (int y = y0; y <= y1; ++y)
                            for (int x = x0; x <= x1; ++x)
                                foreach (int u in grid.Cell(x, y, z))
                                    if ((pts[u] - c).LengthSquared() < limit * limit) return true;
                }
                return false;
            }
            foreach (var group in kept.GroupBy(k => k.bone))
            {
                var balls = group.OrderByDescending(k => k.r).ToList();
                if (balls.Count > 1200)  // the pairing below is quadratic in a carrier's balls: a carrier this full stays balls
                {
                    foreach (var b in balls) shapes.Add(new Shape(b.bone, b.c, b.c, b.r));
                    continue;
                }
                var used = new bool[balls.Count];
                for (int i = 0; i < balls.Count; ++i)
                {
                    if (used[i]) continue;
                    used[i] = true;
                    int bestJ = -1;
                    float bestLen = 0f;
                    var far = new List<(int j, float d)>();
                    for (int j = 0; j < balls.Count; ++j)
                    {
                        if (used[j] || Math.Abs(balls[j].r - balls[i].r) > o.MergeTol * balls[i].r) continue;
                        far.Add((j, Vector3.Distance(balls[i].c, balls[j].c)));
                    }
                    foreach (var (j, d) in far.OrderByDescending(f => f.d))
                    {
                        if (d < 0.5f * balls[i].r) break;
                        float rc = MathF.Min(balls[i].r, balls[j].r);
                        if (!Holds(balls[i].c, balls[j].c, rc)) { bestJ = j; bestLen = d; break; }
                    }
                    if (bestJ < 0) { shapes.Add(new Shape(balls[i].bone, balls[i].c, balls[i].c, balls[i].r)); continue; }
                    float rcap = MathF.Min(balls[i].r, balls[bestJ].r);
                    Vector3 a = balls[i].c, b = balls[bestJ].c;
                    used[bestJ] = true;
                    for (int j = 0; j < balls.Count; ++j)  // the balls the capsule already holds
                    {
                        if (used[j] || balls[j].r > rcap * (1f + o.MergeTol)) continue;
                        Vector3 ab = b - a;
                        float t = Math.Clamp(Vector3.Dot(balls[j].c - a, ab) / Math.Max(ab.LengthSquared(), 1e-6f), 0f, 1f);
                        if (Vector3.Distance(balls[j].c, a + ab * t) <= 0.3f * rcap) used[j] = true;
                    }
                    shapes.Add(new Shape(balls[i].bone, a, b, rcap));
                }
            }
        }
        report.Line($"contact shapes: {shapes.Count} capsules from {kept.Count} balls ({viaStride} from {order.Count} candidates, " +
                    $"{kept.Count - viaStride} on demand), {outsideDropped} outside the model dropped, {uncovered} vertices uncovered, {noBall} too thin, over " +
                    $"{shapes.Select(s => s.Bone).Distinct().Count()} bones, {watch.ElapsedMilliseconds} ms");
        return shapes;
    }

    // The shapes in each bone's own bind frame, as the bench and the game read them.
    public static string Json(SkeletalMesh mesh, string meshName, List<Shape> shapes)
    {
        var rest = Skeleton.Rest(mesh);
        var ci = CultureInfo.InvariantCulture;
        string P(Vector3 world, int bone)
        {
            var local = Vector3.Transform(world - rest[bone].Position, Quaternion.Inverse(rest[bone].Rotation));
            return string.Format(ci, "[{0:F2},{1:F2},{2:F2}]", local.X, local.Y, local.Z);
        }
        var sb = new StringBuilder();
        sb.Append($"{{\"format\":\"mevr-contact-shapes\",\"version\":1,\"mesh\":\"{meshName}\",\"vertices\":{mesh.LODModels[0].NumVertices},\"bones\":{mesh.RefSkeleton.Length},\"shapes\":[");
        for (int i = 0; i < shapes.Count; ++i)
        {
            var s = shapes[i];
            sb.Append(i == 0 ? "\n" : ",\n");
            sb.Append(string.Format(ci, "{{\"bone\":\"{0}\",\"a\":{1},\"b\":{2},\"r\":{3:F2}}}", mesh.RefSkeleton[s.Bone].Name.Instanced, P(s.A, s.Bone), P(s.B, s.Bone), s.Radius));
        }
        sb.Append("\n]}\n");
        return sb.ToString();
    }

    static bool CharacterMesh(string name, SkeletalMesh mesh) =>
        mesh.RefSkeleton.Length >= 8 && mesh.LODModels.Length > 0 && mesh.LODModels[0].NumVertices >= 300 &&
        !System.Text.RegularExpressions.Regex.IsMatch(name, "HIR_|HAIR", System.Text.RegularExpressions.RegexOptions.IgnoreCase);

    sealed record Fitted(string Name, int Vertices, int Bones, string[] Carriers, List<(int carrier, Vector3 a, Vector3 b, float r)> Shapes);

    // `contact fit-all <BioGame folder> --out <contact-shapes.bin> [--packages <list>] [--threads n] [--name regex] [--json-dir folder]
    // [--cover cm]`: every character mesh of the listed packages (every .pcc under the folder without a list), fitted once per
    // distinct (name, vertices, bones), into one file the mod reads (core/ik/ContactShapes, research/104 step 2):
    //   "MEVRCS01", u32 version 1, u64 stamp (the packages' names, sizes and times), u32 meshCount, then per mesh: u16 nameLen + name,
    //   u32 vertices, u16 bones, u16 carrierCount + each carrier's bone name (u16 len + bytes), u32 shapeCount, then per shape
    //   u16 carrier, f32 a[3], f32 b[3], f32 radius (the bone's own bind frame, game units). Little endian.
    // The list (tools/rig/contact-packages-LEn.txt: package paths under the folder, identifiers only) holds a cover of every
    // character mesh the game and its DLC had when it was made (tools/rig/contact-packages.py); a missing file is skipped.
    public static int RunAll(string[] args)
    {
        string root = args[2];
        string outPath = Program.Arg(args, "--out") ?? throw new ArgumentException("--out <file> needed");
        int threads = int.Parse(Program.Arg(args, "--threads") ?? "4", CultureInfo.InvariantCulture);
        string nameFilter = Program.Arg(args, "--name");
        string jsonDir = Program.Arg(args, "--json-dir");
        var options = new Options();
        if (Program.Arg(args, "--cover") is { } cv) options.Cover = float.Parse(cv, CultureInfo.InvariantCulture);
        List<string> files;
        if (Program.Arg(args, "--packages") is { } list)
        {
            files = File.ReadAllLines(list).Select(l => l.Trim()).Where(l => l.Length > 0 && !l.StartsWith('#'))
                .Select(l => Path.Combine(root, l.Replace('/', Path.DirectorySeparatorChar))).Where(File.Exists).ToList();
            // The packages MEVR Setup built from the player's files (the rigged bodies, Miranda: soft-tissue bones, new mesh names)
            // are not in the list (they differ per install): every MEVR_*.pcc in the game's CookedPCConsole joins it.
            string cooked = Path.Combine(root, "CookedPCConsole");
            if (Directory.Exists(cooked)) files.AddRange(Directory.EnumerateFiles(cooked, "MEVR_*.pcc"));
        }
        else
        {
            files = Directory.EnumerateFiles(root, "*.pcc", SearchOption.AllDirectories).ToList();
        }
        files.Sort(StringComparer.OrdinalIgnoreCase);
        ulong stamp = 1469598103934665603UL;
        foreach (var f in files)
        {
            var info = new FileInfo(f);
            foreach (char ch in $"{Path.GetRelativePath(root, f)}|{info.Length}|{info.LastWriteTimeUtc.Ticks};") stamp = (stamp ^ ch) * 1099511628211UL;
        }
        var results = new System.Collections.Concurrent.ConcurrentDictionary<string, Fitted>();
        int done = 0, parsed = 0;
        var watch = Stopwatch.StartNew();
        System.Threading.Tasks.Parallel.ForEach(files, new System.Threading.Tasks.ParallelOptions { MaxDegreeOfParallelism = threads }, file =>
        {
            try
            {
                using var package = MEPackageHandler.OpenMEPackage(file, forceLoadFromDisk: true);
                foreach (var e in package.Exports.Where(e => e.ClassName == "SkeletalMesh"))
                {
                    string name = e.ObjectName.Instanced;
                    if (nameFilter != null && !System.Text.RegularExpressions.Regex.IsMatch(name, nameFilter)) continue;
                    try
                    {
                        var mesh = ObjectBinary.From<SkeletalMesh>(e);
                        System.Threading.Interlocked.Increment(ref parsed);
                        if (!CharacterMesh(name, mesh)) continue;
                        string key = $"{name}|{mesh.LODModels[0].NumVertices}|{mesh.RefSkeleton.Length}";
                        if (results.ContainsKey(key)) continue;
                        var meshWatch = Stopwatch.StartNew();
                        var shapes = Fit(mesh, new Report(), options);
                        if (meshWatch.ElapsedMilliseconds > 4000)
                        {
                            Console.Error.WriteLine($"slow: {name} {mesh.LODModels[0].NumVertices} vertices, {mesh.LODModels[0].IndexBuffer.Length / 3} triangles -> {shapes.Count} shapes in {meshWatch.ElapsedMilliseconds} ms");
                        }
                        if (shapes.Count == 0) continue;  // not a character (a ship), or nothing to fit
                        var carriers = shapes.Select(s => s.Bone).Distinct().OrderBy(b => b).ToList();
                        var rest = Skeleton.Rest(mesh);
                        string[] names = carriers.Select(b => mesh.RefSkeleton[b].Name.Instanced).ToArray();
                        var local = new List<(int, Vector3, Vector3, float)>();
                        foreach (var s in shapes)
                        {
                            var inv = Quaternion.Inverse(rest[s.Bone].Rotation);
                            local.Add((carriers.IndexOf(s.Bone), Vector3.Transform(s.A - rest[s.Bone].Position, inv),
                                       Vector3.Transform(s.B - rest[s.Bone].Position, inv), s.Radius));
                        }
                        results.TryAdd(key, new Fitted(name, (int)mesh.LODModels[0].NumVertices, mesh.RefSkeleton.Length, names, local));
                    }
                    catch (Exception ex)
                    {
                        Console.Error.WriteLine($"{Path.GetFileName(file)} {name}: {ex.GetType().Name}: {ex.Message}");
                    }
                }
            }
            catch (Exception ex)
            {
                Console.Error.WriteLine($"{Path.GetFileName(file)}: {ex.Message}");
            }
            int n = System.Threading.Interlocked.Increment(ref done);
            if (n % 20 == 0) Console.Error.WriteLine($"  {n} of {files.Count} packages, {results.Count} meshes fitted, {watch.Elapsed.TotalSeconds:F0} s");
            // MEVR Setup's progress line (install/Bodies ParseProgress): "progress <percent> <text>".
            if (n % 5 == 0 || n == files.Count) Console.Error.WriteLine($"progress {n * 100 / Math.Max(1, files.Count)} Fitting the hands' collision shapes ({results.Count} models)");
        });
        var ordered = results.Values.OrderBy(f => f.Name, StringComparer.Ordinal).ThenBy(f => f.Vertices).ToList();
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(outPath)));
        using (var w = new BinaryWriter(File.Create(outPath), Encoding.UTF8))
        {
            void Str(string s) { var b = Encoding.UTF8.GetBytes(s); w.Write((ushort)b.Length); w.Write(b); }
            w.Write(Encoding.ASCII.GetBytes("MEVRCS01"));
            w.Write(1u);
            w.Write(stamp);
            w.Write((uint)ordered.Count);
            foreach (var m in ordered)
            {
                Str(m.Name);
                w.Write((uint)m.Vertices);
                w.Write((ushort)m.Bones);
                w.Write((ushort)m.Carriers.Length);
                foreach (var c in m.Carriers) Str(c);
                w.Write((uint)m.Shapes.Count);
                foreach (var (carrier, a, b, r) in m.Shapes)
                {
                    w.Write((ushort)carrier);
                    w.Write(a.X); w.Write(a.Y); w.Write(a.Z);
                    w.Write(b.X); w.Write(b.Y); w.Write(b.Z);
                    w.Write(r);
                }
            }
        }
        if (jsonDir != null)
        {
            Directory.CreateDirectory(jsonDir);
            var ci = CultureInfo.InvariantCulture;
            foreach (var m in ordered)
            {
                var sb = new StringBuilder($"{{\"format\":\"mevr-contact-shapes\",\"mesh\":\"{m.Name}\",\"vertices\":{m.Vertices},\"bones\":{m.Bones},\"shapes\":[");
                for (int i = 0; i < m.Shapes.Count; ++i)
                {
                    var (carrier, a, b, r) = m.Shapes[i];
                    sb.Append(i == 0 ? "\n" : ",\n").Append(string.Format(ci, "{{\"bone\":\"{0}\",\"a\":[{1:F2},{2:F2},{3:F2}],\"b\":[{4:F2},{5:F2},{6:F2}],\"r\":{7:F2}}}", m.Carriers[carrier], a.X, a.Y, a.Z, b.X, b.Y, b.Z, r));
                }
                File.WriteAllText(Path.Combine(jsonDir, $"{m.Name}.{m.Vertices}.shapes.json"), sb.Append("\n]}\n").ToString());
            }
        }
        long shapesTotal = ordered.Sum(m => (long)m.Shapes.Count);
        Console.WriteLine($"{ordered.Count} meshes, {shapesTotal} shapes ({new FileInfo(outPath).Length / 1024} KB) from {files.Count} packages " +
                          $"({parsed} meshes read) in {watch.Elapsed.TotalSeconds:F0} s -> {outPath}");
        return 0;
    }

    // `contact fit <package> <mesh path end> --out <folder> [--max-radius cm] [--cover cm] [--no-merge]`: writes <mesh>.shapes.json.
    // `contact fit --selftest`: a made cylinder (radius 4, length 30, one bone) fits a few capsules of about its radius lying on its
    // axis, none outside it; a made sphere (radius 8) fits shapes of about its radius at its centre. Exit 0 when both hold.
    static int SelfTest()
    {
        // A closed surface of revolution round Z: `profile` as (z, radius) from the bottom to the top, 48 segments.
        Surface Revolution(List<(float z, float r)> profile)
        {
            const int segments = 48;
            var positions = new List<Vector3>();
            var index = new List<int>();
            foreach (var (z, r) in profile)
                for (int s = 0; s < segments; ++s)
                {
                    float a = 2f * MathF.PI * s / segments;
                    positions.Add(new Vector3(r * MathF.Cos(a), r * MathF.Sin(a), z));
                }
            for (int k = 0; k + 1 < profile.Count; ++k)
                for (int s = 0; s < segments; ++s)
                {
                    int a = k * segments + s, b = k * segments + (s + 1) % segments, c = a + segments, d = b + segments;
                    index.AddRange(new[] { a, b, c, b, d, c });
                }
            positions.Add(new Vector3(0, 0, profile[0].z));  // the caps' middles
            positions.Add(new Vector3(0, 0, profile[^1].z));
            int bottom = positions.Count - 2, top = positions.Count - 1, last = (profile.Count - 1) * segments;
            for (int s = 0; s < segments; ++s)
            {
                index.AddRange(new[] { bottom, (s + 1) % segments, s });
                index.AddRange(new[] { top, last + s, last + (s + 1) % segments });
            }
            var carrier = Enumerable.Repeat(1, positions.Count).ToArray();
            var rest = new List<Skeleton.Pose>
            {
                new(Quaternion.Identity, Vector3.Zero),
                new(Quaternion.Identity, new Vector3(0, 0, profile[0].z)),
                new(Quaternion.Identity, new Vector3(0, 0, profile[^1].z)),
            };
            return new Surface(positions.ToArray(), index.ToArray(), carrier, new[] { -1, 0, 1 }, rest);
        }
        var options = new Options();
        bool ok = true;
        void Check(string what, bool pass, string detail)
        {
            Console.WriteLine($"  {(pass ? "PASS" : "FAIL")} {what}: {detail}");
            ok &= pass;
        }
        var cylinder = new List<(float, float)>();
        for (int i = 0; i <= 75; ++i) cylinder.Add((i * 0.4f, 4f));
        var cyl = FitSurface(Revolution(cylinder), new Report(), options, Stopwatch.StartNew());
        float cylRadius = cyl.Count == 0 ? 0f : cyl.Max(s => s.Radius);
        float cylOut = cyl.Count == 0 ? 99f : cyl.Max(s => MathF.Max(MathF.Sqrt(s.A.X * s.A.X + s.A.Y * s.A.Y), MathF.Sqrt(s.B.X * s.B.X + s.B.Y * s.B.Y)) + s.Radius);
        Check("cylinder (r 4, 30 long)", cyl.Count is >= 1 and <= 5 && cylRadius >= 3.4f && cylOut <= 4.15f,
              $"{cyl.Count} capsules, largest radius {cylRadius:F2} (>= 3.4), furthest edge {cylOut:F2} from the axis (<= 4.15)");
        var sphere = new List<(float, float)>();
        for (int i = 0; i <= 40; ++i)
        {
            float t = MathF.PI * i / 40f;
            sphere.Add((-8f * MathF.Cos(t), 8f * MathF.Sin(t)));
        }
        var sph = FitSurface(Revolution(sphere), new Report(), options, Stopwatch.StartNew());
        float sphRadius = sph.Count == 0 ? 0f : sph.Max(s => s.Radius);
        float sphOut = sph.Count == 0 ? 99f : sph.Max(s => MathF.Max(s.A.Length(), s.B.Length()) + s.Radius);
        Check("sphere (r 8)", sph.Count is >= 1 and <= 6 && sphRadius >= 6.5f && sphOut <= 8.15f,
              $"{sph.Count} shapes, largest radius {sphRadius:F2} (>= 6.5), furthest edge {sphOut:F2} from the centre (<= 8.15)");
        Console.WriteLine(ok ? "contact fit self-test: ok" : "contact fit self-test: FAILED");
        return ok ? 0 : 1;
    }

    public static int Run(string[] args)
    {
        if (args.Contains("--selftest")) return SelfTest();
        string outDir = Program.Arg(args, "--out") ?? ".";
        using var package = MEPackageHandler.OpenMEPackage(args[2], forceLoadFromDisk: true);
        var export = Lex.FindMesh(package, args[3]);
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var options = new Options { Merge = !args.Contains("--no-merge") };
        if (Program.Arg(args, "--max-radius") is { } mr) options.MaxRadius = float.Parse(mr, CultureInfo.InvariantCulture);
        if (Program.Arg(args, "--cover") is { } cv) options.Cover = float.Parse(cv, CultureInfo.InvariantCulture);
        if (Program.Arg(args, "--min-radius") is { } mn) options.MinRadius = float.Parse(mn, CultureInfo.InvariantCulture);
        if (Program.Arg(args, "--owned") is { } ow) options.Owned = float.Parse(ow, CultureInfo.InvariantCulture);
        if (Program.Arg(args, "--merge-tol") is { } mt) options.MergeTol = float.Parse(mt, CultureInfo.InvariantCulture);
        if (Program.Arg(args, "--near") is { } nr) options.Near = float.Parse(nr, CultureInfo.InvariantCulture);
        if (Program.Arg(args, "--smooth") is { } sm) options.Smooth = float.Parse(sm, CultureInfo.InvariantCulture);
        var report = new Report();
        var shapes = Fit(mesh, report, options);
        string name = export.ObjectName.Instanced;
        Directory.CreateDirectory(outDir);
        File.WriteAllText(Path.Combine(outDir, name + ".shapes.json"), Json(mesh, name, shapes));
        report.Print();
        Console.WriteLine($"{name}: {shapes.Count} shapes -> {outDir}");
        return 0;
    }
}
