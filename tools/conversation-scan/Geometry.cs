// SPDX-License-Identifier: GPL-3.0-only
// Private read-only spatial subset of static collision. Never include the output in a build.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Numerics;
using System.Runtime.InteropServices;
using System.Text.Json;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.ConversationScan;

internal static class Geometry
{
    static float[] Point(Vector3 p) => new[] {p.X,p.Y,p.Z};

    internal static Matrix4x4 ComponentTransform(ExportEntry actor, ExportEntry component)
    {
        var props = component.GetProperties();
        Vector3 translation = props.GetProp<StructProperty>("Translation") is {} v ? CommonStructs.GetVector3(v) : Vector3.Zero;
        Vector3 scale = props.GetProp<StructProperty>("Scale3D") is {} s ? CommonStructs.GetVector3(s) : Vector3.One;
        scale *= props.GetProp<FloatProperty>("Scale")?.Value ?? 1;
        var rotation = props.GetProp<StructProperty>("Rotation") is {} r ? CommonStructs.GetRotator(r) : default;
        return ActorUtils.ComposeLocalToWorld(translation,rotation,scale)
            * ActorUtils.GetLocalToWorld(actor);
    }

    static IEnumerable<(int,Matrix4x4)> Instances(ExportEntry actor)
    {
        if (actor.ClassName=="StaticMeshCollectionActor")
        {
            var collection = ObjectBinary.From<StaticMeshCollectionActor>(actor);
            if (collection.Components==null) yield break;
            for (int i=0;i<collection.Components.Count;i++)
                yield return (collection.Components[i],collection.LocalToWorldTransforms[i]);
        }
        else if (actor.GetProperty<ObjectProperty>("StaticMeshComponent")?.Value is >0 and int id)
            yield return (id,ComponentTransform(actor,actor.FileRef.GetUExport(id)));
    }

