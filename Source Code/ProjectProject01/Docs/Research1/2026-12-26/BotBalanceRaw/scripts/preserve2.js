// 12-23 v2 (replaces preserve.js / preserve_dated.js, which dropped .result/.sh/.out files, user folders and many result lines).
// usage: node preserve2.js <srcRoot> <dstRoot> <date> <group or -> <mode default|ladder> <folder>...
// For each <srcRoot>/<folder> writes <dstRoot>/<date>/[<group>/]<folder>/ with:
//  - every text or image file up to 2 MB, whatever its extension (text = no NUL byte in the first 64 KB, or a UTF-16 BOM);
//  - for bigger logs and text: <file>.lines.txt = first 30 lines, every result line, last 30 lines (capped at 20000 result lines);
//  - MANIFEST.tsv: every source file with bytes, sha256 and what was done with it.
// Never copied: databases and keys (MySQL data, .pem/.key), packaged clients, backend builds, engine caches, binaries, crash dumps.
const fs = require('fs'), path = require('path'), crypto = require('crypto');
const [srcRoot, dstRoot, date, group, mode, ...folders] = process.argv.slice(2);
const NEVER_DIR = /(^|\/)(database|backend|Client|client-user|PersistentDownloadDir|Config|Intermediate|ToolsetDevManifests|Crashes|DerivedDataCache|ShaderDebugInfo)(\/|$)/i;
const NEVER_EXT = new Set(['.pem', '.key', '.ibd', '.sdi', '.ibt', '.dblwr', '.ibu', '.dll', '.exe', '.pdb', '.bin', '.ush', '.utrace', '.sav', '.pak', '.ucas', '.utoc', '.uasset', '.umap', '.dmp', '.zip', '.7z']);
const IMAGE = new Set(['.png', '.jpg', '.jpeg', '.gif', '.bmp', '.svg', '.webp']);
const LINE = mode === 'ladder'
  ? /\[BotSim\]|Test Completed\. Result=|LogAutomationController: Error/
  : mode === 'single' // 12-24: comparison simulation logs keep their per-game [SingleSim] lines only
  ? /\[SingleSim\]|Test Completed\. Result=|LogAutomationController: Error/
  : /\[[A-Z][A-Za-z0-9]+\]|LogAutomationController|Test Completed|\bResult: |BUILD SUCCESSFUL|exit code|종료 코드|Error:|Fatal error|Assertion failed/;
// 12-23: the repo check rejects Saved/Binaries/Intermediate/DerivedDataCache folders; store them as <name>_ (MANIFEST keeps source paths).
const stored = p => p.replace(/(^|\/)(Saved|Binaries|Intermediate|DerivedDataCache)(?=\/)/g, '$1$2_');
const MAX_LINES = 20000, SMALL_LOG = 200 * 1024, SMALL = 2 * 1024 * 1024;
const sha = f => crypto.createHash('sha256').update(fs.readFileSync(f)).digest('hex');
const walk = d => fs.readdirSync(d, { withFileTypes: true }).flatMap(e => e.isDirectory() ? walk(path.join(d, e.name)) : [path.join(d, e.name)]);
const isText = f => { const fd = fs.openSync(f, 'r'), b = Buffer.alloc(65536), n = fs.readSync(fd, b, 0, b.length, 0); fs.closeSync(fd);
  if (n >= 2 && ((b[0] === 0xff && b[1] === 0xfe) || (b[0] === 0xfe && b[1] === 0xff))) return true; return !b.subarray(0, n).includes(0); };
const readText = f => { const raw = fs.readFileSync(f); return (raw.length >= 2 && raw[0] === 0xff && raw[1] === 0xfe ? raw.toString('utf16le') : raw.toString('utf8')).replace(/\0/g, ''); };
for (const folder of folders) {
  const src = path.join(srcRoot, folder), dst = path.join(dstRoot, date, group === '-' ? '' : group, folder);
  fs.rmSync(dst, { recursive: true, force: true }); fs.mkdirSync(dst, { recursive: true });
  const rows = ['path\tbytes\tsha256\thandling'];
  for (const f of walk(src)) {
    const rel = path.relative(src, f).split(path.sep).join('/'), st = fs.statSync(f), ext = path.extname(f).toLowerCase();
    let how;
    if (NEVER_DIR.test(rel)) how = 'local only (database, key, client package, backend build or engine folder)';
    else if (NEVER_EXT.has(ext)) how = `local only (${ext} binary, key or database file)`;
    else if (IMAGE.has(ext)) {
      if (st.size <= SMALL) { const out = path.join(dst, stored(rel)); fs.mkdirSync(path.dirname(out), { recursive: true }); fs.copyFileSync(f, out); how = 'copied'; }
      else how = 'local only (image over 2 MB)';
    } else if (!isText(f)) how = `local only (binary ${ext || 'no extension'})`;
    else if (st.size <= ((ext === '.log' || ext === '.out') ? SMALL_LOG : SMALL)) { const out = path.join(dst, stored(rel)); fs.mkdirSync(path.dirname(out), { recursive: true }); fs.copyFileSync(f, out); how = 'copied'; }
    else {
      const lines = readText(f).split(/\r?\n/);
      const hits = lines.filter(l => LINE.test(l) && !l.includes('LogAutomationTest: Warning'));
      const kept = hits.slice(0, MAX_LINES);
      const body = ['# first 30 lines', ...lines.slice(0, 30), `# result lines (${kept.length} of ${hits.length})`, ...kept, '# last 30 lines', ...lines.slice(-30)].join('\n') + '\n';
      const out = path.join(dst, stored(rel) + '.lines.txt'); fs.mkdirSync(path.dirname(out), { recursive: true }); fs.writeFileSync(out, body);
      how = `lines extracted (${kept.length}${hits.length > kept.length ? ' of ' + hits.length : ''})`;
    }
    rows.push(`${rel}\t${st.size}\t${sha(f)}\t${how}`);
  }
  fs.writeFileSync(path.join(dst, 'MANIFEST.tsv'), rows.join('\n') + '\n');
  console.log(folder, rows.length - 1, 'files');
}
