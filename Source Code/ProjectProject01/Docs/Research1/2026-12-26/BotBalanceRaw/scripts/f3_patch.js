// 12-24 F3 retune: one knob per cell (values and reasons fixed in the work log before measuring, 55fa33aa).
// usage: node f3_patch.js <ProjectAdaptiveBotPolicy.h>
const fs = require('fs'); const f = process.argv[2];
let s = fs.readFileSync(f, 'utf8'); const nl = s.includes('\r\n') ? '\r\n' : '\n'; s = s.replace(/\r\n/g, '\n');
const once = (a, b, tag) => { const n = s.split(a).length - 1; if (n !== 1) throw new Error(`${tag}: x${n}`); s = s.replace(a, b); };

once('        static constexpr float S[]={0.f,.038f,.35f,.8f,1.f},H[]={0.f,.03f,.15f,.8f,1.f};',
`        // 2026-12-24 F3 (one knob per cell): S[1] .038 -> .25, S[2] .35 -> .6 (S2 91.7% / S3 75.0% vs 75 / 60). F2 moved S3 -17.5 for
        // +.305 skill (with familiarity and exit notice), so about -8 per .15 on the new conditions: +.21 aims at -12 to -17, +.25 at -15.
        static constexpr float S[]={0.f,.25f,.6f,.8f,1.f},H[]={0.f,.03f,.15f,.8f,1.f};`, 'survivor skill');
once('        static constexpr float M2[]={.056f,.1f,.36f,.42f,.62f},M1[]={0.f,.08f,.26f,.34f,.57f};',
`        // 2026-12-24 F3: M2[1] .1 -> .14 with the level-2 endgame body back at 7 (the F1 state, 70.0% over 120 games, vs 65): no slope on the
        // new conditions; F2 showed continuous knobs move a half to a fifth of the old slopes, so .04 for about -5.
        static constexpr float M2[]={.056f,.14f,.36f,.42f,.62f},M1[]={0.f,.08f,.26f,.34f,.57f};`, 'mannequin skill');
once('    static constexpr float F[TeamCount][5]={{.1f,.45f,.55f,.8f,.95f},',
`    // 2026-12-24 F3: survivor bot level 1 .1 -> .35 (S1 100% vs 90; shutter delay did not move S1, half the old .1 = 2-4 points slope).
    static constexpr float F[TeamCount][5]={{.35f,.45f,.55f,.8f,.95f},`, 'familiarity');
once('inline int ParkedBodies(const Difficulty& D,bool Endgame){static constexpr int P[]={9,9,8,7,6},E[]={9,6,4,3,3};',
`// 2026-12-24 F3: E[1] 6 -> 7 (M2 48.3% vs 65, back to the F1 body; skill above does the rest), E[2] 4 -> 5 (M3 41.7% vs 50: F2 moved
// M3 -22.5 for three bodies, about 7.5 each), P[4] 6 -> 5 (M5 40.0% vs 20: E[4] cannot rise above E[3] = 3, and one body is 7.5-21.7).
inline int ParkedBodies(const Difficulty& D,bool Endgame){static constexpr int P[]={9,9,8,7,5},E[]={9,7,5,3,3};`, 'two-person bodies');
once('inline float SoloEndgameScale(const Difficulty& D,bool SoloHuman){static constexpr float S[]={0,0,0,1,1};',
`// 2026-12-24 F3: level 4 1 -> .5 (P4 21.7% vs 35). The helper is caught in most P4 games, so the endgame push runs for most of the match;
// levels 1-3 have none. Size unknown, so half.
inline float SoloEndgameScale(const Difficulty& D,bool SoloHuman){static constexpr float S[]={0,0,0,.5f,1};`, 'solo endgame');
fs.writeFileSync(f, s.replace(/\n/g, nl)); console.log('F3 values written');
