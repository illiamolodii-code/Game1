"""Imports the baked textures and builds every material in /Game/Ash from code.

The images in Art/Textures come from Tools/bake_textures.cpp. Changed images are imported again by themselves.
After editing a material here, raise VERSION: the next editor start rebuilds everything. Or, in the Output Log (Python):
    import ash_materials, importlib; importlib.reload(ash_materials); ash_materials.build(force=True)

How parameters read, for all surface materials:
    Color  average albedo of the surface (the texture only adds variation around it), linear, about 0.05 .. 0.4
    Rough  average dry roughness; Wet pulls it down to a glossy film
    Tile   centimetres per texture repeat
    Texels pixels per texture repeat: surfaces are drawn as crisp square texels, like Devil Daggers, under modern light
    Vertex colour: R = baked occlusion, G = tone (white = neutral). M_Pixel and M_Ground multiply by RGB instead.
"""
import hashlib
import os

import unreal

VERSION = "42"
ROOT = "/Game/Ash"
ART = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Art", "Textures")
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
MP = unreal.MaterialProperty
CT = unreal.CustomMaterialOutputType
F1, F2, F3 = CT.CMOT_FLOAT1, CT.CMOT_FLOAT2, CT.CMOT_FLOAT3
TAG = "AshVersion"

# ------------------------------------------------------------------------------------------------ textures
SETS = ("Ground", "Moss", "Rock", "Stone", "Bark", "Metal", "Leather", "Wood")
TEXTURES = [f"T_{s}_{k}" for s in SETS for k in "ANM"] + ["T_Needles_A", "T_Noise", "T_Water_N"]


def _kind(name):
    return "raw" if name == "T_Noise" else name[-1]


def import_textures(force=False):
    # The new importer (Interchange) writes the full path of the PNG, with the user's name, into the asset. The old one keeps a relative path
    unreal.SystemLibrary.execute_console_command(None, "Interchange.FeatureFlags.Import.PNG 0")
    for name in TEXTURES:
        file = os.path.join(ART, name + ".png")
        path = f"{ROOT}/{name}"
        if not os.path.exists(file):
            if not EAL.does_asset_exist(path):
                unreal.log_error(f"[Ash] {file} is missing: run Tools/bake_textures.cpp")
            continue
        with open(file, "rb") as f:
            stamp = hashlib.md5(f.read()).hexdigest() + "-6"
        if not force and EAL.does_asset_exist(path) and EAL.get_metadata_tag(EAL.load_asset(path), TAG) == stamp:
            continue
        task = unreal.AssetImportTask()
        for key, value in dict(filename=file, destination_path=ROOT, destination_name=name, automated=True,
                               replace_existing=True, save=False).items():
            task.set_editor_property(key, value)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        tex = EAL.load_asset(path)
        if not tex:
            unreal.log_error(f"[Ash] texture {name} was not imported")
            continue
        kind = _kind(name)
        settings = unreal.TextureCompressionSettings
        tex.set_editor_property("compression_settings", {
            "A": settings.TC_DEFAULT, "N": settings.TC_NORMALMAP, "M": settings.TC_MASKS,
            "raw": settings.TC_VECTOR_DISPLACEMENTMAP}[kind])  # uncompressed: block artefacts would band the sky
        tex.set_editor_property("srgb", kind == "A")
        tex.set_editor_property("flip_green_channel", False)   # green already points down the image, as Unreal expects
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP if kind == "N"
                                else unreal.TextureGroup.TEXTUREGROUP_WORLD)
        tex.set_editor_property("never_stream", True)          # about 30 MB in all: sharp from the first frame, no pop-in
        if name == "T_Needles_A":  # keep the needles from thinning out in small mips
            tex.set_editor_property("do_scale_mips_for_alpha_coverage", True)
            tex.set_editor_property("alpha_coverage_thresholds", unreal.Vector4(0, 0, 0, 0.4))
            tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
            tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        if kind == "M" and name != "T_Metal_M":  # bumps too small to see become roughness: wet surfaces shine without sparkling
            tex.set_editor_property("composite_texture", EAL.load_asset(path[:-1] + "N"))
            tex.set_editor_property("composite_texture_mode", unreal.CompositeTextureMode.CTM_NORMAL_ROUGHNESS_TO_GREEN)
        EAL.set_metadata_tag(tex, TAG, stamp)
        EAL.save_loaded_asset(tex)
        unreal.log(f"[Ash] texture {name} imported")


def averages():
    out = {}
    with open(os.path.join(ART, "averages.txt")) as f:
        for line in f:
            name, *v = line.split()
            out[name] = [float(x) for x in v]
    return out


# ------------------------------------------------------------------------------------------------ graph helper
class Graph:
    """Tiny helper around MaterialEditingLibrary. Most of the logic lives in HLSL custom nodes."""

    def __init__(self, name, usage=True, **props):
        path = f"{ROOT}/{name}"
        if EAL.does_asset_exist(path):
            self.mat = EAL.load_asset(path)  # keep the asset, so references stay valid
            MEL.delete_all_material_expressions(self.mat)
        else:
            self.mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
                name, ROOT, unreal.Material, unreal.MaterialFactoryNew())
        for key, value in props.items():
            self.mat.set_editor_property(key, value)
        if usage:
            self.mat.set_editor_property("used_with_instanced_static_meshes", True)
        self.y = 0

    def node(self, cls, src=None, **props):
        n = MEL.create_material_expression(self.mat, cls, -700, self.y)
        self.y += 130
        for key, value in props.items():
            n.set_editor_property(key, value)
        if src:
            MEL.connect_material_expressions(src, "", n, "")
        return n

    def vec(self, name, r, g, b):
        return self.node(unreal.MaterialExpressionVectorParameter, parameter_name=name,
                         default_value=unreal.LinearColor(r, g, b, 1))

    def num(self, name, value):
        return self.node(unreal.MaterialExpressionScalarParameter, parameter_name=name, default_value=value)

    def tex(self, name):
        t = unreal.MaterialSamplerType
        kind = {"A": t.SAMPLERTYPE_COLOR, "N": t.SAMPLERTYPE_NORMAL, "M": t.SAMPLERTYPE_MASKS,
                "raw": t.SAMPLERTYPE_LINEAR_COLOR}[_kind(name)]
        asset = EAL.load_asset(f"{ROOT}/{name}")
        if not asset:
            raise RuntimeError(f"texture {name} is missing")
        return self.node(unreal.MaterialExpressionTextureObject, texture=asset, sampler_type=kind)

    def set3(self, name, prefix):
        return {f"{prefix}{k}": self.tex(f"T_{name}_{k}") for k in "ANM"}

    def world_pos(self):
        # Large-world coordinates have to become plain floats before custom HLSL can use them.
        return self.node(unreal.MaterialExpressionTruncateLWC, self.node(unreal.MaterialExpressionWorldPosition))

    def local_pos(self):
        return self.node(unreal.MaterialExpressionTransformPosition, self.node(unreal.MaterialExpressionWorldPosition),
                         transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD,
                         transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)

    def normal(self):
        return self.node(unreal.MaterialExpressionVertexNormalWS)

    def time(self):
        return self.node(unreal.MaterialExpressionTime)

    def vcol(self):
        n = self.node(unreal.MaterialExpressionVertexColor)
        return n

    def hlsl(self, prop, out, code, extra=(), **inputs):
        """One custom node. extra = [(material property, type, name)]: further results the code assigns by name."""
        n = MEL.create_material_expression(self.mat, unreal.MaterialExpressionCustom, -250, self.y)
        self.y += 60
        pins = []
        for key in inputs:
            pin = unreal.CustomInput()
            pin.set_editor_property("input_name", key)
            pins.append(pin)
        n.set_editor_property("inputs", pins)
        n.set_editor_property("output_type", out)
        outs = []
        for _, kind, name in extra:
            o = unreal.CustomOutput()
            o.set_editor_property("output_name", name)
            o.set_editor_property("output_type", kind)
            outs.append(o)
        if outs:
            n.set_editor_property("additional_outputs", outs)
        n.set_editor_property("code", code)
        for key, src in inputs.items():
            src, pin = src if isinstance(src, tuple) else (src, "")
            if not MEL.connect_material_expressions(src, pin, n, key):
                raise RuntimeError(f"cannot connect {key}")
        if not MEL.connect_material_property(n, "return" if outs else "", prop):
            raise RuntimeError(f"cannot connect {prop}")
        for target, _, name in extra:
            if not MEL.connect_material_property(n, name, target):
                raise RuntimeError(f"cannot connect {name}")
        return n

    def done(self):
        MEL.recompile_material(self.mat)
        EAL.set_metadata_tag(self.mat, TAG, VERSION)
        EAL.save_loaded_asset(self.mat)


