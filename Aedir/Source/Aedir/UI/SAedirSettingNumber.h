#pragma once

#include "CoreMinimal.h"
#include "Settings/AedirSettingsSubsystem.h"
#include "Widgets/SCompoundWidget.h"

class SEditableTextBox;
class SSlider;

// The control of a settings line that takes any number in a range: a brass bar to drag and, beside it, a box to type the
// number in. Both show the value in force every frame; whatever either asks for is clamped to the range before it is passed on.
// Every number line of every settings page is drawn with this one widget.
class AEDIR_API SAedirSettingNumber : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAedirSettingNumber) {}
		SLATE_ARGUMENT(FAedirSettingRange, Range)
		// Length of the bar, so a page can keep its longest line name clear of it.
		SLATE_ARGUMENT_DEFAULT(float, BarWidth) { 220.f };
		// The value in force.
		SLATE_ARGUMENT(TFunction<float()>, Value)
		// A new value from the bar or the box, already clamped to the range.
		SLATE_ARGUMENT(TFunction<void(float)>, OnValueChanged)
		SLATE_ARGUMENT(TFunction<FLinearColor()>, TextColor)
		// Whether the line is the selected one, which brightens the knob and the fill.
		SLATE_ARGUMENT(TFunction<bool()>, IsHighlighted)
		// Gets the keyboard back after a number is typed and entered, so the menu's own keys work again.
		SLATE_ARGUMENT(TWeakPtr<SWidget>, FocusAfterTyping)
		// The line's name in the aedir.SettingsLog lines.
		SLATE_ARGUMENT(FString, LogName)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	float ReadValue() const;
	void HandleSliderChanged(float Share);
	void HandleTextCommitted(const FText& Text, ETextCommit::Type CommitType);
	void ShowValue();
	// What the box shows: the number, or the zero word.
	FString FormatBox(float InValue) const;
	bool IsLogOn() const;

	FAedirSettingRange Range;
	TFunction<float()> Value;
	TFunction<void(float)> OnValueChanged;
	TFunction<FLinearColor()> TextColor;
	TFunction<bool()> IsHighlighted;
	TWeakPtr<SWidget> FocusAfterTyping;
	FString LogName;
	float BarWidth = 220.f;

	TSharedPtr<SSlider> Slider;
	TSharedPtr<SEditableTextBox> Box;
	// What the box shows while it is not being typed in.
	FString ShownText;
	bool bPlaceLogged = false;
};
