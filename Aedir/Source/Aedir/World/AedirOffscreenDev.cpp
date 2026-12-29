// Dev commands that show the off-screen world working: a body made a record and back with every value kept, a wounded
// person running off and found where the bleeding put them down, traces laid back and aged, the cost of hundreds of
// records. Each logs its numbers under [Offscreen].

#include "Aedir.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Combat/AedirCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Game/AedirVillage.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Net/AedirSaveSubsystem.h"
#include "Npc/AedirNpc.h"
#include "TimerManager.h"
#include "World/AedirOffscreenBody.h"
#include "World/AedirOffscreenSettings.h"
#include "World/AedirOffscreenSubsystem.h"
#include "Wounds/AedirWoundComponent.h"

#if !UE_BUILD_SHIPPING

namespace
{
	// Far enough from the player that nothing made here becomes a body by itself (cm).
	constexpr float OffscreenDevFarCm = 20000.f;
	// The flee test is lived in steps this long (s), up to this long at most.
	constexpr float OffscreenDevFleeStepSeconds = 1.f;
	constexpr float OffscreenDevFleeMostSeconds = 3600.f;

	UAedirOffscreenSubsystem* OffscreenDevSubsystem(UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = World ? World->GetSubsystem<UAedirOffscreenSubsystem>() : nullptr;
		UE_CLOG(!Offscreen, LogAedir, Warning, TEXT("[Offscreen] no offscreen world here"));
		return Offscreen;
	}

	APawn* OffscreenDevPlayer(UWorld* World)
	{
		const APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		return Controller ? Controller->GetPawn() : nullptr;
	}

	// The differences between two records in what a body keeps; empty when they are the same.
	TArray<FString> OffscreenDevDifferences(const FAedirOffscreenRecord& A, const FAedirOffscreenRecord& B)
	{
		TArray<FString> Out;
		const auto Near = [&Out](const TCHAR* What, float X, float Y, float Within)
		{
			if (!FMath::IsNearlyEqual(X, Y, Within))
			{
				Out.Add(FString::Printf(TEXT("%s %.4f -> %.4f"), What, X, Y));
			}
		};
		Near(TEXT("health"), A.Health, B.Health, 0.01f);
		Near(TEXT("max health"), A.MaxHealth, B.MaxHealth, 0.01f);
		Near(TEXT("blood"), A.Blood, B.Blood, 0.01f);
		Near(TEXT("stamina"), A.Stamina, B.Stamina, 0.01f);
		Near(TEXT("strength"), A.Strength, B.Strength, 0.01f);
		Near(TEXT("consciousness"), A.Consciousness, B.Consciousness, 0.01f);
		Near(TEXT("hunger"), A.Hunger, B.Hunger, 0.01f);
		if (A.State != B.State)
		{
			Out.Add(FString::Printf(TEXT("state %d -> %d"), static_cast<int32>(A.State), static_cast<int32>(B.State)));
		}
		TArray<FName> CutA = A.SeveredBones;
		TArray<FName> CutB = B.SeveredBones;
		CutA.Sort(FNameLexicalLess());
		CutB.Sort(FNameLexicalLess());
		if (CutA != CutB)
		{
			Out.Add(FString::Printf(TEXT("severed %d -> %d"), CutA.Num(), CutB.Num()));
		}
		Near(TEXT("sever bleeding"), A.SeverBleedPerSecond, B.SeverBleedPerSecond, 0.01f);
		if (A.BrokenLimbs != B.BrokenLimbs)
		{
			Out.Add(FString::Printf(TEXT("broken limbs %d -> %d"), A.BrokenLimbs, B.BrokenLimbs));
		}
		if (A.Wounds.Num() != B.Wounds.Num())
		{
			Out.Add(FString::Printf(TEXT("wounds %d -> %d"), A.Wounds.Num(), B.Wounds.Num()));
		}
		for (int32 Index = 0; Index < FMath::Min(A.Wounds.Num(), B.Wounds.Num()); ++Index)
		{
			const FAedirWound& X = A.Wounds[Index];
			const FAedirWound& Y = B.Wounds[Index];
			if (X.Bone != Y.Bone || X.Type != Y.Type || X.Severity255 != Y.Severity255 || X.Deep255 != Y.Deep255 || X.bToBone != Y.bToBone)
			{
				Out.Add(FString::Printf(TEXT("wound %d: %s type %d sev %d -> %s type %d sev %d"), Index, *X.Bone.ToString(), static_cast<int32>(X.Type), X.Severity255,
					*Y.Bone.ToString(), static_cast<int32>(Y.Type), Y.Severity255));
			}
			// Opened as long ago, to within a frame.
			Near(*FString::Printf(TEXT("wound %d opened at"), Index), X.StartServerTime, Y.StartServerTime, 0.1f);
		}
		TArray<FString> GearA;
		TArray<FString> GearB;
		for (const FAedirOffscreenItem& Item : A.Gear)
		{
			GearA.Add(FString::Printf(TEXT("%s@%d.%d/%d stains/%d cuts"), *Item.CatalogId.ToString(), static_cast<int32>(Item.Slot), Item.SlotIndex, Item.Stains.Num(), Item.Cuts.Num()));
		}
		for (const FAedirOffscreenItem& Item : B.Gear)
		{
			GearB.Add(FString::Printf(TEXT("%s@%d.%d/%d stains/%d cuts"), *Item.CatalogId.ToString(), static_cast<int32>(Item.Slot), Item.SlotIndex, Item.Stains.Num(), Item.Cuts.Num()));
		}
		GearA.Sort();
		GearB.Sort();
		if (GearA != GearB)
		{
			Out.Add(FString::Printf(TEXT("gear [%s] -> [%s]"), *FString::Join(GearA, TEXT(", ")), *FString::Join(GearB, TEXT(", "))));
		}
		return Out;
	}

