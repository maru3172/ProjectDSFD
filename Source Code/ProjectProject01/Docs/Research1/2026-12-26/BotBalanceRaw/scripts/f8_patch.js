// 12-25 F8: drop the F6 "hear while watching" block (rule: F7 S3 78.3% > 68.3%) and extend the bump guard to the survivor bot team.
// usage: node f8_patch.js <ProjectMatchBots.cpp>
const fs = require('fs'); const f = process.argv[2];
let s = fs.readFileSync(f, 'utf8'); const crlf = s.includes('\r\n'); s = s.replace(/\r\n/g, '\n');
const once = (a, b, tag) => { const n = s.split(a).length - 1; if (n !== 1) throw new Error(`${tag}: x${n}`); s = s.replace(a, b); };
// 1) the hearing block: from its comment to the end of the else-if body
const start = s.indexOf('    // 2026-12-25 F6, S line only (survivor bot team): footsteps behind a held stare.');
const elseAt = s.indexOf('    else if(Level.Team==BotTeam::Survivor&&B.Visible&&Now>=B.HearAt)', start);
if (start < 0 || elseAt < 0) throw new Error('hearing block not found');
const end = s.indexOf('\n    }\n', elseAt); // closing brace of the else-if body (4-space indent)
if (end < 0) throw new Error('hearing block end');
const block = s.slice(start, end + '\n    }\n'.length);
if (!/Known->Position=Heard;Known->At=Now;/.test(block) || (block.match(/\n    }\n/g) || []).length !== 1) throw new Error('unexpected block shape');
s = s.slice(0, start) + s.slice(end + '\n    }\n'.length);
// 2) bump guard for the survivor bot team as well
once('    // 2026-12-25 F6, P line only (reference stand-in): bump guard.',
  '    // 2026-12-25 F6, P line (reference stand-in), and F8 S line (survivor bot team): bump guard. In S3 15% of catches were the bot\n    // walking into the frozen body it was watching (F7 logs).', 'guard comment');
once('    const bool BumpGuard=Level.Team==BotTeam::ReferenceSurvivorSolo;',
  '    const bool BumpGuard=Level.Team==BotTeam::ReferenceSurvivorSolo||Level.Team==BotTeam::Survivor;', 'guard teams');
fs.writeFileSync(f, crlf ? s.replace(/\n/g, '\r\n') : s); console.log('F8 written');
