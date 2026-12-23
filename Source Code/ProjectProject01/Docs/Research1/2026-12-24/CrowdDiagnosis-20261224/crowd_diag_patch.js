// 12-24 crowd-cause diagnosis (measurement only): classify each roaming, unseen mannequin sample by AI state and count
// how many were in a group (3 within 10 m, same rule as RoamShare). usage: node crowd_diag_patch.js <harness.cpp>
const fs = require('fs'); const f = process.argv[2]; let s = fs.readFileSync(f, 'utf8'); const crlf = s.includes('\r\n'); s = s.replace(/\r\n/g, '\n');
const once = (anchor, add, before = false) => { const n = s.split(anchor).length - 1; if (n !== 1) throw new Error(`anchor x${n}: ${anchor.slice(0, 60)}`);
  s = s.replace(anchor, before ? add + anchor : anchor + add); };

// 1) state
once('\t\tint32 TierChangeOtherFloor[4][4] = {};\n', `\t\t// 12-24 군집 원인 진단(측정 전용, 게임 코드는 그대로): 배회 · 시선 밖 마네킹 표본(RoamShare와 같은 대상)을 AI 상태로 나누고,
\t\t// 그중 무리(10m 안 자신 포함 3마리, 같은 층)에 든 표본 수를 센다. 상태(겹치면 앞 번호):
\t\t// 0 분산 판정에서 빠짐(수색 배정 중이거나 직접 보임) · 1 분산 지시 중 · 2 추격 단계에서 내려온 지 10초 이내 · 3 10초 넘음 · 4 판 시작부터 배회만 함.
\t\t// [상태][0 멈춤 · 1 움직임(초당 0.5m 초과)]
\t\tTMap<uint32, double> LastChaseTierAt;
\t\tint64 DiagAll[5][2] = {};
\t\tint64 DiagGrouped[5][2] = {};
\t\t// 무리에 든 표본의 플레이어까지 거리(2D): 15m 미만 · 15~30m · 30m 이상
\t\tint64 DiagGroupedDist[3] = {};
\t\t// AI 군집 판정(IsRoamingCrowded)은 분산 지시 중인 마네킹과 판정 제외 마네킹을 세지 않는다. 같은 3마리 · 10m 규칙으로
\t\t// AI 대상만 센 무리 시간과, 측정 기준으로는 무리인데 AI 대상만으로는 무리가 아닌 시간을 나눈다.
\t\tdouble AICrowdSec = 0.0;
\t\tdouble AIBlindCrowdSec = 0.0;
\t\t// 한 마네킹이 무리에 계속 든 구간의 길이: 2초 미만 · 2~5초 · 5~15초 · 15초 이상(개수와 합한 초)
\t\tTMap<uint32, double> GroupedSince;
\t\tint32 EpisodeCount[4] = {};
\t\tdouble EpisodeSec[4] = {};
\t\tvoid CloseEpisode(const double Seconds)
\t\t{
\t\t\tconst int32 Bin = Seconds < 2.0 ? 0 : Seconds < 5.0 ? 1 : Seconds < 15.0 ? 2 : 3;
\t\t\t++EpisodeCount[Bin];
\t\t\tEpisodeSec[Bin] += Seconds;
\t\t}
`);

// 2) per-mannequin arrays declared with the other per-sample arrays
once('\t\t\tTArray<FVector> AnnulusRoamingUnseen;\n', `\t\t\tTArray<uint8> RoamClass;
\t\t\tTArray<uint8> RoamMoving;
\t\t\tTArray<uint32> RoamIds;
\t\t\tTArray<FVector> AICrowdCandidates;
`);

// 3) classify inside the loop, right after RoamingUnseen.Add
once('\t\t\t\tif (bRoamingUnseen) RoamingUnseen.Add(It->GetActorLocation());\n', `\t\t\t\t{
\t\t\t\t\tconst double WorldNow = World->GetTimeSeconds();
\t\t\t\t\tif (Tier != ETwoStageMannequinTier::Roaming) State->LastChaseTierAt.Add(It->GetUniqueID(), WorldNow);
\t\t\t\t\tif (bRoamingUnseen)
\t\t\t\t\t{
\t\t\t\t\t\tuint8 Class = 4;
\t\t\t\t\t\tif (It->HasActiveTertiaryAssignment(WorldNow) || It->GetPlayerObservation().bDirectlyVisible) Class = 0;
\t\t\t\t\t\telse if (It->HasActiveRoamingDistributionAssignment(WorldNow)) Class = 1;
\t\t\t\t\t\telse if (const double* ChaseAt = State->LastChaseTierAt.Find(It->GetUniqueID())) Class = WorldNow - *ChaseAt <= 10.0 ? 2 : 3;
\t\t\t\t\t\tRoamClass.Add(Class);
\t\t\t\t\t\tRoamMoving.Add(bMoving ? 1 : 0);
\t\t\t\t\t\tRoamIds.Add(It->GetUniqueID());
\t\t\t\t\t\tif (Class >= 2) AICrowdCandidates.Add(It->GetActorLocation());
\t\t\t\t\t}
\t\t\t\t}
`);