	FAedirOffscreenRecord OffscreenDevPerson(const FString& Name, const FName& Group, const FVector& Where, const TCHAR* Weapon)
	{
		FAedirOffscreenRecord Record;
		Record.Name = Name;
		Record.ActorName = FName(*FString::Printf(TEXT("OffscreenDev_%s"), *Name.Replace(TEXT(" "), TEXT(""))));
		Record.GroupId = Group;
		Record.Location = Where;
		Record.Skills.SetNumZeroed(static_cast<int32>(EAedirSkill::Count));
		Record.Strength = 15.f;
		Record.Athletism = 15.f;
		if (Weapon)
		{
			FAedirOffscreenItem& Item = Record.Gear.AddDefaulted_GetRef();
			Item.CatalogId = FName(Weapon);
			Item.Slot = EAedirGearSlot::RightHand;
		}
		FAedirOffscreenItem& Worn = Record.Gear.AddDefaulted_GetRef();
		Worn.CatalogId = TEXT("LinenShirt");
		Worn.Slot = EAedirGearSlot::Worn;
		return Record;
	}

	// A deep cut to the left thigh and a broken left arm, as a sword would give them.
	AedirOffscreen::FBlow OffscreenDevCut(float Severity)
	{
		AedirOffscreen::FBlow Blow;
		Blow.bLanded = true;
		Blow.Zone = EAedirBodyZone::Leg;
		Blow.Bone = TEXT("thigh_l");
		Blow.DamageType = EAedirDamageType::Slash;
		Blow.EnergyJoules = 150.f;
		Blow.Harm = 10.f;
		Blow.HarmKind = EAedirHarm::Blow;
		Blow.bWound = true;
		Blow.WoundType = EAedirWoundType::Cut;
		Blow.Severity = Severity;
		Blow.DeepShare = 0.8f;
		return Blow;
	}
}

// aedir.Offscreen.Stats: how many people, traces and fights there are, and what they cost.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenStats(TEXT("aedir.Offscreen.Stats"), TEXT("Logs the offscreen world: people by state, traces, fights, and the game-thread time per frame (now, mean, worst)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		if (!Offscreen)
		{
			return;
		}
		int32 ByState[7] = {};
		int32 Bodies = 0;
		for (const FAedirOffscreenRecord& Record : Offscreen->GetRecords())
		{
			++ByState[FMath::Clamp(static_cast<int32>(Record.State), 0, 6)];
			Bodies += Record.bEmbodied ? 1 : 0;
		}
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] stats: %d people (%d bodies) routine %d charging %d fighting %d fleeing %d down %d dying %d dead %d; %d blood, %d footprint traces (%d drops, %d prints laid), %d things lying, %d fights, %d events; clock %.1f s hour %.2f; %.3f ms now, %.3f ms mean, %.3f ms worst (looking %.3f, fighting %.3f, living %.3f, laying %.3f), %d turns last frame"),
			Offscreen->GetRecords().Num(), Bodies, ByState[0], ByState[1], ByState[2], ByState[3], ByState[4], ByState[5], ByState[6], Offscreen->GetBloodTraces().Num(), Offscreen->GetFootprintTraces().Num(),
			Offscreen->GetPlacedDrops(), Offscreen->GetPlacedPrints(), Offscreen->GetLooseItems().Num(), Offscreen->GetFightCount(), Offscreen->GetEvents().Num(), Offscreen->GetClock(), Offscreen->GetHourAt(Offscreen->GetClock()),
			Offscreen->GetLastMs(), Offscreen->GetMeanMs(), Offscreen->GetPeakMs(), Offscreen->GetPartPeakMs(0), Offscreen->GetPartPeakMs(1), Offscreen->GetPartPeakMs(2), Offscreen->GetPartPeakMs(3), Offscreen->GetTurns());
		if (!Args.IsEmpty() && Args[0] == TEXT("reset"))
		{
			Offscreen->ResetTiming();
		}
	}));

// aedir.Offscreen.Seed <count> [seed]: a population off-screen round the player, out of reach.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenSeed(TEXT("aedir.Offscreen.Seed"), TEXT("Makes up <count> people off-screen 150 to 400 m round the player (villagers, guards, bandits): aedir.Offscreen.Seed <count> [seed]."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		const APawn* Player = OffscreenDevPlayer(World);
		if (!Offscreen || !Player)
		{
			return;
		}
		const int32 Count = Args.IsEmpty() ? 300 : FCString::Atoi(*Args[0]);
		const int32 Seed = Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 1;
		const int32 Made = Offscreen->Seed(Count, Player->GetActorLocation(), 15000.f, 40000.f, Seed);
		Offscreen->ResetTiming();
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] seeded %d people round %s"), Made, *Player->GetActorLocation().ToCompactString());
	}));

// aedir.Offscreen.Advance <seconds>: the clock moved on at once, every record lived up to it.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenAdvance(TEXT("aedir.Offscreen.Advance"), TEXT("Moves the offscreen clock on by <seconds> at once and lives every record up to it."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		if (!Offscreen || Args.IsEmpty())
		{
			return;
		}
		const double Seconds = FCString::Atod(*Args[0]);
		const double Start = FPlatformTime::Seconds();
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(Seconds / UAedirOffscreenSettings::Get().MostCatchUpSeconds));
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			Offscreen->Advance(Seconds / Steps);
			for (const FAedirOffscreenRecord& Each : Offscreen->GetRecords())
			{
				if (FAedirOffscreenRecord* Record = Offscreen->FindRecord(Each.Id))
				{
					Offscreen->LiveRecord(*Record);
				}
			}
			Offscreen->LookForFoes();
			Offscreen->FightOn();
		}
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] advanced %.0f s in %.1f ms"), Seconds, (FPlatformTime::Seconds() - Start) * 1000.0);
	}));

