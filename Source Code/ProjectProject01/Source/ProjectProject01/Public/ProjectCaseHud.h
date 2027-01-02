#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/ContentWidget.h"
#include "ProjectCaseHud.generated.h"

/** What a small panel at the edge of the screen looks like during a match. */
UENUM()
enum class EProjectCasePanel : uint8
{
	Tape,      // one typed line on label tape: notices
	Cassette,  // voice: a cassette beside the words, its frame says whether it is recording
	Checklist, // the mannequin player's status sheet
	Manual,    // a taped-up page of the manual that can be clicked through to, with its own heading
	Pass,      // a punched entry card: one person in a room
	Notice,    // a page of the staff manual taped up: game rules
};

/**
 * Edge panels for play: dark enough to read over any scene, small, and never in the middle of the view. What matters is told by words,
 * weight and frame together; colour only supports it.
 */
UCLASS()
class PROJECTPROJECT01_API UProjectCasePanel final : public UContentWidget
{
	GENERATED_BODY()
public:
	EProjectCasePanel Kind = EProjectCasePanel::Tape;
	FMargin Padding = FMargin(16, 9);
	FString Heading, FormNumber; // Manual only.

	enum class EState : uint8 { Idle, Live, Waiting };
	/** Live: a heavy bright frame and a filled mark. Waiting: a broken frame. Idle: a thin one. */
	void SetState(EState InState);
	EState GetState() const { return State; }
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void ReleaseSlateResources(bool bReleaseChildren) override;
	virtual UClass* GetSlotClass() const override { return UPanelSlot::StaticClass(); }
private:
	EState State = EState::Idle;
	TSharedPtr<class SProjectCasePanel> Box;
};

/** Faint corner marks of an old camcorder. Nothing in the middle, nothing that moves, and it never takes input. */
UCLASS()
class PROJECTPROJECT01_API UProjectCaseViewfinder final : public UUserWidget
{
	GENERATED_BODY()
protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
};
