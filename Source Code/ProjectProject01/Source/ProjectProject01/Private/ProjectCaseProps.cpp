#include "ProjectCaseProps.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "ProjectCasePaper.h"
#include "ProjectDFSDUITheme.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Text/STextBlock.h"

namespace ProjectCasePropsDetail
{
	struct FMesh
	{
		const FGeometry& Geometry;
		FLinearColor Tint;
		TArray<FSlateVertex> Vertices;
		TArray<SlateIndex> Indices;

		int32 Add(const FVector2D& P, const FLinearColor& Colour)
		{
			return Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(),
				FVector2f(P), FVector2f(.5f, .5f), (Colour * Tint).ToFColor(true)));
		}
		void Triangle(const int32 A, const int32 B, const int32 C) { Indices.Append({SlateIndex(A), SlateIndex(B), SlateIndex(C)}); }
		void Convex(TConstArrayView<FVector2D> Points, const FLinearColor& Colour)
		{
			if (Points.Num() < 3) return;
			const int32 First = Add(Points[0], Colour);
			for (int32 Index = 1; Index < Points.Num(); ++Index) Add(Points[Index], Colour);
			for (int32 Index = 1; Index + 1 < Points.Num(); ++Index) Triangle(First, First + Index, First + Index + 1);
		}
		void Draw(FSlateWindowElementList& Out, const int32 Layer)
		{
			if (Vertices.IsEmpty() || !FSlateApplication::IsInitialized()) return;
			const auto Resource = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
			FSlateDrawElement::MakeCustomVerts(Out, Layer, Resource, Vertices, Indices, nullptr, 0, 0);
		}
	};

	/** Smooth repeatable noise, 0 to 1, for an edge that burnt unevenly. */
	struct FBurn
	{
		float Table[64];
		explicit FBurn(const int32 Seed) { FRandomStream Random(Seed); for (float& Value : Table) Value = Random.FRand(); }
		float Smooth(const float X) const
		{
			const int32 Whole = FMath::FloorToInt32(X);
			const float F = X - Whole, S = F * F * (3.f - 2.f * F);
			return FMath::Lerp(Table[Whole & 63], Table[(Whole + 1) & 63], S);
		}
		float At(const float X) const { return Smooth(X) * .55f + Smooth(X * 2.7f + 11.f) * .30f + Smooth(X * 6.1f + 29.f) * .15f; }
	};

	FVector2D Turn(const FVector2D& P, const FVector2D& Centre, const float Degrees)
	{
		if (Degrees == 0.f) return P;
		float Sine = 0, Cosine = 1;
		FMath::SinCos(&Sine, &Cosine, FMath::DegreesToRadians(Degrees));
		const FVector2D D = P - Centre;
		return Centre + FVector2D(D.X * Cosine - D.Y * Sine, D.X * Sine + D.Y * Cosine);
	}

	void Line(FSlateWindowElementList& Out, const FGeometry& Geometry, const int32 Layer, const TArray<FVector2D>& Points, const FLinearColor& Colour, const float Width)
	{
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Colour, true, Width);
	}
}

using namespace ProjectCasePropsDetail;

FLinearColor ProjectCaseProps::StampRed() { return FLinearColor(.74f, .22f, .15f, 1); }
FLinearColor ProjectCaseProps::StampPale() { return FLinearColor(.58f, .66f, .62f, 1); }

