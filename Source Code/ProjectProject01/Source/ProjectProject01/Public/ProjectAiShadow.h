#pragma once

#include "CoreMinimal.h"

/** Test branch only (never merged): recomputes every changed answer the old way at the same moment and counts differences. */
struct FProjectAiShadow
{
	static void Check(const TCHAR* Name, const bool bSame)
	{
		TPair<int64, int64>& Count = Counts().FindOrAdd(Name);
		++Count.Key;
		if (!bSame && ++Count.Value <= 20) UE_LOG(LogTemp, Warning, TEXT("[AiShadow] DIFFERENT %s (check %lld)"), Name, Count.Key);
	}

	static void Report()
	{
		for (const auto& Pair : Counts())
			UE_LOG(LogTemp, Display, TEXT("[AiShadow] %s checks=%lld different=%lld"), *Pair.Key, Pair.Value.Key, Pair.Value.Value);
	}

private:
	PROJECTPROJECT01_API static TMap<FString, TPair<int64, int64>>& Counts();
};
