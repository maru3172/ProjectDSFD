#!/bin/bash
# Prints the UnrealEditor-Cmd.exe of the engine named in ProjectDFSD.uproject (EngineAssociation), in the launcher's
# default folder. The measurement scripts call this instead of a fixed UE_<version> path (2026-12-12, UE 5.8 -> 5.9), so
# an engine upgrade only changes the .uproject. PROJ: another worktree's project folder (same as job2.sh / ladderPar.sh).
P="${PROJ:-/c/DSFD/ProjectDSFD/Source Code/ProjectProject01}"
V=$(sed -n 's/.*"EngineAssociation": *"\([^"]*\)".*/\1/p' "$P/ProjectDFSD.uproject")
echo "/c/Program Files/Epic Games/UE_$V/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
