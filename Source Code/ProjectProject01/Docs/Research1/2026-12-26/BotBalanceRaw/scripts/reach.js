const fs=require('fs');const f=process.argv[2],shadow=process.argv[3]==='shadow';let s=fs.readFileSync(f,'utf8');const crlf=s.includes('\r\n');s=s.replace(/\r\n/g,'\n');
const from='	// With nothing ignored, the first thing met settles most checks';const i=s.indexOf(from);if(i<0)throw 1;const end='OnTarget.Time < Blocker.Time;\n}\n';const j=s.indexOf(end,i);if(j<0)throw 2;
s=s.slice(0,i)+`	// The first thing met settles most checks: the target itself, or something that is not a mannequin. Another mannequin in front
	// is passed by looking again without it; the list only ever holds the few bodies standing on this one line.
	FCollisionQueryParams Passing = Params;
	FHitResult Hit;
	while (World.LineTraceSingleByChannel(Hit, Start, End, SightChannel, Passing))
	{
		const AActor* const Met = Hit.GetActor();
		if (Met == &Target) return true;
		if (!Met || !Met->IsA<AMannequinAICharacter>()) return false;
${shadow?'		bBehindAnother = true;\n':''}		Passing.AddIgnoredActor(Met);
	}
	return false;
}
`+s.slice(j+end.length);fs.writeFileSync(f,crlf?s.replace(/\n/g,'\r\n'):s);console.log('ok',shadow?'test branch':'change');
