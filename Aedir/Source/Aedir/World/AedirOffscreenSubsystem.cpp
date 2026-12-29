#include "World/AedirOffscreenSubsystem.h"

#include "Aedir.h"
#include "Combat/AedirCombatComponent.h"
#include "Components/DecalComponent.h"
#include "Creature/AedirGroupSubsystem.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirItemCatalog.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Npc/AedirNpc.h"
#include "Physics/AedirBalanceComponent.h"
#include "Surface/AedirFootprintSubsystem.h"
#include "Surface/AedirFootstepComponent.h"
#include "Surface/AedirPhysicalMaterial.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSubsystem.h"
#include "World/AedirOffscreenBody.h"
#include "World/AedirOffscreenSettings.h"
#include "Wounds/AedirBloodSubsystem.h"
#include "Wounds/AedirWoundComponent.h"

static TAutoConsoleVariable<int32> CVarAedirOffscreenLay(TEXT("aedir.OffscreenLay"), 0, TEXT("A body made of somebody dead or down off-screen is laid on the ground as it lay (1), instead of dropping from its feet (0)."));
static TAutoConsoleVariable<int32> CVarAedirOffscreenLog(TEXT("aedir.OffscreenLog"), 0, TEXT("Logs what the people kept as records off-screen do: becoming records and bodies, meeting, blows, running, falling, dying, traces laid (1)."));

namespace
{
	// Traces are looked over this many a frame for whether a player has come near them.
	constexpr int32 OffscreenTraceChecksPerFrame = 256;
	// At most this many blows are fought in one fight in one frame; the rest wait for the next frame.
	constexpr int32 OffscreenBlowsPerFrame = 32;
	// A pool is laid back in parts of about this much blood (mL), at most OffscreenPoolMostParts of them.
	constexpr float OffscreenPoolPartMl = 8.f;
	constexpr int32 OffscreenPoolMostParts = 12;
	// The most drops one blood trace is laid back as.
	constexpr int32 OffscreenMostDropsPerTrace = 40;
	// A stain fades out over the last share of its life, as the blood subsystem fades it.
	constexpr float OffscreenSplatFadeStart = 0.9f;
	constexpr float OffscreenSplatFadeShare = 0.1f;
	// A print's shape against the length of the foot, as the footsteps lay it: 4 cm deep, 6 cm wide to 14 cm long a side.
	constexpr float OffscreenPrintDepthCm = 4.f;
	constexpr float OffscreenPrintWidthShare = 6.f / 28.f;
	// The colour of a dirt print and of a bloody one, as the footsteps lay them.
	const FLinearColor OffscreenDirtPrint(0.11f, 0.085f, 0.06f);
	const FLinearColor OffscreenBloodPrint(0.2f, 0.006f, 0.006f);
	// Dropped things lie scattered this far round where they fell (cm).
	constexpr float OffscreenDropScatterCm = 60.f;
	// A looter takes up a weapon lying this near (cm).
	constexpr float OffscreenLootReachCm = 400.f;

	bool OffscreenLogOn()
	{
		return CVarAedirOffscreenLog.GetValueOnGameThread() != 0;
	}

	const TCHAR* OffscreenStateName(EAedirOffscreenState State)
	{
		switch (State)
		{
		case EAedirOffscreenState::Routine: return TEXT("routine");
		case EAedirOffscreenState::Charging: return TEXT("charging");
		case EAedirOffscreenState::Fighting: return TEXT("fighting");
		case EAedirOffscreenState::Fleeing: return TEXT("fleeing");
		case EAedirOffscreenState::Down: return TEXT("down");
		case EAedirOffscreenState::Dying: return TEXT("dying");
		case EAedirOffscreenState::Dead: return TEXT("dead");
		}
		return TEXT("?");
	}

	const TCHAR* OffscreenEventName(EAedirOffscreenEventKind Kind)
	{
		switch (Kind)
		{
		case EAedirOffscreenEventKind::Met: return TEXT("met");
		case EAedirOffscreenEventKind::Wounded: return TEXT("wounded");
		case EAedirOffscreenEventKind::Fled: return TEXT("fled from");
		case EAedirOffscreenEventKind::Fell: return TEXT("fell");
		case EAedirOffscreenEventKind::Died: return TEXT("died");
		case EAedirOffscreenEventKind::Woke: return TEXT("got up");
		case EAedirOffscreenEventKind::Dropped: return TEXT("dropped");
		case EAedirOffscreenEventKind::Took: return TEXT("took");
		case EAedirOffscreenEventKind::Rotted: return TEXT("rotted away");
		}
		return TEXT("?");
	}

	FIntPoint OffscreenCell(const FVector& Where, float CellCm)
	{
		const float Cell = FMath::Max(CellCm, 1.f);
		return FIntPoint(FMath::FloorToInt(Where.X / Cell), FMath::FloorToInt(Where.Y / Cell));
	}

	int32 OffscreenSideOf(const FAedirOffscreenFight& Fight, int32 Id)
	{
		return Fight.Sides[0].Contains(Id) ? 0 : Fight.Sides[1].Contains(Id) ? 1 : INDEX_NONE;
	}
}

bool UAedirOffscreenSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE);
}

void UAedirOffscreenSubsystem::Deinitialize()
{
	if (IsValid(Stepper))
	{
		Stepper->Destroy();
	}
	Stepper = nullptr;
	Super::Deinitialize();
}

TStatId UAedirOffscreenSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirOffscreenSubsystem, STATGROUP_Tickables);
}

bool UAedirOffscreenSubsystem::IsServer() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() != NM_Client;
}

float UAedirOffscreenSubsystem::GetDaySeconds() const
{
	return FMath::Max(AAedirWeatherManager::GetDayRealSeconds(), 1.f);
}

float UAedirOffscreenSubsystem::GetHourAt(double At) const
{
	const double Hour = FMath::Fmod(HourAtZero + At * 24.0 / GetDaySeconds(), 24.0);
	return static_cast<float>(Hour < 0.0 ? Hour + 24.0 : Hour);
}

AedirOffscreen::FWeatherSums UAedirOffscreenSubsystem::GetWeatherSums() const
{
	AedirOffscreen::FWeatherSums Sums;
	Sums.Rain = RainSum;
	Sums.Snow = SnowSum;
	return Sums;
}

FAedirOffscreenRecord* UAedirOffscreenSubsystem::FindRecord(int32 Id)
{
	return Id > 0 ? Records.FindByPredicate([Id](const FAedirOffscreenRecord& Record) { return Record.Id == Id; }) : nullptr;
}

AAedirNpc* UAedirOffscreenSubsystem::GetBody(int32 Id) const
{
	const TWeakObjectPtr<AAedirNpc>* Body = Bodies.Find(Id);
	return Body ? Body->Get() : nullptr;
}

AAedirOffscreenStepper* UAedirOffscreenSubsystem::GetStepper()
{
	if (!IsValid(Stepper))
	{
		if (UWorld* World = GetWorld())
		{
			FActorSpawnParameters Params;
			Params.Name = MakeUniqueObjectName(World->PersistentLevel, AAedirOffscreenStepper::StaticClass(), TEXT("OffscreenRecords"));
			Params.ObjectFlags = RF_Transient;
			Stepper = World->SpawnActor<AAedirOffscreenStepper>(AAedirOffscreenStepper::StaticClass(), FTransform::Identity, Params);
		}
	}
	return Stepper;
}

int32 UAedirOffscreenSubsystem::AddRecord(const FAedirOffscreenRecord& Record)
{
	FAedirOffscreenRecord& Added = Records.Add_GetRef(Record);
	Added.Id = NextId++;
	Added.LastStepClock = Clock;
	Added.bEmbodied = false;
	if (Added.Skills.Num() != static_cast<int32>(EAedirSkill::Count))
	{
		Added.Skills.SetNumZeroed(static_cast<int32>(EAedirSkill::Count));
	}
	return Added.Id;
}

void UAedirOffscreenSubsystem::Tell(EAedirOffscreenEventKind Kind, const FAedirOffscreenRecord& Who, const FAedirOffscreenRecord* Other, const FVector& Where, double At, const FString& What)
{
	FAedirOffscreenEvent& Event = Events.AddDefaulted_GetRef();
	Event.Clock = At;
	Event.Location = Where;
	Event.Kind = Kind;
	Event.Who = Who.Name;
	Event.Other = Other ? Other->Name : FString();
	Event.What = What;
	const int32 Most = FMath::Max(UAedirOffscreenSettings::Get().MostEvents, 1);
	if (Events.Num() > Most)
	{
		Events.RemoveAt(0, Events.Num() - Most);
	}
	UE_CLOG(OffscreenLogOn(), LogAedir, Log, TEXT("[Offscreen] %.1f s (hour %.2f): %s (%d) %s %s %s at %s"), At, GetHourAt(At), *Who.Name, Who.Id, OffscreenEventName(Kind),
		Other ? *Other->Name : TEXT(""), *What, *Where.ToCompactString());
}

