// 12-25 F4 retune: one knob per cell (values and reasons fixed in the work log before measuring, 78711434).
// usage: node f4_patch.js <ProjectAdaptiveBotPolicy.h>
const fs = require('fs'); const f = process.argv[2];
let s = fs.readFileSync(f, 'utf8'); const nl = s.includes('\r\n') ? '\r\n' : '\n'; s = s.replace(/\r\n/g, '\n');
const once = (a, b, tag) => { const n = s.split(a).length - 1; if (n !== 1) throw new Error(`${tag}: x${n}`); s = s.replace(a, b); };

once('    static constexpr float W[TeamCount][5]={{.02f,.35f,.65f,.9f,.97f},',
`    // 2026-12-25 F4: survivor bot row levels 1-3 .02/.35/.65 -> .15/.55/.82 (S1-S3 98.3/96.7/75.0% vs 90/75/60). 96% of S1 and 74%
    // of S2 catches came in an undisciplined moment: no stare, so the chasing bodies are never frozen. S2 -> S3 moved about -7 per .1
    // at most (skill moved too), so +.13 / +.2 / +.17; each stays below the next level. Survivor row only (S line).
    static constexpr float W[TeamCount][5]={{.15f,.55f,.82f,.9f,.97f},`, 'watch discipline');
once('inline int ParkedBodies(const Difficulty& D,bool Endgame){static constexpr int P[]={9,9,8,7,5},E[]={9,7,5,3,3};',
`// 2026-12-25 F4: E[2] 5 -> 6 (M3 44.2% vs 50; 4 -> 5 moved +2.5 over 120 games, +8.3 over the first 60), P[4] 5 -> 4 (M5 31.7% vs 20;
// 6 -> 5 moved -8.3). Still non-increasing with level.
inline int ParkedBodies(const Difficulty& D,bool Endgame){static constexpr int P[]={9,9,8,7,4},E[]={9,7,6,3,3};`, 'two-person bodies');
fs.writeFileSync(f, s.replace(/\n/g, nl)); console.log('F4 values written');
