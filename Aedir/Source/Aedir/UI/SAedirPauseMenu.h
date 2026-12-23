#pragma once

#include "CoreMinimal.h"
#include "Audio/AedirUISoundTable.h"
#include "Net/AedirSaveSubsystem.h"
#include "UI/SAedirMenu.h"
#include "Widgets/SCompoundWidget.h"

class SScrollBox;
class SVerticalBox;
class UWorld;

enum class EAedirPauseTab : uint8
{
	Options,
	Journal,
	Count
};

// Pages of the Options tab that can also be opened directly.
enum class EAedirPausePage : uint8
{
	Main,
	Settings,
	SaveList,
	LoadList,
	Exit,
	SettingsGraphics,
	SettingsAudio,
	SettingsGameplay,
	SettingsInterface
};

// Esc menu: an Options tab with save, load, settings and quit, and a Journal tab with the quest list.
// Save and Load open a list of the saves on disk, every overwrite, load, delete and quit asks first.
class SAedirPauseMenu : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAedirPauseMenu)
	{}
		SLATE_ARGUMENT(TWeakObjectPtr<UWorld>, World)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetTab(int32 NewTab);
	int32 GetTab() const { return CurrentTab; }

	// From the title screen: only the settings, and backing out of them closes the menu.
	void OpenSettingsOnly();
	void GoToPage(EAedirPausePage NewPage);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	enum class EConfirm : uint8
	{
		None,
		Quit,
		Overwrite,
		Load,
		Delete
	};

	bool bSettingsOnly = false;
	TArray<FAedirMenuRow> BuildRows() const;
	TArray<FAedirMenuLine> BuildDetailLines(const TArray<FAedirMenuRow>& NewRows) const;
	void RefreshView(bool bForce);
	void RebuildList();
	void MoveSelection(int32 Delta);
	void ActivateSelected();
public:
	// Test helper: activates the first row whose name starts with this.
	void ChooseRowNamed(const FString& Name);
private:
	void Activate(int32 Action);
	void ActivateSaveRow(const FAedirSaveInfo& Entry);
	void Notify(const FString& Message) const;
	void PlaySound(EAedirUISound Sound) const;
	void PlayTabSound(int32 NewTab) const;
	void RefreshSaveEntries();

	void QuickSave();
	void SaveToNewSlot();
	bool IsOptionPage() const;
	void GoBack();
	void StepSelectedOption(int32 Delta);

	void AskConfirm(EConfirm Kind, const FString& Slot);
	void AnswerConfirm(bool bYes);
	void AskDeleteSelected();
	const FAedirSaveInfo* GetRowSave(int32 RowIndex) const;
	bool IsConfirmOpen() const { return Confirm != EConfirm::None; }
	FText GetConfirmPrompt() const;
	FText GetConfirmDetail() const;
	FText GetHintText() const;
	FText GetTitleText() const;
	TSharedRef<SWidget> MakeConfirmButton(const TCHAR* Label, bool bYes);
	// The control at the right of a settings row: arrows for two values, a drop-down for more.
	TSharedRef<SWidget> MakeOptionControl(int32 RowIndex, int32 OptionIndex);
	TSharedRef<SWidget> MakeOptionArrow(int32 RowIndex, int32 OptionIndex, int32 Delta);
	TSharedRef<SWidget> MakeOptionDropDown(int32 OptionIndex);
	void ToggleDropDown(int32 OptionIndex);
	void PickDropDownValue(int32 ValueIndex);

	float GetRowMarker(int32 Index) const;
	FLinearColor GetRowTextColor(int32 Index) const;

	TWeakObjectPtr<UWorld> World;
	FSimpleDelegate CloseDelegate;

	int32 CurrentTab = 0;
	EAedirPausePage Page = EAedirPausePage::Main;
	int32 SelectedRow = 0;
	// Length of the bars of the number lines on the open settings page, worked out when its rows are built.
	float NumberBarWidth = 0.f;
	TArray<FAedirMenuRow> Rows;
	TArray<FAedirMenuLine> Lines;
	TArray<TSharedPtr<SWidget>> RowWidgets;

	// The settings option whose list of values is open, and the value the cursor is on.
	int32 OpenDropDown = INDEX_NONE;
	int32 DropDownCursor = 0;
	TArray<TSharedPtr<SWidget>> DropDownWidgets;

	// Filled when a page opens and after each save or delete. Reading it from disk every frame would stall the game.
	TArray<FAedirSaveInfo> SaveEntries;

	EConfirm Confirm = EConfirm::None;
	FString ConfirmSlot;
	bool bConfirmYesSelected = false;

	TSharedPtr<SScrollBox> ListScroll;
	TSharedPtr<SVerticalBox> ListBox;
	TSharedPtr<SVerticalBox> DetailBox;
};
