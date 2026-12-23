#include "UI/SAedirSettingNumber.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Styling/CoreStyle.h"
#include "UI/AedirUIStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// The bar: a dark groove with a thin worn-brass rim, filled with brass up to the value, faint notches at the quarters,
	// and a round ivory knob ringed in dark metal.
	constexpr float NumberSliderHeight = 22.f;
	constexpr float NumberSliderGrooveHeight = 8.f;
	constexpr float NumberSliderKnobSize = 16.f;
	constexpr float NumberSliderNotchHeight = 12.f;
	// The box beside it: the same groove, the number (or the zero word, "Off") in it, the unit after it. The unit
	// column has one width, so every bar of a page lines up.
	constexpr float NumberBoxWidth = 70.f;
	constexpr float NumberBoxGap = 8.f;
	constexpr float NumberUnitGap = 4.f;
	constexpr float NumberUnitWidth = 26.f;
	constexpr float NumberFontSize = 15.f;
	const FLinearColor NumberGroove(0.03f, 0.028f, 0.024f, 0.85f);
	const FLinearColor NumberRim(0.56f, 0.47f, 0.31f, 0.75f);
	const FLinearColor NumberFill(0.80f, 0.63f, 0.33f, 1.f);
	const FLinearColor NumberNotch(0.56f, 0.47f, 0.31f, 0.45f);
	const FLinearColor NumberKnobRing(0.12f, 0.10f, 0.07f, 1.f);
	const FLinearColor NumberBoxTyping(0.06f, 0.05f, 0.04f, 0.95f);

	const FSlateBrush& NumberGrooveBrush()
	{
		static const FSlateRoundedBoxBrush Brush(NumberGroove, NumberSliderGrooveHeight * 0.5f, NumberRim, 1.f);
		return Brush;
	}

	const FSlateBrush& NumberFillBrush()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor::White, NumberSliderGrooveHeight * 0.5f);
		return Brush;
	}

	const FSlateBrush& NumberNotchBrush()
	{
		static const FSlateColorBrush Brush(FLinearColor::White);
		return Brush;
	}

	const FSliderStyle& NumberSliderStyle()
	{
		static FSliderStyle Style = []()
		{
			FSliderStyle Made = FCoreStyle::Get().GetWidgetStyle<FSliderStyle>("Slider");
			// The slider itself draws only the knob; the groove and its fill are drawn under it.
			Made.SetBarThickness(0.f);
			const FSlateNoResource None;
			Made.SetNormalBarImage(None);
			Made.SetHoveredBarImage(None);
			Made.SetDisabledBarImage(None);
			FSlateRoundedBoxBrush Knob(FLinearColor::White, NumberSliderKnobSize * 0.5f, NumberKnobRing, 2.f, FVector2D(NumberSliderKnobSize, NumberSliderKnobSize));
			Made.SetNormalThumbImage(Knob);
			Made.SetHoveredThumbImage(Knob);
			Made.SetDisabledThumbImage(Knob);
			return Made;
		}();
		return Style;
	}

	const FEditableTextBoxStyle& NumberBoxStyle()
	{
		static FEditableTextBoxStyle Style = []()
		{
			FEditableTextBoxStyle Made = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
			const FSlateRoundedBoxBrush Resting(NumberGroove, 3.f, NumberRim, 1.f);
			const FSlateRoundedBoxBrush Typing(NumberBoxTyping, 3.f, NumberFill, 1.f);
			Made.SetBackgroundImageNormal(Resting);
			Made.SetBackgroundImageHovered(Resting);
			Made.SetBackgroundImageReadOnly(Resting);
			Made.SetBackgroundImageFocused(Typing);
			Made.SetBackgroundColor(FSlateColor(FLinearColor::White));
			Made.SetPadding(FMargin(6.f, 1.f));
			Made.SetFont(AedirUIStyle::LightFont(NumberFontSize));
			return Made;
		}();
		return Style;
	}
}

