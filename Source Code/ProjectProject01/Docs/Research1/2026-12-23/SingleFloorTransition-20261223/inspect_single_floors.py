import os
import json
import unreal

maps = [
    "LevelTest01", "LevelTest02", "SinglePlayerIntro", "CombinedAILevel",
    "ShutterGeneratorTestLevel", "TwoStageMannequinAITestLevel",
    "TwoStageMannequinAITestLevelMannequinCountUp",
]
results = []
for name in maps:
    report = {"map": name, "starts": [], "exits": [], "transitions": [],
              "mannequins": 0, "partners": 0}
    package = f"/Game/MyProject/Level/{name}"
    if not unreal.EditorAssetLibrary.does_asset_exist(package):
        report["missing"] = True
        results.append(report)
        continue
    world = unreal.EditorLoadingAndSavingUtils.load_map(package)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
    for actor in actors:
        if not unreal.SystemLibrary.is_valid(actor):
            continue
        cls = actor.get_class().get_name()
        if isinstance(actor, unreal.PlayerStart):
            report["starts"].append({"label": actor.get_actor_label(), "z_cm": actor.get_actor_location().z})
        if isinstance(actor, unreal.ProjectProject01LevelTransitionTrigger):
            target = actor.get_editor_property("destination_level")
            report["transitions"].append({
                "label": actor.get_actor_label(),
                "destination": str(target),
                "z_cm": actor.get_actor_location().z,
            })
        if actor.actor_has_tag("ProjectProject01Escape"):
            report["exits"].append({"label": actor.get_actor_label(), "z_cm": actor.get_actor_location().z})
        if isinstance(actor, unreal.MannequinAICharacter):
            report["mannequins"] += 1
        if isinstance(actor, unreal.HelperRearGuardCharacter):
            report["partners"] += 1
    results.append(report)
    unreal.log("[FloorProbe] " + json.dumps(report, ensure_ascii=False))
with open(os.path.join(os.path.dirname(__file__), "map-transition-audit.json"), "w", encoding="utf-8") as data:
    json.dump(results, data, indent=2, ensure_ascii=False)
unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")
