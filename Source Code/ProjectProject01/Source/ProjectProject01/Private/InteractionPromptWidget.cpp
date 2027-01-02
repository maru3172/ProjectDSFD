// Fill out your copyright notice in the Description page of Project Settings.


#include "InteractionPromptWidget.h"
#include "ProjectDFSDUITheme.h"

#include "Components/TextBlock.h"
#include "Blueprint/WidgetTree.h"
#include "ProjectCaseProps.h"
#include "ProjectGamepad.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> UInteractionPromptWidget::RebuildWidget()
{
	if (IsDesignTime()) return Super::RebuildWidget();
	return SNew(SVerticalBox)
		// Below the middle, so what the player looks at stays in view.
		+ SVerticalBox::Slot().FillHeight(.63f)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			ProjectCaseProps::LabelTape(SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
				[ProjectCaseProps::KeyCap(TAttribute<FText>::CreateLambda([this] { return KeyLabel; }), 17)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[SNew(STextBlock).Text_Lambda([this] { return Prompt; }).Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 19))
					.ColorAndOpacity(ProjectDFSDUI::Text()).ShadowOffset(FVector2D(0, 1)).ShadowColorAndOpacity(FLinearColor(0, 0, 0, .85f))])
		]
		+ SVerticalBox::Slot().FillHeight(.37f);
}


void UInteractionPromptWidget::ShowInteractionPrompt(const FText& ItemName)
{
	if (IsValid(ItemNameText))
	{
		// Texts that name the key ("F 키: …") name the pad button while a pad is in use.
		const UProjectGamepadSubsystem* PadForText = UProjectGamepadSubsystem::Get(this);
		ItemNameText->SetText(PadForText && PadForText->IsUsingGamepad()
			? FText::FromString(ItemName.ToString().Replace(TEXT("F 키"), *PadForText->PadLabel(EProjectPadAction::Interact))) : ItemName);
		ItemNameText->SetColorAndOpacity(ProjectDFSDUI::Text());
		ItemNameText->SetShadowColorAndOpacity(FLinearColor(0,0,0,.85f));
		ItemNameText->SetShadowOffset(FVector2D(0,1));
	}
	// The key letter is a fixed text block in the widget Blueprint ("F"): show the pad button instead while a pad is in use
	// (Docs/Gamepad.md 6).
	if (!KeyText.IsValid() && WidgetTree)
		WidgetTree->ForEachWidget([this](UWidget* Widget)
		{
			if (UTextBlock* Text = Cast<UTextBlock>(Widget); Text && Text != ItemNameText && Text->GetText().ToString().TrimStartAndEnd() == TEXT("F")) KeyText = Text;
		});
	if (UTextBlock* Key = KeyText.Get())
	{
		const UProjectGamepadSubsystem* Pad = UProjectGamepadSubsystem::Get(this);
		Key->SetText(FText::FromString(Pad && Pad->IsUsingGamepad() ? Pad->PadLabel(EProjectPadAction::Interact) : FString(TEXT("F"))));
	}
	
	{
		// The key is on its own cap, so a text that begins with "F 키: " does not say it twice.
		const UProjectGamepadSubsystem* Pad = UProjectGamepadSubsystem::Get(this);
		KeyLabel = FText::FromString(Pad && Pad->IsUsingGamepad() ? Pad->PadLabel(EProjectPadAction::Interact) : FString(TEXT("F")));
		FString Words = ItemName.ToString();
		if (Words.RemoveFromStart(TEXT("F 키"))) { Words.TrimStartInline(); Words.RemoveFromStart(TEXT(":")); Words.TrimStartInline(); }
		if (!Prompt.ToString().Equals(Words)) Prompt = FText::FromString(Words);
	}

	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UInteractionPromptWidget::HideInteractionPrompt()
{
	SetVisibility(ESlateVisibility::Collapsed);
}
