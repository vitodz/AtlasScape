import unreal
at = unreal.AssetToolsHelpers.get_asset_tools()
mel = unreal.MaterialEditingLibrary
eal = unreal.EditorAssetLibrary

def make_mat(name):
    path = "/Game/AtlasScape/" + name
    if eal.does_asset_exist(path):
        eal.delete_asset(path)
    return at.create_asset(name, "/Game/AtlasScape", unreal.Material, unreal.MaterialFactoryNew())

m = make_mat("M_AtlasTerrain")
m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
t = mel.create_material_expression(m, unreal.MaterialExpressionTextureSampleParameter2D, -400, 0)
t.set_editor_property("parameter_name", "BaseMap")
t.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture"))
# Area that shines (set by AAtlasGroundTile::SetShine): a wave leaves the site, bright border, lighter inside.
def param(kind, name, y):
    e = mel.create_material_expression(m, kind, -700, y)
    e.set_editor_property("parameter_name", name)
    return e
shine = mel.create_material_expression(m, unreal.MaterialExpressionCustom, -200, 0)
shine.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
shine.set_editor_property("description", "Shine")
inputs = ["Base", "UV", "Tile", "Grid", "Height", "From", "Light", "Map"]
slots = []
for n in inputs:
    slot = unreal.CustomInput()
    slot.set_editor_property("input_name", n)
    slots.append(slot)
shine.set_editor_property("inputs", slots)
shine.set_editor_property("code", """
float2 P = float2(Tile.x + UV.x * Tile.z, Tile.y + (1 - UV.y) * Tile.z);   // metres east, north
float2 U = float2((P.x - Grid.x) / max(Grid.z, 1), (Grid.y - P.y) / max(Height, 1));
float M = Texture2DSample(Map, MapSampler, U).r;
float W = max((abs(ddx(M)) + abs(ddy(M))) * 3.5, 0.05);
if (Light <= 0 || any(U < 0) || any(U >= 1)) return Base;
float Seen = Light * (1 - smoothstep(From.z - 250, From.z, distance(P, From.xy)));
float Inside = smoothstep(0.5 - W, 0.5 + W, M), Rim = 1 - smoothstep(0, W, abs(M - 0.5));
float Halo = Inside * (1 - smoothstep(0.5, 0.95, M));
return lerp(Base * (1 + 0.28 * Seen * Inside), float3(1.5, 1.5, 1.5), Seen * max(Rim, max(Halo * 0.4, Inside * 0.03)));
""")
tex = param(unreal.MaterialExpressionTextureObjectParameter, "ShineMap", 700)
tex.set_editor_property("texture", unreal.load_asset("/Engine/EngineResources/DefaultTexture.DefaultTexture"))
uv = mel.create_material_expression(m, unreal.MaterialExpressionTextureCoordinate, -700, 100)
links = [(t, "RGB", "Base"), (uv, "", "UV"), (tex, "", "Map"),
         (param(unreal.MaterialExpressionVectorParameter, "ShineTile", 200), "", "Tile"),
         (param(unreal.MaterialExpressionVectorParameter, "ShineGrid", 300), "", "Grid"),
         (param(unreal.MaterialExpressionScalarParameter, "ShineHeight", 400), "", "Height"),
         (param(unreal.MaterialExpressionVectorParameter, "ShineFrom", 500), "", "From"),
         (param(unreal.MaterialExpressionScalarParameter, "ShineLight", 600), "", "Light")]
for source, output, name in links:
    if not mel.connect_material_expressions(source, output, shine, name):
        raise RuntimeError("cannot connect " + name)
mel.connect_material_property(shine, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
mel.recompile_material(m); eal.save_loaded_asset(m)

b = make_mat("M_AtlasBuilding")
c = mel.create_material_expression(b, unreal.MaterialExpressionVectorParameter, -400, 0)
c.set_editor_property("parameter_name", "Color")
c.set_editor_property("default_value", unreal.LinearColor(0.6, 0.6, 0.6, 1))
mel.connect_material_property(c, "", unreal.MaterialProperty.MP_BASE_COLOR)
r = mel.create_material_expression(b, unreal.MaterialExpressionConstant, -400, 200)
r.set_editor_property("r", 0.9)
mel.connect_material_property(r, "", unreal.MaterialProperty.MP_ROUGHNESS)
mel.recompile_material(b); eal.save_loaded_asset(b)

les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
if not eal.does_asset_exist("/Game/Maps/Main"):
    les.new_level("/Game/Maps/Main")
    les.save_current_level()
unreal.log("ATLAS_SETUP_OK")