void ProjectCaseProps::PaintBurntSheet(FSlateWindowElementList& Out, const FGeometry& Geometry, const int32 Layer, const FVector2D Origin, const FVector2D Size,
	const float Scale, const FLinearColor Paper, const FLinearColor Tint, const int32 Seed, const float Depth, const float AngleDegrees)
{
	if (Size.X < 24 || Size.Y < 16) return;
	const FBurn Edge(Seed), Soot(Seed + 17), Ember(Seed + 41);
	const FVector2D Centre = Origin + Size * .5f;
	// A small sheet burns less, so the ground behind its text stays whole.
	const float Burnt = FMath::Min(Depth * Scale, float(FMath::Min(Size.X, Size.Y)) * .10f);
	const float Band = Burnt * 2.1f, Corner = Burnt * 1.7f;
	const FLinearColor Char(.0085f, .0076f, .0070f, Paper.A);

	TArray<FVector2D> Outer, Inner;
	TArray<float> Glow;
	float Walked = 0;
	for (int32 Side = 0; Side < 4; ++Side)
	{
		const bool bAcross = Side % 2 == 0;
		const float Length = float(bAcross ? Size.X : Size.Y);
		const FVector2D Start = Origin + FVector2D(Side == 1 || Side == 2 ? Size.X : 0, Side >= 2 ? Size.Y : 0);
		const FVector2D Along = Side == 0 ? FVector2D(1, 0) : Side == 1 ? FVector2D(0, 1) : Side == 2 ? FVector2D(-1, 0) : FVector2D(0, -1);
		const FVector2D Inward(-Along.Y, Along.X);
		const int32 Steps = FMath::Clamp(FMath::CeilToInt32(Length / FMath::Max(3.f, 9.f * Scale)), 3, 260);
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const float T = float(Step) / Steps, Noise = Edge.At(Walked + T * Length / (34.f * Scale));
			const float Eaten = Burnt * (.12f + 1.15f * FMath::Square(Noise));
			const float Fade = Eaten + Band * (.45f + .9f * Soot.At(Walked + T * Length / (52.f * Scale)));
			Outer.Add(Start + Along * FMath::Lerp(Corner, Length - Corner, T) + Inward * Eaten);
			Inner.Add(Start + Along * FMath::Lerp(Corner + Band, Length - Corner - Band, T) + Inward * Fade);
			Glow.Add(Ember.At(Walked + T * Length / (21.f * Scale)));
		}
		Walked += Length / (34.f * Scale) + 7.f;
	}
	for (FVector2D& P : Outer) P = Turn(P, Centre, AngleDegrees);
	for (FVector2D& P : Inner) P = Turn(P, Centre, AngleDegrees);

	FMesh Mesh{Geometry, Tint, {}, {}};
	const int32 Count = Outer.Num(), Middle = Mesh.Add(Centre, Paper);
	const int32 InnerAt = Mesh.Vertices.Num();
	for (const FVector2D& P : Inner) Mesh.Add(P, Paper);
	const int32 OuterAt = Mesh.Vertices.Num();
	for (const FVector2D& P : Outer) Mesh.Add(P, Char);
	const int32 FringeAt = Mesh.Vertices.Num();
	for (const FVector2D& P : Outer) Mesh.Add(P + (P - Centre).GetSafeNormal() * 1.2f * Scale, Char.CopyWithNewOpacity(0));
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const int32 Next = (Index + 1) % Count;
		Mesh.Triangle(Middle, InnerAt + Index, InnerAt + Next);
		Mesh.Triangle(InnerAt + Index, OuterAt + Index, OuterAt + Next); Mesh.Triangle(InnerAt + Index, OuterAt + Next, InnerAt + Next);
		Mesh.Triangle(OuterAt + Index, FringeAt + Index, FringeAt + Next); Mesh.Triangle(OuterAt + Index, FringeAt + Next, OuterAt + Next);
	}
	// Ash that settled along the burnt band.
	FRandomStream Random(Seed + 73);
	const int32 Flakes = FMath::Clamp(int32((Size.X + Size.Y) / (34.f * Scale)), 4, 70);
	for (int32 Index = 0; Index < Flakes; ++Index)
	{
		const int32 At = Random.RandRange(0, Count - 1);
		const FVector2D P = FMath::Lerp(Outer[At], Inner[At], Random.FRandRange(.15f, 1.f));
		const float R = Random.FRandRange(.8f, 2.3f) * Scale, Shade = Random.FRandRange(.10f, .26f), Angle = Random.FRandRange(0.f, 90.f);
		const FVector2D Points[] = {Turn(P + FVector2D(-R, -R * .5f), P, Angle), Turn(P + FVector2D(R, -R * .7f), P, Angle), Turn(P + FVector2D(R * .8f, R * .6f), P, Angle), Turn(P + FVector2D(-R * .6f, R * .7f), P, Angle)};
		Mesh.Convex(Points, FLinearColor(Shade, Shade, Shade, Random.FRandRange(.25f, .6f)));
	}
	Mesh.Draw(Out, Layer);

	// A rim of grey ash follows the whole edge, so the paper ends somewhere even on a black ground.
	{
		TArray<FVector2D> Rim = Outer; Rim.Add(Outer[0]);
		Line(Out, Geometry, Layer, Rim, FLinearColor(.105f, .100f, .096f, .55f) * Tint, 1.1f * Scale);
	}
	// What is left of the glow: short, dull remains that never change.
	TArray<FVector2D> Run;
	auto Flush = [&]
	{
		if (Run.Num() > 2)
		{
			Line(Out, Geometry, Layer, Run, FLinearColor(.120f, .030f, .014f, .55f) * Tint, 3.f * Scale);
			Line(Out, Geometry, Layer, Run, FLinearColor(.270f, .074f, .032f, .60f) * Tint, 1.f * Scale);
		}
		Run.Reset();
	};
	for (int32 Index = 0; Index < Count; ++Index) { if (Glow[Index] > .72f) Run.Add(Outer[Index]); else Flush(); }
	Flush();
}

