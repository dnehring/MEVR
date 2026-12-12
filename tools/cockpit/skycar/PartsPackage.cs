// SPDX-License-Identifier: GPL-3.0-only
// Our own skycab parts as a package of our own (research/130 step 2, the owner 2026-12-10/11): no game object in it. The
// parts are blender/export_taxi.py --parts's parts.glb (only our objects, in the taxi's component space, one static mesh);
// each material slot is a MaterialInstanceConstant whose parent is an *import* of the game's own static car instance
// (biog_apl_veh_ambient01_l.AsariCinematic.CIN_VEH_AsariCar_Static_MAT_2a, in the player's chase package, over
// Cinematice_Car_MASTER_MAT): the game's shader, our textures and numbers. The mod loads the package in the chase and puts
// the mesh on the taxi's Chassis bone beside the cutscene car (game/SkycarShell).
//
//   mevr-skycar parts-build <parts.glb> <nearfield folder> <the stock chase .pcc> <out\BIOG_MEVR_Skycab.pcc> [--restyle <table .inc>]
//
// --restyle appends the section the host fills with the game's console faces (Restyle.cs, research/130 5g).
//
// The stock package is only read: for the parent instance's parameter GUIDs and to check the parent is where the import
// says. The finishes are the interior pass's (InteriorMaterials' Settings defaults and the export's finishes.json).

using System.Text.Json;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using SharpGLTF.Schema2;
using Image = LegendaryExplorerCore.Textures.Image;
using PixelFormat = LegendaryExplorerCore.Textures.PixelFormat;



internal static class PartsPackage
{
    public const string MeshName = "MEVR_Skycab_Parts";
    private const string ParentPackage = "biog_apl_veh_ambient01_l";
    private const string ParentGroup = "AsariCinematic";
    private const string ParentName = "CIN_VEH_AsariCar_Static_MAT_2a";
    private const int TrimSpecB = 199;   // the game interior's Specular_Stack B (at 0 every finish renders a pale grey-blue)