def f3(v):
    return "float3(%.5f, %.5f, %.5f)" % tuple(v[:3])


SURFACE_OUT = [(MP.MP_ROUGHNESS, F1, "OutRough"), (MP.MP_NORMAL, F3, "OutNormal"), (MP.MP_AMBIENT_OCCLUSION, F1, "OutAO")]

# Custom nodes cannot declare functions, so helpers live in a local struct.
LIB = """
struct FAsh {
  float H(float2 p) { p = frac(p * float2(0.1031, 0.1137)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x * 7.77); }
  float2 Bump(Texture2D T, SamplerState S, float2 uv, float2 gx, float2 gy) {
    float3 n = UnpackNormalMap(T.SampleGrad(S, uv, gx, gy)).xyz;
    return n.xy / max(n.z, 0.35);
  }
  // Pixel art: every texel gets one colour, one normal and one gloss. Steps gives a small palette.
  float3 Snap(float3 p, float t) { return (floor(p / t) + 0.5) * t; }
  float3 Wide(float3 d, float t) { return d * max(1, 0.4 * t / max(length(d), 1e-5)); }
  // Rings that raindrops leave on water, as a slope to add to the normal
  float2 Rings(float2 p, float t) {
    float2 r = 0;
    for (int i = 0; i < 2; i++) {
      float2 q = p / (i ? 38 : 60) + i * 17.3, c = floor(q);
      float h = H(c + 0.5), a = frac(t * (0.9 + 0.5 * h) + h * 7.0);
      float2 d = frac(q) - 0.5 - (float2(H(c + 3.1), H(c + 7.7)) - 0.5) * 0.4;
      float l = length(d), w = (l - a * 0.42) * 26;
      r += d / max(l, 0.02) * sin(w) * exp(-w * w * 0.12) * (1 - a) * (1 - a);
    }
    return r;
  }
  float3 Steps(float3 c, float n) { float l = max(dot(c, float3(0.3, 0.6, 0.1)), 1e-3); return c * (floor(l * n + 0.5) + 0.35) / (n * l + 0.35); }
} A;
"""

# ------------------------------------------------------------------------------------------------ stone-like surfaces
# Two-plane ("biplanar") projection: the two best-facing planes instead of three. The second one is only sampled
# where it can be seen, so a wall or a floor costs 3 texture reads plus one of large-scale noise.
SURFACE = LIB + """
float3 X = float3(1, 0, 0), Y = float3(0, 1, 0), Z = float3(0, 0, 1);
float3 P = WP, Dx = ddx(Parameters.WorldPosition_CamRelative), Dy = ddy(Parameters.WorldPosition_CamRelative);
float3 L = LP * LocalScale, Lx = ddx(L), Ly = ddy(L);
if (UseLocal > 0.5) {
  P = L; Dx = Lx; Dy = Ly;
  X = normalize(TransformLocalVectorToWorld(Parameters, X));
  Y = normalize(TransformLocalVectorToWorld(Parameters, Y));
  Z = normalize(TransformLocalVectorToWorld(Parameters, Z));
}
float Tx = Tile / Texels;
P = A.Snap(P, Tx); Dx = A.Wide(Dx, Tx); Dy = A.Wide(Dy, Tx);
float3 N = normalize(WN), F = abs(float3(dot(N, X), dot(N, Y), dot(N, Z)));
int a = F.x > F.y ? (F.x > F.z ? 0 : 2) : (F.y > F.z ? 1 : 2);
int c = F.x < F.y ? (F.x < F.z ? 0 : 2) : (F.y < F.z ? 1 : 2);
int b = 3 - a - c;
if (a == c) { c = (a + 1) % 3; b = (a + 2) % 3; }
float2 W = saturate((float2(F[a], F[b]) - 0.5773) / 0.4227); W *= W; W.x += 1e-4; W /= W.x + W.y;

float3 Alb = 0, Msk = 0, Off = 0;
float2 Main = 0, MainX = 0, MainY = 0;
float Joint = 0, BrickTone = 1;
for (int i = 0; i < 2; ++i) {
  float w = i == 0 ? W.x : W.y;
  int k = i == 0 ? a : b;
  // u runs sideways, v runs down on walls: streaks, bedding and bark follow gravity
  float2 uv = k == 0 ? float2(P.y, -P.z) : k == 1 ? float2(P.x, -P.z) : P.xy;
  float2 gx = k == 0 ? float2(Dx.y, -Dx.z) : k == 1 ? float2(Dx.x, -Dx.z) : Dx.xy;
  float2 gy = k == 0 ? float2(Dy.y, -Dy.z) : k == 1 ? float2(Dy.x, -Dy.z) : Dy.xy;
  float3 T = k == 0 ? Y : X, B = k == 2 ? Y : -Z;
  if (i == 0) { Main = uv; MainX = gx; MainY = gy; }
  [branch] if (w > 0.02) {
    float2 Shift = k * float2(0.37, 0.61), Bev = 0;
    float Tone = 1, J = 0;
#if ASH_BRICK
    [branch] if (Brick > 1) {
      float Row = floor(uv.y / Brick), H1 = A.H(float2(Row, k + 3));
      float Len = Brick * (1.7 + 0.6 * H1), Xb = uv.x / Len + frac(Row * 0.5) + H1 * 0.3;
      float2 Id = float2(floor(Xb), Row), In = float2(frac(Xb) * Len, frac(uv.y / Brick) * Brick);
      float2 Edge = min(In, float2(Len, Brick) - In);
      float R1 = A.H(Id + 7), R2 = A.H(Id + 31);
      Shift += float2(R1, R2) * 5;                                   // every block is cut from another piece
      float Wob = (Noise.SampleGrad(NoiseSampler, uv / 260, gx / 260, gy / 260).b - 0.5) * Brick * 0.07;
      float D = min(Edge.x, Edge.y) + Wob, Px = length(gx) + length(gy), Fade = saturate(Brick * 0.10 * Mortar / Px);
      J = (1 - smoothstep(Brick * 0.012 * Mortar, Brick * 0.035 * Mortar, D)) * Fade;
      float Round = (1 - smoothstep(Brick * 0.02, Brick * 0.10, D)) * Fade;
      float2 Dir = Edge.x < Edge.y ? float2(In.x < Len * 0.5 ? -1 : 1, 0) : float2(0, In.y < Brick * 0.5 ? -1 : 1);
      Bev = Dir * Round * (1 - J) * 0.75 + (float2(R2, R1) - 0.5) * 0.07;
      Tone = lerp(1, 0.78 + 0.44 * R1, Mortar > 1 ? 1.7 : 1); // coarse bricks differ more
    }
#endif
    float2 st = uv / Tile + Shift, sx = gx / Tile, sy = gy / Tile;
    float3 M1 = TM.SampleGrad(TMSampler, st, sx, sy).rgb;
    Alb += w * TA.SampleGrad(TASampler, st, sx, sy).rgb * Tone;
    Msk += w * lerp(M1, float3(0.35, AVG_R, 0.15), J);
    Joint += w * J;
    float2 n = A.Bump(TN, TNSampler, st, sx, sy) * (1 - J * 0.7) + Bev;
    Off += w * (T * n.x + B * n.y);
  }
}
// Large soft variation, about 8 m across, hides the repeat and decides where water gathers
float3 Big = Noise.SampleGrad(NoiseSampler, Main / BIG, MainX / BIG, MainY / BIG).rgb;
Alb = A.Steps(pow(max(Alb / AVG_A, 0.01), 1.25), 5);
float3 Col = Color.rgb * Alb * (0.78 + 0.44 * Big.r) * lerp(float3(0.96, 1, 1.05), float3(1.05, 1, 0.93), Big.g);
Col *= lerp(1, 0.42, Joint);
float Occ = Msk.r;
#if ASH_BAKED
Occ *= VC.r; Col *= lerp(0.7, 1, VC.g);
#else
Col *= VC.rgb;
#endif
Col *= lerp(0.65, 1, Occ);
float Ro = saturate(Rough + (Msk.g - AVG_R) * 1.2 + Joint * 0.1);
#if !ASH_METAL
float Up = saturate((N.z - 0.93) * 16) * (1 - UseLocal);
float Level = (Big.r - 0.5) * 1.5 + (Big.b - 0.5) * 0.25 + Wet * 0.6 - 0.52;
float Depth = Level - (Msk.b - 0.5) * 0.3;
float On = Up * Puddles * step(0.05, Wet);
float Pud = smoothstep(0, 0.07, Depth) * On;
// a film of water: thicker in hollows, on ledges and around puddles
float Film = saturate(Wet * (0.55 + 0.35 * N.z + (0.5 - Msk.b) * 0.7 + (Big.b - 0.5) * 0.8) + smoothstep(-0.3, 0, Depth) * On * 0.6);
Col *= lerp(1, 0.52, Film);
Ro = lerp(Ro, 0.13 + 0.30 * Msk.g, Film * 0.9);
Off *= 1 - 0.35 * Film;
Col = lerp(Col, Col * 0.45 + float3(0.004, 0.0045, 0.004), Pud);
Ro = lerp(Ro, 0.035, Pud);
Off *= 1 - Pud;
Occ = lerp(Occ, 1, Pud);
#else
Ro = lerp(Ro, Ro * 0.7, Wet);
#endif
#if ASH_HELL == 1
// Living tissue. Zn: 0 = raw and red, 0.5 = sallow fat, 1 = bruised and rotting
float Zn = saturate(VC.b + Zone);
float2 Fu = Main + (Big.rg - 0.5) * 160;
float3 Fibre = Noise.SampleGrad(NoiseSampler, Fu / float2(110, 1100), MainX / float2(110, 1100), MainY / float2(110, 1100)).rgb;   // muscle, runs down the walls
float3 Spot = Noise.SampleGrad(NoiseSampler, Fu / 620 + 0.37, MainX / 620, MainY / 620).rgb;
float3 Raw = lerp(lerp(float3(0.34, 0.040, 0.034), float3(0.56, 0.205, 0.150), smoothstep(0.05, 0.5, Zn)), float3(0.135, 0.050, 0.125), smoothstep(0.55, 0.95, Zn));
float Grain = dot(Alb, float3(0.3, 0.6, 0.1));
Col = Color.rgb * Raw * lerp(0.75, 1.2, saturate(Grain * 0.5)) * lerp(0.55, 1.35, smoothstep(0.3, 0.7, Fibre.r)) * lerp(0.7, 1.15, VC.g) * (0.75 + 0.5 * Big.r);
float Lard = smoothstep(0.52, 0.72, Fibre.g) * (1 - smoothstep(0.6, 0.9, Zn));                 // marbled with fat
Col = lerp(Col, Color.rgb * float3(0.62, 0.40, 0.27), Lard * lerp(0.7, 0.3, saturate(Zn * 2)));
float Sore = smoothstep(0.66, 0.76, Spot.r), Rim = smoothstep(0.58, 0.66, Spot.r) * (1 - Sore);  // sores with a swollen rim
Col = lerp(Col, Color.rgb * float3(0.55, 0.30, 0.17), Rim * 0.6);
Col = lerp(Col, Color.rgb * float3(0.120, 0.006, 0.012), Sore * 0.9);
float2 Vs = Main / 900 + (Spot.rg - 0.5) * 0.07;
float Vn = min(abs(Noise.SampleGrad(NoiseSampler, Vs, MainX / 900, MainY / 900).g - 0.5), abs(Noise.SampleGrad(NoiseSampler, Vs * 2.3 + 0.4, MainX / 390, MainY / 390).r - 0.5) * 1.6);
float Vein = (1 - smoothstep(0.004, 0.026, Vn)) * Veins * (1 - Sore);
Col = lerp(Col, Color.rgb * lerp(float3(0.10, 0.008, 0.045), float3(0.030, 0.035, 0.085), Zn), Vein * 0.8);
Col *= lerp(0.10, 1, smoothstep(0.0, 0.75, VC.r));
// The beat travels through the walls away from the heart, 45 m per beat
float Ph = frac(Phase - distance(WP, HeartAt.xyz) / 4500 + 8);
float Beat = exp(-pow((Ph - 0.10) / 0.06, 2)) + 0.65 * exp(-pow((Ph - 0.34) / 0.07, 2));
Ro = lerp(Ro, 0.16, max(Vein, Sore) * 0.8);
OutGlow = Col * Ambient.rgb * (0.3 + 0.7 * Occ) * (0.75 + 0.5 * Big.b + 0.35 * Beat) + Vein * Beat * Occ * lerp(float3(0.20, 0.012, 0.007), float3(0.07, 0.015, 0.12), Zn);
#elif ASH_HELL == 2
OutGlow = Col * Ambient.rgb * (0.25 + 0.75 * Occ);   // no sky light here, a little light of its own instead
#endif
OutRough = clamp(Ro, 0.03, 1);
OutNormal = normalize(N + Off * BUMP);
OutAO = Occ;
return min(Col, 0.85);
"""