void ProjectCaseProps::PaintClip(FSlateWindowElementList& Out, const FGeometry& Geometry, const int32 Layer, const FVector2D At, const float Scale, const float AngleDegrees, const FLinearColor Tint)
{
	TArray<FVector2D> Points;
	auto Arc = [&](const FVector2D Centre, const float Radius, const float From, const float To)
	{
		for (int32 Step = 0; Step <= 7; ++Step)
		{
			const float A = FMath::DegreesToRadians(FMath::Lerp(From, To, Step / 7.f));
			Points.Add(Centre + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Radius);
		}
	};
	Points.Add({4, 13}); Arc({8, 31}, 4.f, 180, 0); Arc({6.5f, 6}, 5.5f, 0, -180); Arc({7, 36}, 6.f, 180, 0); Points.Add({13, 12});
	for (FVector2D& P : Points) P = Turn(At + P * Scale, At + FVector2D(7, 20) * Scale, AngleDegrees);
	TArray<FVector2D> Shadow = Points;
	for (FVector2D& P : Shadow) P += FVector2D(1.6f, 2.f) * Scale;
	Line(Out, Geometry, Layer, Shadow, FLinearColor(0, 0, 0, .55f) * Tint, 2.4f * Scale);
	Line(Out, Geometry, Layer + 1, Points, FLinearColor(.26f, .265f, .27f, 1) * Tint, 2.1f * Scale);
	Line(Out, Geometry, Layer + 1, Points, FLinearColor(.50f, .51f, .52f, .7f) * Tint, .7f * Scale);
	// Rust in patches along the wire, and the stain it left on the sheet.
	const FBurn Rust(int32(At.X * 7 + At.Y * 3));
	for (int32 Index = 0; Index + 1 < Points.Num(); ++Index) if (Rust.At(Index * .55f) > .47f)
		Line(Out, Geometry, Layer + 1, {Points[Index], Points[Index + 1]}, FLinearColor(.235f, .082f, .030f, .9f) * Tint, 2.3f * Scale);
	PaintRustStain(Out, Geometry, Layer, At + FVector2D(8, 40) * Scale, Scale, Tint, 91);
}

