"""Builds every material in /Game/Ash from code. There are no textures: all pixels are computed.

Rebuild after editing this file, in the editor's Output Log (Python):
    import ash_materials, importlib; importlib.reload(ash_materials); ash_materials.build(force=True)
"""
import unreal

ROOT = "/Game/Ash"
MEL = unreal.MaterialEditingLibrary
EAL = unreal.EditorAssetLibrary
MP = unreal.MaterialProperty
F1 = unreal.CustomMaterialOutputType.CMOT_FLOAT1
F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT3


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

    def world_pos(self):
        # Large-world coordinates have to become plain floats before custom HLSL can use them.
        return self.node(unreal.MaterialExpressionTruncateLWC, self.node(unreal.MaterialExpressionWorldPosition))

    def local_pos(self):
        return self.node(unreal.MaterialExpressionTransformPosition, self.node(unreal.MaterialExpressionWorldPosition),
                         transform_source_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_WORLD,
                         transform_type=unreal.MaterialPositionTransformSource.TRANSFORMPOSSOURCE_LOCAL)

    def hlsl(self, prop, out, code, **inputs):
        n = MEL.create_material_expression(self.mat, unreal.MaterialExpressionCustom, -250, self.y)
        self.y += 60
        pins = []
        for key in inputs:
            pin = unreal.CustomInput()
            pin.set_editor_property("input_name", key)
            pins.append(pin)
        n.set_editor_property("inputs", pins)
        n.set_editor_property("output_type", out)
        n.set_editor_property("code", code)
        for key, src in inputs.items():
            src, pin = src if isinstance(src, tuple) else (src, "")
            MEL.connect_material_expressions(src, pin, n, key)
        MEL.connect_material_property(n, "", prop)
        return n

    def done(self):
        MEL.recompile_material(self.mat)
        EAL.save_loaded_asset(self.mat)


# Shared HLSL. Custom nodes cannot declare functions, so helpers live in a local struct.
LIB = """
struct FAsh {
  float H(int3 c) {
    uint n = (uint)c.x * 73856093u ^ (uint)c.y * 19349663u ^ (uint)c.z * 83492791u;
    n = (n ^ (n >> 13)) * 1274126177u; n ^= n >> 16;
    return (n & 0xffff) / 65535.0;
  }
  float N(float2 p) {
    float2 i = floor(p), f = p - i; f = f * f * (3 - 2 * f); int2 c = (int2)i;
    return lerp(lerp(H(int3(c, 7)), H(int3(c + int2(1, 0), 7)), f.x),
                lerp(H(int3(c + int2(0, 1), 7)), H(int3(c + int2(1, 1), 7)), f.x), f.y);
  }
  float Fbm(float2 p) { return N(p) * .5 + N(p * 2.1 + 17) * .27 + N(p * 4.3 + 5) * .15 + N(p * 8.9) * .08; }
} A;
"""

# Position in texels. The odd offset keeps flat faces from sitting exactly on a texel border.
TEXEL = LIB + """
float3 P = lerp(WP, LP * LocalScale, UseLocal);
int3 C = (int3)floor(P / Texel + 0.37);
float Fine = A.H(C), Coarse = A.H((int3)floor(P / (Texel * 5) + 0.37));
// puddles: only on world-space ground that faces up
float Up = saturate((WN.z - 0.9) * 14) * (1 - UseLocal);
float2 Q = floor(P.xy / Texel) * Texel;
float Puddle = Up * step(0.63 - 0.12 * Wet, A.Fbm(Q / 420)) * Puddles * step(0.05, Wet);
"""


