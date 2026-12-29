#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "World/AedirOffscreenModel.h"
#include "World/AedirOffscreenTypes.h"
#include "AedirOffscreenSubsystem.generated.h"

class AAedirNpc;
class AAedirOffscreenStepper;
class UDecalComponent;
class UMaterialInterface;

// A fight between records off-screen: who is on each side, when each throws its next blow (offscreen clock), the clock
// the fight has been fought up to, and its own dice.
struct FAedirOffscreenFight
{
	TArray<int32> Sides[2];
	TMap<int32, double> NextBlowAt;
	double Clock = 0.0;
	FVector Where = FVector::ZeroVector;
	FRandomStream Random;
};

// The world going on where the player is not. People far from every player are kept as records (FAedirOffscreenRecord)
// and live on, on a clock of their own: their wounds bleed and close by the body's rules, they keep their day, meet their
// foes, fight, run, fall and die, and leave blood and prints behind. Near a player they are bodies again with every value
// kept, and what they left is laid in the world, aged by the time gone by and the weather since. All of it goes into the
// save. Server or standalone only.
UCLASS()
class AEDIR_API UAedirOffscreenSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// The offscreen clock: seconds of play, moved on by waiting as the bodies are, kept in the save.
	double GetClock() const { return Clock; }
	// The hour of the day (0 to 24) at a time on the clock.
	float GetHourAt(double At) const;
	// The rain and snow fallen so far, as full-intensity seconds.
	AedirOffscreen::FWeatherSums GetWeatherSums() const;

	const TArray<FAedirOffscreenRecord>& GetRecords() const { return Records; }
	FAedirOffscreenRecord* FindRecord(int32 Id);
	const TArray<FAedirBloodTrace>& GetBloodTraces() const { return BloodTraces; }
	const TArray<FAedirFootprintTrace>& GetFootprintTraces() const { return FootprintTraces; }
	const TArray<FAedirOffscreenEvent>& GetEvents() const { return Events; }
	const TArray<FAedirOffscreenLooseItem>& GetLooseItems() const { return LooseItems; }
	int32 GetFightCount() const { return Fights.Num(); }

	// A new record, given its id and lived from now on. Returns the id.
	int32 AddRecord(const FAedirOffscreenRecord& Record);

	// The NPC made a record and taken out of the world. Returns the record's id, or 0.
	int32 TakeIntoRecord(AAedirNpc* Npc);

	// The record made a body again, where it is. Null if it could not be.
	AAedirNpc* MakeIntoBody(int32 Id);

	// The body made of a record, if there is one now.
	AAedirNpc* GetBody(int32 Id) const;

	// Lives the record up to the clock (at most MostCatchUpSeconds of it at once), as its turn does; past Deadline (platform
	// seconds, 0 for none) it stops between pieces and lives the rest on its next turn.
	void LiveRecord(FAedirOffscreenRecord& Record, double Deadline = 0.0);

	// Moves the clock on by this many seconds at once (waiting moves it by itself), as if they had gone by.
	void Advance(double Seconds);

	// Rain and snow fallen at once, as full-intensity seconds (for tests).
	void AddWeather(double RainSeconds, double SnowSeconds) { RainSum += FMath::Max(RainSeconds, 0.0); SnowSum += FMath::Max(SnowSeconds, 0.0); }

	// Traces left somewhere kept with the rest, merged and capped as they are.
	void KeepTracesNow(AedirOffscreen::FTraceSink& Sink) { KeepTraces(Sink); }

	// The record gone, without a trace (its body, if it has one, stays as it is).
	void RemoveRecord(int32 Id);

	// Looks once for foes that see each other, and fights the fights on to the clock.
	// Past Deadline (platform seconds, 0 for none) each stops and goes on from there the next time.
	void LookForFoes(double Deadline = 0.0);
	void FightOn(double Deadline = 0.0);

	// The off-screen world into the save, the bodies in the world read into their records first, the blood and prints lying
	// in the world kept with the traces; and back out of it, the bodies the save has records of taken out of the world to be
	// made again as the player nears them.
	void WriteSave(FAedirOffscreenSave& Out);
	void ReadSave(const FAedirOffscreenSave& In);

	// Lays the traces near the players in the world now, however long it takes (for tests); and what was laid.
	void PlaceTracesNow();
	int32 GetPlacedDrops() const { return PlacedDrops; }
	int32 GetPlacedPrints() const { return PlacedPrints; }

	// Makes up a population off-screen round a place, out of the players' reach: villagers keeping working days, guards on
	// watch between posts, bandits roaming between camps. Returns how many.
	int32 Seed(int32 Count, const FVector& Around, float InnerCm, float OuterCm, int32 RandomSeed);

	// How long the records and traces took on the game thread, per frame (ms): this frame, the mean and the worst since the
	// last reset.
	float GetLastMs() const { return LastMs; }
	float GetMeanMs() const { return TimedFrames > 0 ? static_cast<float>(TimedMs / TimedFrames) : 0.f; }
	float GetPeakMs() const { return PeakMs; }
	void ResetTiming() { TimedMs = 0.0; TimedFrames = 0; PeakMs = 0.f; PartPeakMs[0] = PartPeakMs[1] = PartPeakMs[2] = PartPeakMs[3] = 0.f; }
	// The worst of each part since the last reset (ms): looking for foes, fighting, living records, laying traces.
	float GetPartPeakMs(int32 Part) const { return Part >= 0 && Part < 4 ? PartPeakMs[Part] : 0.f; }
	// How many record turns were lived in all, and in the last frame.
	int32 GetTurns() const { return Turns; }

	AAedirOffscreenStepper* GetStepper();

	// Adds a line to the event log.
	void Tell(EAedirOffscreenEventKind Kind, const FAedirOffscreenRecord& Who, const FAedirOffscreenRecord* Other, const FVector& Where, double At, const FString& What = FString());