void UAedirOffscreenSubsystem::AdvanceClock(float DeltaTime)
{
	UWorld* World = GetWorld();
	const UAedirWeatherSubsystem* Weather = World ? World->GetSubsystem<UAedirWeatherSubsystem>() : nullptr;
	const AAedirWeatherManager* Manager = Weather ? Weather->GetManager() : nullptr;
	const float Rain = Manager ? Manager->GetRainIntensity() : 0.f;
	const float Snow = Manager ? Manager->GetSnowIntensity() : 0.f;
	double Seconds = FMath::Max(DeltaTime, 0.f);
	// The day's clock moved on by waiting or by setting the time: the records live that time too.
	if (Manager)
	{
		if (bHourShiftKnown && Manager->HourShift > LastHourShift)
		{
			Seconds += (Manager->HourShift - LastHourShift) * GetDaySeconds() / 24.0;
		}
		LastHourShift = Manager->HourShift;
		bHourShiftKnown = true;
	}
	Clock += Seconds;
	RainSum += Rain * Seconds;
	SnowSum += Snow * Seconds;
	HourAtZero = AAedirWeatherManager::GetHourOfDay(World) - Clock * 24.0 / GetDaySeconds();
}

void UAedirOffscreenSubsystem::Advance(double Seconds)
{
	if (Seconds <= 0.0)
	{
		return;
	}
	Clock += Seconds;
	HourAtZero -= Seconds * 24.0 / GetDaySeconds();
}

void UAedirOffscreenSubsystem::GatherPlayers(TArray<FVector>& Out) const
{
	Out.Reset();
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		const APlayerController* Controller = It->Get();
		if (const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr)
		{
			Out.Add(Pawn->GetActorLocation());
		}
	}
}

float UAedirOffscreenSubsystem::NearestPlayerDistance(const FVector& Where, const TArray<FVector>& Players) const
{
	double Nearest = TNumericLimits<double>::Max();
	for (const FVector& Player : Players)
	{
		Nearest = FMath::Min(Nearest, FVector::DistSquared2D(Where, Player));
	}
	return Players.IsEmpty() ? TNumericLimits<float>::Max() : static_cast<float>(FMath::Sqrt(Nearest));
}

void UAedirOffscreenSubsystem::Tick(float DeltaTime)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	UWorld* World = GetWorld();
	if (!Settings.bEnabled || !World || !IsServer() || World->IsPaused())
	{
		return;
	}
	const double Start = FPlatformTime::Seconds();
	const double Budget = Settings.BudgetMs / 1000.0;
	AdvanceClock(DeltaTime);

	ProximityLeft -= DeltaTime;
	if (ProximityLeft <= 0.f)
	{
		ProximityLeft = FMath::Max(ProximityLeft + Settings.ProximitySeconds, 0.f);
		TArray<FVector> Players;
		GatherPlayers(Players);
		if (!Players.IsEmpty())
		{
			SweepBodies(Players);
		}
	}
	// Bodies are made and put away outside the budget: they are the bodies' own cost, a few a frame at the most.
	const double BodiesStart = FPlatformTime::Seconds();
	ChangeBodies();
	LayBodies();
	const double BodiesSeconds = FPlatformTime::Seconds() - BodiesStart;

	double Mark = FPlatformTime::Seconds();
	const auto Lap = [&Mark](float& Peak)
	{
		const double Now = FPlatformTime::Seconds();
		Peak = FMath::Max(Peak, static_cast<float>((Now - Mark) * 1000.0));
		Mark = Now;
	};
	// The parts share the budget: what is left over is done next frame.
	const double Deadline = Start + BodiesSeconds + Budget;
	LookLeft -= DeltaTime;
	if (LookLeft <= 0.f || LookCursor > 0)
	{
		LookLeft = LookCursor > 0 ? LookLeft : FMath::Max(LookLeft + Settings.LookSeconds, 0.f);
		LookForFoes(Deadline);
	}
	Lap(PartPeakMs[0]);
	FightOn(Deadline);
	Lap(PartPeakMs[1]);
	StepRecords(Start + BodiesSeconds, Budget, DeltaTime);
	Lap(PartPeakMs[2]);
	PlaceTraces(Start + BodiesSeconds, Budget, false);
	Lap(PartPeakMs[3]);

	LastMs = static_cast<float>((FPlatformTime::Seconds() - Start - BodiesSeconds) * 1000.0);
	PeakMs = FMath::Max(PeakMs, LastMs);
	TimedMs += LastMs;
	++TimedFrames;
}

void UAedirOffscreenSubsystem::SweepBodies(const TArray<FVector>& Players)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	UWorld* World = GetWorld();
	// Every NPC in the world has a record; one far from every player is put away.
	for (TActorIterator<AAedirNpc> It(World); It; ++It)
	{
		AAedirNpc* Npc = *It;
		if (!IsValid(Npc) || Npc->IsActorBeingDestroyed())
		{
			continue;
		}
		int32* Known = RecordOfBody.Find(Npc);
		if (!Known)
		{
			FAedirOffscreenRecord Fresh;
			FAedirOffscreenBody::StoreBody(*Npc, Clock, Fresh);
			const int32 Id = AddRecord(Fresh);
			FAedirOffscreenRecord* Record = FindRecord(Id);
			Record->bEmbodied = true;
			if (Record->State == EAedirOffscreenState::Dead)
			{
				Record->DiedClock = Clock;
			}
			Bodies.Add(Id, Npc);
			RecordOfBody.Add(Npc, Id);
			continue;
		}
		FAedirOffscreenRecord* Record = FindRecord(*Known);
		if (!Record)
		{
			continue;
		}
		// The time it died, seen on its body.
		if (Npc->Stats && Npc->Stats->IsDead() && Record->State != EAedirOffscreenState::Dead)
		{
			Record->State = EAedirOffscreenState::Dead;
			Record->DiedClock = Clock;
		}
		// Its day goes on as a body: the home its routine walks it to is where the hour has it, as it would be as a record.
		const bool bQuiet = Npc->Order == EAedirNpcOrder::Routine && !(Npc->Combat && Npc->Combat->HasAITarget()) && Npc->Stats && !Npc->Stats->IsDead();
		if (bQuiet && Record->Schedule.Num() > 1)
		{
			if (const FAedirRoutineSlot* Slot = AedirOffscreen::PickSlot(Record->Schedule, GetHourAt(Clock)))
			{
				Record->Goal = Slot->Place;
				Record->GoalYaw = Slot->Yaw;
				Record->Activity = Slot->Activity;
				if (!Slot->Place.Equals(Npc->GetHomeLocation(), 1.f))
				{
					Npc->SetHome(Slot->Place, Slot->Yaw);
					UE_CLOG(OffscreenLogOn(), LogAedir, Log, TEXT("[Offscreen] %s (%d) as a body goes to %s at hour %.2f"), *Record->Name, Record->Id, *Slot->Place.ToCompactString(), GetHourAt(Clock));
				}
			}
		}
		// Following a player or sent somewhere by one, it stays a body.
		const bool bWithPlayer = Npc->Order == EAedirNpcOrder::Following || Npc->Order == EAedirNpcOrder::GoingTo || Npc->IsInConversation();
		if (!bWithPlayer && NearestPlayerDistance(FAedirOffscreenBody::GetBodyLocation(*Npc), Players) > Settings.BodyNearFarCm.Y)
		{
			ToTake.AddUnique(*Known);
		}
	}
	// Records near a player are made bodies.
	for (const FAedirOffscreenRecord& Record : Records)
	{
		if (!Record.bEmbodied && NearestPlayerDistance(Record.Location, Players) < Settings.BodyNearFarCm.X)
		{
			ToMake.AddUnique(Record.Id);
		}
	}
	// Bodies gone from the world by other ways (destroyed, cleared) leave their records to live on.
	for (auto It = Bodies.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsValid())
		{
			if (FAedirOffscreenRecord* Record = FindRecord(It.Key()))
			{
				Record->bEmbodied = false;
				Record->LastStepClock = Clock;
				// Cleared away, it is gone: a body taken by a dev command or the like does not come back.
				Records.RemoveAll([Id = It.Key()](const FAedirOffscreenRecord& Gone) { return Gone.Id == Id; });
			}
			It.RemoveCurrent();
		}
	}
	for (auto It = RecordOfBody.CreateIterator(); It; ++It)
	{
		if (!It.Key().ResolveObjectPtr())
		{
			It.RemoveCurrent();
		}
	}
}

void UAedirOffscreenSubsystem::ChangeBodies()
{
	const int32 Most = FMath::Max(UAedirOffscreenSettings::Get().MostBodyChangesPerFrame, 1);
	int32 Done = 0;
	while (Done < Most && !ToTake.IsEmpty())
	{
		const int32 Id = ToTake.Pop(EAllowShrinking::No);
		if (AAedirNpc* Npc = GetBody(Id))
		{
			TakeIntoRecord(Npc);
			++Done;
		}
	}
	while (Done < Most && !ToMake.IsEmpty())
	{
		const int32 Id = ToMake.Pop(EAllowShrinking::No);
		const FAedirOffscreenRecord* Record = FindRecord(Id);
		if (Record && !Record->bEmbodied)
		{
			MakeIntoBody(Id);
			++Done;
		}
	}
}

void UAedirOffscreenSubsystem::RemoveRecord(int32 Id)
{
	LeaveFights(Id);
	if (AAedirNpc* Npc = GetBody(Id))
	{
		RecordOfBody.Remove(Npc);
	}
	Bodies.Remove(Id);
	Records.RemoveAll([Id](const FAedirOffscreenRecord& Record) { return Record.Id == Id; });
}

