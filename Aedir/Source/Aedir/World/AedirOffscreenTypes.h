#pragma once

#include "CoreMinimal.h"
#include "Effects/AedirBladeNotchComponent.h"
#include "Items/AedirItemActor.h"
#include "Wounds/AedirWoundTypes.h"
#include "AedirOffscreenTypes.generated.h"

class AAedirNpc;

// What a person off-screen is doing as a record: the pose a body made of it would take is in it too (standing, down,
// dead).
UENUM(BlueprintType)
enum class EAedirOffscreenState : uint8
{
	// On its feet, keeping its day.
	Routine,
	// Going for a foe it has seen.
	Charging,
	// In a fight with someone.
	Fighting,
	// Running from a fight, away from the foe.
	Fleeing,
	// Down on the ground: senseless, out of blood enough to fall, or unable to stand on a broken leg.
	Down,
	// Out of blood, slipping away.
	Dying,
	Dead
};

// What a stretch of the day is for.
UENUM(BlueprintType)
enum class EAedirActivity : uint8
{
	Sleep,
	Eat,
	Work,
	Guard,
	Travel,
	Idle
};

// One stretch of a day's schedule: from this hour on (0 to 24) until the next stretch begins, doing this, at this place,
// facing this way.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirRoutineSlot
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen")
	float StartHour = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen")
	EAedirActivity Activity = EAedirActivity::Idle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen")
	FVector Place = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen")
	float Yaw = 0.f;
};

// Where a thing a person carries is kept on it.
UENUM(BlueprintType)
enum class EAedirGearSlot : uint8
{
	RightHand,
	LeftHand,
	Waist,
	Backpack,
	Worn
};

// One thing a person carries, with what has happened to it: the blood soaked into it (each stain's time on the offscreen
// clock), where blades cut it and the nicks in its edge.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirOffscreenItem
{
	GENERATED_BODY()

	UPROPERTY()
	FName CatalogId;

	UPROPERTY()
	EAedirGearSlot Slot = EAedirGearSlot::Backpack;

	// Which waist slot (0 to 5) or place in the backpack.
	UPROPERTY()
	int32 SlotIndex = 0;

	UPROPERTY()
	TArray<FAedirBloodStain> Stains;

	UPROPERTY()
	TArray<FAedirClothCut> Cuts;

	UPROPERTY()
	TArray<FAedirBladeNotch> Notches;
};

// A thing left lying in the world off-screen (dropped in a fight, left by a body that rotted away): where, and what.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirOffscreenLooseItem
{
	GENERATED_BODY()

	UPROPERTY()
	FAedirOffscreenItem Item;

	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	UPROPERTY()
	float Yaw = 0.f;

	// Set while it lies in the world as an item; it is then that item's to keep, not the record's.
	bool bPlaced = false;
};

