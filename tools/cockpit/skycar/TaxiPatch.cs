// SPDX-License-Identifier: GPL-3.0-only
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Textures;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using SharpGLTF.Schema2;
using NativeTexture = LegendaryExplorerCore.Unreal.Classes.Texture2D;
using TextureImage = LegendaryExplorerCore.Textures.Image;

internal static class TaxiPatch
{
    public static int ClearGlazing(IMEPackage package, string output)
    {
        var export = package.FindExport(Candidate);
        if (package.Game != MEGame.LE2 || export?.ClassName != "SkeletalMesh" || File.Exists(output))
            throw new InvalidDataException("Expected a new LE2 taxi test package.");
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var glass = mesh.LODModels.Single().Sections.Single(s =>
            package.GetEntry(mesh.Materials[s.MaterialIndex])?.ObjectName.Name.EndsWith("_MAT_3a",
                StringComparison.OrdinalIgnoreCase) == true);
        var count = glass.NumTriangles;
        glass.NumTriangles = 0;
        export.WriteBinary(mesh);
        package.Save(output, compress: true);
        using var check = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        if (ObjectBinary.From<SkeletalMesh>(check.FindExport(Candidate)).LODModels.Single().Sections
            .Single(s => s.MaterialIndex == glass.MaterialIndex).NumTriangles != 0)
            throw new InvalidDataException("Glazing draw section did not round-trip.");
        Console.WriteLine($"Disabled {count} triangles in the cooked glazing section.");
        return 0;
    }

    private const string Factory = "biochar_exp_part01_taxicab.biochar_exp_part01_taxicab";
    private const string StockMesh = "biog_veh_taxi.InGame.VEH_TXI_MDL";
    private const string Candidate = "MEVR_Skycar_Taxi";
    private const string MountName = Factory + ".SVehicleMesh";

