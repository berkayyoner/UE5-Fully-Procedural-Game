#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/AedirOffscreenModel.h"
#include "World/AedirOffscreenTypes.h"
#include "AedirOffscreenBody.generated.h"

class AAedirNpc;
class UAedirStatsComponent;
class UAedirWoundComponent;

// The stats and the wounds of a body with no body round them: a record's blood, wounds and senses are lived here by the
// very components a body has (bleeding, clotting, blood coming back, waking, dying), so a record lives by the body's rules.
// Never seen, never ticks of itself, no collision.
UCLASS(NotPlaceable, Transient)
class AEDIR_API AAedirOffscreenStepper : public AActor
{
	GENERATED_BODY()

public:
	AAedirOffscreenStepper();

	UPROPERTY(VisibleAnywhere, Category="Aedir|Offscreen")
	TObjectPtr<UAedirStatsComponent> Stats;

	UPROPERTY(VisibleAnywhere, Category="Aedir|Offscreen")
	TObjectPtr<UAedirWoundComponent> Wounds;
};

// Moves a person between a body in the world and a record, keeping every value both ways (UAedirStatsComponent and
// UAedirWoundComponent let it at what they keep to themselves for that).
struct AEDIR_API FAedirOffscreenBody
{
	// The wound clock of a world, as the wound component reads it.
	static double GetWoundNow(const UWorld* World);

	// The stats and wounds of a body into the record. Clock is the offscreen clock now, WoundNow the wound clock now.
	static void StoreVitals(const UAedirStatsComponent& Stats, const UAedirWoundComponent& Wounds, double Clock, double WoundNow, FAedirOffscreenRecord& Record);

	// The record's stats and wounds into a body's components. A real body (bBody) breaks its bones and loses its limbs as a
	// body does (letting go, going down); the stepper only takes the values.
	static void LoadVitals(const FAedirOffscreenRecord& Record, double Clock, double WoundNow, UAedirStatsComponent& Stats, UAedirWoundComponent& Wounds, bool bBody);

	// Lives the record's body for Seconds by the components' own rules (UAedirWoundComponent::PassTime, then a tick of the
	// stats, as waiting does), starting at Clock.
	static void LiveVitals(FAedirOffscreenRecord& Record, float Seconds, double Clock, AAedirOffscreenStepper& Stepper);

	// A blow worked out by AedirOffscreen::WorkOutBlow lands on the record at Clock: its harm, senses and wound through the
	// stats and wound components, a bone broken. Returns whether a wound was opened or worsened.
	static bool ApplyBlow(FAedirOffscreenRecord& Victim, const AedirOffscreen::FBlow& Blow, double Clock, AAedirOffscreenStepper& Stepper, FRandomStream& Random);

	// Everything the NPC carries, where on it, with its stains (their times moved onto the offscreen clock), cuts and nicks.
	static void StoreGear(const AAedirNpc& Npc, double Clock, TArray<FAedirOffscreenItem>& OutGear);

	// Takes away what the NPC carries now and gives it the record's gear, each thing where it was.
	static void RestoreGear(AAedirNpc& Npc, const TArray<FAedirOffscreenItem>& Gear, double Clock);

	// Spawns a catalog item lying in the world with what happened to it.
	static class AAedirCatalogItem* SpawnItem(UWorld* World, const FAedirOffscreenItem& Item, const FTransform& Where, double Clock);

	// The record of a body in the world, everything kept. Clock is the offscreen clock now.
	static void StoreBody(const AAedirNpc& Npc, double Clock, FAedirOffscreenRecord& Record);

	// A body made of the record, standing (or lying, or dead) where the record is, the ground found under it.
	static AAedirNpc* MakeBody(UWorld* World, FAedirOffscreenRecord& Record, double Clock, float DecayShare);

	// Takes the body and what it carries out of the world.
	static void RemoveBody(AAedirNpc& Npc);

	// Wounds opened off-screen are laid on the skin of the body made of the record: the skin found round the bone the way
	// the wound's Along points out of it, as a blow there would have found it.
	static void LayOffscreenWounds(AAedirNpc& Npc);

	// How many cut-off pieces of the body lie in the world as the wound component keeps them.
	static int32 CountCutPieces(const UAedirWoundComponent& Wounds);

	// A dead body's skin turned towards the decay tint by this share.
	static void TintDecay(AAedirNpc& Npc, float DecayShare);

	// Where the body is: its hips once it lies down, else where it stands.
	static FVector GetBodyLocation(const AAedirNpc& Npc);

	// The ground at a place: of what lies under and over it the nearest to its own height; false where there is none.
	static bool FindGround(const UWorld* World, const FVector& Near, FVector& OutGround, FVector& OutNormal, const AActor* Ignore = nullptr, class UPhysicalMaterial** OutMaterial = nullptr);

	// How a body lies: from its hips to its head and the way its belly faces, both of length 1; false without those bones.
	static bool ReadLie(const AAedirNpc& Npc, FVector& OutHead, FVector& OutBelly);

	// Lays a body gone limp down where its record has it, as it lay before, or on its back or face when nobody has seen it
	// lying: it is turned over whole about its hips instead of dropping from its feet.
	static bool LayDown(AAedirNpc& Npc, const FAedirOffscreenRecord& Record);

	// The land under or over a place, past roofs and trees: where somebody walking far off goes; false where there is none.
	static bool FindLand(const UWorld* World, const FVector& Near, FVector& OutGround);
};
