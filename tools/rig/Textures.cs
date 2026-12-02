// SPDX-License-Identifier: GPL-3.0-only
// mevr-rig textures: the textures on the material that covers a mesh's left forearm (research/106 section 10, stage 1b: an armour
// whose plates are only in its textures has its plate lines found there). `textures <package> <mesh> --out <folder>` writes each
// texture parameter of that section's material (its instance chain followed to the parent) as a PNG, and which material sections
// the forearm's faces use. The pictures are the player's game data: local, never committed. Uses Legendary Explorer's library
// (GPL-3.0).
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.Rig;

internal static class Textures
{
    public static int Run(string[] args)
    {
        if (args.Length < 3)
        {
            Console.Error.WriteLine("mevr-rig textures <package> <mesh> --out <folder> [--game LE1|LE2|LE3]");
            return 2;
        }
        string outDir = Program.Arg(args, "--out") ?? ".";
        Directory.CreateDirectory(outDir);
        using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        var export = Lex.FindMesh(package, args[2]);
        var mesh = ObjectBinary.From<SkeletalMesh>(export);
        var lod = mesh.LODModels[0];
        // Which sections hold the forearm's faces (a face whose first vertex rides mostly on the forearm's bones).
        var data = lod.VertexBufferGPUSkin.VertexData;
        var arm = mesh.RefSkeleton.Select(b => Shell.ArmBone(b.Name.Instanced)).ToArray();
        var armVertex = new bool[data.Length];
        foreach (var chunk in lod.Chunks)
        {
            for (int i = 0; i < chunk.NumRigidVertices + chunk.NumSoftVertices; ++i)
            {
                int v = (int)chunk.BaseVertexIndex + i;
                if (v >= data.Length) continue;
                float share = 0f;
                for (int k = 0; k < 4; ++k)
                {
                    int local = data[v].InfluenceBones[k];
                    int b = local < chunk.BoneMap.Length ? chunk.BoneMap[local] : 0;
                    if (b < arm.Length && arm[b]) share += data[v].InfluenceWeights[k] / 255f;
                }
                armVertex[v] = share >= 0.5f;
            }
        }
        var cache = new PackageCache();
        foreach (var section in lod.Sections)
        {
            int armFaces = 0;
            for (int t = 0; t < section.NumTriangles; ++t)
            {
                if (armVertex[lod.IndexBuffer[(int)section.BaseIndex + t * 3]]) ++armFaces;
            }
            string materialName = section.MaterialIndex < mesh.Materials.Length ? package.GetEntry(mesh.Materials[section.MaterialIndex])?.InstancedFullPath ?? "?" : "?";
            Console.WriteLine($"section {section.MaterialIndex}: {section.NumTriangles} faces, {armFaces} on the arm, material {materialName}");
            if (armFaces == 0 || section.MaterialIndex >= mesh.Materials.Length) continue;
            // The arm's faces in texture space (u v u v u v a line, plus 0 forearm / 1 hand by the first corner's weights), to lay over
            // the pictures.
            using (var uv = new StreamWriter(Path.Combine(outDir, $"s{section.MaterialIndex}-armuv.txt")))
            {
                for (int t = 0; t < section.NumTriangles; ++t)
                {
                    int i0 = (int)section.BaseIndex + t * 3;
                    if (!armVertex[lod.IndexBuffer[i0]]) continue;
                    var parts = new List<string>();
                    for (int k = 0; k < 3; ++k)
                    {
                        var c = data[lod.IndexBuffer[i0 + k]].UV;
                        parts.Add(((float)c.X).ToString(System.Globalization.CultureInfo.InvariantCulture));
                        parts.Add(((float)c.Y).ToString(System.Globalization.CultureInfo.InvariantCulture));
                    }
                    uv.WriteLine(string.Join(" ", parts));
                }
            }
            var seen = new HashSet<string>();
            IEntry material = package.GetEntry(mesh.Materials[section.MaterialIndex]);
            for (int depth = 0; material != null && depth < 6; ++depth)
            {
                ExportEntry m = material as ExportEntry ?? (material is ImportEntry imp ? EntryImporter.ResolveImport(imp, cache) : null);
                if (m == null)
                {
                    Console.WriteLine($"  {material.InstancedFullPath}: not found in the game files");
                    break;
                }
                Console.WriteLine($"  {m.ClassName} {m.InstancedFullPath}");
                foreach (var p in m.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues") ?? new ArrayProperty<StructProperty>("TextureParameterValues"))
                {
                    string name = p.GetProp<NameProperty>("ParameterName")?.Value.Instanced ?? "?";
                    var value = p.GetProp<ObjectProperty>("ParameterValue");
                    if (value == null || value.Value == 0 || !seen.Add(name)) continue;
                    IEntry texEntry = m.FileRef.GetEntry(value.Value);
                    ExportEntry tex = texEntry as ExportEntry ?? (texEntry is ImportEntry ti ? EntryImporter.ResolveImport(ti, cache) : null);
                    if (tex == null)
                    {
                        Console.WriteLine($"    {name}: {texEntry?.InstancedFullPath} (not found)");
                        continue;
                    }
                    string file = Path.Combine(outDir, $"s{section.MaterialIndex}-{name}.png");
                    try
                    {
                        new LegendaryExplorerCore.Unreal.Classes.Texture2D(tex).ExportToPNG(file);
                        Console.WriteLine($"    {name}: {tex.InstancedFullPath} -> {file}");
                    }
                    catch (Exception ex)
                    {
                        Console.WriteLine($"    {name}: {tex.InstancedFullPath}: {ex.GetType().Name}: {ex.Message}");
                    }
                }
                material = m.ClassName == "MaterialInstanceConstant" && m.GetProperty<ObjectProperty>("Parent") is { } parent && parent.Value != 0
                    ? m.FileRef.GetEntry(parent.Value)
                    : null;
            }
        }
        return 0;
    }
}
