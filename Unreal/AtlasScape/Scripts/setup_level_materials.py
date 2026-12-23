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
mel.connect_material_property(t, "RGB", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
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
