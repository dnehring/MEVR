// SPDX-License-Identifier: GPL-3.0-only
using System.Numerics;
using System.Text.Json;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Textures;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using NativeTexture = LegendaryExplorerCore.Unreal.Classes.Texture2D;

internal static class SteeringHubPatch
{
    private const string TaxiMesh = "MEVR_Skycar_Taxi";
    private const float PointsPerCentimetre = 100f;
    private const int HubFaces = 4080;

    private static Dictionary<Triangle, Vector3[]> ReadHub(string path) =>
        JsonSerializer.Deserialize<float[][][]>(File.ReadAllBytes(path))!
            .Select(tri => tri.Select(Point).ToArray())
            .ToDictionary(tri => Key(tri[0], tri[1], tri[2]));

    private static Vector3 Point(float[] values) => new(values[0], values[1], values[2]);

    private readonly record struct Triangle((int, int, int) A, (int, int, int) B, (int, int, int) C);

    private static Triangle Key(Vector3 a, Vector3 b, Vector3 c)
    {
        static (int, int, int) Grid(Vector3 p) =>
            ((int)MathF.Round(p.X * PointsPerCentimetre), (int)MathF.Round(p.Y * PointsPerCentimetre),
             (int)MathF.Round(p.Z * PointsPerCentimetre));
        var points = new[] {Grid(a), Grid(b), Grid(c)};
        Array.Sort(points);
        return new(points[0], points[1], points[2]);
    }

    public static int Probe(IMEPackage package, string hubFaces)
    {
        var export = package.FindExport(TaxiMesh);
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var lod = mesh.LODModels.Single();
        var info = export.GetProperty<ArrayProperty<StructProperty>>("LODInfo").Single().Properties;
        Console.WriteLine("LOD materials: " + string.Join(", ", info.GetProp<ArrayProperty<IntProperty>>("LODMaterialMap").Select(item => item.Value)));
        Console.WriteLine("LOD shadow flags: " + string.Join(", ", info.GetProp<ArrayProperty<BoolProperty>>("bEnableShadowCasting").Select(item => item.Value)));
        var hub = ReadHub(hubFaces);
        Console.WriteLine($"Authored distinct faces: {hub.Count}, chassis {mesh.RefSkeleton[0].Position}, vertices {lod.NumVertices}, draw index count {lod.IndexBuffer.Length}");
        foreach (var section in lod.Sections)
        {
            int matched = 0;
            for (int j = 0; j < section.NumTriangles; j++)
            {
                int index = (int)section.BaseIndex + 3 * j;
                var v = lod.VertexBufferGPUSkin.VertexData;
                var tri = Key(v[lod.IndexBuffer[index]].Position, v[lod.IndexBuffer[index + 1]].Position, v[lod.IndexBuffer[index + 2]].Position);
                if (hub.ContainsKey(tri)) matched++;
            }
            Console.WriteLine($"Slot {section.MaterialIndex} chunk {section.ChunkIndex} start {section.BaseIndex} faces {section.NumTriangles}, hub {matched} {package.GetEntry(mesh.Materials[section.MaterialIndex])?.ObjectName}");
        }
        return 0;
    }

