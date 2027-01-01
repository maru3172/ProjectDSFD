#pragma once

#include "CoreMinimal.h"

/**
 * The two orderings of the mannequins' search in linear time (12-31, Docs/WorkLogs/2026-12-28_AI_시간복잡도_개선.md).
 * Both give exactly the answer the full sort gave, so the search itself does not change.
 */
namespace ProjectSearchOrder
{
	/**
	 * Widest gap between neighbouring angles (degrees, 0 to 360), going round the circle once. O(N) instead of a sort.
	 * With N angles the widest gap is at least range / (N - 1). Buckets half that wide can never hide it inside one bucket,
	 * so only the step from one used bucket's highest angle to the next one's lowest has to be looked at.
	 */
	inline float LargestAngularGap(const TConstArrayView<float> Angles)
	{
		if (Angles.IsEmpty()) return 0.0f;

		float Lowest = Angles[0], Highest = Angles[0];
		for (const float Angle : Angles)
		{
			Lowest = FMath::Min(Lowest, Angle);
			Highest = FMath::Max(Highest, Angle);
		}
		const float NextTurn = Lowest + 360.0f;
		float Largest = FMath::Max(0.0f, NextTurn - Highest);
		if (Lowest == Highest) return Largest;

		struct FBucket { float Lowest = MAX_flt, Highest = -MAX_flt; };
		TArray<FBucket, TInlineAllocator<32>> Buckets;
		Buckets.SetNum(Angles.Num() * 2);
		const double BucketsPerDegree = Buckets.Num() / (static_cast<double>(Highest) - Lowest);
		for (const float Angle : Angles)
		{
			const int32 Index = static_cast<int32>((static_cast<double>(Angle) - Lowest) * BucketsPerDegree);
			FBucket& Bucket = Buckets[FMath::Min(Index, Buckets.Num() - 1)];
			Bucket.Lowest = FMath::Min(Bucket.Lowest, Angle);
			Bucket.Highest = FMath::Max(Bucket.Highest, Angle);
		}
		float Previous = Lowest;
		for (const FBucket& Bucket : Buckets)
		{
			if (Bucket.Lowest > Bucket.Highest) continue;
			Largest = FMath::Max(Largest, Bucket.Lowest - Previous);
			Previous = Bucket.Highest;
		}
		return Largest;
	}

	/** Sort key of a search candidate: places not searched yet first, then the higher score. Scores are 0 to 1. */
	inline uint32 CandidateKey(const bool bSearchCompleted, const float Score)
	{
		// Bits of a positive float grow with its value, so they can be compared as a whole number.
		constexpr uint32 OneBits = 0x3F800000u;
		uint32 Bits = 0;
		if (Score > 0.0f) FMemory::Memcpy(&Bits, &Score, sizeof(Bits));
		return (OneBits - FMath::Min(Bits, OneBits)) | (bSearchCompleted ? 0x40000000u : 0u);
	}

	/**
	 * Puts Items in ascending key order in O(N) (radix sort) and returns true. If any two keys are equal it returns false
	 * and leaves Items as they were: the caller then runs its own sort, because only that one knows its order of equals.
	 */
	template <typename ItemType, typename KeyType>
	bool OrderByUniqueKey(TArray<ItemType>& Items, KeyType&& KeyOf)
	{
		const int32 Count = Items.Num();
		if (Count < 2) return true;

		// Four bits at a time: a search has about 20 places, and clearing a bigger table would cost more than the ordering.
		constexpr int32 Bits = 4, Passes = 8, Size = 1 << Bits;
		struct FEntry { uint32 Key; int32 Index; };
		TArray<FEntry, TInlineAllocator<256>> Room;
		Room.SetNumUninitialized(Count * 2);
		FEntry* From = Room.GetData();
		FEntry* To = From + Count;
		int32 Starts[Passes][Size] = {};
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const uint32 Key = KeyOf(Items[Index]);
			From[Index] = {Key, Index};
			for (int32 Pass = 0; Pass < Passes; ++Pass) ++Starts[Pass][(Key >> (Pass * Bits)) & (Size - 1)];
		}
		for (int32 Pass = 0; Pass < Passes; ++Pass)
		{
			// Every key has the same digit here (the high digits of scores often do): nothing would move.
			if (Starts[Pass][(From[0].Key >> (Pass * Bits)) & (Size - 1)] == Count) continue;
			int32 Next = 0;
			for (int32& Start : Starts[Pass]) { const int32 Here = Start; Start = Next; Next += Here; }
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FEntry& Entry = From[Index];
				To[Starts[Pass][(Entry.Key >> (Pass * Bits)) & (Size - 1)]++] = Entry;
			}
			Swap(From, To);
		}
		for (int32 Index = 1; Index < Count; ++Index) if (From[Index].Key == From[Index - 1].Key) return false;

		TArray<ItemType> Ordered;
		Ordered.Reserve(Count);
		for (int32 Index = 0; Index < Count; ++Index) Ordered.Add(MoveTemp(Items[From[Index].Index]));
		Items = MoveTemp(Ordered);
		return true;
	}
}
