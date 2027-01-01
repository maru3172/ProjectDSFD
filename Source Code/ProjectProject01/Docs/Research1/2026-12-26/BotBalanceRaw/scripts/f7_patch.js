// 12-25 F7 (S fix, second form): heard-only threats steer retreat and headings but are never picked as the body to stare at.
// usage: node f7_patch.js <Source/ProjectProject01 dir>
const fs = require('fs'), path = require('path'); const root = process.argv[2];
const edit = (rel, fn) => { const f = path.join(root, rel); let s = fs.readFileSync(f, 'utf8'); const crlf = s.includes('\r\n'); s = s.replace(/\r\n/g, '\n');
  const t = fn(s); if (t === s) throw new Error('no change ' + rel); fs.writeFileSync(f, crlf ? t.replace(/\n/g, '\r\n') : t); console.log('ok', rel); };
const once = (s, a, b, tag) => { const n = s.split(a).length - 1; if (n !== 1) throw new Error(`${tag}: x${n}`); return s.replace(a, b); };

edit('Public/ProjectMatchBots.h', s => once(s,
  '    struct FSeenThreat{TWeakObjectPtr<AActor> Actor;FVector Position=FVector::ZeroVector;double At=-100;bool Covered=false;};',
  '    // Heard (2026-12-25 F7): known only by its footsteps since it was last seen - steers retreat and headings, never the stare.\n    struct FSeenThreat{TWeakObjectPtr<AActor> Actor;FVector Position=FVector::ZeroVector;double At=-100;bool Covered=false;bool Heard=false;};', 'struct'));

edit('Private/ProjectMatchBots.cpp', s => {
  s = once(s, '    const int32 WatchIndex=PickWatchTarget(Views.GetData(),Views.Num(),2000.f);',
`    // 2026-12-25 F7 (S line): a body known only by its footsteps is not a stare target - staring at a spot it cannot see let the
    // body it was holding go (F6 S3 80.0%: "caught by the other body while watching" doubled). Same order as Views, so the indices
    // below still point into Views; heard bodies stay in Views for retreat and headings.
    TArray<ThreatView,TInlineAllocator<6>> WatchViews(Views);
    for(int32 I=0;I<WatchViews.Num()&&I<B.Threats.Num();++I)if(B.Threats[I].Heard)WatchViews[I].Distance=1e9f;
    const int32 WatchIndex=PickWatchTarget(WatchViews.GetData(),WatchViews.Num(),2000.f);`, 'watch pick');
  s = once(s, '    for(int32 I=0;I<Views.Num();++I)if(I!=WatchIndex&&Views[I].Distance<NextDist){NextDist=Views[I].Distance;NextIndex=I;}',
    '    for(int32 I=0;I<WatchViews.Num();++I)if(I!=WatchIndex&&WatchViews[I].Distance<NextDist){NextDist=WatchViews[I].Distance;NextIndex=I;}', 'next pick');
  s = once(s, '            if(Slot){Slot->Actor=*It;Slot->Position=It->GetActorLocation();Slot->At=Now;}',
    '            if(Slot){Slot->Actor=*It;Slot->Position=It->GetActorLocation();Slot->At=Now;Slot->Heard=false;}', 'seen');
  s = once(s, '            Known->Position=Heard;Known->At=Now;', '            Known->Position=Heard;Known->At=Now;Known->Heard=true;', 'heard');
  return s; });
