#include "ProjectMannequinSight.h"

#include "Async/ParallelFor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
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
		TEXT("Threads that share the sight lines of one mannequin, the game thread included (1-8)."));
	/** Fewer lines than this are not worth waking other threads for. */
	constexpr int32 MinLinesToShare = 8;

	void MarkBody(FBodyInstance& Body)
	{
		const FMaskFilter Current = Body.GetMaskFilter();
		if ((Current & ProjectMannequinSight::MannequinBit) == 0) Body.SetMaskFilter(static_cast<FMaskFilter>(Current | ProjectMannequinSight::MannequinBit));
	}
}

static TAutoConsoleVariable<int32> BoneBatchVariable(TEXT("Project.MannequinBoneBatch"), 0, TEXT("Test: put mannequin bone updates off to the physics step."));
static TAutoConsoleVariable<int32> BoneCompareVariable(TEXT("Project.BoneCompare"), 0, TEXT("Test: ask every sight check again with fresh bones."));
static std::atomic<int64> MeshHits{0}, OtherHits{0};

bool ProjectMannequinSight::CompareBones(const AActor& Target, const int32 Kind, const TFunctionRef<bool()> Ask)
{
	const bool bAsIs = Ask();
	if (BoneCompareVariable.GetValueOnGameThread() == 0) return bAsIs;
	auto* Mesh = Target.FindComponentByClass<USkeletalMeshComponent>();
	if (!Mesh || Mesh->Bodies.IsEmpty()) return bAsIs;
	struct FTally { int64 Checks = 0, Late = 0, Seen = 0, Lost = 0, Gained = 0; double MaxLag = 0, SumLag = 0; };
	static FTally Tallies[3];
	static double Reported = 0;
	FTally& Tally = Tallies[Kind];
	// In a match another mannequin can stand in the way, so there every mannequin's bones are brought up to date.
	TArray<USkeletalMeshComponent*> Meshes;
	if (Kind == 2) { for (TActorIterator<AMannequinAICharacter> It(Target.GetWorld()); It; ++It) if (It->GetMesh()) Meshes.Add(It->GetMesh()); }
	else Meshes.Add(Mesh);
	TArray<FBodyInstance*> Bodies;
	for (USkeletalMeshComponent* Each : Meshes) for (FBodyInstance* Body : Each->Bodies) if (Body) Bodies.Add(Body);
	TArray<FTransform> Before;
	for (const FBodyInstance* Body : Bodies) Before.Add(Body->GetUnrealWorldTransform());
	for (USkeletalMeshComponent* Each : Meshes) Each->UpdateKinematicBonesToAnim(Each->GetComponentSpaceTransforms(), ETeleportType::None, false, EAllowKinematicDeferral::DisallowDeferral);
	double Lag = 0;
	for (int32 Index = 0; Index < Before.Num(); ++Index)
		Lag = FMath::Max(Lag, FVector::Dist(Before[Index].GetLocation(), Bodies[Index]->GetUnrealWorldTransform().GetLocation()));
	++Tally.Checks; Tally.Seen += bAsIs;
	if (Lag > .01)
	{
		++Tally.Late; Tally.SumLag += Lag; Tally.MaxLag = FMath::Max(Tally.MaxLag, Lag);
		const bool bFresh = Ask();
		Tally.Lost += bFresh && !bAsIs; Tally.Gained += !bFresh && bAsIs;
		// Back to how they were, so the next check of this frame meets the same late bones.
		for (int32 Index = 0; Index < Before.Num(); ++Index)
			Bodies[Index]->SetBodyTransform(Before[Index], ETeleportType::TeleportPhysics);
	}
	if (FPlatformTime::Seconds() - Reported > 5)
	{
		Reported = FPlatformTime::Seconds();
		for (int32 Index = 0; Index < 3; ++Index)
			UE_LOG(LogTemp, Display, TEXT("[BoneCheck] kind=%d checks=%lld late=%lld seen=%lld lost=%lld gained=%lld meanlag=%.2f maxlag=%.2f meshhits=%lld otherhits=%lld"), Index,
				Tallies[Index].Checks, Tallies[Index].Late, Tallies[Index].Seen, Tallies[Index].Lost, Tallies[Index].Gained,
				Tallies[Index].Late ? Tallies[Index].SumLag / Tallies[Index].Late : 0., Tallies[Index].MaxLag, MeshHits.load(), OtherHits.load());
	}
	return bAsIs;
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
		if (Met == &Target) { ++(Hit.GetComponent() && Hit.GetComponent()->IsA<USkeletalMeshComponent>() ? MeshHits : OtherHits); return true; }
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
