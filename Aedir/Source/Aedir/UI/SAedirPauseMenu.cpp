#include "UI/SAedirPauseMenu.h"
#include "Aedir.h"

#include "Net/AedirSessionSubsystem.h"

#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateNoResource.h"
#include "Widgets/Images/SImage.h"
#include "Settings/AedirSettingsSubsystem.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Styling/CoreStyle.h"
#include "Travel/AedirTravelSubsystem.h"
#include "UI/AedirJournalSubsystem.h"
#include "UI/AedirUIStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SBox.h"

namespace
{
	constexpr float PauseOptionValueWidth = 130.f;
	// A volume bar is this wide, its percentage beside it this wide.
	constexpr float PauseSliderWidth = 220.f;
	constexpr float PauseSliderValueWidth = 52.f;
	// The bar: a dark groove with a thin worn-brass rim, filled with brass up to the value, faint notches at the quarters,
	// and a round ivory knob ringed in dark metal.
	constexpr float PauseSliderHeight = 22.f;
	constexpr float PauseSliderGrooveHeight = 8.f;
	constexpr float PauseSliderKnobSize = 16.f;
	constexpr float PauseSliderNotchHeight = 12.f;
	const FLinearColor PauseSliderGroove(0.03f, 0.028f, 0.024f, 0.85f);
	const FLinearColor PauseSliderRim(0.56f, 0.47f, 0.31f, 0.75f);
	const FLinearColor PauseSliderFill(0.80f, 0.63f, 0.33f, 1.f);
	const FLinearColor PauseSliderNotch(0.56f, 0.47f, 0.31f, 0.45f);
	const FLinearColor PauseSliderKnobRing(0.12f, 0.10f, 0.07f, 1.f);
	const FSlateBrush& PauseSliderGrooveBrush()
	{
		static const FSlateRoundedBoxBrush Brush(PauseSliderGroove, PauseSliderGrooveHeight * 0.5f, PauseSliderRim, 1.f);
		return Brush;
	}
	const FSlateBrush& PauseSliderFillBrush()
	{
		static const FSlateRoundedBoxBrush Brush(FLinearColor::White, PauseSliderGrooveHeight * 0.5f);
		return Brush;
	}
	const FSlateBrush& PauseSliderNotchBrush()
	{
		static const FSlateColorBrush Brush(FLinearColor::White);
		return Brush;
	}
	const FSliderStyle& PauseSliderStyle()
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
			FSlateRoundedBoxBrush Knob(FLinearColor::White, PauseSliderKnobSize * 0.5f, PauseSliderKnobRing, 2.f, FVector2D(PauseSliderKnobSize, PauseSliderKnobSize));
			Made.SetNormalThumbImage(Knob);
			Made.SetHoveredThumbImage(Knob);
			Made.SetDisabledThumbImage(Knob);
			return Made;
		}();
		return Style;
	}
	const TCHAR* const PauseTabNames[] = { TEXT("OPTIONS"), TEXT("JOURNAL") };
	constexpr float PauseRowFontSize = 18.f;
	constexpr float PauseSaveRowFontSize = 15.f;
	constexpr float PauseConfirmHalfHeight = 104.f;
	constexpr float PauseConfirmFontSize = 24.f;
	constexpr float PauseVignette = 1.08f;

	enum class EPauseAction : int32
	{
		QuickSave,
		Save,
		Load,
		Settings,
		Quit,
		ExitToMenu,
		ExitToDesktop,
		SettingsGraphics,
		SettingsAudio,
		SettingsGameplay,
		SettingsInterface,
		Back,
		NewSave,
		NoSaves,
		Resume,
		// Rows of the save lists use this plus their index in the save list.
		FirstSaveRow = 100,
		// Rows of the settings pages use this plus their option index.
		FirstOptionRow = 5000
	};

	EAedirSettingsPage PauseGetSettingsPage(EAedirPausePage Page)
	{
		switch (Page)
		{
		case EAedirPausePage::SettingsAudio: return EAedirSettingsPage::Audio;
		case EAedirPausePage::SettingsGameplay: return EAedirSettingsPage::Gameplay;
		case EAedirPausePage::SettingsInterface: return EAedirSettingsPage::Interface;
		default: return EAedirSettingsPage::Graphics;
		}
	}

	void PauseAddLine(TArray<FAedirMenuLine>& Lines, EAedirMenuLineKind Kind, const FString& Content)
	{
		FAedirMenuLine Line;
		Line.Kind = Kind;
		Line.Content = Content;
		Lines.Add(Line);
	}

	void PauseAddHeader(TArray<FAedirMenuLine>& Lines, const FString& Title)
	{
		PauseAddLine(Lines, EAedirMenuLineKind::Title, Title);
		PauseAddLine(Lines, EAedirMenuLineKind::Rule, FString());
	}

	FAedirMenuRow PauseMakeRow(const TCHAR* Name, EPauseAction Action, const FString& Value = FString())
	{
		FAedirMenuRow Row;
		Row.Name = Name;
		Row.Value = Value;
		Row.Index = static_cast<int32>(Action);
		return Row;
	}

	UAedirSettingsSubsystem* PauseGetSettings(const UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UAedirSettingsSubsystem>() : nullptr;
	}

	UAedirSaveSubsystem* PauseGetSaves(const UWorld* World)
	{
		UGameInstance* GameInstance = World ? World->GetGameInstance() : nullptr;
		return GameInstance ? GameInstance->GetSubsystem<UAedirSaveSubsystem>() : nullptr;
	}

	// Saves store UTC, the player reads local time.
	FString PauseFormatLocalTime(const FDateTime& Utc)
	{
		return AedirSaveSlots::FormatTimestamp(Utc + (FDateTime::Now() - FDateTime::UtcNow()));
	}
}

