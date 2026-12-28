#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"

class AActor;
class AMannequinAICharacter;
class UWorld;
struct FHitResult;

/**
 * Sight traces that look past mannequins without listing them (12-28, Docs/WorkLogs/2026-12-28_AI_시간복잡도_개선.md).
 * Every sight check used to add all N mannequins to the trace's ignore list, and the engine searches that list for each body the
 * line meets, so N checks a frame cost N x N. Every mannequin body now wears one of the engine's six spare filter bits, and a
 * trace that names the bit skips them with a single comparison.
 */
namespace ProjectMannequinSight
{
	inline constexpr FMaskFilter MannequinBit = 1 << 5;

	/** Puts the bit on every collision body of this mannequin. Cheap when it is already there; bodies remade later need it again. */
	void Mark(AMannequinAICharacter& Mannequin);

	/** First thing that blocks the line, mannequins not counted. */
	bool TracePastMannequins(const UWorld& World, FHitResult& OutHit, const FVector& Start, const FVector& End, FCollisionQueryParams Params);

	/** True when the line meets Target before anything else, the other mannequins not counted. */
	bool ReachesMannequin(const UWorld& World, const FVector& Start, const FVector& End, const AActor& Target, const FCollisionQueryParams& Params);

	/**
	 * True when Passes(end) holds for any of the line ends. The order cannot change the answer, so after the first line (it settles
	 * most visible bodies) the rest run side by side on up to Project.AISightThreads threads, the game thread included. A mannequin
	 * hidden behind a wall needs every one of its 50-odd lines, which made these traces 75% of the chase time.
	 */
	bool AnyLine(TConstArrayView<FVector> Ends, TFunctionRef<bool(const FVector&)> Passes);

	/** Test branch only: answers Ask, and with Project.BoneCompare 1 asks again with this mannequin's bones brought up to date. */
	bool CompareBones(const AActor& Target, int32 Kind, TFunctionRef<bool()> Ask);
}
