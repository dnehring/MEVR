// SPDX-License-Identifier: GPL-3.0-only
using System.Numerics;
using System.Text.Json;
using System.Text.RegularExpressions;
using LegendaryExplorerCore.GameFilesystem;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using LegendaryExplorerCore.UnrealScript;

internal static class RearSquadmate
{
    private const string SeatClass = "MEVRSkycarRearSeat";
    private const string ActorName = "MEVR_RearSquadmate";
    private const string ClipName = "DP_Shuttle_Rear_Right";
    private const string Passenger = "TheWorld.PersistentLevel.MEVR_LiaraPassenger";

    public static int Build(IMEPackage chase, string source, string clipPackage, string assets, string output)
    {
        if (chase.Game != MEGame.LE2 || File.Exists(output) || Path.GetFileName(source) != Path.GetFileName(output))
            throw new InvalidDataException("Expected a separate same-name LE2 chase output.");
        string sourcePath = Path.GetFullPath(clipPackage);
        LE2Directory.DefaultGamePath = sourcePath[..sourcePath.IndexOf("\\BioGame\\", StringComparison.OrdinalIgnoreCase)];
        using var clipSource = MEPackageHandler.OpenMEPackage(sourcePath, forceLoadFromDisk: true);
        var clipExport = clipSource.Exports.Single(entry => entry.ClassName == "AnimSequence" &&
            entry.GetProperty<NameProperty>("SequenceName")?.Value.Name == ClipName);
        var stockClip = ObjectBinary.From<AnimSequence>(clipExport);
        var donorTrackNames = clipSource.GetUExport(clipExport.GetProperty<ObjectProperty>("m_pBioAnimSetData").Value);
        var tracks = ExportCreator.CreateExport(chase, "MEVR_RearSeatBoneData", "BioAnimSetData", indexed: false);
        tracks.WriteProperties(donorTrackNames.GetProperties());
        var sequence = ExportCreator.CreateExport(chase, "MEVR_RearSeatMotion", "AnimSequence", indexed: false);
        var clipProperties = clipExport.GetProperties();
        clipProperties.AddOrReplaceProp(new ObjectProperty(tracks.UIndex, "m_pBioAnimSetData"));
        sequence.WritePropertiesAndBinary(clipProperties, stockClip);
        var animationSet = ExportCreator.CreateExport(chase, "MEVR_RearSeatAnimSet", "BioDynamicAnimSet", indexed: false);
        animationSet.WriteProperties(new PropertyCollection
        {
            Objects("Sequences", sequence.UIndex), new ObjectProperty(tracks.UIndex, "m_pBioAnimSetData"),
            new NameProperty("BIOG_ASA_ARM_LIAa_R.LGTa.ASA_ARM_LGTa_MDL", "PreviewSkelMeshName")
        });

        var options = new UnrealScriptOptionsPackage();
        var library = new FileLib(chase);
        if (!library.Initialize(options))
            throw new InvalidDataException("Could not load the LE2 script library. " + library.InitializationLog);
        var (_, messages) = UnrealScriptCompiler.CompileClass(chase, File.ReadAllText(Path.Combine(assets, SeatClass + ".uc")),
            library, options, intendedClassName: SeatClass);
        Console.WriteLine(messages);
        if (messages.HasErrors) throw new InvalidDataException("The rear-seat class did not compile.");
        var compiled = chase.FindExport(SeatClass);
        var levelEntry = chase.FindExport("TheWorld.PersistentLevel");
        var level = ObjectBinary.From<Level>(levelEntry);
        var reference = chase.FindExport(Passenger);
        var bodyReference = chase.FindExport(Passenger + ".Body");
        var nodeReference = chase.FindExport(Passenger + ".Body.SeatedLoop");
        var lightReference = chase.FindExport(Passenger + ".PassengerLightEnvironment");
        var actor = new ExportEntry(chase, levelEntry, ActorName) {Class = compiled};
        chase.AddExport(actor);
        actor.SetPrePropBinary(EntryImporter.CreateStack(chase.Game, compiled.UIndex), true);
        actor.ObjectFlags = reference.ObjectFlags;
        var light = EntryCloner.CloneEntry(lightReference);
        light.ObjectName = "CrewLightEnvironment";
        light.idxLink = actor.UIndex;

        using var registration = JsonDocument.Parse(File.ReadAllText(Path.Combine(assets, "rear-registration.json")));
        var seat = registration.RootElement;
        var chassis = ObjectBinary.From<SkeletalMesh>(chase.FindExport("MEVR_Skycar_Taxi") ??
            chase.FindExport("biog_veh_taxi.InGame.VEH_TXI_MDL")).RefSkeleton[0];
        if (chassis.Name != "Chassis" || seat.GetProperty("seat").GetString() != "Rt_BackSeat")
            throw new InvalidDataException("Rear seat registration must be on the taxi's chassis.");
        var props = new PropertyCollection
        {
            new NameProperty(ActorName, "Tag"), new ObjectProperty(animationSet.UIndex, "RearAnimations"),
            new ArrayProperty<StructProperty>(ReadLooks(), "Looks"),
            CommonStructs.Vector3Prop(Point(seat.GetProperty("rootNativeCm")) - chassis.Position, "SeatOffset"),
            CommonStructs.Vector3Prop(Point(seat.GetProperty("hipNativeCm")) - chassis.Position, "SeatHip"),
            new StructProperty("Rotator", new PropertyCollection {new IntProperty(0,"Pitch"),
                new IntProperty(seat.GetProperty("yaw").GetInt32(),"Yaw"), new IntProperty(0,"Roll")}, "SeatRotation", true),
            new ObjectProperty(light.UIndex, "LightEnvironment"),
            new BoolProperty(false, "bBlockActors"), new BoolProperty(false, "bCollideActors"),
            new BoolProperty(true,"bHardAttach"), new ObjectProperty(0, "CollisionComponent")
        };
        var components = new List<int> {light.UIndex};
        foreach (string part in new[] {"Body", "Head", "Hair", "Helmet"})
        {
            var component = EntryCloner.CloneEntry(bodyReference);
            component.idxLink = actor.UIndex;
            component.ObjectName = part;
            var componentProps = new PropertyCollection
            {
                new BoolProperty(true, "HiddenGame"), new ObjectProperty(0, "SkeletalMesh"),
                new ObjectProperty(0, "AnimTreeTemplate"), new ObjectProperty(0, "PhysicsAsset"),
                new ObjectProperty(light.UIndex, "LightEnvironment")
            };
            foreach (var value in bodyReference.GetProperties().Where(prop => prop.Name.Name is "RootBodyOffsetInvTM" or "LightingChannels"))
                componentProps.Add(value);
            foreach (var flag in new[] {"CastShadow","CollideActors","BlockActors","BlockZeroExtent","BlockNonZeroExtent","BlockRigidBody","CanBlockCamera"})
                componentProps.Add(new BoolProperty(false, flag));
            foreach (var flag in new[] {"bAlwaysUpdateMeshObject","bUpdateSkelWhenNotRendered","bTickAnimNodesWhenNotRendered","bForceUpdateAttachmentsInTick"})
                componentProps.Add(new BoolProperty(true, flag));
            if (part == "Body")
            {
                var node = EntryCloner.CloneEntry(nodeReference);
                node.idxLink = component.UIndex;
                node.ObjectName = "RearSeatLoop";
                node.WriteProperties(new PropertyCollection());
                componentProps.Add(new ObjectProperty(node.UIndex, "Animations"));
                props.Add(new ObjectProperty(component.UIndex, "SkeletalMeshComponent"));
            }
            else
                componentProps.Add(new ObjectProperty(0, "Animations"));
            component.WriteProperties(componentProps);
            props.Add(new ObjectProperty(component.UIndex, part + "View"));
            components.Add(component.UIndex);
        }
        props.Add(Objects("Components", components.ToArray()));
        actor.WriteProperties(props);
        level.Actors.Add(actor.UIndex);
        levelEntry.WriteBinary(level);
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        chase.Save(output, compress: true);
        using var saved = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        using var baseline = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk: true);
        var altered = baseline.Exports.Where(e => e.ClassName != "ShaderCache" &&
            !e.Data.AsSpan().SequenceEqual(saved.GetUExport(e.UIndex).Data)).Select(e => e.UIndex).ToArray();
        var restoredClip = ObjectBinary.From<AnimSequence>(saved.GetUExport(sequence.UIndex));
        if (!altered.SequenceEqual(new[] {levelEntry.UIndex}) ||
            !ObjectBinary.From<Level>(saved.GetUExport(levelEntry.UIndex)).Actors.Contains(actor.UIndex) ||
            saved.GetUExport(actor.UIndex).ClassName != SeatClass ||
            !restoredClip.CompressedAnimationData.AsSpan().SequenceEqual(stockClip.CompressedAnimationData))
            throw new InvalidDataException("Rear actor, original seated clip or protected chase exports failed readback.");
        Console.WriteLine($"Verified rear seat actor #{actor.UIndex}, {stockClip.NumFrames} stock animation frames, and unchanged chase and Liara exports.");
        return 0;
    }

    private static List<StructProperty> ReadLooks()
    {
        var result = new List<StructProperty>();
        foreach (string file in MELoadedFiles.GetFilesLoadedInGame(MEGame.LE2).Values.Where(file =>
            Regex.IsMatch(Path.GetFileName(file), @"^BioH_(Assassin|Convict|Garrus|Geth|Grunt|Leading|Mystic|Professor|Tali|Vixen|Veteran|Thief)_\d\d\.pcc$", RegexOptions.IgnoreCase)))
        {
            using var appearance = MEPackageHandler.OpenMEPackage(file, forceLoadFromDisk: true);
            var pawn = appearance.Exports.FirstOrDefault(e => e.Parent?.InstancedFullPath == "TheWorld.PersistentLevel" &&
                e.ClassName.StartsWith("SFXPawn_") &&
                e.GetProperty<NameProperty>("Tag")?.Value.Name.StartsWith("hench_", StringComparison.OrdinalIgnoreCase) == true);
            if (pawn is null) continue;
            result.Add(new StructProperty("SkycarLook", new PropertyCollection
            {
                new NameProperty(pawn.GetProperty<NameProperty>("Tag").Value, "MemberTag"),
                new IntProperty(int.Parse(appearance.FileNameNoExtension[^2..]), "Variant"),
                new StrProperty(appearance.FileNameNoExtension + "." + pawn.InstancedFullPath, "SourcePawnPath")
            }));
        }
        if (result.Count == 0) throw new InvalidDataException("No installed non-Liara squad appearances were found.");
        Console.WriteLine($"Registered {result.Count} installed squad outfit appearances.");
        return result;
    }

    private static Vector3 Point(JsonElement a) => new(a[0].GetSingle(), a[1].GetSingle(), a[2].GetSingle());
    private static ArrayProperty<ObjectProperty> Objects(string name, params int[] slots) =>
        new(slots.Select(slot => new ObjectProperty(slot)), name);
}
