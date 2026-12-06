// SPDX-License-Identifier: GPL-3.0-only
using System.Numerics;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.Animation;
using LegendaryExplorerCore.Unreal.BinaryConverters;

internal static class LiaraFacialAnimation
{
    private const float SamplesPerSecond = 30;
    private const string Group = "twrli2_liaracar_a_D";

    public static int Build(IMEPackage locale, string source, string cabin, string output)
    {
        if (locale.Game != MEGame.LE2 || File.Exists(output) || Path.GetFileName(source) != Path.GetFileName(output))
            throw new InvalidDataException("Expected a separate LE2 chase localization output.");
        using var chase = MEPackageHandler.OpenMEPackage(cabin, forceLoadFromDisk: true);
        var body = chase.FindExport("TheWorld.PersistentLevel.MEVR_LiaraPassenger.Body");
        var bodyMesh = chase.GetUExport(body.GetProperty<ObjectProperty>("SkeletalMesh").Value);
        var mesh = ObjectBinary.From<SkeletalMesh>(bodyMesh);
        var actor = ObjectBinary.From<FaceFXAsset>(chase.FindExport("BIOG_FaceFX_Assets.SFX_ASARI_FaceFX"));
        var seatedExport = chase.FindExport("MEVR_LiaraPassengerMotion");
        var seated = ObjectBinary.From<AnimSequence>(seatedExport);
        seated.DecompressAnimationData();
        var graphBones = actor.RefBones.ToDictionary(b => actor.Names[b.RefBone.BoneName], StringComparer.OrdinalIgnoreCase);
        var bones = mesh.RefSkeleton;
        var headBase = Array.FindIndex(bones, b => b.Name.Name.Equals("headBase", StringComparison.OrdinalIgnoreCase));
        if (headBase < 0) throw new InvalidDataException("Liara's rig has no facial branch.");
        var facialBones = Enumerable.Range(headBase + 1, bones.Length - headBase - 1)
            .Where(i => BelowHeadBase(i) && graphBones.ContainsKey(bones[i].Name.Instanced)).ToArray();
        int jawIndex = facialBones.Single(i => bones[i].Name.Name.Equals("jawBone", StringComparison.OrdinalIgnoreCase));
        var boneNames = seated.Bones.Concat(facialBones.Select(i => bones[i].Name.Instanced))
            .Distinct(StringComparer.OrdinalIgnoreCase).ToList();
        var trackIndex = boneNames.Select((name, i) => (name, i)).ToDictionary(x => x.name, x => x.i, StringComparer.OrdinalIgnoreCase);
        var sourceTracks = seated.Bones.Select((name, i) => (name, i)).ToDictionary(x => x.name, x => x.i, StringComparer.OrdinalIgnoreCase);
        var bodyBones = bones.ToDictionary(b => b.Name.Instanced, StringComparer.OrdinalIgnoreCase);
        var translationBones = seated.Bones.Where(seated.GetPositionTrackFilter())
            .Concat(facialBones.Select(i => bones[i].Name.Instanced)).Distinct(StringComparer.OrdinalIgnoreCase);
        var group = locale.FindExport(Group);
        var map = ExportCreator.CreateExport(locale, "MEVR_LiaraFacialTracks", "BioAnimSetData", group, indexed: false);
        map.ObjectFlags |= UnrealFlags.EObjectFlags.Public;
        map.WriteProperties(new PropertyCollection
        {
            new BoolProperty(true, "bAnimRotationOnly"),
            Names("TrackBoneNames", boneNames), Names("UseTranslationBoneNames", translationBones)
        });
        var expected = new List<(int Id, string Name, int Frames)>();
        foreach (string variant in new[] { "F", "M" })
        {
            var original = locale.FindExport($"{Group}.FXA_twrli2_liaracar_a_Owner_{variant}");
            var face = ObjectBinary.From<FaceFXAnimSet>(original);
            var set = ExportCreator.CreateExport(locale, $"MEVR_LiaraFace_{variant}", "BioDynamicAnimSet", group, indexed: false);
            set.ObjectFlags = original.ObjectFlags;
            set.ExportFlags = original.ExportFlags;
            var player = new FaceFxPlayer(mesh) { FxActor = actor, AnimSet = face };
            var sequences = new List<ObjectProperty>();
            var nativeSet = BioDynamicAnimSet.Create();
            float maxJawMotion = 0;
            foreach (var line in face.Lines.Where(line => line.Points.Count != 0))
            {
                foreach (var node in actor.CompiledFaceGraph) node.TrackValue = 0;
                player.SetFaceFXLine(line);
                int frames = Math.Max(2, 1 + (int)MathF.Ceiling(player.EndTime * SamplesPerSecond));
                float duration = (frames - 1) / SamplesPerSecond;
                var animation = AnimSequence.Create();
                animation.Bones = boneNames;
                animation.Name = line.NameAsString;
                animation.NumFrames = frames;
                animation.RateScale = 1;
                animation.SequenceLength = duration;
                animation.RawAnimationData = boneNames.Select(SeatedTrack).ToList();
                foreach (int bone in facialBones)
                {
                    var track = animation.RawAnimationData[trackIndex[bones[bone].Name.Instanced]];
                    track.Positions = new List<Vector3>(frames);
                    track.Rotations = new List<Quaternion>(frames);
                }
                for (int frame = 0; frame < frames; frame++)
                {
                    player.SetCurrentTime(frame / SamplesPerSecond);
                    player.ComputeSkinningMatrices();
                    var matrices = player.BoneComponentSpaceTransforms;
                    foreach (int i in facialBones)
                    {
                        if (!Matrix4x4.Invert(matrices[bones[i].ParentIndex], out var parentInverse) ||
                            !Matrix4x4.Decompose(matrices[i] * parentInverse, out _, out var rotation, out var position))
                            throw new InvalidDataException($"Could not sample {bones[i].Name} for {line.NameAsString}.");
                        var rest = graphBones[bones[i].Name.Instanced].RefBone;
                        Vector3 neutralPosition = rest.Position with { Y = -rest.Position.Y };
                        Quaternion neutralRotation = rest.Rotation with { Y = -rest.Rotation.Y };
                        var track = animation.RawAnimationData[trackIndex[bones[i].Name.Instanced]];
                        Vector3 delta = position - neutralPosition;
                        Quaternion deltaRotation = Quaternion.Inverse(neutralRotation) * rotation;
                        track.Positions.Add(bones[i].Position + delta);
                        track.Rotations.Add(Quaternion.Conjugate(Quaternion.Normalize(bones[i].Orientation * deltaRotation)));
                        if (i == jawIndex) maxJawMotion = Math.Max(maxJawMotion, delta.Length());
                    }
                }
                // LE2's UAnimSequence::PostLoad rejects sequences whose outer is an AnimSet.
                var clip = ExportCreator.CreateExport(locale, $"MEVR_Liara_{line.NameAsString}", "AnimSequence", group, indexed: false);
                clip.ObjectFlags = seatedExport.ObjectFlags;
                var props = new PropertyCollection { new ObjectProperty(map.UIndex, "m_pBioAnimSetData") };
                animation.UpdateProps(props, MEGame.LE2, AnimationCompressionFormat.ACF_BioFixed48, true);
                clip.WritePropertiesAndBinary(props, animation);
                sequences.Add(new ObjectProperty(clip.UIndex));
                nativeSet.SequenceNamesToUnkMap.Add(animation.Name, 1);
                expected.Add((clip.UIndex, line.NameAsString, frames));
            }
            if (maxJawMotion < 0.1f || sequences.Count == 0)
                throw new InvalidDataException("Source facial curves did not animate Liara's jaw.");
            set.WritePropertiesAndBinary(new PropertyCollection
            {
                new ArrayProperty<ObjectProperty>(sequences, "Sequences"), new ObjectProperty(map.UIndex, "m_pBioAnimSetData"),
                new NameProperty(bodyMesh.InstancedFullPath, "PreviewSkelMeshName")
            }, nativeSet);
            Console.WriteLine($"{Path.GetFileName(output)} {variant}: {sequences.Count} clips, {facialBones.Length} facial bones, jaw travel {maxJawMotion:F2} cm.");
        }
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        locale.Save(output, compress: true);
        using var baseline = MEPackageHandler.OpenMEPackage(source, forceLoadFromDisk: true);
        using var saved = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        if (baseline.Exports.Any(e => !e.Data.AsSpan().SequenceEqual(saved.GetUExport(e.UIndex).Data)))
            throw new InvalidDataException("An original localized conversation export changed.");
        foreach (string variant in new[] { "F", "M" })
        {
            var set = saved.FindExport($"{Group}.MEVR_LiaraFace_{variant}");
            var nativeSet = ObjectBinary.From<BioDynamicAnimSet>(set);
            var names = set.GetProperty<ArrayProperty<ObjectProperty>>("Sequences")
                .Select(sequence => saved.GetUExport(sequence.Value).GetProperty<NameProperty>("SequenceName").Value);
            if (!nativeSet.SequenceNamesToUnkMap.Select(entry => entry.Key).SequenceEqual(names))
                throw new InvalidDataException("The facial set's native sequence lookup did not round-trip.");
        }
        foreach (var clip in expected)
        {
            var export = saved.GetUExport(clip.Id);
            var animation = ObjectBinary.From<AnimSequence>(export);
            animation.DecompressAnimationData();
            if (export.Parent.InstancedFullPath != Group || animation.Name.Name != clip.Name ||
                animation.NumFrames != clip.Frames || animation.Bones.Count != boneNames.Count)
                throw new InvalidDataException("A baked facial animation did not round-trip.");
        }
        return 0;

        bool BelowHeadBase(int i)
        {
            for (int parent = bones[i].ParentIndex; parent > 0; parent = bones[parent].ParentIndex)
                if (parent == headBase) return true;
            return false;
        }

        AnimTrack SeatedTrack(string name)
        {
            if (sourceTracks.TryGetValue(name, out int i))
                return new AnimTrack { Positions = [seated.RawAnimationData[i].Positions[0]], Rotations = [seated.RawAnimationData[i].Rotations[0]] };
            var bone = bodyBones[name];
            return new AnimTrack { Positions = [bone.Position], Rotations = [Quaternion.Conjugate(bone.Orientation)] };
        }
    }

    private static ArrayProperty<NameProperty> Names(string property, IEnumerable<string> bones) =>
        new(bones.Select(bone => new NameProperty(bone)), property);
}
