#include "ProjectMannequinSight.h"

#include "Async/ParallelFor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "MannequinAICharacter.h"
#include "PhysicsEngine/BodyInstance.h"

#include <atomic>

namespace
{
	// The channel every mannequin sight check in this project uses.
	constexpr ECollisionChannel SightChannel = ECC_GameTraceChannel1;

	/** Four leaves cores free on a laptop. 1 = everything on the game thread, as before 12-29. */
	TAutoConsoleVariable<int32> SightThreads(TEXT("Project.AiSightThreads"), 4,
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

bool ProjectMannequinSight::AnyLine(const TConstArrayView<FVector> Ends, const TFunctionRef<bool(const FVector&)> Passes)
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
