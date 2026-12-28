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
}
