// After the simulated merge of all open PRs: every file each PR changed itself must be in the final tree with that PR's
// content, unless a later PR in the order also changed the same file (then report which later PR).
// usage: node sim_final_check.js <final ref> <num:ref> ...   (refs in merge order)
const { execFileSync } = require('child_process');
const git = (...a) => execFileSync('git', ['-c', 'core.quotepath=false', ...a], { encoding: 'utf8', maxBuffer: 1 << 28 }).trim();
const [finalRef, ...prs] = process.argv.slice(2);
const own = prs.map(p => { const [num, ref] = p.split(':'); const base = git('merge-base', 'origin/main', ref);
  // own commits only: for stacked refs, start after the previous stack level is handled by listing files per own commits
  const files = git('diff', '--name-only', '--no-renames', base, ref).split('\n').filter(Boolean); return { num, ref, base, files }; });
let totalSame = 0, totalLater = 0, totalBad = 0;
own.forEach((pr, i) => {
  let same = 0, later = [], bad = [];
  for (const f of pr.files) {
    let a = '', b = '';
    try { a = git('rev-parse', `${pr.ref}:${f}`); } catch { a = '(deleted)'; }
    try { b = git('rev-parse', `${finalRef}:${f}`); } catch { b = '(deleted)'; }
    if (a === b) { same++; continue; }
    const by = own.slice(i + 1).filter(o => o.files.includes(f)).map(o => '#' + o.num);
    if (by.length) later.push(`${f.split('/').pop()} <- ${by.join(',')}`); else bad.push(f);
  }
  totalSame += same; totalLater += later.length; totalBad += bad.length;
  console.log(`#${pr.num}: files ${pr.files.length}, same ${same}, changed again by later PR ${later.length}, MISSING/DIFFERENT ${bad.length}`);
  for (const l of [...new Set(later)].slice(0, 4)) console.log('   later:', l);
  for (const l of bad.slice(0, 6)) console.log('   BAD:', l);
});
console.log(`total same ${totalSame}, later ${totalLater}, bad ${totalBad}`);