// A person of the world kept as data: everything a body made of it needs to be the same body again, and what it needs to
// go on living while nobody sees it. Times are on the offscreen clock (UAedirOffscreenSubsystem::GetClock, seconds).
USTRUCT(BlueprintType)
struct AEDIR_API FAedirOffscreenRecord
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Id = 0;

	// The actor's own name, which its looks are drawn from (AAedirCreature::ApplyAppearance), and the class it is made of.
	UPROPERTY()
	FName ActorName;

	UPROPERTY()
	TSoftClassPtr<AAedirNpc> BodyClass;

	UPROPERTY()
	FString Name;

	UPROPERTY()
	FString Biography;

	UPROPERTY()
	uint8 Role = 0;

	UPROPERTY()
	FName GroupId;

	UPROPERTY()
	FName RaceId;

	UPROPERTY()
	float Aggression = 0.5f;

	UPROPERTY()
	int32 Looter = 0;

	UPROPERTY()
	EAedirOffscreenState State = EAedirOffscreenState::Routine;

	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	UPROPERTY()
	float Yaw = 0.f;

	// How it lay when it was last a body: from its hips to its head, and the way its belly faced; zero when never seen lying.
	UPROPERTY()
	FVector LieHead = FVector::ZeroVector;

	UPROPERTY()
	FVector LieBelly = FVector::ZeroVector;

	// How tall the body stands against the plain one (the actor's scale), for the size of its feet.
	UPROPERTY()
	float BodyScale = 1.f;

	// The day it keeps, and where it is going now.
	UPROPERTY()
	TArray<FAedirRoutineSlot> Schedule;

	UPROPERTY()
	FVector Goal = FVector::ZeroVector;

	UPROPERTY()
	float GoalYaw = 0.f;

	UPROPERTY()
	EAedirActivity Activity = EAedirActivity::Idle;

	// The stats, as UAedirStatsComponent keeps them.
	UPROPERTY()
	float Health = 100.f;

	UPROPERTY()
	float MaxHealth = 100.f;

	UPROPERTY()
	float Blood = 100.f;

	UPROPERTY()
	float BloodCapacity = 100.f;

	UPROPERTY()
	float BloodMaking = 0.f;

	UPROPERTY()
	float Mana = 100.f;

	UPROPERTY()
	float MaxMana = 100.f;

	UPROPERTY()
	float Stamina = 100.f;

	UPROPERTY()
	float MaxStamina = 100.f;

	UPROPERTY()
	float Strength = 10.f;

	UPROPERTY()
	float Athletism = 10.f;

	UPROPERTY()
	TArray<float> Skills;

	UPROPERTY()
	float Hunger = 100.f;

	UPROPERTY()
	float Thirst = 100.f;

	UPROPERTY()
	float Consciousness = 100.f;

	UPROPERTY()
	bool bKnockedOut = false;

	UPROPERTY()
	float KnockoutSecondsLeft = 0.f;

	UPROPERTY()
	float DyingSecondsLeft = 0.f;

	// Seconds since the last blow, for when health and the senses come back.
	UPROPERTY()
	float HealthQuietSeconds = 100.f;

	UPROPERTY()
	float ConsciousnessQuietSeconds = 100.f;

	// The wounds, each StartServerTime the offscreen clock it was opened (or last reopened) at.
	UPROPERTY()
	TArray<FAedirWound> Wounds;

	// How far in each limb is broken (UAedirWoundComponent::GetBreakLevel, two bits a limb), and the limbs cut off.
	UPROPERTY()
	uint8 BrokenLimbs = 0;

	UPROPERTY()
	TArray<FName> SeveredBones;

	// How fast its stumps bleed (blood points a second).
	UPROPERTY()
	float SeverBleedPerSecond = 0.f;

	UPROPERTY()
	TArray<FAedirOffscreenItem> Gear;

	UPROPERTY()
	TArray<FString> RelationKeys;

	UPROPERTY()
	TArray<int32> RelationValues;

	UPROPERTY()
	float ClothWetness = 0.f;

	UPROPERTY()
	TArray<float> ClothDirt;

	UPROPERTY()
	float ClothMudShare = 0.f;

	// When it died, for how far its body has decayed.
	UPROPERTY()
	double DiedClock = 0.0;

	// Up to when it has lived.
	UPROPERTY()
	double LastStepClock = 0.0;

	// Who it fights or runs from (a record's id, or 0), and since when it has been running.
	UPROPERTY()
	int32 FoeId = 0;

	UPROPERTY()
	double FleeStartClock = 0.0;

	// How far it has gone since its last drop of blood and its last footprint (cm), and the foot that steps next.
	UPROPERTY()
	float DripLeftCm = 0.f;

	UPROPERTY()
	float StepLeftCm = 0.f;

	UPROPERTY()
	uint8 NextFoot = 0;

	// The blood it has let out lying still in one place, not yet laid down as a pool (mL), and where.
	UPROPERTY()
	float PoolMl = 0.f;

	UPROPERTY()
	FVector PoolAt = FVector::ZeroVector;

	// Transient: whether it is a body in the world now (then the body is what lives, not the record).
	bool bEmbodied = false;

	bool IsAlive() const { return State != EAedirOffscreenState::Dead; }
	bool IsStanding() const { return State == EAedirOffscreenState::Routine || State == EAedirOffscreenState::Charging || State == EAedirOffscreenState::Fighting || State == EAedirOffscreenState::Fleeing; }
};

