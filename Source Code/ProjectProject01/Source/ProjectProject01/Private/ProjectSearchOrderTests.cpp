#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "ProjectSearchOrder.h"

namespace
{
	// The answer before 12-31: sort every angle and walk the neighbours.
	float SortedLargestGap(TArray<float> Angles)
	{
		if (Angles.IsEmpty()) return 0.0f;
		Angles.Sort();
		float Largest = 0.0f;
		for (int32 Index = 0; Index < Angles.Num(); ++Index)
		{
			const float Next = Index + 1 < Angles.Num() ? Angles[Index + 1] : Angles[0] + 360.0f;
			Largest = FMath::Max(Largest, Next - Angles[Index]);
		}
		return Largest;
	}

	struct FKeyedItem
	{
		bool bDone;
		float Score;
		int32 Id;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FProjectSearchOrderTest,
	"ProjectProject01.AI.SearchOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FProjectSearchOrderTest::RunTest(const FString&)
{
	FRandomStream Random(20261231);

	// The gap: random, crowded, evenly spaced, repeated and seam-crossing angles, 1 to 200 of them.
	int32 WrongGaps = 0;
	for (int32 Round = 0; Round < 20000; ++Round)
	{
		const int32 Count = Random.RandRange(1, Round % 10 == 0 ? 200 : 12);
		const float Center = Random.FRandRange(0.0f, 360.0f), Spread = Random.FRandRange(0.001f, 180.0f);
		TArray<float> Angles;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			float Angle = 0.0f;
			switch (Round % 5)
			{
			case 0: Angle = Random.FRandRange(0.0f, 360.0f); break;
			case 1: Angle = Center + Random.FRandRange(-Spread, Spread); break;
			case 2: Angle = Center + 360.0f * Index / Count; break;
			case 3: Angle = 30.0f * Random.RandRange(0, 11); break;
			default: Angle = Index % 2 ? Random.FRandRange(0.0f, 0.01f) : 360.0f - Random.FRandRange(0.001f, 0.01f); break;
			}
			Angles.Add(FMath::Fmod(Angle + 720.0f, 360.0f));
		}
		WrongGaps += ProjectSearchOrder::LargestAngularGap(Angles) != SortedLargestGap(Angles);
	}
	TestEqual(TEXT("The widest gap equals the sorted answer bit for bit"), WrongGaps, 0);
	TestEqual(TEXT("One angle leaves the whole circle"), ProjectSearchOrder::LargestAngularGap({10.0f}), 360.0f);
	TestEqual(TEXT("Equal angles leave the whole circle"), ProjectSearchOrder::LargestAngularGap({10.0f, 10.0f, 10.0f}), 360.0f);

	// The order: without equal scores it is the sorted order; with equal scores the items stay as they were.
	int32 WrongOrders = 0, WrongRefusals = 0, Refused = 0;
	for (int32 Round = 0; Round < 5000; ++Round)
	{
		const int32 Count = Random.RandRange(0, 300);
		const bool bCoarse = Round % 3 == 0;
		TArray<FKeyedItem> Items;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const float Score = bCoarse ? Random.RandRange(0, 2000) / 2000.0f : Random.FRandRange(0.0f, 1.0f);
			Items.Add({Random.RandRange(0, 3) == 0, Score, Index});
		}
		const auto Before = [](const FKeyedItem& Left, const FKeyedItem& Right)
		{
			return Left.bDone != Right.bDone ? !Left.bDone : Left.Score > Right.Score;
		};
		TArray<FKeyedItem> Sorted = Items, Ordered = Items;
		Sorted.Sort(Before);
		bool bHasTie = false;
		for (int32 Index = 1; Index < Count; ++Index) bHasTie |= !Before(Sorted[Index - 1], Sorted[Index]);
		const bool bOrdered = ProjectSearchOrder::OrderByUniqueKey(Ordered,
			[](const FKeyedItem& Item) { return ProjectSearchOrder::CandidateKey(Item.bDone, Item.Score); });
		WrongRefusals += bOrdered == bHasTie;
		Refused += !bOrdered;
		const TArray<FKeyedItem>& Expected = bOrdered ? Sorted : Items;
		for (int32 Index = 0; Index < Count; ++Index) WrongOrders += Ordered[Index].Id != Expected[Index].Id;
	}
	TestEqual(TEXT("The order without equal scores equals the sorted order, and a refusal changes nothing"), WrongOrders, 0);
	TestEqual(TEXT("It refuses exactly when two scores are equal"), WrongRefusals, 0);
	TestTrue(TEXT("Both cases were tried"), Refused > 100 && Refused < 4900);
	return true;
}
#endif
