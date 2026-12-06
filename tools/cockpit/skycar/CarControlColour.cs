// SPDX-License-Identifier: GPL-3.0-only
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Shaders;
using LegendaryExplorerCore.Unreal.BinaryConverters;
using System.Text.Json;

internal static class CarControlColour
{
    private const string ConsoleMaterial = "BioVFX_Env_EXP1_Lvl2.Materials.CarControl_Console_mat";
    private const string AmberMaterial = "CarControl_Console_MEVR_Amber";
    private const string ParticleFactory = "FParticleVertexFactory";
    private static readonly Guid OriginalPixelShader = Guid.Parse("96451f7d-f5b4-4449-ac3e-4807c273ea4f");

    public static int Inspect(IMEPackage package, string output)
    {
        var surface = package.FindExport(ConsoleMaterial);
        var (map, _) = ShaderCacheManipulator.GetMaterialShaderMapAndShaders(surface);
        var cache = ObjectBinary.From<ShaderCache>(package.FindExport("SeekFreeShaderCache"));
        Directory.CreateDirectory(output);
        foreach (var reference in map.MeshShaderMaps.Single(mesh => mesh.VertexFactoryType.Name == ParticleFactory).Shaders)
        {
            var shader = cache.Shaders[reference.Value.Id];
            Console.WriteLine($"{shader.ShaderType.Name} {shader.Guid}");
            File.WriteAllBytes(Path.Combine(output, $"{shader.ShaderType.Name}-{shader.Guid}.dxbc"), shader.ShaderByteCode);
        }
        foreach (var expression in map.UniformPixelVectorExpressions.Concat(map.UniformPixelScalarExpressions))
            Console.WriteLine(JsonSerializer.Serialize(expression, expression.GetType(), new JsonSerializerOptions {IncludeFields=true}));
        return 0;
    }

    public static int Build(IMEPackage package, string input, string tintedShader, string output)
    {
        if (package.Game != MEGame.LE2 || File.Exists(output) || Path.GetFileName(input) != Path.GetFileName(output))
            throw new InvalidDataException("Use a fresh same-name LE2 chase candidate.");
        var materialExport = package.FindExport(ConsoleMaterial);
        var material = ObjectBinary.From<Material>(materialExport);
        var cacheExport = package.FindExport("SeekFreeShaderCache");
        var cache = ObjectBinary.From<ShaderCache>(cacheExport);
        // Read the donor map independently because the copy helper updates its shared parameter set.
        var donorCache = ObjectBinary.From<ShaderCache>(cacheExport);
        var map = donorCache.MaterialShaderMaps.Single(candidate => candidate.Value.ID == material.SM3MaterialResource.ID).Value;
        var particle = map.MeshShaderMaps.Single(mesh => mesh.VertexFactoryType.Name == ParticleFactory);
        if (!particle.Shaders.Any(shader => shader.Value.Id == OriginalPixelShader))
            throw new InvalidDataException("Expected the verified stock CarControl particle shader.");
        var tinted = File.ReadAllBytes(tintedShader);
        var original = cache.Shaders[OriginalPixelShader].ShaderByteCode;
        if (tinted.Length != original.Length || !tinted.AsSpan(0, 4).SequenceEqual("DXBC"u8) ||
            tinted.AsSpan().SequenceEqual(original))
            throw new InvalidDataException("The amber shader blob has an unexpected format.");

        var shaderIds = map.DeepCopyWithNewGuidsInto(cache, out Guid amberMap);
        foreach (var (oldId, newId) in shaderIds)
        {
            var shader = cache.Shaders[oldId].Clone();
            shader.Guid = newId;
            if (oldId == OriginalPixelShader) shader.ReplaceByteCode(tinted);
            cache.Shaders.Add(newId, shader);
        }
        material.SM3MaterialResource.ID = amberMap;
        materialExport.ObjectName = AmberMaterial;
        materialExport.WriteBinary(material);
        cacheExport.WriteBinary(cache);

        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(output))!);
        package.Save(output, compress: true);
        using var baseline = MEPackageHandler.OpenMEPackage(input, forceLoadFromDisk: true);
        using var saved = MEPackageHandler.OpenMEPackage(output, forceLoadFromDisk: true);
        var originalCache = ObjectBinary.From<ShaderCache>(baseline.GetUExport(cacheExport.UIndex));
        var newCache = ObjectBinary.From<ShaderCache>(saved.GetUExport(cacheExport.UIndex));
        var different = baseline.Exports.Where(e => e.UIndex != cacheExport.UIndex &&
            !e.Data.AsSpan().SequenceEqual(saved.GetUExport(e.UIndex).Data)).Select(e => e.UIndex).ToArray();
        var updated = ObjectBinary.From<Material>(saved.GetUExport(materialExport.UIndex));
        if (!different.SequenceEqual(new[] {materialExport.UIndex}) ||
            updated.SM3MaterialResource.ID != amberMap ||
            !newCache.Shaders[shaderIds[OriginalPixelShader]].ShaderByteCode.AsSpan().SequenceEqual(tinted) ||
            originalCache.Shaders.Any(entry => !entry.Value.ShaderByteCode.AsSpan().SequenceEqual(newCache.Shaders[entry.Key].ShaderByteCode)) ||
            originalCache.MaterialShaderMaps.Any(entry => !newCache.MaterialShaderMaps.Any(mapEntry => mapEntry.Value.ID == entry.Value.ID)))
            throw new InvalidDataException("Amber material link or existing package data failed verification.");
        Console.WriteLine("Verified separate amber CarControl map and original shader bytecode. The passenger emitter, art, motion and other exports match the input.");
        return 0;
    }
}
