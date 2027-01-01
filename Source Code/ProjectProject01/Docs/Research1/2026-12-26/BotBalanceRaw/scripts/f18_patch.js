const fs=require('fs');const src=process.argv[2];const edit=(p,pairs)=>{const f=src+p;let s=fs.readFileSync(f,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');for(const [a,b] of pairs){const n=s.split(a).length-1;if(n!==1)throw new Error(p+' '+n+'x '+a.slice(0,90));s=s.replace(a,()=>b);}fs.writeFileSync(f,crlf?s.replace(/\n/g,'\r\n'):s);};
edit('/ProjectProject01/Public/ProjectAdaptiveBotPolicy.h',[
['{-.25f,0,.35f,.4f,-.3f},{0,-.3f,-.5f,-.75f,0},','{-.25f,-.15f,.35f,.4f,-.3f},{0,-.3f,-.4f,-.75f,-.25f},'],
['    // P4 -.6 gave 45% (40).\n',`    // P4 -.6 gave 45% (40).
    // F18 (2026-12-31), 240 games a cell on F17: M2 0 gave 71.3% (65) -> -.15, P3 -.5 gave 50.4% (55) -> -.4, P5 0 gave 33.8% (25) -> -.25. Slope: the
    // middle of the five cells measured at two or more shares (1.7 logits a whole body).
`],
['// hitting the win rate comes before a count that only falls with the level. P1 and P2 did not follow the count and M was not searched, so both keep 10.\n',`// hitting the win rate comes before a count that only falls with the level. P1 and P2 did not follow the count and M was not searched, so both keep 10.
// F18 (2026-12-31): a count between two whole numbers is mixed over matches, e.g. 6.2 = one match in five has 7, the others 6. About 250 games each:
// S4 40% at 5, 41% at 6, 54% at 7, target 45 -> 6.2; S5 22% at 4, 35% at 5, target 30 -> 4.6.
// Roll is 0 to 1 and comes from the match id, so every floor of a match has the same number.
`],
['inline int MannequinsFor(BotMakeup Makeup,int Level,int Standard)\n','inline int MannequinsFor(BotMakeup Makeup,int Level,int Standard,float Roll=1.f)\n'],
['    static constexpr int N[3][5]={{10,10,10,10,10},{10,10,10,10,10},{5,5,7,7,5}};\n    const int Wanted=SweepOverride().Knob==SweepKnob::Bodies?static_cast<int>(std::lround(SweepOverride().Value)):\n        N[static_cast<int>(Makeup)-1][std::max(1,std::min(5,Level))-1];\n',`    static constexpr float N[3][5]={{10,10,10,10,10},{10,10,10,10,10},{5,5,7,6.2f,4.6f}};
    const float Mean=N[static_cast<int>(Makeup)-1][std::max(1,std::min(5,Level))-1];
    const int Whole=static_cast<int>(Mean);
    const int Wanted=SweepOverride().Knob==SweepKnob::Bodies?static_cast<int>(std::lround(SweepOverride().Value)):
        Whole+(Roll<Mean-static_cast<float>(Whole)?1:0);
`]]);
edit('/ProjectProject01/Public/ProjectMatchBots.h',[['    static int32 MannequinCountFor(const TArray<FProjectMatchBotSpec>& Bots,int32 Standard);\n','    // Match decides between two neighbouring numbers where a level asks for something in between: the same on every floor.\n    static int32 MannequinCountFor(const FString& Match,const TArray<FProjectMatchBotSpec>& Bots,int32 Standard);\n']]);
edit('/ProjectProject01/Private/ProjectMatchBots.cpp',[
['int32 UProjectMatchBots::MannequinCountFor(const TArray<FProjectMatchBotSpec>& Bots,int32 Standard)\n','int32 UProjectMatchBots::MannequinCountFor(const FString& Match,const TArray<FProjectMatchBotSpec>& Bots,int32 Standard)\n'],
['    const int32 Count=MannequinsFor(Makeup,Level,Standard);\n','    const float Roll=static_cast<float>(HashCombine(::GetTypeHash(Match),::GetTypeHash(31))%1000u)/1000.f;\n    const int32 Count=MannequinsFor(Makeup,Level,Standard,Roll);\n']]);
console.log('policy ok');