void ProjectCaseProps::PaintRustStain(FSlateWindowElementList& Out, const FGeometry& Geometry, const int32 Layer, const FVector2D Top, const float Scale, const FLinearColor Tint, const int32 Seed)
{
	// Damp drew the rust down the paper: a few narrow runs that thin out.
	FRandomStream Random(Seed + int32(Top.Y));
	FMesh Mesh{Geometry, Tint, {}, {}};
	const FLinearColor Rust(.150f, .052f, .020f, .42f);
	for (int32 Index = 0; Index < 4; ++Index)
	{
		const float X = Random.FRandRange(-8.f, 8.f) * Scale, W = Random.FRandRange(1.5f, 4.f) * Scale, H = Random.FRandRange(16.f, 58.f) * Scale;
		const int32 A = Mesh.Add(Top + FVector2D(X - W, 0), Rust), B = Mesh.Add(Top + FVector2D(X + W, 0), Rust), C = Mesh.Add(Top + FVector2D(X + W * .3f, H), Rust.CopyWithNewOpacity(0));
		Mesh.Triangle(A, B, C);
	}
	Mesh.Draw(Out, Layer);
}

void ProjectCaseProps::PaintDust(FSlateWindowElementList& Out, const FGeometry& Geometry, const int32 Layer, const FVector2D Origin, const FVector2D Size, const float Scale, const FLinearColor Tint, const int32 Seed)
{
	if (Size.X < 60 || Size.Y < 40) return;
	// A film along the upper edge and specks that grow sparse towards the middle, where the text is.
	FRandomStream Random(Seed);
	FMesh Mesh{Geometry, Tint, {}, {}};
	const float Film = FMath::Min(float(Size.Y) * .18f, 46.f * Scale);
	const FLinearColor Near(.36f, .35f, .34f, .085f);
	const int32 A = Mesh.Add(Origin, Near), B = Mesh.Add(Origin + FVector2D(Size.X, 0), Near), C = Mesh.Add(Origin + FVector2D(Size.X, Film), Near.CopyWithNewOpacity(0)), D = Mesh.Add(Origin + FVector2D(0, Film), Near.CopyWithNewOpacity(0));
	Mesh.Triangle(A, B, C); Mesh.Triangle(A, C, D);
	const int32 Specks = FMath::Clamp(int32(Size.X * Size.Y / (5200.f * Scale * Scale)), 8, 240);
	for (int32 Index = 0; Index < Specks; ++Index)
	{
		const float Side = Random.FRand();
		const FVector2D P = Origin + (Side < .5f ? FVector2D(Random.FRand() * Size.X, FMath::Square(Random.FRand()) * Size.Y * .30f)
			: FVector2D(Random.FRand() < .5f ? FMath::Square(Random.FRand()) * 60.f * Scale : Size.X - FMath::Square(Random.FRand()) * 60.f * Scale, Random.FRand() * Size.Y));
		const float R = Random.FRandRange(.5f, 1.4f) * Scale, Shade = Random.FRandRange(.30f, .55f);
		const FVector2D Points[] = {P + FVector2D(-R, 0), P + FVector2D(0, -R * .8f), P + FVector2D(R, R * .3f), P + FVector2D(0, R)};
		Mesh.Convex(Points, FLinearColor(Shade, Shade * .985f, Shade * .96f, Random.FRandRange(.05f, .17f)));
	}
	Mesh.Draw(Out, Layer);
}

void ProjectCaseProps::PaintTapeStrip(FSlateWindowElementList& Out, const FGeometry& Geometry, const int32 Layer, const FVector2D Centre, const FVector2D Size, const float AngleDegrees, const FLinearColor Tint)
{
	// Torn across its short ends, a little lighter than what it holds down.
	constexpr int32 Teeth = 5;
	TArray<FVector2D> Left, Right;
	for (int32 Index = 0; Index <= Teeth; ++Index)
	{
		const float Y = -Size.Y * .5f + Size.Y * Index / Teeth, Bite = Index % 2 ? Size.Y * .11f : 0.f;
		Left.Add(Turn(Centre + FVector2D(-Size.X * .5f + Bite, Y), Centre, AngleDegrees));
		Right.Add(Turn(Centre + FVector2D(Size.X * .5f - Bite, Y), Centre, AngleDegrees));
	}
	FMesh Mesh{Geometry, Tint, {}, {}};
	const FLinearColor Near(.30f, .30f, .295f, .34f), Far(.20f, .20f, .20f, .22f);
	for (int32 Index = 0; Index < Teeth; ++Index)
	{
		const int32 A = Mesh.Add(Left[Index], Near), B = Mesh.Add(Right[Index], Far), C = Mesh.Add(Right[Index + 1], Near), D = Mesh.Add(Left[Index + 1], Far);
		Mesh.Triangle(A, B, C); Mesh.Triangle(A, C, D);
	}
	Mesh.Draw(Out, Layer);
}