def surface(name, tex, color, rough, tile, texels=64, bump=1.0, big=2600, local=0, puddles=0, wet=0.4, brick=False, baked=True, metal=False, hell=None):
    avg = averages()[tex]
    g = Graph(name, tangent_space_normal=False)
    head = f"#define ASH_BRICK {int(brick)}\n#define ASH_BAKED {int(baked)}\n#define ASH_METAL {int(metal)}\n#define ASH_HELL {0 if not hell else 1 if hell[1] else 2}\n"
    code = head + SURFACE.replace("AVG_A", f3(avg)).replace("AVG_R", "%.4f" % avg[3]).replace("BUMP", "%.2f" % bump) \
        .replace("BIG", "%.1f" % big) + "\n#undef ASH_BRICK\n#undef ASH_BAKED\n#undef ASH_METAL\n#undef ASH_HELL\n"
    pins = dict(g.set3(tex, "T"), Noise=g.tex("T_Noise"), WP=g.world_pos(), LP=g.local_pos(), WN=g.normal(), VC=g.vcol(),
                Color=g.vec("Color", *color), LocalScale=g.vec("LocalScale", 1, 1, 1), UseLocal=g.num("UseLocal", local),
                Rough=g.num("Rough", rough), Tile=g.num("Tile", tile), Texels=g.num("Texels", texels), Wet=g.num("Wet", wet))
    if brick:
        pins["Brick"] = g.num("Brick", 0)
        pins["Mortar"] = g.num("Mortar", 1)  # width of the joints; wide ones stay visible from afar
    if not metal:
        pins["Puddles"] = g.num("Puddles", puddles)
    out = list(SURFACE_OUT)
    if hell:  # hell = (ambient colour, veins); no veins = dead matter that only gets some light of its own
        out.append((MP.MP_EMISSIVE_COLOR, F3, "OutGlow"))
        pins["Ambient"] = g.vec("Ambient", *hell[0])
    if hell and hell[1]:
        heart, phase = g.vec("HeartAt", 0, 0, 0), g.num("Phase", 0)
        pins.update(Veins=g.num("Veins", hell[1]), Zone=g.num("Zone", 0), HeartAt=heart, Phase=phase)
        g.hlsl(MP.MP_WORLD_POSITION_OFFSET, F3, """
float3 N = normalize(WN);
float Ph = frac(Phase - distance(WP, HeartAt.xyz) / 4500 + 8);
float Beat = exp(-pow((Ph - 0.10) / 0.06, 2)) + 0.65 * exp(-pow((Ph - 0.34) / 0.07, 2));
float3 Move = N * (sin(T * 1.5 + dot(WP, float3(0.0031, 0.0023, 0.0040))) * Breathe + Beat * Throb) * (1 - 0.92 * smoothstep(0.35, 0.75, N.z));   // floors stay where the feet are
float Free = 1 - Parameters.VertexColor.a;
Free *= Free;
float3 To = Eye - WP;
float Far = length(To);
Move *= smoothstep(120, 450, Far);   // walls never swell into the eyes
float A = T * 1.4 + dot(WP, float3(0.021, 0.017, 0.013)) * 0.35;
Move += float3(sin(A), cos(A * 0.83 + 1), sin(A * 1.31 + 2) * 0.6) * Sway * Free;
Move += To / max(Far, 1) * min(Reach, Far * 0.5) * Free * smoothstep(950, 250, Far) * (0.8 + 0.2 * sin(T * 9 + WP.x));
return Move;""", WP=g.world_pos(), WN=g.normal(), T=g.time(), Breathe=g.num("Breathe", 0), Throb=g.num("Throb", 0), Sway=g.num("Sway", 0), Reach=g.num("Reach", 0),
               HeartAt=heart, Phase=phase, Eye=g.node(unreal.MaterialExpressionTruncateLWC, g.node(unreal.MaterialExpressionCameraPositionWS)))
    g.hlsl(MP.MP_BASE_COLOR, F3, code, out, **pins)
    if metal:
        MEL.connect_material_property(g.node(unreal.MaterialExpressionConstant, r=1.0), "", MP.MP_METALLIC)
    g.done()