void SAedirSettingNumber::Construct(const FArguments& InArgs)
{
	using namespace AedirUIStyle;

	Range = InArgs._Range;
	Value = InArgs._Value;
	OnValueChanged = InArgs._OnValueChanged;
	TextColor = InArgs._TextColor ? InArgs._TextColor : TFunction<FLinearColor()>([]() { return Ivory; });
	IsHighlighted = InArgs._IsHighlighted ? InArgs._IsHighlighted : TFunction<bool()>([]() { return false; });
	FocusAfterTyping = InArgs._FocusAfterTyping;
	LogName = InArgs._LogName;
	BarWidth = FMath::Max(InArgs._BarWidth, NumberSliderKnobSize * 2.f);

	const auto Share = [this]() { return Range.ToShare(ReadValue()); };
	// The knob's middle runs from half a knob in from one end to half a knob in from the other; the fill follows it.
	const float Travel = BarWidth - NumberSliderKnobSize;
	TSharedRef<SOverlay> Groove = SNew(SOverlay)
		+ SOverlay::Slot().VAlign(VAlign_Center)
		[
			SNew(SBox).HeightOverride(NumberSliderGrooveHeight)
			[
				SNew(SImage).Image(&NumberGrooveBrush())
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(FMargin(1.f, 0.f))
		[
			SNew(SBox)
			.HeightOverride(NumberSliderGrooveHeight - 2.f)
			.WidthOverride_Lambda([Share, Travel]() { return FOptionalSize(FMath::Max(NumberSliderKnobSize * 0.5f + Share() * Travel - 1.f, 0.f)); })
			[
				SNew(SImage)
				.Image(&NumberFillBrush())
				.ColorAndOpacity_Lambda([this]() { return FSlateColor(FLinearColor::LerpUsingHSV(NumberFill, IvoryBright, IsHighlighted() ? 0.25f : 0.f)); })
			]
		];
	for (int32 Quarter = 1; Quarter < 4; ++Quarter)
	{
		Groove->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(FMargin(NumberSliderKnobSize * 0.5f + Travel * Quarter / 4.f, 0.f, 0.f, 0.f))
		[
			SNew(SBox).WidthOverride(1.f).HeightOverride(NumberSliderNotchHeight)
			[
				SNew(SImage).Image(&NumberNotchBrush()).ColorAndOpacity(NumberNotch)
			]
		];
	}
	const float Span = Range.Max - Range.Min;
	Groove->AddSlot()
	[
		SAssignNew(Slider, SSlider)
		.Style(&NumberSliderStyle())
		.IndentHandle(true)
		// The menu keeps the keyboard: left and right step the selected line there, not here.
		.IsFocusable(false)
		.MouseUsesStep(true)
		.StepSize(Span > 0.f && Range.Step > 0.f ? Range.Step / Span : 0.01f)
		.Value_Lambda(Share)
		.SliderHandleColor_Lambda([this]() { return FSlateColor(IsHighlighted() ? IvoryBright : FLinearColor::LerpUsingHSV(IvoryBright, NumberFill, 0.35f)); })
		.OnValueChanged(this, &SAedirSettingNumber::HandleSliderChanged)
	];

	ShownText = FormatBox(ReadValue());
	ChildSlot
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(BarWidth).HeightOverride(NumberSliderHeight)
			[
				Groove
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(NumberBoxGap, 0.f, 0.f, 0.f))
		[
			SNew(SBox).WidthOverride(NumberBoxWidth)
			[
				SAssignNew(Box, SEditableTextBox)
				.Style(&NumberBoxStyle())
				.Text(FText::FromString(ShownText))
				.Justification(ETextJustify::Right)
				.ForegroundColor_Lambda([this]() { return FSlateColor(WithAlpha(TextColor(), 0.9f)); })
				.SelectAllTextWhenFocused(true)
				.RevertTextOnEscape(true)
				.ClearKeyboardFocusOnCommit(false)
				.OnTextCommitted(this, &SAedirSettingNumber::HandleTextCommitted)
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(NumberUnitGap, 0.f, 0.f, 0.f))
		[
			SNew(SBox).WidthOverride(NumberUnitWidth)
			[
				SNew(STextBlock)
				.Text_Lambda([this]()
				{
					const bool bZeroLabel = !Range.ZeroLabel.IsEmpty() && FMath::IsNearlyZero(ReadValue());
					return FText::FromString(bZeroLabel ? FString() : Range.Unit.TrimStart());
				})
				.Font(LightFont(NumberFontSize - 2.f))
				.ColorAndOpacity_Lambda([this]() { return FSlateColor(WithAlpha(TextColor(), 0.7f)); })
				.ShadowOffset(FVector2D(1.f, 1.f))
				.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f))
			]
		]
	];
}

