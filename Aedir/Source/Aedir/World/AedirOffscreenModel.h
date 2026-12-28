#pragma once

#include "CoreMinimal.h"
#include "Combat/AedirCombatTypes.h"
#include "Creature/AedirCreatureTypes.h"
#include "Math/RandomStream.h"
#include "World/AedirOffscreenTypes.h"

class UAedirOffscreenSettings;

// The rules the off-screen world lives by, free of any world: a day's schedule, a walk with the prints and the blood it
// leaves, a blow between two records worked out from the real fight's numbers, and how traces age, wash off and merge.
namespace AedirOffscreen
{
	// The stretch of the schedule that holds at this hour (0 to 24): the last one begun by then, else the day's last
	// (begun the evening before). Null for an empty schedule.
	AEDIR_API const FAedirRoutineSlot* PickSlot(const TArray<FAedirRoutineSlot>& Schedule, float Hour);

	// A working day: asleep at home, a meal at home on waking, work, a meal at the eating place, work, the evening there.
	AEDIR_API TArray<FAedirRoutineSlot> MakeDaySchedule(const FVector& Home, float HomeYaw, const FVector& Work, float WorkYaw, const FVector& Eat, float EatYaw, const UAedirOffscreenSettings& Settings);

	// A guard's day: walks between its posts through the watch, a meal and sleep at home the rest of it.
	AEDIR_API TArray<FAedirRoutineSlot> MakeGuardSchedule(const FVector& Home, float HomeYaw, const TArray<FVector>& Posts, const UAedirOffscreenSettings& Settings);

	// One who roams (a bandit, a beast): from place to place every so many hours, sleeping at the first.
	AEDIR_API TArray<FAedirRoutineSlot> MakeRoamSchedule(const TArray<FVector>& Places, float HoursEach, const UAedirOffscreenSettings& Settings);

	// How far in a limb is broken, from the two bits of it in BrokenLimbs.
	inline int32 BreakLevel(uint8 BrokenLimbs, EAedirLimb Limb) { return (BrokenLimbs >> (2 * static_cast<int32>(Limb))) & 3; }

	// Whether the legs can carry it: neither broken above the ankle nor cut off.
	AEDIR_API bool HasLegsToStand(const FAedirOffscreenRecord& Record);

	// Whether it can be on its feet at all: not senseless, not dying or dead, legs to stand on.
	AEDIR_API bool CanStand(const FAedirOffscreenRecord& Record);

	// How much of its speed it has: slowed badly hurt, limping on a broken foot.
	AEDIR_API float SpeedShare(const FAedirOffscreenRecord& Record, const UAedirOffscreenSettings& Settings);

	// How a step of it goes.
	AEDIR_API EAedirGaitKind GaitOf(const FAedirOffscreenRecord& Record, bool bRun);

	// The blood its wounds let out where it can be seen, as the wounds' own drips would at this clock: drops a second and mL
	// a second.
	AEDIR_API void GetVisibleFlow(const TArray<FAedirWound>& Wounds, double Clock, const UAedirOffscreenSettings& Settings, float& OutDropsPerSecond, float& OutMlPerSecond);

	// Whether blood runs down onto a foot: an open wound on a leg that still bleeds.
	AEDIR_API bool BleedsOntoFeet(const TArray<FAedirWound>& Wounds, double Clock);

	// Whether what it wears covers its feet.
	AEDIR_API bool IsShod(const FAedirOffscreenRecord& Record);

	// What a walk leaves behind, gathered as it is walked; the subsystem keeps it.
	struct FTraceSink
	{
		TArray<FAedirBloodTrace> Blood;
		TArray<FAedirFootprintTrace> Prints;
	};

	// The sums of the rain and snow fallen so far (full-intensity seconds), for the traces made now.
	struct FWeatherSums
	{
		double Rain = 0.0;
		double Snow = 0.0;
	};

