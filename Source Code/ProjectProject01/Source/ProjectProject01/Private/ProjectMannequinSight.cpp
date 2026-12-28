#include "ProjectMannequinSight.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "MannequinAICharacter.h"
#include "PhysicsEngine/BodyInstance.h"

namespace
{
	// The channel every mannequin sight check in this project uses.
	constexpr ECollisionChannel SightChannel = ECC_GameTraceChannel1;

	void MarkBody(FBodyInstance& Body)
	{
		const FMaskFilter Current = Body.GetMaskFilter();
		if ((Current & ProjectMannequinSight::MannequinBit) == 0) Body.SetMaskFilter(static_cast<FMaskFilter>(Current | ProjectMannequinSight::MannequinBit));
	}
}

void ProjectMannequinSight::Mark(AMannequinAICharacter& Mannequin)
{
	for (UActorComponent* Component : Mannequin.GetComponents())
	{
		auto* Primitive = Cast<UPrimitiveComponent>(Component);
		if (!Primitive) continue;
		MarkBody(Primitive->BodyInstance);
		// A skeletal mesh collides with one body per physics-asset bone, each with its own filter.
		if (const auto* Mesh = Cast<USkeletalMeshComponent>(Primitive))
			for (FBodyInstance* Body : Mesh->Bodies) if (Body) MarkBody(*Body);
	}
}

bool ProjectMannequinSight::TracePastMannequins(const UWorld& World, FHitResult& OutHit, const FVector& Start, const FVector& End,
	FCollisionQueryParams Params)
{
	Params.IgnoreMask = static_cast<FMaskFilter>(Params.IgnoreMask | MannequinBit);
	return World.LineTraceSingleByChannel(OutHit, Start, End, SightChannel, Params);
}

bool ProjectMannequinSight::ReachesMannequin(const UWorld& World, const FVector& Start, const FVector& End, const AActor& Target,
	const FCollisionQueryParams& Params)
{
	// With nothing ignored, the first thing met settles most checks: the target itself, or something that is not a mannequin.
	FHitResult First;
	if (!World.LineTraceSingleByChannel(First, Start, End, SightChannel, Params)) return false;
	if (First.GetActor() == &Target) return true;
	if (!First.GetActor() || !First.GetActor()->IsA<AMannequinAICharacter>()) return false;

	// Another mannequin stands in front: the target is reached when nothing but mannequins lies before it.
	FHitResult OnTarget, Blocker;
	if (!Target.ActorLineTraceSingle(OnTarget, Start, End, SightChannel, Params)) return false;
	return !TracePastMannequins(World, Blocker, Start, End, Params) || OnTarget.Time < Blocker.Time;
}