int32 UAedirOffscreenSubsystem::TakeIntoRecord(AAedirNpc* Npc)
{
	if (!IsValid(Npc))
	{
		return 0;
	}
	int32 Id = 0;
	if (const int32* Known = RecordOfBody.Find(Npc))
	{
		Id = *Known;
	}
	FAedirOffscreenRecord* Record = FindRecord(Id);
	if (!Record)
	{
		FAedirOffscreenRecord Fresh;
		Id = AddRecord(Fresh);
		Record = FindRecord(Id);
	}
	const bool bWasDead = Record->State == EAedirOffscreenState::Dead;
	FAedirOffscreenBody::StoreBody(*Npc, Clock, *Record);
	if (Record->State == EAedirOffscreenState::Dead && !bWasDead)
	{
		Record->DiedClock = Clock;
	}
	Record->bEmbodied = false;
	Record->LastStepClock = Clock;
	Record->StepLeftCm = 0.f;
	Record->DripLeftCm = 0.f;
	Bodies.Remove(Id);
	RecordOfBody.Remove(Npc);
	UE_CLOG(OffscreenLogOn(), LogAedir, Log, TEXT("[Offscreen] %s (%d) becomes a record at %s: %s, health %.1f, blood %.2f, %d wounds, %d things carried"),
		*Record->Name, Id, *Record->Location.ToCompactString(), OffscreenStateName(Record->State), Record->Health, Record->Blood, Record->Wounds.Num(), Record->Gear.Num());
	FAedirOffscreenBody::RemoveBody(*Npc);
	return Id;
}

void UAedirOffscreenSubsystem::LayBodies()
{
	const double Now = ToLay.IsEmpty() ? 0.0 : GetWorld()->GetTimeSeconds();
	for (auto It = ToLay.CreateIterator(); It; ++It)
	{
		AAedirNpc* Npc = GetBody(It.Key());
		const FAedirOffscreenRecord* Record = FindRecord(It.Key());
		const bool bLaid = Npc && Record && Npc->Balance && Npc->Balance->IsRagdoll() && FAedirOffscreenBody::LayDown(*Npc, *Record);
		if (bLaid || !Npc || !Record || Now > It.Value())
		{
			UE_CLOG(OffscreenLogOn() && Record, LogAedir, Log, TEXT("[Offscreen] %s (%d) %s"), *Record->Name, Record->Id, bLaid ? TEXT("is laid down where it lay") : TEXT("did not go limp and is left as it is"));
			It.RemoveCurrent();
		}
	}
}

AAedirNpc* UAedirOffscreenSubsystem::MakeIntoBody(int32 Id)
{
	FAedirOffscreenRecord* Record = FindRecord(Id);
	if (!Record || Record->bEmbodied)
	{
		return nullptr;
	}
	// It has lived up to now before it is seen.
	LiveRecord(*Record);
	LeaveFights(Id);
	const float Decay = Record->State == EAedirOffscreenState::Dead ? static_cast<float>((Clock - Record->DiedClock) / (UAedirOffscreenSettings::Get().BodyDecayGameDays * GetDaySeconds())) : 0.f;
	AAedirNpc* Npc = FAedirOffscreenBody::MakeBody(GetWorld(), *Record, Clock, Decay);
	if (!Npc)
	{
		return nullptr;
	}
	Record->bEmbodied = true;
	Record->State = Record->State == EAedirOffscreenState::Charging || Record->State == EAedirOffscreenState::Fighting || Record->State == EAedirOffscreenState::Fleeing
		? EAedirOffscreenState::Routine : Record->State;
	Bodies.Add(Id, Npc);
	RecordOfBody.Add(Npc, Id);
	if (CVarAedirOffscreenLay.GetValueOnGameThread() != 0 && !Record->IsStanding())
	{
		ToLay.Add(Id, GetWorld()->GetTimeSeconds() + UAedirOffscreenSettings::Get().LayWaitSeconds);
	}
	UE_CLOG(OffscreenLogOn(), LogAedir, Log, TEXT("[Offscreen] %s (%d) becomes a body at %s: %s, health %.1f, blood %.2f, %d wounds"),
		*Record->Name, Id, *Npc->GetActorLocation().ToCompactString(), OffscreenStateName(Record->State), Record->Health, Record->Blood, Record->Wounds.Num());
	return Npc;
}

void UAedirOffscreenSubsystem::StepRecords(double StartSeconds, double BudgetSeconds, float DeltaTime)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	if (Records.IsEmpty())
	{
		return;
	}
	// Each record has its turn once every StepSeconds, spread over the frames.
	StepCarry += Records.Num() * DeltaTime / FMath::Max(Settings.StepSeconds, 0.1f);
	int32 Count = FMath::Min(FMath::FloorToInt(StepCarry), Records.Num());
	StepCarry -= Count;
	int32 Lived = 0;
	for (; Count > 0; --Count)
	{
		if (FPlatformTime::Seconds() - StartSeconds > BudgetSeconds)
		{
			// Out of time: the turns left are owed to the next frame.
			StepCarry += Count;
			break;
		}
		StepCursor = StepCursor >= Records.Num() ? 0 : StepCursor;
		FAedirOffscreenRecord& Record = Records[StepCursor++];
		if (Record.bEmbodied)
		{
			continue;
		}
		if (Record.State == EAedirOffscreenState::Dead)
		{
			Record.LastStepClock = Clock;
			if (Clock - Record.DiedClock > Settings.BodyDecayGameDays * GetDaySeconds())
			{
				Rot(StepCursor - 1);
			}
			continue;
		}
		LiveRecord(Record, StartSeconds + BudgetSeconds);
		++Lived;
	}
	StepCarry = FMath::Min(StepCarry, static_cast<float>(Records.Num()));
	Turns = Lived;
}

void UAedirOffscreenSubsystem::LiveRecord(FAedirOffscreenRecord& Record, double Deadline)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	const double Owed = Clock - Record.LastStepClock;
	if (Owed <= 0.0 || Record.bEmbodied)
	{
		return;
	}
	const float Seconds = static_cast<float>(FMath::Min(Owed, static_cast<double>(Settings.MostCatchUpSeconds)));
	// In pieces, so its day, its wounds and what it does follow one another; a long wait in no more than a few dozen.
	const int32 Pieces = FMath::Clamp(FMath::CeilToInt(Seconds / FMath::Max(Settings.SubStepSeconds, 0.1f)), 1, 24);
	const float Piece = Seconds / Pieces;
	AedirOffscreen::FTraceSink Sink;
	for (int32 Index = 0; Index < Pieces && Record.State != EAedirOffscreenState::Dead; ++Index)
	{
		if (Deadline > 0.0 && Index > 0 && FPlatformTime::Seconds() > Deadline)
		{
			break;
		}
		LiveSlice(Record, Piece, Record.LastStepClock, Sink);
		Record.LastStepClock += Piece;
	}
	if (Record.State == EAedirOffscreenState::Dead)
	{
		Record.LastStepClock = FMath::Max(Record.LastStepClock, Clock);
	}
	KeepTraces(Sink);
}

void UAedirOffscreenSubsystem::FollowGround(FAedirOffscreenRecord& Record, float Moved) const
{
	// Up a slope or down one as it goes, over the land itself: not up on the roofs and trees its straight way passes.
	FVector Ground;
	if (Moved > 0.f && FAedirOffscreenBody::FindLand(GetWorld(), Record.Location, Ground))
	{
		Record.Location.Z = Ground.Z;
	}
}

