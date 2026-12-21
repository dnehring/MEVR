// SPDX-License-Identifier: MIT
// The Hammerhead's gun-camera screen (v058; v056, the scope rows on the windshield alone, came from this tool at 204a8a0e, v057,
// the taller screen in front of every part, at bc811cf4).
// A screen in front of the driver's eye, taller than the windshield (the owner, 2026-12-21: "more vertical height for the fake
// window", and the Mako V2's "digital view effect"): a planar camera picture (u from y/x, v from z/x, as v056) on a surface
// that sits a little in front of the cabin's shell in each direction, smoothed so it reads as one curved screen, with the V2's
// blue film, faint scanlines, corner brackets, a FWD OPTIC label and one field readout per zoom step. v058 blends it into the
// cabin as the V2's does (the owner, 2026-12-21: "it did blend the interior and digital view so it felt like an extension"):
// the surface is built only from the parts the host draws (HH35Cabin, HH43Lamp) and lies behind the cabin's fittings (the
// overhead display), so they, the driver's body and anyone seated ahead stay in front of the picture; a dark bezel with a
// header strip houses it; the screen's blue light spills onto the cabin around it in bands that fade with distance.
// The 20 rows and the reticle keep v056's names (game/HammerheadScope finds them as before); everything else in the v055
// mission stays as it is.
// Run from the repository root: dotnet run --project tools/hammerhead/scope -c Release -- <v055 mission> <v058 mission>
// or: --verify <v058 mission>, or --survey <mission> [<map.ppm>] (every part at the eye, and which the eye meets first).
using Vertex = LegendaryExplorerCore.Unreal.BinaryConverters.StaticMeshVertexBuffer.StaticMeshFullVertex;
using System.Numerics;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using System.Security.Cryptography;
using System.Text.Json;
using LegendaryExplorerCore;
using LegendaryExplorerCore.Packages;
using LegendaryExplorerCore.Packages.CloningImportingAndRelinking;
using LegendaryExplorerCore.Unreal;
using LegendaryExplorerCore.Unreal.BinaryConverters;

string lex = Path.GetFullPath("mod-manager/ME3TweaksModManager/data/ExternalTools/Legendary Explorer (Nightly)");
if (!File.Exists(Path.Combine(lex, "LegendaryExplorerCore.dll"))) throw new FileNotFoundException("Run from the repository root (the Legendary Explorer nightly in mod-manager/)");
AssemblyLoadContext.Default.Resolving += (_, n) => { var f = Path.Combine(lex, n.Name + ".dll"); return File.Exists(f) ? AssemblyLoadContext.Default.LoadFromAssemblyPath(f) : null; };
AssemblyLoadContext.Default.ResolvingUnmanagedDll += (_, n) =>
{
    foreach (var folder in new[] { lex, Path.Combine(lex, "runtimes/win-x64/native") })
        foreach (var file in new[] { n, n + ".dll" }) if (File.Exists(Path.Combine(folder, file))) return NativeLibrary.Load(Path.Combine(folder, file));
    return IntPtr.Zero;
};
Cook.Run(args);

static class Cook
{
    // The v055 mission (tools/hammerhead/build-patch.py's COCKPIT).
    const string V055 = "05FD618AA716A5C3E5F4CA33AAB92CBC1CDF1CBB98F7159887E1CF68811EF10F";
    public const int Rows = 20;
    const int Fields = 3;
    static readonly string[] FieldNames = ["30", "12", "05"];  // core/vr/HammerheadScope's kFields, as the meshes are named
    // The picture in the eye's tangent space: as wide as v056's (the windshield's widest, +-61 degrees), and taller: from 32
    // degrees below the eye's level to 26 above at the centre (v056: -25 to +19.5), over the dash and the windshield's top edge.
    const float HalfWidth = 1.8109f, Bottom = -0.6249f, Top = 0.4877f;
    const float Width = 2 * HalfWidth, Height = Top - Bottom, Centre = (Top + Bottom) / 2;
    // Longest edge in the tangent space before a quad is split (the UVs are y/x and z/x: perspective, so a long edge would bend
    // the picture across it).
    const float MaxEdge = 0.035f;
    // The surface: how fast its distance may change across the view (units per degree), the smoothing (grid cells), and how
    // far it stays in front of the nearest cockpit surface after both (units).
    const float Slope = 3f, Clearance = 3f;
    const int Blur = 3;
    const float Cell = 0.02f;
    // Layers in front of the picture, toward the eye (units): the film, the scanlines, the frame and labels, the reticle.
    const float FilmLift = 0.3f, ScanLift = 0.45f, GlowLift = 0.7f, ReticleLift = 1.0f;
    // A scanline every half degree at the centre, a little under half of each period dark.
    const float ScanPeriod = 0.00873f, ScanDuty = 0.42f;
    // The materials' colours (HH43TerrainCollisionMaterial: unlit, translucent; rgb drawn at alpha): the Mako V2's film
    // (BIOG_MEVR_CockpitV2.V2_Vision_MIC, lighter: it lies over a picture, not the world), the scanlines, the frame's glow.
    static readonly float[] FilmColour = [0.034f, 0.105f, 0.24f, 0.14f], ScanColour = [0.0f, 0.015f, 0.04f, 0.22f], GlowColour = [0.30f, 0.85f, 1.0f, 0.9f];
    // The reticle, in degrees from the picture's centre: the gap, the arm's end, the bar's half width.
    const float ReticleGap = 0.35f, ReticleArm = 1.4f, ReticleHalfWidth = 0.08f;
    // The frame and labels, in degrees: the brackets' arm, thickness and inset; a label's pixel (5x7 glyphs).
    const float BracketArm = 3.5f, BracketThickness = 0.35f, BracketInset = 0.8f, Pixel = 0.24f;
    // The labels' outer ends: 40 degrees out each side, inside the headset's view looking ahead (the corners, at 61, are not).
    const float LabelEndU = 0.839f;
    // The parts the host draws in optic mode 1 (engine_probe's UpdateHammerheadCockpit: HH35Cabin always, HH43Lamp while the hull
    // alarm doesn't flash; HH43Alarm shares the lamps' meshes): the shell the screen lies in front of. The fittings among them
    // that hang inside the cabin lie in front of the screen instead (the overhead display, HH50_header0).
    static bool Drawn(string component) => component.StartsWith("HH35Cabin") || component.StartsWith("HH43Lamp");
    static readonly string[] Fittings = ["HH50_header0"];
    // The seated driver and the controls under the screen (MEVR_HH35_HHChunk028-040: the legs and boots at the pedals, the hands on
    // the stick and throttle): shell for the screen's depth, but the light spill never falls on them, only hides behind them.
    static bool Seated(string mesh) => mesh.StartsWith("MEVR_HH35_HHChunk0") && int.TryParse(mesh["MEVR_HH35_HHChunk0".Length..], out int n) && n >= 28 && n <= 40;
    // The screen behind a fitting: this far behind its back (units), over its outline grown by this many grid cells (the eyes'
    // parallax at its edge then shows the screen, not the shell behind it).
    const int FittingGrow = 2;
    // The bezel, in degrees: the sides and bottom, and the header strip at the top the picture unrolls from; its inner lip.
    const float BezelSide = 1.4f, BezelHeader = 3.0f, BezelLip = 0.15f, BezelLift = 0.3f;
    static readonly float[] BezelColour = [0.035f, 0.04f, 0.05f, 0.96f], LipColour = [0.30f, 0.38f, 0.46f, 0.85f];
    // The light spill: bands of SpillStep degrees out to SpillReach from the picture's edge on every drawn part, the V2's blue
    // at SpillPeak's opacity next to the screen falling off as 1 - d / reach; split until no edge spans SpillEdge degrees,
    // lifted SpillLift units toward the eye; only on the pieces the eye sees (DepthMap).
    const float SpillReach = 9f, SpillStep = 0.75f, SpillPeak = 0.30f, SpillEdge = 1.0f, SpillLift = 0.25f;
    static readonly float[] SpillColour = [0.10f, 0.27f, 0.58f];
    static int SpillBands => (int)MathF.Round(SpillReach / SpillStep);
    static float SpillAlpha(int band) => SpillPeak * (1 - (band + 0.5f) / SpillBands);