void SAedirPauseMenu::Construct(const FArguments& InArgs)
{
	World = InArgs._World;
	CloseDelegate = InArgs._OnClose;

	using namespace AedirUIStyle;

	RefreshSaveEntries();

	TSharedRef<SHorizontalBox> TabBar = SNew(SHorizontalBox);
	for (int32 Index = 0; Index < static_cast<int32>(EAedirPauseTab::Count); ++Index)
	{
		TabBar->AddSlot()
		.AutoWidth()
		.Padding(FMargin(0.f, 0.f, 26.f, 0.f))
		[
			SNew(SBorder)
			.BorderImage(FStyleDefaults::GetNoBrush())
			.Padding(FMargin(0.f, 2.f))
			.OnMouseButtonDown_Lambda([this, Index](const FGeometry&, const FPointerEvent&)
			{
				if (!IsConfirmOpen())
				{
					SetTab(Index);
				}
				return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
			})
			[
				SNew(STextBlock)
				.Text(FText::FromString(PauseTabNames[Index]))
				.Font(RegularFont(11.f, 140))
				.ColorAndOpacity_Lambda([this, Index]() { return FSlateColor(Index == CurrentTab ? IvoryBright : TextDim); })
			]
		];
	}

	const TSharedRef<SWidget> Header = SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			AedirMenuContent::MakeTitle(TAttribute<FText>::CreateLambda([this]() { return GetTitleText(); }))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0.f, 6.f, 0.f, 0.f))
		[
			TabBar
		];

	static const FSlateColorBrush ScrollThumb(WithAlpha(Metal, 0.75f));
	static const FSlateColorBrush ScrollThumbHot(IvoryBright);
	static const FSlateColorBrush ScrollTrack(FLinearColor(0.f, 0.f, 0.f, 0.3f));
	static const FScrollBarStyle ScrollStyle = FScrollBarStyle()
		.SetNormalThumbImage(ScrollThumb).SetHoveredThumbImage(ScrollThumbHot).SetDraggedThumbImage(ScrollThumbHot)
		.SetVerticalBackgroundImage(ScrollTrack).SetVerticalTopSlotImage(ScrollTrack).SetVerticalBottomSlotImage(ScrollTrack);

	const TSharedRef<SWidget> List = SAssignNew(ListScroll, SScrollBox)
		.ScrollBarStyle(&ScrollStyle)
		.ScrollBarThickness(FVector2D(6.f, 6.f))
		+ SScrollBox::Slot()
		[
			SAssignNew(ListBox, SVerticalBox)
		];

	const TSharedRef<SWidget> Detail = SAssignNew(DetailBox, SVerticalBox);

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			AedirMenuContent::MakeListScreen(Header, List, Detail,
				TAttribute<FText>(),
				TAttribute<FText>::CreateLambda([this]() { return GetHintText(); }),
				PauseVignette)
		]
		+ SOverlay::Slot()
		[
			// Visible, so the band takes every click while the question is open.
			SNew(SBorder)
			.BorderImage(FStyleDefaults::GetNoBrush())
			.Padding(FMargin(0.f))
			.Visibility_Lambda([this]() { return IsConfirmOpen() ? EVisibility::Visible : EVisibility::Collapsed; })
			.OnMouseButtonDown_Lambda([this](const FGeometry&, const FPointerEvent&)
			{
				return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
			})
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					SNew(SAedirUIPaint)
					.Painter([](const FVector2f& Size, FAedirUIMesh& Mesh)
					{
						AddModalBand(Mesh, Size, Size.Y * 0.5f, PauseConfirmHalfHeight);
					})
				]
				+ SOverlay::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([this]() { return GetConfirmPrompt(); })
						.Font(LightFont(PauseConfirmFontSize, 30))
						.ColorAndOpacity(IvoryBright)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					.Padding(FMargin(0.f, 6.f, 0.f, 20.f))
					[
						SNew(STextBlock)
						.Text_Lambda([this]() { return GetConfirmDetail(); })
						.Font(RegularFont(11.f, 40))
						.ColorAndOpacity(TextDim)
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.HAlign(HAlign_Center)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.Padding(FMargin(0.f, 0.f, 70.f, 0.f))
						[
							MakeConfirmButton(TEXT("YES"), true)
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						[
							MakeConfirmButton(TEXT("NO"), false)
						]
					]
				]
			]
		]
	];

	RefreshView(true);
}

TSharedRef<SWidget> SAedirPauseMenu::MakeConfirmButton(const TCHAR* Label, bool bYes)
{
	using namespace AedirUIStyle;

	return SNew(SBorder)
		.BorderImage(FStyleDefaults::GetNoBrush())
		.Padding(FMargin(0.f))
		.OnMouseMove_Lambda([this, bYes](const FGeometry&, const FPointerEvent& MouseEvent)
		{
			if (!MouseEvent.GetCursorDelta().IsNearlyZero())
			{
				bConfirmYesSelected = bYes;
			}
			return FReply::Unhandled();
		})
		.OnMouseButtonDown_Lambda([this, bYes](const FGeometry&, const FPointerEvent& MouseEvent)
		{
			if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				AnswerConfirm(bYes);
			}
			return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
		})
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(FMargin(0.f, 0.f, 10.f, 0.f))
			[
				SNew(SAedirUIPaint)
				.DesiredSize(FVector2D(12.f, 12.f))
				.Painter([this, bYes](const FVector2f& Size, FAedirUIMesh& Mesh)
				{
					if (bConfirmYesSelected == bYes)
					{
						AddDiamond(Mesh, Size * 0.5f, 4.5f, 4.5f, IvoryBright);
					}
				})
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(STextBlock)
				.Text(FText::FromString(Label))
				.Font(TitleFont(18.f))
				.ColorAndOpacity_Lambda([this, bYes]() { return FSlateColor(bConfirmYesSelected == bYes ? IvoryBright : TextDim); })
			]
		];
}

void SAedirPauseMenu::SetTab(int32 NewTab)
{
	const int32 Count = static_cast<int32>(EAedirPauseTab::Count);
	CurrentTab = ((NewTab % Count) + Count) % Count;
	Page = EAedirPausePage::Main;
	SelectedRow = 0;
	RefreshView(true);
}

void SAedirPauseMenu::OpenSettingsOnly()
{
	bSettingsOnly = true;
	GoToPage(EAedirPausePage::Settings);
}

void SAedirPauseMenu::GoToPage(EAedirPausePage NewPage)
{
	// Coming back to the main page, the cursor returns to the row that opened the page.
	const int32 ReturnRow = Page == EAedirPausePage::SaveList ? 2 : (Page == EAedirPausePage::LoadList ? 3 : (Page == EAedirPausePage::Settings ? 4 : 0));
	const int32 ReturnSettingsRow = Page == EAedirPausePage::SettingsAudio ? 1 : (Page == EAedirPausePage::SettingsGameplay ? 2 : (Page == EAedirPausePage::SettingsInterface ? 3 : 0));
	CurrentTab = static_cast<int32>(EAedirPauseTab::Options);
	Page = NewPage;
	OpenDropDown = INDEX_NONE;
	SelectedRow = NewPage == EAedirPausePage::Main ? ReturnRow : (NewPage == EAedirPausePage::Settings ? ReturnSettingsRow : 0);
	if (Page == EAedirPausePage::SaveList || Page == EAedirPausePage::LoadList)
	{
		RefreshSaveEntries();
	}
	RefreshView(true);
}

bool SAedirPauseMenu::IsOptionPage() const
{
	return Page == EAedirPausePage::SettingsGraphics || Page == EAedirPausePage::SettingsAudio || Page == EAedirPausePage::SettingsGameplay || Page == EAedirPausePage::SettingsInterface;
}

void SAedirPauseMenu::GoBack()
{
	if (bSettingsOnly && Page == EAedirPausePage::Settings)
	{
		CloseDelegate.ExecuteIfBound();
		return;
	}

	GoToPage(IsOptionPage() ? EAedirPausePage::Settings : EAedirPausePage::Main);
}