// aedir.Offscreen.RoundTrip: the NPC nearest the player cut and broken as a record, made a body, then a record again; every
// value is compared at each change.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenRoundTrip(TEXT("aedir.Offscreen.RoundTrip"), TEXT("Takes the NPC nearest the player into a record, wounds it there, makes it a body and a record again, and logs whether every value came through."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		const APawn* Player = OffscreenDevPlayer(World);
		if (!Offscreen || !Player)
		{
			return;
		}
		AAedirNpc* Nearest = nullptr;
		for (TActorIterator<AAedirNpc> It(World); It; ++It)
		{
			if (It->Stats && !It->Stats->IsDead() && (!Nearest || FVector::DistSquared(It->GetActorLocation(), Player->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Player->GetActorLocation())))
			{
				Nearest = *It;
			}
		}
		int32 Id = 0;
		if (Nearest)
		{
			Id = Offscreen->TakeIntoRecord(Nearest);
		}
		else
		{
			Id = Offscreen->AddRecord(OffscreenDevPerson(TEXT("Roundtrip Person"), TEXT("Villagers"), Player->GetActorLocation() + Player->GetActorForwardVector() * 400.f, TEXT("ShortSword")));
		}
		FAedirOffscreenRecord* Record = Offscreen->FindRecord(Id);
		AAedirOffscreenStepper* Stepper = Offscreen->GetStepper();
		if (!Record || !Stepper)
		{
			UE_LOG(LogAedir, Warning, TEXT("[Offscreen] RoundTrip FAIL: no record"));
			return;
		}
		// Wounded off-screen: a deep cut and a broken arm, a split on the head.
		FRandomStream Dice(7);
		AedirOffscreen::FBlow Cut = OffscreenDevCut(0.6f);
		Cut.BreakLevel = 2;
		Cut.BreakLimb = EAedirLimb::LeftArm;
		FAedirOffscreenBody::ApplyBlow(*Record, Cut, Offscreen->GetClock(), *Stepper, Dice);
		AedirOffscreen::FBlow Split;
		Split.bLanded = true;
		Split.Zone = EAedirBodyZone::Head;
		Split.Bone = TEXT("head");
		Split.Harm = 4.f;
		Split.HarmKind = EAedirHarm::HeadKnock;
		Split.bWound = true;
		Split.WoundType = EAedirWoundType::Split;
		Split.Severity = 0.4f;
		FAedirOffscreenBody::ApplyBlow(*Record, Split, Offscreen->GetClock(), *Stepper, Dice);
		// The left hand lost off-screen, bleeding from the stump as a body does.
		Record->SeveredBones.AddUnique(TEXT("hand_l"));
		Record->SeverBleedPerSecond = 2.5f;
		Record->Gear.RemoveAll([](const FAedirOffscreenItem& Item) { return Item.Slot == EAedirGearSlot::LeftHand; });
		const FAedirOffscreenRecord Before = *Record;

		AAedirNpc* Body = Offscreen->MakeIntoBody(Id);
		if (!Body)
		{
			UE_LOG(LogAedir, Warning, TEXT("[Offscreen] RoundTrip FAIL: no body made"));
			return;
		}
		// What the body holds against what the record held.
		FAedirOffscreenRecord OnBody = Before;
		FAedirOffscreenBody::StoreVitals(*Body->Stats, *Body->Wounds, Offscreen->GetClock(), FAedirOffscreenBody::GetWoundNow(World), OnBody);
		FAedirOffscreenBody::StoreGear(*Body, Offscreen->GetClock(), OnBody.Gear);
		const TArray<FString> IntoBody = OffscreenDevDifferences(Before, OnBody);
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] RoundTrip stump: hand_l severed on the body %d, left arm lost %d, cut-off pieces in the world %d"),
			Body->Wounds->IsSevered(TEXT("hand_l")) ? 1 : 0, Body->Wounds->HasLostArm(true) ? 1 : 0, FAedirOffscreenBody::CountCutPieces(*Body->Wounds));

		const int32 Again = Offscreen->TakeIntoRecord(Body);
		const FAedirOffscreenRecord* After = Offscreen->FindRecord(Again);
		const TArray<FString> BackToRecord = After ? OffscreenDevDifferences(Before, *After) : TArray<FString>{ TEXT("no record") };
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] RoundTrip %s: %s, health %.2f, blood %.2f, %d wounds, broken %d, %d things; record->body %d differences%s%s; body->record %d differences%s%s"),
			IntoBody.IsEmpty() && BackToRecord.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"), *Before.Name, Before.Health, Before.Blood, Before.Wounds.Num(), Before.BrokenLimbs, Before.Gear.Num(),
			IntoBody.Num(), IntoBody.IsEmpty() ? TEXT("") : TEXT(": "), *FString::Join(IntoBody, TEXT("; ")),
			BackToRecord.Num(), BackToRecord.IsEmpty() ? TEXT("") : TEXT(": "), *FString::Join(BackToRecord, TEXT("; ")));
		Offscreen->MakeIntoBody(Again);
	}));