	// Walks the record towards Target for Seconds starting at Clock, at most Speed cm/s, leaving a print at every step and
	// its drops along the way as it bleeds. Returns how far it went (cm); it stops at Target.
	AEDIR_API float Walk(FAedirOffscreenRecord& Record, const FVector& Target, float Speed, bool bRun, float Seconds, double Clock, const FWeatherSums& Weather, const UAedirOffscreenSettings& Settings, FTraceSink& Sink);

	// The record lies or stands still for Seconds starting at Clock: what it bleeds gathers under it, laid down as a pool
	// once there is enough of it (or Flush).
	AEDIR_API void BleedInPlace(FAedirOffscreenRecord& Record, float Seconds, double Clock, const FWeatherSums& Weather, const UAedirOffscreenSettings& Settings, FTraceSink& Sink, bool bFlush = false);

	// One blow between two records: whether it landed, where, how hard, what the armour there took and what it does to the
	// body, worked out with the real fight's numbers (UAedirCombatComponent and UAedirWoundComponent defaults, the item
	// catalog's weapons and armour).
	struct FBlow
	{
		bool bLanded = false;
		bool bGuarded = false;
		EAedirBodyZone Zone = EAedirBodyZone::Torso;
		FName Bone;
		EAedirDamageType DamageType = EAedirDamageType::Blunt;
		float EnergyJoules = 0.f;
		float Protection = 0.f;
		// The harm to the health and how (UAedirStatsComponent::ApplyDamage), the senses it takes (UAedirStatsComponent::
		// LoseConsciousness) and whether it is a blow to the head to knock out with (TakeHeadBlow).
		float Harm = 0.f;
		EAedirHarm HarmKind = EAedirHarm::Blow;
		float Senses = 0.f;
		bool bHead = false;
		// The wound it opens, if any (Type, Severity 0 to 1, how deep a cut goes), and the bone it breaks.
		bool bWound = false;
		EAedirWoundType WoundType = EAedirWoundType::Bruise;
		float Severity = 0.f;
		float DeepShare = 0.f;
		bool bToBone = false;
		int32 BreakLevel = 0;
		EAedirLimb BreakLimb = EAedirLimb::LeftArm;
	};

	// The weapon in its right hand (or its left), or none.
	AEDIR_API FName GetWeaponId(const FAedirOffscreenRecord& Record);

	// What the striker throws at the victim; changes neither.
	AEDIR_API FBlow WorkOutBlow(const FAedirOffscreenRecord& Striker, const FAedirOffscreenRecord& Victim, FRandomStream& Random, const UAedirOffscreenSettings& Settings);

	// How long between one record's blows in a fight (s).
	AEDIR_API float RoundSecondsOf(const FAedirOffscreenRecord& Record, const UAedirOffscreenSettings& Settings);

	// Whether a fighter has had enough and runs.
	AEDIR_API bool WantsToFlee(const FAedirOffscreenRecord& Record, const UAedirOffscreenSettings& Settings);

	// The wound a blow opens, laid on its bone (bone-local, as a body's wound would be), opened at Clock; Id unique among
	// the record's wounds.
	AEDIR_API FAedirWound MakeWound(const FAedirOffscreenRecord& Record, const FBlow& Blow, double Clock, FRandomStream& Random);

	// How much of the blood a trace was made of the rain since has washed off (0 to 1).
	AEDIR_API float WashedShare(double RainSince, float RainSeconds);

	// How much of a footprint is left: faded by its age over its life, faster in rain, filled by snow (0 to 1).
	AEDIR_API float FootprintLeft(double AgeSeconds, float LifeSeconds, double RainSince, double SnowSince, const UAedirOffscreenSettings& Settings);

	// Adds a blood trace to the store, into a near one of the same kind and time where there is one, the oldest given up
	// past the most kept. Returns the index it went into.
	AEDIR_API int32 AddBloodTrace(TArray<FAedirBloodTrace>& Store, const FAedirBloodTrace& Trace, const UAedirOffscreenSettings& Settings);
}
