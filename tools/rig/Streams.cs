// SPDX-License-Identifier: GPL-3.0-only
// The biotic arm's channels (research/106 section 10, stage 1, round 6): a few streams of energy that run along the arm from near
// the shell's shoulder end (the elbow's on a shell with no upper arm) to the wrist over the armour's own surface, branching toward
// the wrist, each drawn toward the armour's
// plate lines where it passes near one (the owner, 2026-12-01: the veins "would loosely follow the armor, not be so rigid"; the
// judge, round 4: "a few continuous bands along each armour's major seams, branching toward the wrist"). The plate lines traced in a
// normal map are short fragments (ME2's N7: 179 of them): they steer the streams, they don't make them. Everything here is the
// shell's bind pose, game units (cm). Uses Legendary Explorer's library only through its caller (GPL-3.0 with the rest).
using System;
using System.Collections.Generic;
using System.Linq;
using System.Numerics;

namespace Mevr.Rig;

internal static class Streams
{
    public readonly record struct Sample(int Triangle, float B0, float B1);

    const int kStreams = 5;          // streams round the arm
    const float kSeedIn = 0.10f;     // where they start: this far (in `along`) inside the shell's shoulder (or elbow) end
    const float kSeedMost = -0.85f;  // and never nearer the shoulder than this (-1 the shoulder, 0 the elbow, 1 the wrist)
    const float kEndAlong = 1.03f;   // where they end: at the wrist (round 6: past it they tangled where the arm narrows)
    const float kBranchEnd = 0.95f;  // where a branch ends
    const float kStep = 0.6f;        // cm a step
    const float kPull = 2.0f;        // cm: a plate line nearer than this draws a stream toward it ...
    const float kPullWeight = 0.55f; // ... this much at its nearest
    const float kAlignWeight = 0.45f;  // and turns it along the line this much
    const float kApart = 1.3f;       // cm: streams keep this far from each other
    const float kWobble = 0.10f;     // a stream's own sway (0.18 zigzagged like lightning, round 6)
    const float kBranchAt = 0.60f;   // where a stream may branch (with some spread)
    const float kBranchDeg = 28f;
    const float kHop = 3.5f;         // cm: the widest gap between two plates a stream hops