float SAedirSettingNumber::ReadValue() const
{
	return Value ? Value() : Range.Min;
}

bool SAedirSettingNumber::IsLogOn() const
{
	static const IConsoleVariable* Log = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.SettingsLog"));
	return Log && Log->GetInt() != 0;
}

void SAedirSettingNumber::HandleSliderChanged(float Share)
{
	const float NewValue = Range.FromShare(Share);
	if (FMath::IsNearlyEqual(NewValue, Range.Clamp(ReadValue())) || !OnValueChanged)
	{
		return;
	}
	if (IsLogOn())
	{
		UE_LOG(LogTemp, Display, TEXT("[SettingsRow] %s bar at %.3f -> %s"), *LogName, Share, *Range.FormatText(NewValue));
	}
	OnValueChanged(NewValue);
}

void SAedirSettingNumber::HandleTextCommitted(const FText& Text, ETextCommit::Type CommitType)
{
	// Esc puts the shown number back; Enter or leaving the box takes the typed one, clamped to the range. The number already
	// shown is no change (the focus leaving right after Enter commits it once more).
	float Typed = 0.f;
	if (CommitType != ETextCommit::OnCleared && Text.ToString() != ShownText && Range.Parse(Text.ToString(), Typed) && OnValueChanged)
	{
		const float NewValue = Range.Clamp(Typed);
		if (IsLogOn())
		{
			UE_LOG(LogTemp, Display, TEXT("[SettingsRow] %s typed \"%s\" -> %s"), *LogName, *Text.ToString(), *Range.FormatText(NewValue));
		}
		OnValueChanged(NewValue);
	}
	ShowValue();

	if (CommitType == ETextCommit::OnEnter || CommitType == ETextCommit::OnCleared)
	{
		if (const TSharedPtr<SWidget> Focus = FocusAfterTyping.Pin(); Focus.IsValid() && FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetAllUserFocus(Focus, EFocusCause::SetDirectly);
		}
	}
}

FString SAedirSettingNumber::FormatBox(float InValue) const
{
	return !Range.ZeroLabel.IsEmpty() && FMath::IsNearlyZero(InValue) ? Range.ZeroLabel : Range.FormatNumber(InValue);
}

void SAedirSettingNumber::ShowValue()
{
	ShownText = FormatBox(ReadValue());
	Box->SetText(FText::FromString(ShownText));
}

void SAedirSettingNumber::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// While the box is being typed in it keeps what is typed; otherwise it follows the value, also when the bar or a key moved it.
	if (Box.IsValid() && !Box->HasKeyboardFocus() && FormatBox(ReadValue()) != ShownText)
	{
		ShowValue();
	}

	// Once per row built: where the bar's two ends and the box are on the screen, for scripted clicks and drags.
	if (!bPlaceLogged && IsLogOn() && Slider.IsValid() && Box.IsValid())
	{
		const FGeometry& BarGeometry = Slider->GetTickSpaceGeometry();
		const FGeometry& BoxGeometry = Box->GetTickSpaceGeometry();
		const FVector2D BarPosition = BarGeometry.GetAbsolutePosition();
		const FVector2D BarSize = BarGeometry.GetAbsoluteSize();
		if (BarSize.X > 0.f)
		{
			const float KnobHalf = NumberSliderKnobSize * 0.5f * BarGeometry.Scale;
			const FVector2D BoxCenter = BoxGeometry.GetAbsolutePosition() + BoxGeometry.GetAbsoluteSize() * 0.5;
			UE_LOG(LogTemp, Display, TEXT("[SettingsRow] %s place bar0=%.0f,%.0f bar1=%.0f,%.0f box=%.0f,%.0f value=%s"), *LogName,
				BarPosition.X + KnobHalf, BarPosition.Y + BarSize.Y * 0.5, BarPosition.X + BarSize.X - KnobHalf, BarPosition.Y + BarSize.Y * 0.5,
				BoxCenter.X, BoxCenter.Y, *Range.FormatText(ReadValue()));
			bPlaceLogged = true;
		}
	}
}
