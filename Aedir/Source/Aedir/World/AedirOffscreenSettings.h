#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AedirOffscreenSettings.generated.h"

// How the world goes on living where the player is not (UAedirOffscreenSubsystem): when people become records and bodies
// again, how fast the records live, how they keep their day, meet, fight and run, and what they leave behind.
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Aedir Offscreen World"))
class AEDIR_API UAedirOffscreenSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAedirOffscreenSettings();

	static const UAedirOffscreenSettings& Get() { return *GetDefault<UAedirOffscreenSettings>(); }

	// People far from every player live on as records, and bodies come back as they near.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen")
	bool bEnabled = true;

	// A record nearer a player than the first distance (cm) is made a body again; a body further than the second is made a
	// record. The gap between them keeps one at the edge from going back and forth.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen", meta=(Units="cm"))
	FVector2D BodyNearFarCm = FVector2D(6000.f, 9000.f);

	// How often the distances to the players are looked at (s), and how many bodies are made or put away in one frame at
	// the most, so a crowd coming into view costs no hitch.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen", meta=(ClampMin="0.05", Units="s"))
	float ProximitySeconds = 0.5f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen", meta=(ClampMin="1"))
	int32 MostBodyChangesPerFrame = 1;

	// Each record lives on this often (s of the offscreen clock): a few times a game minute (one game minute is three
	// seconds of play). A record's turn lives all the time it is owed, at most MostCatchUpSeconds at once, in pieces of at
	// most SubStepSeconds; what is left waits for its next turn, so a long wait is caught up over a few frames.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen", meta=(ClampMin="0.1", Units="s"))
	float StepSeconds = 1.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen", meta=(ClampMin="1", Units="s"))
	float MostCatchUpSeconds = 600.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen", meta=(ClampMin="0.1", Units="s"))
	float SubStepSeconds = 5.f;

	// The game thread time the records and the traces may take in one frame (ms); past it the rest waits for the next frame.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen", meta=(ClampMin="0.01", Units="ms"))
	float BudgetMs = 0.4f;

	// How fast a record walks and runs (cm/s), and the share of that it keeps limping on a broken foot. Badly hurt it
	// slows: below SlowFromHealthShare of its health down to SlowestSpeedShare at none.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Moving", meta=(Units="cm/s"))
	FVector2D WalkRunCmPerSec = FVector2D(150.f, 420.f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Moving", meta=(ClampMin="0", ClampMax="1"))
	float LimpSpeedShare = 0.55f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Moving", meta=(ClampMin="0", ClampMax="1"))
	float SlowFromHealthShare = 0.6f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Moving", meta=(ClampMin="0", ClampMax="1"))
	float SlowestSpeedShare = 0.35f;

	// Within this of where it is going (cm) a record is there.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Moving", meta=(Units="cm"))
	float ArriveCm = 80.f;

	// A made-up day (MakeDaySchedule): up at the first hour, at work from the second, a meal at midday (third), work again
	// till the fourth, the evening at the eating place, asleep from the fifth.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine")
	float WakeHour = 6.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine")
	float WorkHour = 7.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine")
	float MealHour = 12.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine")
	float WorkEndHour = 18.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine")
	float SleepHour = 22.f;

	// A guard's watch: on from the first hour to the second, the rest of the day off at home, and it walks between its
	// posts this often (game hours).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine")
	FVector2D GuardShiftHours = FVector2D(6.f, 18.f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine", meta=(ClampMin="0.25"))
	float GuardPostHours = 2.f;

	// People see to their hunger and thirst from what they carry when things are quiet, as an NPC body does: below this
	// much of either they eat or drink this much of it.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine", meta=(ClampMin="0", ClampMax="100"))
	float EatBelow = 35.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Routine", meta=(ClampMin="0", ClampMax="100"))
	float MealPoints = 45.f;

	// A foe is seen this far off (cm) and gone for; the fight starts within the second distance.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(Units="cm"))
	FVector2D SightEngageCm = FVector2D(2000.f, 250.f);

	// How often the records look about for foes (s).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="0.1", Units="s"))
	float LookSeconds = 1.f;

	// Each fighter tries a blow every so long (s): RoundSeconds, longer for the calm (no aggression) by up to the share.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="0.2", Units="s"))
	float RoundSeconds = 1.5f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="0"))
	float CalmRoundShare = 0.6f;

	// A blow lands this often, from no skill with the weapon to a master's; the foe turns it aside this often by its own
	// skill. Out of breath, both fall off by up to TiredShare.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters")
	FVector2D HitChanceMinMax = FVector2D(0.35f, 0.75f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters")
	FVector2D GuardChanceMinMax = FVector2D(0.1f, 0.45f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="0", ClampMax="1"))
	float TiredShare = 0.5f;

	// How fast the striking part comes in (cm/s), from the weakest arm to the strongest: a weapon's, and a fist's. The
	// blow's energy is then worked out as the real fight does (UAedirCombatComponent::ComputeImpactEnergy) from the weapon's
	// weight with the arm's (ArmMassKg times the combat component's WeaponArmMassShare), or the fist's FistMassKg.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(Units="cm/s"))
	FVector2D WeaponSpeedCmPerSecMinMax = FVector2D(900.f, 1500.f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(Units="cm/s"))
	FVector2D FistSpeedCmPerSecMinMax = FVector2D(600.f, 1000.f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="0"))
	float ArmMassKg = 3.5f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="0"))
	float FistMassKg = 1.2f;

	// How often a blow lands on the head, the trunk, an arm and a leg (weights).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters")
	FVector4f ZoneWeights = FVector4f(0.2f, 0.45f, 0.2f, 0.15f);

	// Each blow thrown costs this much breath.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="0"))
	float StaminaPerBlow = 8.f;

	// A fighter runs once its health falls below this share, from the calmest (first) to the fiercest (second), or its blood
	// below FleeBloodShare; it runs until FleeSafeCm from the foe, for FleeMostSeconds at the most.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters")
	FVector2D FleeHealthShareMinMax = FVector2D(0.5f, 0.2f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="0", ClampMax="1"))
	float FleeBloodShare = 0.6f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(Units="cm"))
	float FleeSafeCm = 4000.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(Units="s"))
	float FleeMostSeconds = 120.f;

	// The blunt blows landing on one bone split the skin there after this many.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Encounters", meta=(ClampMin="1"))
	int32 SplitAfterBlows = 3;

	// The most blood, footprint and event records kept; past it the oldest go.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="1"))
	int32 MostBloodTraces = 3000;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="1"))
	int32 MostFootprintTraces = 20000;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="1"))
	int32 MostEvents = 300;

	// Drops of one bleeding walk within this of each other (cm) and this soon after each other (s) are kept as one record;
	// pools within PoolMergeCm are one pool.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="cm"))
	float BloodMergeCm = 40.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="s"))
	float BloodMergeSeconds = 60.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="cm"))
	float PoolMergeCm = 60.f;

	// A body lying still lays its blood down as a pool once this much has come out (mL).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="0.1"))
	float PoolLeastMl = 3.f;

	// How a wound's drops come, as the wound's own drips do (UAedirWoundComponent): a stab or a split drips at random
	// gaps in the first range divided by its bleeding (blood points a second, times the wound's SplitDripsPerBleed for a
	// split) held within the second, each drop NonCutDropMl; a cut a drop for every CutDripDropMl it lets out.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="s"))
	FVector2D DripGapSecondsMinMax = FVector2D(0.15f, 0.6f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces")
	FVector2D DripRateMinMax = FVector2D(0.2f, 2.5f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="0.001"))
	float NonCutDropMl = 0.11f;

	// Drops fall this far from a wound to the ground (cm), for how wide they spread where they land.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="cm"))
	float DripFallCm = 95.f;

	// A step is this long walking and running (cm, at the plain body's size), each foot this far to its side, and the foot
	// this long. Prints of one place (a square FootprintCellCm across) are kept up to FootprintsPerCell; more there are
	// not recorded.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="cm"))
	FVector2D StepWalkRunCm = FVector2D(70.f, 120.f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="cm"))
	float FootSideCm = 9.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="cm"))
	float FootCm = 27.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="cm"))
	float FootprintCellCm = 150.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="1"))
	int32 FootprintsPerCell = 8;

	// A footprint off-screen is made this strong and this deep (the footstep's own measures on soft ground: a dirt print's
	// strength, UAedirFootstepComponent::FootprintSoftDepth). Laid on hard ground (a ground whose physical material presses
	// in less than HardGroundDepth) it lasts only HardGroundLifeShare of a print's life.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces")
	FVector2D FootprintStrengthDepth = FVector2D(0.5f, 1.f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="0", ClampMax="2"))
	float HardGroundDepth = 0.3f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="0", ClampMax="1"))
	float HardGroundLifeShare = 0.35f;

	// Traces nearer a player than the first distance (cm) are laid in the world as real blood and prints; a trace laid is
	// laid again only after the player has been further than the second.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(Units="cm"))
	FVector2D TraceNearFarCm = FVector2D(6000.f, 9000.f);

	// At most this many drops are laid in one frame.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="1"))
	int32 MostDropsPerFrame = 24;

	// Rain washes blood off: after this many seconds of full rain (less hard rain counts less) about two thirds of it is
	// gone, and a trace washed past WashedGoneShare is not laid at all. Prints fade by rain the same way over
	// FootprintRainSeconds, and snow fills them over FootprintSnowSeconds of full snow.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="1", Units="s"))
	float BloodRainSeconds = 600.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="0", ClampMax="1"))
	float WashedGoneShare = 0.9f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="1", Units="s"))
	float FootprintRainSeconds = 900.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Traces", meta=(ClampMin="1", Units="s"))
	float FootprintSnowSeconds = 600.f;

	// A dead body decays over this many game days and is then gone, what it carried left lying where it lay; the skin turns
	// towards DecayTint by up to DecayTintShare as it goes.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Body", meta=(ClampMin="0.05"))
	float BodyDecayGameDays = 6.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Body")
	FLinearColor DecayTint = FLinearColor(0.42f, 0.4f, 0.31f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Body", meta=(ClampMin="0", ClampMax="1"))
	float DecayTintShare = 0.55f;

	// A body that comes back lying is laid with its hips this far over the ground (cm) and let settle from there.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Body", meta=(ClampMin="5.0", Units="cm"))
	float LayLiftCm = 22.f;

	// One nobody has seen lying yet lies on its back or its face, turned over from there by this many degrees either way.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Body", meta=(Units="deg"))
	FVector2D LayRollDegreesMinMax = FVector2D(-50.f, 50.f);

	// How long a body is waited for to go limp before it is left as it is (s).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Offscreen|Body", meta=(ClampMin="0.1", Units="s"))
	float LayWaitSeconds = 2.f;
};