void ProjectCaseProps::PaintHoles(FSlateWindowElementList& Out, const FGeometry& Geometry, const int32 Layer, const FVector2D Top, const float Height, const float Scale, const FLinearColor Tint, const int32 Count)
{
	FMesh Mesh{Geometry, Tint, {}, {}};
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector2D Centre = Top + FVector2D(0, Height * (Index + .5f) / FMath::Max(1, Count));
		auto Disc = [&](const float Radius, const FLinearColor& Colour)
		{
			TArray<FVector2D> Points;
			for (int32 Step = 0; Step < 20; ++Step) Points.Add(Centre + FVector2D(FMath::Cos(Step * PI / 10), FMath::Sin(Step * PI / 10)) * Radius * Scale);
			Mesh.Convex(Points, Colour);
		};
		Disc(11.f, FLinearColor(.105f, .048f, .026f, .85f)); Disc(9.5f, FLinearColor(.150f, .135f, .125f, 1)); Disc(8.3f, FLinearColor(.120f, .060f, .034f, 1)); Disc(6.8f, FLinearColor(.004f, .004f, .004f, 1));
	}
	for (int32 Index = 0; Index < Count; ++Index) PaintRustStain(Out, Geometry, Layer, Top + FVector2D(0, Height * (Index + .5f) / FMath::Max(1, Count) + 7.f * Scale), Scale, Tint, 300 + Index);
	Mesh.Draw(Out, Layer);
}

void ProjectCaseProps::PaintFloorPlan(FSlateWindowElementList& Out, const FGeometry& Geometry, const int32 Layer, const FVector2D Origin, const FVector2D Size, const float Scale, const FLinearColor Ink, const int32 Seed)
{
	if (Size.X < 120 || Size.Y < 80) return;
	FRandomStream Random(Seed);
	auto At = [&](const double X, const double Y) { return Origin + FVector2D(Size.X * X, Size.Y * Y); };
	auto Box = [&](const double X0, const double Y0, const double X1, const double Y1, const float Width, const float Alpha = 1.f)
	{ Line(Out, Geometry, Layer, {At(X0, Y0), At(X1, Y0), At(X1, Y1), At(X0, Y1), At(X0, Y0)}, Ink.CopyWithNewOpacity(Ink.A * Alpha), Width * Scale); };
	Box(0, 0, 1, 1, 2.2f); Box(.012, .02, .988, .98, .8f, .6f);
	// Shop units along the walls, each with a shutter mark on its open side.
	for (int32 Row = 0; Row < 2; ++Row)
	{
		double X = .03;
		while (X < .93)
		{
			const double W = FMath::Min(double(Random.FRandRange(.09f, .17f)), .97 - X), Y0 = Row ? .74 : .04, Y1 = Row ? .96 : .26, Open = Row ? Y0 : Y1;
			Box(X, Y0, X + W, Y1, 1.f, .75f);
			const bool bBroken = Random.FRand() < .3f;
			for (double S = X + .012; S < X + W - .012; S += .010)
				Line(Out, Geometry, Layer, {At(S, Open - .008), At(S + (bBroken ? .006 : 0), Open + .014)}, Ink.CopyWithNewOpacity(Ink.A * .8f), .8f * Scale);
			X += W + .014;
		}
	}
	// Columns, then two pairs of escalators in the middle.
	for (int32 Column = 0; Column < 9; ++Column) for (int32 Row = 0; Row < 2; ++Row)
	{ const double X = .07 + Column * .1075, Y = .36 + Row * .26; Box(X, Y, X + .008, Y + .022, 1.2f); }
	for (const double X : {.30, .62})
	{
		Box(X, .42, X + .10, .58, 1.1f);
		for (int32 Step = 1; Step < 12; ++Step) Line(Out, Geometry, Layer, {At(X + Step * .10 / 12, .42), At(X + Step * .10 / 12, .58)}, Ink.CopyWithNewOpacity(Ink.A * .55f), .7f * Scale);
	}
}

