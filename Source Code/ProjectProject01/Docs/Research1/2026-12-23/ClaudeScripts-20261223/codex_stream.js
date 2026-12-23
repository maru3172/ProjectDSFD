// Stream a big Codex session file; keep user requests and the last assistant reply per task after a UTC start time.
const fs = require('fs'), readline = require('readline');
const [file, since, outFile] = process.argv.slice(2); const out = fs.createWriteStream(outFile, { flags: 'a' });
const rl = readline.createInterface({ input: fs.createReadStream(file, { encoding: 'utf8', highWaterMark: 1 << 20 }), crlfDelay: Infinity });
let last = '', nU = 0, nA = 0; out.write(`\n##### ${file}\n`);
rl.on('line', l => {
  const ts = l.slice(14, 30); if (!l.startsWith('{"timestamp":"') || ts < since) return;
  if (!(l.includes('"role":"user"') || l.includes('"role":"assistant"') || l.includes('"task_complete"') || l.includes('"user_message"'))) return;
  let j; try { j = JSON.parse(l); } catch { return; } const p = j.payload || {}, t = (j.timestamp || '').slice(5, 16);
  if (j.type === 'event_msg' && p.type === 'user_message') { out.write(`[${t}Z USER] ${String(p.message || '').replace(/\s+/g, ' ').slice(0, 1200)}\n`); nU++; return; }
  if (j.type === 'response_item' && p.type === 'message' && p.role === 'user') { const tx=(p.content||[]).map(c=>c.text||'').join('').trim(); if (tx && !/^<(environment_context|user_instructions|permissions|INSTRUCTIONS|turn_aborted|subagent)|AGENTS.md instructions|^# AGENTS/.test(tx)) { out.write(`[${t}Z USER] ${tx.replace(/s+/g,' ').slice(0,1200)}
`); nU++; } return; }
  if (j.type === 'response_item' && p.type === 'message' && p.role === 'assistant') { last = `[${t}Z LAST] ${(p.content || []).map(c => c.text || '').join('').replace(/\s+/g, ' ').slice(0, 2500)}`; return; }
  if (j.type === 'event_msg' && p.type === 'task_complete' && last) { out.write(last + '\n'); last = ''; nA++; }
});
rl.on('close', () => { if (last) out.write(last + '\n'); out.end(); console.log(file.slice(-60), 'users', nU, 'replies', nA); });
