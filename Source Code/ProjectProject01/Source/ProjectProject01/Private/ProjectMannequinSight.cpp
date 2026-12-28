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
	// The first thing met settles most checks: the target itself, or something that is not a mannequin. Another mannequin in front
	// is passed by looking again without it; the list only ever holds the few bodies standing on this one line.
	FCollisionQueryParams Passing = Params;
	FHitResult Hit;
	while (World.LineTraceSingleByChannel(Hit, Start, End, SightChannel, Passing))
	{
		const AActor* const Met = Hit.GetActor();
		if (Met == &Target) return true;
		if (!Met || !Met->IsA<AMannequinAICharacter>()) return false;
		Passing.AddIgnoredActor(Met);
	}
	return false;
}
