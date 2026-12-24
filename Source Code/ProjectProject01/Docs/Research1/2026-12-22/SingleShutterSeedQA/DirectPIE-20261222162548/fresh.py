import time
import unreal

editor = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
state = {"session": 0, "phase": "idle", "at": time.monotonic(), "start": time.monotonic(), "handle": None}
if not editor.load_level("/Game/MyProject/Level/ShutterGeneratorTestLevel"):
    raise RuntimeError("Could not load ShutterGeneratorTestLevel")

def start_session():
    settings = editor.get_play_settings()
    settings.set_editor_property("play_net_mode", unreal.PlayNetMode.PIE_STANDALONE)
    settings.set_editor_property("play_number_of_clients", 1)
    settings.set_editor_property("launch_separate_server", False)
    settings.set_editor_property("run_under_one_process", True)
    state["session"] += 1
    state["phase"] = "starting"
    state["at"] = time.monotonic()
    unreal.log("[ShutterSeedPIE] starting fresh session {}".format(state["session"]))
    editor.editor_request_begin_play_with_settings(settings)

def tick(_):
    try:
        now = time.monotonic()
        if now - state["start"] > 100.0:
            raise RuntimeError("PIE instrumentation timed out")
        if state["phase"] == "idle" and now - state["at"] > 0.5:
            if state["session"] == 2:
                unreal.log("[ShutterSeedPIE] both fresh PIE sessions completed")
                unreal.unregister_slate_post_tick_callback(state["handle"])
                unreal.SystemLibrary.quit_editor()
            else:
                start_session()
        elif state["phase"] == "starting" and editor.is_in_play_in_editor():
            state["phase"] = "playing"
            state["at"] = now
        elif state["phase"] == "playing" and now - state["at"] > 3.0:
            editor.editor_request_end_play()
            state["phase"] = "stopping"
        elif state["phase"] == "stopping" and not editor.is_in_play_in_editor():
            state["phase"] = "idle"
            state["at"] = now
    except Exception as exc:
        unreal.log_error("[ShutterSeedPIE] " + repr(exc))
        unreal.unregister_slate_post_tick_callback(state["handle"])
        if editor.is_in_play_in_editor():
            editor.editor_request_end_play()
        unreal.SystemLibrary.quit_editor()

state["handle"] = unreal.register_slate_post_tick_callback(tick)
