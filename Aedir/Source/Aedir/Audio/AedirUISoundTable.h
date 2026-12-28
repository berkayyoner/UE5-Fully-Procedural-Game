#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "AedirUISoundTable.generated.h"

class AAedirItemActor;
class USoundBase;

// Every sound of the menus, the items in the hands and the game's moments, in one list. Menu presses are a small skin
// drum with one soft echo; items sound of what they are made of; moments are short stings of drums, low horns, bells,
// choir and plucked strings.
UENUM(BlueprintType)
enum class EAedirUISound : uint8
{
	// Menus: the highlight moved (quiet), a choice taken, backing out (lower, duller), a tab changed, a value stepped.
	MenuHover,
	MenuConfirm,
	MenuBack,
	MenuTab,
	MenuPrevNext,
	MenuOpen,
	MenuClose,
	InventoryOpen,
	InventoryClose,
	BookOpen,
	BookClose,
	PageTurn,
	ScrollOpen,
	ScrollClose,
	TakeAll,
	MessagePop,
	MessageFade,
	// Moments of the game.
	QuestNew,
	QuestUpdate,
	QuestComplete,
	SkillUp,
	PerkChosen,
	LevelUp,
	NewLocation,
	Reward,
	OutOfStamina,
	OutOfMagic,
	Repair,
	LockpickMove,
	LockpickBreak,
	PotionMade,
	CriticalHit,
	SpellFireCast,
	SpellFireImpact,
	SpellFrostCast,
	SpellFrostImpact,
	SpellLightningCast,
	SpellLightningImpact,
	Portal,
	Shrine,
	// Items taken up and put down, kind by kind in the order of EAedirItemSoundKind: up, then down.
	BladeUp,
	BladeDown,
	BluntUp,
	BluntDown,
	BowUp,
	BowDown,
	StaffUp,
	StaffDown,
	LightArmourUp,
	LightArmourDown,
	HeavyArmourUp,
	HeavyArmourDown,
	ClothingUp,
	ClothingDown,
	BookUp,
	BookDown,
	ScrollUp,
	ScrollDown,
	PotionUp,
	PotionDown,
	IngredientUp,
	IngredientDown,
	KeyUp,
	KeyDown,
	GoldUp,
	GoldDown,
	AmmoUp,
	AmmoDown,
	TorchUp,
	TorchDown,
	WoodUp,
	WoodDown,
	MetalUp,
	MetalDown,
	StoneUp,
	StoneDown,
	TorchOut,
	// The player's own recordings: clothing put on, shoes or boots put on, a thing let go of from the hand, and clothing
	// or shoes taken off.
	WearClothing,
	WearShoes,
	ItemRelease,
	TakeOffClothing,
	TakeOffShoes,
	Count UMETA(Hidden)
};

// What an item sounds of when it is taken up or put down.
UENUM(BlueprintType)
enum class EAedirItemSoundKind : uint8
{
	Blade,
	Blunt,
	Bow,
	Staff,
	LightArmour,
	HeavyArmour,
	Clothing,
	Book,
	Scroll,
	Potion,
	Ingredient,
	Key,
	Gold,
	Ammo,
	Torch,
	Wood,
	Metal,
	Stone,
	Count UMETA(Hidden)
};

// One sound of the table: its takes (one is chosen each time, never the same twice running), how loud it is, how far
// its pitch is varied each time, and how soon it may be heard again.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirUISoundEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound")
	EAedirUISound Sound = EAedirUISound::MenuConfirm;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound")
	TArray<TSoftObjectPtr<USoundBase>> Takes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound", meta=(ClampMin="0", ClampMax="4"))
	float Volume = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound")
	FVector2D PitchMinMax = FVector2D(0.97f, 1.03f);

	// Each time a little louder or quieter, by up to this much either way (dB).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound", meta=(ClampMin="0", ClampMax="12", Units="dB"))
	float VolumeJitterDb = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound", meta=(ClampMin="0", Units="s"))
	float MinGapSeconds = 0.03f;

	// Heard again while its last one still rings, the last one fades out over this long, so the tails of a long, soft
	// sound do not pile up in a fast run through a menu. 0 lets it ring on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound", meta=(ClampMin="0", ClampMax="2", Units="s"))
	float FadeLastSeconds = 0.f;
};

// The one table every menu, item and moment sound is played through. Its defaults are the sounds made for Aedir under
// /Game/Aedir/Audio; a data asset of this class saved at /Game/Aedir/Audio/DA_AedirUISounds is used instead when it
// exists, so any sound can be swapped there.
UCLASS(BlueprintType)
class AEDIR_API UAedirUISoundTable : public UDataAsset
{
	GENERATED_BODY()

public:
	UAedirUISoundTable();

	static const UAedirUISoundTable& Get();
	const FAedirUISoundEntry* Find(EAedirUISound Sound) const;

	static const TCHAR* GetName(EAedirUISound Sound);
	static EAedirItemSoundKind GetItemKind(const AAedirItemActor* Item);
	static EAedirUISound GetItemSound(EAedirItemSoundKind Kind, bool bPickUp);

	// The extra gain of the group a sound belongs to: items taken up, items let go of, or none (1).
	float GetGroupGain(EAedirUISound Sound) const;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound")
	TArray<FAedirUISoundEntry> Entries;

	// All of these sounds together, on top of the game's effects volume.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound", meta=(ClampMin="0", ClampMax="4"))
	float MasterVolume = 1.f;

	// Every item taken up (the player's grab recordings and the made take-up sounds), this much off its own volume.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound", meta=(ClampMin="-30", ClampMax="12", Units="dB"))
	float ItemPickUpVolumeDb = -5.f;

	// An item let go of (dropped from the hand), this much off its own volume.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound", meta=(ClampMin="-30", ClampMax="12", Units="dB"))
	float ItemDropVolumeDb = -5.f;

	// A belt weapon drawn already scrapes out of its place in the world: its own take-up sound is this much of full.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound", meta=(ClampMin="0", ClampMax="1"))
	float BeltDrawVolumeShare = 0.55f;

	// Out of stamina is heard when it falls to this share of the most and not again until it has come back above the
	// second share.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|UISound")
	FVector2D OutOfStaminaShareMinMax = FVector2D(0.02f, 0.3f);
};