def surface():
    g = Graph("M_Pixel")
    pins = dict(WP=g.world_pos(), LP=g.local_pos(), WN=g.node(unreal.MaterialExpressionVertexNormalWS),
                LocalScale=g.vec("LocalScale", 1, 1, 1), UseLocal=g.num("UseLocal", 0), Texel=g.num("Texel", 7),
                Wet=g.num("Wet", 0.4), Puddles=g.num("Puddles", 0))
    g.hlsl(MP.MP_BASE_COLOR, F3, TEXEL + """
float V = 0.62 + 0.4 * Fine + 0.35 * (Coarse - 0.5);
if (Brick > 0) {
  float Row = floor(P.z / Brick + 0.37);
  float2 S = abs(frac(P.xy / (Brick * 2) + frac(Row * 0.5) + 0.37) - 0.5);
  float Joint = (abs(WN.z) < 0.5 || UseLocal > 0.5) ? step(frac(P.z / Brick + 0.37), 0.11) : 0;
  Joint = max(Joint, max(step(0.45, S.x) * step(abs(WN.x), 0.6), step(0.45, S.y) * step(abs(WN.y), 0.6)));
  V *= lerp(1, 0.42, Joint) * (0.8 + 0.4 * A.H(int3((int2)floor(P.xy / (Brick * 2) + frac(Row * 0.5) + 0.37), (int)Row)));
}
float3 Col = Color.rgb * VC.rgb * V;
Col *= lerp(1, 0.62, Wet);
return lerp(Col, float3(0.02, 0.022, 0.02), Puddle);
""", Color=g.vec("Color", 0.3, 0.29, 0.26), VC=g.node(unreal.MaterialExpressionVertexColor), Brick=g.num("Brick", 0), **pins)
    # Wet stone: every texel gets its own gloss, so highlights break up into pixels
    g.hlsl(MP.MP_ROUGHNESS, F1, TEXEL + """
return lerp(lerp(Rough, 0.12 + 0.45 * Fine, Wet), 0.03, Puddle);
""", Rough=g.num("Rough", 0.85), **pins)
    g.hlsl(MP.MP_NORMAL, F3, TEXEL + """
float2 T = float2(Fine, A.H(C + 91)) - 0.5;
return normalize(float3(T * 0.34 * (1 - Puddle), 1));
""", **pins)
    g.done()


def glow():
    g = Graph("M_PixelGlow", shading_model=unreal.MaterialShadingModel.MSM_UNLIT)
    g.hlsl(MP.MP_EMISSIVE_COLOR, F3, LIB + """
float V = A.H((int3)floor(WP / 9 + 0.37) + (int)floor(T * 12));
return Color.rgb * Power * (0.65 + 0.7 * V);
""", Color=g.vec("Color", 1, 0.5, 0.15), Power=g.num("Power", 8), WP=g.world_pos(), T=g.node(unreal.MaterialExpressionTime))
    g.done()


