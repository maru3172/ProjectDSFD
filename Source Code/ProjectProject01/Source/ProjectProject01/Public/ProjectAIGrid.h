#pragma once

#include "CoreMinimal.h"

/**
 * Item numbers bucketed by square map cells (12-28, Docs/WorkLogs/2026-12-28_AI_시간복잡도_개선.md).
 * "Who is within R of here" then reads the cells in reach instead of every item. Bodies cannot overlap, so a cell holds a
 * bounded number of them and one look costs the same however many mannequins the map has.
 * It only narrows the search: callers still test the real distance, height and state themselves.
 */
class FProjectAIGrid
{
public:
	explicit FProjectAIGrid(const double InCellSize = 1000.0) : CellSize(FMath::Max(1.0, InCellSize)) {}

	void Reset() { Cells.Reset(); }

	void Add(const int32 Item, const FVector& Location) { Cells.FindOrAdd(CellOf(Location)).Add(Item); }

	/** For an item whose location changed after Add (a clue group's centre moves as bodies join it). */
	void Move(const int32 Item, const FVector& From, const FVector& To)
	{
		const FIntPoint OldCell = CellOf(From), NewCell = CellOf(To);
		if (OldCell == NewCell) return;
		if (FCell* Cell = Cells.Find(OldCell)) Cell->RemoveSingleSwap(Item, EAllowShrinking::No);
		Cells.FindOrAdd(NewCell).Add(Item);
	}

	/** Calls Visit(item) for every item in the cells that touch the circle, until Visit returns false. No fixed order. */
	template <typename FVisit>
	void ForEachNear(const FVector& Center, const double Radius, FVisit&& Visit) const
	{
		const FIntPoint Low = CellOf(Center - FVector(Radius, Radius, 0.0)), High = CellOf(Center + FVector(Radius, Radius, 0.0));
		// A circle wider than the used part of the map reads the used cells only.
		if ((int64(High.X) - Low.X + 1) * (int64(High.Y) - Low.Y + 1) > Cells.Num())
		{
			for (const TPair<FIntPoint, FCell>& Pair : Cells)
			{
				if (Pair.Key.X < Low.X || Pair.Key.X > High.X || Pair.Key.Y < Low.Y || Pair.Key.Y > High.Y) continue;
				for (const int32 Item : Pair.Value) if (!Visit(Item)) return;
			}
			return;
		}
		for (int32 X = Low.X; X <= High.X; ++X)
			for (int32 Y = Low.Y; Y <= High.Y; ++Y)
				if (const FCell* Cell = Cells.Find(FIntPoint(X, Y)))
					for (const int32 Item : *Cell) if (!Visit(Item)) return;
	}

	SIZE_T GetAllocatedSize() const
	{
		SIZE_T Bytes = Cells.GetAllocatedSize();
		for (const TPair<FIntPoint, FCell>& Pair : Cells) Bytes += Pair.Value.GetAllocatedSize();
		return Bytes;
	}

private:
	using FCell = TArray<int32, TInlineAllocator<8>>;

	FIntPoint CellOf(const FVector& Location) const
	{
		return FIntPoint(FMath::FloorToInt32(Location.X / CellSize), FMath::FloorToInt32(Location.Y / CellSize));
	}

	double CellSize;
	TMap<FIntPoint, FCell> Cells;
};
