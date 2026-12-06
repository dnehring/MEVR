// SPDX-License-Identifier: GPL-3.0-only
using System.Numerics;
using System.Text.Json;
using LegendaryExplorerCore.GameFilesystem;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Shaders;
using LegendaryExplorerCore.Unreal;

internal static class CinematicCarControl
{
    private const string EffectPath = "BioVFX_Env_EXP1_Lvl2.Particles.CarControl_emitter";
    private const string PassengerPath = "TheWorld.PersistentLevel.MEVR_LiaraPassenger";

    public static int Build(IMEPackage chase, string input, string cinematic, string motion, string output)
    {
        if (chase.Game != MEGame.LE2 || File.Exists(output) ||
            Path.GetFileName(output) != Path.GetFileName(input))
            throw new InvalidDataException("Use a fresh, same-name LE2 chase candidate.");
        string cinematicPath = Path.GetFullPath(cinematic);
        LE2Directory.DefaultGamePath = cinematicPath[..cinematicPath.IndexOf("\\BioGame\\", StringComparison.OrdinalIgnoreCase)];
        using var source = MEPackageHandler.OpenMEPackage(cinematicPath, forceLoadFromDisk: true);
        var template = source.FindExport(EffectPath);
        if (template?.ClassName != "ParticleSystem")
            throw new InvalidDataException("The original cinematic CarControl emitter is missing.");
        var passenger = chase.FindExport(PassengerPath);
        if (passenger?.ClassName != "SkeletalMeshActor" ||
            chase.FindExport(PassengerPath + ".CinematicCarControl") is not null)
            throw new InvalidDataException("Expected the installed seated passenger without a cinematic emitter.");

        var spriteMaterials = new[] {2355, 2356, 4229}.Select(source.GetUExport).ToList();
        var shaders = ShaderCacheManipulator.GetAllShadersForMaterials(spriteMaterials);
        var effects = chase.FindExport("BioVFX_Env_EXP1_Lvl2.Particles");
        if (effects?.ClassName != "Package")
            throw new InvalidDataException("Expected the original chase particle package.");
        var report = EntryImporter.ImportAndRelinkEntries(EntryImporter.PortingOption.CloneAllDependencies,
            template, chase, effects, true, new RelinkerOptionsPackage(), out var imported);
        if (report.Count != 0) throw new InvalidDataException(string.Join("\n", report));
        ShaderCacheManipulator.AddShadersToFile(chase, shaders);
        foreach (var stock in spriteMaterials)
        {
            var copied = chase.FindExport(stock.InstancedFullPath);
            if (copied is null) throw new InvalidDataException($"Missing particle material {stock.InstancedFullPath}.");
            if (stock.ClassName == "MaterialInstanceConstant" &&
                stock.GetProperty<BoolProperty>("bHasStaticPermutationResource")?.Value != true)
            {
                var parent = copied.GetProperty<ObjectProperty>("Parent");
                if (parent is null || chase.GetEntry(parent.Value)?.InstancedFullPath != spriteMaterials[0].InstancedFullPath)
                    throw new InvalidDataException("The stock background instance lost its shader parent.");
                continue;
            }
            var (map, _) = ShaderCacheManipulator.GetMaterialShaderMapAndShaders(copied);
            var stockMap = ShaderCacheManipulator.GetMaterialShaderMapAndShaders(stock).Item1;
            var factories = map?.MeshShaderMaps.Select(shader => shader.VertexFactoryType.Name).ToArray() ?? [];
            var nativeFactories = stockMap?.MeshShaderMaps.Select(shader => shader.VertexFactoryType.Name).ToArray() ?? [];
            Console.WriteLine($"{stock.ObjectName}: {string.Join(", ", factories)}");
            if (!factories.ToHashSet().SetEquals(nativeFactories) || !factories.Any(factory =>
                factory.Contains("Particle", StringComparison.OrdinalIgnoreCase)))
                throw new InvalidDataException($"Cooked sprite shaders differ for {stock.InstancedFullPath} from [{string.Join(", ", nativeFactories)}].");
        }

        // Use the fitted reach's panel center. The passenger itself is rotated 180 degrees on the chassis.
        using var placement = JsonDocument.Parse(File.ReadAllText(motion));
        var root = placement.RootElement;
        Vector3 mount = ReadVector(root.GetProperty("mountTranslation"));
        Vector3 center = root.GetProperty("menuWorldVertices").EnumerateArray()
            .Select(ReadVector).Aggregate(Vector3.Zero, (sum, vertex) => sum + vertex) / 4;
        Vector3 relative = new((mount.X - center.X) * 100, (center.Y - mount.Y) * 100, (center.Z - mount.Z) * 100);
        var component = ExportCreator.CreateExport(chase, "CinematicCarControl", "ParticleSystemComponent", passenger, indexed: false);
        component.WriteProperties(new PropertyCollection
        {
            new ObjectProperty(imported.UIndex, "Template"),
            new BoolProperty(true, "bAutoActivate"),
            new BoolProperty(false, "bSuppressSpawning"),
            new BoolProperty(false, "CastShadow"),
            new FloatProperty(1.8f, "Scale"),
            new StructProperty("Vector",
                new PropertyCollection {new FloatProperty(relative.X, "X"), new FloatProperty(relative.Y, "Y"), new FloatProperty(relative.Z, "Z")},
                "Translation", true)
        });
        var components = passenger.GetProperty<ArrayProperty<ObjectProperty>>("Components");
        components.Add(new ObjectProperty(component.UIndex));
        passenger.WriteProperty(components);

        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        chase.Save(output, compress: true);
        using var before = MEPackageHandler.OpenMEPackage(input, forceLoadFromDisk: true);
        using var saved = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        var different = before.Exports.Where(entry => entry.ClassName != "ShaderCache" &&
            !entry.Data.AsSpan().SequenceEqual(saved.GetUExport(entry.UIndex).Data)).Select(entry => entry.UIndex).ToArray();
        if (!different.SequenceEqual(new[] {passenger.UIndex}))
            throw new InvalidDataException($"Unexpected original export changes: {string.Join(", ", different)}");
        var savedComponent = saved.GetUExport(component.UIndex);
        var savedTemplate = saved.GetUExport(savedComponent.GetProperty<ObjectProperty>("Template").Value);
        if (savedTemplate.InstancedFullPath != EffectPath ||
            savedTemplate.GetProperty<ArrayProperty<ObjectProperty>>("Emitters").Count != 4 ||
            !saved.GetUExport(passenger.UIndex).GetProperty<ArrayProperty<ObjectProperty>>("Components").Any(prop => prop.Value == component.UIndex))
            throw new InvalidDataException("Native emitter or component link failed readback.");
        Console.WriteLine($"Verified original four-layer emitter, cooked sprite shaders and passenger component {relative} cm from its mount.");
        Console.WriteLine("Chase dialogue, animation, controls and all other existing exports match the input.");
        return 0;
    }

    private static Vector3 ReadVector(JsonElement item) => new(item[0].GetSingle(), item[1].GetSingle(), item[2].GetSingle());
}