// aedir.Offscreen.Flee [severity]: a villager cut by a bandit off-screen runs off bleeding; logs where and when it fell and
// died against the same wounds bled out standing still, and makes its body where it lies.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenFlee(TEXT("aedir.Offscreen.Flee"), TEXT("A villager cut and stabbed off-screen runs from a bandit, bleeding; logs where it falls and dies against the time the same wounds take standing, then makes its body there. aedir.Offscreen.Flee [cut severity 0-1]."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		const APawn* Player = OffscreenDevPlayer(World);
		AAedirOffscreenStepper* Stepper = Offscreen ? Offscreen->GetStepper() : nullptr;
		if (!Offscreen || !Player || !Stepper)
		{
			return;
		}
		const float Severity = Args.IsEmpty() ? 1.f : FMath::Clamp(FCString::Atof(*Args[0]), 0.05f, 1.f);
		const FVector Start = Player->GetActorLocation() + FVector(OffscreenDevFarCm, 0.f, 0.f);
		const int32 FoeId = Offscreen->AddRecord(OffscreenDevPerson(TEXT("Flee Bandit"), TEXT("Bandits"), Start + FVector(-150.f, 0.f, 0.f), TEXT("Sword")));
		const int32 Id = Offscreen->AddRecord(OffscreenDevPerson(TEXT("Flee Villager"), TEXT("Villagers"), Start, nullptr));
		FAedirOffscreenRecord* Record = Offscreen->FindRecord(Id);
		FRandomStream Dice(11);
		FAedirOffscreenBody::ApplyBlow(*Record, OffscreenDevCut(Severity), Offscreen->GetClock(), *Stepper, Dice);
		// And a stab into the belly, which does not close as a cut does.
		AedirOffscreen::FBlow Stab = OffscreenDevCut(Severity);
		Stab.Bone = TEXT("spine_02");
		Stab.Zone = EAedirBodyZone::Torso;
		Stab.WoundType = EAedirWoundType::Puncture;
		FAedirOffscreenBody::ApplyBlow(*Record, Stab, Offscreen->GetClock(), *Stepper, Dice);
		// The bandit stays where it is; the villager runs straight on away from it.
		if (FAedirOffscreenRecord* Foe = Offscreen->FindRecord(FoeId))
		{
			Foe->GroupId = TEXT("Neutral");
			FAedirRoutineSlot& Stay = Foe->Schedule.AddDefaulted_GetRef();
			Stay.Place = Foe->Location;
		}
		Record = Offscreen->FindRecord(Id);
		Record->State = EAedirOffscreenState::Fleeing;
		Record->FoeId = FoeId;
		Record->FleeStartClock = Offscreen->GetClock();
		Record->Goal = Start + FVector(1.0e6f, 0.f, 0.f);
		FAedirRoutineSlot& Home = Record->Schedule.AddDefaulted_GetRef();
		Home.Place = Record->Goal;
		// The same wounds bled out lying still, for the time they take.
		FAedirOffscreenRecord Still = *Record;
		Still.State = EAedirOffscreenState::Down;
		double StillClock = Offscreen->GetClock();
		float StillDeath = -1.f;
		for (float Lived = 0.f; Lived < OffscreenDevFleeMostSeconds && Still.State != EAedirOffscreenState::Dead; Lived += OffscreenDevFleeStepSeconds)
		{
			// Fed as the runner is, once things are quiet.
			const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
			Still.Hunger = Still.Hunger < Settings.EatBelow ? FMath::Min(Still.Hunger + Settings.MealPoints, 100.f) : Still.Hunger;
			Still.Thirst = Still.Thirst < Settings.EatBelow ? FMath::Min(Still.Thirst + Settings.MealPoints, 100.f) : Still.Thirst;
			FAedirOffscreenBody::LiveVitals(Still, OffscreenDevFleeStepSeconds, StillClock, *Stepper);
			StillClock += OffscreenDevFleeStepSeconds;
			StillDeath = Still.State == EAedirOffscreenState::Dead ? Lived + OffscreenDevFleeStepSeconds : -1.f;
		}
		const float BloodAtStart = Record->Blood;
		const double Began = Offscreen->GetClock();
		const int32 TracesBefore = Offscreen->GetBloodTraces().Num();
		float FellAt = -1.f;
		float FellCm = 0.f;
		float DiedAt = -1.f;
		for (float Lived = 0.f; Lived < OffscreenDevFleeMostSeconds; Lived += OffscreenDevFleeStepSeconds)
		{
			Offscreen->Advance(OffscreenDevFleeStepSeconds);
			Record = Offscreen->FindRecord(Id);
			if (!Record)
			{
				break;
			}
			// The bandit's turns are not lived, so it stays put and the flight is the villager's alone.
			Offscreen->LiveRecord(*Record);
			if (FellAt < 0.f && !Record->IsStanding())
			{
				FellAt = static_cast<float>(Offscreen->GetClock() - Began);
				FellCm = static_cast<float>(FVector::Dist2D(Record->Location, Start));
			}
			if (Record->State == EAedirOffscreenState::Dead)
			{
				DiedAt = static_cast<float>(Record->DiedClock - Began);
				break;
			}
		}
		Record = Offscreen->FindRecord(Id);
		if (!Record)
		{
			return;
		}
		const float Ran = static_cast<float>(FVector::Dist2D(Record->Location, Start));
		const float Run = UAedirOffscreenSettings::Get().WalkRunCmPerSec.Y;
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] Flee: cut severity %.2f, blood %.2f after the cut; fell after %.1f s at %.1f m, died after %.1f s at %.1f m (blood %.2f); the same wounds still: dead after %.1f s; a full run of %.1f m/s for the time on its feet goes %.1f m; %d blood traces, %d events"),
			Severity, BloodAtStart, FellAt, FellCm / 100.f, DiedAt, Ran / 100.f, Record->Blood, StillDeath, Run / 100.f, FellAt > 0.f ? Run * FellAt / 100.f : -1.f,
			Offscreen->GetBloodTraces().Num() - TracesBefore, Offscreen->GetEvents().Num());
		// Found where it lies: made a body there, dead or still breathing.
		const FVector LiesAt = Record->Location;
		if (AAedirNpc* Body = Offscreen->MakeIntoBody(Id))
		{
			UE_LOG(LogAedir, Display, TEXT("[Offscreen] Flee: body made at %s (record at %s), dead %d, blood %.2f, %d wounds on it"),
				*Body->GetActorLocation().ToCompactString(), *LiesAt.ToCompactString(), Body->Stats && Body->Stats->IsDead() ? 1 : 0,
				Body->Stats ? Body->Stats->Blood : -1.f, Body->Wounds ? Body->Wounds->ActiveWounds.Num() : -1);
		}
	}));