# ------------------------------------------------------------------------------------------------ terrain
GROUND = LIB + """
float3 Dx = ddx(Parameters.WorldPosition_CamRelative) * View.MaterialTextureDerivativeMultiply;
float3 Dy = ddy(Parameters.WorldPosition_CamRelative) * View.MaterialTextureDerivativeMultiply;
float Dist = length(Parameters.WorldPosition_CamRelative);
float3 N = normalize(WN);
float Tx = Tile / Texels;
WP = A.Snap(WP, Tx); Dx = A.Wide(Dx, Tx); Dy = A.Wide(Dy, Tx);
float3 Near = Noise.SampleGrad(NoiseSampler, WP.xy / 2700, Dx.xy / 2700, Dy.xy / 2700).rgb;
float3 Wide = Noise.SampleGrad(NoiseSampler, WP.yx / 19000 + 0.3, Dx.yx / 19000, Dy.yx / 19000).rgb;

// Who is where. Grassy vertex colours are yellow-green (little blue), bare soil and rock are greyer.
float Green = saturate((0.62 - VC.b / max(VC.g, 0.01)) * 4.5);
float MossW = saturate(Green * 1.45 - 0.2 + (Near.r - 0.5) * 1.1 + (Wide.r - 0.5) * 0.5);
float RockW = saturate((0.80 - N.z) * 7 + (Near.b - 0.5) * 0.9 * step(N.z, 0.93));

float3 GA = 1, MA = 1, GM = float3(1, 0.85, 0.5), MM = GM;
float2 GN = 0, MN = 0;
[branch] if (MossW < 0.99 && RockW < 0.99) {
  float2 uv = WP.xy / Tile, gx = Dx.xy / Tile, gy = Dy.xy / Tile;
  GA = TA.SampleGrad(TASampler, uv, gx, gy).rgb / AVG_GROUND;
  GM = TM.SampleGrad(TMSampler, uv, gx, gy).rgb;
  GN = A.Bump(TN, TNSampler, uv, gx, gy);
}
[branch] if (MossW > 0.01 && RockW < 0.99) {
  const float2 R = float2(0.7986, 0.6018) * 1.13;   // turned and rescaled, so the two layers never line up
  float2 uv = float2(dot(WP.xy, R), dot(WP.xy, float2(-R.y, R.x))) / Tile;
  float2 gx = float2(dot(Dx.xy, R), dot(Dx.xy, float2(-R.y, R.x))) / Tile, gy = float2(dot(Dy.xy, R), dot(Dy.xy, float2(-R.y, R.x))) / Tile;
  MA = MTA.SampleGrad(MTASampler, uv, gx, gy).rgb;
  MM = MTM.SampleGrad(MTMSampler, uv, gx, gy).rgb;
  float2 n = A.Bump(MTN, MTNSampler, uv, gx, gy);
  MN = float2(n.x * R.x - n.y * R.y, n.x * R.y + n.y * R.x) / 1.13;
  float Far = smoothstep(700, 3800, Dist);          // second scale: from afar the tufts become tussocks
  [branch] if (Far > 0) { MA = lerp(MA, MTA.SampleGrad(MTASampler, uv * 0.13, gx * 0.13, gy * 0.13).rgb, Far * 0.75); }
  MA /= AVG_MOSS;
}
float T = saturate((MossW * 2 - 1 + (MM.b - GM.b) * 0.55) * 2.6 + 0.5);
float3 Alb = lerp(GA, MA, T), Msk = lerp(GM, MM, T);
float2 n2 = lerp(GN, MN, T);
float Lum = dot(VC.rgb, float3(0.3, 0.6, 0.1));
float3 Tint = lerp(VC.rgb, Lum * float3(1.1, 1, 0.76), (1 - T) * Green * 0.7);  // soil showing through grass is not green
float3 Off = float3(n2, 0);

[branch] if (RockW > 0.01) {
  bool Side = abs(N.x) + (Near.b - 0.5) * 0.3 > abs(N.y);
  const float S = Tile * 2.4;
  float2 uv = (Side ? float2(WP.y, -WP.z) : float2(WP.x, -WP.z)) / S;
  float2 gx = (Side ? float2(Dx.y, -Dx.z) : float2(Dx.x, -Dx.z)) / S, gy = (Side ? float2(Dy.y, -Dy.z) : float2(Dy.x, -Dy.z)) / S;
  uv.y += uv.x * 0.21; gx.y += gx.x * 0.21; gy.y += gy.x * 0.21;   // tilted beds
  float3 RM = RTM.SampleGrad(RTMSampler, uv, gx, gy).rgb;
  float K = saturate((RockW * 2 - 1 + (RM.b - Msk.b) * 0.7) * 2.6 + 0.5);
  float2 rn = A.Bump(RTN, RTNSampler, uv, gx, gy);
  float3 RA = RTA.SampleGrad(RTASampler, uv, gx, gy).rgb;
  float Far = smoothstep(2500, 12000, Dist);
  [branch] if (Far > 0) { RA = lerp(RA, RTA.SampleGrad(RTASampler, uv * 0.12 + 0.3, gx * 0.12, gy * 0.12).rgb, Far * 0.75); }
  Alb = lerp(Alb, RA / AVG_ROCK, K);
  Msk = lerp(Msk, RM, K);
  Tint = lerp(Tint, lerp(Lum * float3(1.04, 1, 0.9), VC.rgb, 0.35), K);
  Off = lerp(Off, (Side ? float3(0, 1, 0) : float3(1, 0, 0)) * rn.x - float3(0, 0, 1) * rn.y, K);
  T *= 1 - K;
}
float3 Col = Color.rgb * Tint * A.Steps(pow(max(Alb, 0.01), 1.2), 5) * (0.80 + 0.40 * Near.g) * (0.72 + 0.56 * Wide.r);
Col *= lerp(float3(0.93, 1.02, 0.95), float3(1.08, 0.99, 0.9), Wide.g) * lerp(0.6, 1, Msk.r);
float Ro = Msk.g;

// Water: fills the low parts of the relief first; the edge follows every pebble and tuft
float Up = saturate((N.z - 0.955) * 40) * Puddles * step(0.05, Wet);
float Depth = (Near.r - 0.5) * 1.3 + (Near.b - 0.5) * 0.3 + (Wide.b - 0.5) * 0.6 + Wet * 0.6 - 0.50 - 0.16 * T - (Msk.b - 0.45) * 0.38;
float Pud = smoothstep(0, 0.06, Depth) * Up;
float Mud = smoothstep(-0.28, 0.0, Depth) * Up;
float Film = saturate(Wet * (0.72 + (0.5 - Msk.b) * 0.8 + (Near.b - 0.5) * 0.7) * (1 - 0.35 * T) + Mud * 0.6);
Col *= lerp(1, 0.48, Film);
Ro = lerp(Ro, 0.17 + 0.32 * Msk.g, Film * 0.85);
Off *= 1 - 0.3 * Film;
Col = lerp(Col, float3(0.62, 0.006, 0.010), Pud);   // green this low also keeps the grazing reflection from going grey
OutRough = clamp(lerp(Ro, 0.03, Pud), 0.03, 1);
float Close = saturate(1.3 - Dist / 2600) * Rain;
OutNormal = normalize(N + Off * (1 - Pud) + float3(A.Rings(WP.xy, Time) * 0.5 * Close * Pud, 0));
OutAO = lerp(Msk.r, 1, Pud);
// Blood: the water is a dark red mirror (metallic, so everything it reflects turns red) with a faint red body of its own.
// The moon is only a dim stain in it, not a second lamp; lightning still flares.
float3 Mr = reflect(normalize(Parameters.WorldPosition_CamRelative), OutNormal);
float Md = saturate(dot(Mr, float3(0.828, 0.386, 0.407)));
float Dim = lerp(1, 0.16, smoothstep(0.955, 0.985, Md));   // the mirror goes dull where the bright moon of the sky would show
OutMetal = Pud;
float2 Sc = floor(WP.xy / 13);                       // splashes: single bright texels, a new set ten times a second
float Splash = step(1 - 0.012 * Rain, A.H(Sc + floor(Time * 10) * 7.31)) * step(length(frac(WP.xy / 13) - 0.5), 0.35) * saturate(1.4 - Dist / 1500) * step(0.7, N.z);
OutGlow = Splash * float3(0.05, 0.065, 0.09) + Pud * (Moon * (pow(Md, 60) * 0.02 + pow(Md, 10) * 0.035) * float3(1, 0.035, 0.02)
                + (0.105 + 0.070 * pow(1 - saturate(Mr.z), 3)) * float3(1, 0.02, 0.025)
                + Flash * (0.10 + 0.5 * pow(Md, 6)) * float3(1, 0.06, 0.04));
return min(Col, 0.8) * lerp(1, Dim, Pud);
"""