void SAedirPauseMenu::StepSelectedOption(int32 Delta)
{
	UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get());
	const int32 OptionIndex = Rows.IsValidIndex(SelectedRow) ? Rows[SelectedRow].Index - static_cast<int32>(EPauseAction::FirstOptionRow) : INDEX_NONE;
	if (Settings && OptionIndex >= 0)
	{
		Settings->StepOption(OptionIndex, Delta);
		RefreshView(true);
	}
}

void SAedirPauseMenu::RefreshSaveEntries()
{
	const UAedirSaveSubsystem* Saves = PauseGetSaves(World.Get());
	SaveEntries = Saves ? Saves->ListSaves() : TArray<FAedirSaveInfo>();
}

void SAedirPauseMenu::ToggleDropDown(int32 OptionIndex)
{
	const UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get());
	const FAedirSettingOption* Option = Settings ? Settings->GetOption(OptionIndex) : nullptr;
	OpenDropDown = Option && OpenDropDown != OptionIndex ? OptionIndex : INDEX_NONE;
	DropDownCursor = Option ? FMath::Max(Option->Read(), 0) : 0;
	RefreshView(true);
}

void SAedirPauseMenu::PickDropDownValue(int32 ValueIndex)
{
	if (UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get()))
	{
		Settings->SetOptionValue(OpenDropDown, ValueIndex);
	}
	OpenDropDown = INDEX_NONE;
	RefreshView(true);
}

TSharedRef<SWidget> SAedirPauseMenu::MakeOptionArrow(int32 RowIndex, int32 OptionIndex, int32 Delta)
{
	using namespace AedirUIStyle;

	return SNew(SBorder)
		.BorderImage(FStyleDefaults::GetNoBrush())
		.Padding(FMargin(6.f, 2.f))
		.OnMouseButtonDown_Lambda([this, RowIndex, Delta](const FGeometry&, const FPointerEvent& MouseEvent)
		{
			if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				SelectedRow = RowIndex;
				OpenDropDown = INDEX_NONE;
				StepSelectedOption(Delta);
			}
			return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
		})
		[
			SNew(SAedirUIPaint)
			.DesiredSize(FVector2D(10.f, 14.f))
			.Painter([this, RowIndex, Delta](const FVector2f& Size, FAedirUIMesh& Mesh)
			{
				const FLinearColor Color = WithAlpha(GetRowTextColor(RowIndex), 0.9f);
				const float TipX = Delta < 0 ? 0.f : Size.X;
				const float BackX = Delta < 0 ? Size.X : 0.f;
				const FVector2f Left[] = { FVector2f(BackX, 0.f), FVector2f(TipX, Size.Y * 0.5f), FVector2f(BackX, Size.Y) };
				const FVector2f Right[] = { FVector2f(BackX, 0.f), FVector2f(BackX, Size.Y), FVector2f(TipX, Size.Y * 0.5f) };
				Delta < 0 ? Mesh.AddConvex(Right, Color) : Mesh.AddConvex(Left, Color);
			})
		];
}

TSharedRef<SWidget> SAedirPauseMenu::MakeOptionControl(int32 RowIndex, int32 OptionIndex)
{
	using namespace AedirUIStyle;

	const UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get());
	const FAedirSettingOption* Option = Settings ? Settings->GetOption(OptionIndex) : nullptr;
	const FText ValueText = FText::FromString(Settings ? Settings->GetValueText(OptionIndex) : FString());
	const TSharedRef<SWidget> Value = SNew(STextBlock)
		.Text(ValueText)
		.Font(LightFont(FMath::Max(12.f, PauseRowFontSize - 2.f)))
		.ColorAndOpacity_Lambda([this, RowIndex]() { return FSlateColor(WithAlpha(GetRowTextColor(RowIndex), 0.85f)); })
		.ShadowOffset(FVector2D(1.f, 1.f))
		.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f));

	// A volume and the like: a bar dragged left and right, its value written beside it.
	if (Option && Option->bSlider && Option->Values.Num() > 1)
	{
		const int32 Steps = Option->Values.Num() - 1;
		const auto Share = [this, OptionIndex, Steps]()
		{
			const UAedirSettingsSubsystem* Now = PauseGetSettings(World.Get());
			const FAedirSettingOption* Line = Now ? Now->GetOption(OptionIndex) : nullptr;
			return Line ? FMath::Max(Line->Read(), 0) / static_cast<float>(Steps) : 0.f;
		};
		// The knob's middle runs from half a knob in from one end to half a knob in from the other; the fill follows it.
		const float Travel = PauseSliderWidth - PauseSliderKnobSize;
		TSharedRef<SOverlay> Groove = SNew(SOverlay)
			+ SOverlay::Slot().VAlign(VAlign_Center)
			[
				SNew(SBox).HeightOverride(PauseSliderGrooveHeight)
				[
					SNew(SImage).Image(&PauseSliderGrooveBrush())
				]
			]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(FMargin(1.f, 0.f))
			[
				SNew(SBox)
				.HeightOverride(PauseSliderGrooveHeight - 2.f)
				.WidthOverride_Lambda([Share, Travel]() { return FOptionalSize(FMath::Max(PauseSliderKnobSize * 0.5f + Share() * Travel - 1.f, 0.f)); })
				[
					SNew(SImage)
					.Image(&PauseSliderFillBrush())
					.ColorAndOpacity_Lambda([this, RowIndex]() { return FSlateColor(FLinearColor::LerpUsingHSV(PauseSliderFill, IvoryBright, (SelectedRow == RowIndex) ? 0.25f : 0.f)); })
				]
			];
		for (int32 Quarter = 1; Quarter < 4; ++Quarter)
		{
			Groove->AddSlot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(FMargin(PauseSliderKnobSize * 0.5f + Travel * Quarter / 4.f, 0.f, 0.f, 0.f))
			[
				SNew(SBox).WidthOverride(1.f).HeightOverride(PauseSliderNotchHeight)
				[
					SNew(SImage).Image(&PauseSliderNotchBrush()).ColorAndOpacity(PauseSliderNotch)
				]
			];
		}
		Groove->AddSlot()
			[
					SNew(SSlider)
					.Style(&PauseSliderStyle())
					.IndentHandle(true)
					.Value_Lambda(Share)
					.StepSize(1.f / Steps)
					.SliderHandleColor_Lambda([this, RowIndex]() { return FSlateColor((SelectedRow == RowIndex) ? IvoryBright : FLinearColor::LerpUsingHSV(IvoryBright, PauseSliderFill, 0.35f)); })
					.OnValueChanged_Lambda([this, OptionIndex, Steps](float NewValue)
					{
						UAedirSettingsSubsystem* Now = PauseGetSettings(World.Get());
						const FAedirSettingOption* Line = Now ? Now->GetOption(OptionIndex) : nullptr;
						const int32 ValueIndex = FMath::Clamp(FMath::RoundToInt(NewValue * Steps), 0, Steps);
						if (Line && Line->Read() != ValueIndex)
						{
							Now->SetOptionValue(OptionIndex, ValueIndex);
						}
					})
			];
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).WidthOverride(PauseSliderWidth).HeightOverride(PauseSliderHeight)
				[
					Groove
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(10.f, 0.f, 0.f, 0.f))
			[
				SNew(SBox).MinDesiredWidth(PauseSliderValueWidth).HAlign(HAlign_Right)
				[
					SNew(STextBlock)
					.Text_Lambda([this, OptionIndex]()
					{
						const UAedirSettingsSubsystem* Now = PauseGetSettings(World.Get());
						return FText::FromString(Now ? Now->GetValueText(OptionIndex) : FString());
					})
					.Font(LightFont(FMath::Max(12.f, PauseRowFontSize - 2.f)))
					.ColorAndOpacity_Lambda([this, RowIndex]() { return FSlateColor(WithAlpha(GetRowTextColor(RowIndex), 0.85f)); })
					.ShadowOffset(FVector2D(1.f, 1.f))
					.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.7f))
				]
			];
	}

	if (Option && Option->Values.Num() == 2)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				MakeOptionArrow(RowIndex, OptionIndex, -1)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox).MinDesiredWidth(PauseOptionValueWidth).HAlign(HAlign_Center)
				[
					Value
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				MakeOptionArrow(RowIndex, OptionIndex, 1)
			];
	}

	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(SBox).MinDesiredWidth(PauseOptionValueWidth).HAlign(HAlign_Right)
			[
				Value
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.f, 0.f, 6.f, 0.f))
		[
			SNew(SAedirUIPaint)
			.DesiredSize(FVector2D(12.f, 8.f))
			.Painter([this, RowIndex, OptionIndex](const FVector2f& Size, FAedirUIMesh& Mesh)
			{
				const FLinearColor Color = WithAlpha(GetRowTextColor(RowIndex), 0.9f);
				if (OpenDropDown == OptionIndex)
				{
					const FVector2f Up[] = { FVector2f(0.f, Size.Y), FVector2f(Size.X * 0.5f, 0.f), FVector2f(Size.X, Size.Y) };
					Mesh.AddConvex(Up, Color);
				}
				else
				{
					const FVector2f Down[] = { FVector2f(0.f, 0.f), FVector2f(Size.X, 0.f), FVector2f(Size.X * 0.5f, Size.Y) };
					Mesh.AddConvex(Down, Color);
				}
			})
		];
}