    // `points`: the shell's points (bind pose); `tris`: three point indices each; `lines`: the plate lines' sample positions (each line
    // its points in order); `arm`: the arm's rest line (Shell.cs ArmAxes).
    public static List<List<Sample>> Make(IReadOnlyList<Vector3> points, IReadOnlyList<Vector3> normals, IReadOnlyList<int> tris,
        IReadOnlyList<IReadOnlyList<Vector3>> lines, ArmAxes arm, out string note)
    {
        int triCount = tris.Count / 3;
        float Along(Vector3 x) => arm.Along(x);
        // Where the streams start: just inside the shell's end toward the shoulder.
        float start = points.Count > 0 ? points.Min(p => Along(p)) : 0f;
        float kSeedAlong = Math.Max(start + kSeedIn, kSeedMost);
        var axis = arm.Axis(kSeedAlong);  // the way toward the hand at the seeds (the march takes each place's own)
        // The plate lines as segments with their direction.
        var segs = new List<(Vector3 a, Vector3 b)>();
        foreach (var line in lines)
        {
            for (int i = 1; i < line.Count; ++i) segs.Add((line[i - 1], line[i]));
        }
        // The closest point on the surface to x: the closest point over every triangle (a few thousand: fine offline).
        (Vector3 p, Vector3 n, int tri, float b0, float b1) Snap(Vector3 x)
        {
            float best = float.MaxValue;
            (Vector3, Vector3, int, float, float) found = default;
            for (int t = 0; t < triCount; ++t)
            {
                Vector3 a = points[tris[t * 3]], b = points[tris[t * 3 + 1]], c = points[tris[t * 3 + 2]];
                var (q, u, v) = ClosestOnTriangle(x, a, b, c);
                float d = Vector3.DistanceSquared(x, q);
                if (d < best)
                {
                    best = d;
                    var n = normals[tris[t * 3]] * u + normals[tris[t * 3 + 1]] * v + normals[tris[t * 3 + 2]] * (1 - u - v);
                    found = (q, n.LengthSquared() > 1e-12f ? Vector3.Normalize(n) : Vector3.UnitZ, t, u, v);
                }
            }
            return found;
        }
        // A reference across the arm, for the seeds' angles.
        var across = Vector3.Cross(axis, Math.Abs(axis.Z) < 0.9f ? Vector3.UnitZ : Vector3.UnitX);
        across = Vector3.Normalize(across);
        var across2 = Vector3.Cross(axis, across);
        // The seeds: the points near kSeedAlong, one per angle round the arm (the nearest to it).
        var ring = Enumerable.Range(0, points.Count).Where(i => Math.Abs(Along(points[i]) - kSeedAlong) < 0.05f).ToList();
        var result = new List<List<Sample>>();
        var taken = new List<Vector3>();  // every stream's samples so far, to keep apart from
        if (ring.Count == 0)
        {
            note = $"no points near along {kSeedAlong:0.00}";
            return result;
        }
        var centre = ring.Aggregate(Vector3.Zero, (s, i) => s + points[i]) / ring.Count;
        float Angle(Vector3 x)
        {
            var r = x - centre;
            r -= axis * Vector3.Dot(r, axis);
            return MathF.Atan2(Vector3.Dot(r, across2), Vector3.Dot(r, across));
        }
        var rng = new Random(1234);  // the same streams every cut
        float totalLength = 0f;
        int branches = 0, hops = 0;
        List<Sample> March(Vector3 start, Vector3 heading, float endAlong, int seed, bool mayBranch, List<(Vector3, Vector3)> branchOut)
        {
            var samples = new List<Sample>();
            var (x, n, tri, b0, b1) = Snap(start);
            var dir = heading;
            float branchAt = kBranchAt + (float)(rng.NextDouble() - 0.5) * 0.2f;
            bool branched = false;
            float length = 0f;
            var alongs = new List<float>();
            for (int step = 0; step < 400; ++step)
            {
                samples.Add(new Sample(tri, b0, b1));
                float along = Along(x);
                if (along >= endAlong) break;
                // Making no way toward the hand over the last 15 steps: caught (circling): a hop on along the arm, else it ends here.
                alongs.Add(along);
                if (alongs.Count > 15 && along - alongs[alongs.Count - 16] < 0.02f)
                {
                    if (!mayBranch) break;  // a branch that circles ends (round 12: one wound round the heavy armour's wrist)
                    var on = Hop(x, arm.Axis(along), along);
                    if (on == null) break;
                    length += Vector3.Distance(on.Value.p, x);
                    (x, n, tri, b0, b1) = on.Value;
                    alongs.Clear();
                    continue;
                }
                // The way on: along the arm (its own part's line there), in the surface's plane ...
                var here = arm.Axis(along);
                var forward = here - n * Vector3.Dot(here, n);
                var want = forward.LengthSquared() > 1e-8f ? Vector3.Normalize(forward) : dir;
                want = Vector3.Normalize(want * 0.45f + dir * 0.55f);  // momentum: no sharp turns
                // ... drawn toward the nearest plate line and turned along it ...
                float bestD = kPull;
                Vector3 pullTo = Vector3.Zero, lineDir = Vector3.Zero;
                foreach (var (a, b) in segs)
                {
                    var (q, _) = ClosestOnSegment(x, a, b);
                    float d = Vector3.Distance(x, q);
                    if (d < bestD)
                    {
                        bestD = d;
                        pullTo = q - x;
                        lineDir = Vector3.Normalize(b - a);
                    }
                }
                if (bestD < kPull)
                {
                    // Only a line that runs along the arm steers: one round it (the heavy armour's cuff, round 8) made the streams
                    // circle the wrist.
                    float alongness = Math.Abs(Vector3.Dot(lineDir, here));
                    float w = (1f - bestD / kPull) * Math.Clamp((alongness - 0.35f) / 0.35f, 0f, 1f);
                    var tangentPull = pullTo - n * Vector3.Dot(pullTo, n);
                    if (tangentPull.LengthSquared() > 1e-8f) want += Vector3.Normalize(tangentPull) * kPullWeight * w;
                    if (Vector3.Dot(lineDir, want) < 0) lineDir = -lineDir;  // the line's way that goes on toward the hand
                    want += lineDir * kAlignWeight * w;
                }
                // ... kept apart from the other streams ...
                foreach (var q in taken)
                {
                    float d = Vector3.Distance(x, q);
                    if (d < kApart && d > 1e-4f)
                    {
                        var away = x - q;
                        away -= n * Vector3.Dot(away, n);
                        if (away.LengthSquared() > 1e-8f) want += Vector3.Normalize(away) * 0.8f * (1f - d / kApart);
                    }
                }
                // ... with a sway of its own.
                var side = Vector3.Cross(n, want);
                if (side.LengthSquared() > 1e-8f) want += Vector3.Normalize(side) * kWobble * MathF.Sin(along * 18f + seed * 2.1f);
                want -= n * Vector3.Dot(want, n);
                if (want.LengthSquared() < 1e-8f) break;
                dir = Vector3.Normalize(want);
                var next = Snap(x + dir * kStep);
                if (Vector3.Distance(next.p, x) < kStep * 0.2f)
                {
                    // Stuck at an edge: a separately modelled plate's border (round 12: three of the medium armour's five streams
                    // ended on its upper arm, two of the heavy's at the elbow). Hop the gap to the surface beyond, else it ends here.
                    var over = Hop(x, dir, along);
                    if (over == null) break;
                    next = over.Value;
                }
                length += Vector3.Distance(next.p, x);
                (x, n, tri, b0, b1) = next;
                if (mayBranch && !branched && Along(x) >= branchAt)
                {
                    branched = true;
                    float sign = rng.Next(2) == 0 ? -1f : 1f;
                    var turn = Quaternion.CreateFromAxisAngle(n, sign * kBranchDeg * MathF.PI / 180f);
                    branchOut.Add((x, Vector3.Transform(dir, turn)));
                }
            }
            totalLength += length;
            return Smooth(samples);
        }
        // Over a gap between two plates: the surface a little way on that is further toward the hand, if any within kHop.
        (Vector3 p, Vector3 n, int tri, float b0, float b1)? Hop(Vector3 x, Vector3 way, float along)
        {
            foreach (float h in new[] { 1.2f, 2.0f, 2.8f, kHop })
            {
                var beyond = Snap(x + way * h);
                if (Vector3.Distance(beyond.p, x) > kStep && Along(beyond.p) > along + 0.005f)
                {
                    ++hops;
                    return beyond;
                }
            }
            return null;
        }
        // A stream's points averaged with their neighbours a few times and put back on the surface: the march's step-by-step turns
        // read as lightning (round 6); the ends stay where they are.
        List<Sample> Smooth(List<Sample> samples)
        {
            if (samples.Count < 4) return samples;
            var pos = samples.Select(s => At(points, tris, s)).ToList();
            for (int pass = 0; pass < 4; ++pass)
            {
                var next = new List<Vector3>(pos);
                for (int i = 1; i + 1 < pos.Count; ++i) next[i] = pos[i] * 0.5f + (pos[i - 1] + pos[i + 1]) * 0.25f;
                pos = next;
            }
            return pos.Select((p, i) =>
            {
                if (i == 0 || i == pos.Count - 1) return samples[i];
                var (_, _, tri, b0, b1) = Snap(p);
                return new Sample(tri, b0, b1);
            }).ToList();
        }
        for (int k = 0; k < kStreams; ++k)
        {
            float target = -MathF.PI + (k + 0.5f) * 2f * MathF.PI / kStreams + (float)(rng.NextDouble() - 0.5) * 0.4f;
            int seedPoint = ring.OrderBy(i => Math.Abs(Wrap(Angle(points[i]) - target))).First();
            var branchOut = new List<(Vector3, Vector3)>();
            var stream = March(points[seedPoint], axis, kEndAlong, k, true, branchOut);  // (axis: the seeds' way on)
            if (stream.Count >= 4)
            {
                result.Add(stream);
                taken.AddRange(stream.Select(s => At(points, tris, s)));
            }
            foreach (var (at, heading) in branchOut)
            {
                var branch = March(at, heading, kBranchEnd, k + 17, false, null);
                if (branch.Count >= 4)
                {
                    result.Add(branch);
                    taken.AddRange(branch.Select(s => At(points, tris, s)));
                    ++branches;
                }
            }
        }
        note = $"{result.Count} streams ({branches} branches, {hops} hops) of {totalLength:0} cm from along {kSeedAlong:0.00}, {segs.Count} plate-line segments steering";
        return result;
    }