/** Rubber stamp: a double frame and heavy letters, turned a little, with worn spots in the ink. */
class SProjectCaseStamp final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseStamp) : _FontSize(24), _Angle(-6.f), _Struck(false) {}
		SLATE_ATTRIBUTE(FText, Text) SLATE_ATTRIBUTE(FLinearColor, Ink) SLATE_ARGUMENT(int32, FontSize) SLATE_ARGUMENT(float, Angle) SLATE_ARGUMENT(bool, Struck)
	SLATE_END_ARGS()
	void Construct(const FArguments& Args)
	{
		Text = Args._Text; Ink = Args._Ink; Angle = Args._Angle; bStruck = Args._Struck;
		Font = FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), Args._FontSize);
		SetVisibility(EVisibility::HitTestInvisible);
	}
	virtual FVector2D ComputeDesiredSize(float) const override
	{
		const FVector2D Frame = FrameSize();
		const float A = FMath::DegreesToRadians(FMath::Abs(Angle));
		return FVector2D(Frame.X * FMath::Cos(A) + Frame.Y * FMath::Sin(A), Frame.Y * FMath::Cos(A) + Frame.X * FMath::Sin(A)) + FVector2D(4, 4);
	}
	virtual int32 OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool) const override
	{
		if (Text.Get().IsEmpty() || !FSlateApplication::IsInitialized()) return Layer;
		const FLinearColor Colour = Ink.Get() * Style.GetColorAndOpacityTint();
		const FVector2D Frame = FrameSize(), Centre = FVector2D(G.GetLocalSize()) * .5f, Half = Frame * .5f;
		auto Ring = [&](const float Inset, const float Width, const float Alpha)
		{
			const FVector2D H = Half - FVector2D(Inset, Inset);
			TArray<FVector2D> Points{{-H.X, -H.Y}, {H.X, -H.Y}, {H.X, H.Y}, {-H.X, H.Y}, {-H.X, -H.Y}};
			for (FVector2D& P : Points) P = Turn(Centre + P, Centre, Angle);
			Line(Out, G, Layer, Points, Colour.CopyWithNewOpacity(Colour.A * Alpha), Width);
		};
		Ring(1.5f, FMath::Max(2.f, Font.Size * .11f), 1.f); Ring(Font.Size * .24f, FMath::Max(1.f, Font.Size * .035f), .75f);
		const FString Words = Text.Get().ToString();
		const FVector2D TextSize = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Words, Font);
		FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(TextSize, FSlateLayoutTransform(Centre - TextSize * .5f),
			FSlateRenderTransform(FQuat2D(FMath::DegreesToRadians(Angle))), FVector2D(.5f, .5f)), Words, Font, ESlateDrawEffect::None, Colour);
		// Crossed out beside the word, not through it: the word has to be read first.
		if (bStruck) for (const float Side : {-1.f, 1.f})
			Line(Out, G, Layer, {Turn(Centre + FVector2D(Side * (Half.X + Font.Size * .55f), -Half.Y * .55f * Side), Centre, Angle), Turn(Centre + FVector2D(Side * (Half.X - Font.Size * .30f), Half.Y * .55f * Side), Centre, Angle)}, Colour, FMath::Max(2.f, Font.Size * .08f));
		return Layer + 1;
	}
private:
	FVector2D FrameSize() const
	{
		const FVector2D TextSize = FSlateApplication::IsInitialized() ? FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text.Get().ToString(), Font)) : FVector2D(60, 30);
		return TextSize + FVector2D(Font.Size * 1.3f, Font.Size * .55f);
	}
	TAttribute<FText> Text; TAttribute<FLinearColor> Ink; FSlateFontInfo Font; float Angle = -6.f; bool bStruck = false;
};