def ground():
    avg = averages()
    g = Graph("M_Ground", tangent_space_normal=False)
    code = GROUND
    for key in ("Ground", "Moss", "Rock"):
        code = code.replace("AVG_" + key.upper(), f3(avg[key]))
    g.hlsl(MP.MP_BASE_COLOR, F3, code, SURFACE_OUT + [(MP.MP_EMISSIVE_COLOR, F3, "OutGlow"), (MP.MP_METALLIC, F1, "OutMetal")], **g.set3("Ground", "T"), **g.set3("Moss", "MT"), **g.set3("Rock", "RT"),
           Noise=g.tex("T_Noise"), WP=g.world_pos(), WN=g.normal(), VC=g.vcol(), Color=g.vec("Color", 1, 1, 1),
           Tile=g.num("Tile", 240), Texels=g.num("Texels", 56), Wet=g.num("Wet", 0.4), Puddles=g.num("Puddles", 1),
           Moon=g.num("Moon", 1), Flash=g.num("Flash", 0), Rain=g.num("Rain", 0), Time=g.time())
    g.done()


# ------------------------------------------------------------------------------------------------ foliage
def leaf():
    avg = averages()["Needles"]
    g = Graph("M_Leaf", two_sided=True, tangent_space_normal=False, blend_mode=unreal.BlendMode.BLEND_MASKED,
              shading_model=unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE, opacity_mask_clip_value=0.4)
    vc = g.vcol()  # R: occlusion, G: tone per branch, B: sway weight
    # One texture read. The mesh has the branch root at V = 0, the image has it at the bottom.
    g.hlsl(MP.MP_BASE_COLOR, F3, """
float2 q = float2(UV.x, 1 - UV.y), gx = ddx(q), gy = ddy(q);
gx *= max(1, 0.006 / max(length(gx), 1e-6)); gy *= max(1, 0.006 / max(length(gy), 1e-6));
float4 S = TA.SampleGrad(TASampler, (floor(q * 44) + 0.5) / 44, gx, gy);
float3 V = floor(S.rgb / %s * 4 + 0.5) / 4;
float3 Col = Color.rgb * lerp(V, 1, 0.1) * lerp(0.62, 1.05, VC.g) * lerp(0.35, 1, VC.r);
Col *= lerp(1, 0.68, Wet);
OutMask = S.a;
OutRough = lerp(Rough, 0.34 + 0.1 * saturate(V.g * 0.5), Wet * 0.8);
OutSub = Col * float3(0.75, 0.85, 0.4);
OutAO = VC.r;
OutNormal = normalize(WN) * Parameters.TwoSidedSign;   // keep the soft crown normals on both sides of a card
return min(Col, 0.7);
""" % f3(avg), [(MP.MP_OPACITY_MASK, F1, "OutMask"), (MP.MP_ROUGHNESS, F1, "OutRough"), (MP.MP_SUBSURFACE_COLOR, F3, "OutSub"),
                (MP.MP_AMBIENT_OCCLUSION, F1, "OutAO"), (MP.MP_NORMAL, F3, "OutNormal")],
           TA=g.tex("T_Needles_A"), UV=g.node(unreal.MaterialExpressionTextureCoordinate), VC=vc, WN=g.normal(),
           Color=g.vec("Color", 0.10, 0.125, 0.05), Wet=g.num("Wet", 0.4), Rough=g.num("Rough", 0.8))
    g.hlsl(MP.MP_WORLD_POSITION_OFFSET, F3, """
float Ph = dot(WP.xy, float2(0.0021, 0.0013));
float Gust = 0.5 + 0.5 * sin(Ph - T * 1.3);
float Sway = sin(T * 1.7 + WP.x * 0.006 + WP.z * 0.004) * 4 + sin(T * 4.3 + dot(WP, float3(0.03, 0.027, 0.02))) * 1.6;
return float3(0.86 * (Gust * 7 + Sway), 0.5 * (Gust * 7 + Sway), -Gust * 2 + Sway * 0.5) * Wind * VC.b * VC.b;
""", VC=vc, WP=g.world_pos(), T=g.time(), Wind=g.num("Wind", 1))
    g.done()