TSharedRef<SWidget> SAedirPauseMenu::MakeOptionDropDown(int32 OptionIndex)
{
	using namespace AedirUIStyle;

	static const FSlateColorBrush DropBackground(FLinearColor(0.01f, 0.01f, 0.012f, 0.9f));

	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	const UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get());
	const FAedirSettingOption* Option = Settings ? Settings->GetOption(OptionIndex) : nullptr;
	DropDownWidgets.Reset();
	for (int32 ValueIndex = 0; Option && ValueIndex < Option->Values.Num(); ++ValueIndex)
	{
		const bool bCurrent = Option->Read() == ValueIndex;
		TSharedRef<SBorder> Item = SNew(SBorder)
			.BorderImage(FStyleDefaults::GetNoBrush())
			.Padding(FMargin(14.f, 3.f))
			.HAlign(HAlign_Right)
			.OnMouseMove_Lambda([this, ValueIndex](const FGeometry&, const FPointerEvent& MouseEvent)
			{
				if (!MouseEvent.GetCursorDelta().IsNearlyZero())
				{
					DropDownCursor = ValueIndex;
				}
				return FReply::Unhandled();
			})
			.OnMouseButtonDown_Lambda([this, ValueIndex](const FGeometry&, const FPointerEvent&)
			{
				PickDropDownValue(ValueIndex);
				return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
			})
			[
				SNew(STextBlock)
				.Text(FText::FromString(Option->Values[ValueIndex]))
				.Font(LightFont(FMath::Max(12.f, PauseRowFontSize - 3.f)))
				.ColorAndOpacity_Lambda([this, ValueIndex, bCurrent]() { return FSlateColor(DropDownCursor == ValueIndex ? IvoryBright : (bCurrent ? Metal : TextDim)); })
			];
		Box->AddSlot().AutoHeight()[ Item ];
		DropDownWidgets.Add(Item);
	}

	return SNew(SBorder)
		.BorderImage(&DropBackground)
		.Padding(FMargin(0.f, 4.f))
		[
			Box
		];
}

FReply SAedirPauseMenu::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (OpenDropDown != INDEX_NONE)
	{
		OpenDropDown = INDEX_NONE;
		RefreshView(true);
	}
	return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
}

FReply SAedirPauseMenu::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	const int32 Count = static_cast<int32>(EAedirPauseTab::Count);

	if (IsConfirmOpen())
	{
		if (Key == EKeys::Escape || Key == EKeys::Tab || Key == EKeys::N)
		{
			AnswerConfirm(false);
		}
		else if (Key == EKeys::Y)
		{
			AnswerConfirm(true);
		}
		else if (Key == EKeys::Enter || Key == EKeys::E)
		{
			AnswerConfirm(bConfirmYesSelected);
		}
		else if (Key == EKeys::A || Key == EKeys::D || Key == EKeys::W || Key == EKeys::S || Key == EKeys::Left || Key == EKeys::Right || Key == EKeys::Up || Key == EKeys::Down)
		{
			bConfirmYesSelected = !bConfirmYesSelected;
		}
		return FReply::Handled();
	}

	if (OpenDropDown != INDEX_NONE)
	{
		if (Key == EKeys::W || Key == EKeys::Up || Key == EKeys::S || Key == EKeys::Down)
		{
			const int32 ValueCount = DropDownWidgets.Num();
			if (ValueCount > 0)
			{
				DropDownCursor = (DropDownCursor + (Key == EKeys::W || Key == EKeys::Up ? -1 : 1) + ValueCount) % ValueCount;
				ListScroll->ScrollDescendantIntoView(DropDownWidgets[DropDownCursor], true);
			}
		}
		else if (Key == EKeys::Enter || Key == EKeys::E)
		{
			PickDropDownValue(DropDownCursor);
		}
		else if (Key == EKeys::Escape || Key == EKeys::Tab)
		{
			OpenDropDown = INDEX_NONE;
			RefreshView(true);
		}
		return FReply::Handled();
	}

	if (Key == EKeys::Escape && Page != EAedirPausePage::Main)
	{
		GoBack();
		return FReply::Handled();
	}
	if (IsOptionPage() && (Key == EKeys::A || Key == EKeys::Left || Key == EKeys::D || Key == EKeys::Right))
	{
		StepSelectedOption(Key == EKeys::A || Key == EKeys::Left ? -1 : 1);
		return FReply::Handled();
	}
	if (Key == EKeys::Escape || Key == EKeys::Tab)
	{
		CloseDelegate.ExecuteIfBound();
		return FReply::Handled();
	}
	if (Key == EKeys::W || Key == EKeys::Up)
	{
		MoveSelection(-1);
		return FReply::Handled();
	}
	if (Key == EKeys::S || Key == EKeys::Down)
	{
		MoveSelection(1);
		return FReply::Handled();
	}
	if ((Key == EKeys::A || Key == EKeys::Left) && Page == EAedirPausePage::Main)
	{
		SetTab(CurrentTab - 1 + Count);
		return FReply::Handled();
	}
	if ((Key == EKeys::D || Key == EKeys::Right) && Page == EAedirPausePage::Main)
	{
		SetTab(CurrentTab + 1);
		return FReply::Handled();
	}
	if (Key == EKeys::Enter || Key == EKeys::E)
	{
		ActivateSelected();
		return FReply::Handled();
	}
	if (Key == EKeys::Delete)
	{
		AskDeleteSelected();
		return FReply::Handled();
	}

	return FReply::Unhandled();
}