    internal static int Run(string folder, string output, string spec)
    {
        InspectionContext.Initialize();
        using var input = JsonDocument.Parse(File.ReadAllText(spec));
        var region = input.RootElement;
        var names = region.GetProperty("packages").EnumerateArray().Select(i => i.GetString()).ToArray();
        Vector3 Read(string field)
        {
            float[] v = region.GetProperty(field).EnumerateArray().Select(i => i.GetSingle()).ToArray();
            if (v.Length!=3 || !v.All(float.IsFinite)) throw new InvalidDataException(field);
            return new Vector3(v);
        }
        Vector3 lo = Read("min"), hi = Read("max");
        if (Vector3.Min(lo,hi)!=lo || names.Length==0 || names.Distinct(StringComparer.OrdinalIgnoreCase).Count()!=names.Length ||
            names.Any(n => string.IsNullOrEmpty(n) || n!=Path.GetFileName(n) || !n.EndsWith(".pcc",StringComparison.OrdinalIgnoreCase)))
            throw new InvalidDataException("Invalid geometry region or package names");
        bool Outside(Vector3 a, Vector3 b) => a.X>hi.X || a.Y>hi.Y || a.Z>hi.Z || b.X<lo.X || b.Y<lo.Y || b.Z<lo.Z;
        using var stream = new FileStream(output,FileMode.CreateNew,FileAccess.Write);
        using var writer = new StreamWriter(new GZipStream(stream,CompressionLevel.Fastest));
        void Write(object record) => writer.WriteLine(JsonSerializer.Serialize(record));
        Write(new {kind="region",game=Program.GameName, min=Point(lo),max=Point(hi),packages=names});
        int meshes=0, triangles=0, triggers=0, missing=0, empty=0, noHull=0, noReference=0;
        // Imported meshes can be in the persistent package or a sibling sublevel.
        // Never resolve a short name or choose between multiple candidate providers.
        var sources = new Dictionary<string,string>(StringComparer.OrdinalIgnoreCase);
        foreach (string file in names)
        {
            using IMEPackage package = InspectionContext.Open(Path.Combine(folder,file));
            foreach (var e in package.Exports.Where(e=>e.ClassName=="StaticMesh"))
                if (!sources.TryAdd(e.InstancedFullPath,file)) sources[e.InstancedFullPath]=null;
        }
        var unresolved = new HashSet<string>();
        foreach (string file in names)
        {
            using IMEPackage package = InspectionContext.Open(Path.Combine(folder,file));
            var cache = new Dictionary<int,StaticMesh>();
            var imports = package.Imports.Where(i=>i.ClassName=="StaticMesh")
                .GroupBy(i=>sources.GetValueOrDefault(i.InstancedFullPath));
            foreach (var group in imports.Where(g=>g.Key!=null))
            {
                using IMEPackage other = InspectionContext.Open(Path.Combine(folder,group.Key));
                foreach (var i in group)
                    cache[i.UIndex]=ObjectBinary.From<StaticMesh>(other.FindExport(i.InstancedFullPath));
            }
            var touched = package.Exports.Where(e => (e.ClassName is "SeqEvent_Touch" or "SFXSeqEvt_Touch") &&
                e.GetProperty<BoolProperty>("bEnabled")?.Value!=false)
                .Select(e => e.GetProperty<ObjectProperty>("Originator")?.Value ?? 0).ToHashSet();
            foreach (var actor in package.Exports.Where(e => e.Parent?.ClassName=="Level"))
            {
                string name = actor.ObjectName.Instanced;
                if (actor.ClassName is "StaticMeshCollectionActor" or "StaticMeshActor")
                {
                    if (actor.GetProperty<BoolProperty>("bCollideActors")?.Value==false ||
                        actor.GetProperty<BoolProperty>("bBlockActors")?.Value==false) continue;
                    foreach (var (component,matrix) in Instances(actor))
                    {
                        if (component<=0) continue;
                        var props = package.GetUExport(component).GetProperties();
                        if (props.GetProp<BoolProperty>("CollideActors")?.Value==false ||
                            props.GetProp<BoolProperty>("BlockActors")?.Value==false ||
                            props.GetProp<BoolProperty>("BlockZeroExtent")?.Value==false) continue;
                        int id = props.GetProp<ObjectProperty>("StaticMesh")?.Value ?? 0;
                        if (id==0) { noReference++; continue; }
                        if (id<=0 && !cache.ContainsKey(id))
                        {
                            missing++;
                            if (id<0) unresolved.Add(package.GetEntry(id).InstancedFullPath);
                            continue;
                        }
                        if (!cache.TryGetValue(id,out var mesh))
                            cache[id] = mesh = ObjectBinary.From<StaticMesh>(package.GetUExport(id));
                        var origin = Vector3.Transform(mesh.Bounds.Origin,matrix);
                        float radius = mesh.Bounds.SphereRadius * MathF.Sqrt(
                            matrix.M11*matrix.M11+matrix.M12*matrix.M12+matrix.M13*matrix.M13+
                            matrix.M21*matrix.M21+matrix.M22*matrix.M22+matrix.M23*matrix.M23+
                            matrix.M31*matrix.M31+matrix.M32*matrix.M32+matrix.M33*matrix.M33);
                        if (Outside(origin-new Vector3(radius),origin+new Vector3(radius))) continue;
                        var faces = mesh.kDOPTreeME3UDKLE.Triangles;
                        if (faces.Length==0) { empty++; continue; }
                        var vertices = mesh.LODModels[0].PositionVertexBuffer.VertexData;
                        var points = new List<Vector3>();
                        foreach (var face in faces)
                        {
                            Vector3 a=Vector3.Transform(vertices[face.Vertex1],matrix);
                            Vector3 b=Vector3.Transform(vertices[face.Vertex2],matrix);
                            Vector3 c=Vector3.Transform(vertices[face.Vertex3],matrix);
                            if (Outside(Vector3.Min(a,Vector3.Min(b,c)),Vector3.Max(a,Vector3.Max(b,c)))) continue;
                            points.Add(a); points.Add(b); points.Add(c);
                        }
                        if (points.Count==0) continue;
                        meshes++;
                        triangles+=points.Count/3;
                        Write(new {kind="mesh", file,name,component,asset=package.GetEntry(id).InstancedFullPath,
                            xyz=Convert.ToBase64String(MemoryMarshal.AsBytes(CollectionsMarshal.AsSpan(points)))});
                    }
                }
                else if (actor.ClassName.EndsWith("TriggerVolume",StringComparison.Ordinal))
                {
                    int id = actor.GetProperty<ObjectProperty>("CollisionComponent")?.Value ??
                             actor.GetProperty<ObjectProperty>("BrushComponent")?.Value ?? 0;
                    var hulls = id>0 ? package.GetUExport(id).GetProperty<StructProperty>("BrushAggGeom")?
                        .GetProp<ArrayProperty<StructProperty>>("ConvexElems") : null;
                    if (hulls==null || hulls.Count==0) { noHull++; continue; }
                    var matrix = ComponentTransform(actor,package.GetUExport(id));
                    var parts = new List<float[][]>();
                    foreach (var hull in hulls)
                    {
                        var data = hull.GetProp<ArrayProperty<StructProperty>>("VertexData");
                        if (data==null || data.Count<4) { noHull++; continue; }
                        var points = data.Select(v=>Vector3.Transform(CommonStructs.GetVector3(v),matrix)).ToArray();
                        if (!Outside(points.Aggregate(Vector3.Min),points.Aggregate(Vector3.Max)))
                            parts.Add(points.Select(Point).ToArray());
                    }
                    if (parts.Count==0) continue;
                    triggers++;
                    Write(new {kind="trigger",file,name,touch=touched.Contains(actor.UIndex),parts});
                }
            }
        }
        var summary = new {kind="end",meshes,triangles,triggers,missing,empty,noHull,noReference,unresolved};
        Write(summary);
        Console.WriteLine($"Meshes {meshes}, triangles {triangles}, triggers {triggers}, unresolved components {missing}, empty meshes {empty}, missing hulls {noHull}.");
        return 0;
    }
}