// Blood left on the ground off-screen: a drip line's drops gathered into one place (Drops of them, Ml in all, spread round
// Location along the way it went), or a pool where it lay. Clock is when the last of it was shed, RainAt the rain that had
// fallen by then (UAedirOffscreenSubsystem's rain sum), for how much has been washed off since.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirBloodTrace
{
	GENERATED_BODY()

	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	// The way the bleeding one went, along the ground (zero for a pool).
	UPROPERTY()
	FVector2f Way = FVector2f::ZeroVector;

	UPROPERTY()
	float Ml = 0.f;

	UPROPERTY()
	int32 Drops = 0;

	UPROPERTY()
	float SpreadCm = 0.f;

	UPROPERTY()
	bool bPool = false;

	UPROPERTY()
	double Clock = 0.0;

	UPROPERTY()
	double RainAt = 0.0;

	// Set once it lies in the world as real blood, for this play of the map.
	bool bPlaced = false;
};

// How a foot came down.
UENUM(BlueprintType)
enum class EAedirGaitKind : uint8
{
	Walk,
	Run,
	Limp
};

// A footprint left off-screen or on: where, the way the foot pointed (yaw), how long the foot was (cm), which foot, shod
// or bare, how it went, how strong and deep it was made (the footstep's own measures, blood on the sole in Bloody), and when.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirFootprintTrace
{
	GENERATED_BODY()

	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	UPROPERTY()
	FVector Normal = FVector::UpVector;

	UPROPERTY()
	float Yaw = 0.f;

	UPROPERTY()
	float FootCm = 27.f;

	UPROPERTY()
	bool bLeft = false;

	UPROPERTY()
	bool bShod = true;

	UPROPERTY()
	EAedirGaitKind Gait = EAedirGaitKind::Walk;

	UPROPERTY()
	float Strength = 0.5f;

	UPROPERTY()
	float Depth = 0.5f;

	UPROPERTY()
	float Bloody = 0.f;

	UPROPERTY()
	double Clock = 0.0;

	UPROPERTY()
	double RainAt = 0.0;

	UPROPERTY()
	double SnowAt = 0.0;

	bool bPlaced = false;
	TWeakObjectPtr<class UDecalComponent> Decal;
};

UENUM(BlueprintType)
enum class EAedirOffscreenEventKind : uint8
{
	Met,
	Wounded,
	Fled,
	Fell,
	Died,
	Woke,
	Dropped,
	Took,
	Rotted
};

// One line of what happened where and when, for the player to piece together later.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirOffscreenEvent
{
	GENERATED_BODY()

	UPROPERTY()
	double Clock = 0.0;

	UPROPERTY()
	FVector Location = FVector::ZeroVector;

	UPROPERTY()
	EAedirOffscreenEventKind Kind = EAedirOffscreenEventKind::Met;

	UPROPERTY()
	FString Who;

	UPROPERTY()
	FString Other;

	UPROPERTY()
	FString What;
};

// The off-screen world as the save keeps it.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirOffscreenSave
{
	GENERATED_BODY()

	UPROPERTY()
	bool bValid = false;

	UPROPERTY()
	double Clock = 0.0;

	UPROPERTY()
	double RainSum = 0.0;

	UPROPERTY()
	double SnowSum = 0.0;

	UPROPERTY()
	int32 NextId = 1;

	UPROPERTY()
	TArray<FAedirOffscreenRecord> Records;

	// The traces, kept here while the save is made or read, and written into it packed (PackedBlood, PackedFootprints):
	// tens of thousands of them would take tens of megabytes as properties.
	TArray<FAedirBloodTrace> Blood;
	TArray<FAedirFootprintTrace> Footprints;

	UPROPERTY()
	TArray<uint8> PackedBlood;

	UPROPERTY()
	TArray<uint8> PackedFootprints;

	UPROPERTY()
	TArray<FAedirOffscreenLooseItem> Items;

	UPROPERTY()
	TArray<FAedirOffscreenEvent> Events;

	// Blood and Footprints into their packed bytes, and back out of them.
	void Pack();
	void Unpack();
};
