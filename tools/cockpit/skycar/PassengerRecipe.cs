// SPDX-License-Identifier: GPL-3.0-only
using System.Security.Cryptography;
using System.Text.Json.Nodes;
using LegendaryExplorerCore.GameFilesystem;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Shaders;
using LegendaryExplorerCore.Unreal.BinaryConverters;

// Passenger-only counterpart of the old full-car recipe. The local game supplies the
// clip, emitter and original shader. Store just registration values and differences.
internal static class PassengerRecipe
{
    public static int Run(string gameRoot, string path, string folder, bool encode)
    {
        var game = Path.GetFullPath(Path.Combine(gameRoot, "Game", "ME2"));
        LE2Directory.DefaultGamePath = game;
        var cooked = Path.Combine(game, "BioGame", "DLC", "DLC_EXP_Part01", "CookedPCConsole");
        string cinematic = Path.Combine(cooked, "BioD_Exp1Lvl1_710Cutscene2");
        using var source = MEPackageHandler.OpenMEPackage(cinematic + "_LOC_INT.pcc", forceLoadFromDisk:true);
        using var effects = MEPackageHandler.OpenMEPackage(cinematic + ".pcc", forceLoadFromDisk:true);
        var clip = ObjectBinary.From<AnimSequence>(source.GetUExport(132));
        clip.DecompressAnimationData();
        var cache = ShaderCacheManipulator.GetAllShadersForMaterials(new[] {2355,2356,4229}.Select(effects.GetUExport).ToList());
        var shader = cache.Shaders[Guid.Parse("96451f7d-f5b4-4449-ac3e-4807c273ea4f")].ShaderByteCode.ToArray();
        string motion = Path.Combine(folder, "passenger-motion.json");
        string rear = Path.Combine(folder, "rear", "rear-registration.json");
        string amber = Path.Combine(folder, "CarControl_Amber.dxbc");
        static JsonObject Read(string file) => JsonNode.Parse(File.ReadAllText(file))!.AsObject();
        static string Hash(byte[] data) => Convert.ToHexString(SHA256.HashData(data));
        var recipe = encode ? new JsonObject() : Read(path);
        var pose = encode ? Read(motion) : recipe["motion"]!.AsObject();
        if (pose["frames"]!.GetValue<int>() != 900 || pose["changedTracks"]!.AsObject().Count != 3)
            throw new InvalidDataException("Unexpected passenger motion.");
        using var stock = new MemoryStream();
        using var edited = new MemoryStream();
        foreach (string name in new[] {"RightShoulder", "RightElbow", "RightWrist"})
        {
            var rotations = clip.RawAnimationData[Array.IndexOf(clip.Bones.ToArray(),name)].Rotations;
            var frames = pose["changedTracks"]![name]!.AsArray();
            if (frames.Count != 900) throw new InvalidDataException("Incomplete arm track.");
            for (int f=0; f<frames.Count; ++f)
            {
                var q = rotations[f % rotations.Count];
                float[] anchor = [q.X,q.Y,q.Z,q.W];
                for (int i=0; i<4; ++i)
                {
                    double value = frames[f]![i]!.GetValue<double>();
                    float result = (float)(encode ? value : value + anchor[i]);
                    stock.Write(BitConverter.GetBytes(anchor[i]));
                    edited.Write(BitConverter.GetBytes(result));
                    frames[f]![i] = encode ? (double)result - anchor[i] : result;
                }
            }
        }
        stock.Write(shader);
        if (encode)
        {
            if (File.Exists(path)) throw new IOException("Choose a fresh recipe path.");
            var tint = File.ReadAllBytes(amber);
            if (tint.Length != shader.Length) throw new InvalidDataException("Unexpected shader length.");
            var patches = new JsonArray();
            for (int i=0; i<tint.Length; ++i)
                if (shader[i] != tint[i]) patches.Add(new JsonArray(i,(int)tint[i]));
            var seat = Read(rear);
            var placement = new JsonObject();
            foreach (string key in new[]{"seat","yaw","rootNativeCm","hipNativeCm"})
                placement[key] = seat[key]!.DeepClone();
            edited.Write(tint);
            recipe["stock"] = Hash(stock.ToArray());
            recipe["result"] = Hash(edited.ToArray());
            recipe["tint"] = patches;
            recipe["motion"] = pose;
            recipe["rear"] = placement;
            File.WriteAllText(path, recipe.ToJsonString());
        }
        else
        {
            if (recipe["stock"]!.GetValue<string>() != Hash(stock.ToArray()))
                throw new InvalidDataException("Unsupported cinematic clip or shader.");
            foreach (var patch in recipe["tint"]!.AsArray())
                shader[patch![0]!.GetValue<int>()] = patch[1]!.GetValue<byte>();
            edited.Write(shader);
            if (recipe["result"]!.GetValue<string>() != Hash(edited.ToArray()))
                throw new InvalidDataException("Passenger reconstruction failed verification.");
            if (Directory.Exists(folder)) throw new IOException("Choose a fresh passenger input folder.");
            Directory.CreateDirectory(Path.GetDirectoryName(rear)!);
            File.WriteAllText(motion, pose.ToJsonString());
            File.WriteAllText(rear, recipe["rear"]!.ToJsonString());
            File.WriteAllBytes(amber, shader);
        }
        Console.WriteLine($"Verified passenger tracks and tint {Hash(edited.ToArray())}.");
        return 0;
    }
}