    public static int Build(string glbPath, string nearField, string stockChase, string output, string? restyleTable = null)
    {
        if (!string.Equals(Path.GetExtension(output), ".pcc", StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("The output is a .pcc (its file name is the package's name).");
        using var stock = MEPackageHandler.OpenMEPackage(stockChase, forceLoadFromDisk: true);
        var parentInStock = stock.FindExport($"{ParentPackage}.{ParentGroup}.{ParentName}")
            ?? throw new InvalidDataException($"No {ParentPackage}.{ParentGroup}.{ParentName} in {stockChase}: not the chase package?");
        var parentProps = parentInStock.GetProperties();
        Guid ParamGuid(string array, string name) =>
            parentProps.GetProp<ArrayProperty<StructProperty>>(array)?
                .FirstOrDefault(p => p.GetProp<NameProperty>("ParameterName").Value.Instanced == name)?
                .GetProp<StructProperty>("ExpressionGUID") is { } g ? CommonStructs.GetGuid(g) : Guid.Empty;

        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        File.Delete(output);
        using var pcc = MEPackageHandler.CreateAndOpenPackage(output, MEGame.LE2, forceLoadFromDisk: true);
        IEntry outer = ExportCreator.CreatePackageImport(pcc, ParentPackage, null);
        IEntry group = ExportCreator.CreatePackageImport(pcc, ParentGroup, outer);
        IEntry parent = ExportCreator.CreateImport(pcc, "MaterialInstanceConstant", ParentName, group);

        static void Loadable(ExportEntry e) =>
            e.ObjectFlags = UnrealFlags.EObjectFlags.Public | UnrealFlags.EObjectFlags.LoadForClient | UnrealFlags.EObjectFlags.LoadForServer
                | UnrealFlags.EObjectFlags.LoadForEdit | UnrealFlags.EObjectFlags.Standalone;
        ExportEntry Texture(string name, Image image, bool srgb, bool normal = false)
        {
            var t = normal ? InteriorMaterials.CreateTexture(pcc, name, image, PixelFormat.BC5, srgb: false)
                           : SteeringHubPatch.CreateTexture(pcc, name, image, srgb);
            Loadable(t);
            return t;
        }
        ExportEntry Instance(string name, (string Param, ExportEntry Texture)[] textures, (string Param, float Value)[] scalars)
        {
            var mic = ExportCreator.CreateExport(pcc, new NameReference(name, 0), "MaterialInstanceConstant", indexed: false);
            Loadable(mic);
            var props = mic.GetProperties();
            props.AddOrReplaceProp(new ObjectProperty(parent.UIndex, "Parent"));
            if (textures.Length > 0)
                props.AddOrReplaceProp(new ArrayProperty<StructProperty>(textures.Select(t => new StructProperty("TextureParameterValue", new PropertyCollection
                {
                    CommonStructs.GuidProp(ParamGuid("TextureParameterValues", t.Param), "ExpressionGUID"),
                    new NameProperty(t.Param, "ParameterName"),
                    new ObjectProperty(t.Texture.UIndex, "ParameterValue"),
                })).ToArray(), "TextureParameterValues"));
            if (scalars.Length > 0)
                props.AddOrReplaceProp(new ArrayProperty<StructProperty>(scalars.Select(s => new StructProperty("ScalarParameterValue", new PropertyCollection
                {
                    CommonStructs.GuidProp(ParamGuid("ScalarParameterValues", s.Param), "ExpressionGUID"),
                    new NameProperty(s.Param, "ParameterName"),
                    new FloatProperty(s.Value, "ParameterValue"),
                })).ToArray(), "ScalarParameterValues"));
            props.AddOrReplaceProp(CommonStructs.GuidProp(Guid.NewGuid(), "m_Guid"));
            props.AddOrReplaceProp(CommonStructs.GuidProp(Guid.NewGuid(), "LightingGuid"));
            mic.WriteProperties(props);
            return mic;
        }

        using var file = File.OpenRead(Path.Combine(nearField, "finishes.json"));
        var finishes = JsonDocument.Parse(file).RootElement;
        int[] Rgb(string part) => finishes.GetProperty(part).GetProperty("srgb").EnumerateArray().Select(e => e.GetInt32()).ToArray();
        var flatNormal = Texture("MEVR_Skycab_Flat_Normal", SteeringHubPatch.Flat(128, 128, 255), srgb: false, normal: true);
        var noMask = Texture("MEVR_Skycab_No_Mask", SteeringHubPatch.Flat(0, 0, 0), srgb: false);
        (string, float)[] noLight = [("VEH_ROV_ALL_Cube_Add_Value", 0f), ("Light Intensity", 0f)];
        // research/130 5g (step 4): the cube's add term at 0 still left the parent's Reflection_Map, and the city streaked across
        // our dash in the game. Our own finishes take a black one.
        var noReflection = Texture("MEVR_Skycab_No_Reflection", SteeringHubPatch.Flat(0, 0, 0), srgb: true);
        ExportEntry Finish(string label, int[] rgb, float spec, int seed, float grain) => Instance($"MEVR_Skycar_{label}",
            [("Diffuse_Map", Texture($"MEVR_Skycab_{label}_Diff", InteriorMaterials.Grain(rgb, seed, grain), srgb: true)),
             ("Specular_Stack", Texture($"MEVR_Skycab_{label}_Spec", SteeringHubPatch.Flat(0, InteriorMaterials.Srgb(spec), TrimSpecB), srgb: true)),
             ("Normal_Map", flatNormal), ("Mask_Stack", noMask), ("Reflection_Map", noReflection)], noLight);
        ExportEntry Baked(string label, string diffuse, string normal, float spec) => Instance($"MEVR_Skycar_{label}",
            [("Diffuse_Map", Texture($"MEVR_Skycab_{label}_Diff", InteriorMaterials.LoadBake(Path.Combine(nearField, diffuse), normal: false), srgb: true)),
             ("Normal_Map", Texture($"MEVR_Skycab_{label}_Norm", InteriorMaterials.LoadBake(Path.Combine(nearField, normal), normal: true), srgb: false, normal: true)),
             ("Specular_Stack", Texture($"MEVR_Skycab_{label}_Spec", SteeringHubPatch.Flat(0, InteriorMaterials.Srgb(spec), TrimSpecB), srgb: true)),
             ("Mask_Stack", noMask), ("Reflection_Map", noReflection)], noLight);

        var gltf = ModelRoot.Load(glbPath);
        var labels = gltf.LogicalMaterials.Select(m => m.Name).ToHashSet(StringComparer.Ordinal);
        var made = new List<string>();
        void Need(string label, Func<ExportEntry> make) { if (labels.Contains($"MEVR_Skycar_{label}")) { make(); made.Add(label); } }
        // Graphite (the gauge barrels, the inserts, the vents' insets): one of our finishes since research/130 5g. As an instance
        // of the game's master with no textures of its own it sampled the game's texture atlas through our UVs: noise on the gauges.
        Need("Graphite", () => Finish("Graphite", [40, 42, 46], 0.025f, 31, 2f));
        Need("Satin", () => Finish("Satin", [72, 72, 75], 0.085f, 23, 2f));
        Need("Amber", () => Finish("Amber", [150, 72, 22], 0.10f, 37, 2f));
        Need("Leather", () => Finish("Leather", Rgb("leather"), 0.035f, 41, 3f));
        Need("Stitch", () => Finish("Stitch", Rgb("stitch"), 0.08f, 53, 2f));
        Need("Floor", () => Baked("Floor", "Floor_Weave_Diffuse.png", "Floor_Weave_Normal.png", 0.03f));
        Need("Dash", () => Baked("Dash", "Dash_Diffuse.png", "Dash_Groove_Normal.png", 0.022f));
        var unknown = labels.Where(l => !made.Any(m => l == $"MEVR_Skycar_{m}")).ToArray();
        if (unknown.Length > 0)
            throw new InvalidDataException("Slots this package has no finish for (game materials belong to the game's car): " + string.Join(", ", unknown));

        int before = pcc.ExportCount;
        GLTF.ConvertGltfToMesh(gltf, pcc);
        var mesh = pcc.Exports.Skip(before).Single(e => e.ClassName == "StaticMesh");
        mesh.ObjectName = new NameReference(MeshName, 0);
        Loadable(mesh);
        var binary = ObjectBinary.From<StaticMesh>(mesh);
        var lod = binary.LODModels[0];
        var slots = lod.Elements.Select(e => pcc.GetEntry(e.Material)?.ObjectName.Instanced ?? "none").ToArray();
        if (slots.Any(s => !s.StartsWith("MEVR_Skycar_", StringComparison.Ordinal)))
            throw new InvalidDataException("A section has no material of ours: " + string.Join(", ", slots));
        if (restyleTable != null)
        {
            int count = Restyle.TrianglesOf(restyleTable).Length;
            var dash = pcc.Exports.FirstOrDefault(e => e.ClassName == "MaterialInstanceConstant" && e.ObjectName.Name == "MEVR_Skycar_Dash")
                ?? throw new InvalidDataException("--restyle needs the dash's instance (no Dash slot in the parts)");
            var plain = finishes.GetProperty("plainDashUv").EnumerateArray().Select(e => (float)e.GetDouble()).ToArray();
            Restyle.AppendSection(binary, dash.UIndex, count, new System.Numerics.Vector2(plain[0], plain[1]));
            mesh.WriteBinary(binary);
            slots = [.. slots, "MEVR_Skycar_Dash"];
            Console.WriteLine($"restyle: a section of {count} placeholder triangles in the dash's instance, uv ({plain[0]:F4}, {plain[1]:F4})");
        }
        pcc.Save(output, compress: true);

        using var back = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        var foreign = back.Imports.Select(i => i.InstancedFullPath).ToArray();
        var reread = ObjectBinary.From<StaticMesh>(back.FindExport(MeshName) ?? throw new InvalidDataException("The mesh failed readback."));
        var rlod = reread.LODModels[0];
        foreach (var element in rlod.Elements)
        {
            var at = Enumerable.Range((int)element.FirstIndex, (int)element.NumTriangles * 3).Select(i => rlod.PositionVertexBuffer.VertexData[rlod.IndexBuffer[i]]).ToArray();
            Console.WriteLine($"  {back.GetEntry(element.Material)?.ObjectName.Instanced}: x {at.Min(v => v.X):F0}..{at.Max(v => v.X):F0}, " +
                $"y {at.Min(v => v.Y):F0}..{at.Max(v => v.Y):F0}, z {at.Min(v => v.Z):F0}..{at.Max(v => v.Z):F0}");
        }
        Console.WriteLine($"PASS {Path.GetFileName(output)}: {MeshName} {reread.LODModels[0].NumVertices} vertices, " +
            $"{reread.LODModels[0].IndexBuffer.Length / 3} triangles, bounds {reread.Bounds.Origin} extent {reread.Bounds.BoxExtent}, sections {string.Join(", ", slots)}; exports {back.ExportCount}, " +
            $"imports {string.Join(", ", foreign)}; parent {parentInStock.InstancedFullPath} -> {parentProps.GetProp<ObjectProperty>("Parent")?.ResolveToEntry(stock)?.InstancedFullPath}");
        return 0;
    }
}