def grass():
    g = Graph("M_PixelGrass", two_sided=True, tangent_space_normal=False, shading_model=unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    vc = g.vcol()  # R: 0 root .. 1 tip, G: random per blade
    wp = g.world_pos()
    # Solid blades, one noise read: dry and green patches across the field
    g.hlsl(MP.MP_BASE_COLOR, F3, """
float3 Big = Noise.Sample(NoiseSampler, WP.xy / 7800).rgb;
float K = floor(VC.r * 6 + 0.5) / 6;
float Dry = saturate(Big.r * 1.5 - 0.3 + (Big.b - 0.5) * 0.5 + (VC.g - 0.5) * 0.8);
float3 Low = lerp(float3(0.045, 0.072, 0.066), float3(0.085, 0.092, 0.082), Dry);
float3 Tip = lerp(float3(0.16, 0.235, 0.20), float3(0.40, 0.43, 0.38), Dry);
float3 Col = lerp(Low, Tip, K * (0.45 + 0.55 * K)) * (0.72 + 0.36 * R + 0.2 * VC.g);
Col = lerp(Col, float3(0.24, 0.10, 0.085), step(0.93, VC.g) * K * 0.6);      // a few rusty stalks
float Ph = dot(WP.xy, float2(0.0021, 0.0013)), Cr = dot(WP.xy, float2(-0.0009, 0.0017));
float Wave = pow(sin(Ph - T * 2.7 + sin(Cr + T * 0.5) * 1.6) * 0.5 + 0.5, 2);
Col *= lerp(0.8, 1.45, Wave * K);       // bent blades catch the moon: waves run over the whole field
Col *= lerp(1, 0.74, Wet);
OutRough = lerp(0.8, 0.55 + 0.2 * VC.g, Wet * (0.4 + 0.6 * K));   // glossier blades would sparkle pixel by pixel
OutSub = Col * float3(0.65, 0.8, 0.85) * (0.35 + 0.65 * K);
OutAO = lerp(0.6, 1, saturate(K * 1.6));
// Mostly the field's normal, a little of the blade's: soft, no sparkle, lit alike from both sides
OutNormal = normalize(normalize(WN) + float3(0, 0, 0.9)) * Parameters.TwoSidedSign;
return Col;
""", [(MP.MP_ROUGHNESS, F1, "OutRough"), (MP.MP_SUBSURFACE_COLOR, F3, "OutSub"), (MP.MP_AMBIENT_OCCLUSION, F1, "OutAO"), (MP.MP_NORMAL, F3, "OutNormal")],
           Noise=g.tex("T_Noise"), VC=vc, WP=wp, WN=g.normal(), R=g.node(unreal.MaterialExpressionPerInstanceRandom), Wet=g.num("Wet", 0.4), T=g.time())
    g.hlsl(MP.MP_WORLD_POSITION_OFFSET, F3, """
float W = VC.r * VC.r;
float Ph = dot(WP.xy, float2(0.0021, 0.0013)), Cr = dot(WP.xy, float2(-0.0009, 0.0017));
float Wave = pow(sin(Ph - T * 2.7 + sin(Cr + T * 0.5) * 1.6) * 0.5 + 0.5, 2);   // the same wave lights the blades
float Gust = Wave * 0.8 + 0.2 * (sin(Cr * 2.3 - T * 1.3) * 0.5 + 0.5);
float2 Off = float2(0.86, 0.5) * (Gust * 82 - 10) * Wind;
Off += float2(sin(T * 5.3 + VC.g * 40 + WP.x * 0.05), cos(T * 4.1 + VC.g * 57 + WP.y * 0.05)) * 9 * (0.5 + Gust) * Wind;   // every blade shivers on its own
Off *= min(1, 120 / max(length(Off), 1));
float2 D = WP.xy - Player.xy;
float Near = saturate(1 - length(D) / lerp(170, 420, Rush)) * step(abs(WP.z - Player.z), 300);   // a dash blows a wide lane open
Off += normalize(D + 0.01) * Near * lerp(90, 130, Rush);
return float3(Off, -Near * 65 - length(Off) * 0.3) * W;
""", VC=vc, WP=wp, T=g.time(), Wind=g.num("Wind", 1), Player=g.vec("Player", 0, 0, -99999), Rush=g.num("Rush", 0))
    g.done()


# ------------------------------------------------------------------------------------------------ water, light, sky, screen
def water():
    g = Graph("M_PixelWater", tangent_space_normal=False)
    g.hlsl(MP.MP_BASE_COLOR, F3, LIB + """
float2 P = (floor(WP.xy / 5) + 0.5) * 5, Gx = ddx(Parameters.WorldPosition_CamRelative.xy), Gy = ddy(Parameters.WorldPosition_CamRelative.xy);
float2 Dir = float2(0.86, 0.5);
float2 n = A.Bump(TN, TNSampler, P / 1500 - Dir * T * 0.022, Gx / 1500, Gy / 1500)
         + A.Bump(TN, TNSampler, P.yx / 430 - Dir.yx * T * 0.055 + 0.4, Gx.yx / 430, Gy.yx / 430).yx * 0.7;
// Calm lanes between ruffled patches: that is what makes a lake look like a lake
float Patch = Noise.SampleGrad(NoiseSampler, P / 14000 - Dir * T * 0.0012, Gx / 14000, Gy / 14000).r;
float Ruffle = lerp(0.05, 0.24, smoothstep(0.35, 0.7, Patch)) * (0.35 + 1.3 * Wind);
float Px = max(length(Gx), length(Gy));
float2 Drops = A.Rings(P, T) * 0.45 * Rain * saturate(1.3 - length(Parameters.WorldPosition_CamRelative) / 3000);
OutNormal = normalize(lerp(normalize(WN), float3(n * Ruffle + Drops, 1), step(0.5, WN.z)));
OutRough = clamp(Rough + Ruffle * 0.10 * saturate(Px / 14) + 0.05 * saturate(1 - Px / 6), 0.02, 1);   // waves too small to see turn into gloss
// Blood: the water is a dark red mirror (metallic, so everything it reflects turns red) with a faint red body of its own.
// The moon is only a dim stain in it, not a second lamp; lightning still flares.
float3 Mr = reflect(normalize(Parameters.WorldPosition_CamRelative), OutNormal);
float Md = saturate(dot(Mr, float3(0.828, 0.386, 0.407)));
float Dim = lerp(1, 0.16, smoothstep(0.955, 0.985, Md));   // the mirror goes dull where the bright moon of the sky would show
OutMetal = 1;
OutGlow = step(0.5, WN.z) * (Moon * (pow(Md, 60) * 0.02 + pow(Md, 10) * 0.035) * float3(1, 0.035, 0.02)
                + (0.105 + 0.070 * pow(1 - saturate(Mr.z), 3)) * Color.rgb / 0.62
                + Flash * (0.10 + 0.5 * pow(Md, 6)) * float3(1, 0.06, 0.04));
return Color.rgb * Dim;
""", [(MP.MP_NORMAL, F3, "OutNormal"), (MP.MP_ROUGHNESS, F1, "OutRough"), (MP.MP_EMISSIVE_COLOR, F3, "OutGlow"),
            (MP.MP_METALLIC, F1, "OutMetal")],
           TN=g.tex("T_Water_N"), Noise=g.tex("T_Noise"), WP=g.world_pos(), WN=g.normal(), T=g.time(),
           Color=g.vec("Color", 0.62, 0.006, 0.010), Rough=g.num("Rough", 0.03), Wind=g.num("Wind", 0.4),
           Moon=g.num("Moon", 1), Flash=g.num("Flash", 0), Rain=g.num("Rain", 0))
    g.done()


def glow():
    g = Graph("M_PixelGlow", shading_model=unreal.MaterialShadingModel.MSM_UNLIT)
    g.hlsl(MP.MP_EMISSIVE_COLOR, F3, """
float2 Q = float2(WP.x + WP.z * 0.7, WP.y - WP.z * 0.6) / 170;
float F = floor(Noise.SampleLevel(NoiseSampler, Q + float2(0.05, -0.11) * T, 0).g * 5) / 4;
float Core = saturate(dot(normalize(WN), V));
float3 C = lerp(Color.rgb, dot(Color.rgb, 0.34) + Color.rgb * 0.5, Core * Core * 0.18);   // hotter towards the middle
return C * Power * (0.5 + 0.65 * F) * (0.65 + 0.55 * Core);
""", Noise=g.tex("T_Noise"), Color=g.vec("Color", 1, 0.5, 0.15), Power=g.num("Power", 8), WP=g.world_pos(), WN=g.normal(),
           V=g.node(unreal.MaterialExpressionCameraVectorWS), T=g.time())
    g.done()


def tower():
    # The giant on the horizon. It stands behind the fog of the engine, so it paints its own light and haze
    g = Graph("M_PixelTower", shading_model=unreal.MaterialShadingModel.MSM_UNLIT)
    g.hlsl(MP.MP_EMISSIVE_COLOR, F3, """
float3 N = normalize(WN), D = -V;
float Z = max(D.z, 0);
float Side = saturate(dot(N, normalize(float3(0.35, 0.90, 0.25))));                 // the moon stands to the right, behind it
float Edge = pow(1 - saturate(dot(N, V)), 3);
float Tone = Noise.SampleLevel(NoiseSampler, float2(atan2(N.y, N.x) * 0.9, WP.z / 90000), 1).r;
float Course = lerp(0.72, 1, step(0.22, frac(WP.z / 21000)));                       // storeys
float3 C = Color.rgb * (0.45 + 1.1 * Tone) * lerp(0.35, 1.15, VC.r) * Course;
C += Side * Side * float3(0.060, 0.009, 0.012) * (0.5 + Tone) * VC.r * (1 - 0.7 * Storm);
C += Edge * float3(0.004, 0.006, 0.014);
C += Spark.rgb * saturate(dot(N, V)) * (0.35 + 0.9 * Tone) * VC.r * smoothstep(-0.02, 0.10, Z) * 0.05;
C += Flash * float3(0.30, 0.03, 0.03) * Side;
float3 Horizon = lerp(float3(0.085, 0.140, 0.250), float3(0.055, 0.088, 0.160), Storm); // the same haze as in M_PixelSky
return lerp(C, Horizon, exp(-Z * 14) * 0.80);
""", Noise=g.tex("T_Noise"), Color=g.vec("Color", 0.02, 0.024, 0.04), Spark=g.vec("Spark", 0, 0, 0), WP=g.world_pos(), WN=g.normal(), VC=g.vcol(),
           V=g.node(unreal.MaterialExpressionCameraVectorWS), Storm=g.num("Storm", 0), Flash=g.num("Flash", 0))
    g.done()


def sky():
    g = Graph("M_PixelSky", usage=False, two_sided=True, shading_model=unreal.MaterialShadingModel.MSM_UNLIT, is_sky=True)
    # Clouds with real volume: a march through a slab of cumulus, with a second short march towards the moon at every
    # step. That is a lot of noise reads, but only 240 rows of pixels ask for them.
    g.hlsl(MP.MP_EMISSIVE_COLOR, F3, """
struct FCloud {
  // The noise texture read as a volume: two layers, shifted against each other, blended by height
  float3 V(Texture2D N, SamplerState S, float3 P) {
    float F = floor(P.z), W = P.z - F; W = W * W * (3 - 2 * W);
    return lerp(N.SampleLevel(S, P.xy + F * float2(0.371, 0.173), 0).rgb, N.SampleLevel(S, P.xy + (F + 1) * float2(0.371, 0.173), 0).rgb, W);
  }
  // P in km. Flat bottoms, heads that swell where the air rises, edges eaten away by finer and faster noise
  float D(Texture2D N, SamplerState S, float3 P, float T, float Storm, bool bFine) {
    float K = saturate((P.z - 1.5) / 2.3);
    float3 Q = float3(P.xy - float2(0.86, 0.50) * T * 0.030 * (1 + 0.35 * K), P.z);
    float Mass = N.SampleLevel(S, Q.xy * 0.021 + 0.13, 0).r;
    float3 A = V(N, S, float3(Q.xy * 0.066, Q.z * 0.75 + T * 0.006));
    float C = A.r * 0.60 + A.g * 0.40 + (Mass - 0.5) * 0.55;
    float Shape = C - lerp(0.485, 0.36, Storm) - 0.27 * K * K - 0.35 * saturate(1 - K * 9);
    if (bFine && Shape > -0.16) {
      float3 E = V(N, S, float3(Q.xy * 0.27, Q.z * 2.1 - T * 0.022));
      float F = V(N, S, float3(Q.xy * 0.95, Q.z * 5.0 - T * 0.05)).g;
      Shape += (E.g - 0.5) * 0.34 + (F - 0.5) * 0.17;
    }
    return saturate(Shape * 6);
  }
} Cl;
float3 D = -V;
float Z = max(D.z, 0);
float3 Mz = normalize(SunDir.xyz), Mx = normalize(cross(float3(0, 0, 1), Mz)), My = cross(Mz, Mx);
float2 Mp = (floor(float2(dot(D, Mx), dot(D, My)) / 0.155 * 44) + 0.5) / 44;   // the blood moon in square texels
float Front = step(0, dot(D, Mz)), Mr = length(Mp), Near = saturate(dot(D, Mz));
float Seas = Noise.SampleLevel(NoiseSampler, Mp * 0.22 + 0.31, 0).r;
float Disc = Front * step(Mr, 1) * lerp(0.55, 1.0, floor(smoothstep(0.35, 0.62, Seas) * 4 + 0.5) / 4) * (1 - 0.3 * Mr * Mr);
float Halo = pow(Near, 34), Sun = pow(Near, 7);

const float B4[16] = {0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5};
uint2 Px = (uint2)Parameters.SvPosition.xy & 3;
float Dot = (B4[Px.y * 4 + Px.x] + 0.5) / 16;
float Tr = 1; float3 Glow = 0;
float Far = 0;
[branch] if (D.z > 0.012) {
  const int Num = 26;
  float T0 = 1.5 / D.z, T1 = min(3.8 / D.z, T0 + 9), Ds = (T1 - T0) / Num;
  float Phase = 0.75 + 1.1 * pow(Near, 6) + 2.6 * pow(Near, 40);
  float Seen = 0;
  for (int i = 0; i < Num; i++) {
    float At = T0 + (i + Dot) * Ds;
    float3 P = D * At;
    float K = saturate((P.z - 1.5) / 2.3);
    float Dn = Cl.D(Noise, NoiseSampler, P, T, Storm, true);
    [branch] if (Dn > 0.01) {
      float Sh = Cl.D(Noise, NoiseSampler, P + Mz * 0.13, T, Storm, true) * 0.20 + Cl.D(Noise, NoiseSampler, P + Mz * 0.38, T, Storm, true) * 0.34
               + Cl.D(Noise, NoiseSampler, P + Mz * 0.85, T, Storm, false) * 0.62 + Cl.D(Noise, NoiseSampler, P + Mz * 1.7, T, Storm, false) * 0.9;
      float Lit = 0.78 * exp(-Sh * 3.6) + 0.22 * exp(-Sh * 0.9);     // second term: light that has bounced around inside
      float Powder = 1 - 0.6 * exp(-Dn * 2.6);
      float3 Moonlit = float3(0.300, 0.400, 0.600) * Phase * (1 - 0.5 * pow(Near, 5)) + (pow(Near, 5) * 0.60 + pow(Near, 24) * 2.0) * float3(1.0, 0.085, 0.070);  // red around the moon
      float3 Body = lerp(float3(0.008, 0.013, 0.032), float3(0.042, 0.062, 0.120), K);
      float3 Li = Body + Moonlit * Lit * Powder * lerp(1, 0.42, Storm);
      Li *= lerp(1, float3(0.72, 0.74, 0.80), Storm);
      Li += Flash * float3(1.25, 0.10, 0.09) * (0.25 + 1.6 * Dn * (1 - K)) * 1.3;   // lit from inside
      float A = 1 - exp(-Dn * Ds * 5.5);
      Glow += Tr * A * Li;
      Far += Tr * A * At; Seen += Tr * A;
      Tr *= 1 - A;
      if (Tr < 0.02) { break; }
    }
  }
  Far = Far / max(Seen, 0.001);
}
float Thick = 1 - Tr;
float2 Sc = floor(D.xy / (Z + 0.35) * 170);
float Hash = frac(sin(dot(Sc, float2(12.9898, 78.233))) * 43758.5453);
float Star = step(0.9965, Hash) * (0.35 + 0.65 * frac(Hash * 7919)) * smoothstep(0.08, 0.3, Z) * (1 - Front * step(Mr, 1.05)) * (1 - Storm);
float High = Noise.SampleLevel(NoiseSampler, D.xy / (Z + 0.3) * float2(0.05, 0.16) - float2(0.86, 0.5) * T * 0.0008, 0).b;   // thin high streaks behind
float3 Back = lerp(float3(0.050, 0.088, 0.175), float3(0.011, 0.021, 0.056), saturate(Z * 1.6)) * lerp(1, 0.35, Storm);
Back += smoothstep(0.5, 0.75, High) * (float3(0.020, 0.032, 0.060) + Sun * float3(0.16, 0.012, 0.014)) + Star * float3(0.55, 0.68, 0.95);
Back += (Sun * float3(0.060, 0.030, 0.070) + Halo * float3(0.42, 0.025, 0.030)) * (1 - 0.7 * Storm);
float MoonMask = Front * step(Mr, 1) * (1 - Thick * 0.5);
float3 Horizon = lerp(float3(0.085, 0.140, 0.250), float3(0.055, 0.088, 0.160), Storm);
Glow = lerp(Horizon * Thick, Glow, exp(-Far * Far * 0.0042));    // distant clouds sink into the haze
float3 Col = lerp(Back * Tr + Glow, Horizon, exp(-Z * 11) * 0.92);
Col += Flash * float3(1.25, 0.10, 0.09) * 0.12;
// The air glows behind the dark tower, so that it stands out black
float3 Tw = normalize(Tower.xyz);
float Ta = atan2(D.x * Tw.y - D.y * Tw.x, dot(D.xy, Tw.xy)), Tz = (Z - Tw.z) / 0.42;
float Aura = exp(-Ta * Ta / 0.060 - Tz * Tz * (0.8 + Noise.SampleLevel(NoiseSampler, float2(Ta * 0.7, Z * 0.9 - T * 0.006), 0).r));
Col += Aura * (float3(0.070, 0.082, 0.175) + Spark.rgb * 0.045) * (0.55 + 0.45 * Thick);
Col = lerp(Col, float3(1.9, 0.045, 0.02) * Disc, MoonMask * (1 - 0.85 * Storm) * (1 - 0.6 * Flash));   // last, so that no blue haze turns it pink
return Col * Bright;
""", Noise=g.tex("T_Noise"), V=g.node(unreal.MaterialExpressionCameraVectorWS), T=g.time(), SunDir=g.vec("SunDir", 0.828, 0.386, 0.407), Tower=g.vec("Tower", 0.96, -0.1, 0.26), Spark=g.vec("Spark", 0, 0, 0),
           Storm=g.num("Storm", 0), Flash=g.num("Flash", 0), Bright=g.num("Bright", 1))
    g.done()


def post():
    loc = getattr(unreal.BlendableLocation, "BL_SCENE_COLOR_AFTER_TONEMAPPING", None) \
        or getattr(unreal.BlendableLocation, "BL_AFTER_TONEMAPPING")
    g = Graph("M_PixelPost", usage=False, material_domain=unreal.MaterialDomain.MD_POST_PROCESS, blendable_location=loc)
    scene = g.node(unreal.MaterialExpressionSceneTexture, scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    depth = g.node(unreal.MaterialExpressionSceneTexture, scene_texture_id=unreal.SceneTextureId.PPI_SCENE_DEPTH)
    # Moonlit grade: blue shadows, pale silver light. Saturated warm light (fire, eyes) keeps its colour
    g.hlsl(MP.MP_EMISSIVE_COLOR, F3, """
float3 C = saturate(Scene.rgb);
// Eyes that got used to the night: dark things on the ground come forward, lights and the sky stay as they are
float Lum = max(dot(C, float3(0.3, 0.59, 0.11)), 0.004);
C *= lerp(1, min(pow(Lum, -0.30), 3.2), saturate(Lift * (Depth.r < 1000000 ? 1 : 0.25)) * (1 - smoothstep(0.35, 0.8, Lum)));
const float B[16] = {0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5};
uint2 Px = (uint2)Parameters.SvPosition.xy & 3;
float Dot = (B[Px.y * 4 + Px.x] + 0.5) / 16;

// Drifting banks of mist that lie on the ground: a short march through moving noise
// The direction is worked out here: the engine's camera vector breaks on the sky at the edges of a wide view (a dash), as an arc
float2 Ndc = (Parameters.SvPosition.xy - View.ViewRectMin.xy) * View.ViewSizeAndInvSize.zw * float2(2, -2) + float2(-1, 1);
float3 V = View.ViewForward + View.ViewRight * Ndc.x / View.ViewToClip[0][0] + View.ViewUp * Ndc.y / View.ViewToClip[1][1];
float Fwd = 1 / length(V);
V *= Fwd;
float Deep = min(Depth.r, 100000);
float Far = min(Deep / Fwd, 16000), Thick = 0, Seg = Far / 8;
for (int i = 0; i < 8; i++) {
  float3 Q = Cam + V * Seg * (i + Dot);
  float2 Uv = Q.xy / 5200 + float2(0.86, 0.5) * T * 0.011;
  float N = Noise.SampleLevel(NoiseSampler, Uv, 0).r * 0.65 + Noise.SampleLevel(NoiseSampler, Uv * 2.7 - T * 0.017, 0).g * 0.35;
  Thick += exp(-max(Q.z - Floor, 0) / 420) * smoothstep(0.34, 0.68, N);
}
float Veil = 1 - exp(-Thick * Seg * Mist / 2000);
float3 Haze = float3(0.25, 0.33, 0.47) + pow(saturate(dot(V, float3(0.828, 0.386, 0.407))), 8) * float3(0.16, 0.0, 0.0) + Flash * float3(0.5, 0.03, 0.03);
Haze = lerp(Haze, HellHaze, Hell);
C = lerp(C, Haze, Veil * 0.62);
float L = dot(C, float3(0.3, 0.59, 0.11));
float Warm = saturate((C.r - C.b) * 4 - 0.35);
float3 G = lerp(L, C, lerp(0.72, 1.1, Warm)) * lerp(lerp(lerp(float3(0.74, 0.94, 1.36), float3(1.25, 0.86, 0.80), Hell), float3(0.95, 1.0, 1.08), smoothstep(0.02, 0.7, L)), 1, Warm);
G = lerp(G, G * G * (3 - 2 * G), 0.4);      // deep shadows, bright light
C = lerp(C, G, Grade);
// Rain: streaks on four cylinders around the eye. Their axis is the way the drops fly past the player, so running
// slants the rain into the face. Near drops are longer and brighter; every drop hides behind what is closer than it.
float3 U = normalize(Fall.xyz), X = normalize(cross(float3(0, 1, 0), U)), Y = cross(U, X);
float Hh = dot(V, U), Rr = max(length(V - U * Hh), 0.02), An = atan2(dot(V, Y), dot(V, X)) / 6.2832 + 0.5;
float Focal = View.ViewToClip[0][0] * View.ViewSizeAndInvSize.x * 0.5, Wash = 0;
for (int k = 0; k < 4; k++) {
  const float R = 170 * pow(2.1, k), Cols = 70 * pow(1.75, k);
  float Cu = An * Cols, Ci = floor(Cu), Hc = frac(sin(Ci * 12.9898 + k * 78.233) * 43758.5453);
  float Cv = (Hh / Rr * R + Drop) / 300 + Hc * 31, Vi = floor(Cv);
  float Hd = frac(sin(Vi * 39.346 + Ci * 11.135 + k * 7.7) * 24634.6345);
  float Wide = Cols / (6.2832 * Rr * Focal) * (k == 0 ? 1.6 : 1);
  float On = step(Hd, 0.75 * Rain) * step(abs(frac(Cu) - 0.2 - 0.6 * frac(Hd * 57.3)), Wide * 0.5) * step(frac(Cv), (0.16 + 0.05 * k) * lerp(1, 0.12, Hell));
  Wash += On * step(R / Rr * Fwd, Deep) * (0.24 - 0.045 * k);
}
C += Wash * smoothstep(0.06, 0.3, Rr) * lerp(lerp(float3(0.62, 0.78, 1.0), float3(1.6, 0.35, 0.3), Flash), float3(3.2, 1.1, 0.25), Hell);
// A small palette with an ordered 4x4 dither, like an old 15-bit frame buffer
float D = Dot - 0.5;
return saturate(floor(C * Levels + 0.5 + D * Dither) / Levels);
""", Scene=(scene, "Color"), Depth=(depth, "Color"), Noise=g.tex("T_Noise"), T=g.time(),
           Cam=g.node(unreal.MaterialExpressionTruncateLWC, g.node(unreal.MaterialExpressionCameraPositionWS)),
           Fall=g.vec("Fall", 0, 0, 1), Drop=g.num("Drop", 0),
           Rain=g.num("Rain", 0), Mist=g.num("Mist", 0), Lift=g.num("Lift", 0.6), Hell=g.num("Hell", 0), HellHaze=g.vec("HellHaze", 0.28, 0.04, 0.03), Floor=g.num("Floor", 0), Flash=g.num("Flash", 0), Grade=g.num("Grade", 1), Levels=g.num("Levels", 28), Dither=g.num("Dither", 0.85))
    g.done()


ALL = {
    "M_Pixel": lambda: surface("M_Pixel", "Stone", (0.3, 0.29, 0.26), 0.8, 220, bump=0.8, brick=True, baked=False),
    "M_Stone": lambda: surface("M_Stone", "Stone", (0.31, 0.29, 0.24), 0.75, 220, bump=0.8),
    "M_Rock": lambda: surface("M_Rock", "Rock", (0.23, 0.225, 0.2), 0.75, 300, texels=72, bump=1.2),
    "M_Bark": lambda: surface("M_Bark", "Bark", (0.16, 0.125, 0.095), 0.88, 120, texels=32, bump=1.1),
    "M_Metal": lambda: surface("M_Metal", "Metal", (0.33, 0.33, 0.335), 0.34, 60, texels=72, big=310, local=1, wet=0, metal=True),
    "M_Leather": lambda: surface("M_Leather", "Leather", (0.085, 0.05, 0.03), 0.6, 30, texels=40, big=310, local=1, wet=0),
    "M_Wood": lambda: surface("M_Wood", "Wood", (0.16, 0.11, 0.065), 0.7, 60, texels=72, big=310, local=1, wet=0),
    "M_Flesh": lambda: surface("M_Flesh", "Leather", (1, 1, 1), 0.42, 380, texels=64, bump=1.5, wet=0.85, hell=((0.40, 0.27, 0.24), 1.0)),
    "M_Bone": lambda: surface("M_Bone", "Rock", (0.46, 0.35, 0.22), 0.6, 240, texels=64, bump=0.9, wet=0.35, hell=((0.16, 0.055, 0.04), 0.0)),
    "M_Tooth": lambda: surface("M_Tooth", "Leather", (0.80, 0.66, 0.43), 0.2, 150, texels=48, bump=0.35, wet=0.7, hell=((0.34, 0.26, 0.18), 0.0)),
    "M_Dead": lambda: surface("M_Dead", "Leather", (1, 1, 1), 0.5, 110, texels=48, bump=0.8, wet=0.35, baked=False, hell=((0.24, 0.28, 0.38), 0.0)),
    "M_Ground": ground, "M_Leaf": leaf, "M_PixelGrass": grass, "M_PixelWater": water, "M_PixelGlow": glow, "M_PixelTower": tower, "M_PixelSky": sky,
    "M_PixelPost": post}


def _stale(name):
    path = f"{ROOT}/{name}"
    return not EAL.does_asset_exist(path) or EAL.get_metadata_tag(EAL.load_asset(path), TAG) != VERSION


def build(force=False):
    """Creates what is missing or older than VERSION. force=True rebuilds all materials. Returns the names that failed."""
    failed = []
    import_textures()
    for name in [n for n in ALL if force or _stale(n)]:
        try:
            ALL[name]()
            unreal.log(f"[Ash] material {name} built")
        except Exception as err:  # one broken material must not block the others
            failed.append(name)
            unreal.log_error(f"[Ash] material {name} failed: {err}")
    return failed
