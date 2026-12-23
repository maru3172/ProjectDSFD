import unreal

for name in (
    "ShutterGeneratorTestLevel",
    "TwoStageMannequinAITestLevel",
    "TwoStageMannequinAITestLevelMannequinCountUp",
):
    path = f"/Game/MyProject/Level/{name}"
    world = unreal.EditorLoadingAndSavingUtils.load_map(path)
    if not world:
        raise RuntimeError(f"Could not load {path}")
    actors = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
    navmeshes = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.RecastNavMesh)
    generators = [a for a in actors if "ShutterAreaGenerator" in a.get_class().get_name()]
    print(f"SEEDED_NAV_MAP path={path} generators={len(generators)} meshes={len(navmeshes)}")
    for navmesh in navmeshes:
        mode = navmesh.get_editor_property("runtime_generation")
        print(f"SEEDED_NAV_ACTOR name={navmesh.get_name()} mode={mode}")