void SAedirPauseMenu::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	RefreshView(false);
}

TArray<FAedirMenuRow> SAedirPauseMenu::BuildRows() const
{
	if (CurrentTab == static_cast<int32>(EAedirPauseTab::Journal))
	{
		return AedirMenuContent::BuildJournalRows(World.Get());
	}

	TArray<FAedirMenuRow> Result;
	switch (Page)
	{
	case EAedirPausePage::Main:
		Result.Add(PauseMakeRow(TEXT("Resume"), EPauseAction::Resume));
		Result.Add(PauseMakeRow(TEXT("Quick Save"), EPauseAction::QuickSave));
		Result.Add(PauseMakeRow(TEXT("Save"), EPauseAction::Save));
		Result.Add(PauseMakeRow(TEXT("Load"), EPauseAction::Load));
		Result.Add(PauseMakeRow(TEXT("Settings"), EPauseAction::Settings));
		Result.Add(PauseMakeRow(TEXT("Exit"), EPauseAction::Quit));
		break;
	case EAedirPausePage::Exit:
		Result.Add(PauseMakeRow(TEXT("Main Menu"), EPauseAction::ExitToMenu));
		Result.Add(PauseMakeRow(TEXT("Desktop"), EPauseAction::ExitToDesktop));
		Result.Add(PauseMakeRow(TEXT("Cancel"), EPauseAction::Back));
		break;
	case EAedirPausePage::Settings:
		Result.Add(PauseMakeRow(TEXT("Graphics"), EPauseAction::SettingsGraphics));
		Result.Add(PauseMakeRow(TEXT("Audio"), EPauseAction::SettingsAudio));
		Result.Add(PauseMakeRow(TEXT("Gameplay"), EPauseAction::SettingsGameplay));
		Result.Add(PauseMakeRow(TEXT("Interface"), EPauseAction::SettingsInterface));
		Result.Add(PauseMakeRow(TEXT("Back"), EPauseAction::Back));
		break;
	case EAedirPausePage::SettingsGraphics:
	case EAedirPausePage::SettingsAudio:
	case EAedirPausePage::SettingsGameplay:
	case EAedirPausePage::SettingsInterface:
		if (const UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get()))
		{
			for (const int32 OptionIndex : Settings->GetPageOptions(PauseGetSettingsPage(Page)))
			{
				const FAedirSettingOption* Option = Settings->GetOption(OptionIndex);
				Result.Add(PauseMakeRow(*Option->Name, static_cast<EPauseAction>(static_cast<int32>(EPauseAction::FirstOptionRow) + OptionIndex), Settings->GetValueText(OptionIndex)));
				// A line that cannot be changed now (its upscaler does it, or this machine lacks it) is shown dimmed.
				Result.Last().bDimmed = Option->Enabled && !Option->Enabled();
			}
		}
		Result.Add(PauseMakeRow(TEXT("Back"), EPauseAction::Back));
		break;
	case EAedirPausePage::SaveList:
	case EAedirPausePage::LoadList:
		if (Page == EAedirPausePage::SaveList)
		{
			Result.Add(PauseMakeRow(TEXT("New Save"), EPauseAction::NewSave));
		}
		else if (SaveEntries.IsEmpty())
		{
			FAedirMenuRow Empty = PauseMakeRow(TEXT("No saves found"), EPauseAction::NoSaves);
			Empty.bDimmed = true;
			Result.Add(Empty);
		}
		for (int32 Index = 0; Index < SaveEntries.Num(); ++Index)
		{
			const FAedirSaveInfo& Entry = SaveEntries[Index];
			FAedirMenuRow Row;
			Row.Name = Entry.DisplayName;
			Row.Value = PauseFormatLocalTime(Entry.Timestamp);
			Row.SubText = AedirSaveSlots::MakeSummary(Entry.PlayerLevel, Entry.Location);
			Row.Index = static_cast<int32>(EPauseAction::FirstSaveRow) + Index;
			Result.Add(Row);
		}
		Result.Add(PauseMakeRow(TEXT("Back"), EPauseAction::Back));
		break;
	}
	return Result;
}

const FAedirSaveInfo* SAedirPauseMenu::GetRowSave(int32 RowIndex) const
{
	if (!Rows.IsValidIndex(RowIndex))
	{
		return nullptr;
	}
	const int32 EntryIndex = Rows[RowIndex].Index - static_cast<int32>(EPauseAction::FirstSaveRow);
	return SaveEntries.IsValidIndex(EntryIndex) ? &SaveEntries[EntryIndex] : nullptr;
}

