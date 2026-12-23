import unreal
les = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
les.load_level("/Game/Maps/Main")
actors = eas.get_all_level_actors()
def has(cls): return any(isinstance(a, cls) for a in actors)
tp = unreal.load_class(None, "/Script/AtlasScapeRuntime.AtlasTilePack")
if not any(a.get_class() == tp for a in actors):
    a = eas.spawn_actor_from_class(tp, unreal.Vector(0, 0, 0)); a.set_actor_label("AtlasTilePack")
if not has(unreal.DirectionalLight):
    s = eas.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 100000), unreal.Rotator(0, -50, 35))
    s.set_actor_label("Sun")
    lc = s.get_component_by_class(unreal.DirectionalLightComponent)
    lc.set_editor_property('forward_shading_priority', 1)  # Sun wins over FillLight
    lc.set_editor_property("intensity", 8.0); lc.set_editor_property("atmosphere_sun_light", True)
    lc.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    f = eas.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 100000), unreal.Rotator(0, -30, -145))
    f.set_actor_label("FillLight")
    fc = f.get_component_by_class(unreal.DirectionalLightComponent)
    fc.set_editor_property("intensity", 2.5); fc.set_editor_property("atmosphere_sun_light", False)
    fc.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
if not has(unreal.SkyAtmosphere):
    eas.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0)).set_actor_label("SkyAtmosphere")
if not has(unreal.SkyLight):
    sl = eas.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 0)); sl.set_actor_label("SkyLight")
    c = sl.get_component_by_class(unreal.SkyLightComponent)
    c.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE); c.set_editor_property("real_time_capture", True)
les.save_current_level()
unreal.log("ATLAS_PLACE_OK")
