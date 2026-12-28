#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "AedirSettingsSubsystem.generated.h"

enum class EAedirSettingsPage : uint8
{
	Graphics,
	Audio,
	Gameplay,
	Interface
};

// Which lines said aloud are shown written low on the screen: all of them, only those of a conversation with the player,
// or none.
enum class EAedirSubtitleMode : uint8
{
	All,
	Dialogue,
	Off
};

// The span of a setting that takes any number in it: a bar and a box to type the number in, both kept inside Min..Max
// and on whole Steps from Min. The number is shown multiplied by DisplayScale (100 for a share shown in percent).
struct AEDIR_API FAedirSettingRange
{
	float Min = 0.f;
	float Max = 1.f;
	float Step = 0.01f;
	// How far one press of left or right moves the value.
	float KeyStep = 0.05f;
	float DisplayScale = 1.f;
	int32 Decimals = 0;
	// Written right after the number, with its own leading space where one is wanted (" MB", "%").
	FString Unit;
	// Shown instead of the number at zero, for a zero that means something else (no limit, off). Empty for none.
	FString ZeroLabel;

	float Clamp(float Value) const;
	// The number as shown, in display units, without the unit.
	FString FormatNumber(float Value) const;
	// The number with its unit, or the zero label.
	FString FormatText(float Value) const;
	// A typed number in display units, the unit and spaces allowed around it. False when there is no number in the text.
	bool Parse(const FString& Text, float& OutValue) const;
	// Share of the way from Min to Max, 0..1.
	float ToShare(float Value) const;
	float FromShare(float Share) const;
};

// One line of the settings menu: a fixed list of values to step through, applied at once.
struct FAedirSettingOption
{
	EAedirSettingsPage Page = EAedirSettingsPage::Graphics;
	// Name in the ini file. Empty for options the engine or another subsystem stores itself.
	FString Key;
	FString Name;
	FString Description;
	TArray<FString> Values;
	// Index of the value in force now, INDEX_NONE when it is none of the listed ones.
	TFunction<int32()> Read;
	TFunction<void(int32)> Apply;
	// Whether the line can be changed now; a locked line is shown dimmed with the value in force. Unset means always.
	TFunction<bool()> Enabled;
	// A line that takes any number of Range instead of one of Values: shown as a bar with a box to type the number in.
	bool bNumber = false;
	FAedirSettingRange Range;
	TFunction<float()> ReadNumber;
	TFunction<void(float)> ApplyNumber;
	// Values saved by older versions of the game under the names of a fixed list, with the number each stands for.
	TArray<FString> LegacyNames;
	TArray<float> LegacyValues;
};

// Values that the game code reads directly.
struct FAedirGameplaySettings
{
	float MouseSensitivity = 1.f;
	float WeaponSensitivity = 1.f;
	bool bInvertMouseY = false;
	float FieldOfView = 90.f;
	float CameraBodyMotion = 1.f;
	float CameraShake = 1.f;
	bool bShowCompass = true;
	bool bShowBars = true;
	// A thin white edge round the item looked at.
	bool bItemOutline = true;
	EAedirSubtitleMode Subtitles = EAedirSubtitleMode::All;
	float FootstepVolume = 1.f;
	float WeatherVolume = 1.f;
	float EffectsVolume = 1.f;
};

// All player settings. The options are stored in GameUserSettings.ini and applied again on the next start.
UCLASS()
class AEDIR_API UAedirSettingsSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	static FAedirGameplaySettings& GetValues();

	TArray<int32> GetPageOptions(EAedirSettingsPage Page) const;
	const FAedirSettingOption* GetOption(int32 Index) const;
	FString GetValueText(int32 Index) const;
	void StepOption(int32 Index, int32 Delta);
	void SetOptionValue(int32 Index, int32 ValueIndex);
	// For number lines: the value in force, and a new one, clamped to the line's range and stored.
	float GetNumber(int32 Index) const;
	void SetNumber(int32 Index, float Value);

	// What needs the game window and the audio device, which do not exist yet when the subsystem starts.
	void ApplyWhenWorldReady();

private:
	void BuildOptions();
	void BuildPresetOption();
	void ApplyGraphicsPreset(int32 Preset);
	void NoteGraphicsChange(const FAedirSettingOption& Option);
	void BuildDisplayOptions();
	void BuildQualityOptions();
	void BuildAudioOptions();
	void BuildGameplayOptions();
	void AddChoice(EAedirSettingsPage Page, const TCHAR* Key, const TCHAR* Name, const TCHAR* Description, TArray<FString> Labels, TFunction<int32()> Read, TFunction<void(int32)> Apply);
	void AddCVar(const TCHAR* Key, const TCHAR* Name, const TCHAR* Description, const TCHAR* CVarName, TArray<FString> Labels, TArray<float> Values);
	void AddBool(EAedirSettingsPage Page, const TCHAR* Key, const TCHAR* Name, const TCHAR* Description, bool* Target);
	void AddNumber(EAedirSettingsPage Page, const TCHAR* Key, const TCHAR* Name, const TCHAR* Description, const FAedirSettingRange& Range, TFunction<float()> Read, TFunction<void(float)> Apply, TArray<FString> LegacyNames = {}, TArray<float> LegacyValues = {});
	void AddCVarNumber(const TCHAR* Key, const TCHAR* Name, const TCHAR* Description, const TCHAR* CVarName, const FAedirSettingRange& Range, TArray<FString> LegacyNames = {}, TArray<float> LegacyValues = {});
	void AddFloatNumber(EAedirSettingsPage Page, const TCHAR* Key, const TCHAR* Name, const TCHAR* Description, const FAedirSettingRange& Range, float* Target, TArray<FString> LegacyNames = {}, TArray<float> LegacyValues = {});
	void BuildNISOptions();
	void ApplyNIS() const;
	void AddQuality(const TCHAR* Name, const TCHAR* Description, int32 (*Get)(const class UGameUserSettings&), void (*Set)(class UGameUserSettings&, int32));
	void LoadSaved();
	void Store(const FAedirSettingOption& Option, int32 ValueIndex) const;
	void StoreText(const FAedirSettingOption& Option, const FString& Text) const;

	TArray<FAedirSettingOption> Options;
	float MasterVolume = 1.f;
	// NVIDIA Image Scaling sharpening of the final picture, through the NIS plugin's console variables when it is loaded. On at 0.5 on first launch; NIS is a plain shader pass, so it runs on any GPU vendor.
	bool bNISSharpening = true;
	float NISSharpness = 0.5f;
	int32 SavedMonitor = INDEX_NONE;
	bool bWorldReadyApplied = false;
	bool bPresetCustom = false;
	bool bLoadingSaved = false;
	bool bApplyingPreset = false;
};
