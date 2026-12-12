// SPDX-License-Identifier: GPL-3.0-only
using System.Numerics;
using System.Security.Cryptography;
using System.Text.Json;
using LegendaryExplorerCore.Kismet;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Shaders;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using SharpGLTF.Schema2;

internal static class PassengerPatch
{
    public static int Build(IMEPackage p, string input, string cinematic, string folder, string output,
        string? referencePath = null, bool includeMenu = true, bool alignToChassis = false)
    {
        if (File.Exists(output) || p.Game != MEGame.LE2 ||
            Path.GetFileName(output) != Path.GetFileName(input) || p.FindExport("MEVR_LiaraPassengerMotion") != null)
            throw new InvalidOperationException("Requires a fresh same-name LE2 candidate output.");
        using var source = MEPackageHandler.OpenMEPackage(cinematic, forceLoadFromDisk:true);
        using var reference = referencePath is null ? null : MEPackageHandler.OpenMEPackage(referencePath, forceLoadFromDisk:true);
        int Index(int originalIndex)
        {
            if (reference is null) return originalIndex;
            var originalEntry = reference.GetUExport(originalIndex);
            var match = p.FindExport(originalEntry.InstancedFullPath);
            if (match?.ClassName != originalEntry.ClassName)
                throw new InvalidDataException($"Cannot map {originalEntry.InstancedFullPath} into {input}.");
            return match.UIndex;
        }
        ExportEntry Original(int index) => p.GetUExport(Index(index));
        string nativePath = Path.GetFullPath(cinematic);
        LegendaryExplorerCore.GameFilesystem.LE2Directory.DefaultGamePath = nativePath[..nativePath.IndexOf("\\BioGame\\",StringComparison.OrdinalIgnoreCase)];
        using var data = JsonDocument.Parse(File.ReadAllText(Path.Combine(folder,"passenger-motion.json")));
        var motion = data.RootElement;
        int frames = motion.GetProperty("frames").GetInt32();
        var donorSequence = source.GetUExport(132);
        var donorBoneData = source.GetUExport(159);
        var original = ObjectBinary.From<AnimSequence>(donorSequence);
        original.DecompressAnimationData();

        var setData = ExportCreator.CreateExport(p,"MEVR_LiaraPassengerBoneData","BioAnimSetData",indexed:false);
        setData.ObjectFlags = donorBoneData.ObjectFlags;
        setData.WriteProperties(donorBoneData.GetProperties());
        var sequence = ExportCreator.CreateExport(p,"MEVR_LiaraPassengerMotion","AnimSequence",indexed:false);
        sequence.ObjectFlags = donorSequence.ObjectFlags;
        var props = donorSequence.GetProperties();
        props.AddOrReplaceProp(new ObjectProperty(setData.UIndex,"m_pBioAnimSetData"));
        sequence.WritePropertiesAndBinary(props,original);
        var animation = ObjectBinary.From<AnimSequence>(sequence);
        animation.DecompressAnimationData();
        animation.NumFrames = frames;
        animation.SequenceLength = motion.GetProperty("duration").GetSingle();
        animation.RateScale = 1;
        animation.Name = "MEVR_Liara_Seated_Taps";
        animation.RawAnimationData = original.RawAnimationData.Select((track,index) => new AnimTrack
        {
            Positions = Repeat(track.Positions,frames,original.NumFrames),
            Rotations = motion.GetProperty("changedTracks").TryGetProperty(original.Bones[index],out var changed)
                ? changed.EnumerateArray().Select(q=>Quaternion.Normalize(new Quaternion(
                    q[0].GetSingle(),q[1].GetSingle(),q[2].GetSingle(),q[3].GetSingle()))).ToList()
                : Repeat(track.Rotations,frames,original.NumFrames)
        }).ToList();
        animation.CompressedAnimationData = [];
        sequence.WritePropertiesAndBinary(animation.CompressAnimationDataAndUpdateProperties(),animation);
        var animSet = EntryCloner.CloneEntry(Original(2097));
        animSet.ObjectName = "MEVR_LiaraPassengerAnimSet";
        animSet.idxLink = 0;
        animSet.ExportFlags &= ~UnrealFlags.EExportFlags.ForcedExport;
        animSet.WriteProperties(new PropertyCollection
        {
            Objects("Sequences",sequence.UIndex),
            new ObjectProperty(setData.UIndex,"m_pBioAnimSetData"),
            new NameProperty("BIOG_ASA_ARM_LIAa_R.LGTa.ASA_ARM_LGTa_MDL","PreviewSkelMeshName")
        });

        var levelEntry = p.FindExport("TheWorld.PersistentLevel");
        var actor = Clone(22169,"MEVR_LiaraPassenger",levelEntry);
        var body = Clone(22192,"Body",actor);
        var head = Clone(22192,"Head",actor);
        var light = Clone(2588,"PassengerLightEnvironment",actor);
        var node = Clone(1255,"SeatedLoop",body);
        node.WriteProperties(new PropertyCollection
        {
            new NameProperty(animation.Name,"AnimSeqName"), new BoolProperty(true,"bLooping"),
            new BoolProperty(true,"bPlaying"),new FloatProperty(1,"Rate"),
            new BoolProperty(false,"bCauseActorAnimEnd"),new FloatProperty(0,"CurrentTime")
        });
        var bodyProps = body.GetProperties();
        bodyProps.AddOrReplaceProp(new ObjectProperty(Index(22147),"SkeletalMesh"));
        bodyProps.AddOrReplaceProp(Objects("Materials",Index(20521)));
        bodyProps.AddOrReplaceProp(Objects("AnimSets",animSet.UIndex));
        bodyProps.AddOrReplaceProp(new ObjectProperty(node.UIndex,"Animations"));
        bodyProps.AddOrReplaceProp(new ObjectProperty(0,"AnimTreeTemplate"));
        bodyProps.AddOrReplaceProp(new ObjectProperty(0,"PhysicsAsset"));
        bodyProps.AddOrReplaceProp(Vector("Translation",Vector3.Zero));
        ConfigureComponent(bodyProps,light.UIndex);
        body.WriteProperties(bodyProps);
        var headProps = head.GetProperties();
        headProps.AddOrReplaceProp(new ObjectProperty(Index(22148),"SkeletalMesh"));
        headProps.AddOrReplaceProp(Objects("Materials",Index(9239),Index(9240),Index(9241)));
        headProps.AddOrReplaceProp(new ObjectProperty(0,"Animations"));
        headProps.AddOrReplaceProp(new ObjectProperty(0,"AnimTreeTemplate"));
        headProps.AddOrReplaceProp(new ObjectProperty(body.UIndex,"ParentAnimComponent"));
        headProps.AddOrReplaceProp(new ObjectProperty(body.UIndex,"ShadowParent"));
        ConfigureComponent(headProps,light.UIndex);
        head.WriteProperties(headProps);

        var menu = includeMenu ? CreateMenu() : null;
        ExportEntry CreateMenu()
        {
        // Reuse the chase's original additive hologram artwork and cooked shaders.
        string precinematic = cinematic.Replace("_LOC_INT.pcc",".pcc");
        using var uiSource = MEPackageHandler.OpenMEPackage(precinematic,forceLoadFromDisk:true);
        var uiMaterial = uiSource.GetUExport(2356);
        var shaders = ShaderCacheManipulator.GetAllShadersForMaterials([uiMaterial]);
        var report = EntryImporter.ImportAndRelinkEntries(EntryImporter.PortingOption.CloneAllDependencies,
            uiMaterial,p,null,true,new RelinkerOptionsPackage(),out var imported);
        if (report.Count != 0) throw new InvalidDataException(string.Join("\n",report));
        ShaderCacheManipulator.AddShadersToFile(p,shaders);
        var menuMaterial = (ExportEntry)imported;
        var (shaderMap,_) = ShaderCacheManipulator.GetMaterialShaderMapAndShaders(menuMaterial);
        if (shaderMap == null || !shaderMap.MeshShaderMaps.Any(m=>m.VertexFactoryType.Name=="FLocalVertexFactory"))
            throw new InvalidDataException("Passenger menu requires the material's cooked local vertex factory.");
        int beforeMesh = p.ExportCount;
        GLTF.ConvertGltfToMesh(ModelRoot.Load(Path.Combine(folder,"passenger-menu.glb")),p);
        var menuMesh = p.Exports.Skip(beforeMesh).Single(e=>e.ClassName=="StaticMesh");
        menuMesh.ObjectName = "MEVR_LiaraPassengerMenu";
        var mesh = ObjectBinary.From<StaticMesh>(menuMesh);
        foreach (var lod in mesh.LODModels)
            foreach (var element in lod.Elements) element.Material = menuMaterial.UIndex;
        menuMesh.WriteBinary(mesh);
        var component = ExportCreator.CreateExport(p,"HolographicMenu","StaticMeshComponent",actor);
        var menuProps = new PropertyCollection { new ObjectProperty(menuMesh.UIndex,"StaticMesh") };
        ConfigureComponent(menuProps,light.UIndex);
        menuProps.AddOrReplaceProp(new BoolProperty(false,"CastShadow"));
        component.WritePropertiesAndBinary(menuProps,StaticMeshComponent.Create());
        return component;
        }

        var t = motion.GetProperty("mountTranslation");
        var mount = new Vector3(t[0].GetSingle()-.06574f,-t[1].GetSingle()-.26040f,t[2].GetSingle()+.62530f)*100;
        if (alignToChassis)
        {
            var mesh = p.FindExport("MEVR_Skycar_Taxi") ?? p.FindExport("biog_veh_taxi.InGame.VEH_TXI_MDL");
            if (mesh?.ClassName != "SkeletalMesh")
                throw new InvalidDataException("Chassis alignment requires a supported taxi mesh.");
            var root = ObjectBinary.From<SkeletalMesh>(mesh).RefSkeleton[0];
            if (root.Name != "Chassis")
                throw new InvalidDataException("The taxi root must be Chassis.");
            // The taxi's physics-driven root is at component zero at runtime.
            mount -= root.Position;
        }
        actor.WriteProperty(new ObjectProperty(body.UIndex,"SkeletalMeshComponent"));
        actor.WriteProperty(new ObjectProperty(light.UIndex,"LightEnvironment"));
        int[] components = menu is null ? [light.UIndex,body.UIndex,head.UIndex] : [light.UIndex,body.UIndex,head.UIndex,menu.UIndex];
        actor.WriteProperty(Objects("Components",components));
        actor.WriteProperty(new ObjectProperty(0,"CollisionComponent"));
        actor.WriteProperty(new BoolProperty(false,"bCollideActors"));
        actor.WriteProperty(new BoolProperty(false,"bBlockActors"));
        actor.WriteProperty(new BoolProperty(false,"bProjTarget"));
        actor.WriteProperty(new BoolProperty(true,"bHidden"));
        actor.WriteProperty(new NameProperty("MEVR_LiaraPassenger","Tag"));
        actor.WriteProperty(Vector("Location",mount));
        actor.WriteProperty(Rotation("Rotation"));
        var level = ObjectBinary.From<Level>(levelEntry);
        level.Actors.Add(actor.UIndex);
        levelEntry.WriteBinary(level);

        // Append independent visual actions to the existing successful attach paths.
        // The marker carrying Liara's dialogue remains owned by the original chase.
        foreach (int attachIndex in new[] {20574,20575})
        {
            var nativeAttach = Original(attachIndex);
            var parent = p.GetUExport(nativeAttach.GetProperty<ObjectProperty>("ParentSequence").Value);
            var variable = Clone(21745,"MEVR_Passenger",parent);
            variable.WriteProperty(new ObjectProperty(actor.UIndex,"ObjValue"));
            KismetHelper.AddObjectToSequence(variable,parent,false,false);
            var attach = Clone(attachIndex,"MEVR_AttachPassenger",parent);
            KismetHelper.RemoveOutputLinks(attach,false);
            ReplaceVariable(attach,"Attachment",variable);
            attach.WriteProperty(new BoolProperty(true,"bHardAttach"));
            attach.WriteProperty(new BoolProperty(true,"bUseRelativeRotation"));
            attach.WriteProperty(Vector("RelativeOffset",mount));
            attach.WriteProperty(Rotation("RelativeRotation"));
            KismetHelper.AddObjectToSequence(attach,parent,false,false);
            var show = Clone(21014,"MEVR_ShowPassenger",parent);
            KismetHelper.RemoveOutputLinks(show,false);
            ReplaceVariable(show,"Target",variable);
            KismetHelper.AddObjectToSequence(show,parent,false,false);
            KismetHelper.CreateOutputLink(nativeAttach,"Out",attach,0);
            KismetHelper.CreateOutputLink(attach,"Out",show,1);
        }
        var endParent = Original(21314);
        var endVariable = Clone(21745,"MEVR_Passenger",endParent);
        endVariable.WriteProperty(new ObjectProperty(actor.UIndex,"ObjValue"));
        KismetHelper.AddObjectToSequence(endVariable,endParent,false,false);
        var hide = Clone(21014,"MEVR_HidePassenger",endParent);
        KismetHelper.RemoveOutputLinks(hide,false);
        ReplaceVariable(hide,"Target",endVariable);
        KismetHelper.AddObjectToSequence(hide,endParent,false,false);
        KismetHelper.CreateOutputLink(Original(21237),"Out",hide,0);

        Directory.CreateDirectory(Path.GetDirectoryName(output)!);
        p.Save(output,compress:true);
        using var check = MEPackageHandler.OpenMEPackage(output,forceLoadFromDisk:true);
        using var baseline = MEPackageHandler.OpenMEPackage(input,forceLoadFromDisk:true);
        var changedIndices = baseline.Exports.Where(e=>e.ClassName!="ShaderCache" &&
            !e.Data.AsSpan().SequenceEqual(check.GetUExport(e.UIndex).Data)).Select(e=>e.UIndex).Order().ToArray();
        var expected = new[] {20574,20575,21237,21281,21317,21314}.Select(Index).Append(levelEntry.UIndex).Order().ToArray();
        if (!changedIndices.SequenceEqual(expected))
            throw new InvalidDataException("Unexpected stock changes: "+string.Join(",",changedIndices));
        foreach (int index in new[] {22019,22040,22178,22179}.Select(Index))
            if (!baseline.GetUExport(index).Data.AsSpan().SequenceEqual(check.GetUExport(index).Data))
                throw new InvalidDataException("Original Liara/dialogue objects changed.");
        foreach (var cacheEntry in baseline.Exports.Where(e=>e.ClassName=="ShaderCache"))
        {
            var before=ObjectBinary.From<ShaderCache>(cacheEntry);
            var after=ObjectBinary.From<ShaderCache>(check.GetUExport(cacheEntry.UIndex));
            foreach(var (id,shader) in before.Shaders)
                if(!after.Shaders.TryGetValue(id,out var saved) ||
                    !shader.ShaderByteCode.AsSpan().SequenceEqual(saved.ShaderByteCode))
                    throw new InvalidDataException("An original shader program changed.");
            if(before.MaterialShaderMaps.Any(pair=>!after.MaterialShaderMaps.Any(saved=>saved.Value.ID==pair.Value.ID)))
                throw new InvalidDataException("An original material shader map was removed.");
        }
        var roundtrip = ObjectBinary.From<AnimSequence>(check.GetUExport(sequence.UIndex));
        roundtrip.DecompressAnimationData();
        if (roundtrip.NumFrames!=frames || roundtrip.Bones.Count!=original.Bones.Count || roundtrip.SequenceLength!=30)
            throw new InvalidDataException("Animation duration or track table failed round trip.");
        float maxError=0;
        for(int i=0;i<animation.Bones.Count;i++)
            for(int frame=0;frame<frames;frame++)
            {
                var a=animation.RawAnimationData[i].Rotations;
                var b=roundtrip.RawAnimationData[i].Rotations;
                float dot=Math.Clamp(MathF.Abs(Quaternion.Dot(Quaternion.Normalize(a[Math.Min(frame,a.Count-1)]),
                    Quaternion.Normalize(b[Math.Min(frame,b.Count-1)]))),0,1);
                maxError=Math.Max(maxError,2*MathF.Acos(dot)*180/MathF.PI);
            }
        if(maxError>.25) throw new InvalidDataException($"Animation compression error {maxError} degrees.");
        GLTF.ExportAnimSequenceToGltf(roundtrip,ObjectBinary.From<SkeletalMesh>(check.GetUExport(Index(22147))).RefSkeleton,
            Path.Combine(folder,"passenger-native-roundtrip.glb"));
        File.WriteAllText(Path.Combine(folder,"native-roundtrip-raw.json"),JsonSerializer.Serialize(new {
            roundtrip.Bones,roundtrip.NumFrames,roundtrip.SequenceLength,roundtrip.RawAnimationData
        },new JsonSerializerOptions {IncludeFields=true}));
        File.WriteAllText(Path.Combine(folder,"integration-receipt.json"),JsonSerializer.Serialize(new {
            source=Path.GetFullPath(input),sourceSha256=Hash(input),candidate=Path.GetFullPath(output),candidateSha256=Hash(output),
            actor=actor.UIndex,body=body.UIndex,head=head.UIndex,menu=menu?.UIndex,animation=sequence.UIndex,
            frames,seconds=30,rotationCompressionErrorDegrees=maxError,mountNativeCm=mount,
            changedExistingExports=changedIndices,originalDialogueAndCrashActorPreserved=true,
            touchTimes=motion.GetProperty("touchTimes"),runtimeStatus="Offline staging verified. In-game chase validation pending."
        },new JsonSerializerOptions {IncludeFields=true,WriteIndented=true}));
        Console.WriteLine($"PASS passenger #{actor.UIndex}, {frames} frames, original seated motion, 4 taps/30s, compression error {maxError:F4} deg.");
        Console.WriteLine("Original Liara, conversation marker and crash actor data preserved. Added attach/start, retry and end-hide sequence links.");
        Console.WriteLine(output);
        return 0;

        ExportEntry Clone(int index,string name,IEntry parent)
        {
            var copy=EntryCloner.CloneEntry(Original(index));
            copy.ObjectName=name;
            copy.idxLink=parent.UIndex;
            return copy;
        }
    }