TArray<FAedirMenuLine> SAedirPauseMenu::BuildDetailLines(const TArray<FAedirMenuRow>& NewRows) const
{
	TArray<FAedirMenuLine> Result;
	const FAedirMenuRow* Selected = NewRows.IsValidIndex(SelectedRow) ? &NewRows[SelectedRow] : nullptr;

	if (CurrentTab == static_cast<int32>(EAedirPauseTab::Journal))
	{
		AedirMenuContent::BuildJournalDetail(World.Get(), Selected, Result);
		return Result;
	}

	if (!Selected)
	{
		return Result;
	}

	if (Selected->Index >= static_cast<int32>(EPauseAction::FirstOptionRow))
	{
		const UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get());
		const FAedirSettingOption* Option = Settings ? Settings->GetOption(Selected->Index - static_cast<int32>(EPauseAction::FirstOptionRow)) : nullptr;
		if (Option)
		{
			PauseAddHeader(Result, Option->Name);
			PauseAddLine(Result, EAedirMenuLineKind::Body, Option->Description);
			PauseAddLine(Result, EAedirMenuLineKind::Dim, TEXT("Applies at once and is kept for the next start."));
		}
		return Result;
	}

	const int32 EntryIndex = Selected->Index - static_cast<int32>(EPauseAction::FirstSaveRow);
	if (SaveEntries.IsValidIndex(EntryIndex))
	{
		const FAedirSaveInfo& Entry = SaveEntries[EntryIndex];
		PauseAddHeader(Result, Entry.DisplayName);
		if (Entry.PlayerLevel > 0)
		{
			AedirMenuContent::AddPairLine(Result, { TEXT("LEVEL"), FString::FromInt(Entry.PlayerLevel), TEXT("SAVED"), PauseFormatLocalTime(Entry.Timestamp) });
		}
		else
		{
			AedirMenuContent::AddPairLine(Result, { TEXT("SAVED"), PauseFormatLocalTime(Entry.Timestamp) });
		}
		if (!Entry.Location.IsEmpty())
		{
			AedirMenuContent::AddPairLine(Result, { TEXT("LOCATION"), Entry.Location });
		}
		return Result;
	}

	const FAedirSaveInfo* Newest = SaveEntries.IsEmpty() ? nullptr : &SaveEntries[0];
	const FAedirSaveInfo* Quick = SaveEntries.FindByPredicate([](const FAedirSaveInfo& Entry) { return Entry.Slot == AedirSaveSlots::QuickSaveSlot; });

	switch (static_cast<EPauseAction>(Selected->Index))
	{
	case EPauseAction::Resume:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Closes this menu and goes back to the game."));
		break;
	case EPauseAction::QuickSave:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Saves the world right now to the quick slot."));
		PauseAddLine(Result, EAedirMenuLineKind::Dim, FString::Printf(TEXT("Last quick save: %s"), Quick ? *PauseFormatLocalTime(Quick->Timestamp) : TEXT("none")));
		break;
	case EPauseAction::Save:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Writes a new save or replaces an existing one."));
		PauseAddLine(Result, EAedirMenuLineKind::Dim, FString::Printf(TEXT("%d saves"), SaveEntries.Num()));
		break;
	case EPauseAction::Load:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Returns to one of your saves."));
		PauseAddLine(Result, EAedirMenuLineKind::Dim, FString::Printf(TEXT("Latest: %s"), Newest ? *Newest->DisplayName : TEXT("none")));
		break;
	case EPauseAction::Settings:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Graphics, audio, gameplay and interface options."));
		break;
	case EPauseAction::SettingsGraphics:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Monitor, resolution, frame rate, all quality levels, effects and the physics rate."));
		break;
	case EPauseAction::SettingsAudio:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Master volume, footsteps, weather and sound in the background."));
		break;
	case EPauseAction::SettingsGameplay:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Mouse and camera."));
		break;
	case EPauseAction::SettingsInterface:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("What the screen shows: the compass, the status bars and subtitles."));
		break;
	case EPauseAction::Quit:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Leave this game."));
		break;
	case EPauseAction::ExitToMenu:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Back to the title screen. What has not been saved is lost."));
		break;
	case EPauseAction::ExitToDesktop:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Closes the game after a confirmation."));
		break;
	case EPauseAction::NewSave:
		PauseAddHeader(Result, Selected->Name);
		PauseAddLine(Result, EAedirMenuLineKind::Body, TEXT("Writes the world to a new save and keeps all the others."));
		PauseAddLine(Result, EAedirMenuLineKind::Dim, AedirSaveSlots::MakeDisplayName(AedirSaveSlots::NextSlotName([this]()
		{
			TArray<FString> Slots;
			for (const FAedirSaveInfo& Entry : SaveEntries)
			{
				Slots.Add(Entry.Slot);
			}
			return Slots;
		}())));
		break;
	case EPauseAction::NoSaves:
		PauseAddLine(Result, EAedirMenuLineKind::Dim, TEXT("There is nothing to load yet."));
		break;
	default:
		break;
	}
	return Result;
}

void SAedirPauseMenu::RefreshView(bool bForce)
{
	TArray<FAedirMenuRow> NewRows = BuildRows();
	SelectedRow = NewRows.Num() > 0 ? FMath::Clamp(SelectedRow, 0, NewRows.Num() - 1) : 0;
	TArray<FAedirMenuLine> NewLines = BuildDetailLines(NewRows);

	if (bForce || !(NewRows == Rows))
	{
		Rows = MoveTemp(NewRows);
		RebuildList();
	}
	if (bForce || !(NewLines == Lines))
	{
		Lines = MoveTemp(NewLines);
		AedirMenuContent::PopulateDetail(*DetailBox, Lines, []() -> TOptional<float> { return 0.f; });
	}
}

void SAedirPauseMenu::RebuildList()
{
	ListBox->ClearChildren();
	RowWidgets.Reset();

	const bool bSaveList = CurrentTab == static_cast<int32>(EAedirPauseTab::Options) && (Page == EAedirPausePage::SaveList || Page == EAedirPausePage::LoadList);
	const FSlateFontInfo RowFont = AedirUIStyle::LightFont(bSaveList ? PauseSaveRowFontSize : PauseRowFontSize, 20);
	const float RowGap = bSaveList ? 2.f : 5.f;

	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		const int32 OptionIndex = IsOptionPage() ? Rows[Index].Index - static_cast<int32>(EPauseAction::FirstOptionRow) : INDEX_NONE;
		TSharedRef<SBorder> RowBorder = SNew(SBorder)
		.BorderImage(FStyleDefaults::GetNoBrush())
		.Padding(FMargin(0.f))
		.OnMouseMove_Lambda([this, Index](const FGeometry&, const FPointerEvent& MouseEvent)
		{
			// Slate also sends moves with no motion when widgets change, a resting cursor must not undo W and S.
			if (!MouseEvent.GetCursorDelta().IsNearlyZero())
			{
				SelectedRow = Index;
			}
			return FReply::Unhandled();
		})
		.OnMouseButtonDown_Lambda([this, Index](const FGeometry&, const FPointerEvent& MouseEvent)
		{
			if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
			{
				SelectedRow = Index;
				if (IsOptionPage())
				{
					StepSelectedOption(-1);
					return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
				}
				AskDeleteSelected();
				return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
			}
			if (MouseEvent.GetEffectingButton() != EKeys::LeftMouseButton)
			{
				return FReply::Handled();
			}

			// Options act on the first click, quests are selected first and tracked on the second.
			const bool bAlreadySelected = SelectedRow == Index;
			SelectedRow = Index;
			if (bAlreadySelected || CurrentTab == static_cast<int32>(EAedirPauseTab::Options))
			{
				ActivateSelected();
			}
			else
			{
				RefreshView(true);
			}
			return FReply::Handled().SetUserFocus(AsShared(), EFocusCause::Mouse);
		})
		[
			AedirMenuContent::MakeListRow(Rows[Index], RowFont,
				[this, Index]() { return GetRowTextColor(Index); },
				[this, Index]() { return GetRowMarker(Index); },
				OptionIndex >= 0 ? TSharedPtr<SWidget>(MakeOptionControl(Index, OptionIndex)) : nullptr)
		];

		ListBox->AddSlot()
		.AutoHeight()
		.Padding(FMargin(0.f, RowGap))
		[
			RowBorder
		];
		RowWidgets.Add(RowBorder);

		if (OptionIndex >= 0 && OptionIndex == OpenDropDown)
		{
			ListBox->AddSlot()
			.AutoHeight()
			.Padding(FMargin(30.f, 0.f, 0.f, RowGap))
			[
				MakeOptionDropDown(OptionIndex)
			];
		}
	}

	if (RowWidgets.IsValidIndex(SelectedRow))
	{
		ListScroll->ScrollDescendantIntoView(RowWidgets[SelectedRow], true);
	}
}

