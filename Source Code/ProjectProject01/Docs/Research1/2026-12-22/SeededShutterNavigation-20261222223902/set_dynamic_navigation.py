import os
import unreal

for name in os.environ["PROJECTDSFD_SEEDED_NAV_MAPS"].split(","):
    path = f"/Game/MyProject/Level/{name}"
    world = unreal.EditorLoadingAndSavingUtils.load_map(path)
    if not world:
        raise RuntimeError(f"Could not load {path}")
    meshes = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.RecastNavMesh)
    if len(meshes) != 1:
        raise RuntimeError(f"Expected one RecastNavMesh in {path}, got {len(meshes)}")
    navmesh = meshes[0]
    before = navmesh.get_editor_property("runtime_generation")
    if before != unreal.RuntimeGenerationType.STATIC:
        raise RuntimeError(f"Expected static generation in {path}, got {before}")
    navmesh.set_editor_property("runtime_generation", unreal.RuntimeGenerationType.DYNAMIC)
    saved = unreal.EditorLoadingAndSavingUtils.save_map(world, path)
    if not saved:
        raise RuntimeError(f"Could not save {path}")
    print(f"SEEDED_NAV_SAVED path={path} before={before} after={navmesh.get_editor_property('runtime_generation')}")