    [MethodImpl(MethodImplOptions.NoInlining)]
    public static void Run(string[] args)
    {
        LegendaryExplorerCoreLib.InitLib(TaskScheduler.Default, null, null, [MEGame.LE2]);
        if (args.Length == 2 && args[0] == "--verify") { Verify(args[1]); return; }
        if (args.Length >= 2 && args[0] == "--survey") { Survey(args[1], args.Length > 2 ? args[2] : null); return; }
        if (args.Length == 3 && args[0] == "--props")
        {
            using var package = MEPackageHandler.OpenMEPackage(args[1], forceLoadFromDisk: true);
            foreach (var e in package.Exports.Where(e => e.ObjectName.Instanced == args[2]))
                foreach (var prop in e.GetProperties()) Console.WriteLine($"{e.InstancedFullPath} {e.ClassName}: {prop.Name} = {prop}");
            return;
        }
        if (args.Length != 2) throw new ArgumentException("usage: <v055 mission> <v058 mission> | --verify <v058 mission> | --survey <mission> [<map.ppm>]");
        if (Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(args[0]))) != V055) throw new InvalidDataException("Expected the v055 mission");
        using var p = MEPackageHandler.OpenMEPackage(args[0], forceLoadFromDisk: true);
        var pawn = p.Exports.Single(e => e.ClassName == "SFXVehicleHover_Content_DLC_00_Shared" && e.Parent?.InstancedFullPath == "TheWorld.PersistentLevel");
        var chassis = p.GetUExport(pawn.GetProperty<ObjectProperty>("Mesh").Value);
        var attachments = chassis.GetProperty<ArrayProperty<StructProperty>>("Attachments");
        ExportEntry Part(StructProperty a) => p.GetUExport(a.GetProp<ObjectProperty>("Component").Value);
        ExportEntry? Mesh(ExportEntry c) { var m = c.GetProperty<ObjectProperty>("StaticMesh"); return m == null || m.Value <= 0 ? null : p.GetUExport(m.Value); }
        if (attachments.Any(a => Part(a).ObjectName.Name.StartsWith("HH56") || Part(a).ObjectName.Name.StartsWith("HH57"))) throw new InvalidDataException("Already has the scope");
        var template = attachments.Select(Part).Single(c => c.ObjectName.Instanced == "HH54FeedRow_0");

        // The cockpit parts the eye can meet: the static meshes attached at the driver's eye, unturned (all of them in v055); of the
        // drawn ones, the shell and the fittings.
        var shell = new List<Vector3>();
        var fittings = new List<Vector3>();
        var seated = new List<Vector3>();
        var meshesSeen = new HashSet<int>();
        int parts = 0;
        foreach (var a in attachments)
        {
            var c = Part(a);
            if (c.ClassName != "StaticMeshComponent" || Mesh(c) is not ExportEntry mesh) continue;
            var loc = a.GetProp<StructProperty>("RelativeLocation");
            var rot = a.GetProp<StructProperty>("RelativeRotation");
            if (loc == null || MathF.Abs(loc.GetProp<FloatProperty>("X").Value - 245.72f) > .01f || MathF.Abs(loc.GetProp<FloatProperty>("Y").Value) > .01f ||
                MathF.Abs(loc.GetProp<FloatProperty>("Z").Value - 112.17f) > .01f || (rot != null && rot.Properties.OfType<IntProperty>().Any(i => i.Value != 0)))
                throw new InvalidDataException($"{c.ObjectName}: not at the driver's eye");
            parts++;
            if (!Drawn(c.ObjectName.Name) || !meshesSeen.Add(mesh.UIndex)) continue;
            var lod = ObjectBinary.From<StaticMesh>(mesh).LODModels.Single();
            var corners = lod.IndexBuffer.Select(i => lod.PositionVertexBuffer.VertexData[i]).ToList();
            (Fittings.Contains(mesh.ObjectName.Instanced) ? fittings : shell).AddRange(corners);
            if (Seated(mesh.ObjectName.Instanced)) seated.AddRange(corners);
        }
        if (seated.Count == 0) throw new InvalidDataException("The seated driver's meshes (MEVR_HH35_HHChunk028-040) aren't drawn");
        if (fittings.Count == 0) throw new InvalidDataException("The overhead display (HH50_header0) isn't drawn");
        var surface = new Surface(shell, fittings);
        Console.WriteLine($"cockpit: {parts} parts, {meshesSeen.Count} drawn meshes, {shell.Count / 3} shell and {fittings.Count / 3} fitting triangles; the screen {surface.Margin:F1} units " +
            $"in front of its smoothed depth, behind the fittings over {surface.Raised} cells ({surface.Short} of them short of the shell), {surface.Nearest:F0}..{surface.Farthest:F0} " +
            $"units from the eye (centre {surface.At(0, Centre):F0}, top {surface.At(0, Top):F0}, bottom {surface.At(0, Bottom):F0})");

        // The materials: the rows' picture (the cockpit's unlit textured material, the mod's render target in Texture), and the
        // film, scanlines and glow over the cockpit's translucent unlit colour.
        var unlit = p.Exports.Single(e => e.InstancedFullPath == "HH43Shaders.HH43Surface_0");
        if (p.GetEntry(unlit.GetProperty<ObjectProperty>("Parent").Value)?.ObjectName.Name != "HH43EmissiveTexturedMaterial") throw new InvalidDataException("HH43Surface_0's parent moved");
        var scope = EntryCloner.CloneEntry(unlit);
        scope.ObjectName = new NameReference("HH56Scope");
        var tint = p.Exports.Single(e => e.InstancedFullPath == "HH43Shaders.HH43Surface_6");
        if (p.GetEntry(tint.GetProperty<ObjectProperty>("Parent").Value)?.ObjectName.Name != "HH43TerrainCollisionMaterial") throw new InvalidDataException("HH43Surface_6's parent moved");
        ExportEntry Colour(string name, float[] rgba)
        {
            var m = EntryCloner.CloneEntry(tint);
            m.ObjectName = new NameReference(name);
            var values = m.GetProperty<ArrayProperty<StructProperty>>("VectorParameterValues");
            var value = values.Single(v => v.GetProp<NameProperty>("ParameterName").Value == "CollisionColor").GetProp<StructProperty>("ParameterValue");
            foreach (var (channel, i) in new[] { ("R", 0), ("G", 1), ("B", 2), ("A", 3) }) value.GetProp<FloatProperty>(channel).Value = rgba[i];
            m.WriteProperty(values);
            return m;
        }
        var film = Colour("HH57Film", FilmColour);
        var scan = Colour("HH57Scan", ScanColour);
        var glow = Colour("HH57Glow", GlowColour);
        var red = p.Exports.Single(e => e.ClassName == "MaterialInstanceConstant" && e.ObjectName.Name == "HH43RedEmissive");

        ExportEntry ClonePart(string name, ExportEntry mesh, params ExportEntry[] materials)
        {
            var link = chassis.GetProperty<ArrayProperty<StructProperty>>("Attachments").Single(a => Part(a) == template);
            var c = EntryCloner.CloneEntry(template);
            c.ObjectName = p.GetNextIndexedName(name);
            link.GetProp<ObjectProperty>("Component").Value = c.UIndex;
            attachments.Add(link);
            c.WriteProperty(new ObjectProperty(mesh.UIndex, "StaticMesh"));
            c.WriteProperty(new ArrayProperty<ObjectProperty>(materials.Select(m => new ObjectProperty(m.UIndex)).ToList(), "Materials"));
            c.WriteProperty(new BoolProperty(true, "HiddenGame"));
            c.WriteProperty(new BoolProperty(false, "CastShadow"));
            return c;
        }
        var meshTemplate = Mesh(template)!;
        ExportEntry NewMesh(string name, params (List<Corner> Corners, ExportEntry Material)[] sections)
        {
            var asset = EntryCloner.CloneEntry(meshTemplate);
            asset.ObjectName = new NameReference(name);
            Write(asset, sections.Select(s => (s.Corners, s.Material.UIndex)).ToList());
            return asset;
        }

        // The rows: the picture, the film over it and the scanlines that start in the row, each split until no edge bends it.
        int columns = (int)MathF.Ceiling(Width / MaxEdge), bands = (int)MathF.Ceiling(Height / Rows / MaxEdge);
        float rowHeight = Height / Rows;
        int lines = (int)MathF.Floor(Height / ScanPeriod);
        for (int row = 0; row < Rows; row++)
        {
            float top = Top - row * rowHeight;
            List<Corner> picture = [], tinted = [], scanned = [];
            for (int b = 0; b < bands; b++)
            {
                float v0 = top - b * rowHeight / bands, v1 = top - (b + 1) * rowHeight / bands;
                Strip(picture, surface, v0, v1, columns, 0, true);
                Strip(tinted, surface, v0, v1, columns, FilmLift, false);
            }
            for (int line = 0; line < lines; line++)
            {
                float v0 = Top - (line + 0.5f - ScanDuty / 2) * ScanPeriod;
                if (v0 > top || v0 <= top - rowHeight) continue;
                Strip(scanned, surface, v0, v0 - ScanDuty * ScanPeriod, columns, ScanLift, false);
            }
            ClonePart("HH56Scope", NewMesh($"HH56_Scope{row:D2}", (picture, scope), (tinted, film), (scanned, scan)), scope, film, scan);
            Console.WriteLine($"row {row}: z/x {top - rowHeight:F4}..{top:F4}, {picture.Count / 6} + {tinted.Count / 6} + {scanned.Count / 6} faces");
        }

        // The reticle: a cross in front of the picture's centre.
        var cross = new List<Corner>();
        {
            var centre = Dir(0, Centre);
            // In front of the screen wherever the cross lies (the screen curves toward the eye below the centre).
            var (du, dv) = Scale(0, Centre);
            float at = float.MaxValue;
            for (int i = -4; i <= 4; i++)
                for (int j = -4; j <= 4; j++) at = MathF.Min(at, surface.At(i * ReticleArm / 4 * du, Centre + j * ReticleArm / 4 * dv));
            at = at * MathF.Cos(ReticleArm * MathF.PI / 180) - ReticleLift;
            var right = Vector3.UnitY;
            var up = Vector3.Normalize(Vector3.UnitZ - Vector3.Dot(Vector3.UnitZ, centre) * centre);
            float Span(float degrees) => at * MathF.Tan(degrees * MathF.PI / 180);
            void Bar(Vector3 along, Vector3 across)
            {
                float a0 = Span(ReticleGap), a1 = Span(ReticleArm), w = Span(ReticleHalfWidth);
                Vector3 o = centre * at;
                Faces(cross, [o + along * a0 - across * w, o + along * a1 - across * w, o + along * a1 + across * w, o + along * a0 + across * w], null);
            }
            Bar(right, up); Bar(-right, up); Bar(up, right); Bar(-up, right);
            Console.WriteLine($"reticle: {at:F1} units along the centre ray");
        }
        ClonePart("HH56Reticle", NewMesh("HH56_Reticle", (cross, red)), red);

        // The frame: a bracket in each corner and FWD OPTIC at the top left; then one field readout per zoom step at the top right.
        var frame = new List<Corner>();
        foreach (var (su, sv) in new[] { (-1, 1), (1, 1), (-1, -1), (1, -1) })
        {
            float cu = su * HalfWidth, cv = sv > 0 ? Top : Bottom;
            var (du, dv) = Scale(cu, cv);
            float iu = BracketInset * du, iv = BracketInset * dv, au = BracketArm * du, av = BracketArm * dv, tu = BracketThickness * du, tv = BracketThickness * dv;
            float x0 = cu - su * iu, y0 = cv - sv * iv;  // the bracket's outer corner
            Rect(frame, surface, x0, y0, x0 - su * au, y0 - sv * tv, GlowLift);        // along the edge
            Rect(frame, surface, x0, y0 - sv * tv, x0 - su * tu, y0 - sv * av, GlowLift);  // down (or up) the side
        }
        Label(frame, surface, "FWD OPTIC", false);
        ClonePart("HH57Frame", NewMesh("HH57_Frame", (frame, glow)), glow);
        for (int f = 0; f < Fields; f++)
        {
            var readout = new List<Corner>();
            Label(readout, surface, $"FOV {FieldNames[f].TrimStart('0')}°", true);
            ClonePart("HH57Field", NewMesh($"HH57_Field{FieldNames[f]}", (readout, glow)), glow);
        }

        // The bezel: a dark band round the picture (the header strip at the top, where it unrolls from), a light lip at its inner edge.
        var bezel = Colour("HH58Bezel", BezelColour);
        var lip = Colour("HH58Lip", LipColour);
        List<Corner> housing = [], rim = [];
        {
            float side = BezelSide, header = BezelHeader;
            var (du, _) = Scale(HalfWidth, Centre);
            var (_, dvTop) = Scale(0, Top);
            var (_, dvBottom) = Scale(0, Bottom);
            float ul = -HalfWidth - side * du, ur = HalfWidth + side * du, vt = Top + header * dvTop, vb = Bottom - side * dvBottom;
            Rect(housing, surface, ul, vt, ur, Top, BezelLift);                       // the header strip
            Rect(housing, surface, ul, Bottom, ur, vb, BezelLift);                    // the bottom
            Rect(housing, surface, ul, Top, -HalfWidth, Bottom, BezelLift);           // the sides
            Rect(housing, surface, HalfWidth, Top, ur, Bottom, BezelLift);
            float lu = BezelLip * du, lt = BezelLip * dvTop, lb = BezelLip * dvBottom;
            Rect(rim, surface, -HalfWidth - lu, Top + lt, HalfWidth + lu, Top, BezelLift + 0.05f);
            Rect(rim, surface, -HalfWidth - lu, Bottom, HalfWidth + lu, Bottom - lb, BezelLift + 0.05f);
            Rect(rim, surface, -HalfWidth - lu, Top, -HalfWidth, Bottom, BezelLift + 0.05f);
            Rect(rim, surface, HalfWidth, Top, HalfWidth + lu, Bottom, BezelLift + 0.05f);
        }
        ClonePart("HH58Bezel", NewMesh("HH58_Bezel", (housing, bezel), (rim, lip)), bezel, lip);

        // The light spill: every drawn part's triangles outside the picture within SpillReach of its edge, split small, each piece
        // in the band of its centre's distance, facing the eye; one material per band, a part per band (more if it overflows).
        var bandCorners = Enumerable.Range(0, SpillBands).Select(_ => new List<Corner>()).ToArray();
        // Only the faces the engine draws: in this package a face is front when (b - a) x (c - a) points away from the eye (the one-sided
        // window rim, 1206 of 1212 so; most cabin meshes carry both windings). Back faces are culled, so a spill on one would float.
        static bool Front(List<Vector3> t, int i) => Vector3.Dot(Vector3.Cross(t[i + 1] - t[i], t[i + 2] - t[i]), t[i] + t[i + 1] + t[i + 2]) > 0;
        var drawn = new List<Vector3>();
        foreach (var source in new[] { shell, fittings })
            for (int i = 0; i < source.Count; i += 3)
                if (Front(source, i)) drawn.AddRange([source[i], source[i + 1], source[i + 2]]);
        var seen = new DepthMap(drawn);
        var onSeated = new HashSet<(Vector3, Vector3, Vector3)>();
        for (int i = 0; i < seated.Count; i += 3) onSeated.Add((seated[i], seated[i + 1], seated[i + 2]));
        for (int i = 0; i < drawn.Count; i += 3)
            if (!onSeated.Contains((drawn[i], drawn[i + 1], drawn[i + 2]))) Spill(bandCorners, seen, drawn[i], drawn[i + 1], drawn[i + 2], 0);
        int spillParts = 0;
        for (int band = 0; band < SpillBands; band++)
        {
            var light = Colour($"HH58Spill{band:D2}", [SpillColour[0], SpillColour[1], SpillColour[2], SpillAlpha(band)]);
            var all = bandCorners[band];
            const int chunk = 60000;  // corners a mesh holds (16-bit indices)
            for (int start = 0, piece = 0; start < all.Count; start += chunk, piece++)
            {
                var corners = all.GetRange(start, Math.Min(chunk, all.Count - start));
                ClonePart("HH58Spill", NewMesh($"HH58_Spill{band:D2}{(char)('a' + piece)}", (corners, light)), light);
                spillParts++;
            }
            Console.WriteLine($"spill band {band}: {SpillStep * band:F1}..{SpillStep * (band + 1):F1} degrees, opacity {SpillAlpha(band):F3}, {all.Count / 3} triangles");
        }

        chassis.WriteProperty(attachments);
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(args[1]))!);
        p.Save(args[1], compress: true);
        File.WriteAllText(Path.ChangeExtension(args[1], ".scope.json"), JsonSerializer.Serialize(new
        {
            rows = Rows,
            pictureWidth = Width,
            pictureHeight = Height,
            aspect = Width / Height,
            centreZOverX = Centre,
            nearestUnits = surface.Nearest,
            marginUnits = surface.Margin,
            spillParts,
            sha256 = Convert.ToHexString(SHA256.HashData(File.ReadAllBytes(args[1]))),
        }, new JsonSerializerOptions { WriteIndented = true }));
        Verify(args[1]);
    }

    public record struct Corner(Vector3 Point, Vector4 Tangent, Vector4 Normal, Vector2 UV);

    static Vector3 Dir(float u, float v) => Vector3.Normalize(new Vector3(1, u, v));

    // Degrees to tangent units at (u, v): across (u grows as 1 + u^2 per radian of yaw) and up (v as about sqrt(1 + u^2)).
    static (float Du, float Dv) Scale(float u, float v)
    {
        float r = MathF.PI / 180;
        return (r * (1 + u * u), r * MathF.Sqrt(1 + u * u) * (1 + v * v / (1 + u * u)));
    }

    // The screen's surface: for each direction of a grid in the tangent space, how far the nearest shell triangle is; then the
    // lowest surface no steeper than Slope (units per degree) under those, smoothed, and moved toward the eye until every point
    // of the screen and its bezel is Clearance in front of what it covers; then, where a fitting hangs in front of the shell,
    // behind the fitting (no further than Clearance short of the shell behind it).
    sealed class Surface
    {
        readonly int nu, nv;
        readonly float u0, v0;
        readonly float[] depth;
        public float Margin, Nearest, Farthest;
        public int Raised, Short;

        // The nearest (or farthest) hit of the triangles per grid direction; 400 (or 0) where none.
        float[] Rasterize(List<Vector3> triangles, bool farthest)
        {
            var hit = new float[nu * nv];
            Array.Fill(hit, farthest ? 0f : 400f);
            for (int i = 0; i < triangles.Count; i += 3)
            {
                var poly = Clip([new(triangles[i], default, default, default), new(triangles[i + 1], default, default, default), new(triangles[i + 2], default, default, default)], c => c.Point.X - 2);
                for (int j = 1; j + 1 < poly.Count; j++)
                {
                    Vector3 a = poly[0].Point, b = poly[j].Point, c = poly[j + 1].Point;
                    float lu = MathF.Min(a.Y / a.X, MathF.Min(b.Y / b.X, c.Y / c.X)), hu = MathF.Max(a.Y / a.X, MathF.Max(b.Y / b.X, c.Y / c.X));
                    float lv = MathF.Min(a.Z / a.X, MathF.Min(b.Z / b.X, c.Z / c.X)), hv = MathF.Max(a.Z / a.X, MathF.Max(b.Z / b.X, c.Z / c.X));
                    int iu0 = Math.Max(0, (int)MathF.Floor((lu - u0) / Cell)), iu1 = Math.Min(nu - 1, (int)MathF.Ceiling((hu - u0) / Cell));
                    int iv0 = Math.Max(0, (int)MathF.Floor((lv - v0) / Cell)), iv1 = Math.Min(nv - 1, (int)MathF.Ceiling((hv - v0) / Cell));
                    for (int iv = iv0; iv <= iv1; iv++)
                        for (int iu = iu0; iu <= iu1; iu++)
                            if (Hit(Dir(u0 + iu * Cell, v0 + iv * Cell), a, b, c) is float t && (farthest ? t > hit[iv * nu + iu] : t < hit[iv * nu + iu])) hit[iv * nu + iu] = t;
                }
            }
            return hit;
        }

        public Surface(List<Vector3> triangles, List<Vector3> fittings)
        {
            u0 = -HalfWidth - 0.3f; v0 = Bottom - 0.2f;
            nu = (int)MathF.Ceiling((2 * HalfWidth + 0.6f) / Cell) + 1;
            nv = (int)MathF.Ceiling((Height + 0.4f) / Cell) + 1;
            var hit = Rasterize(triangles, false);
            var fittingNear = Rasterize(fittings, false);
            var fittingFar = Rasterize(fittings, true);
            // The screen and its bezel, in the tangent space.
            float bezelU = BezelSide * Scale(HalfWidth, Centre).Du, bezelTop = BezelHeader * Scale(0, Top).Dv, bezelBottom = BezelSide * Scale(0, Bottom).Dv;
            bool Covered(float u, float v, float grow) => MathF.Abs(u) <= HalfWidth + bezelU + grow && v >= Bottom - bezelBottom - grow && v <= Top + bezelTop + grow;
            // The envelope: min over every grid direction q of hit(q) + Slope * angle(p, q).
            var dirs = new Vector3[nu * nv];
            for (int iv = 0; iv < nv; iv++) for (int iu = 0; iu < nu; iu++) dirs[iv * nu + iu] = Dir(u0 + iu * Cell, v0 + iv * Cell);
            var near = Enumerable.Range(0, hit.Length).Where(i => hit[i] < 400f).ToArray();
            var envelope = new float[hit.Length];
            Parallel.For(0, hit.Length, i =>
            {
                float best = 400f;
                foreach (int q in near)
                {
                    float d = hit[q] + Slope * MathF.Acos(Math.Clamp(Vector3.Dot(dirs[i], dirs[q]), -1f, 1f)) * 180 / MathF.PI;
                    if (d < best) best = d;
                }
                envelope[i] = best;
            });
            // The smoothing: a box Blur cells wide each way, twice (about a Gaussian), then the margin.
            depth = BoxBlur(BoxBlur(envelope));
            Margin = 0;
            Nearest = float.MaxValue; Farthest = 0;
            for (int iv = 0; iv < nv; iv++)
                for (int iu = 0; iu < nu; iu++)
                {
                    float u = u0 + iu * Cell, v = v0 + iv * Cell;
                    if (!Covered(u, v, Cell)) continue;
                    Margin = MathF.Max(Margin, depth[iv * nu + iu] - hit[iv * nu + iu] + Clearance);
                }
            for (int i = 0; i < depth.Length; i++) depth[i] -= Margin;
            // Behind the fittings: over each fitting's outline (where it is in front of the shell), grown by FittingGrow cells, the
            // screen goes Clearance behind the fitting's back there, if the shell behind leaves room.
            var lifted = (float[])depth.Clone();
            for (int iv = 0; iv < nv; iv++)
                for (int iu = 0; iu < nu; iu++)
                {
                    float back = 0, shellBehind = 400;
                    for (int j = Math.Max(0, iv - FittingGrow); j <= Math.Min(nv - 1, iv + FittingGrow); j++)
                        for (int k = Math.Max(0, iu - FittingGrow); k <= Math.Min(nu - 1, iu + FittingGrow); k++)
                        {
                            int q = j * nu + k;
                            if (fittingNear[q] >= hit[q]) continue;  // no fitting here, or one behind the shell
                            back = MathF.Max(back, fittingFar[q]);
                            shellBehind = MathF.Min(shellBehind, hit[q]);
                        }
                    if (back == 0) continue;
                    int i = iv * nu + iu;
                    shellBehind = MathF.Min(shellBehind, hit[i]);
                    float want = back + Clearance, room = shellBehind - Clearance;
                    if (want > room) Short++;
                    float raised = MathF.Max(depth[i], MathF.Min(want, room));
                    if (raised > depth[i]) { lifted[i] = raised; Raised++; }
                }
            Array.Copy(lifted, depth, depth.Length);
            for (int iv = 0; iv < nv; iv++)
                for (int iu = 0; iu < nu; iu++)
                {
                    float u = u0 + iu * Cell, v = v0 + iv * Cell;
                    if (MathF.Abs(u) > HalfWidth || v < Bottom || v > Top) continue;
                    Nearest = MathF.Min(Nearest, depth[iv * nu + iu]); Farthest = MathF.Max(Farthest, depth[iv * nu + iu]);
                }
            if (Nearest < 25) throw new InvalidDataException($"The screen would come {Nearest:F0} units from the eye");
        }

        float[] BoxBlur(float[] source)
        {
            var across = new float[source.Length];
            var result = new float[source.Length];
            for (int iv = 0; iv < nv; iv++)
                for (int iu = 0; iu < nu; iu++)
                {
                    float sum = 0; int n = 0;
                    for (int k = -Blur; k <= Blur; k++) { int j = iu + k; if (j < 0 || j >= nu) continue; sum += source[iv * nu + j]; n++; }
                    across[iv * nu + iu] = sum / n;
                }
            for (int iv = 0; iv < nv; iv++)
                for (int iu = 0; iu < nu; iu++)
                {
                    float sum = 0; int n = 0;
                    for (int k = -Blur; k <= Blur; k++) { int j = iv + k; if (j < 0 || j >= nv) continue; sum += across[j * nu + iu]; n++; }
                    result[iv * nu + iu] = sum / n;
                }
            return result;
        }

        // The distance along (1, u, v), bilinear between the grid's directions.
        public float At(float u, float v)
        {
            float fu = Math.Clamp((u - u0) / Cell, 0, nu - 1.001f), fv = Math.Clamp((v - v0) / Cell, 0, nv - 1.001f);
            int iu = (int)fu, iv = (int)fv;
            float tu = fu - iu, tv = fv - iv;
            float a = depth[iv * nu + iu] + (depth[iv * nu + iu + 1] - depth[iv * nu + iu]) * tu;
            float b = depth[(iv + 1) * nu + iu] + (depth[(iv + 1) * nu + iu + 1] - depth[(iv + 1) * nu + iu]) * tu;
            return a + (b - a) * tv;
        }

        public Vector3 Point(float u, float v, float lift) => Dir(u, v) * (At(u, v) - lift);
    }

    // How far a point lies outside the picture, in degrees from the eye (0 inside; 90 beside or behind the eye).
    static float EdgeDistance(Vector3 p)
    {
        if (p.X < 5) return 90;
        float u = p.Y / p.X, v = p.Z / p.X;
        float qu = Math.Clamp(u, -HalfWidth, HalfWidth), qv = Math.Clamp(v, Bottom, Top);
        if (qu == u && qv == v) return 0;
        return MathF.Acos(Math.Clamp(Vector3.Dot(Vector3.Normalize(p), Dir(qu, qv)), -1f, 1f)) * 180 / MathF.PI;
    }

    // What the eye meets first round the picture: the nearest drawn triangle per direction of a fine tangent-space grid out past
    // the spill's reach, so the spill lands only on surfaces in view, not on the hull's hidden layers.
    sealed class DepthMap
    {
        const float Lo = -4.4f, Hi = 4.4f, Step = 0.01f;
        readonly int n = (int)((Hi - Lo) / Step) + 1;
        readonly float[] near;

        public DepthMap(List<Vector3> triangles)
        {
            near = new float[n * n];
            Array.Fill(near, float.MaxValue);
            var tris = new List<(Vector3 A, Vector3 B, Vector3 C, int V0, int V1, int U0, int U1)>();
            for (int i = 0; i < triangles.Count; i += 3)
            {
                var poly = Clip([new(triangles[i], default, default, default), new(triangles[i + 1], default, default, default), new(triangles[i + 2], default, default, default)], c => c.Point.X - 2);
                for (int j = 1; j + 1 < poly.Count; j++)
                {
                    Vector3 a = poly[0].Point, b = poly[j].Point, c = poly[j + 1].Point;
                    float lu = MathF.Min(a.Y / a.X, MathF.Min(b.Y / b.X, c.Y / c.X)), hu = MathF.Max(a.Y / a.X, MathF.Max(b.Y / b.X, c.Y / c.X));
                    float lv = MathF.Min(a.Z / a.X, MathF.Min(b.Z / b.X, c.Z / c.X)), hv = MathF.Max(a.Z / a.X, MathF.Max(b.Z / b.X, c.Z / c.X));
                    if (hu < Lo || lu > Hi || hv < Lo || lv > Hi) continue;
                    tris.Add((a, b, c, Math.Max(0, (int)MathF.Floor((lv - Lo) / Step)), Math.Min(n - 1, (int)MathF.Ceiling((hv - Lo) / Step)),
                        Math.Max(0, (int)MathF.Floor((lu - Lo) / Step)), Math.Min(n - 1, (int)MathF.Ceiling((hu - Lo) / Step))));
                }
            }
            Parallel.For(0, n, iv =>
            {
                foreach (var t in tris)
                {
                    if (iv < t.V0 || iv > t.V1) continue;
                    for (int iu = t.U0; iu <= t.U1; iu++)
                        if (Hit(Dir(Lo + iu * Step, Lo + iv * Step), t.A, t.B, t.C) is float d && d < near[iv * n + iu]) near[iv * n + iu] = d;
                }
            });
        }

        // Whether the eye sees the point: no nearer surface along its direction (allowing for the grid and the point's own surface).
        public bool Visible(Vector3 p)
        {
            if (p.X < 5) return false;
            int iu = (int)MathF.Round((p.Y / p.X - Lo) / Step), iv = (int)MathF.Round((p.Z / p.X - Lo) / Step);
            if (iu < 0 || iu >= n || iv < 0 || iv >= n) return false;
            float distance = p.Length();
            return distance <= near[iv * n + iu] + 2 + 0.03f * distance;
        }
    }

    static float Apart(Vector3 a, Vector3 b) => MathF.Acos(Math.Clamp(Vector3.Dot(Vector3.Normalize(a), Vector3.Normalize(b)), -1f, 1f)) * 180 / MathF.PI;

    // A drawn part's triangle into the spill's bands: split while its corners lie in different bands (or it is wider than
    // SpillWhole degrees) until no edge spans SpillEdge, each piece in the band of its centre's distance from the picture, kept if
    // the eye sees its centre or a corner, lifted toward the eye, in its own winding (only front faces come here).
    const float SpillWhole = 6f;
    static int Band(float d) => d <= 0 ? -1 : d >= SpillReach ? SpillBands : (int)(d / SpillStep);
    static void Spill(List<Corner>[] bands, DepthMap seen, Vector3 a, Vector3 b, Vector3 c, int depth)
    {
        float da = EdgeDistance(a), db = EdgeDistance(b), dc = EdgeDistance(c);
        if (da == 0 && db == 0 && dc == 0) return;  // inside the picture (a triangle stays one in the tangent space)
        float edge = MathF.Max(Apart(a, b), MathF.Max(Apart(b, c), Apart(c, a)));
        if (MathF.Min(da, MathF.Min(db, dc)) - edge > SpillReach) return;
        bool oneBand = Band(da) == Band(db) && Band(db) == Band(dc) && edge <= SpillWhole;
        if (!oneBand && edge > SpillEdge && depth < 12)
        {
            Vector3 ab = (a + b) / 2, bc = (b + c) / 2, ca = (c + a) / 2;
            Spill(bands, seen, a, ab, ca, depth + 1); Spill(bands, seen, ab, b, bc, depth + 1);
            Spill(bands, seen, ca, bc, c, depth + 1); Spill(bands, seen, ab, bc, ca, depth + 1);
            return;
        }
        var centre = (a + b + c) / 3;
        float d = EdgeDistance(centre);
        if (d <= 0 || d >= SpillReach) return;
        if (!seen.Visible(centre) && !seen.Visible(Vector3.Lerp(a, centre, 0.1f)) && !seen.Visible(Vector3.Lerp(b, centre, 0.1f)) && !seen.Visible(Vector3.Lerp(c, centre, 0.1f))) return;
        Vector3 Lift(Vector3 p) => p - Vector3.Normalize(p) * SpillLift;
        Vector3[] q = [Lift(a), Lift(b), Lift(c)];
        var output = bands[Math.Min(SpillBands - 1, (int)(d / SpillStep))];
        Corner Make(int i, bool toward) => new(q[i], new Vector4(0, 1, 0, 1), new Vector4(Vector3.Normalize(q[i]) * (toward ? -1 : 1), 1), new Vector2(.5f, .5f));
        output.Add(Make(0, true)); output.Add(Make(1, true)); output.Add(Make(2, true));
    }

    // A band of the screen from v0 down to v1, across the whole width in `columns` quads.
    static void Strip(List<Corner> output, Surface s, float v0, float v1, int columns, float lift, bool pictureUv)
    {
        for (int c = 0; c < columns; c++)
        {
            float ua = -HalfWidth + c * Width / columns, ub = -HalfWidth + (c + 1) * Width / columns;
            Quad(output, s, [new(ua, v0), new(ub, v0), new(ub, v1), new(ua, v1)], lift, pictureUv);
        }
    }

    // An axis-aligned rectangle of the tangent space on the screen, split until no edge is longer than MaxEdge.
    static void Rect(List<Corner> output, Surface s, float ua, float va, float ub, float vb, float lift)
    {
        int nu = Math.Max(1, (int)MathF.Ceiling(MathF.Abs(ub - ua) / MaxEdge)), nv = Math.Max(1, (int)MathF.Ceiling(MathF.Abs(vb - va) / MaxEdge));
        for (int i = 0; i < nu; i++)
            for (int j = 0; j < nv; j++)
            {
                float x0 = ua + (ub - ua) * i / nu, x1 = ua + (ub - ua) * (i + 1) / nu, y0 = va + (vb - va) * j / nv, y1 = va + (vb - va) * (j + 1) / nv;
                Quad(output, s, [new(x0, y0), new(x1, y0), new(x1, y1), new(x0, y1)], lift, false);
            }
    }

    static void Quad(List<Corner> output, Surface s, Vector2[] q, float lift, bool pictureUv)
    {
        var points = q.Select(t => s.Point(t.X, t.Y, lift)).ToArray();
        Vector2? Uv(Vector2 t) => pictureUv ? new Vector2(.5f + t.X / Width, .5f - (t.Y - Centre) / Height) : null;
        Faces(output, points, pictureUv ? q.Select(t => Uv(t)!.Value).ToArray() : null);
    }

    // A quad (a b c d) as two triangles in both windings, the normals toward and away from the eye.
    static void Faces(List<Corner> output, Vector3[] q, Vector2[]? uv)
    {
        Corner Make(int i, bool toward)
        {
            var n = Vector3.Normalize(q[i]) * (toward ? -1 : 1);
            return new Corner(q[i], new Vector4(0, 1, 0, 1), new Vector4(n, 1), uv?[i] ?? new Vector2(.5f, .5f));
        }
        foreach (var (a, b, c) in new[] { (0, 1, 2), (0, 2, 3) })
        {
            output.Add(Make(a, true)); output.Add(Make(b, true)); output.Add(Make(c, true));
            output.Add(Make(c, false)); output.Add(Make(b, false)); output.Add(Make(a, false));
        }
    }

    // 5x7 glyphs (the degree sign 3 wide), a pixel per character, the rows from the top.
    static readonly Dictionary<char, string[]> Glyphs = new()
    {
        ['F'] = ["#####", "#....", "#....", "####.", "#....", "#....", "#...."],
        ['W'] = ["#...#", "#...#", "#...#", "#.#.#", "#.#.#", "##.##", "#...#"],
        ['D'] = ["####.", "#...#", "#...#", "#...#", "#...#", "#...#", "####."],
        ['O'] = [".###.", "#...#", "#...#", "#...#", "#...#", "#...#", ".###."],
        ['P'] = ["####.", "#...#", "#...#", "####.", "#....", "#....", "#...."],
        ['T'] = ["#####", "..#..", "..#..", "..#..", "..#..", "..#..", "..#.."],
        ['I'] = [".###.", "..#..", "..#..", "..#..", "..#..", "..#..", ".###."],
        ['C'] = [".###.", "#...#", "#....", "#....", "#....", "#...#", ".###."],
        ['V'] = ["#...#", "#...#", "#...#", "#...#", "#...#", ".#.#.", "..#.."],
        ['0'] = [".###.", "#...#", "#..##", "#.#.#", "##..#", "#...#", ".###."],
        ['1'] = ["..#..", ".##..", "..#..", "..#..", "..#..", "..#..", ".###."],
        ['2'] = [".###.", "#...#", "....#", "...#.", "..#..", ".#...", "#####"],
        ['3'] = ["#####", "...#.", "..#..", "...#.", "....#", "#...#", ".###."],
        ['5'] = ["#####", "#....", "####.", "....#", "....#", "#...#", ".###."],
        ['°'] = [".#.", "#.#", ".#.", "...", "...", "...", "..."],
        [' '] = ["...", "...", "...", "...", "...", "...", "..."],
    };

    // A label under the top edge, starting at -LabelEndU (or ending at +LabelEndU), in pixels of Pixel degrees at its middle, a
    // pixel's gap between glyphs. The top edge is v = Top all along (a straight line in the view), so the label runs along it.
    static void Label(List<Corner> output, Surface s, string text, bool right)
    {
        int width = text.Sum(ch => Glyphs[ch][0].Length + 1) - 1;
        float sign = right ? 1 : -1;
        float end = sign * LabelEndU;
        var (du, dv) = Scale(end, Top);
        var (mu, mv) = Scale(end - sign * width * Pixel * du / 2, Top);          // the scale at the middle
        du = mu; dv = mv;
        float left = right ? end - width * Pixel * du : end;
        float top = Top - (BracketInset + BracketThickness + 0.6f) * dv;
        int x = 0;
        foreach (char ch in text)
        {
            var g = Glyphs[ch];
            for (int row = 0; row < g.Length; row++)
                for (int col = 0; col < g[row].Length;)
                {
                    if (g[row][col] != '#') { col++; continue; }
                    int run = col;
                    while (run < g[row].Length && g[row][run] == '#') run++;
                    Rect(output, s, left + (x + col) * Pixel * du, top - row * Pixel * dv, left + (x + run) * Pixel * du, top - (row + 1) * Pixel * dv, GlowLift);
                    col = run;
                }
            x += g[0].Length + 1;
        }
    }

    static List<Corner> Clip(List<Corner> polygon, Func<Corner, float> inside)
    {
        var result = new List<Corner>(polygon.Count + 2);
        for (int i = 0; i < polygon.Count; i++)
        {
            var a = polygon[i]; var b = polygon[(i + 1) % polygon.Count];
            float da = inside(a), db = inside(b);
            if (da >= 0) result.Add(a);
            if (da * db < 0) result.Add(new Corner(Vector3.Lerp(a.Point, b.Point, da / (da - db)), default, default, default));
        }
        return result;
    }

    static float? Hit(Vector3 dir, Vector3 a, Vector3 b, Vector3 c)
    {
        var e1 = b - a; var e2 = c - a; var h = Vector3.Cross(dir, e2); float det = Vector3.Dot(e1, h);
        if (MathF.Abs(det) < 1e-9f) return null;
        float f = 1 / det; var s = -a; float u = f * Vector3.Dot(s, h); if (u < 0 || u > 1) return null;
        var q = Vector3.Cross(s, e1); float v = f * Vector3.Dot(dir, q); if (v < 0 || u + v > 1) return null;
        float t = f * Vector3.Dot(e2, q); return t > 0 ? t : null;
    }

    // One element per section, in order (the rows' first is the picture: the mod reads the component's first material).
    static void Write(ExportEntry mesh, List<(List<Corner> Corners, int Material)> sections)
    {
        var corners = sections.SelectMany(s => s.Corners).ToList();
        if (corners.Count is 0 or >= 65535 || sections.Any(s => s.Corners.Count == 0)) throw new InvalidDataException($"{mesh.ObjectName}: {corners.Count} corners");
        var data = ObjectBinary.From<StaticMesh>(mesh);
        var lod = data.LODModels.Single();
        var points = corners.Select(v => v.Point).ToArray();
        var lo = points.Aggregate(Vector3.Min); var hi = points.Aggregate(Vector3.Max);
        data.Bounds = new BoxSphereBounds { Origin = (hi + lo) / 2, BoxExtent = (hi - lo) / 2, SphereRadius = (hi - lo).Length() / 2 };
        data.BodySetup = 0; data.kDOPTreeME3UDKLE.Nodes = []; data.kDOPTreeME3UDKLE.Triangles = [];
        lod.RawTriangles = []; lod.Edges = []; lod.WireframeIndexBuffer = []; lod.ShadowTriangleDoubleSided = []; lod.AdjacencyIndexBuffer = [];
        lod.PositionVertexBuffer.VertexData = points;
        lod.NumVertices = lod.PositionVertexBuffer.NumVertices = lod.VertexBuffer.NumVertices = (uint)points.Length;
        lod.VertexBuffer.bUseFullPrecisionUVs = true; lod.VertexBuffer.NumTexCoords = 1; lod.VertexBuffer.Stride = 16;
        lod.VertexBuffer.VertexData = corners.Select(v => new Vertex { TangentX = (PackedNormal)v.Tangent, TangentZ = (PackedNormal)v.Normal, FullPrecisionUVs = [v.UV] }).ToArray();
        lod.ColorVertexBuffer.NumVertices = 0; lod.ColorVertexBuffer.VertexData = [];
        lod.IndexBuffer = Enumerable.Range(0, points.Length).Select(i => (ushort)i).ToArray();
        var elements = new List<StaticMeshElement>();
        int first = 0;
        for (int i = 0; i < sections.Count; i++)
        {
            int n = sections[i].Corners.Count;
            elements.Add(new StaticMeshElement { Material = sections[i].Material, MaterialIndex = i, FirstIndex = (uint)first, NumTriangles = (uint)n / 3,
                MinVertexIndex = (uint)first, MaxVertexIndex = (uint)(first + n - 1), Fragments = [new FragmentRange(first, n / 3)] });
            first += n;
        }
        lod.Elements = elements.ToArray();
        mesh.WriteBinary(data);
    }

    // Every part at the eye: its mesh, materials, triangles, where it lies in the eye's tangent space, how near it comes, and in
    // how many of the picture's directions it is the first thing the eye meets.
    static void Survey(string path, string? ppm)
    {
        using var p = MEPackageHandler.OpenMEPackage(path, forceLoadFromDisk: true);
        var pawn = p.Exports.Single(e => e.ClassName == "SFXVehicleHover_Content_DLC_00_Shared" && e.Parent?.InstancedFullPath == "TheWorld.PersistentLevel");
        var chassis = p.GetUExport(pawn.GetProperty<ObjectProperty>("Mesh").Value);
        var rows = new List<(string Name, string Mesh, string Materials, List<Vector3> Tris)>();
        foreach (var a in chassis.GetProperty<ArrayProperty<StructProperty>>("Attachments"))
        {
            var c = p.GetUExport(a.GetProp<ObjectProperty>("Component").Value);
            var m = c.GetProperty<ObjectProperty>("StaticMesh");
            if (c.ClassName != "StaticMeshComponent" || m == null || m.Value <= 0) { Console.WriteLine($"-- {c.ObjectName.Instanced} {c.ClassName}"); continue; }
            var mesh = p.GetUExport(m.Value);
            var lod = ObjectBinary.From<StaticMesh>(mesh).LODModels.Single();
            var mats = c.GetProperty<ArrayProperty<ObjectProperty>>("Materials");
            string names = mats == null ? "(mesh's)" : string.Join(",", mats.Select(o => p.GetEntry(o.Value)?.ObjectName.Instanced ?? "-"));
            if (mats == null) names = string.Join(",", lod.Elements.Select(e => p.GetEntry(e.Material)?.ObjectName.Instanced ?? "-"));
            rows.Add((c.ObjectName.Instanced + (c.GetProperty<BoolProperty>("HiddenGame")?.Value == true ? "(hidden)" : ""), mesh.ObjectName.Instanced, names,
                lod.IndexBuffer.Select(i => lod.PositionVertexBuffer.VertexData[i]).ToList()));
        }
        // The first hit per direction over the picture's rectangle (and 0.2 around it), among the parts the host shows in optic
        // mode 1 (HH35Cabin, HH43Lamp); a map of them to the second argument's PPM, if given.
        const float step = 0.01f;
        var owner = new Dictionary<int, int>();
        bool Shown(int r) => rows[r].Name.StartsWith("HH35Cabin") || rows[r].Name.StartsWith("HH43Lamp");
        int mapW = (int)((2 * HalfWidth + 0.4f) / step) + 1, mapH = (int)((Height + 0.4f) / step) + 1;
        var map = new int[mapW * mapH];
        var depthMap = new float[mapW * mapH];
        Parallel.For(0, mapH, y =>
        {
            float v = Top + 0.2f - y * step;
            for (int x = 0; x < mapW; x++)
            {
                float u = -HalfWidth - 0.2f + x * step;
                var dir = Dir(u, v);
                float best = 400; int who = -1;
                for (int r = 0; r < rows.Count; r++)
                {
                    if (!Shown(r)) continue;
                    for (int i = 0; i < rows[r].Tris.Count; i += 3)
                        if (Hit(dir, rows[r].Tris[i], rows[r].Tris[i + 1], rows[r].Tris[i + 2]) is float t && t < best) { best = t; who = r; }
                }
                map[y * mapW + x] = who;
                depthMap[y * mapW + x] = best;
            }
        });
        for (int y = 0; y < mapH; y++)
            for (int x = 0; x < mapW; x++)
            {
                float u = -HalfWidth - 0.2f + x * step, v = Top + 0.2f - y * step;
                if (map[y * mapW + x] >= 0 && MathF.Abs(u) <= HalfWidth && v >= Bottom && v <= Top) owner[map[y * mapW + x]] = owner.GetValueOrDefault(map[y * mapW + x]) + 1;
            }
        if (ppm != null)
        {
            using var f = File.Create(ppm);
            f.Write(System.Text.Encoding.ASCII.GetBytes($"P6 {mapW} {mapH * 2} 255\n"));
            for (int i = 0; i < map.Length; i++)
            {
                int who = map[i];
                byte r = (byte)(who < 0 ? 0 : 60 + who * 97 % 196), g = (byte)(who < 0 ? 0 : 60 + who * 57 % 196), b = (byte)(who < 0 ? 0 : 60 + who * 151 % 196);
                f.Write([r, g, b]);
            }
            for (int i = 0; i < map.Length; i++) { byte d = (byte)Math.Clamp(255 - depthMap[i] * 255 / 400, 0, 255); f.Write([d, d, d]); }
        }
        for (int r = 0; r < rows.Count; r++)
        {
            var front = rows[r].Tris.Where(q => q.X > 2).ToList();
            string where = front.Count == 0 ? "behind the eye" :
                $"u {front.Min(q => q.Y / q.X):F2}..{front.Max(q => q.Y / q.X):F2} v {front.Min(q => q.Z / q.X):F2}..{front.Max(q => q.Z / q.X):F2} " +
                $"dist {front.Min(q => q.Length()):F0}..{front.Max(q => q.Length()):F0} centre ({front.Average(q => q.X):F0},{front.Average(q => q.Y):F0},{front.Average(q => q.Z):F0})";
            Console.WriteLine($"{r,3} {rows[r].Name,-22} {rows[r].Mesh,-26} tris {rows[r].Tris.Count / 3,6} first {owner.GetValueOrDefault(r),5}  {where}  [{rows[r].Materials}]");
        }
    }

    static void Verify(string path)
    {
        using var p = MEPackageHandler.OpenMEPackage(path, forceLoadFromDisk: true);
        var pawn = p.Exports.Single(e => e.ClassName == "SFXVehicleHover_Content_DLC_00_Shared" && e.Parent?.InstancedFullPath == "TheWorld.PersistentLevel");
        var chassis = p.GetUExport(pawn.GetProperty<ObjectProperty>("Mesh").Value);
        var parts = chassis.GetProperty<ArrayProperty<StructProperty>>("Attachments").Select(a => p.GetUExport(a.GetProp<ObjectProperty>("Component").Value)).ToArray();
        var rows = parts.Where(c => c.ObjectName.Name == "HH56Scope").ToArray();
        var reticle = parts.Where(c => c.ObjectName.Name == "HH56Reticle").ToArray();
        var frame = parts.Where(c => c.ObjectName.Name == "HH57Frame").ToArray();
        var fields = parts.Where(c => c.ObjectName.Name == "HH57Field").ToArray();
        var bezel = parts.Where(c => c.ObjectName.Name == "HH58Bezel").ToArray();
        var spill = parts.Where(c => c.ObjectName.Name == "HH58Spill").ToArray();
        if (rows.Length != Rows || reticle.Length != 1 || frame.Length != 1 || fields.Length != Fields || bezel.Length != 1 || spill.Length < SpillBands ||
            parts.Length != 145 + Rows + 2 + Fields + 1 + spill.Length)
            throw new InvalidDataException($"{rows.Length} rows, {reticle.Length} reticles, {frame.Length} frames, {fields.Length} fields, {bezel.Length} bezels, {spill.Length} spill parts, {parts.Length} attachments");
        ExportEntry Mic(string name) => p.Exports.Single(e => e.ClassName == "MaterialInstanceConstant" && e.ObjectName.Name == name);
        var scope = Mic("HH56Scope");
        if (p.GetEntry(scope.GetProperty<ObjectProperty>("Parent").Value)?.ObjectName.Name != "HH43EmissiveTexturedMaterial" ||
            scope.GetProperty<ArrayProperty<StructProperty>>("TextureParameterValues")?.Any(t => t.GetProp<NameProperty>("ParameterName").Value == "Texture") != true)
            throw new InvalidDataException("The scope's material instance has no Texture over the unlit textured material");
        foreach (var name in new[] { "HH57Film", "HH57Scan", "HH57Glow", "HH58Bezel", "HH58Lip" }.Concat(Enumerable.Range(0, SpillBands).Select(b => $"HH58Spill{b:D2}")))
            if (p.GetEntry(Mic(name).GetProperty<ObjectProperty>("Parent").Value)?.ObjectName.Name != "HH43TerrainCollisionMaterial")
                throw new InvalidDataException($"{name} isn't over the translucent colour");
        var meshNames = new HashSet<string>();
        int triangles = 0;
        foreach (var c in parts.Where(c => c.ObjectName.Name is "HH56Scope" or "HH56Reticle" or "HH57Frame" or "HH57Field" or "HH58Bezel" or "HH58Spill"))
        {
            if (c.GetProperty<BoolProperty>("HiddenGame")?.Value != true) throw new InvalidDataException($"{c.ObjectName} isn't hidden");
            var mats = c.GetProperty<ArrayProperty<ObjectProperty>>("Materials");
            var mesh = p.GetUExport(c.GetProperty<ObjectProperty>("StaticMesh").Value);
            meshNames.Add(mesh.ObjectName.Instanced);
            var lod = ObjectBinary.From<StaticMesh>(mesh).LODModels.Single();
            if (mats == null || lod.Elements.Length != mats.Count || lod.Elements.Select((e, i) => e.Material != mats[i].Value || e.MaterialIndex != i || e.EnableCollision).Any(bad => bad) ||
                lod.Elements.Sum(e => e.NumTriangles) * 3 != lod.IndexBuffer.Length || lod.IndexBuffer.Max() >= lod.NumVertices)
                throw new InvalidDataException($"{c.ObjectName}: invalid geometry or material");
            if (c.ObjectName.Name == "HH56Scope")
            {
                if (mats.Count != 3 || mats[0].Value != scope.UIndex || mats[1].Value != Mic("HH57Film").UIndex || mats[2].Value != Mic("HH57Scan").UIndex)
                    throw new InvalidDataException($"{c.ObjectName}: not the picture, film and scanlines");
                var e0 = lod.Elements[0];
                for (uint i = e0.FirstIndex; i < e0.FirstIndex + e0.NumTriangles * 3; i++)
                {
                    var uv = lod.VertexBuffer.VertexData[lod.IndexBuffer[i]].FullPrecisionUVs[0];
                    if (uv.X < -.002f || uv.X > 1.002f || uv.Y < -.002f || uv.Y > 1.002f) throw new InvalidDataException($"{c.ObjectName}: a UV outside the picture");
                }
                triangles += (int)lod.Elements.Sum(e => e.NumTriangles);
            }
        }
        var expected = Enumerable.Range(0, Rows).Select(r => $"HH56_Scope{r:D2}").Concat(["HH56_Reticle", "HH57_Frame"]).Concat(FieldNames.Select(f => $"HH57_Field{f}")).Concat(["HH58_Bezel"]);
        meshNames.RemoveWhere(n => n.StartsWith("HH58_Spill"));
        if (!meshNames.SetEquals(expected)) throw new InvalidDataException("The parts' meshes aren't the screen's: " + string.Join(" ", meshNames.Order()));
        Console.WriteLine($"Verified {rows.Length} screen rows ({triangles} triangles: picture, film, scanlines, both windings), the reticle, the frame, {fields.Length} field readouts, the bezel, {spill.Length} spill parts and their materials in {Path.GetFileName(path)}");
    }
}