    static float Wrap(float a)
    {
        while (a > MathF.PI) a -= 2f * MathF.PI;
        while (a < -MathF.PI) a += 2f * MathF.PI;
        return a;
    }

    static Vector3 At(IReadOnlyList<Vector3> points, IReadOnlyList<int> tris, Sample s) =>
        points[tris[s.Triangle * 3]] * s.B0 + points[tris[s.Triangle * 3 + 1]] * s.B1 + points[tris[s.Triangle * 3 + 2]] * (1 - s.B0 - s.B1);

    static (Vector3 q, float t) ClosestOnSegment(Vector3 x, Vector3 a, Vector3 b)
    {
        var ab = b - a;
        float l = ab.LengthSquared();
        float t = l > 1e-12f ? Math.Clamp(Vector3.Dot(x - a, ab) / l, 0f, 1f) : 0f;
        return (a + ab * t, t);
    }

    // The closest point of triangle abc to p and its weights for a and b (Ericson, Real-Time Collision Detection, 5.1.5).
    static (Vector3 q, float u, float v) ClosestOnTriangle(Vector3 p, Vector3 a, Vector3 b, Vector3 c)
    {
        Vector3 ab = b - a, ac = c - a, ap = p - a;
        float d1 = Vector3.Dot(ab, ap), d2 = Vector3.Dot(ac, ap);
        if (d1 <= 0 && d2 <= 0) return (a, 1, 0);
        Vector3 bp = p - b;
        float d3 = Vector3.Dot(ab, bp), d4 = Vector3.Dot(ac, bp);
        if (d3 >= 0 && d4 <= d3) return (b, 0, 1);
        float vc = d1 * d4 - d3 * d2;
        if (vc <= 0 && d1 >= 0 && d3 <= 0)
        {
            float v = d1 / (d1 - d3);
            return (a + ab * v, 1 - v, v);
        }
        Vector3 cp = p - c;
        float d5 = Vector3.Dot(ab, cp), d6 = Vector3.Dot(ac, cp);
        if (d6 >= 0 && d5 <= d6) return (c, 0, 0);
        float vb = d5 * d2 - d1 * d6;
        if (vb <= 0 && d2 >= 0 && d6 <= 0)
        {
            float w = d2 / (d2 - d6);
            return (a + ac * w, 1 - w, 0);
        }
        float va = d3 * d6 - d5 * d4;
        if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0)
        {
            float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
            return (b + (c - b) * w, 0, 1 - w);
        }
        float denom = 1f / (va + vb + vc);
        float vv = vb * denom, ww = vc * denom;
        return (a + ab * vv + ac * ww, 1 - vv - ww, vv);
    }
}