    public static int Build(IMEPackage package, string source, string assets, string output)
    {
        if (package.Game != MEGame.LE2 || File.Exists(output) ||
            Path.GetFileName(source) != Path.GetFileName(output))
            throw new InvalidDataException("Use a fresh same-name LE2 output.");
        var taxiExport = package.FindExport(TaxiMesh);
        var mesh = ObjectBinary.From<SkeletalMesh>(taxiExport);
        var lod = mesh.LODModels.Single();
        var expected = ReadHub(Path.Combine(assets, "hub-triangles.json"));
        if (expected.Count != HubFaces) throw new InvalidDataException("Unexpected authored hub triangle count.");
        var matching = lod.Sections.Select(section =>
        {
            var indices = new List<int>();
            for (int t = 0; t < section.NumTriangles; t++)
            {
                int start = (int)section.BaseIndex + t * 3;
                var p = Coordinates(lod, start);
                if (expected.ContainsKey(Key(p[0], p[1], p[2]))) indices.Add(start);
            }
            return (Section: section, Indices: indices);
        }).Where(match => match.Indices.Count > 0).Single();
        var selected = matching.Indices.ToHashSet();
        foreach (int at in selected)
        {
            var p = Coordinates(lod, at);
            if (!expected.Remove(Key(p[0], p[1], p[2])))
                throw new InvalidDataException("Cooked hub includes duplicate faces.");
        }
        if (expected.Count > 12)
            throw new InvalidDataException("The installed hub geometry differs from the authored source.");
        var roof = matching.Section;
        int first = (int)roof.BaseIndex;
        foreach (var points in expected.Values)
        {
            int index = Enumerable.Range(0, roof.NumTriangles).Select(t => first + 3 * t)
                .Where(at => !selected.Contains(at)).Single(at =>
                    points.All(point => Coordinates(lod, at).Any(native => Vector3.DistanceSquared(point, native) < .0001f)));
            selected.Add(index);
        }
        if (selected.Count != HubFaces || package.GetEntry(mesh.Materials[roof.MaterialIndex])?.ObjectName.Name != "CIN_VEH_AsariCar_Skel_MAT_2b")
            throw new InvalidDataException("The fixed hub was not isolated within the cooked roof-material section.");

        var material = BuildHubMaterial(package, package.GetUExport(mesh.Materials[roof.MaterialIndex]),
            FloorPatch.LoadAtlas(Path.Combine(assets, "Hub_BaseColor.png")));
        var oldIndices = lod.IndexBuffer;
        var ordered = Enumerable.Range(0, roof.NumTriangles).Select(t => first + 3 * t).ToArray();
        int afterRoof = first + roof.NumTriangles * 3;
        lod.IndexBuffer = oldIndices.ToArray();
        int target = first;
        foreach (int face in ordered.Where(at => !selected.Contains(at)))
        {
            oldIndices.AsSpan(face, 3).CopyTo(lod.IndexBuffer.AsSpan(target, 3));
            target += 3;
        }
        oldIndices.AsSpan(afterRoof).CopyTo(lod.IndexBuffer.AsSpan(target));
        int hubStart = target + oldIndices.Length - afterRoof;
        target = hubStart;
        foreach (int face in ordered.Where(selected.Contains))
        {
            oldIndices.AsSpan(face, 3).CopyTo(lod.IndexBuffer.AsSpan(target, 3));
            target += 3;
        }
        roof.NumTriangles -= selected.Count;
        foreach (var section in lod.Sections.Where(section => section.BaseIndex >= afterRoof))
            section.BaseIndex -= (uint)(selected.Count * 3);
        var hub = new SkelMeshSection
        {
            MaterialIndex = checked((ushort)mesh.Materials.Length),
            ChunkIndex = roof.ChunkIndex,
            BaseIndex = (uint)hubStart,
            NumTriangles = selected.Count
        };
        // The replacement section draws from the same original vertex/chassis chunk.
        var sections = lod.Sections.ToList();
        int sectionIndex = sections.IndexOf(roof);
        sections.Add(hub);
        lod.Sections = sections.ToArray();
        mesh.Materials = [..mesh.Materials, material.UIndex];

        var props = taxiExport.GetProperties();
        var info = props.GetProp<ArrayProperty<StructProperty>>("LODInfo").Single().Properties;
        var map = info.GetProp<ArrayProperty<IntProperty>>("LODMaterialMap");
        if (map is { Count: > 0 })
        {
            if (!map.Select(x => x.Value).SequenceEqual(Enumerable.Range(0, lod.Sections.Length - 1)))
                throw new InvalidDataException("Unexpected LOD material remap.");
            map.Add(new IntProperty(hub.MaterialIndex));
        }
        var shadow = info.GetProp<ArrayProperty<BoolProperty>>("bEnableShadowCasting");
        if (shadow is { Count: > 0 })
        {
            if (shadow.Count != lod.Sections.Length - 1) throw new InvalidDataException("Unexpected LOD shadow flag count.");
            shadow.Add(new BoolProperty(shadow[sectionIndex].Value));
        }
        taxiExport.WritePropertiesAndBinary(props, mesh);
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        package.Save(output, compress: true);

        using var baseline = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk: true);
        using var reopened = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        var changed = baseline.Exports.Where(entry => entry.ClassName != "ShaderCache" &&
            !entry.Data.AsSpan().SequenceEqual(reopened.GetUExport(entry.UIndex).Data)).Select(entry => entry.UIndex).ToArray();
        var read = ObjectBinary.From<SkeletalMesh>(reopened.GetUExport(taxiExport.UIndex));
        var readLod = read.LODModels.Single();
        var readHub = readLod.Sections.Single(section => read.Materials[section.MaterialIndex] == material.UIndex);
        if (!changed.SequenceEqual(new[] {taxiExport.UIndex}) || readHub.NumTriangles != HubFaces ||
            readHub.ChunkIndex != roof.ChunkIndex || readHub.BaseIndex != hub.BaseIndex ||
            !readLod.IndexBuffer.AsSpan().SequenceEqual(lod.IndexBuffer) ||
            readLod.NumVertices != lod.NumVertices || readLod.Sections.Single(section => section.MaterialIndex == 2).NumTriangles != 0)
            throw new InvalidDataException("Native hub material binding or protected package data failed readback.");
        Console.WriteLine($"Verified {HubFaces} original hub triangles in their own satin material section. The native vertex buffers and chassis are reused.");
        return 0;
    }

    private static Vector3[] Coordinates(StaticLODModel lod, int index) =>
        [lod.VertexBufferGPUSkin.VertexData[lod.IndexBuffer[index]].Position,
         lod.VertexBufferGPUSkin.VertexData[lod.IndexBuffer[index + 1]].Position,
         lod.VertexBufferGPUSkin.VertexData[lod.IndexBuffer[index + 2]].Position];

    private static ExportEntry BuildHubMaterial(IMEPackage package, ExportEntry source, Image diffuse)
    {
        var baseTexture = CreateTexture(package, "MEVR_Skycar_Hub_Diff", diffuse, srgb: true);
        var normal = CreateTexture(package, "MEVR_Skycar_Hub_Normal", Flat(128, 128, 255), srgb: false);
        var specular = CreateTexture(package, "MEVR_Skycar_Hub_Spec", Flat(0, 16, 0), srgb: false);
        var masks = CreateTexture(package, "MEVR_Skycar_Hub_Masks", Flat(0, 0, 0), srgb: false);
        var material = EntryCloner.CloneEntry(source);
        material.ObjectName = "MEVR_Skycar_Hub_Mat";
        material.idxLink = 0;
        material.ExportFlags &= ~UnrealFlags.EExportFlags.ForcedExport;
        var props = material.GetProperties();
        var textures = props.GetProp<ArrayProperty<StructProperty>>("TextureParameterValues");
        foreach (var (name, texture) in new[] {("Diffuse_Map", baseTexture), ("Normal_Map", normal),
            ("Specular_Stack", specular), ("Mask_Stack", masks)})
            textures.Single(p => p.GetProp<NameProperty>("ParameterName").Value.Instanced == name)
                .GetProp<ObjectProperty>("ParameterValue").Value = texture.UIndex;
        foreach (var p in props.GetProp<ArrayProperty<StructProperty>>("ScalarParameterValues")
            .Where(p => p.GetProp<NameProperty>("ParameterName").Value.Instanced is "Light Intensity" or "VEH_ROV_ALL_Cube_Add_Value"))
            p.GetProp<FloatProperty>("ParameterValue").Value = 0;
        props.AddOrReplaceProp(CommonStructs.GuidProp(Guid.NewGuid(), "m_Guid"));
        props.AddOrReplaceProp(CommonStructs.GuidProp(Guid.NewGuid(), "LightingGuid"));
        material.WriteProperties(props);
        return material;
    }

    internal static Image Flat(byte r, byte g, byte b) =>
        Image.LoadFromRaw(Enumerable.Range(0, 16 * 16).SelectMany(_ => new[] {b,g,r}).ToArray(), PixelFormat.RGB, 16, 16);

    internal static ExportEntry CreateTexture(IMEPackage package, string name, Image pixels, bool srgb)
    {
        var group = new NameReference("TEXTUREGROUP_Environment", 1025);
        var export = NativeTexture.CreateTexture(package, name, pixels.mipMaps[0].origWidth,
            pixels.mipMaps[0].origHeight, PixelFormat.DXT1, true, null, group);
        var props = export.GetProperties();
        props.AddOrReplaceProp(new BoolProperty(srgb, "SRGB"));
        var texture = new NativeTexture(export);
        texture.Replace(pixels, props, isPackageStored: true, forcedNewFormat: PixelFormat.DXT1, forceMipping: true);
        var binary = ObjectBinary.From<UTexture2D>(export);
        binary.TextureGuid = Guid.NewGuid();
        export.WriteBinary(binary);
        return export;
    }
}
