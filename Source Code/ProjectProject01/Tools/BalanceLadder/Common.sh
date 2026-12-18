#!/bin/bash
# Shared paths for the balance-ladder tools. Source it: . "$(dirname "$0")/Common.sh"
# ROOT  : the Unreal project folder (the one with ProjectDFSD.uproject). Default: two folders above this script.
#         Set PROJ to measure another worktree's build.
# STATE : job outputs, verdict files, queue.log, confirm-<cell>.id (git-ignored). Default Saved/LadderScripts, the folder
#         the measurements have used since 2026-11 (existing name kept so old results stay where they are).
# LOGS  : one folder per measurement ID under Saved/Logs (e.g. Saved/Logs/T4M1, Saved/Logs/T4M1b).
TOOLS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="${PROJ:-$(cd "$TOOLS/../.." && pwd)}"
STATE="${LADDER_STATE:-$ROOT/Saved/LadderScripts}"
LOGS="${LOGS:-$ROOT/Saved/Logs}"
mkdir -p "$STATE" "$LOGS"
# gh: from PATH, else the default Windows install.
GH="$(command -v gh 2>/dev/null || echo "/c/Program Files/GitHub CLI/gh.exe")"