// aedir.Offscreen.Traces [rain seconds]: a person bleeding walks off-screen past the player's sight, leaving drops, a pool
// and prints; time goes by (with rain) and the traces are laid near the player, aged.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenTraces(TEXT("aedir.Offscreen.Traces"), TEXT("A bleeding person walks past near the player as a record, leaving drops, a pool and prints; an hour goes by (with [rain seconds] of rain), then the traces are laid in the world aged."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		const APawn* Player = OffscreenDevPlayer(World);
		AAedirOffscreenStepper* Stepper = Offscreen ? Offscreen->GetStepper() : nullptr;
		if (!Offscreen || !Player || !Stepper)
		{
			return;
		}
		const FVector From = Player->GetActorLocation() + Player->GetActorRightVector() * 600.f - Player->GetActorForwardVector() * 300.f;
		const FVector To = From + Player->GetActorForwardVector() * 1500.f;
		FAedirOffscreenRecord Person = OffscreenDevPerson(TEXT("Trace Walker"), TEXT("Neutral"), From, nullptr);
		FAedirOffscreenItem& Shoes = Person.Gear.AddDefaulted_GetRef();
		Shoes.CatalogId = TEXT("LeatherShoes");
		Shoes.Slot = EAedirGearSlot::Worn;
		const int32 Id = Offscreen->AddRecord(Person);
		FAedirOffscreenRecord* Record = Offscreen->FindRecord(Id);
		FRandomStream Dice(5);
		FAedirOffscreenBody::ApplyBlow(*Record, OffscreenDevCut(0.5f), Offscreen->GetClock(), *Stepper, Dice);
		// It walks there and stands a while, bleeding into a pool, never made a body (it is kept from the player's reach by
		// being lived here at once).
		Record->bEmbodied = true;
		AedirOffscreen::FTraceSink Sink;
		const AedirOffscreen::FWeatherSums Weather = Offscreen->GetWeatherSums();
		double At = Offscreen->GetClock();
		const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
		for (int32 Step = 0; Step < 200 && FVector::Dist2D(Record->Location, To) > Settings.ArriveCm; ++Step)
		{
			AedirOffscreen::Walk(*Record, To, Settings.WalkRunCmPerSec.X, false, 0.5f, At, Weather, Settings, Sink);
			At += 0.5;
		}
		for (int32 Step = 0; Step < 60; ++Step)
		{
			AedirOffscreen::BleedInPlace(*Record, 1.f, At, Weather, Settings, Sink, Step == 59);
			At += 1.0;
		}
		int32 Drops = 0;
		float PoolMl = 0.f;
		for (const FAedirBloodTrace& Trace : Sink.Blood)
		{
			Drops += Trace.bPool ? 0 : Trace.Drops;
			PoolMl += Trace.bPool ? Trace.Ml : 0.f;
		}
		const int32 Prints = Sink.Prints.Num();
		// The traces are the offscreen world's now; the walker goes.
		Offscreen->Advance(At - Offscreen->GetClock());
		Offscreen->KeepTracesNow(Sink);
		Offscreen->RemoveRecord(Id);
		// An hour on, part of it raining if asked.
		const float RainSeconds = Args.IsEmpty() ? 0.f : FCString::Atof(*Args[0]);
		Offscreen->Advance(3600.0);
		Offscreen->AddWeather(RainSeconds, 0.0);
		const int32 DropsBefore = Offscreen->GetPlacedDrops();
		const int32 PrintsBefore = Offscreen->GetPlacedPrints();
		const double Start = FPlatformTime::Seconds();
		Offscreen->PlaceTracesNow();
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] Traces: walked %.1f m leaving %d drops, a %.1f mL pool and %d prints; an hour on with %.0f s of rain: %d drops and %d prints laid in %.2f ms"),
			FVector::Dist2D(From, To) / 100.f, Drops, PoolMl, Prints, RainSeconds, Offscreen->GetPlacedDrops() - DropsBefore, Offscreen->GetPlacedPrints() - PrintsBefore,
			(FPlatformTime::Seconds() - Start) * 1000.0);
	}));

// aedir.Offscreen.Save <slot> / aedir.Offscreen.Load <slot>: the whole world into a save slot and back out of it.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenSave(TEXT("aedir.Offscreen.Save"), TEXT("Saves the world, the offscreen world with it, into a slot: aedir.Offscreen.Save <slot>."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirSaveSubsystem* Saves = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UAedirSaveSubsystem>() : nullptr;
		const FString Slot = Args.IsEmpty() ? TEXT("OffscreenTest") : Args[0];
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] save into %s: %d"), *Slot, Saves && Saves->SaveWorld(Slot) ? 1 : 0);
	}));

static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenLoad(TEXT("aedir.Offscreen.Load"), TEXT("Loads the world, the offscreen world with it, from a slot: aedir.Offscreen.Load <slot>."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirSaveSubsystem* Saves = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UAedirSaveSubsystem>() : nullptr;
		const FString Slot = Args.IsEmpty() ? TEXT("OffscreenTest") : Args[0];
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] load from %s: %d"), *Slot, Saves && Saves->LoadWorld(Slot) ? 1 : 0);
	}));

// aedir.Offscreen.Kill: a person cut off-screen a few metres from the player bleeds out there, and is made a body where it
// fell, dead with its wounds.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenKill(TEXT("aedir.Offscreen.Kill"), TEXT("A person is cut off-screen 4 m in front of the player and bleeds out there as a record; its body is made where it fell, dead with its wounds."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		const APawn* Player = OffscreenDevPlayer(World);
		AAedirOffscreenStepper* Stepper = Offscreen ? Offscreen->GetStepper() : nullptr;
		if (!Offscreen || !Player || !Stepper)
		{
			return;
		}
		const int32 Id = Offscreen->AddRecord(OffscreenDevPerson(TEXT("Slain Wanderer"), TEXT("Neutral"), Player->GetActorLocation() + Player->GetActorForwardVector() * 400.f - FVector(0.f, 0.f, 90.f), TEXT("ShortSword")));
		FAedirOffscreenRecord* Record = Offscreen->FindRecord(Id);
		FRandomStream Dice(3);
		FAedirOffscreenBody::ApplyBlow(*Record, OffscreenDevCut(1.f), Offscreen->GetClock(), *Stepper, Dice);
		AedirOffscreen::FBlow Stab = OffscreenDevCut(1.f);
		Stab.Bone = TEXT("spine_03");
		Stab.Zone = EAedirBodyZone::Torso;
		Stab.WoundType = EAedirWoundType::Puncture;
		FAedirOffscreenBody::ApplyBlow(*Record, Stab, Offscreen->GetClock(), *Stepper, Dice);
		// It lies where it was cut, bleeding into the ground, kept from becoming a body until it is done.
		Record->State = EAedirOffscreenState::Down;
		Record->bEmbodied = true;
		Record->Schedule.Reset();
		const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
		AedirOffscreen::FTraceSink Sink;
		double At = Offscreen->GetClock();
		float Lived = 0.f;
		for (; Lived < OffscreenDevFleeMostSeconds && Record->State != EAedirOffscreenState::Dead; Lived += OffscreenDevFleeStepSeconds)
		{
			FAedirOffscreenBody::LiveVitals(*Record, OffscreenDevFleeStepSeconds, At, *Stepper);
			AedirOffscreen::BleedInPlace(*Record, OffscreenDevFleeStepSeconds, At, Offscreen->GetWeatherSums(), Settings, Sink, Record->State == EAedirOffscreenState::Dead);
			At += OffscreenDevFleeStepSeconds;
		}
		Record->DiedClock = At;
		Offscreen->Advance(At - Offscreen->GetClock());
		Offscreen->KeepTracesNow(Sink);
		Record = Offscreen->FindRecord(Id);
		Record->bEmbodied = false;
		Record->LastStepClock = Offscreen->GetClock();
		const int32 Wounds = Record->Wounds.Num();
		AAedirNpc* Body = Offscreen->MakeIntoBody(Id);
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] Kill: %s bled out in %.0f s with %d wounds, leaving %d blood traces; body made %d, dead %d, %d wounds on it"),
			*Offscreen->FindRecord(Id)->Name, Lived, Wounds, Sink.Blood.Num(), Body ? 1 : 0, Body && Body->Stats && Body->Stats->IsDead() ? 1 : 0, Body && Body->Wounds ? Body->Wounds->ActiveWounds.Num() : -1);
	}));

