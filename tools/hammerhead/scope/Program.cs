// SPDX-License-Identifier: MIT
// The Hammerhead's gun-camera scope (v056): rows covering the whole windshield as seen from the driver's eye, mapped as a
// planar camera picture (u from y/x, v from z/x), one shared material instance over the cockpit's unlit textured material for
// the mod to give a render target, and a reticle at the picture's centre. Everything else in the v055 mission stays as it is.
// Run from the repository root: dotnet run --project tools/hammerhead/scope -c Release -- <v055 mission> <v056 mission>
// or: dotnet run --project tools/hammerhead/scope -c Release -- --verify <v056 mission>
using Vertex = LegendaryExplorerCore.Unreal.BinaryConverters.StaticMeshVertexBuffer.StaticMeshFullVertex;
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Security.Cryptography;
using System.Text.Json;
using LegendaryExplorerCore;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

string lex = Path.GetFullPath("mod-manager/ME3TweaksModManager/data/ExternalTools/Legendary Explorer (Nightly)");
if (!File.Exists(Path.Combine(lex, "LegendaryExplorerCore.dll"))) throw new FileNotFoundException("Run from the repository root (the Legendary Explorer nightly in mod-manager/)");
AssemblyLoadContext.Default.Resolving += (_, n) => { var f = Path.Combine(lex, n.Name + ".dll"); return File.Exists(f) ? AssemblyLoadContext.Default.LoadFromAssemblyPath(f) : null; };
AssemblyLoadContext.Default.ResolvingUnmanagedDll += (_, n) =>
{
    foreach (var folder in new[] { lex, Path.Combine(lex, "runtimes/win-x64/native") })
        foreach (var file in new[] { n, n + ".dll" }) if (File.Exists(Path.Combine(folder, file))) return NativeLibrary.Load(Path.Combine(folder, file));
    return IntPtr.Zero;
};
Cook.Run(args);