    private static List<T> Repeat<T>(List<T> values,int frames,int originalFrames)
    {
        if(values.Count==1)return new List<T>(values);
        if(values.Count!=originalFrames)throw new InvalidDataException("Unexpected source track sample count.");
        return Enumerable.Range(0,frames).Select(f=>values[f%originalFrames]).ToList();
    }
    private static void ConfigureComponent(PropertyCollection props,int light)
    {
        props.AddOrReplaceProp(new ObjectProperty(light,"LightEnvironment"));
        foreach(var name in new[] {"CollideActors","BlockActors","BlockZeroExtent","BlockNonZeroExtent","BlockRigidBody"})
            props.AddOrReplaceProp(new BoolProperty(false,name));
        props.AddOrReplaceProp(new BoolProperty(true,"bUpdateSkelWhenNotRendered"));
        props.AddOrReplaceProp(new BoolProperty(true,"bForceUpdateAttachmentsInTick"));
        props.AddOrReplaceProp(new BoolProperty(true,"bTickAnimNodesWhenNotRendered"));
        props.AddOrReplaceProp(new BoolProperty(true,"bAlwaysUpdateMeshObject"));
    }
    private static ArrayProperty<ObjectProperty> Objects(string name,params int[] indices) =>
        new(indices.Select(i=>new ObjectProperty(i)),name);
    private static StructProperty Vector(string name,Vector3 v) => new("Vector",new PropertyCollection
    {new FloatProperty(v.X,"X"),new FloatProperty(v.Y,"Y"),new FloatProperty(v.Z,"Z")},name,true);
    private static StructProperty Rotation(string name) => new("Rotator",new PropertyCollection
    {new IntProperty(0,"Pitch"),new IntProperty(32768,"Yaw"),new IntProperty(0,"Roll")},name,true);
    private static void ReplaceVariable(ExportEntry node,string description,ExportEntry variable)
    {
        var links=node.GetProperty<ArrayProperty<StructProperty>>("VariableLinks");
        var link=links.Single(x=>x.GetProp<StrProperty>("LinkDesc").Value==description);
        link.Properties.AddOrReplaceProp(Objects("LinkedVariables",variable.UIndex));
        node.WriteProperty(links);
    }
    private static string Hash(string path) => Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(path)));
}
