#include "ProjectMannequinSight.h"
#include "ProjectAIShadow.h"
#include "EngineUtils.h"

#include "Async/ParallelFor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "MannequinAICharacter.h"
#include "PhysicsEngine/BodyInstance.h"

#include <atomic>

TMap<FString, TPair<int64, int64>>& FProjectAIShadow::Counts() { static TMap<FString, TPair<int64, int64>> Value; return Value; }

namespace
{
	TArray<const AActor*> OldList;
	bool bSharingLines = false;

	/** The old way: every mannequin except Target goes on the ignore list. */
	bool OldTrace(const UWorld& World, FHitResult& Hit, const FVector& Start, const FVector& End, FCollisionQueryParams Params, const AActor* Target)
	{
		// Actors may only be searched on the game thread, so the list is made there and other threads read it.
		if (IsInGameThread() && !bSharingLines)
		{
			OldList.Reset();
			for (TActorIterator<AMannequinAICharacter> It(&World); It; ++It) OldList.Add(*It);
		}
		for (const AActor* Other : OldList) if (Other != Target) Params.AddIgnoredActor(Other);
		return World.LineTraceSingleByChannel(Hit, Start, End, ECC_GameTraceChannel1, Params);
	}

	// The channel every mannequin sight check in this project uses.
	constexpr ECollisionChannel SightChannel = ECC_GameTraceChannel1;

	/** Four leaves cores free on a laptop. 1 = everything on the game thread, as before 12-29. */
	TAutoConsoleVariable<int32> SightThreads(TEXT("Project.AISightThreads"), 4,
		TEXT("Threads that share the sight lines of one mannequin, the game thread included (1-8)."));
	/** Fewer lines than this are not worth waking other threads for. */
	constexpr int32 MinLinesToShare = 8;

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
	FProjectAIShadow::Check(TEXT("TracePastMannequins"), bOld == bNew && Old.GetActor() == OutHit.GetActor());
	return bNew;
}

static bool ReachesMannequinNew(const UWorld& World, const FVector& Start, const FVector& End, const AActor& Target,
	const FCollisionQueryParams& Params, bool& bBehindAnother)
{
	using namespace ProjectMannequinSight;
	// The first thing met settles most checks: the target itself, or something that is not a mannequin. Another mannequin in front
	// is passed by looking again without it; the list only ever holds the few bodies standing on this one line.
	FCollisionQueryParams Passing = Params;
	FHitResult Hit;
	while (World.LineTraceSingleByChannel(Hit, Start, End, SightChannel, Passing))
	{
		const AActor* const Met = Hit.GetActor();
		if (Met == &Target) return true;
		if (!Met || !Met->IsA<AMannequinAICharacter>()) return false;
		bBehindAnother = true;
		Passing.AddIgnoredActor(Met);
	}
	return false;
}

bool ProjectMannequinSight::ReachesMannequin(const UWorld& World, const FVector& Start, const FVector& End, const AActor& Target,
	const FCollisionQueryParams& Params)
{
	bool bBehindAnother = false;
	const bool bNew = ReachesMannequinNew(World, Start, End, Target, Params, bBehindAnother);
	FHitResult Old;
	const bool bOld = OldTrace(World, Old, Start, End, Params, &Target) && Old.GetActor() == &Target;
	FProjectAIShadow::Check(bBehindAnother ? TEXT("ReachesMannequin.BehindAnother") : TEXT("ReachesMannequin"), bOld == bNew);
	return bNew;
}

static bool AnyLineNew(const TConstArrayView<FVector> Ends, const TFunctionRef<bool(const FVector&)> Passes)
{
	if (Ends.IsEmpty()) return false;
	if (Passes(Ends[0])) return true;

	const TConstArrayView<FVector> Rest = Ends.RightChop(1);
	const int32 Threads = FMath::Clamp(SightThreads.GetValueOnGameThread(), 1, 8);
	if (Threads == 1 || Rest.Num() < MinLinesToShare)
	{
		for (const FVector& End : Rest) if (Passes(End)) return true;
		return false;
	}

	// The traces only read the physics scene (the engine runs its own async traces this way), and the game thread waits here.
	std::atomic<bool> bPassed{false};
	ParallelFor(TEXT("ProjectAI_SightLines"), Rest.Num(), FMath::DivideAndRoundUp(Rest.Num(), Threads), [&](const int32 Index)
	{
		if (!bPassed.load(std::memory_order_relaxed) && Passes(Rest[Index])) bPassed.store(true, std::memory_order_relaxed);
	});
	return bPassed.load(std::memory_order_relaxed);
}

bool ProjectMannequinSight::AnyLine(const TConstArrayView<FVector> Ends, const TFunctionRef<bool(const FVector&)> Passes)
{
	bool bOld = false;
	for (const FVector& End : Ends) if (Passes(End)) { bOld = true; break; }
	bSharingLines = true;
	const bool bNew = AnyLineNew(Ends, Passes);
	bSharingLines = false;
	FProjectAIShadow::Check(TEXT("AnyLine"), bOld == bNew);
	return bNew;
}