void UAedirOffscreenSubsystem::LiveSlice(FAedirOffscreenRecord& Record, float Seconds, double At, AedirOffscreen::FTraceSink& Sink)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	const AedirOffscreen::FWeatherSums Weather = GetWeatherSums();
	const bool bWasStanding = Record.IsStanding();
	const EAedirOffscreenState Was = Record.State;
	// Bread and water from what it carries when things are quiet, as an NPC body sees to them.
	if (Record.State != EAedirOffscreenState::Charging && Record.State != EAedirOffscreenState::Fighting && Record.State != EAedirOffscreenState::Fleeing)
	{
		Record.Hunger = Record.Hunger < Settings.EatBelow ? FMath::Min(Record.Hunger + Settings.MealPoints, 100.f) : Record.Hunger;
		Record.Thirst = Record.Thirst < Settings.EatBelow ? FMath::Min(Record.Thirst + Settings.MealPoints, 100.f) : Record.Thirst;
	}
	if (AAedirOffscreenStepper* Body = GetStepper())
	{
		FAedirOffscreenBody::LiveVitals(Record, Seconds, At, *Body);
	}
	if (Record.State == EAedirOffscreenState::Dead)
	{
		Record.DiedClock = At + Seconds;
		AedirOffscreen::BleedInPlace(Record, 0.f, At + Seconds, Weather, Settings, Sink, true);
		LeaveFights(Record.Id);
		Tell(EAedirOffscreenEventKind::Died, Record, nullptr, Record.Location, At + Seconds, FString::Printf(TEXT("blood %.1f, %d wounds"), Record.Blood, Record.Wounds.Num()));
		return;
	}
	// Off its feet: senseless, out of blood or on a broken leg it lies there bleeding.
	if (!AedirOffscreen::CanStand(Record))
	{
		Record.State = Record.DyingSecondsLeft > 0.f || Record.Blood <= 0.f ? EAedirOffscreenState::Dying : EAedirOffscreenState::Down;
		if (bWasStanding)
		{
			Tell(EAedirOffscreenEventKind::Fell, Record, nullptr, Record.Location, At, FString::Printf(TEXT("blood %.1f, health %.1f"), Record.Blood, Record.Health));
			if (Was == EAedirOffscreenState::Fighting || Was == EAedirOffscreenState::Charging)
			{
				DropHeld(Record, At);
			}
		}
		AedirOffscreen::BleedInPlace(Record, Seconds, At, Weather, Settings, Sink);
		return;
	}
	if (Record.State == EAedirOffscreenState::Down || Record.State == EAedirOffscreenState::Dying)
	{
		Record.State = EAedirOffscreenState::Routine;
		Tell(EAedirOffscreenEventKind::Woke, Record, nullptr, Record.Location, At);
	}

	const float Share = AedirOffscreen::SpeedShare(Record, Settings);
	const float Walk = static_cast<float>(Settings.WalkRunCmPerSec.X) * Share;
	const float Run = static_cast<float>(Settings.WalkRunCmPerSec.Y) * Share;
	switch (Record.State)
	{
	case EAedirOffscreenState::Charging:
	{
		FAedirOffscreenRecord* Foe = FindRecord(Record.FoeId);
		if (!Foe || Foe->bEmbodied || !AedirOffscreen::CanStand(*Foe))
		{
			Record.State = EAedirOffscreenState::Routine;
			Record.FoeId = 0;
			break;
		}
		if (FVector::Dist2D(Record.Location, Foe->Location) <= Settings.SightEngageCm.Y)
		{
			JoinFight(Record, *Foe, At);
			AedirOffscreen::BleedInPlace(Record, Seconds, At, Weather, Settings, Sink);
		}
		else
		{
			// Stops short of the foe, at the reach the fight starts at.
			const FVector Toward = (Foe->Location - Record.Location).GetSafeNormal2D();
			FollowGround(Record, AedirOffscreen::Walk(Record, Foe->Location - Toward * (Settings.SightEngageCm.Y * 0.8f), Run, true, Seconds, At, Weather, Settings, Sink));
		}
		return;
	}
	case EAedirOffscreenState::Fleeing:
	{
		const FAedirOffscreenRecord* Foe = FindRecord(Record.FoeId);
		const bool bSafe = !Foe || FVector::Dist2D(Record.Location, Foe->Location) > Settings.FleeSafeCm || At - Record.FleeStartClock > Settings.FleeMostSeconds;
		if (bSafe || FVector::Dist2D(Record.Location, Record.Goal) <= Settings.ArriveCm)
		{
			Record.State = EAedirOffscreenState::Routine;
			Record.FoeId = 0;
			break;
		}
		FollowGround(Record, AedirOffscreen::Walk(Record, Record.Goal, Run, true, Seconds, At, Weather, Settings, Sink));
		return;
	}
	case EAedirOffscreenState::Fighting:
		AedirOffscreen::BleedInPlace(Record, Seconds, At, Weather, Settings, Sink);
		return;
	default:
		break;
	}

	// Its day: where the hour has it, and what it does there.
	if (const FAedirRoutineSlot* Slot = AedirOffscreen::PickSlot(Record.Schedule, GetHourAt(At)))
	{
		Record.Goal = Slot->Place;
		Record.GoalYaw = Slot->Yaw;
		Record.Activity = Slot->Activity;
	}
	if (!Record.Schedule.IsEmpty() && FVector::Dist2D(Record.Location, Record.Goal) > Settings.ArriveCm)
	{
		FollowGround(Record, AedirOffscreen::Walk(Record, Record.Goal, Walk, false, Seconds, At, Weather, Settings, Sink));
		return;
	}
	Record.Yaw = Record.GoalYaw;
	AedirOffscreen::BleedInPlace(Record, Seconds, At, Weather, Settings, Sink);
}

void UAedirOffscreenSubsystem::KeepTraces(AedirOffscreen::FTraceSink& Sink)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	for (const FAedirBloodTrace& Trace : Sink.Blood)
	{
		AedirOffscreen::AddBloodTrace(BloodTraces, Trace, Settings);
	}
	// Prints of one place are kept up to so many; past the most kept in all the oldest go.
	for (const FAedirFootprintTrace& Print : Sink.Prints)
	{
		int32& InCell = PrintsInCell.FindOrAdd(OffscreenCell(Print.Location, Settings.FootprintCellCm));
		if (InCell >= Settings.FootprintsPerCell)
		{
			continue;
		}
		++InCell;
		FootprintTraces.Add(Print);
	}
	const int32 Most = FMath::Max(Settings.MostFootprintTraces, 1);
	if (FootprintTraces.Num() > Most + Most / 10)
	{
		const int32 Gone = FootprintTraces.Num() - Most;
		for (int32 Index = 0; Index < Gone; ++Index)
		{
			if (int32* InCell = PrintsInCell.Find(OffscreenCell(FootprintTraces[Index].Location, Settings.FootprintCellCm)))
			{
				*InCell = FMath::Max(*InCell - 1, 0);
			}
		}
		FootprintTraces.RemoveAt(0, Gone);
		PrintCursor = 0;
	}
}

void UAedirOffscreenSubsystem::LookForFoes(double Deadline)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	const UAedirGroupSubsystem* Groups = GetWorld() ? GetWorld()->GetSubsystem<UAedirGroupSubsystem>() : nullptr;
	if (!Groups || Records.Num() < 2)
	{
		return;
	}
	// Who stands where, by squares as wide as one sees, taken again at the start of each look round.
	const float Sight = FMath::Max(static_cast<float>(Settings.SightEngageCm.X), 1.f);
	TMap<FIntPoint, TArray<int32, TInlineAllocator<8>>>& Grid = FoeGrid;
	if (LookCursor <= 0 || LookCursor >= Records.Num())
	{
		LookCursor = 0;
		Grid.Reset();
		for (int32 Index = 0; Index < Records.Num(); ++Index)
		{
			const FAedirOffscreenRecord& Record = Records[Index];
			if (!Record.bEmbodied && Record.IsStanding())
			{
				Grid.FindOrAdd(OffscreenCell(Record.Location, Sight)).Add(Index);
			}
		}
	}
	const int32 First = LookCursor;
	LookCursor = 0;
	for (int32 Index = First; Index < Records.Num(); ++Index)
	{
		if (Deadline > 0.0 && Index > First && FPlatformTime::Seconds() > Deadline)
		{
			LookCursor = Index;
			return;
		}
		FAedirOffscreenRecord& Record = Records[Index];
		if (Record.bEmbodied || Record.State != EAedirOffscreenState::Routine)
		{
			continue;
		}
		const FIntPoint Cell = OffscreenCell(Record.Location, Sight);
		int32 Nearest = INDEX_NONE;
		double NearestDist = FMath::Square(Sight);
		for (int32 X = -1; X <= 1; ++X)
		{
			for (int32 Y = -1; Y <= 1; ++Y)
			{
				const TArray<int32, TInlineAllocator<8>>* There = Grid.Find(Cell + FIntPoint(X, Y));
				if (!There)
				{
					continue;
				}
				for (const int32 Other : *There)
				{
					if (!Records.IsValidIndex(Other))
					{
						continue;
					}
					const FAedirOffscreenRecord& Foe = Records[Other];
					const double Dist = FVector::DistSquared2D(Record.Location, Foe.Location);
					if (Other != Index && Dist < NearestDist && Foe.State != EAedirOffscreenState::Fleeing && Groups->AreEnemies(Record.GroupId, Foe.GroupId))
					{
						Nearest = Other;
						NearestDist = Dist;
					}
				}
			}
		}
		if (Nearest == INDEX_NONE)
		{
			continue;
		}
		FAedirOffscreenRecord& Foe = Records[Nearest];
		Record.State = EAedirOffscreenState::Charging;
		Record.FoeId = Foe.Id;
		if (Foe.State == EAedirOffscreenState::Routine)
		{
			Foe.State = EAedirOffscreenState::Charging;
			Foe.FoeId = Record.Id;
			Tell(EAedirOffscreenEventKind::Met, Record, &Foe, Record.Location, Clock, FString::Printf(TEXT("%.0f m apart"), FMath::Sqrt(NearestDist) / 100.0));
		}
	}
}

void UAedirOffscreenSubsystem::JoinFight(FAedirOffscreenRecord& Record, FAedirOffscreenRecord& Foe, double At)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	FAedirOffscreenFight* Fight = Fights.FindByPredicate([&Foe](const FAedirOffscreenFight& Each) { return OffscreenSideOf(Each, Foe.Id) != INDEX_NONE; });
	if (!Fight)
	{
		Fight = &Fights.AddDefaulted_GetRef();
		Fight->Clock = At;
		Fight->Where = 0.5f * (Record.Location + Foe.Location);
		Fight->Random = FRandomStream(static_cast<int32>(HashCombine(GetTypeHash(Record.Id), GetTypeHash(Foe.Id)) ^ static_cast<uint32>(At)));
		Fight->Sides[1].Add(Foe.Id);
		Fight->NextBlowAt.Add(Foe.Id, At + Fight->Random.FRand() * AedirOffscreen::RoundSecondsOf(Foe, Settings));
		Foe.State = EAedirOffscreenState::Fighting;
		Foe.FoeId = Record.Id;
	}
	if (OffscreenSideOf(*Fight, Record.Id) != INDEX_NONE)
	{
		return;
	}
	Fight->Sides[1 - OffscreenSideOf(*Fight, Foe.Id)].Add(Record.Id);
	Fight->NextBlowAt.Add(Record.Id, FMath::Max(At, Fight->Clock) + Fight->Random.FRand() * AedirOffscreen::RoundSecondsOf(Record, Settings));
	Record.State = EAedirOffscreenState::Fighting;
}