void SAedirPauseMenu::MoveSelection(int32 Delta)
{
	if (Rows.Num() == 0)
	{
		return;
	}

	const int32 Count = Rows.Num();
	SelectedRow = (SelectedRow + Delta + Count) % Count;
	RefreshView(false);
	if (RowWidgets.IsValidIndex(SelectedRow))
	{
		ListScroll->ScrollDescendantIntoView(RowWidgets[SelectedRow], true);
	}
}

void SAedirPauseMenu::ChooseRowNamed(const FString& Name)
{
	// With a setting's list open, the name is one of its values, picked as a click on it picks it.
	if (OpenDropDown != INDEX_NONE)
	{
		const UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get());
		const FAedirSettingOption* Option = Settings ? Settings->GetOption(OpenDropDown) : nullptr;
		const int32 ValueIndex = Option ? Option->Values.IndexOfByPredicate([&Name](const FString& Value) { return Value.StartsWith(Name); }) : INDEX_NONE;
		if (ValueIndex != INDEX_NONE)
		{
			UE_LOG(LogAedir, Display, TEXT("[Menu] %s picked from the list of %s"), *Name, Option ? *Option->Name : TEXT("?"));
			PickDropDownValue(ValueIndex);
			return;
		}
	}
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		if (Rows[Index].Name.StartsWith(Name))
		{
			UE_LOG(LogAedir, Display, TEXT("[Menu] %s chosen"), *Rows[Index].Name);
			SelectedRow = Index;
			ActivateSelected();
			return;
		}
	}
	FString Names;
	for (const auto& Row : Rows)
	{
		Names += TEXT(" ") + Row.Name;
	}
	UE_LOG(LogAedir, Display, TEXT("[Menu] no row %s here, the rows:%s (a list open %d)"), *Name, *Names, OpenDropDown);
}

void SAedirPauseMenu::ActivateSelected()
{
	if (!Rows.IsValidIndex(SelectedRow))
	{
		return;
	}

	if (CurrentTab == static_cast<int32>(EAedirPauseTab::Journal))
	{
		UWorld* CurrentWorld = World.Get();
		UAedirJournalSubsystem* Journal = CurrentWorld ? CurrentWorld->GetSubsystem<UAedirJournalSubsystem>() : nullptr;
		if (Journal)
		{
			Journal->SetActiveQuest(Rows[SelectedRow].QuestId);
		}
		return;
	}

	Activate(Rows[SelectedRow].Index);
}

void SAedirPauseMenu::Activate(int32 Action)
{
	if (Action >= static_cast<int32>(EPauseAction::FirstOptionRow))
	{
		const int32 OptionIndex = Action - static_cast<int32>(EPauseAction::FirstOptionRow);
		const UAedirSettingsSubsystem* Settings = PauseGetSettings(World.Get());
		const FAedirSettingOption* Option = Settings ? Settings->GetOption(OptionIndex) : nullptr;
		if (Option && Option->bSlider)
		{
			// A bar is dragged, or stepped with left and right; a click on the line opens nothing.
			OpenDropDown = INDEX_NONE;
		}
		else if (Option && Option->Values.Num() > 2)
		{
			ToggleDropDown(OptionIndex);
		}
		else
		{
			OpenDropDown = INDEX_NONE;
			StepSelectedOption(1);
		}
		return;
	}

	if (const FAedirSaveInfo* Entry = SaveEntries.IsValidIndex(Action - static_cast<int32>(EPauseAction::FirstSaveRow)) ? &SaveEntries[Action - static_cast<int32>(EPauseAction::FirstSaveRow)] : nullptr)
	{
		ActivateSaveRow(*Entry);
		return;
	}

	switch (static_cast<EPauseAction>(Action))
	{
	case EPauseAction::Resume:
		CloseDelegate.ExecuteIfBound();
		break;
	case EPauseAction::QuickSave:
		QuickSave();
		break;
	case EPauseAction::Save:
		GoToPage(EAedirPausePage::SaveList);
		break;
	case EPauseAction::Load:
		GoToPage(EAedirPausePage::LoadList);
		break;
	case EPauseAction::Settings:
		GoToPage(EAedirPausePage::Settings);
		break;
	case EPauseAction::Quit:
		GoToPage(EAedirPausePage::Exit);
		break;
	case EPauseAction::ExitToMenu:
		if (UWorld* CurrentWorld = World.Get())
		{
			if (UAedirSessionSubsystem* Sessions = CurrentWorld->GetGameInstance()->GetSubsystem<UAedirSessionSubsystem>())
			{
				Sessions->ReturnToMainMenu();
			}
		}
		break;
	case EPauseAction::ExitToDesktop:
		AskConfirm(EConfirm::Quit, FString());
		break;
	case EPauseAction::SettingsGraphics:
		GoToPage(EAedirPausePage::SettingsGraphics);
		break;
	case EPauseAction::SettingsAudio:
		GoToPage(EAedirPausePage::SettingsAudio);
		break;
	case EPauseAction::SettingsGameplay:
		GoToPage(EAedirPausePage::SettingsGameplay);
		break;
	case EPauseAction::SettingsInterface:
		GoToPage(EAedirPausePage::SettingsInterface);
		break;
	case EPauseAction::Back:
		GoBack();
		break;
	case EPauseAction::NewSave:
		SaveToNewSlot();
		break;
	default:
		break;
	}
}

void SAedirPauseMenu::ActivateSaveRow(const FAedirSaveInfo& Entry)
{
	AskConfirm(Page == EAedirPausePage::SaveList ? EConfirm::Overwrite : EConfirm::Load, Entry.Slot);
}

void SAedirPauseMenu::AskConfirm(EConfirm Kind, const FString& Slot)
{
	Confirm = Kind;
	ConfirmSlot = Slot;
	// Enter pressed twice by accident must not destroy anything.
	bConfirmYesSelected = false;
}

void SAedirPauseMenu::AskDeleteSelected()
{
	if (Page != EAedirPausePage::SaveList && Page != EAedirPausePage::LoadList)
	{
		return;
	}

	if (const FAedirSaveInfo* Entry = GetRowSave(SelectedRow))
	{
		AskConfirm(EConfirm::Delete, Entry->Slot);
	}
}

