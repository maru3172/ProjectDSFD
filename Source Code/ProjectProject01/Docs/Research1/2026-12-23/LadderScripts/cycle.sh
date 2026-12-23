# usage: cycle.sh <logdir> <config...> : build, unit test, then 30 runs per config
cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 2>&1 | grep -E "종료 코드|바뀐" ; [ ${PIPESTATUS[0]} -eq 0 ] || { echo BUILD FAILED; exit 1; }
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
"$E" "$W" -ExecCmds="Automation RunTests ProjectProject01.Bots.AdaptivePolicy; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/Saved/Logs/Ladder-Unit-cycle.log")" >/dev/null 2>&1
tr -d '\000' < Saved/Logs/Ladder-Unit-cycle.log | grep -aoE "Result=\{[A-Za-z]+\} Name=\{AdaptivePolicy\}|Expected '[^']*'"
tr -d '\000' < Saved/Logs/Ladder-Unit-cycle.log | grep -aq "Result={Success} Name={AdaptivePolicy}" || { echo UNIT FAILED; exit 1; }
bash "$(dirname "$0")/ladderOne.sh" "$@"