void UAedirOffscreenSubsystem::LeaveFights(int32 Id)
{
	for (FAedirOffscreenFight& Fight : Fights)
	{
		Fight.Sides[0].Remove(Id);
		Fight.Sides[1].Remove(Id);
		Fight.NextBlowAt.Remove(Id);
	}
}

void UAedirOffscreenSubsystem::StartFleeing(FAedirOffscreenRecord& Record, const FAedirOffscreenRecord& From, double At)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	LeaveFights(Record.Id);
	Record.State = EAedirOffscreenState::Fleeing;
	Record.FoeId = From.Id;
	Record.FleeStartClock = At;
	// Away from the foe, home if home lies that way.
	const FVector Away = (Record.Location - From.Location).GetSafeNormal2D();
	const FVector Way = Away.IsNearlyZero() ? FVector::ForwardVector : Away;
	Record.Goal = Record.Location + Way * Settings.FleeSafeCm * 1.25f;
	if (const FAedirRoutineSlot* Home = Record.Schedule.FindByPredicate([](const FAedirRoutineSlot& Slot) { return Slot.Activity == EAedirActivity::Sleep; }))
	{
		if (FVector::DotProduct((Home->Place - Record.Location).GetSafeNormal2D(), Way) > 0.3f)
		{
			Record.Goal = Home->Place;
		}
	}
	Tell(EAedirOffscreenEventKind::Fled, Record, &From, Record.Location, At, FString::Printf(TEXT("health %.1f, blood %.1f"), Record.Health, Record.Blood));
}

void UAedirOffscreenSubsystem::DropHeld(FAedirOffscreenRecord& Record, double At)
{
	for (int32 Index = Record.Gear.Num() - 1; Index >= 0; --Index)
	{
		const FAedirOffscreenItem& Item = Record.Gear[Index];
		if (Item.Slot != EAedirGearSlot::RightHand && Item.Slot != EAedirGearSlot::LeftHand)
		{
			continue;
		}
		FAedirOffscreenLooseItem& Loose = LooseItems.AddDefaulted_GetRef();
		Loose.Item = Item;
		Loose.Location = Record.Location + FVector(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), 0.f) * OffscreenDropScatterCm;
		Loose.Yaw = Random.FRandRange(0.f, 360.f);
		Tell(EAedirOffscreenEventKind::Dropped, Record, nullptr, Loose.Location, At, Item.CatalogId.ToString());
		Record.Gear.RemoveAt(Index);
	}
}

void UAedirOffscreenSubsystem::Strike(FAedirOffscreenFight& Fight, int32 StrikerId)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	FAedirOffscreenRecord* Striker = FindRecord(StrikerId);
	const int32 Side = OffscreenSideOf(Fight, StrikerId);
	if (!Striker || Side == INDEX_NONE || !AedirOffscreen::CanStand(*Striker))
	{
		return;
	}
	// The foe nearest on its feet.
	FAedirOffscreenRecord* Victim = nullptr;
	for (const int32 Id : Fight.Sides[1 - Side])
	{
		FAedirOffscreenRecord* Other = FindRecord(Id);
		if (Other && AedirOffscreen::CanStand(*Other) && (!Victim || FVector::DistSquared2D(Other->Location, Striker->Location) < FVector::DistSquared2D(Victim->Location, Striker->Location)))
		{
			Victim = Other;
		}
	}
	if (!Victim)
	{
		return;
	}
	const AedirOffscreen::FBlow Blow = AedirOffscreen::WorkOutBlow(*Striker, *Victim, Fight.Random, Settings);
	Striker->Stamina = FMath::Max(Striker->Stamina - Settings.StaminaPerBlow, 0.f);
	if (!Blow.bLanded)
	{
		return;
	}
	AAedirOffscreenStepper* Body = GetStepper();
	if (!Body)
	{
		return;
	}
	const bool bWounded = FAedirOffscreenBody::ApplyBlow(*Victim, Blow, Fight.Clock, *Body, Fight.Random);
	UE_CLOG(OffscreenLogOn(), LogAedir, Log, TEXT("[Offscreen] %s strikes %s's %s: %.0f J through %.2f armour, harm %.1f, senses %.1f%s%s -> health %.1f, blood %.1f"),
		*Striker->Name, *Victim->Name, *Blow.Bone.ToString(), Blow.EnergyJoules, Blow.Protection, Blow.Harm, Blow.Senses,
		bWounded ? *FString::Printf(TEXT(", wound %d sev %.2f"), static_cast<int32>(Blow.WoundType), Blow.Severity) : TEXT(""),
		Blow.BreakLevel > 0 ? TEXT(", bone broken") : TEXT(""), Victim->Health, Victim->Blood);
	if (bWounded && Blow.WoundType != EAedirWoundType::Bruise)
	{
		Tell(EAedirOffscreenEventKind::Wounded, *Victim, Striker, Victim->Location, Fight.Clock, FString::Printf(TEXT("%s on the %s"), Blow.WoundType == EAedirWoundType::Cut ? TEXT("cut") : Blow.WoundType == EAedirWoundType::Puncture ? TEXT("stab") : TEXT("split"), *Blow.Bone.ToString()));
	}
	if (Victim->State == EAedirOffscreenState::Dead)
	{
		LeaveFights(Victim->Id);
		Victim->DiedClock = Fight.Clock;
		Tell(EAedirOffscreenEventKind::Died, *Victim, Striker, Victim->Location, Fight.Clock);
		DropHeld(*Victim, Fight.Clock);
	}
	else if (!AedirOffscreen::CanStand(*Victim))
	{
		Victim->State = Victim->DyingSecondsLeft > 0.f ? EAedirOffscreenState::Dying : EAedirOffscreenState::Down;
		Tell(EAedirOffscreenEventKind::Fell, *Victim, Striker, Victim->Location, Fight.Clock, FString::Printf(TEXT("health %.1f, blood %.1f"), Victim->Health, Victim->Blood));
		DropHeld(*Victim, Fight.Clock);
	}
	else if (AedirOffscreen::WantsToFlee(*Victim, Settings))
	{
		StartFleeing(*Victim, *Striker, Fight.Clock);
	}
}

void UAedirOffscreenSubsystem::FightOn(double Deadline)
{
	for (int32 FightIndex = Fights.Num() - 1; FightIndex >= 0; --FightIndex)
	{
		FAedirOffscreenFight& Fight = Fights[FightIndex];
		// A fight a player has come near is the bodies' to fight now.
		bool bSeen = false;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			for (const int32 Id : Fight.Sides[Side])
			{
				const FAedirOffscreenRecord* Record = FindRecord(Id);
				bSeen |= !Record || Record->bEmbodied;
			}
		}
		// Blow after blow in the order they fall due, up to the clock, or as many as the budget leaves time for.
		for (int32 Blows = 0; !bSeen && Blows < OffscreenBlowsPerFrame; ++Blows)
		{
			if (Deadline > 0.0 && Blows > 0 && FPlatformTime::Seconds() > Deadline)
			{
				break;
			}
			int32 Next = 0;
			double NextAt = TNumericLimits<double>::Max();
			for (const TPair<int32, double>& Due : Fight.NextBlowAt)
			{
				if (Due.Value < NextAt)
				{
					Next = Due.Key;
					NextAt = Due.Value;
				}
			}
			if (Next == 0 || NextAt > Clock)
			{
				Fight.Clock = Clock;
				break;
			}
			Fight.Clock = NextAt;
			Strike(Fight, Next);
			if (double* Again = Fight.NextBlowAt.Find(Next))
			{
				const FAedirOffscreenRecord* Striker = FindRecord(Next);
				*Again += (Striker ? AedirOffscreen::RoundSecondsOf(*Striker, UAedirOffscreenSettings::Get()) : 1.f) * Fight.Random.FRandRange(0.8f, 1.2f);
			}
		}
		// Over once one side has nobody left on its feet in it.
		bool bStanding[2] = { false, false };
		for (int32 Side = 0; Side < 2; ++Side)
		{
			for (const int32 Id : Fight.Sides[Side])
			{
				const FAedirOffscreenRecord* Record = FindRecord(Id);
				bStanding[Side] |= Record && Record->State == EAedirOffscreenState::Fighting && AedirOffscreen::CanStand(*Record);
			}
		}
		if (!bSeen && bStanding[0] && bStanding[1])
		{
			continue;
		}
		for (int32 Side = 0; Side < 2; ++Side)
		{
			for (const int32 Id : Fight.Sides[Side])
			{
				FAedirOffscreenRecord* Record = FindRecord(Id);
				if (!Record || Record->State != EAedirOffscreenState::Fighting)
				{
					continue;
				}
				Record->State = EAedirOffscreenState::Routine;
				Record->FoeId = 0;
				// A looter with empty hands takes up a weapon lying by.
				if (Record->Looter > 0 && AedirOffscreen::GetWeaponId(*Record).IsNone())
				{
					for (int32 Index = 0; Index < LooseItems.Num(); ++Index)
					{
						const FAedirItemDef* Def = UAedirItemCatalog::Find(LooseItems[Index].Item.CatalogId);
						if (!LooseItems[Index].bPlaced && Def && Def->ItemClass == EAedirItemClass::Weapon && FVector::Dist2D(LooseItems[Index].Location, Record->Location) < OffscreenLootReachCm)
						{
							FAedirOffscreenItem Taken = LooseItems[Index].Item;
							Taken.Slot = EAedirGearSlot::RightHand;
							Record->Gear.Add(Taken);
							Tell(EAedirOffscreenEventKind::Took, *Record, nullptr, LooseItems[Index].Location, Fight.Clock, Taken.CatalogId.ToString());
							LooseItems.RemoveAt(Index);
							break;
						}
					}
				}
			}
		}
		Fights.RemoveAt(FightIndex);
	}
}

