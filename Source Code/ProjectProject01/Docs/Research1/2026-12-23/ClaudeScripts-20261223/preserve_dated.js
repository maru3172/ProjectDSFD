// 12-23: same as preserve.js, but the date (PDATE) and an optional group folder (PGROUP) come from the environment.
// 12-23: preserve research evidence from Saved/Research1/<run folder> into Docs/Research1/<date>/<run folder>.
// Copies small evidence files, extracts per-game/result lines from big UE logs, and writes a manifest of every source file
// (path, bytes, sha256, copied / lines extracted / kept local with the reason).
const fs = require('fs'), path = require('path'), crypto = require('crypto');
const [srcRoot, dstRoot, ...folders] = process.argv.slice(2);
const SMALL = new Set(['.csv', '.md', '.txt', '.py', '.ps1', '.cs', '.patch', '.png', '.svg', '.json']);
const SKIP_DIRS = /(^|\/)(Client|database|backend|client-user|user-[^/]*|Automation|Screenshots?|Crashes|Config|Logs|PersistentDownloadDir)(\/|$)/i;
const LINE = /\[(SingleSim|PackagedRoundTrip|SingleFloorTransition|BotSim)\]|Test Completed\. Result=|TimingCohort|Found \d+ automation tests|LogAutomationController: Error|\bResult: |BUILD SUCCESSFUL|exit code|종료 코드/;
const sha = f => crypto.createHash('sha256').update(fs.readFileSync(f)).digest('hex');
const walk = d => fs.readdirSync(d, { withFileTypes: true }).flatMap(e => e.isDirectory() ? walk(path.join(d, e.name)) : [path.join(d, e.name)]);
for (const folder of folders) {
  const date = process.env.PDATE; const grp = process.env.PGROUP || '';
  const src = path.join(srcRoot, folder), dst = path.join(dstRoot, date, grp, folder); fs.mkdirSync(dst, { recursive: true });
  const rows = ['path\tbytes\tsha256\thandling'];
  for (const f of walk(src)) {
    const rel = path.relative(src, f).split(path.sep).join('/'), st = fs.statSync(f), ext = path.extname(f).toLowerCase();
    let how;
    if (SKIP_DIRS.test(rel)) how = 'local only (client package, database, user/automation output)';
    else if (ext === '.utrace' || ext === '.bin' || ext === '.ush' || ext === '.sav') how = 'local only (binary trace/cache)';
    else if (ext === '.log') {
      const text = fs.readFileSync(f, st.size > 2 && fs.readFileSync(f).subarray(0, 2).toString('hex') === 'fffe' ? 'utf16le' : 'latin1').replace(/\0/g, '');
      const lines = text.split(/\r?\n/).filter(l => LINE.test(l) && !l.includes('LogAutomationTest: Warning'));
      if (st.size <= 200 * 1024) { fs.mkdirSync(path.dirname(path.join(dst, rel)), { recursive: true }); fs.copyFileSync(f, path.join(dst, rel)); how = 'copied'; }
      else if (lines.length) { const out = path.join(dst, rel + '.lines.txt'); fs.mkdirSync(path.dirname(out), { recursive: true }); fs.writeFileSync(out, lines.join('\n') + '\n'); how = `lines extracted (${lines.length})`; }
      else how = 'local only (large log, no result lines)';
    } else if (SMALL.has(ext) && st.size <= 2 * 1024 * 1024) { fs.mkdirSync(path.dirname(path.join(dst, rel)), { recursive: true }); fs.copyFileSync(f, path.join(dst, rel)); how = 'copied'; }
    else how = `local only (${ext || 'no extension'}, ${st.size > 2 * 1024 * 1024 ? 'over 2 MB' : 'not evidence'})`;
    rows.push(`${rel}\t${st.size}\t${sha(f)}\t${how}`);
  }
  fs.writeFileSync(path.join(dst, 'MANIFEST.tsv'), rows.join('\n') + '\n');
  console.log(folder, rows.length - 1, 'files');
}