TSharedRef<SWidget> ProjectCaseProps::Stamp(const TAttribute<FText>& Text, const int32 FontSize, const TAttribute<FLinearColor>& Ink, const float AngleDegrees, const bool bStruck)
{
	return SNew(SProjectCaseStamp).Text(Text).Ink(Ink).FontSize(FontSize).Angle(AngleDegrees).Struck(bStruck);
}

TSharedRef<SWidget> ProjectCaseProps::KeyCap(const TAttribute<FText>& Text, const int32 FontSize)
{
	// The lower edge is thicker, like a key seen from the front.
	static const FSlateRoundedBoxBrush Side(FLinearColor(.045f, .045f, .045f), 2.f, FLinearColor(.36f, .36f, .36f), 1.f), Face(FLinearColor(.085f, .085f, .085f), 2.f);
	return SNew(SBorder).BorderImage(&Side).Padding(FMargin(1, 1, 1, 4))
		[SNew(SBorder).BorderImage(&Face).Padding(FMargin(FontSize * .55f, 1)).HAlign(HAlign_Center)
			[SNew(STextBlock).Text(Text).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), FontSize)).ColorAndOpacity(ProjectDFSDUI::Text())]];
}

/** Draws the strip under its content: dark glossy tape with cut ends and a light top edge. */
class SProjectCaseLabelTape final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseLabelTape) : _Padding(FMargin(16, 7)) {} SLATE_ARGUMENT(FMargin, Padding) SLATE_DEFAULT_SLOT(FArguments, Content) SLATE_END_ARGS()
	void Construct(const FArguments& Args) { ChildSlot.Padding(Args._Padding)[Args._Content.Widget]; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const float W = float(G.GetLocalSize().X), H = float(G.GetLocalSize().Y), Cut = FMath::Min(5.f, H * .18f);
		FMesh Mesh{G, Tint, {}, {}};
		const FVector2D Strip[] = {{Cut, 0}, {W, 0}, {W - Cut, H}, {0, H}};
		Mesh.Convex(Strip, FLinearColor(.010f, .010f, .011f, .90f));
		const FVector2D Shine[] = {{Cut, 0}, {W, 0}, {W - 1, H * .16f}, {Cut - 1, H * .16f}};
		Mesh.Convex(Shine, FLinearColor(.16f, .16f, .165f, .35f));
		Mesh.Draw(Out, Layer);
		Line(Out, G, Layer, {{Cut, 0}, {W, 0}, {W - Cut, H}, {0, H}, {Cut, 0}}, FLinearColor(.30f, .30f, .305f, .8f) * Tint, 1.f);
		return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 1, Style, bEnabled);
	}
};

TSharedRef<SWidget> ProjectCaseProps::LabelTape(TSharedRef<SWidget> Content, const FMargin Padding)
{
	return SNew(SProjectCaseLabelTape).Padding(Padding)[Content];
}

class SProjectCaseEvidenceCard final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseEvidenceCard) : _Seed(1) {} SLATE_ARGUMENT(int32, Seed) SLATE_DEFAULT_SLOT(FArguments, Content) SLATE_END_ARGS()
	void Construct(const FArguments& Args) { Seed = Args._Seed; ChildSlot[Args._Content.Widget]; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const FVector2D Size(G.GetLocalSize());
		ProjectCaseProps::PaintBurntSheet(Out, G, Layer, FVector2D::ZeroVector, Size, 1.f, FLinearColor(.062f, .062f, .062f, 1), Tint, Seed, 7.f);
		ProjectCaseProps::PaintDust(Out, G, Layer + 1, FVector2D(8, 8), Size - FVector2D(16, 16), 1.f, Tint, Seed + 1);
		const int32 Top = SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 3, Style, bEnabled);
		ProjectCaseProps::PaintTapeStrip(Out, G, Top + 1, FVector2D(Size.X * .5, 1), FVector2D(84, 22), Seed % 2 ? -3.f : 2.f, Tint);
		return Top + 2;
	}