static class Cook
{
    // The v055 mission (tools/hammerhead/build-patch.py's COCKPIT before v056).
    const string V055 = "05FD618AA716A5C3E5F4CA33AAB92CBC1CDF1CBB98F7159887E1CF68811EF10F";
    public const int Rows = 20;
    // How far the picture sits in front of the film and the glass, toward the eye (units).
    const float Lift = 0.35f;
    // Longest edge allowed in the picture's tangent space before a triangle is split (the UVs are y/x and z/x: perspective,
    // so a long edge would bend the picture across it).
    const float MaxEdge = 0.035f;
    // The reticle, in degrees from the picture's centre: the gap, the arm's end, the bar's half width.
    const float ReticleGap = 0.35f, ReticleArm = 1.4f, ReticleHalfWidth = 0.08f;

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void Run(string[] args)
    {
        LegendaryExplorerCoreLib.InitLib(TaskScheduler.Default, null, null, [MEGame.LE2]);
        if (args.Length == 2 && args[0] == "--verify") { Verify(args[1]); return; }
        if (args.Length != 2) throw new ArgumentException("usage: <v055 mission> <v056 mission> | --verify <v056 mission>");
        if (Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(args[0]))) != V055) throw new InvalidDataException("Expected the v055 mission");
        using var p = MEPackageHandler.OpenMEPackage(args[0], forceLoadFromDisk: true);
        var pawn = p.Exports.Single(e => e.ClassName == "SFXVehicleHover_Content_DLC_00_Shared" && e.Parent?.InstancedFullPath == "TheWorld.PersistentLevel");
        var chassis = p.GetUExport(pawn.GetProperty<ObjectProperty>("Mesh").Value);
        var attachments = chassis.GetProperty<ArrayProperty<StructProperty>>("Attachments");
        ExportEntry Part(StructProperty a) => p.GetUExport(a.GetProp<ObjectProperty>("Component").Value);
        ExportEntry? Mesh(ExportEntry c) { var m = c.GetProperty<ObjectProperty>("StaticMesh"); return m == null || m.Value <= 0 ? null : p.GetUExport(m.Value); }
        if (attachments.Any(a => Part(a).ObjectName.Name is "HH56Scope" or "HH56Reticle")) throw new InvalidDataException("Already has the scope");
        var parts = attachments.Select(Part).Where(c => c.ClassName == "StaticMeshComponent").ToArray();
        var film = parts.Single(c => c.ObjectName.Name == "HH54Display" && Mesh(c)?.ObjectName.Name == "HH52_switched_upper_display");
        var glass = parts.Single(c => Mesh(c)?.ObjectName.Name == "MEVR_HH35_HHChunk005");
        var template = parts.Single(c => c.ObjectName.Instanced == "HH54FeedRow_0");
        foreach (var c in new[] { film, glass, template })
        {
            var link = attachments.Single(a => Part(a) == c);
            var loc = link.GetProp<StructProperty>("RelativeLocation");
            var x = loc.GetProp<FloatProperty>("X").Value; var z = loc.GetProp<FloatProperty>("Z").Value;
            if (MathF.Abs(x - 245.72f) > .01f || MathF.Abs(z - 112.17f) > .01f) throw new InvalidDataException($"{c.ObjectName}: not on the driver's eye");
        }

        // The windshield as seen from the eye: the film and the glass, split until no edge bends the picture.
        var source = new List<Corner>();
        source.AddRange(Triangles(Mesh(film)!));
        source.AddRange(Triangles(Mesh(glass)!));
        var fine = new List<Corner>();
        for (int i = 0; i < source.Count; i += 3) Split(source[i], source[i + 1], source[i + 2], fine, 0);
        float uMax = fine.Max(c => MathF.Abs(c.Point.Y / c.Point.X));
        float vTop = fine.Max(c => c.Point.Z / c.Point.X), vBottom = fine.Min(c => c.Point.Z / c.Point.X);
        var picture = new Picture(2 * uMax, vTop - vBottom, (vTop + vBottom) / 2);
        Console.WriteLine($"windshield: {source.Count / 3} triangles, {fine.Count / 3} after splitting; tan y/x within +-{uMax:F4}, z/x {vBottom:F4}..{vTop:F4}; picture {picture.Width:F4} x {picture.Height:F4} (aspect {picture.Width / picture.Height:F3}), centre z/x {picture.Centre:F4}");

        // One material instance shared by every row: the cockpit's own unlit textured material, the mod's render target in Texture.
        var surface = p.Exports.Single(e => e.InstancedFullPath == "HH43Shaders.HH43Surface_0");
        if (p.GetEntry(surface.GetProperty<ObjectProperty>("Parent").Value)?.ObjectName.Name != "HH43EmissiveTexturedMaterial") throw new InvalidDataException("HH43Surface_0's parent moved");
        var scope = EntryCloner.CloneEntry(surface);
        scope.ObjectName = new NameReference("HH56Scope");
        var red = p.Exports.Single(e => e.ClassName == "MaterialInstanceConstant" && e.ObjectName.Name == "HH43RedEmissive");

        ExportEntry ClonePart(string name, ExportEntry mesh, ExportEntry material)
        {
            var link = chassis.GetProperty<ArrayProperty<StructProperty>>("Attachments").Single(a => Part(a) == template);
            var c = EntryCloner.CloneEntry(template);
            c.ObjectName = p.GetNextIndexedName(name);
            link.GetProp<ObjectProperty>("Component").Value = c.UIndex;
            attachments.Add(link);
            c.WriteProperty(new ObjectProperty(mesh.UIndex, "StaticMesh"));
            c.WriteProperty(new ArrayProperty<ObjectProperty>([new ObjectProperty(material.UIndex)], "Materials"));
            c.WriteProperty(new BoolProperty(true, "HiddenGame"));
            c.WriteProperty(new BoolProperty(false, "CastShadow"));
            return c;
        }

        var meshTemplate = Mesh(template)!;
        float rowHeight = picture.Height / Rows;
        for (int row = 0; row < Rows; row++)
        {
            float top = vTop - row * rowHeight, bottom = row == Rows - 1 ? vBottom - 1e-3f : vTop - (row + 1) * rowHeight;
            if (row == 0) top += 1e-3f;
            var corners = new List<Corner>();
            for (int i = 0; i < fine.Count; i += 3)
            {
                var poly = new List<Corner> { fine[i], fine[i + 1], fine[i + 2] };
                poly = Clip(poly, c => c.Point.Z - bottom * c.Point.X);
                poly = Clip(poly, c => top * c.Point.X - c.Point.Z);
                for (int j = 1; j + 1 < poly.Count; j++)
                {
                    if (Vector3.Cross(poly[j].Point - poly[0].Point, poly[j + 1].Point - poly[0].Point).LengthSquared() < 1e-8f) continue;
                    corners.AddRange(Facing(poly[0], poly[j], poly[j + 1], picture));
                }
            }
            if (corners.Count == 0) throw new InvalidDataException($"Row {row} is empty");
            var asset = EntryCloner.CloneEntry(meshTemplate);
            asset.ObjectName = new NameReference($"HH56_Scope{row:D2}");
            Write(asset, corners, scope.UIndex);
            ClonePart("HH56Scope", asset, scope);
            Console.WriteLine($"row {row}: z/x {bottom:F4}..{top:F4}, {corners.Count / 3} triangles");
        }

        // The reticle: a cross a little in front of the picture where the picture's centre ray meets it.
        var centre = Vector3.Normalize(new Vector3(1, 0, picture.Centre));
        float depth = float.MaxValue;
        for (int i = 0; i < fine.Count; i += 3)
            if (Hit(centre, fine[i].Point, fine[i + 1].Point, fine[i + 2].Point) is float t && t < depth) depth = t;
        if (depth == float.MaxValue) throw new InvalidDataException("The picture's centre misses the windshield");
        float at = depth - Lift - 0.6f;
        var right = Vector3.UnitY;
        var up = Vector3.Normalize(Vector3.UnitZ - Vector3.Dot(Vector3.UnitZ, centre) * centre);
        float Span(float degrees) => at * MathF.Tan(degrees * MathF.PI / 180);
        var cross = new List<Corner>();
        void Bar(Vector3 along, Vector3 across)
        {
            float a0 = Span(ReticleGap), a1 = Span(ReticleArm), w = Span(ReticleHalfWidth);
            Vector3 o = centre * at;
            var q = new[] { o + along * a0 - across * w, o + along * a1 - across * w, o + along * a1 + across * w, o + along * a0 + across * w };
            foreach (var (a, b, c) in new[] { (q[0], q[1], q[2]), (q[0], q[2], q[3]) })
                cross.AddRange(Facing(new Corner(a, default, default, default), new Corner(b, default, default, default), new Corner(c, default, default, default), null));
        }
        Bar(right, up); Bar(-right, up); Bar(up, right); Bar(-up, right);
        var reticleMesh = EntryCloner.CloneEntry(meshTemplate);
        reticleMesh.ObjectName = new NameReference("HH56_Reticle");
        Write(reticleMesh, cross, red.UIndex);
        ClonePart("HH56Reticle", reticleMesh, red);
        Console.WriteLine($"reticle: {at:F1} units along the centre ray (the windshield at {depth:F1})");

        chassis.WriteProperty(attachments);
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(args[1]))!);
        p.Save(args[1], compress: true);
        File.WriteAllText(Path.ChangeExtension(args[1], ".scope.json"), JsonSerializer.Serialize(new
        {
            rows = Rows,
            pictureWidth = picture.Width,
            pictureHeight = picture.Height,
            aspect = picture.Width / picture.Height,
            centreZOverX = picture.Centre,
            reticleUnits = at,
            sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(args[1]))),
        }, new JsonSerializerOptions { WriteIndented = true }));
        Verify(args[1]);
    }

    record struct Picture(float Width, float Height, float Centre);
    public record struct Corner(Vector3 Point, Vector4 Tangent, Vector4 Normal, Vector2 UV);

    static List<Corner> Triangles(ExportEntry mesh)
    {
        var lod = ObjectBinary.From<StaticMesh>(mesh).LODModels.Single();
        var result = new List<Corner>();
        foreach (var index in lod.IndexBuffer)
        {
            var v = lod.VertexBuffer.VertexData[index];
            result.Add(new Corner(lod.PositionVertexBuffer.VertexData[index], (Vector4)v.TangentX, (Vector4)v.TangentZ, default));
        }
        if (result.Any(c => c.Point.X < 10)) throw new InvalidDataException($"{mesh.ObjectName}: a point beside or behind the eye");
        return result;
    }

    static Vector2 Tan(Vector3 p) => new(p.Y / p.X, p.Z / p.X);

    static void Split(Corner a, Corner b, Corner c, List<Corner> output, int depth)
    {
        float ab = Vector2.Distance(Tan(a.Point), Tan(b.Point)), bc = Vector2.Distance(Tan(b.Point), Tan(c.Point)), ca = Vector2.Distance(Tan(c.Point), Tan(a.Point));
        float longest = MathF.Max(ab, MathF.Max(bc, ca));
        if (longest <= MaxEdge || depth > 24) { output.Add(a); output.Add(b); output.Add(c); return; }
        // Split the longest edge in half and recurse on both halves (the winding kept).
        if (longest == ab) { var m = Mid(a, b); Split(a, m, c, output, depth + 1); Split(m, b, c, output, depth + 1); }
        else if (longest == bc) { var m = Mid(b, c); Split(a, b, m, output, depth + 1); Split(a, m, c, output, depth + 1); }
        else { var m = Mid(c, a); Split(a, b, m, output, depth + 1); Split(m, b, c, output, depth + 1); }
    }

    static Corner Mid(Corner a, Corner b) => Lerp(a, b, .5f);
    static Corner Lerp(Corner a, Corner b, float t) => new(Vector3.Lerp(a.Point, b.Point, t), Vector4.Lerp(a.Tangent, b.Tangent, t), Vector4.Lerp(a.Normal, b.Normal, t), default);

    static List<Corner> Clip(List<Corner> polygon, Func<Corner, float> inside)
    {
        var result = new List<Corner>(polygon.Count + 2);
        for (int i = 0; i < polygon.Count; i++)
        {
            var a = polygon[i]; var b = polygon[(i + 1) % polygon.Count];
            float da = inside(a), db = inside(b);
            if (da >= 0) result.Add(a);
            if (da * db < 0) result.Add(Lerp(a, b, da / (da - db)));
        }
        return result;
    }

    // Both windings of a triangle (whatever way the source faced), lifted toward the eye, normals toward and away from it, the
    // picture's UVs from each corner's own direction (the lift is along that direction, so it keeps them).
    static IEnumerable<Corner> Facing(Corner a, Corner b, Corner c, Picture? picture)
    {
        Corner Make(Vector3 p, bool toward)
        {
            var lifted = picture == null ? p : p - Vector3.Normalize(p) * Lift;
            var n = Vector3.Normalize(p) * (toward ? -1 : 1);
            var uv = picture is Picture q ? new Vector2(.5f + p.Y / p.X / q.Width, .5f - (p.Z / p.X - q.Centre) / q.Height) : new Vector2(.5f, .5f);
            return new Corner(lifted, new Vector4(0, 1, 0, 1), new Vector4(n, 1), uv);
        }
        yield return Make(a.Point, true); yield return Make(b.Point, true); yield return Make(c.Point, true);
        yield return Make(c.Point, false); yield return Make(b.Point, false); yield return Make(a.Point, false);
    }

    static float? Hit(Vector3 dir, Vector3 a, Vector3 b, Vector3 c)
    {
        var e1 = b - a; var e2 = c - a; var h = Vector3.Cross(dir, e2); float det = Vector3.Dot(e1, h);
        if (MathF.Abs(det) < 1e-9f) return null;
        float f = 1 / det; var s = -a; float u = f * Vector3.Dot(s, h); if (u < 0 || u > 1) return null;
        var q = Vector3.Cross(s, e1); float v = f * Vector3.Dot(dir, q); if (v < 0 || u + v > 1) return null;
        float t = f * Vector3.Dot(e2, q); return t > 0 ? t : null;
    }

    static void Write(ExportEntry mesh, List<Corner> corners, int material)
    {
        if (corners.Count is 0 or >= 65535) throw new InvalidDataException($"{mesh.ObjectName}: {corners.Count} corners");
        var data = ObjectBinary.From<StaticMesh>(mesh);
        var lod = data.LODModels.Single();
        var points = corners.Select(v => v.Point).ToArray();
        var lo = points.Aggregate(Vector3.Min); var hi = points.Aggregate(Vector3.Max);
        data.Bounds = new BoxSphereBounds { Origin = (hi + lo) / 2, BoxExtent = (hi - lo) / 2, SphereRadius = (hi - lo).Length() / 2 };
        data.BodySetup = 0; data.kDOPTreeME3UDKLE.Nodes = []; data.kDOPTreeME3UDKLE.Triangles = [];
        lod.RawTriangles = []; lod.Edges = []; lod.WireframeIndexBuffer = []; lod.ShadowTriangleDoubleSided = []; lod.AdjacencyIndexBuffer = [];
        lod.PositionVertexBuffer.VertexData = points;
        lod.NumVertices = lod.PositionVertexBuffer.NumVertices = lod.VertexBuffer.NumVertices = (uint)points.Length;
        lod.VertexBuffer.bUseFullPrecisionUVs = true; lod.VertexBuffer.NumTexCoords = 1; lod.VertexBuffer.Stride = 16;
        lod.VertexBuffer.VertexData = corners.Select(v => new Vertex { TangentX = (PackedNormal)v.Tangent, TangentZ = (PackedNormal)v.Normal, FullPrecisionUVs = [v.UV] }).ToArray();
        lod.ColorVertexBuffer.NumVertices = 0; lod.ColorVertexBuffer.VertexData = [];
        lod.IndexBuffer = Enumerable.Range(0, points.Length).Select(i => (ushort)i).ToArray();
        lod.Elements = [new StaticMeshElement { Material = material, MaterialIndex = 0, FirstIndex = 0, NumTriangles = (uint)corners.Count / 3, MinVertexIndex = 0, MaxVertexIndex = (uint)corners.Count - 1, Fragments = [new FragmentRange(0, corners.Count / 3)] }];
        mesh.WriteBinary(data);
    }

    static void Verify(string path)
    {
        using var p = MEPackageHandler.OpenMEPackage(path, forceLoadFromDisk: true);
        var pawn = p.Exports.Single(e => e.ClassName == "SFXVehicleHover_Content_DLC_00_Shared" && e.Parent?.InstancedFullPath == "TheWorld.PersistentLevel");
        var chassis = p.GetUExport(pawn.GetProperty<ObjectProperty>("Mesh").Value);
        var parts = chassis.GetProperty<ArrayProperty<StructProperty>>("Attachments").Select(a => p.GetUExport(a.GetProp<ObjectProperty>("Component").Value)).ToArray();
        var rows = parts.Where(c => c.ObjectName.Name == "HH56Scope").OrderBy(c => c.ObjectName.Number).ToArray();
        var reticle = parts.Where(c => c.ObjectName.Name == "HH56Reticle").ToArray();
        if (rows.Length != Rows || reticle.Length != 1 || parts.Length != 145 + Rows + 1) throw new InvalidDataException($"{rows.Length} rows, {reticle.Length} reticles, {parts.Length} attachments");
        var scope = p.Exports.Single(e => e.ClassName == "MaterialInstanceConstant" && e.ObjectName.Name == "HH56Scope");
        if (p.GetEntry(scope.GetProperty<ObjectProperty>("Parent").Value)?.ObjectName.Name != "HH43EmissiveTexturedMaterial" ||
            scope.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues")?.Any(t => t.GetProp<NameProperty>("ParameterName").Value == "Texture") != true)
            throw new InvalidDataException("The scope's material instance has no Texture over the unlit textured material");
        int triangles = 0;
        foreach (var c in rows.Append(reticle[0]))
        {
            if (c.GetProperty<BoolProperty>("HiddenGame")?.Value != true) throw new InvalidDataException($"{c.ObjectName} isn't hidden");
            var mats = c.GetProperty<ArrayProperty<ObjectProperty>>("Materials");
            var lod = ObjectBinary.From<StaticMesh>(p.GetUExport(c.GetProperty<ObjectProperty>("StaticMesh").Value)).LODModels.Single();
            if (mats?.Count != 1 || lod.Elements.Length != 1 || lod.Elements[0].Material != mats[0].Value || lod.Elements[0].EnableCollision ||
                lod.Elements[0].NumTriangles * 3 != lod.IndexBuffer.Length || lod.IndexBuffer.Max() >= lod.NumVertices)
                throw new InvalidDataException($"{c.ObjectName}: invalid geometry or material");
            if (c.ObjectName.Name == "HH56Scope")
            {
                if (mats[0].Value != scope.UIndex) throw new InvalidDataException($"{c.ObjectName}: not the scope's material");
                if (lod.VertexBuffer.VertexData.Any(v => v.FullPrecisionUVs[0].X < -.002f || v.FullPrecisionUVs[0].X > 1.002f || v.FullPrecisionUVs[0].Y < -.002f || v.FullPrecisionUVs[0].Y > 1.002f))
                    throw new InvalidDataException($"{c.ObjectName}: a UV outside the picture");
                triangles += (int)lod.Elements[0].NumTriangles;
            }
        }
        Console.WriteLine($"Verified {rows.Length} scope rows ({triangles} triangles, both windings), the reticle and the scope's material instance in {Path.GetFileName(path)}");
    }
}