// aedir.Offscreen.Again <name>: the body of the first record whose name starts so (_ for a space) put away and made again; logs
// how far its hips and the way it lies went from where they were.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenAgain(TEXT("aedir.Offscreen.Again"), TEXT("Puts the body of the last record whose name starts with <name> (_ for a space) away and makes it again: aedir.Offscreen.Again <name>."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		if (!Offscreen || Args.IsEmpty())
		{
			return;
		}
		const FString Name = Args[0].Replace(TEXT("_"), TEXT(" "));
		int32 Id = 0;
		for (const FAedirOffscreenRecord& Record : Offscreen->GetRecords())
		{
			Id = Record.Name.StartsWith(Name) && Offscreen->GetBody(Record.Id) ? Record.Id : Id;
		}
		AAedirNpc* Body = Offscreen->GetBody(Id);
		if (!Body)
		{
			UE_LOG(LogAedir, Warning, TEXT("[Offscreen] Again: no body of a record named %s"), *Name);
			return;
		}
		const FVector WasAt = FAedirOffscreenBody::GetBodyLocation(*Body);
		FVector WasHead = FVector::ZeroVector;
		FVector WasBelly = FVector::ZeroVector;
		FAedirOffscreenBody::ReadLie(*Body, WasHead, WasBelly);
		Offscreen->TakeIntoRecord(Body);
		const bool bMade = Offscreen->MakeIntoBody(Id) != nullptr;
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] Again: %s put away at %s and made again %d"), *Name, *WasAt.ToCompactString(), bMade ? 1 : 0);
		// Once it has settled.
		FTimerHandle Timer;
		World->GetTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Offscreen, [Offscreen, Id, WasAt, WasHead, WasBelly]()
		{
			FVector Head;
			FVector Belly;
			const AAedirNpc* Now = Offscreen->GetBody(Id);
			if (Now && FAedirOffscreenBody::ReadLie(*Now, Head, Belly))
			{
				UE_LOG(LogAedir, Display, TEXT("[Offscreen] Again: settled %.0f cm from where it lay, the trunk %.0f degrees and the belly %.0f degrees from how it lay"), FVector::Dist(FAedirOffscreenBody::GetBodyLocation(*Now), WasAt),
					FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Head, WasHead), -1.0, 1.0))), FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Belly, WasBelly), -1.0, 1.0))));
			}
		}), 2.5f, false);
	}));

// aedir.Offscreen.Commuter: a villager 5 m from the player whose home is there and whose work is 20 m on; it becomes a body
// at once, and its day moves it as the hour changes (aedir.Hour). aedir.Offscreen.Commuter village gives it a day in the
// village instead: home in the first doorway, work by the road, meals at the well. aedir.Offscreen.Where logs where every body
// of a record is.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenCommuter(TEXT("aedir.Offscreen.Commuter"), TEXT("Adds a villager 5 m from the player with a working day: home there, work 20 m on, meals 10 m to the side; aedir.Offscreen.Commuter village: home in a doorway of the village, work by the road, meals at the well; aedir.Offscreen.Commuter inside: all day in a house's room."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		const APawn* Player = OffscreenDevPlayer(World);
		if (!Offscreen || !Player)
		{
			return;
		}
		const FVector Ground = Player->GetActorLocation() - FVector(0.f, 0.f, 90.f);
		const FVector Ahead = Player->GetActorForwardVector().GetSafeNormal2D();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Ahead);
		FVector Home = Ground + Side * 500.f;
		FVector Work = Home + Ahead * 2000.f;
		FVector Meal = Home + Side * 1000.f;
		if (!Args.IsEmpty() && Args[0] == TEXT("village"))
		{
			const UAedirVillageSubsystem* Village = World->GetSubsystem<UAedirVillageSubsystem>();
			const auto Spot = [Village](const TCHAR* Kind, FVector& Out)
			{
				const FAedirVillagerSpot* Found = Village ? Village->GetVillagerSpots().FindByPredicate([Kind](const FAedirVillagerSpot& Each) { return Each.Kind == FName(Kind); }) : nullptr;
				Out = Found ? Found->Where.GetLocation() : Out;
				return Found != nullptr;
			};
			if (!Spot(TEXT("Doorway"), Home) || !Spot(TEXT("Road"), Work) || !Spot(TEXT("Well"), Meal))
			{
				UE_LOG(LogAedir, Warning, TEXT("[Offscreen] Commuter: the village has no doorway, road or well to live by"));
				return;
			}
		}
		// In the first open house's room: the body must come to stand on its floor, not on its roof.
		else if (!Args.IsEmpty() && Args[0] == TEXT("inside"))
		{
			const UAedirVillageSubsystem* Village = World->GetSubsystem<UAedirVillageSubsystem>();
			float Yaw = 0.f;
			if (!Village || !Village->GetView(TEXT("inside"), Home, Yaw))
			{
				UE_LOG(LogAedir, Warning, TEXT("[Offscreen] Commuter: the village has no room to live in"));
				return;
			}
			Work = Home;
			Meal = Home;
		}
		FAedirOffscreenRecord Record = OffscreenDevPerson(!Args.IsEmpty() && Args[0] == TEXT("inside") ? TEXT("Indweller") : TEXT("Commuter"), TEXT("Villagers"), Home, nullptr);
		Record.Schedule = AedirOffscreen::MakeDaySchedule(Home, 0.f, Work, 0.f, Meal, 0.f, UAedirOffscreenSettings::Get());
		const int32 Id = Offscreen->AddRecord(Record);
		const AAedirNpc* Body = Offscreen->MakeIntoBody(Id);
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] Commuter: home %s, work %s, body made %d"), *Home.ToCompactString(), *Work.ToCompactString(), Body ? 1 : 0);
	}));