private: int32 Seed = 1;
};

TSharedRef<SWidget> ProjectCaseProps::EvidenceCard(TSharedRef<SWidget> Button, const int32 Seed) { return SNew(SProjectCaseEvidenceCard).Seed(Seed)[Button]; }

TSharedRef<SWidget> ProjectCaseProps::BallotBoxes(const int32 Votes, const int32 Voters)
{
	static const FSlateRoundedBoxBrush Empty(FLinearColor(.012f, .012f, .012f), 0.f, FLinearColor(.36f, .36f, .36f), 1.5f), Filled(StampPale(), 0.f, StampPale(), 1.5f);
	const TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 Index = 0; Index < FMath::Clamp(FMath::Max(Voters, Votes), 0, 12); ++Index)
		Row->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 5, 0)[SNew(SBox).WidthOverride(15).HeightOverride(15)[SNew(SImage).Image(Index < Votes ? &Filled : &Empty)]];
	return Row;
}

class SProjectCaseTapeLabel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SProjectCaseTapeLabel) : _Number(1) {} SLATE_ARGUMENT(int32, Number) SLATE_DEFAULT_SLOT(FArguments, Content) SLATE_END_ARGS()
	void Construct(const FArguments& Args) { Number = Args._Number; ChildSlot.Padding(FMargin(96, 10, 16, 10))[Args._Content.Widget]; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& Rect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
	{
		const FLinearColor Tint = Style.GetColorAndOpacityTint();
		const double W = G.GetLocalSize().X, H = G.GetLocalSize().Y;
		const auto* White = FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
		auto Box = [&](const FVector2D& At, const FVector2D& Extent, const FLinearColor& Colour) { FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(Extent, FSlateLayoutTransform(At)), White, ESlateDrawEffect::None, Colour * Tint); };
		// The cassette's black shell, then the paper label on it with a red band and two ruled lines.
		Box(FVector2D::ZeroVector, FVector2D(W, H), FLinearColor(.007f, .007f, .0075f, 1));
		Box(FVector2D(6, 5), FVector2D(W - 12, H - 10), FLinearColor(.046f, .046f, .045f, 1));
		Box(FVector2D(6, 5), FVector2D(74, H - 10), FLinearColor(.080f, .079f, .077f, 1));
		Box(FVector2D(80, 5), FVector2D(3, H - 10), StampBand());
		for (const double Y : {H * .5, H - 12}) Box(FVector2D(92, Y), FVector2D(W - 112, 1), FLinearColor(.11f, .11f, .11f, .7f));
		const FSlateFontInfo Small = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 11);
		FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2D(60, 16), FSlateLayoutTransform(FVector2D(15, H * .5 - 21))), FString(TEXT("녹화 기록")), Small, ESlateDrawEffect::None, FLinearColor(.62f, .62f, .62f) * Tint);
		FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2D(60, 26), FSlateLayoutTransform(FVector2D(15, H * .5 - 5))), FString::Printf(TEXT("%02d"), Number), ProjectDFSDUI::Mono(19), ESlateDrawEffect::None, FLinearColor(.88f, .88f, .88f) * Tint);
		return SCompoundWidget::OnPaint(Args, G, Rect, Out, Layer + 2, Style, bEnabled);
	}
private:
	static FLinearColor StampBand() { return FLinearColor(.36f, .10f, .07f, 1); }
	int32 Number = 1;
};

TSharedRef<SWidget> ProjectCaseProps::TapeLabel(const int32 Number, TSharedRef<SWidget> Content)
{
	return SNew(SProjectCaseTapeLabel).Number(Number)[Content];
}

TSharedRef<SWidget> ProjectCaseProps::Sheet(TSharedRef<SWidget> Content, const FMargin Padding, const int32 Seed, const float Depth)
{
	return SNew(SProjectCaseSheet).Padding(Padding).Seed(Seed).Depth(Depth)[Content];
}
