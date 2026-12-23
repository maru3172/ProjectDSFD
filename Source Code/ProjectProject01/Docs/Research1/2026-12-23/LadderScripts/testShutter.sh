cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor or UBT running, stop"; exit 1; fi
pwsh -NoProfile -File Tools/BuildGuard/SafeBuild.ps1 2>&1 | grep -E "종료 코드|바뀐|error" ; [ ${PIPESTATUS[0]} -eq 0 ] || { echo BUILD FAILED; exit 1; }
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
log=Saved/Logs/ShutterModelTests.log
"$E" "$W" -ExecCmds="Automation RunTests ProjectProject01.ShutterLayout+ProjectProject01.Editor.ShutterLayoutOnMaps+ProjectProject01.Editor.ProductionMapLayout+ProjectProject01.CaseRecords.ShutterAuthorityAndLegacy+ProjectProject01.Multiplayer+ProjectProject01.Bots.AdaptivePolicy; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$PWD/$log")" > /dev/null 2>&1
tr -d '\000' < $log | grep -aE "Result=\{" | sed -E 's/.*Result=\{([A-Za-z]+)\} Name=\{([^}]*)\}.*/\1 \2/' | sort | uniq -c | awk '{print $2}' | sort | uniq -c
tr -d '\000' < $log | grep -aE "Result=\{(Fail|Error)" | cut -c1-250
