// SPDX-License-Identifier: GPL-3.0-only
using System.Numerics;
using System.Text.Json;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

internal static class PassengerExport
{
    public static int Run(IMEPackage chase,string cinematic,string folder, int nativeClip = 132)
    {
        Directory.CreateDirectory(folder);
        using var clip=MEPackageHandler.OpenMEPackage(cinematic,forceLoadFromDisk:true);
        var anim=ObjectBinary.From<AnimSequence>(clip.GetUExport(nativeClip));
        var body=chase.GetUExport(22147);
        var head=chase.GetUExport(22148);
        var skin=ObjectBinary.From<SkeletalMesh>(body);
        GLTF.ExportMeshesToGltf(new[]{body,head},Path.Combine(folder,"liara-source.glb"),GLTF.MaterialExportLevel.Basic);
        GLTF.ExportAnimSequenceToGltf(anim,skin.RefSkeleton,Path.Combine(folder,"liara-seated.glb"));
        anim.DecompressAnimationData();
        var options=new JsonSerializerOptions {IncludeFields=true,WriteIndented=false};
        File.WriteAllText(Path.Combine(folder,"seated-raw.json"),JsonSerializer.Serialize(new {
            anim.Bones,anim.NumFrames,anim.SequenceLength,anim.RawAnimationData,
            Skeleton=skin.RefSkeleton.Select(b=>new {Name=b.Name.Instanced,b.ParentIndex,b.Position,b.Orientation})
        },options));
        Console.WriteLine($"Exported original seated animation {anim.Name} and original Liara body/head, {skin.RefSkeleton.Length} bones.");
        return 0;
    }
}
