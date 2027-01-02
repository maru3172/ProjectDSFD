#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Layout/Margin.h"
#include "Misc/Attribute.h"

class SWidget;
class FSlateWindowElementList;
struct FGeometry;

/**
 * The things found in the burnt store that every screen is made of: charred paper, clips, sticky tape, rubber stamps, the staff
 * manual's punched holes, the floor plan, key caps and embossed label tape. All of it is static Slate geometry from a fixed seed:
 * no texture files, no timers, nothing that blinks. Decoration stays on edges and margins; the ground behind text is plain.
 */
namespace ProjectCaseProps
{
	/** Stamp and warning red that keeps at least 3:1 against the paper. */
	PROJECTPROJECT01_API FLinearColor StampRed();
	/** Pale ink for a good outcome. Always used together with different words and a different frame, never as the only sign. */
	PROJECTPROJECT01_API FLinearColor StampPale();

	/** A sheet whose edge the fire has eaten: uneven outline, soot that fades inward, broken ember line, ash. Depth is how far it burnt, in px. */
	PROJECTPROJECT01_API void PaintBurntSheet(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, FVector2D Origin, FVector2D Size,
		float Scale, FLinearColor Paper, FLinearColor Tint, int32 Seed, float Depth = 9.f, float AngleDegrees = 0.f);
	PROJECTPROJECT01_API void PaintClip(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, FVector2D At, float Scale, float AngleDegrees, FLinearColor Tint);
	/** Rust drawn down the paper by damp, below anything made of metal. */
	PROJECTPROJECT01_API void PaintRustStain(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, FVector2D Top, float Scale, FLinearColor Tint, int32 Seed);
	/** Dust that settled: a thin film along the upper edge and specks that avoid the middle. */
	PROJECTPROJECT01_API void PaintDust(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, FVector2D Origin, FVector2D Size, float Scale, FLinearColor Tint, int32 Seed);
	PROJECTPROJECT01_API void PaintTapeStrip(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, FVector2D Centre, FVector2D Size, float AngleDegrees, FLinearColor Tint);
	/** Binder holes of the staff manual, down one edge. */
	PROJECTPROJECT01_API void PaintHoles(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, FVector2D Top, float Height, float Scale, FLinearColor Tint, int32 Count = 3);
	/** Thin plan of a shop floor: outer walls, columns, escalators and shutter marks. */
	PROJECTPROJECT01_API void PaintFloorPlan(FSlateWindowElementList& Out, const FGeometry& Geometry, int32 Layer, FVector2D Origin, FVector2D Size, float Scale, FLinearColor Ink, int32 Seed);

	/** A rubber stamp, slightly turned. bStruck adds the line that crosses out a lost person. */
	PROJECTPROJECT01_API TSharedRef<SWidget> Stamp(const TAttribute<FText>& Text, int32 FontSize, const TAttribute<FLinearColor>& Ink, float AngleDegrees = -6.f, bool bStruck = false);
	/** A keyboard key as printed in the manual's control table. */
	PROJECTPROJECT01_API TSharedRef<SWidget> KeyCap(const TAttribute<FText>& Text, int32 FontSize = 14);
	/** Embossed label tape: white raised letters on a dark strip, readable over any scene. */
	PROJECTPROJECT01_API TSharedRef<SWidget> LabelTape(TSharedRef<SWidget> Content, FMargin Padding = FMargin(16, 7));
	/** The label on the spine of a video tape: number, hand-ruled lines, and what was recorded. */
	PROJECTPROJECT01_API TSharedRef<SWidget> TapeLabel(int32 Number, TSharedRef<SWidget> Content);
	/** A card of evidence to choose from: burnt paper held by tape, lit frame on hover, heavy pale frame once chosen. */
	PROJECTPROJECT01_API TSharedRef<SWidget> EvidenceCard(TSharedRef<SWidget> Button, int32 Seed);
	/** Votes as boxes on a ballot: one box per voter, the filled ones are votes. */
	PROJECTPROJECT01_API TSharedRef<SWidget> BallotBoxes(int32 Votes, int32 Voters);
	/** One burnt sheet around a widget. */
	PROJECTPROJECT01_API TSharedRef<SWidget> Sheet(TSharedRef<SWidget> Content, FMargin Padding, int32 Seed, float Depth = 7.f);
}
