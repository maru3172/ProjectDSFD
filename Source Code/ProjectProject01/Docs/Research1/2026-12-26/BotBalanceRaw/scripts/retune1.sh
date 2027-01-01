#!/bin/bash
# 12-18 balance retune 1 (apply after S4/S5 are measured, before the build). Cell knobs only (BalanceMainKnobs.md).
F="/c/DSFD/ProjectDSFD/Source Code/ProjectProject01/Source/ProjectProject01/Public/ProjectAdaptiveBotPolicy.h"
set -e
grep -q 'M2\[\]={.05f,.1f,.36f,.42f,.62f},M1\[\]={.015f,.2f,.29f,.34f,.57f};' "$F"
sed -i 's/static constexpr float M2\[\]={.05f,.1f,.36f,.42f,.62f},M1\[\]={.015f,.2f,.29f,.34f,.57f};/static constexpr float M2[]={.056f,.1f,.36f,.42f,.62f},M1[]={.028f,.15f,.26f,.34f,.57f};/' "$F"
sed -i 's|^        // M1\[3\] .4 -> .34 (2026-12-10, P4 21.7%|        // 2026-12-18 retune (120-game verdicts vs single targets M/P 80/65/50/35/20): M2[0] .05 -> .056 (M1 84.2% vs 80: .01 moved M1\n        // about 6.7 points on 12-10), M1[0] .015 -> .028 (P1 85.0% vs 80: about 4 points per .01 at level 1), M1[1] .2 -> .15 (P2 53.3%\n        // vs 65: the solo parked bodies are already at 9, skill is the knob left; about 2.5 points per .01 between levels 1 and 4),\n        // M1[2] .29 -> .26 (P3 44.2% vs 50, same slope). Condition ranges still rise (checked by hand, unit test checks too).\n        // M1[3] .4 -> .34 (2026-12-10, P4 21.7%|' "$F"
grep -q 'P\[\]={9,9,9,9,6},E\[\]={9,7,5,5,4};' "$F"
sed -i 's/static constexpr int P\[\]={9,9,9,9,6},E\[\]={9,7,5,5,4};/static constexpr int P[]={9,9,9,9,6},E[]={9,7,6,5,4};/' "$F"
sed -i 's|^// the error), so P\[4\] 4->6 and E\[4\] 3->4 (2nd try; 11-22: +2 normal and +1 endgame body moved M5 about +10%p).|&\n// E[2] 5->6 (2026-12-18, M3 42.5% of 120 games vs 50: about +5 points per body; one body keeps the table strictly falling).|' "$F"
grep -q 'F\[\]={3.f,3.f,1.f,1.f,1.f};' "$F"
sed -i 's/static constexpr float F\[\]={3.f,3.f,1.f,1.f,1.f};return std::max(.25f,.6f\*D.Reaction)/static constexpr float F[]={4.f,3.f,1.f,1.f,1.f};return std::max(.25f,.6f*D.Reaction)/' "$F"
sed -i 's|^// level 1.s value). Cell tier: survivor bot team, level 2 only.|&\n// Level 1 3x -> 4x (2026-12-18, S1 86.7% of 120 games vs 90, 3.3 points short: level 2 1x -> 2x moved S2 about +7, a third more\n// fumbling time at level 1 is aimed at about +3). Cell tier: survivor bot team, level 1 only.|' "$F"
grep -c "2026-12-18" "$F"
# S4 and S5 (measured 12-18 14:48 / 15:33)
grep -q 'F\[TeamCount\]\[5\]={{.1f,.25f,.2f,.85f,.9f},' "$F"
sed -i 's/static constexpr float F\[TeamCount\]\[5\]={{.1f,.25f,.2f,.85f,.9f},/static constexpr float F[TeamCount][5]={{.1f,.25f,.2f,.65f,1.f},/' "$F"
sed -i 's|^// -11 to -16 needs +.5 to +.75; .85 is the highest value below level 5.s .9 that keeps the table rising).|&\n// Level 4 .85 -> .65 (2026-12-18, S4 38.3% of 120 games vs 45: .3 -> .85 moved S4 60.8 -> 38.3%, about 4 points per .1 on this code,\n// so -.2 aims at about +6.7 to +8). Level 5 .9 -> 1 (S5 38.3% vs 30: every exit known from the start; part of the S5 change below).|' "$F"
grep -q 'static constexpr float V\[\]={1.f,1.f,1.f,1.f,1.f};return D.Team==BotTeam::Survivor' "$F"
sed -i 's/static constexpr float V\[\]={1.f,1.f,1.f,1.f,1.f};return D.Team==BotTeam::Survivor/static constexpr float V[]={1.f,1.f,1.f,1.f,1.03f};return D.Team==BotTeam::Survivor/' "$F"
sed -i 's|^// removed: bots rarely track more than 2 bodies anyway, so a cap of 2 changed nothing - S4 38.3% vs 36.7%.)|&\n// V[4] 1 -> 1.03 (2026-12-18, S5 38.3% of 120 games vs 30, -8.3 needed: S5 has no proven knob yet - skill is at its cap and six behaviour\n// tweaks did not move it - so this first use pairs a small speed step with MapFamiliarity level 5 .9 -> 1; each is aimed at about -3 to -5).|' "$F"
grep -c "2026-12-18" "$F"
