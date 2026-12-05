// SPDX-License-Identifier: GPL-3.0-only
using System;
using System.IO;
using System.Linq;
using System.Collections.Generic;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using LegendaryExplorerCore.Textures;
using LegendaryExplorerCore.Unreal.Classes;
using System.Numerics;
using Morph = LegendaryExplorerCore.Unreal.BinaryConverters.BioMorphFace;

namespace Mevr.Rig;

internal static class PortraitCast
{
    static void CheckDestination(string output, params string[] inputs)
    {
        string destination = Path.GetFullPath(output);
        if (inputs.Any(input => string.Equals(Path.GetFullPath(input), destination, StringComparison.OrdinalIgnoreCase)))
            throw new ArgumentException("Use a separate destination for the preview package.");
    }

    static void ShapeUpperLashes(string maps, SkeletalMesh mesh, Morph morph)
    {
        var file = Path.Combine(maps, "lash-offsets.txt");
        if (!File.Exists(file)) return;
        var strokes = File.ReadAllLines(file).Select(line => line.Split(' ').Select(x => float.Parse(x, System.Globalization.CultureInfo.InvariantCulture)).ToArray()).ToArray();
        for (int l = 0; l < mesh.LODModels.Length; l++)
        {
            var lod = mesh.LODModels[l];
            if (l > 0 && !lod.Sections.Any(s => s.MaterialIndex == 2))
            {
                Console.WriteLine($"LOD {l} has no dedicated lash section");
                continue;
            }
            var card = lod.Sections.Single(s => s.MaterialIndex == 2);
            var ids = lod.IndexBuffer.Skip((int)card.BaseIndex).Take(checked((int)card.NumTriangles * 3)).Distinct().ToArray();
            int moved = 0;
            foreach (var id in ids)
            {
                var v = lod.VertexBufferGPUSkin.VertexData[id];
                var row = strokes.SingleOrDefault(r => Math.Abs(r[0] - (float)v.UV.X) < .00001f && Math.Abs(r[1] - (float)v.UV.Y) < .00001f);
                if (row == null) continue;
                morph.LODs[l][id] += new Vector3(row[2], Math.Sign(morph.LODs[l][id].Y) * row[3], row[4]);
                moved++;
            }
            if (moved != 2 * strokes.Length) throw new InvalidDataException($"Expected {2 * strokes.Length} upper lash vertices, found {moved} in LOD {l}");
            Console.WriteLine($"Extended {moved} upper lash vertices in LOD {l}");
        }
    }
    public static int Native(string[] args)
    {
        if (args.Length < 4)
            throw new ArgumentException("portrait-native-liara-le1 <source.pcc> <output.pcc> <maps>");
        CheckDestination(args[2], args[1]);
        using var pack = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        if (pack.Game != MEGame.LE1) throw new InvalidDataException("Expected LE1");
        var maps = args[3];
        var face = pack.Exports.Single(e => e.InstancedFullPath == "BIOG_Hench_FAC.ASA.hench_asari");
        var over = pack.Exports.Single(e => e.Parent == face && e.ClassName == "BioMaterialOverride");
        ExportEntry Clone(ExportEntry src, string name) { var c = src.Clone(); c.ObjectName = name; pack.AddExport(c); return c; }
        var tex = over.GetProperty<ArrayProperty<StructProperty>>("m_aTextureOverrides");
        StructProperty Param(string name) => tex.Single(q => q.GetProp<NameProperty>("nName").Value.Instanced == name);
        ExportEntry Change(string name, string map, string id)
        {
            var param = Param(name).GetProp<ObjectProperty>("m_pTexture");
            var local = Clone((ExportEntry)pack.GetEntry(param.Value), id);
            var t = new Texture2D(local);
            var fmt = Image.getPixelFormatType(t.TextureFormat);
            t.Replace(Image.LoadFromFile(Path.Combine(maps, map), PixelFormat.ARGB), local.GetProperties(), isPackageStored: true, forcedNewFormat: fmt, forceMipping: true);
            param.Value = local.UIndex;
            return local;
        }
        var includeFace = File.Exists(Path.Combine(maps, "native-le1-face.png"));
        if (includeFace) Change("ASA_HED_Diff", "native-le1-face.png", "MEVR_Liara75_Face");
        var eye = Change("EYE_Diff", "iris.png", "MEVR_Liara75_Iris");
        over.WriteProperty(tex);
        var colors = over.GetProperty<ArrayProperty<StructProperty>>("m_aColorOverrides");
        var white = colors.Single(c => c.GetProp<NameProperty>("nName").Value.Instanced == "EYE_White_Colour_Vector").GetProp<StructProperty>("cValue");
        var tint = File.ReadAllText(Path.Combine(maps, "sclera-tint.txt")).Split(' ').Select(x => float.Parse(x, System.Globalization.CultureInfo.InvariantCulture)).ToArray();
        for (int i = 0; i < 3; i++) white.GetProp<FloatProperty>(new[] { "R", "G", "B" }[i]).Value = tint[i];
        over.WriteProperty(colors);
        var original = (ExportEntry)pack.GetEntry(face.GetProperty<ObjectProperty>("m_oBaseHead").Value);
        var mesh = Clone(original, "MEVR_Liara75_Head");
        var binary = ObjectBinary.From<SkeletalMesh>(mesh);
        if (File.Exists(Path.Combine(maps, "lash-offsets.txt")))
        {
            var morph = ObjectBinary.From<Morph>(face);
            ShapeUpperLashes(maps, binary, morph);
            face.WriteBinary(morph);
        }
        var lash = Clone((ExportEntry)pack.GetEntry(binary.Materials[2]), "MEVR_Liara75_LashMat");
        var lashParams = lash.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues");
        var op = lashParams.Single(q => q.GetProp<NameProperty>("ParameterName").Value.Instanced == "HED_Lash_Diff").GetProp<ObjectProperty>("ParameterValue");
        var atlas = Clone(eye, "MEVR_Liara75_Lashes");
        new Texture2D(atlas).Replace(Image.LoadFromFile(Path.Combine(maps, "lash.png"), PixelFormat.ARGB), atlas.GetProperties(), isPackageStored: true, forcedNewFormat: PixelFormat.ARGB, forceMipping: true);
        op.Value = atlas.UIndex;
        lash.WriteProperty(lashParams);
        binary.Materials[2] = lash.UIndex;
        var roomPawn = pack.Exports.SingleOrDefault(e => e.InstancedFullPath == "TheWorld.PersistentLevel.BioPawn_3" && Path.GetFileName(args[1]).Equals("BIOA_NOR10_08_DSG.pcc", StringComparison.OrdinalIgnoreCase));
        if (roomPawn != null)
        {
            var comp = (ExportEntry)pack.GetEntry(roomPawn.GetProperty<ObjectProperty>("m_oHeadMesh").Value);
            if (comp.GetProperty<ObjectProperty>("SkeletalMesh").Value != original.UIndex) throw new InvalidDataException("Unexpected room actor head");
            var positions = ObjectBinary.From<Morph>(face).LODs;
            for (int l = 0; l < positions.Length; l++)
            {
                var verts = binary.LODModels[l].VertexBufferGPUSkin.VertexData;
                if (positions[l].Length != verts.Length) throw new InvalidDataException("Room head topology mismatch");
                for (int i = 0; i < verts.Length; i++) verts[i].Position = positions[l][i];
            }
            comp.WriteProperty(new ObjectProperty(mesh.UIndex, "SkeletalMesh"));
            var slots = comp.GetProperty<ArrayProperty<ObjectProperty>>("Materials");
            if (slots.Count != 3) throw new InvalidDataException("Expected three serialized room head materials");
            foreach (var slot in slots)
            {
                var mat = (ExportEntry)pack.GetEntry(slot.Value);
                if (mat.Parent != roomPawn) throw new InvalidDataException("Room material isn't actor-local");
                var params2 = mat.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues");
                foreach (var param in params2)
                {
                    var id = param.GetProp<NameProperty>("ParameterName").Value.Instanced;
                    if (id == "EYE_Diff" || (includeFace && id == "ASA_HED_Diff"))
                        param.GetProp<ObjectProperty>("ParameterValue").Value = Param(id).GetProp<ObjectProperty>("m_pTexture").Value;
                }
                mat.WriteProperty(params2);
                var vec = mat.GetProperty<ArrayProperty<StructProperty>>("VectorParameterValues");
                var color = vec.Single(v => v.GetProp<NameProperty>("ParameterName").Value.Instanced == "EYE_White_Colour_Vector").GetProp<StructProperty>("ParameterValue");
                for (int i = 0; i < 3; i++) color.GetProp<FloatProperty>(new[] { "R", "G", "B" }[i]).Value = tint[i];
                mat.WriteProperty(vec);
                if (slot == slots[2]) mat.WriteProperty(new ObjectProperty(lash.UIndex, "Parent"));
            }
            Console.WriteLine("Bound the three serialized materials and morphed head on " + comp.InstancedFullPath);
        }
        mesh.WriteBinary(binary);
        face.WriteProperty(new ObjectProperty(mesh.UIndex, "m_oBaseHead"));
        pack.Save(args[2]);
        using var read = MEPackageHandler.OpenMEPackage(args[2], forceLoadFromDisk: true);
        var reread = read.Exports.Single(e => e.InstancedFullPath == face.InstancedFullPath);
        if (read.GetEntry(reread.GetProperty<ObjectProperty>("m_oBaseHead").Value).ObjectName.Instanced != "MEVR_Liara75_Head") throw new InvalidDataException("Lost LE1 actor binding");
        var verifyNames = new List<string> { "MEVR_Liara75_Iris", "MEVR_Liara75_Lashes" };
        if (includeFace) verifyNames.Add("MEVR_Liara75_Face");
        foreach (var name in verifyNames)
        {
            var map = new Texture2D(read.Exports.Single(e => e.ObjectName.Instanced == name));
            Console.WriteLine($"{name}: {map.TextureFormat}, {map.Mips.Count} mips");
        }
        return 0;
    }
    static void Props(IMEPackage p, PropertyCollection props, string prefix)
    {
        foreach (var v in props)
        {
            if (v is ArrayProperty<StructProperty> a) { Console.WriteLine($"{prefix}{v.Name} [{a.Count}]"); foreach (var item in a.Take(100)) Props(p, item.Properties, prefix + "  "); }
            else if (v is StructProperty t) Props(p, t.Properties, prefix + v.Name + ".");
            else if (v is ObjectProperty o) Console.WriteLine($"{prefix}{v.Name}={p.GetEntry(o.Value)?.InstancedFullPath}");
            else if (v is FloatProperty f) Console.WriteLine($"{prefix}{v.Name}={f.Value}");
            else Console.WriteLine($"{prefix}{v.Name}={v}");
        }
    }
    public static int Run(string[] args)
    {
        if (args.Length < 4)
            throw new ArgumentException("portrait-cast-le1-on-le3 <LE1 source.pcc> <LE3 scene.pcc> <output.pcc|probe> [maps]");
        if (args[3] != "probe")
            CheckDestination(args[3], args[1], args[2]);
        using var le1 = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
        using var le3 = MEPackageHandler.OpenMEPackage(args[2], forceLoadFromDisk: true);
        var ex = le1.Exports.Single(e => e.InstancedFullPath == "BIOG_Hench_FAC.ASA.hench_asari");
        var m = ObjectBinary.From<Morph>(ex);
        var head = ObjectBinary.From<SkeletalMesh>(Lex.FindMesh(le1, "PROBase.ASA_HED_PROBASE_MDL"));
        var actor = Lex.FindMesh(le3, "Liara.ASA_HED_PROBASE_MDL");
        var dst = ObjectBinary.From<SkeletalMesh>(actor);
        Console.WriteLine("morph vertices by LOD " + string.Join(",", m.LODs.Select(x => x.Length)));
        if (args[3] == "probe")
        {
            Props(le1, ex.GetProperties(), "");
            Props(le1, le1.Exports.Single(e => e.Parent == ex && e.ClassName == "BioMaterialOverride").GetProperties(), "");
            foreach (int i in dst.Materials)
            {
                var mat = le3.GetEntry(i) as ExportEntry;
                for (int k = 0; mat != null && k < 3; k++)
                {
                    Console.WriteLine("MATERIAL " + mat.InstancedFullPath);
                    Props(le3, mat.GetProperties(), "");
                    var parent = mat.GetProperty<ObjectProperty>("Parent");
                    mat = parent == null ? null : le3.GetEntry(parent.Value) as ExportEntry;
                }
            }
            return 0;
        }
        if (le1.Game != MEGame.LE1 || le3.Game != MEGame.LE3 || head.LODModels.Length != m.LODs.Length) throw new InvalidDataException();
        if (args.Length > 4) ShapeUpperLashes(args[4], head, m);
        var ix = head.RefSkeleton.Select(b => Array.FindIndex(dst.RefSkeleton, t => t.Name.Instanced.Equals(b.Name.Instanced, StringComparison.OrdinalIgnoreCase))).ToArray();
        if (ix.Any(i => i < 0) || ix.Distinct().Count() != dst.RefSkeleton.Length) throw new InvalidDataException("Bone names differ");
        for (int b = 0; b < ix.Length; b++)
            if (ix[head.RefSkeleton[b].ParentIndex] != dst.RefSkeleton[ix[b]].ParentIndex) throw new InvalidDataException("Bone hierarchy differs");
        for (int l = 0; l < head.LODModels.Length; l++)
        {
            var lod = head.LODModels[l];
            var verts = lod.VertexBufferGPUSkin.VertexData;
            if (verts.Length != m.LODs[l].Length) throw new InvalidDataException("Morph length differs");
            for (int v = 0; v < verts.Length; v++) verts[v].Position = m.LODs[l][v];
            foreach (var chunk in lod.Chunks) for (int b = 0; b < chunk.BoneMap.Length; b++) chunk.BoneMap[b] = (ushort)ix[chunk.BoneMap[b]];
            lod.ActiveBoneIndices = lod.ActiveBoneIndices.Select(i => (ushort)ix[i]).OrderBy(i => i).ToArray();
            lod.RequiredBones = lod.RequiredBones.Select(i => (byte)ix[i]).OrderBy(i => i).ToArray();
        }
        dst.LODModels = head.LODModels;
        foreach (var bone in ex.GetProperty<ArrayProperty<StructProperty>>("m_aFinalSkeleton"))
        {
            var name = bone.GetProp<NameProperty>("nName").Value.Instanced;
            var b = Array.FindIndex(dst.RefSkeleton, x => x.Name.Instanced.Equals(name, StringComparison.OrdinalIgnoreCase));
            var xyz = bone.GetProp<StructProperty>("vPos");
            if (b < 0 || xyz == null) throw new InvalidDataException("Missing morph bone " + name);
            dst.RefSkeleton[b].Position = new Vector3(xyz.GetProp<FloatProperty>("X").Value, xyz.GetProp<FloatProperty>("Y").Value, xyz.GetProp<FloatProperty>("Z").Value);
        }
        if (args.Length > 4 && Directory.Exists(args[4]))
        {
            var maps = args[4];
            var lashMat = (ExportEntry)le3.GetEntry(dst.Materials[2]);
            var template = lashMat.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues").First();
            void Bind(int slot, string original, string parameter, string file, string mapName, PixelFormat format)
            {
                var mat = (ExportEntry)le3.GetEntry(dst.Materials[slot]);
                var old = le3.Exports.SingleOrDefault(e => e.ClassName == "Texture2D" && e.InstancedFullPath == original);
                if (old == null && slot == 1)
                    old = le3.Exports.Single(e => e.InstancedFullPath == "BIOG_Humanoid_MASTER_MTR_R.Eye.HMM_EYE_MASTER_Diffuse");
                if (old == null) throw new InvalidDataException("Missing texture template " + original);
                var local = old.Clone();
                local.ObjectName = mapName;
                le3.AddExport(local);
                var texture = new Texture2D(local);
                var image = Image.LoadFromFile(Path.Combine(maps, file), PixelFormat.ARGB);
                texture.Replace(image, local.GetProperties(), isPackageStored: true, forcedNewFormat: format, forceMipping: true);
                var entries = mat.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues") ?? new ArrayProperty<StructProperty>("TextureParameterValues");
                var param = entries.FirstOrDefault(i => i.GetProp<NameProperty>("ParameterName").Value.Instanced == parameter);
                if (param == null)
                {
                    param = (StructProperty)template.DeepClone();
                    param.GetProp<NameProperty>("ParameterName").Value = parameter;
                    foreach (var prop in param.GetProp<StructProperty>("ExpressionGUID").Properties.OfType<IntProperty>()) prop.Value = 0;
                    entries.Add(param);
                }
                param.GetProp<ObjectProperty>("ParameterValue").Value = local.UIndex;
                mat.WriteProperty(entries);
            }
            Bind(0, "BIOG_ASA_HED_PROLiara_R.Liara.ASA_HED_PROLiara_Diff_Stack", "Diffuse_Map", "face.png", "MEVR_LE1_Liara_Face", PixelFormat.DXT5);
            Bind(0, "BIOG_ASA_HED_PROLiara_R.Liara.ASA_HED_PROLiara_Norm", "Normal_Map", "normal.png", "MEVR_LE1_Liara_Normal", PixelFormat.DXT1);
            Bind(1, "BIOG_HMM_HED_PROMorph.Eye.EYE_Diff", "EYE_Diff", "iris.png", "MEVR_LE1_Liara_Iris", PixelFormat.ARGB);
            Bind(2, "BIOG_Humanoid_MASTER_MTR_R.Human.HMF_HED_PROLash_Opac_M01", "HED_Lash_Diff", "lash.png", "MEVR_LE1_Liara_Lash", PixelFormat.ARGB);
            var eyeMat = (ExportEntry)le3.GetEntry(dst.Materials[1]);
            var vectors = eyeMat.GetProperty<ArrayProperty<StructProperty>>("VectorParameterValues");
            var settings = le1.Exports.Single(e => e.Parent == ex && e.ClassName == "BioMaterialOverride");
            var source = settings.GetProperty<ArrayProperty<StructProperty>>("m_aColorOverrides");
            if (source != null) foreach (var v in vectors)
            {
                var input = source.FirstOrDefault(x => x.GetProp<NameProperty>("nName").Value == v.GetProp<NameProperty>("ParameterName").Value);
                var color = input?.Properties.OfType<StructProperty>().FirstOrDefault();
                if (color != null) foreach (var c in v.GetProp<StructProperty>("ParameterValue").Properties.OfType<FloatProperty>()) c.Value = color.GetProp<FloatProperty>(c.Name).Value;
            }
            var tintPath = Path.Combine(maps, "sclera-tint.txt");
            if (File.Exists(tintPath))
            {
                var tint = File.ReadAllText(tintPath).Split(' ').Select(x => float.Parse(x, System.Globalization.CultureInfo.InvariantCulture)).ToArray();
                var white = vectors.Single(v => v.GetProp<NameProperty>("ParameterName").Value.Instanced == "EYE_White_Colour_Vector").GetProp<StructProperty>("ParameterValue");
                for (int c = 0; c < 3; c++) white.GetProp<FloatProperty>(new[] { "R", "G", "B" }[c]).Value = tint[c];
            }
            eyeMat.WriteProperty(vectors);
        }
        actor.WriteBinary(dst);
        le3.Save(args[3]);
        using var check = MEPackageHandler.OpenMEPackage(args[3], forceLoadFromDisk: true);
        var result = ObjectBinary.From<SkeletalMesh>(Lex.FindMesh(check, "Liara.ASA_HED_PROBASE_MDL"));
        for (int l = 0; l < m.LODs.Length; l++)
        {
            var verts = result.LODModels[l].VertexBufferGPUSkin.VertexData;
            if (!verts.Select(v => v.Position).SequenceEqual(m.LODs[l])) throw new InvalidDataException("ME3 cooked readback differs from LE1 morph");
        }
        Console.WriteLine("Verified LE1 morph positions in cooked LE3 LODs");
        return 0;
    }
}
