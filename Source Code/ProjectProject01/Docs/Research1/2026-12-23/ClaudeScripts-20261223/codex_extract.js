// Extract user requests and final assistant replies from Codex session files (12-20..12-23).
const fs = require('fs'), path = require('path');
const root = process.argv[2], out = [];
for (const d of ['20', '21', '22', '23']) {
  const dir = path.join(root, d); if (!fs.existsSync(dir)) continue;
  for (const f of fs.readdirSync(dir).sort()) {
    const L = fs.readFileSync(path.join(dir, f), 'utf8').split('\n').filter(Boolean);
    let lastAssistant = '', n = 0;
    out.push(`\n##### ${d} ${f.slice(8, 27)}`);
    for (const l of L) { let j; try { j = JSON.parse(l); } catch { continue; }
      const p = j.payload || {};
      if (j.type === 'response_item' && p.type === 'message') {
        const text = (p.content || []).map(c => c.text || '').join('').trim();
        if (p.role === 'user') {
          if (/^<(environment_context|user_instructions|permissions|INSTRUCTIONS)|^# AGENTS\.md|AGENTS\.md instructions|<turn_aborted>/.test(text) || text.length === 0) continue;
          out.push(`[${(j.timestamp || '').slice(5, 16)}Z USER] ${text.replace(/\s+/g, ' ').slice(0, 600)}`); n++;
        } else if (p.role === 'assistant') lastAssistant = `[${(j.timestamp || '').slice(5, 16)}Z LAST] ${text.replace(/\s+/g, ' ').slice(0, 1500)}`;
      }
      if (j.type === 'event_msg' && p.type === 'task_complete' && lastAssistant) { out.push(lastAssistant); lastAssistant = ''; }
    }
    if (lastAssistant) out.push(lastAssistant);
  }
}
fs.writeFileSync(process.argv[3], out.join('\n'));
console.log(out.length);
