// SPDX-License-Identifier: GPL-3.0-only
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using LegendaryExplorerCore.Unreal.BinaryConverters;

namespace Mevr.Rig;

internal sealed class FaceWispProfile
{
    public sealed class Strand
    {
        public string Name { get; set; }
        public int[][] VertexRanges { get; set; }
        public float[] Root { get; set; }
        public float[] Hinge { get; set; }
        public string BaseBone => $"HairWisp{Name}_1";
        public string TipBone => $"HairWisp{Name}_2";
    }

    public string VertexSha256 { get; set; }
    public List<Strand> Strands { get; set; } = new();

    public bool Plan(SkeletalMesh mesh, HairPlan plan, Report report)
    {
        // The recipe refers to particular LOD 0 cards. A different mesh keeps its usual sector rig.
        using var data = new MemoryStream();
        using var writer = new BinaryWriter(data);
        foreach (var vertex in mesh.LODModels[0].VertexBufferGPUSkin.VertexData)
        {
            writer.Write(vertex.Position.X);
            writer.Write(vertex.Position.Y);
            writer.Write(vertex.Position.Z);
            writer.Write((float)vertex.UV.X);
            writer.Write((float)vertex.UV.Y);
        }
        string actual = Convert.ToHexString(SHA256.HashData(data.GetBuffer().AsSpan(0, checked((int)data.Length))));
        if (!string.Equals(VertexSha256, actual, StringComparison.OrdinalIgnoreCase))
        {
            report.Line($"face wisps: unrecognized LOD 0 vertices ({actual}); using sector weights");
            return false;
        }
        foreach (var strand in Strands)
        {
            plan.Generated.Add(new BonePlan { Name = strand.BaseBone, Parent = plan.Scalp, At = strand.Root });
            plan.Generated.Add(new BonePlan { Name = strand.TipBone, Parent = strand.BaseBone, At = strand.Hinge });
            report.Line($"face wisp {strand.Name}: {strand.VertexRanges.Sum(range => range[1])} LOD 0 vertices");
        }
        return true;
    }

    public Dictionary<int, Dictionary<int, float>> CompileWeights(SkeletalMesh mesh, int scalp)
    {
        int Bone(string name) => Array.FindIndex(mesh.RefSkeleton, bone => bone.Name.Instanced == name);
        var vertices = mesh.LODModels[0].VertexBufferGPUSkin.VertexData;
        var result = new Dictionary<int, Dictionary<int, float>>();
        foreach (var strand in Strands)
        {
            int root = Bone(strand.BaseBone), tip = Bone(strand.TipBone);
            foreach (var range in strand.VertexRanges)
            {
                for (int index = range[0]; index < range[0] + range[1]; ++index)
                {
                    // The card's UV V increases from root to tip. Roots share the scalp transform exactly.
                    float along = (float)vertices[index].UV.Y;
                    float amount = Math.Clamp((along - .15f) / .45f, 0, 1);
                    amount *= amount * (3 - 2 * amount);
                    float distal = Math.Clamp((along - .32f) / .52f, 0, 1);
                    result.Add(index, new Dictionary<int, float>
                    {
                        [scalp] = 1 - amount, [root] = amount * (1 - distal), [tip] = amount * distal
                    });
                }
            }
        }
        return result;
    }
}
