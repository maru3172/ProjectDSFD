cd "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01"
if tasklist | grep -qiE "UnrealEditor|UnrealBuildTool"; then echo "editor running, stop"; exit 1; fi
E="$(bash "/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Saved/LadderScripts/ue-cmd.sh")"; W=$(cygpath -w "$PWD/ProjectDFSD.uproject")
SHUTTER_LAYOUT_APPLY=1 "$E" "$W" -run=pythonscript -script="$(cygpath -w "$PWD/Tools/PlaceFireShutterLayout.py")" -unattended -nopause -nosplash -abslog="$(cygpath -w "$PWD/Saved/Logs/Place10.log")" > /dev/null 2>&1; echo "place exit $?"
tr -d '\000' < Saved/Logs/Place10.log | grep -aE "ShutterLayout\] done|Traceback" | cut -c30-120
"$E" "$W" -run=pythonscript -script="$(cygpath -w "$PWD/Tools/RebuildMatchNavigation.py")" -unattended -nopause -nosplash -abslog="$(cygpath -w "$PWD/Saved/Logs/Nav10.log")" > /dev/null 2>&1; echo "nav exit $?"
tr -d '\000' < Saved/Logs/Nav10.log | grep -a "\[NavRebuild\]" | sed 's/.*\[NavRebuild\]/[NavRebuild]/'
"$E" "$W" -run=pythonscript -script="C:\Users\maru3\AppData\Local\Temp\claude\a9a05ff392e8d1ca\74a4e6fe-6a85-4554-bd78-277423f3237c\scratchpad\lampcheck2.py" -unattended -nopause -nosplash -abslog="C:\Users\maru3\AppData\Local\Temp\claude\a9a05ff392e8d1ca\74a4e6fe-6a85-4554-bd78-277423f3237c\scratchpad\lc3.log" > /dev/null 2>&1
tr -d '\000' < "C:/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad/lc3.log" | grep -aE "\[LC2\]|Traceback|Could not load" | grep -av LogInit | sed 's/.*\[LC2\] //'
L="C:/Users/maru3/AppData/Local/Temp/claude/a9a05ff392e8d1ca/74a4e6fe-6a85-4554-bd78-277423f3237c/scratchpad/shut10.log"; "$E" "$W" -ExecCmds="Automation RunTests ProjectProject01.Editor.ShutterLayoutOnMaps+ProjectProject01.Editor.MatchMapLook+ProjectProject01.Editor.ProductionMapLayout+ProjectProject01.ShutterLayout+ProjectProject01.Lighting; Quit" -unattended -nopause -nosplash -RenderOffscreen -abslog="$(cygpath -w "$L")" > /dev/null 2>&1
tr -d '\000' < "$L" > "$L.txt"; echo "tests success $(grep -ac 'Test Completed. Result={Success}' "$L.txt") fail $(grep -a 'Test Completed. Result=' "$L.txt" | grep -avc 'Result={Success}')"
