#pragma once

#include "Components/SynthComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

// Starting a synth in the frame its world or owner is being torn down lets the audio thread begin generating after the
// component is gone (2026-12-08: one engine ensure, SynthComponent.cpp:39 OwningSynthComponent.IsValid(), during the
// floor 1 -> floor 2 seamless travel in a balance run). The engine already stops synths in EndPlay; this skips a start
// that would land in that same teardown.
namespace ProjectSynth
{
	inline bool CanStart(const USynthComponent* Synth)
	{
		if (!IsValid(Synth) || Synth->IsBeingDestroyed()) return false;
		const UWorld* World = Synth->GetWorld();
		const AActor* Owner = Synth->GetOwner();
		return World && !World->bIsTearingDown && (!Owner || !Owner->IsActorBeingDestroyed());
	}
}