static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenWhere(TEXT("aedir.Offscreen.Where"), TEXT("Logs every body made of a record: where it stands, where its home is now, and what its day has it doing."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		if (!Offscreen)
		{
			return;
		}
		for (const FAedirOffscreenRecord& Record : Offscreen->GetRecords())
		{
			if (const AAedirNpc* Body = Offscreen->GetBody(Record.Id))
			{
				const FVector Feet = FAedirOffscreenBody::GetBodyLocation(*Body);
				FVector Land = Feet;
				FAedirOffscreenBody::FindLand(World, Feet, Land);
				UE_LOG(LogAedir, Display, TEXT("[Offscreen] Where: %s at %s, feet %.0f cm over the land, home %s (%.1f m away), %.0f cm/s, activity %d, hour %.2f"), *Record.Name, *Body->GetActorLocation().ToCompactString(), Feet.Z - Land.Z,
					*Body->GetHomeLocation().ToCompactString(), FVector::Dist2D(Body->GetActorLocation(), Body->GetHomeLocation()) / 100.f, Body->GetVelocity().Size2D(), static_cast<int32>(Record.Activity), Offscreen->GetHourAt(Offscreen->GetClock()));
			}
		}
	}));

// aedir.Offscreen.Raid <metres> [seed]: four bandits fall on six villagers that many metres ahead of the player; far off it
// is fought out among the records, near by among bodies. aedir.Offscreen.Raid report logs how it went.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenRaid(TEXT("aedir.Offscreen.Raid"), TEXT("Puts four bandits next to six villagers <metres> ahead of the player: aedir.Offscreen.Raid <metres> [seed], or aedir.Offscreen.Raid report."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		const APawn* Player = OffscreenDevPlayer(World);
		if (!Offscreen || !Player || Args.IsEmpty())
		{
			return;
		}
		if (Args[0] == TEXT("report"))
		{
			// Each side: standing, down, dead, and the blood left among them; bodies are read off the body itself.
			int32 Standing[2] = {};
			int32 Down[2] = {};
			int32 Dead[2] = {};
			int32 InFight[2] = {};
			float Blood[2] = {};
			int32 Count[2] = {};
			for (const FAedirOffscreenRecord& Record : Offscreen->GetRecords())
			{
				if (!Record.Name.StartsWith(TEXT("Raid ")))
				{
					continue;
				}
				const int32 Side = Record.GroupId == FName(TEXT("Bandits")) ? 0 : 1;
				++Count[Side];
				if (const AAedirNpc* Body = Offscreen->GetBody(Record.Id))
				{
					const bool bDead = Body->Stats && Body->Stats->IsDead();
					const bool bDown = !bDead && Body->Stats && (Body->Stats->IsDying() || Body->Stats->IsKnockedOut());
					Dead[Side] += bDead ? 1 : 0;
					Down[Side] += bDown ? 1 : 0;
					Standing[Side] += !bDead && !bDown ? 1 : 0;
					InFight[Side] += Body->Combat && Body->Combat->HasAITarget() ? 1 : 0;
					Blood[Side] += Body->Stats ? Body->Stats->GetBloodFraction() * 100.f : 0.f;
				}
				else
				{
					Dead[Side] += Record.State == EAedirOffscreenState::Dead ? 1 : 0;
					Down[Side] += Record.State == EAedirOffscreenState::Down || Record.State == EAedirOffscreenState::Dying ? 1 : 0;
					Standing[Side] += Record.IsStanding() ? 1 : 0;
					InFight[Side] += Record.State == EAedirOffscreenState::Fighting || Record.State == EAedirOffscreenState::Charging ? 1 : 0;
					Blood[Side] += Record.Blood;
				}
			}
			int32 Met = 0;
			int32 Wounded = 0;
			int32 Died = 0;
			int32 Fled = 0;
			for (const FAedirOffscreenEvent& Event : Offscreen->GetEvents())
			{
				if (!Event.Who.StartsWith(TEXT("Raid ")))
				{
					continue;
				}
				Met += Event.Kind == EAedirOffscreenEventKind::Met ? 1 : 0;
				Wounded += Event.Kind == EAedirOffscreenEventKind::Wounded ? 1 : 0;
				Died += Event.Kind == EAedirOffscreenEventKind::Died ? 1 : 0;
				Fled += Event.Kind == EAedirOffscreenEventKind::Fled ? 1 : 0;
			}
			for (int32 Side = 0; Side < 2; ++Side)
			{
				UE_LOG(LogAedir, Display, TEXT("[Offscreen] Raid %s: %d people, standing %d, down %d, dead %d, fighting %d, blood %.1f mean"), Side == 0 ? TEXT("bandits") : TEXT("villagers"),
					Count[Side], Standing[Side], Down[Side], Dead[Side], InFight[Side], Count[Side] > 0 ? Blood[Side] / Count[Side] : 0.f);
			}
			UE_LOG(LogAedir, Display, TEXT("[Offscreen] Raid events: met %d, wounded %d, fled %d, died %d"), Met, Wounded, Fled, Died);
			return;
		}
		const float Metres = FCString::Atof(*Args[0]);
		FRandomStream Dice(Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 1);
		const FVector Ahead = Player->GetActorForwardVector().GetSafeNormal2D();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Ahead);
		const FVector Village = Player->GetActorLocation() + Ahead * Metres * 100.f;
		static const TCHAR* const Weapons[] = { TEXT("ShortSword"), TEXT("Mace"), TEXT("BattleAxe"), TEXT("Club") };
		const auto Ground = [World](FVector Where)
		{
			FVector At;
			return FAedirOffscreenBody::FindLand(World, Where, At) ? At : Where;
		};
		int32 Bodies = 0;
		for (int32 Index = 0; Index < 10; ++Index)
		{
			const bool bBandit = Index < 4;
			// The village folk about their houses, the bandits come up to them from beyond.
			const FVector Where = Ground(Village + Side * Dice.FRandRange(-500.f, 500.f) + Ahead * (bBandit ? Dice.FRandRange(700.f, 1000.f) : Dice.FRandRange(-300.f, 300.f)));
			FAedirOffscreenRecord Record = OffscreenDevPerson(FString::Printf(TEXT("Raid %s %d"), bBandit ? TEXT("Bandit") : TEXT("Villager"), Index), FName(bBandit ? TEXT("Bandits") : TEXT("Villagers")),
				Where, bBandit ? Weapons[Index] : (Index % 3 == 0 ? TEXT("Club") : nullptr));
			Record.Role = static_cast<uint8>(bBandit ? EAedirNpcRole::Enemy : EAedirNpcRole::Neutral);
			Record.Aggression = Dice.FRand();
			Record.Schedule = AedirOffscreen::MakeDaySchedule(Where, 0.f, Where, 0.f, Where, 0.f, UAedirOffscreenSettings::Get());
			const int32 Id = Offscreen->AddRecord(Record);
			Bodies += Metres < 40.f && Offscreen->MakeIntoBody(Id) ? 1 : 0;
		}
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] Raid: 4 bandits and 6 villagers at %s, %.0f m from the player, %d made bodies"), *Village.ToCompactString(), Metres, Bodies);
	}));