void UAedirOffscreenSubsystem::Rot(int32 Index)
{
	if (!Records.IsValidIndex(Index))
	{
		return;
	}
	FAedirOffscreenRecord& Record = Records[Index];
	// What it carried lies where it lay.
	for (const FAedirOffscreenItem& Item : Record.Gear)
	{
		FAedirOffscreenLooseItem& Loose = LooseItems.AddDefaulted_GetRef();
		Loose.Item = Item;
		Loose.Location = Record.Location + FVector(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f), 0.f) * OffscreenDropScatterCm;
		Loose.Yaw = Random.FRandRange(0.f, 360.f);
	}
	Tell(EAedirOffscreenEventKind::Rotted, Record, nullptr, Record.Location, Clock);
	Records.RemoveAt(Index);
}

void UAedirOffscreenSubsystem::PlaceTracesNow()
{
	PlaceTraces(FPlatformTime::Seconds(), TNumericLimits<double>::Max(), true);
}

void UAedirOffscreenSubsystem::PlaceTraces(double StartSeconds, double BudgetSeconds, bool bAll)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	UWorld* World = GetWorld();
	TArray<FVector> Players;
	GatherPlayers(Players);
	if (!World || Players.IsEmpty())
	{
		return;
	}
	int32 DropsLeft = bAll ? TNumericLimits<int32>::Max() : FMath::Max(Settings.MostDropsPerFrame, 1);
	const int32 Checks = bAll ? BloodTraces.Num() + FootprintTraces.Num() : OffscreenTraceChecksPerFrame;
	// The blood near a player is laid once; it is the world's then.
	for (int32 Step = 0; Step < FMath::Min(Checks, BloodTraces.Num()) && DropsLeft > 0; ++Step)
	{
		if (FPlatformTime::Seconds() - StartSeconds > BudgetSeconds)
		{
			return;
		}
		BloodCursor = BloodCursor >= BloodTraces.Num() ? 0 : BloodCursor;
		FAedirBloodTrace& Trace = BloodTraces[BloodCursor++];
		if (!Trace.bPlaced && NearestPlayerDistance(Trace.Location, Players) < Settings.TraceNearFarCm.X)
		{
			Trace.bPlaced = PlaceBlood(Trace, DropsLeft);
		}
	}
	// A print laid and since taken away (too many in the world) is laid again after the player has been far from it.
	for (int32 Step = 0; Step < FMath::Min(Checks, FootprintTraces.Num()) && DropsLeft > 0; ++Step)
	{
		if (FPlatformTime::Seconds() - StartSeconds > BudgetSeconds)
		{
			return;
		}
		PrintCursor = PrintCursor >= FootprintTraces.Num() ? 0 : PrintCursor;
		FAedirFootprintTrace& Print = FootprintTraces[PrintCursor++];
		const float Distance = NearestPlayerDistance(Print.Location, Players);
		if (!Print.bPlaced && Distance < Settings.TraceNearFarCm.X)
		{
			Print.bPlaced = PlaceFootprint(Print);
			--DropsLeft;
		}
		else if (Print.bPlaced && !Print.Decal.IsValid() && Distance > Settings.TraceNearFarCm.Y)
		{
			Print.bPlaced = false;
		}
	}
	// Things left lying: laid in the world as items near a player, which keep them from then on.
	for (int32 Index = LooseItems.Num() - 1; Index >= 0; --Index)
	{
		FAedirOffscreenLooseItem& Loose = LooseItems[Index];
		if (NearestPlayerDistance(Loose.Location, Players) >= Settings.TraceNearFarCm.X)
		{
			continue;
		}
		FVector Ground = Loose.Location;
		FVector Normal = FVector::UpVector;
		FAedirOffscreenBody::FindGround(World, Loose.Location, Ground, Normal);
		FAedirOffscreenBody::SpawnItem(World, Loose.Item, FTransform(FRotator(0.f, Loose.Yaw, 90.f), Ground + FVector(0.f, 0.f, 10.f)), Clock);
		LooseItems.RemoveAt(Index);
	}
}

void UAedirOffscreenSubsystem::AgeNewestSplat(UDecalComponent* Before, int32 CountBefore, float AgeSeconds)
{
	UAedirBloodSubsystem* Blood = GetWorld() ? GetWorld()->GetSubsystem<UAedirBloodSubsystem>() : nullptr;
	if (!Blood || Blood->Splats.IsEmpty())
	{
		return;
	}
	UDecalComponent* Newest = Blood->Splats.Last().Get();
	// Joined a pool not yet drawn: nothing new lies there to age.
	if (!Newest || (Newest == Before && Blood->Splats.Num() == CountBefore))
	{
		return;
	}
	const float Now = static_cast<float>(GetWorld()->GetTimeSeconds());
	const float Shed = Now - AgeSeconds;
	// The red of its colour is when it landed (it dries from then); a pool's blue, when it was last fed.
	FLinearColor Told = Newest->DecalColor;
	if (Told.A < 0.f)
	{
		Told.B = FMath::Min(Told.B, Shed);
		Told.R = FMath::Min(Told.R, Shed);
		if (FAedirPool* Pool = Blood->Pools.Find(Newest))
		{
			Pool->First = FMath::Min(Pool->First, Shed);
		}
	}
	else
	{
		Told.R = Shed;
	}
	Newest->SetDecalColor(Told);
	const float Lifetime = UAedirBloodSubsystem::SplatLifetime;
	Newest->SetFadeOut(FMath::Max(Lifetime * OffscreenSplatFadeStart - AgeSeconds, 0.f), Lifetime * OffscreenSplatFadeShare, true);
	LaidSplats.Add(Newest);
}

bool UAedirOffscreenSubsystem::PlaceBlood(FAedirBloodTrace& Trace, int32& DropsLeft)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	UWorld* World = GetWorld();
	UAedirBloodSubsystem* Blood = World ? World->GetSubsystem<UAedirBloodSubsystem>() : nullptr;
	if (!Blood)
	{
		return true;
	}
	const float Age = static_cast<float>(FMath::Max(Clock - Trace.Clock, 0.0));
	const float Washed = AedirOffscreen::WashedShare(RainSum - Trace.RainAt, Settings.BloodRainSeconds);
	// Gone by now: dried away past its life, or washed off by the rain since.
	if (Age >= UAedirBloodSubsystem::SplatLifetime || Washed >= Settings.WashedGoneShare || Trace.Ml <= 0.f)
	{
		return true;
	}
	const float Left = 1.f - Washed;
	if (Trace.bPool)
	{
		const float Ml = Trace.Ml * Left;
		const int32 Parts = FMath::Clamp(FMath::CeilToInt(Ml / OffscreenPoolPartMl), 1, OffscreenPoolMostParts);
		const float Spread = FMath::Sqrt(Ml) * 0.6f;
		for (int32 Part = 0; Part < Parts; ++Part)
		{
			FVector Ground;
			FVector Normal;
			const FVector At = Trace.Location + FVector(Random.FRandRange(-Spread, Spread), Random.FRandRange(-Spread, Spread), 0.f);
			if (FAedirOffscreenBody::FindGround(World, At, Ground, Normal))
			{
				UDecalComponent* Before = Blood->Splats.IsEmpty() ? nullptr : Blood->Splats.Last().Get();
				const int32 CountBefore = Blood->Splats.Num();
				Blood->SeepOnGround(Ground, Normal, Ml / Parts);
				AgeNewestSplat(Before, CountBefore, Age);
				++PlacedDrops;
			}
		}
		DropsLeft -= Parts;
		UE_CLOG(OffscreenLogOn(), LogAedir, Log, TEXT("[Offscreen] pool laid at %s: %.1f mL (%.0f%% washed off), %.0f s old, in %d parts"), *Trace.Location.ToCompactString(), Ml, Washed * 100.f, Age, Parts);
		return true;
	}
	// A drip line: each drop as large as its share of the blood, spread as a drop falling from the wound spreads, along the
	// way it went.
	const int32 Drops = FMath::Clamp(FMath::RoundToInt(Trace.Drops * Left), 1, OffscreenMostDropsPerTrace);
	const float DropMl = Trace.Ml / FMath::Max(Trace.Drops, 1);
	const float Radius = FMath::Pow(3.f * DropMl / (4.f * UE_PI), 1.f / 3.f);
	const UAedirBloodSubsystem* Rules = GetDefault<UAedirBloodSubsystem>();
	const float Fall = FMath::Sqrt(2.f * 980.f * FMath::Max(Settings.DripFallCm, 1.f));
	const float Spreads = FMath::Lerp(static_cast<float>(Rules->StainSpreadMinMax.X), static_cast<float>(Rules->StainSpreadMinMax.Y), FMath::Clamp(Fall / FMath::Max(Rules->StainFastCmPerSec, 1.f), 0.f, 1.f));
	const FVector Way(Trace.Way.X, Trace.Way.Y, 0.f);
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Way);
	for (int32 Drop = 0; Drop < Drops; ++Drop)
	{
		const FVector At = Trace.Location + Way * Random.FRandRange(-Trace.SpreadCm, Trace.SpreadCm) + Side * Random.FRandRange(-4.f, 4.f);
		FVector Ground;
		FVector Normal;
		if (!FAedirOffscreenBody::FindGround(World, At, Ground, Normal))
		{
			continue;
		}
		UDecalComponent* Before = Blood->Splats.IsEmpty() ? nullptr : Blood->Splats.Last().Get();
		const int32 CountBefore = Blood->Splats.Num();
		Blood->SpawnSplat(Ground, Normal, Radius * Spreads, FVector(0.f, 0.f, -Fall) + Way * Settings.WalkRunCmPerSec.X * 0.3f, DropMl);
		AgeNewestSplat(Before, CountBefore, Age);
		++PlacedDrops;
	}
	DropsLeft -= Drops;
	UE_CLOG(OffscreenLogOn(), LogAedir, Log, TEXT("[Offscreen] drip line laid at %s: %d of %d drops (%.0f%% washed off), %.0f s old"), *Trace.Location.ToCompactString(), Drops, Trace.Drops, Washed * 100.f, Age);
	return true;
}