private:
	void AdvanceClock(float DeltaTime);
	void GatherPlayers(TArray<FVector>& Out) const;
	float NearestPlayerDistance(const FVector& Where, const TArray<FVector>& Players) const;
	void SweepBodies(const TArray<FVector>& Players);
	void ChangeBodies();
	// Lays the bodies made lying down on the ground, once each has gone limp.
	void LayBodies();
	void StepRecords(double StartSeconds, double BudgetSeconds, float DeltaTime);
	void LiveSlice(FAedirOffscreenRecord& Record, float Seconds, double At, AedirOffscreen::FTraceSink& Sink);
	/** Sets a record that walked Moved cm onto the ground under it, where there is ground to find. */
	void FollowGround(FAedirOffscreenRecord& Record, float Moved) const;
	void KeepTraces(AedirOffscreen::FTraceSink& Sink);
	void JoinFight(FAedirOffscreenRecord& Record, FAedirOffscreenRecord& Foe, double At);
	void LeaveFights(int32 Id);
	void Strike(FAedirOffscreenFight& Fight, int32 StrikerId);
	void StartFleeing(FAedirOffscreenRecord& Record, const FAedirOffscreenRecord& From, double At);
	void DropHeld(FAedirOffscreenRecord& Record, double At);
	void Rot(int32 Index);
	void PlaceTraces(double StartSeconds, double BudgetSeconds, bool bAll);
	bool PlaceBlood(FAedirBloodTrace& Trace, int32& DropsLeft);
	bool PlaceFootprint(FAedirFootprintTrace& Trace);
	void AgeNewestSplat(UDecalComponent* Before, int32 CountBefore, float AgeSeconds);
	void SnapshotWorldTraces(FAedirOffscreenSave& Out) const;
	float GetDaySeconds() const;
	bool IsServer() const;

	UPROPERTY(Transient)
	TObjectPtr<AAedirOffscreenStepper> Stepper;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> PrintMaterial;

	double Clock = 0.0;
	double RainSum = 0.0;
	double SnowSum = 0.0;
	// The hour of the day at clock 0, worked out again each frame so the day's own clock (or one held still) gives the hour.
	double HourAtZero = 0.0;
	double LastHourShift = 0.0;
	bool bHourShiftKnown = false;
	int32 NextId = 1;

	TArray<FAedirOffscreenRecord> Records;
	TMap<int32, TWeakObjectPtr<AAedirNpc>> Bodies;
	TMap<TObjectKey<AAedirNpc>, int32> RecordOfBody;
	TArray<FAedirBloodTrace> BloodTraces;
	TArray<FAedirFootprintTrace> FootprintTraces;
	// How many prints are kept in each square of the ground.
	TMap<FIntPoint, int32> PrintsInCell;
	TArray<FAedirOffscreenLooseItem> LooseItems;
	TArray<FAedirOffscreenEvent> Events;
	TArray<FAedirOffscreenFight> Fights;
	// The splats this subsystem laid from its traces, so they are not kept again from the world at a save.
	TSet<TWeakObjectPtr<UDecalComponent>> LaidSplats;

	// Who stands where, by squares as wide as one sees, and the next record to look round for foes.
	TMap<FIntPoint, TArray<int32, TInlineAllocator<8>>> FoeGrid;
	int32 LookCursor = 0;
	TArray<int32> ToMake;
	TArray<int32> ToTake;
	// The bodies made of people off their feet, and the world's time by which each must have gone limp to be laid down.
	TMap<int32, double> ToLay;
	float ProximityLeft = 0.f;
	float LookLeft = 0.f;
	int32 StepCursor = 0;
	float StepCarry = 0.f;
	int32 BloodCursor = 0;
	int32 PrintCursor = 0;
	FRandomStream Random = FRandomStream(0xAED1);

	int32 PlacedDrops = 0;
	int32 PlacedPrints = 0;
	int32 Turns = 0;
	float LastMs = 0.f;
	float PeakMs = 0.f;
	float PartPeakMs[4] = { 0.f, 0.f, 0.f, 0.f };
	double TimedMs = 0.0;
	int64 TimedFrames = 0;
};
