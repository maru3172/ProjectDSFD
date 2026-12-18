#!/bin/bash
# Prints the UnrealEditor-Cmd.exe of the engine named in ProjectDFSD.uproject (EngineAssociation), so an engine upgrade only
# changes the .uproject. UE_ROOT overrides the engine folder (default: the Epic launcher folder for that version).
. "$(dirname "$0")/Common.sh"
V=$(sed -n 's/.*"EngineAssociation": *"\([^"]*\)".*/\1/p' "$ROOT/ProjectDFSD.uproject")
echo "${UE_ROOT:-/c/Program Files/Epic Games/UE_$V}/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