bool UAedirOffscreenSubsystem::PlaceFootprint(FAedirFootprintTrace& Trace)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	UWorld* World = GetWorld();
	UAedirFootprintSubsystem* Footprints = World ? World->GetSubsystem<UAedirFootprintSubsystem>() : nullptr;
	if (!Footprints)
	{
		return true;
	}
	if (!PrintMaterial)
	{
		PrintMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Aedir/Materials/M_Footprint.M_Footprint"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	FVector Ground;
	FVector Normal;
	UPhysicalMaterial* Material = nullptr;
	if (!PrintMaterial || !FAedirOffscreenBody::FindGround(World, Trace.Location, Ground, Normal, nullptr, &Material))
	{
		return true;
	}
	const UAedirFootstepComponent* Steps = GetDefault<UAedirFootstepComponent>();
	float Life = Steps->FootprintFadeGameDays * GetDaySeconds();
	float Depth = Trace.Depth;
	// Hard ground keeps a print a short while and takes no dent.
	const UAedirPhysicalMaterial* Own = Cast<UAedirPhysicalMaterial>(Material);
	if (Own && Own->FootprintDepth >= 0.f && Own->FootprintDepth < Settings.HardGroundDepth)
	{
		Life *= Settings.HardGroundLifeShare;
		Depth = Own->FootprintDepth;
	}
	const double Age = FMath::Max(Clock - Trace.Clock, 0.0);
	const float Left = AedirOffscreen::FootprintLeft(Age, Life, RainSum - Trace.RainAt, SnowSum - Trace.SnowAt, Settings);
	if (Left < 0.02f || Age >= Life)
	{
		return true;
	}
	// What the weather took off it, beside the fading the prints do of themselves from the age it is laid with.
	const float Weathered = Left / FMath::Max(1.f - FMath::SmoothStep(0.f, 1.f, static_cast<float>(Age / Life)), 0.01f);
	const FVector Forward = FVector::VectorPlaneProject(FRotator(0.f, Trace.Yaw, 0.f).Vector(), Normal).GetSafeNormal();
	UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(World, PrintMaterial, FVector(OffscreenPrintDepthCm, Trace.FootCm * OffscreenPrintWidthShare, Trace.FootCm * 0.5f), Ground, FRotationMatrix::MakeFromXZ(-Normal, Forward).Rotator(), 0.f);
	if (!Decal)
	{
		return true;
	}
	Decal->SetFadeScreenSize(0.f);
	UMaterialInstanceDynamic* Print = Decal->CreateDynamicMaterialInstance();
	const float Strength = FMath::Lerp(Trace.Strength, 0.95f, FMath::Clamp(Trace.Bloody, 0.f, 1.f)) * Weathered;
	Footprints->Add(Decal, Print, Strength, Life, Steps->MaxFootprints, Depth * Weathered);
	// Made as long ago as the print was.
	if (!Footprints->Prints.IsEmpty() && Footprints->Prints.Last().Decal == Decal)
	{
		Footprints->Prints.Last().BornSeconds = World->GetTimeSeconds() - Age;
	}
	if (Print)
	{
		const float Share = 1.f - FMath::SmoothStep(0.f, 1.f, static_cast<float>(Age / Life));
		Print->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(OffscreenDirtPrint, OffscreenBloodPrint, FMath::Clamp(Trace.Bloody, 0.f, 1.f)));
		Print->SetScalarParameterValue(TEXT("Strength"), Strength * Share);
		Print->SetScalarParameterValue(TEXT("Roughness"), Trace.Bloody > 0.f ? 0.35f : 0.95f);
		Print->SetScalarParameterValue(TEXT("Mirror"), Trace.bLeft ? 1.f : 0.f);
		Print->SetScalarParameterValue(TEXT("Depth"), Depth * Weathered * Share);
	}
	Trace.Decal = Decal;
	++PlacedPrints;
	return true;
}

void UAedirOffscreenSubsystem::SnapshotWorldTraces(FAedirOffscreenSave& Out) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	// The blood lying in the world, but for what was laid from the traces (kept already).
	if (const UAedirBloodSubsystem* Blood = World->GetSubsystem<UAedirBloodSubsystem>())
	{
		const UAedirBloodSubsystem* Rules = GetDefault<UAedirBloodSubsystem>();
		const float Spreads = FMath::Max(0.5f * static_cast<float>(Rules->StainSpreadMinMax.X + Rules->StainSpreadMinMax.Y), 1.f);
		for (const TWeakObjectPtr<UDecalComponent>& Weak : Blood->Splats)
		{
			const UDecalComponent* Decal = Weak.Get();
			if (!Decal || LaidSplats.Contains(Weak) || Blood->Trails.Contains(Weak))
			{
				continue;
			}
			FAedirBloodTrace& Trace = Out.Blood.AddDefaulted_GetRef();
			Trace.Location = Decal->GetComponentLocation();
			Trace.Drops = 1;
			Trace.RainAt = RainSum;
			if (const FAedirPool* Pool = Blood->Pools.Find(Weak))
			{
				Trace.bPool = true;
				Trace.Ml = Pool->Ml;
				Trace.Clock = Clock - (Now - Decal->DecalColor.B);
			}
			else
			{
				// A drop as big as its stain over the spread a drop takes landing.
				Trace.Ml = 4.f / 3.f * UE_PI * FMath::Cube(static_cast<float>(Decal->DecalSize.Y) / Spreads);
				Trace.Clock = Clock - (Now - Decal->DecalColor.R);
			}
		}
	}
	// The prints lying in the world, but for those laid from the traces.
	if (const UAedirFootprintSubsystem* Footprints = World->GetSubsystem<UAedirFootprintSubsystem>())
	{
		TSet<const UDecalComponent*> Laid;
		for (const FAedirFootprintTrace& Print : FootprintTraces)
		{
			Laid.Add(Print.Decal.Get());
		}
		for (const UAedirFootprintSubsystem::FPrint& Print : Footprints->Prints)
		{
			const UDecalComponent* Decal = Print.Decal.Get();
			if (!Decal || Laid.Contains(Decal))
			{
				continue;
			}
			FAedirFootprintTrace& Trace = Out.Footprints.AddDefaulted_GetRef();
			Trace.Location = Decal->GetComponentLocation();
			Trace.Normal = -Decal->GetForwardVector();
			Trace.Yaw = static_cast<float>(Decal->GetUpVector().Rotation().Yaw);
			Trace.FootCm = static_cast<float>(Decal->DecalSize.Z) * 2.f;
			Trace.Strength = Print.Strength;
			Trace.Depth = Print.Depth;
			Trace.Clock = Clock - (Now - Print.BornSeconds);
			Trace.RainAt = RainSum;
			Trace.SnowAt = SnowSum;
			if (const UMaterialInstanceDynamic* Look = Print.Print.Get())
			{
				float Mirror = 0.f;
				Look->GetScalarParameterValue(FName(TEXT("Mirror")), Mirror);
				Trace.bLeft = Mirror > 0.5f;
				FLinearColor Color;
				if (Look->GetVectorParameterValue(FName(TEXT("Color")), Color))
				{
					Trace.Bloody = Color.R > 0.15f && Color.G < 0.05f ? 1.f : 0.f;
				}
			}
		}
	}
}