// 4) after RoamCrowd: count grouped samples by class, AI-visible crowd time, episodes
once('\t\t\tif (bRoamCrowd) State->RoamCrowdSec += Dt;\n', `\t\t\t{
\t\t\t\tconst bool bAICrowd = HasGroupOfThree(AICrowdCandidates);
\t\t\t\tif (bAICrowd) State->AICrowdSec += Dt;
\t\t\t\tif (bRoamCrowd && !bAICrowd) State->AIBlindCrowdSec += Dt;
\t\t\t\tTSet<uint32> GroupedNow;
\t\t\t\tfor (int32 A = 0; A < RoamingUnseen.Num(); ++A)
\t\t\t\t{
\t\t\t\t\tint32 Near = 0;
\t\t\t\t\tfor (int32 B = 0; B < RoamingUnseen.Num(); ++B)
\t\t\t\t\t{
\t\t\t\t\t\tif (A == B || FMath::Abs(RoamingUnseen[A].Z - RoamingUnseen[B].Z) > SingleSim::FloorToleranceCm) continue;
\t\t\t\t\t\tNear += FVector::Dist2D(RoamingUnseen[A], RoamingUnseen[B]) < SingleSim::GroupRadiusCm ? 1 : 0;
\t\t\t\t\t}
\t\t\t\t\t++State->DiagAll[RoamClass[A]][RoamMoving[A]];
\t\t\t\t\tif (Near < 2) continue;
\t\t\t\t\t++State->DiagGrouped[RoamClass[A]][RoamMoving[A]];
\t\t\t\t\tconst double PlayerMeters = FVector::Dist2D(RoamingUnseen[A], Here) / 100.0;
\t\t\t\t\t++State->DiagGroupedDist[PlayerMeters < 15.0 ? 0 : PlayerMeters < 30.0 ? 1 : 2];
\t\t\t\t\tGroupedNow.Add(RoamIds[A]);
\t\t\t\t\tif (!State->GroupedSince.Contains(RoamIds[A])) State->GroupedSince.Add(RoamIds[A], Now);
\t\t\t\t}
\t\t\t\tfor (auto Episode = State->GroupedSince.CreateIterator(); Episode; ++Episode)
\t\t\t\t{
\t\t\t\t\tif (GroupedNow.Contains(Episode.Key())) continue;
\t\t\t\t\tState->CloseEpisode(Now - Episode.Value());
\t\t\t\t\tEpisode.RemoveCurrent();
\t\t\t\t}
\t\t\t}
`);

// 5) log line in Finish, right before the Series block (episodes still open at the end are closed with the run end)
once('\t\t\t{\n\t\t\t\t// 5초 구간별 값을 쉼표로 잇는다.', `\t\t\tif (bChase)
\t\t\t{
\t\t\t\tfor (const TPair<uint32, double>& Open : State->GroupedSince) State->CloseEpisode(Now - Open.Value);
\t\t\t\tState->GroupedSince.Reset();
\t\t\t\tauto Pairs = [](const int64 (&Counts)[5][2])
\t\t\t\t{
\t\t\t\t\tFString Text;
\t\t\t\t\tfor (int32 Class = 0; Class < 5; ++Class)
\t\t\t\t\t{
\t\t\t\t\t\tText += FString::Printf(TEXT("%s%lld/%lld"), Class ? TEXT(",") : TEXT(""), Counts[Class][0], Counts[Class][1]);
\t\t\t\t\t}
\t\t\t\t\treturn Text;
\t\t\t\t};
\t\t\t\tUE_LOG(LogTemp, Display,
\t\t\t\t\tTEXT("[SingleSim] CrowdDiag Run=%s Variant=%s Classes=Excluded,Assigned,Demoted10,DemotedOld,NeverChased Split=Stopped/Moving ")
\t\t\t\t\tTEXT("All=%s Grouped=%s GroupedPlayerDist=%lld/%lld/%lld AICrowd=%.1f AIBlindCrowd=%.1f RoamCrowd=%.1f ")
\t\t\t\t\tTEXT("EpisodeCount=%d/%d/%d/%d EpisodeSec=%.1f/%.1f/%.1f/%.1f"),
\t\t\t\t\t*Parameter, *ChaseVariant, *Pairs(State->DiagAll), *Pairs(State->DiagGrouped),
\t\t\t\t\tState->DiagGroupedDist[0], State->DiagGroupedDist[1], State->DiagGroupedDist[2],
\t\t\t\t\tState->AICrowdSec, State->AIBlindCrowdSec, State->RoamCrowdSec,
\t\t\t\t\tState->EpisodeCount[0], State->EpisodeCount[1], State->EpisodeCount[2], State->EpisodeCount[3],
\t\t\t\t\tState->EpisodeSec[0], State->EpisodeSec[1], State->EpisodeSec[2], State->EpisodeSec[3]);
\t\t\t}
`, true);

fs.writeFileSync(f, crlf ? s.replace(/\n/g, '\r\n') : s); console.log('patched, crlf', crlf);
