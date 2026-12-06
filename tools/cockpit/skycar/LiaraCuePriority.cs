// SPDX-License-Identifier: GPL-3.0-only
using LegendaryExplorerCore.GameFilesystem;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using LegendaryExplorerCore.UnrealScript;

internal static class LiaraCuePriority
{
    private const string LevelPath = "TheWorld.PersistentLevel";
    private const string PassengerPath = LevelPath + ".MEVR_LiaraPassenger";
    private const string ChaseDialogue = LevelPath + ".Main_Sequence.Spectre_Car.Dialog.BioSeqAct_StartConversation_0";
    private const string WatcherClass = "MEVRSkycarLiaraCues";

    public static int Build(IMEPackage chase, string source, string game, string script, string output, bool lipSync = false, bool nativeFaceFx = false)
    {
        if (chase.Game != MEGame.LE2 || File.Exists(output) || Path.GetFileName(source) != Path.GetFileName(output))
            throw new InvalidDataException("Expected a fresh, separate LE2 chase package.");
        LE2Directory.DefaultGamePath = Path.GetFullPath(game);
        using var engine = MEPackageHandler.OpenMEPackage(Path.Combine(LE2Directory.DefaultGamePath,
            "BioGame", "CookedPCConsole", "Engine.pcc"), forceLoadFromDisk: true);

        var levelEntry = Required(LevelPath);
        var passenger = Required(PassengerPath);
        var body = Required(PassengerPath + ".Body");
        var head = Required(PassengerPath + ".Head");
        var loop = Required(PassengerPath + ".Body.SeatedLoop");
        var dialogue = Required(ChaseDialogue);
        // Both poses use the cabin's existing animation set. The host's component reattach
        // waits for that set and its single original sequence to resolve.
        var idle = EntryCloner.CloneEntry(loop);
        idle.ObjectName = "CueSeated";
        idle.WriteProperty(new BoolProperty(false, "bPlaying"));
        idle.WriteProperty(new FloatProperty(0, "CurrentTime"));
        var blend = ExportCreator.CreateExport(chase, "ChasePose", "AnimNodeBlend", body, indexed: false);
        var children = engine.FindExport("Default__AnimNodeBlend").GetProperty<ArrayProperty<StructProperty>>("Children");
        children[0].Properties.AddOrReplaceProp(new ObjectProperty(loop.UIndex, "Anim"));
        children[1].Properties.AddOrReplaceProp(new ObjectProperty(idle.UIndex, "Anim"));
        blend.WriteProperties(new PropertyCollection { children, new BoolProperty(false, "bSkipBlendWhenNotRendered") });
        body.WriteProperty(new ObjectProperty(blend.UIndex, "Animations"));

        var options = new UnrealScriptOptionsPackage();
        var library = new FileLib(chase);
        if (!library.Initialize(options))
            throw new InvalidDataException("Could not load LE2 script types. " + library.InitializationLog);
        var (_, messages) = UnrealScriptCompiler.CompileClass(chase, File.ReadAllText(script), library, options,
            intendedClassName: WatcherClass);
        Console.WriteLine(messages);
        if (messages.HasErrors) throw new InvalidDataException("The chase cue observer did not compile.");
        var compiled = Required(WatcherClass);
        var observer = new ExportEntry(chase, levelEntry, "MEVR_LiaraCueObserver") { Class = compiled };
        chase.AddExport(observer);
        observer.SetPrePropBinary(EntryImporter.CreateStack(chase.Game, compiled.UIndex), true);
        observer.ObjectFlags = passenger.ObjectFlags;
        var observerProperties = new PropertyCollection
        {
            new ObjectProperty(passenger.UIndex, "Passenger"),
            new ObjectProperty(body.UIndex, "Body"),
            new ObjectProperty(dialogue.UIndex, "ChaseDialogue")
        };
        if (lipSync)
        {
            observerProperties.Add(new ObjectProperty(head.UIndex, "Head"));
            if (nativeFaceFx)
                observerProperties.Add(new ObjectProperty(Required("BIOG_FaceFX_Assets.SFX_ASARI_FaceFX").UIndex, "FaceRig"));
            var conversation = chase.GetImport(dialogue.GetProperty<ObjectProperty>("Conv").Value);
            foreach (string variant in new[] { "F", "M" })
            {
                var face = new ImportEntry(chase, conversation.idxLink, $"MEVR_LiaraFace_{variant}")
                {
                    PackageFile = "Engine",
                    ClassName = nativeFaceFx ? "FaceFXAnimSet" : "BioDynamicAnimSet"
                };
                chase.AddImport(face);
                observerProperties.Add(new ObjectProperty(face.UIndex, "Face" + variant));
            }
        }
        observer.WriteProperties(observerProperties);
        var level = ObjectBinary.From<Level>(levelEntry);
        level.Actors.Add(observer.UIndex);
        levelEntry.WriteBinary(level);

        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        chase.Save(output, compress: true);
        using var baseline = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk: true);
        using var saved = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        var changed = baseline.Exports.Where(e => e.ClassName != "ShaderCache" &&
            !e.Data.AsSpan().SequenceEqual(saved.GetUExport(e.UIndex).Data)).Select(e => e.UIndex).ToHashSet();
        var savedChildren = saved.GetUExport(blend.UIndex).GetProperty<ArrayProperty<StructProperty>>("Children");
        if (!changed.SetEquals([levelEntry.UIndex, body.UIndex]) ||
            !ObjectBinary.From<Level>(saved.GetUExport(levelEntry.UIndex)).Actors.Contains(observer.UIndex) ||
            saved.GetUExport(observer.UIndex).GetProperty<ObjectProperty>("ChaseDialogue")?.Value != dialogue.UIndex ||
            savedChildren[0].GetProp<ObjectProperty>("Anim").Value != loop.UIndex ||
            savedChildren[1].GetProp<ObjectProperty>("Anim").Value != idle.UIndex ||
            saved.GetUExport(idle.UIndex).GetProperty<BoolProperty>("bPlaying")?.Value != false)
            throw new InvalidDataException("The saved cue observer or the protected mission exports failed readback.");
        Console.WriteLine($"Verified cue observer #{observer.UIndex}, blend #{blend.UIndex}, and original dialogue sequence.");
        return 0;

        ExportEntry Required(string path) => chase.FindExport(path) ?? throw new InvalidDataException($"Missing {path}.");
    }
}
