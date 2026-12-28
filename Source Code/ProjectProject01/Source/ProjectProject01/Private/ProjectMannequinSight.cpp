#include "ProjectMannequinSight.h"
#include "ProjectAiShadow.h"
#include "EngineUtils.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "MannequinAICharacter.h"
#include "PhysicsEngine/BodyInstance.h"

TMap<FString, TPair<int64, int64>>& FProjectAiShadow::Counts() { static TMap<FString, TPair<int64, int64>> Value; return Value; }

namespace
{
	/** The old way: every mannequin except Target goes on the ignore list. */
	bool OldTrace(const UWorld& World, FHitResult& Hit, const FVector& Start, const FVector& End, FCollisionQueryParams Params, const AActor* Target)
	{
		for (TActorIterator<AMannequinAICharacter> It(&World); It; ++It) if (*It != Target) Params.AddIgnoredActor(*It);
		return World.LineTraceSingleByChannel(Hit, Start, End, ECC_GameTraceChannel1, Params);
	}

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
	FHitResult Old;
	const bool bOld = OldTrace(World, Old, Start, End, Params, nullptr);
	Params.IgnoreMask = static_cast<FMaskFilter>(Params.IgnoreMask | MannequinBit);
	const bool bNew = World.LineTraceSingleByChannel(OutHit, Start, End, SightChannel, Params);
	FProjectAiShadow::Check(TEXT("TracePastMannequins"), bOld == bNew && Old.GetActor() == OutHit.GetActor());
	return bNew;
}

static bool ReachesMannequinNew(const UWorld& World, const FVector& Start, const FVector& End, const AActor& Target,
	const FCollisionQueryParams& Params, bool& bBehindAnother)
{
	using namespace ProjectMannequinSight;
	// With nothing ignored, the first thing met settles most checks: the target itself, or something that is not a mannequin.
	FHitResult First;
	if (!World.LineTraceSingleByChannel(First, Start, End, SightChannel, Params)) return false;
	if (First.GetActor() == &Target) return true;
	if (!First.GetActor() || !First.GetActor()->IsA<AMannequinAICharacter>()) return false;

	// Another mannequin stands in front: the target is reached when nothing but mannequins lies before it.
	bBehindAnother = true;
	FHitResult OnTarget, Blocker;
	if (!Target.ActorLineTraceSingle(OnTarget, Start, End, SightChannel, Params)) return false;
	return !TracePastMannequins(World, Blocker, Start, End, Params) || OnTarget.Time < Blocker.Time;
}

bool ProjectMannequinSight::ReachesMannequin(const UWorld& World, const FVector& Start, const FVector& End, const AActor& Target,
	const FCollisionQueryParams& Params)
{
	bool bBehindAnother = false;
	const bool bNew = ReachesMannequinNew(World, Start, End, Target, Params, bBehindAnother);
	FHitResult Old;
	const bool bOld = OldTrace(World, Old, Start, End, Params, &Target) && Old.GetActor() == &Target;
	FProjectAiShadow::Check(bBehindAnother ? TEXT("ReachesMannequin.BehindAnother") : TEXT("ReachesMannequin"), bOld == bNew);
	return bNew;
}