// aedir.Offscreen.Ground: how far the walking records stand off the ground under them.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenGround(TEXT("aedir.Offscreen.Ground"), TEXT("Logs how far the records that are not bodies stand above or below the ground under them."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		if (!Offscreen)
		{
			return;
		}
		int32 Checked = 0;
		int32 Off = 0;
		int32 NoGround = 0;
		double Worst = 0.0;
		double Sum = 0.0;
		double LowZ = BIG_NUMBER;
		double HighZ = -BIG_NUMBER;
		for (const FAedirOffscreenRecord& Record : Offscreen->GetRecords())
		{
			if (Record.bEmbodied || Record.State == EAedirOffscreenState::Dead)
			{
				continue;
			}
			FVector At;
			if (!FAedirOffscreenBody::FindLand(World, Record.Location, At))
			{
				++NoGround;
				continue;
			}
			const double Error = FMath::Abs(Record.Location.Z - At.Z);
			++Checked;
			Off += Error > 50.0 ? 1 : 0;
			Worst = FMath::Max(Worst, Error);
			Sum += Error;
			LowZ = FMath::Min(LowZ, Record.Location.Z);
			HighZ = FMath::Max(HighZ, Record.Location.Z);
		}
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] Ground: %d records checked, %d more than 50 cm off, %.1f cm mean, %.1f cm worst, heights %.0f to %.0f cm, %d over no ground"),
			Checked, Off, Checked > 0 ? Sum / Checked : 0.0, Worst, Checked > 0 ? LowZ : 0.0, Checked > 0 ? HighZ : 0.0, NoGround);
	}));

// aedir.Offscreen.Cam <name> [yaw] [dist] [height]: a camera standing in the world, looking at the middle of the bodies whose
// record's name starts so (_ for a space). aedir.Offscreen.Cam off gives the view back.
static FAutoConsoleCommandWithWorldAndArgs GAedirOffscreenCam(TEXT("aedir.Offscreen.Cam"), TEXT("Looks at the bodies whose record's name starts with <name> (_ for a space): aedir.Offscreen.Cam <name> [yaw] [dist cm] [height cm], or aedir.Offscreen.Cam off."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirOffscreenSubsystem* Offscreen = OffscreenDevSubsystem(World);
		APlayerController* Controller = World ? World->GetFirstPlayerController() : nullptr;
		if (!Offscreen || !Controller || Args.IsEmpty())
		{
			return;
		}
		if (Args[0] == TEXT("off"))
		{
			Controller->SetViewTarget(Controller->GetPawn());
			return;
		}
		const FString Name = Args[0].Replace(TEXT("_"), TEXT(" "));
		FVector Sum = FVector::ZeroVector;
		int32 Count = 0;
		for (const FAedirOffscreenRecord& Record : Offscreen->GetRecords())
		{
			const AAedirNpc* Body = Record.Name.StartsWith(Name) ? Offscreen->GetBody(Record.Id) : nullptr;
			if (Body && Body->GetMesh())
			{
				// Where the body itself lies, which is not where its capsule stands once it has gone limp.
				Sum += Body->GetMesh()->GetBoneLocation(TEXT("pelvis"));
				++Count;
			}
		}
		if (Count == 0)
		{
			UE_LOG(LogAedir, Warning, TEXT("[Offscreen] Cam: no body of a record named %s"), *Name);
			return;
		}
		const FVector At = Sum / Count;
		const float Yaw = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f;
		const float Distance = Args.Num() > 2 ? FCString::Atof(*Args[2]) : 250.f;
		const float Height = Args.Num() > 3 ? FCString::Atof(*Args[3]) : 180.f;
		const FVector From = At + FRotator(0.f, Yaw, 0.f).RotateVector(FVector(Distance, 0.f, 0.f)) + FVector(0.f, 0.f, Height);
		if (ACameraActor* Camera = World->SpawnActor<ACameraActor>(From, (At - From).Rotation()))
		{
			Camera->GetCameraComponent()->bConstrainAspectRatio = false;
			Controller->SetViewTarget(Camera);
		}
		UE_LOG(LogAedir, Display, TEXT("[Offscreen] Cam: %d bodies named %s, middle at %s"), Count, *Name, *At.ToCompactString());
	}));

#endif