void SAedirPauseMenu::AnswerConfirm(bool bYes)
{
	const EConfirm Kind = Confirm;
	const FString Slot = ConfirmSlot;
	Confirm = EConfirm::None;
	ConfirmSlot.Reset();
	if (!bYes)
	{
		return;
	}

	UAedirSaveSubsystem* Saves = PauseGetSaves(World.Get());
	switch (Kind)
	{
	case EConfirm::Quit:
	{
		UWorld* CurrentWorld = World.Get();
		APlayerController* PlayerController = CurrentWorld ? CurrentWorld->GetFirstPlayerController() : nullptr;
		UKismetSystemLibrary::QuitGame(CurrentWorld, PlayerController, EQuitPreference::Quit, false);
		break;
	}
	case EConfirm::Overwrite:
		Notify(Saves && Saves->SaveWorld(Slot) ? TEXT("Game saved") : TEXT("Save failed"));
		RefreshSaveEntries();
		break;
	case EConfirm::Load:
		if (Saves && Saves->LoadWorld(Slot))
		{
			Notify(TEXT("Game loaded"));
			CloseDelegate.ExecuteIfBound();
			return;
		}
		Notify(TEXT("Load failed"));
		break;
	case EConfirm::Delete:
		Notify(Saves && Saves->DeleteSave(Slot) ? TEXT("Save deleted") : TEXT("Delete failed"));
		RefreshSaveEntries();
		break;
	default:
		break;
	}
	RefreshView(true);
}

FText SAedirPauseMenu::GetConfirmPrompt() const
{
	switch (Confirm)
	{
	case EConfirm::Quit: return FText::FromString(TEXT("Quit the game?"));
	case EConfirm::Overwrite: return FText::FromString(TEXT("Overwrite this save?"));
	case EConfirm::Load: return FText::FromString(TEXT("Load this save?"));
	case EConfirm::Delete: return FText::FromString(TEXT("Delete this save?"));
	default: break;
	}
	return FText::GetEmpty();
}

FText SAedirPauseMenu::GetConfirmDetail() const
{
	if (Confirm == EConfirm::Quit)
	{
		return FText::FromString(TEXT("Unsaved progress is lost."));
	}

	const FAedirSaveInfo* Entry = SaveEntries.FindByPredicate([this](const FAedirSaveInfo& Candidate) { return Candidate.Slot == ConfirmSlot; });
	if (!Entry)
	{
		return FText::GetEmpty();
	}
	if (Confirm == EConfirm::Load)
	{
		return FText::FromString(FString::Printf(TEXT("%s, %s. Unsaved progress is lost."), *Entry->DisplayName, *PauseFormatLocalTime(Entry->Timestamp)));
	}
	return FText::FromString(FString::Printf(TEXT("%s, %s"), *Entry->DisplayName, *PauseFormatLocalTime(Entry->Timestamp)));
}

FText SAedirPauseMenu::GetHintText() const
{
	if (IsConfirmOpen())
	{
		return FText::FromString(TEXT("[A/D] CHOOSE     [ENTER] CONFIRM     [Y] YES     [N] NO     [ESC] BACK"));
	}
	if (CurrentTab == static_cast<int32>(EAedirPauseTab::Options) && (Page == EAedirPausePage::SaveList || Page == EAedirPausePage::LoadList))
	{
		return FText::FromString(TEXT("[W/S] SELECT     [ENTER] CONFIRM     [DEL / RMB] DELETE     [ESC] BACK"));
	}
	if (IsOptionPage())
	{
		return FText::FromString(TEXT("[W/S] SELECT     [A/D] CHANGE     [LMB / RMB] NEXT / PREVIOUS     [ESC] BACK"));
	}
	if (Page != EAedirPausePage::Main)
	{
		return FText::FromString(TEXT("[W/S] SELECT     [ENTER] CONFIRM     [ESC] BACK"));
	}
	return FText::FromString(TEXT("[W/S] SELECT     [A/D] TAB     [ENTER] CONFIRM     [ESC] CLOSE"));
}

FText SAedirPauseMenu::GetTitleText() const
{
	if (CurrentTab == static_cast<int32>(EAedirPauseTab::Journal))
	{
		return FText::FromString(TEXT("JOURNAL"));
	}
	switch (Page)
	{
	case EAedirPausePage::Settings: return FText::FromString(TEXT("SETTINGS"));
	case EAedirPausePage::SettingsGraphics: return FText::FromString(TEXT("GRAPHICS"));
	case EAedirPausePage::SettingsAudio: return FText::FromString(TEXT("AUDIO"));
	case EAedirPausePage::SettingsGameplay: return FText::FromString(TEXT("GAMEPLAY"));
	case EAedirPausePage::SettingsInterface: return FText::FromString(TEXT("INTERFACE"));
	case EAedirPausePage::SaveList: return FText::FromString(TEXT("SAVE"));
	case EAedirPausePage::LoadList: return FText::FromString(TEXT("LOAD"));
	default: break;
	}
	return FText::FromString(TEXT("PAUSED"));
}

void SAedirPauseMenu::Notify(const FString& Message) const
{
	UWorld* CurrentWorld = World.Get();
	const ULocalPlayer* LocalPlayer = CurrentWorld ? CurrentWorld->GetFirstLocalPlayerFromController() : nullptr;
	UAedirTravelSubsystem* Travel = LocalPlayer ? LocalPlayer->GetSubsystem<UAedirTravelSubsystem>() : nullptr;
	if (Travel)
	{
		Travel->ShowNotification(FText::FromString(Message));
	}
}

void SAedirPauseMenu::QuickSave()
{
	UAedirSaveSubsystem* Saves = PauseGetSaves(World.Get());
	Notify(Saves && Saves->SaveWorld(AedirSaveSlots::QuickSaveSlot) ? TEXT("Quick saved") : TEXT("Quick save failed"));
	RefreshSaveEntries();
	RefreshView(true);
}

void SAedirPauseMenu::SaveToNewSlot()
{
	UAedirSaveSubsystem* Saves = PauseGetSaves(World.Get());
	const FString Slot = Saves ? Saves->SaveToNewSlot() : FString();
	Notify(Slot.IsEmpty() ? TEXT("Save failed") : FString::Printf(TEXT("Saved as %s"), *AedirSaveSlots::MakeDisplayName(Slot)));
	RefreshSaveEntries();
	RefreshView(true);
}

float SAedirPauseMenu::GetRowMarker(int32 Index) const
{
	return Index == SelectedRow ? 1.f : 0.f;
}

FLinearColor SAedirPauseMenu::GetRowTextColor(int32 Index) const
{
	const bool bSelected = Index == SelectedRow;
	if (Rows.IsValidIndex(Index) && Rows[Index].bDimmed)
	{
		return bSelected ? AedirUIStyle::Ivory : AedirUIStyle::TextDim;
	}
	return bSelected ? AedirUIStyle::IvoryBright : AedirUIStyle::WithAlpha(AedirUIStyle::Ivory, 0.8f);
}