void UAedirOffscreenSubsystem::WriteSave(FAedirOffscreenSave& Out)
{
	Out = FAedirOffscreenSave();
	Out.bValid = true;
	Out.Clock = Clock;
	Out.RainSum = RainSum;
	Out.SnowSum = SnowSum;
	Out.NextId = NextId;
	// The bodies in the world as they are now.
	for (FAedirOffscreenRecord& Record : Records)
	{
		if (Record.bEmbodied)
		{
			if (const AAedirNpc* Npc = GetBody(Record.Id))
			{
				const bool bWasDead = Record.State == EAedirOffscreenState::Dead;
				FAedirOffscreenBody::StoreBody(*Npc, Clock, Record);
				Record.DiedClock = Record.State == EAedirOffscreenState::Dead && !bWasDead ? Clock : Record.DiedClock;
				Record.LastStepClock = Clock;
			}
		}
	}
	Out.Records = Records;
	Out.Blood = BloodTraces;
	Out.Footprints = FootprintTraces;
	Out.Items = LooseItems;
	Out.Events = Events;
	SnapshotWorldTraces(Out);
	Out.Pack();
	UE_LOG(LogAedir, Log, TEXT("[Offscreen] saved %d people (%d as bodies), %d blood and %d footprint traces, %d things lying, %d events, clock %.1f s"),
		Out.Records.Num(), Bodies.Num(), Out.Blood.Num(), Out.Footprints.Num(), Out.Items.Num(), Out.Events.Num(), Clock);
	UE_LOG(LogAedir, Log, TEXT("[Offscreen] the traces packed into %.0f kB of blood and %.0f kB of prints"), Out.PackedBlood.Num() / 1024.f, Out.PackedFootprints.Num() / 1024.f);
}

void UAedirOffscreenSubsystem::ReadSave(const FAedirOffscreenSave& In)
{
	if (!In.bValid)
	{
		return;
	}
	UWorld* World = GetWorld();
	// The people the save holds are made again from their records: their bodies now in the world go.
	TSet<FName> Saved;
	TSet<FString> SavedNames;
	for (const FAedirOffscreenRecord& Record : In.Records)
	{
		Saved.Add(Record.ActorName);
		SavedNames.Add(Record.Name);
	}
	TArray<AAedirNpc*> Gone;
	for (TActorIterator<AAedirNpc> It(World); It; ++It)
	{
		if (Saved.Contains(It->GetFName()) || SavedNames.Contains(It->NpcName.ToString()))
		{
			Gone.Add(*It);
		}
	}
	for (AAedirNpc* Npc : Gone)
	{
		FAedirOffscreenBody::RemoveBody(*Npc);
	}
	Bodies.Reset();
	RecordOfBody.Reset();
	Fights.Reset();
	ToMake.Reset();
	ToTake.Reset();
	LaidSplats.Reset();
	Clock = In.Clock;
	RainSum = In.RainSum;
	SnowSum = In.SnowSum;
	NextId = FMath::Max(In.NextId, 1);
	Records = In.Records;
	for (FAedirOffscreenRecord& Record : Records)
	{
		Record.bEmbodied = false;
		Record.LastStepClock = FMath::Min(Record.LastStepClock, Clock);
		// A fight is not kept: those in one take it up again when they see each other.
		if (Record.State == EAedirOffscreenState::Fighting || Record.State == EAedirOffscreenState::Charging)
		{
			Record.State = EAedirOffscreenState::Routine;
		}
	}
	FAedirOffscreenSave Unpacked;
	Unpacked.PackedBlood = In.PackedBlood;
	Unpacked.PackedFootprints = In.PackedFootprints;
	Unpacked.Unpack();
	BloodTraces = MoveTemp(Unpacked.Blood);
	FootprintTraces = MoveTemp(Unpacked.Footprints);
	LooseItems = In.Items;
	Events = In.Events;
	PrintsInCell.Reset();
	for (const FAedirFootprintTrace& Print : FootprintTraces)
	{
		++PrintsInCell.FindOrAdd(OffscreenCell(Print.Location, UAedirOffscreenSettings::Get().FootprintCellCm));
	}
	BloodCursor = 0;
	PrintCursor = 0;
	ProximityLeft = 0.f;
	UE_LOG(LogAedir, Log, TEXT("[Offscreen] loaded %d people (%d bodies taken back into records), %d blood and %d footprint traces, %d things lying, clock %.1f s"),
		Records.Num(), Gone.Num(), BloodTraces.Num(), FootprintTraces.Num(), LooseItems.Num(), Clock);
}

int32 UAedirOffscreenSubsystem::Seed(int32 Count, const FVector& Around, float InnerCm, float OuterCm, int32 RandomSeed)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	FRandomStream Dice(RandomSeed);
	const auto PlaceAt = [&Dice, &Around, InnerCm, OuterCm]()
	{
		const float Angle = Dice.FRandRange(0.f, 2.f * UE_PI);
		const float Far = FMath::Sqrt(Dice.FRandRange(FMath::Square(InnerCm), FMath::Square(FMath::Max(OuterCm, InnerCm + 1.f))));
		return Around + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Far;
	};
	const auto Near = [&Dice](const FVector& Where, float Cm)
	{
		return Where + FVector(Dice.FRandRange(-Cm, Cm), Dice.FRandRange(-Cm, Cm), 0.f);
	};
	const auto Carry = [](FAedirOffscreenRecord& Record, const TCHAR* Id, EAedirGearSlot Slot, int32 Index = 0)
	{
		if (UAedirItemCatalog::Find(FName(Id)))
		{
			FAedirOffscreenItem& Item = Record.Gear.AddDefaulted_GetRef();
			Item.CatalogId = FName(Id);
			Item.Slot = Slot;
			Item.SlotIndex = Index;
		}
	};
	static const TCHAR* const BanditWeapons[] = { TEXT("ShortSword"), TEXT("Mace"), TEXT("BattleAxe"), TEXT("Sword"), TEXT("Club") };
	// A few villages, each with houses, work places and an eating place; guard posts round them; bandit camps between.
	const int32 Villages = FMath::Max(1, Count / 40);
	TArray<FVector> VillageAt;
	for (int32 Index = 0; Index < Villages; ++Index)
	{
		VillageAt.Add(PlaceAt());
	}
	int32 Made = 0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FAedirOffscreenRecord Record;
		const FVector Village = VillageAt[Index % Villages];
		const int32 Kind = Index % 10;
		Record.ActorName = FName(*FString::Printf(TEXT("OffscreenPerson_%d"), RandomSeed * 10000 + Index));
		Record.Skills.SetNumZeroed(static_cast<int32>(EAedirSkill::Count));
		Record.Aggression = Dice.FRand();
		Record.Looter = Dice.FRand() < 0.3f ? 1 : 0;
		Record.Strength = Dice.FRandRange(8.f, 30.f);
		Record.Athletism = Dice.FRandRange(8.f, 25.f);
		Carry(Record, TEXT("LinenShirt"), EAedirGearSlot::Worn);
		if (Kind < 6)
		{
			Record.Name = FString::Printf(TEXT("Villager %d"), Index);
			Record.Role = static_cast<uint8>(EAedirNpcRole::Neutral);
			Record.GroupId = TEXT("Villagers");
			const FVector Home = Near(Village, 1500.f);
			Record.Schedule = AedirOffscreen::MakeDaySchedule(Home, Dice.FRandRange(0.f, 360.f), Near(Village, 2500.f), Dice.FRandRange(0.f, 360.f), Near(Village, 300.f), Dice.FRandRange(0.f, 360.f), Settings);
			Record.Location = Home;
		}
		else if (Kind < 8)
		{
			Record.Name = FString::Printf(TEXT("Guard %d"), Index);
			Record.Role = static_cast<uint8>(EAedirNpcRole::Neutral);
			Record.GroupId = TEXT("Guards");
			Record.Skills[static_cast<int32>(EAedirSkill::SingleHandWeapon)] = Dice.FRandRange(25.f, 60.f);
			const FVector Home = Near(Village, 1000.f);
			TArray<FVector> Posts;
			for (int32 Post = 0; Post < 3; ++Post)
			{
				Posts.Add(Near(Village, 5000.f));
			}
			Record.Schedule = AedirOffscreen::MakeGuardSchedule(Home, 0.f, Posts, Settings);
			Record.Location = Posts[0];
			Carry(Record, TEXT("Sword"), EAedirGearSlot::Waist, 3);
		}
		else
		{
			Record.Name = FString::Printf(TEXT("Bandit %d"), Index);
			Record.Role = static_cast<uint8>(EAedirNpcRole::Enemy);
			Record.GroupId = TEXT("Bandits");
			Record.Skills[static_cast<int32>(EAedirSkill::SingleHandWeapon)] = Dice.FRandRange(10.f, 45.f);
			TArray<FVector> Camps;
			const FVector Camp = PlaceAt();
			Camps.Add(Camp);
			for (int32 Place = 0; Place < 3; ++Place)
			{
				Camps.Add(Near(Village, 6000.f));
			}
			Record.Schedule = AedirOffscreen::MakeRoamSchedule(Camps, 3.f, Settings);
			Record.Location = Camp;
			Carry(Record, BanditWeapons[Dice.RandHelper(UE_ARRAY_COUNT(BanditWeapons))], EAedirGearSlot::RightHand);
		}
		FVector Ground;
		if (FAedirOffscreenBody::FindLand(GetWorld(), Record.Location, Ground))
		{
			Record.Location = Ground;
		}
		AddRecord(Record);
		++Made;
	}
	return Made;
}
