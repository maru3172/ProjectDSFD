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
	TAutoConsoleVariable<int32> SightThreads(TEXT("Project.AISightThreads"), 4,
		TEXT("Threads that share the gaze checks of one frame, the game thread included (1-8)."));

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

void ProjectMannequinSight::ForEachShared(const int32 Count, const TFunctionRef<void(int32)> Work)
{
	const int32 Threads = FMath::Min(FMath::Clamp(SightThreads.GetValueOnGameThread(), 1, 8), Count);
	if (Threads <= 1)
	{
		for (int32 Index = 0; Index < Count; ++Index) Work(Index);
		return;
	}

	// The checks only read the physics scene (the engine runs its own async traces this way), and the game thread waits here.
	std::atomic<int32> Next{0};
	ParallelFor(TEXT("ProjectAI_GazeChecks"), Threads, 1, [&](int32)
	{
		for (int32 Index = Next.fetch_add(1, std::memory_order_relaxed); Index < Count; Index = Next.fetch_add(1, std::memory_order_relaxed)) Work(Index);
	});
}

bool ProjectMannequinSight::AnyLine(const TConstArrayView<FVector> Ends, const TFunctionRef<bool(const FVector&)> Passes)
{
	for (const FVector& End : Ends) if (Passes(End)) return true;
	return false;
}