def grass():
    g = Graph("M_PixelGrass", two_sided=True, shading_model=unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
    vc = g.node(unreal.MaterialExpressionVertexColor)  # R: 0 root .. 1 tip, G: random per blade
    rnd = g.node(unreal.MaterialExpressionPerInstanceRandom)
    wp = g.world_pos()
    colour = LIB + """
float K = floor(VC.r * 7) / 7;
float Field = A.Fbm(WP.xy / 2600);
float3 Tip = lerp(float3(0.30, 0.31, 0.10), float3(0.62, 0.49, 0.18), saturate(Field * 1.7 - 0.35 + (VC.g - 0.5) * 0.7));
float3 Col = lerp(float3(0.035, 0.045, 0.018), Tip, K) * (0.7 + 0.5 * R);
"""
    g.hlsl(MP.MP_BASE_COLOR, F3, colour + "return Col;", VC=vc, R=rnd, WP=wp)
    g.hlsl(MP.MP_SUBSURFACE_COLOR, F3, colour + "return Col * 0.6;", VC=vc, R=rnd, WP=wp)
    g.hlsl(MP.MP_ROUGHNESS, F1, "return lerp(0.75, 0.32 + 0.3 * VC.g, Wet);", VC=vc, Wet=g.num("Wet", 0.4))
    g.hlsl(MP.MP_WORLD_POSITION_OFFSET, F3, """
float W = VC.r * VC.r;
float Gust = sin(dot(WP.xy, float2(0.0021, 0.0013)) - T * 2.1) * 0.5 + 0.5;
float2 Off = float2(0.86, 0.5) * (Gust * 34 + sin(T * 6 + VC.g * 40 + WP.x * 0.05) * 6) * Wind;
float2 D = WP.xy - Player.xy;
float Near = saturate(1 - length(D) / 130) * step(abs(WP.z - Player.z), 260);
Off += normalize(D + 0.01) * Near * 70;
return float3(Off, -Near * 45 - length(Off) * 0.25) * W;
""", VC=vc, WP=wp, T=g.node(unreal.MaterialExpressionTime), Wind=g.num("Wind", 1), Player=g.vec("Player", 0, 0, -99999))
    g.done()


def water():
    g = Graph("M_PixelWater")
    g.hlsl(MP.MP_BASE_COLOR, F3, "return Color.rgb;", Color=g.vec("Color", 0.012, 0.018, 0.016))
    g.hlsl(MP.MP_ROUGHNESS, F1, "return R;", R=g.num("Rough", 0.03))
    g.hlsl(MP.MP_NORMAL, F3, LIB + """
float2 Q = floor(WP.xy / 14) * 14;
float2 S = float2(A.Fbm(Q / 210 + T * 0.22), A.Fbm(Q / 190 - T * 0.17 + 40)) - 0.5;
return normalize(float3(S * (0.1 + 0.25 * Wind), 1));
""", WP=g.world_pos(), T=g.node(unreal.MaterialExpressionTime), Wind=g.num("Wind", 0.4))
    g.done()


def sky():
    g = Graph("M_PixelSky", usage=False, two_sided=True, shading_model=unreal.MaterialShadingModel.MSM_UNLIT, is_sky=True)
    g.hlsl(MP.MP_EMISSIVE_COLOR, F3, LIB + """
float3 D = -V;
float2 P = D.xy / (max(D.z, 0) + 0.22);
float C = A.Fbm(P * 2.2 + T * 0.006) * 0.7 + A.Fbm(P * 6.5 - T * 0.011) * 0.3;
C = floor(saturate((C - 0.28) * 2.3) * 7) / 7;                       // hard-edged painted blotches
float3 Calm = lerp(float3(0.36, 0.36, 0.25), float3(0.86, 0.72, 0.44), C);
float3 Dark = lerp(float3(0.020, 0.024, 0.030), float3(0.13, 0.13, 0.12), C);
float3 Horizon = lerp(float3(0.62, 0.55, 0.36), float3(0.09, 0.09, 0.08), Storm);
float3 Col = lerp(lerp(Calm, Dark, Storm), Horizon, saturate(1 - D.z * 3.2) * 0.85);
Col += Flash * float3(0.75, 0.85, 1.25) * (0.25 + C * C) * 3;       // clouds lit from inside
return Col * Bright;
""", V=g.node(unreal.MaterialExpressionCameraVectorWS), T=g.node(unreal.MaterialExpressionTime),
           Storm=g.num("Storm", 0), Flash=g.num("Flash", 0), Bright=g.num("Bright", 1))
    g.done()


def post():
    loc = getattr(unreal.BlendableLocation, "BL_SCENE_COLOR_AFTER_TONEMAPPING", None) \
        or getattr(unreal.BlendableLocation, "BL_AFTER_TONEMAPPING")
    g = Graph("M_PixelPost", usage=False, material_domain=unreal.MaterialDomain.MD_POST_PROCESS, blendable_location=loc)
    scene = g.node(unreal.MaterialExpressionSceneTexture, scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    # Limited palette with an ordered 4x4 dither, like an old 15-bit frame buffer
    g.hlsl(MP.MP_EMISSIVE_COLOR, F3, """
const float B[16] = {0,8,2,10, 12,4,14,6, 3,11,1,9, 15,7,13,5};
uint2 Px = (uint2)Parameters.SvPosition.xy & 3;
float Dither = (B[Px.y * 4 + Px.x] + 0.5) / 16 - 0.5;
float3 C = saturate(Scene.rgb);
return saturate(floor(C * Levels + 0.5 + Dither * Amount) / Levels);
""", Scene=(scene, "Color"), Levels=g.num("Levels", 26), Amount=g.num("Dither", 0.9))
    g.done()


ALL = {"M_Pixel": surface, "M_PixelGlow": glow, "M_PixelGrass": grass, "M_PixelWater": water,
       "M_PixelSky": sky, "M_PixelPost": post}


def build(force=False):
    todo = [n for n in ALL if force or not EAL.does_asset_exist(f"{ROOT}/{n}")]
    for name in todo:
        try:
            ALL[name]()
            unreal.log(f"[Ash] material {name} built")
        except Exception as err:  # one broken material must not block the others
            unreal.log_error(f"[Ash] material {name} failed: {err}")