    public static int Build(IMEPackage p, string source, string glb, string destination, bool attachCabin = false, bool stockFinishes = false)
    {
        if (File.Exists(destination) || Path.GetFullPath(source).Equals(Path.GetFullPath(destination), StringComparison.OrdinalIgnoreCase)
            || Path.GetFileName(source) != Path.GetFileName(destination) || p.Game != MEGame.LE2)
            throw new InvalidOperationException("The output must be a new, same-name LE2 workspace copy.");
        var archetype = p.FindExport(Factory);
        var mount = p.FindExport(MountName);
        var previous = p.FindExport(StockMesh);
        if (archetype?.ClassName != "SFXVehicleHover_TaxiCab" || mount?.ClassName != "SkeletalMeshComponent"
            || archetype.GetProperty<ObjectProperty>("Mesh")?.Value != mount.UIndex || previous?.ClassName != "SkeletalMesh")
            throw new InvalidDataException("Taxi archetype or native render component did not match.");
        var original = ObjectBinary.From<SkeletalMesh>(previous);
        var materials = new Dictionary<string, int>(StringComparer.Ordinal)
        {
            ["MEVR_Skycar_Body"] = original.Materials[0],
            ["MEVR_Skycar_Roof"] = original.Materials[1],
            ["MEVR_Skycar_Glass"] = original.Materials[2],
        };

        var gltf = ModelRoot.Load(glb);
        GLTF.QueryMeshes(gltf, out var skins, out var statics);
        if (attachCabin ? skins.Any() || statics.Count() != 1 : skins.Count() != 1 || statics.Any())
            throw new InvalidDataException("Unexpected skinned or static mesh count in the cabin export.");
        // Each prototype finish inherits the game's own skinned-mesh material and shader map. The near-field's four
        // (blender/export_taxi.py) only when the export has them: the lab's v013 export has the first six.
        var named = gltf.LogicalMaterials.Select(m => m.Name).ToHashSet(StringComparer.Ordinal);
        foreach (var (label, rgb) in new[]
        {
            ("MEVR_Skycar_Graphite", (R: (byte)55, G: (byte)52, B: (byte)51)),
            ("MEVR_Skycar_Satin", (R: (byte)126, G: (byte)117, B: (byte)105)),
            ("MEVR_Skycar_Amber", (R: (byte)244, G: (byte)126, B: (byte)38)),
            ("MEVR_Skycar_Leather", (R: (byte)60, G: (byte)60, B: (byte)63)),
            ("MEVR_Skycar_Stitch", (R: (byte)231, G: (byte)229, B: (byte)223)),
            ("MEVR_Skycar_Floor", (R: (byte)69, G: (byte)68, B: (byte)69)),
            ("MEVR_Skycar_Dash", (R: (byte)52, G: (byte)52, B: (byte)55)),
        }.Where((x, i) => i < 3 || named.Contains(x.Item1)))
        {
            var material = CreateSwatch(p, p.GetUExport(original.Materials[1]), label, rgb);
            materials.Add(label,material.UIndex);
        }
        if (named.Any(n => !materials.ContainsKey(n)))
            throw new InvalidDataException("Unknown material in the cabin export: " + string.Join(", ", named.Where(n => !materials.ContainsKey(n))));

        var originalAliases = new Dictionary<int, NameReference>();
        foreach (var (label, index) in materials.Where(x => original.Materials.Contains(x.Value)))
        {
            var entry = p.GetUExport(index);
            originalAliases.Add(index, entry.ObjectName);
            entry.ObjectName = label;
        }
        int beforeMesh = p.ExportCount;
        GLTF.ConvertGltfToMesh(gltf,p);
        foreach (var (index,name) in originalAliases)
            p.GetUExport(index).ObjectName = name;
        if (attachCabin)
        {
            var cabin = p.Exports.Skip(beforeMesh).Single(e=>e.ClassName=="StaticMesh");
            cabin.ObjectName = "MEVR_Skycar_Cabin";
            AttachCabin(p, archetype, mount, original, cabin, materials);
            Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
            p.Save(destination, compress:true);
            using var saved = MEPackageHandler.OpenMEPackage(destination, forceLoadFromDisk:true);
            using var untouched = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk:true);
            int[] changed = untouched.Exports.Where(e=>e.ClassName!="ShaderCache" &&
                !e.Data.AsSpan().SequenceEqual(saved.GetUExport(e.UIndex).Data)).Select(e=>e.UIndex).ToArray();
            if (!changed.SequenceEqual(new[]{ mount.UIndex }) ||
                saved.GetUExport(mount.UIndex).GetProperty<ObjectProperty>("SkeletalMesh")?.Value !=
                    untouched.GetUExport(mount.UIndex).GetProperty<ObjectProperty>("SkeletalMesh")?.Value)
                throw new InvalidDataException("Cabin patch modified stock vehicle data beyond the visual attachment.");
            var binding = saved.GetUExport(mount.UIndex).GetProperty<ArrayProperty<StructProperty>>("Attachments").Last();
            var component = saved.GetUExport(binding.GetProp<ObjectProperty>("Component").Value);
            if (component.GetProperty<ObjectProperty>("StaticMesh")?.Value != cabin.UIndex)
                throw new InvalidDataException("Cabin attachment failed round trip.");
            Console.WriteLine($"PASS static cabin attachment {component.InstancedFullPath}; stock skeletal mesh preserved.");
            return 0;
        }
        var replacement = p.Exports.Skip(beforeMesh).Single(e => e.ClassName == "SkeletalMesh");
        replacement.ObjectName = Candidate;
        var model = ObjectBinary.From<SkeletalMesh>(replacement);
        var map = original.RefSkeleton.Select((bone,i) => (Name: bone.Name.Instanced,i))
            .ToDictionary(k => k.Name, k => k.i, StringComparer.OrdinalIgnoreCase);
        int[] boneMap = model.RefSkeleton.Select(b => map[b.Name.Instanced]).ToArray();
        if (boneMap.Distinct().Count() != original.RefSkeleton.Length || model.LODModels.Length != 1)
            throw new InvalidDataException("Converted mesh did not preserve all stock bones.");
        var lod = model.LODModels[0];
        if (lod.NumVertices == 0 || lod.NumVertices > 65536 || lod.IndexBuffer.Any(i=>i>=lod.NumVertices)
            || lod.Sections.Length != materials.Count || model.Materials.Any(i => !materials.ContainsValue(i)))
            throw new InvalidDataException("Bad mesh indices, material assignments, or slot count.");
        // The slots in the fixed order the later passes count on (interior-build: 0 body, 1 roof, 2 glass, 3 graphite,
        // 4 satin, 5 amber, then the near-field's 6 leather, 7 stitch, 8 floor, 9 dash).
        int[] order = Labels.Where(materials.ContainsKey).Select(l => materials[l]).ToArray();
        if (!model.Materials.SequenceEqual(order))
            throw new InvalidDataException("The cabin export's material slots are out of order: " +
                string.Join(", ", model.Materials.Select(i => materials.First(m => m.Value == i).Key)));
        ushort Map(ushort index) => checked((ushort)boneMap[index]);
        lod.ActiveBoneIndices = lod.ActiveBoneIndices.Select(Map).Distinct().Order().ToArray();
        lod.RequiredBones = Enumerable.Range(0, original.RefSkeleton.Length).Select(i=>checked((byte)i)).ToArray();
        foreach (var chunk in lod.Chunks)
            chunk.BoneMap = chunk.BoneMap.Select(Map).ToArray();
        // Keep the exact runtime skeleton, bone name lookup, bounds-related collision data and sockets.
        original.LODModels = [lod];
        original.Materials = stockFinishes ? model.Materials.Select(i=>NativeFinish(i, materials)).ToArray() : model.Materials;
        var convertedProps = replacement.GetProperties();
        var props = previous.GetProperties();
        props.AddOrReplaceProp(convertedProps.First(q=>q.Name=="LODInfo"));
        replacement.WritePropertiesAndBinary(props,original);
        mount.WriteProperty(new ObjectProperty(replacement.UIndex,"SkeletalMesh"));
        Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
        p.Save(destination, compress: true);
        using var reopened = MEPackageHandler.OpenMEPackage(destination, forceLoadFromDisk:true);
        var confirmedMount = reopened.FindExport(MountName);
        var candidate = reopened.FindExport(Candidate);
        if (confirmedMount.GetProperty<ObjectProperty>("SkeletalMesh")?.Value != candidate.UIndex)
            throw new InvalidDataException("Saved factory render component does not reference the candidate.");
        var check = ObjectBinary.From<SkeletalMesh>(candidate);
        if (check.LODModels[0].IndexBuffer.Length != lod.IndexBuffer.Length ||
            !check.RefSkeleton.Select(b=>b.Name.Instanced).SequenceEqual(original.RefSkeleton.Select(b=>b.Name.Instanced)))
            throw new InvalidDataException("Skeleton or triangles did not round-trip.");
        using var input = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk:true);
        int originalExportCount = input.ExportCount;
        var changes = input.Exports.Take(originalExportCount)
            .Where(e => e.ClassName != "ShaderCache" && !e.Data.AsSpan().SequenceEqual(reopened.GetUExport(e.UIndex).Data))
            .Select(e => e.UIndex).ToArray();
        if (!changes.SequenceEqual(new[] {mount.UIndex}) ||
            !input.FindExport(StockMesh).Data.AsSpan().SequenceEqual(reopened.FindExport(StockMesh).Data))
            throw new InvalidDataException($"Unexpected existing exports changed: {string.Join(",",changes)}");
        // The writer relocates shader-cache file offsets. Compare actual shader programs and maps.
        foreach (var originalCache in input.Exports.Where(e=>e.ClassName=="ShaderCache"))
        {
            var left = ObjectBinary.From<ShaderCache>(originalCache);
            var right = ObjectBinary.From<ShaderCache>(reopened.GetUExport(originalCache.UIndex));
            var sameShaders = left.Shaders.Count == right.Shaders.Count &&
                left.Shaders.Zip(right.Shaders).All(pair => pair.First.Key == pair.Second.Key &&
                    pair.First.Value.ShaderByteCode.AsSpan().SequenceEqual(pair.Second.Value.ShaderByteCode));
            var sameMaps = left.MaterialShaderMaps.Select(x=>x.Value.ID).SequenceEqual(right.MaterialShaderMaps.Select(x=>x.Value.ID));
            if (!sameShaders || !sameMaps) throw new InvalidDataException("Shader cache contents changed.");
        }
        Console.WriteLine($"Verified {originalExportCount} original exports and identical shader programs and map IDs. Only the native factory mesh component gained a visual override.");
        Console.WriteLine($"PASS native taxi package: {check.RefSkeleton.Length} stock bones, {lod.NumVertices} vertices, {lod.IndexBuffer.Length/3} triangles, {lod.Sections.Length} material sections.");
        Console.WriteLine($"Bound {candidate.InstancedFullPath} #{candidate.UIndex} to {confirmedMount.InstancedFullPath} #{confirmedMount.UIndex}.");
        return 0;
    }

    private static void AttachCabin(IMEPackage p, ExportEntry taxi, ExportEntry mount,
        SkeletalMesh stock, ExportEntry cabin, IReadOnlyDictionary<string,int> knownMaterials)
    {
        var mesh = ObjectBinary.From<StaticMesh>(cabin);
        var lod = mesh.LODModels.Single();
        if (lod.NumVertices == 0 || lod.NumVertices>ushort.MaxValue || lod.IndexBuffer.Any(i=>i>=lod.NumVertices) ||
            lod.Elements.Length != knownMaterials.Count || lod.Elements.Any(e=>!knownMaterials.Values.Contains(e.Material)))
            throw new InvalidDataException("Cabin vertices, indices or materials did not convert correctly.");
        // Use the native material objects for this runtime pass. The cloned
        // material instances fail in LE2's material relevance calculation.
        foreach(var element in lod.Elements)
            element.Material = NativeFinish(element.Material, knownMaterials);
        cabin.WriteBinary(mesh);
        var root = stock.RefSkeleton.Single(b=>b.Name=="Chassis");
        if (MathF.Abs(root.Orientation.W)<.99999f) throw new InvalidDataException("Unexpected taxi chassis orientation.");
        var component = ExportCreator.CreateExport(p,"MEVR_SkycarCabin", "StaticMeshComponent",taxi);
        var componentProps = new PropertyCollection
        {
            new ObjectProperty(cabin.UIndex,"StaticMesh"), new BoolProperty(false,"CastShadow"),
            new BoolProperty(false,"bUseAsOccluder"), new BoolProperty(true,"bIgnoreHiddenActorsMembership"),
            new ObjectProperty(mount.GetProperty<ObjectProperty>("LightEnvironment")?.Value ?? 0,"LightEnvironment")
        };
        foreach(var flag in new[]{"CollideActors","BlockActors","BlockZeroExtent","BlockNonZeroExtent","BlockRigidBody","CanBlockCamera"})
            componentProps.AddOrReplaceProp(new BoolProperty(false,flag));
        component.WritePropertiesAndBinary(componentProps, StaticMeshComponent.Create());
        var attachments = mount.GetProperty<ArrayProperty<StructProperty>>("Attachments") ?? new("Attachments");
        attachments.Add(new StructProperty("Attachment",new PropertyCollection
        {
            new ObjectProperty(component.UIndex,"Component"),new NameProperty("Chassis","BoneName"),
            CommonStructs.Vector3Prop(-root.Position,"RelativeLocation"),
            CommonStructs.Vector3Prop(System.Numerics.Vector3.One,"RelativeScale"),
            new StructProperty("Rotator",new PropertyCollection
            {new IntProperty(0,"Pitch"),new IntProperty(0,"Yaw"),new IntProperty(0,"Roll")},"RelativeRotation",true)
        }));
        mount.WriteProperty(attachments);
        mount.WriteProperty(new BoolProperty(true,"HiddenGame"));
        mount.WriteProperty(new BoolProperty(true,"bUpdateSkelWhenNotRendered"));
    }

    private static readonly string[] Labels = ["MEVR_Skycar_Body", "MEVR_Skycar_Roof", "MEVR_Skycar_Glass", "MEVR_Skycar_Graphite",
        "MEVR_Skycar_Satin", "MEVR_Skycar_Amber", "MEVR_Skycar_Leather", "MEVR_Skycar_Stitch", "MEVR_Skycar_Floor", "MEVR_Skycar_Dash"];

    // Every finish of ours draws with the game's interior material here; interior-build gives each its own.
    private static int NativeFinish(int material, IReadOnlyDictionary<string,int> knownMaterials) =>
        knownMaterials.Where(m => m.Key is not ("MEVR_Skycar_Body" or "MEVR_Skycar_Roof" or "MEVR_Skycar_Glass"))
            .Any(m => m.Value == material) ? knownMaterials["MEVR_Skycar_Roof"] : material;

    private static ExportEntry CreateSwatch(IMEPackage p, ExportEntry source, string label, (byte R,byte G,byte B) rgb)
    {
        const int size = 16;
        var group = new NameReference("TEXTUREGROUP_Environment",1025);
        var tex = NativeTexture.CreateTexture(p,label+"_Diffuse",size,size,PixelFormat.DXT1,true,null,group);
        byte[] pixels = Enumerable.Range(0,size*size).SelectMany(_=>new[] {rgb.B,rgb.G,rgb.R}).ToArray();
        var native = new NativeTexture(tex);
        var texProps = tex.GetProperties();
        texProps.AddOrReplaceProp(new EnumProperty(group,"TextureGroup",p.Game,"LODGroup"));
        _ = native.Replace(TextureImage.LoadFromRaw(pixels,PixelFormat.RGB,size,size),texProps,
            isPackageStored:true,forcedNewFormat:PixelFormat.DXT1,forceMipping:true).ToArray();
        var data = ObjectBinary.From<UTexture2D>(tex);
        data.TextureGuid = Guid.NewGuid();
        tex.WriteBinary(data);
        var mat = EntryCloner.CloneEntry(source);
        mat.ObjectName = label;
        mat.idxLink = 0;
        var props = mat.GetProperties();
        var param = props.GetProp<ArrayProperty<StructProperty>>("TextureParameterValues")
            .Single(s=>s.GetProp<NameProperty>("ParameterName")?.Value.Instanced == "Diffuse_Map");
        param.GetProp<ObjectProperty>("ParameterValue").Value = tex.UIndex;
        props.AddOrReplaceProp(CommonStructs.GuidProp(Guid.NewGuid(),"m_Guid"));
        props.AddOrReplaceProp(CommonStructs.GuidProp(Guid.NewGuid(),"LightingGuid"));
        mat.WriteProperties(props);
        return mat;
    }
}


