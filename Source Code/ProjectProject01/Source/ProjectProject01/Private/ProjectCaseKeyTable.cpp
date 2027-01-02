#include "ProjectCaseKeyTable.h"

#include "ProjectCaseProps.h"
#include "ProjectDFSDUITheme.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

TArray<UProjectCaseKeyTable::FEntry> UProjectCaseKeyTable::Parse(const FString& Lines)
{
	TArray<FEntry> Entries;
	TArray<FString> Rows; Lines.ParseIntoArrayLines(Rows);
	for (const FString& Row : Rows)
	{
		TArray<FString> Parts; Row.ParseIntoArray(Parts, TEXT(" | "));
		for (const FString& Part : Parts)
		{
			FString Key, Action;
			if (!Part.Split(TEXT(" : "), &Key, &Action))
			{
				// A line without a key explains the entry above it; the heading above the first key is not needed in a table.
				if (!Entries.IsEmpty()) Entries.Last().Notes.Add(Part.TrimStartAndEnd());
				continue;
			}
			FEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.Action = Action.TrimStartAndEnd();
			Key.TrimStartAndEndInline();
			TArray<FString> Each; Key.ParseIntoArray(Each, TEXT("/"));
			// "W/A/S/D" is four keys; "좌/우 방향키" is one name.
			bool bSeveral = Each.Num() > 2 || Key.Contains(TEXT(" / "));
			if (bSeveral) for (FString& Name : Each) Entry.Keys.Add(Name.TrimStartAndEnd());
			else Entry.Keys.Add(Key);
		}
	}
	return Entries;
}

void UProjectCaseKeyTable::SetKeys(const FString& Lines)
{
	if (Source.Equals(Lines, ESearchCase::CaseSensitive)) return;
	Source = Lines;
	Fill();
}

TSharedRef<SWidget> UProjectCaseKeyTable::RebuildWidget()
{
	SAssignNew(Host, SBox);
	Fill();
	return Host.ToSharedRef();
}

void UProjectCaseKeyTable::ReleaseSlateResources(const bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);
	Host.Reset();
}

void UProjectCaseKeyTable::Fill()
{
	if (!Host) return;
	const TArray<FEntry> Entries = Parse(Source);
	int32 Longest = 0;
	for (const FEntry& Entry : Entries) Longest = FMath::Max3(Longest, Entry.Action.Len(), Entry.Notes.IsEmpty() ? 0 : 99);
	const int32 Columns = Longest > 24 ? 1 : 2, PerColumn = FMath::DivideAndRoundUp(Entries.Num(), Columns);
	const TSharedRef<SGridPanel> Grid = SNew(SGridPanel);
	for (int32 Column = 0; Column < Columns; ++Column) Grid->SetColumnFill(Column * 2 + 1, 1.f);
	for (int32 Index = 0; Index < Entries.Num(); ++Index)
	{
		const FEntry& Entry = Entries[Index];
		const int32 Column = (Index / FMath::Max(1, PerColumn)) * 2, Row = Index % FMath::Max(1, PerColumn);
		const TSharedRef<SHorizontalBox> Keys = SNew(SHorizontalBox);
		for (const FString& Key : Entry.Keys) Keys->AddSlot().AutoWidth().Padding(0, 0, 4, 0)[ProjectCaseProps::KeyCap(FText::FromString(Key), 15)];
		const TSharedRef<SVerticalBox> Words = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[SNew(STextBlock).Text(FText::FromString(Entry.Action)).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 18)).ColorAndOpacity(ProjectDFSDUI::Text()).AutoWrapText(true)];
		for (const FString& Note : Entry.Notes)
			Words->AddSlot().AutoHeight().Padding(0, 2, 0, 0)[SNew(STextBlock).Text(FText::FromString(Note)).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 15)).ColorAndOpacity(FLinearColor(.62f, .62f, .62f)).AutoWrapText(true)];
		Grid->AddSlot(Column, Row).Padding(Column ? 26 : 0, 6, 14, 6).HAlign(HAlign_Left).VAlign(VAlign_Top)[Keys];
		Grid->AddSlot(Column + 1, Row).Padding(0, 7, 0, 6).VAlign(VAlign_Top)[Words];
	}
	Host->SetContent(Grid);
}
