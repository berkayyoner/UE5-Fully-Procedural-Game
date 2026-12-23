#include "Audio/AedirUISoundSubsystem.h"

#include "Aedir.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirCreatureTypes.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirItemActor.h"
#include "Kismet/GameplayStatics.h"
#include "Settings/AedirSettingsSubsystem.h"
#include "Sound/SoundBase.h"
#include "UI/AedirJournalSubsystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirUiSoundLog(TEXT("aedir.UiSoundLog"), 0, TEXT("Log every menu, item and event sound played (1)."));

	// A skill that rises more than this at once was set (a race chosen, a game loaded), not learned: it is not heard.
	constexpr int32 UISoundSkillJumpPoints = 5;

	UWorld* UISoundWorld(const UObject* WorldContext)
	{
		UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		if (!World && GEngine && GEngine->GameViewport)
		{
			World = GEngine->GameViewport->GetWorld();
		}
		return World;
	}
}

void UAedirUISoundSubsystem::Play(const UObject* WorldContext, EAedirUISound Sound, float VolumeScale)
{
	UWorld* World = UISoundWorld(WorldContext);
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	if (UAedirUISoundSubsystem* Sounds = World->GetSubsystem<UAedirUISoundSubsystem>())
	{
		Sounds->PlayNow(Sound, VolumeScale, TEXT(""));
	}
}

void UAedirUISoundSubsystem::PlayItem(const AAedirCreature* Creature, const AAedirItemActor* Item, bool bPickUp, float VolumeScale)
{
	if (!Creature || !Item || !Creature->IsPlayerControlled() || !Creature->IsLocallyControlled())
	{
		return;
	}
	UWorld* World = Creature->GetWorld();
	if (UAedirUISoundSubsystem* Sounds = World ? World->GetSubsystem<UAedirUISoundSubsystem>() : nullptr)
	{
		const EAedirItemSoundKind Kind = UAedirUISoundTable::GetItemKind(Item);
		Sounds->PlayNow(UAedirUISoundTable::GetItemSound(Kind, bPickUp), VolumeScale, *Item->GetName());
	}
}

bool UAedirUISoundSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UAedirUISoundSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirUISoundSubsystem, STATGROUP_Tickables);
}

void UAedirUISoundSubsystem::Tick(float DeltaTime)
{
	WatchPlayer();
}

void UAedirUISoundSubsystem::PlayNow(EAedirUISound Sound, float VolumeScale, const TCHAR* Why)
{
	const int32 Index = static_cast<int32>(Sound);
	if (Index < 0 || Index >= static_cast<int32>(EAedirUISound::Count))
	{
		return;
	}
	const UAedirUISoundTable& Table = UAedirUISoundTable::Get();
	const FAedirUISoundEntry* Entry = Table.Find(Sound);
	if (!Entry)
	{
		return;
	}

	// The same sound asked for again at once (a held key, two calls for one press) is heard once. Real time, so a paused
	// or slowed game makes no difference.
	const double Now = FPlatformTime::Seconds();
	if (LastPlayed[Index] > 0.0 && Now - LastPlayed[Index] < Entry->MinGapSeconds)
	{
		return;
	}

	if (Entry->Takes.IsEmpty())
	{
		UE_CLOG(CVarAedirUiSoundLog.GetValueOnGameThread() != 0 && !bEmptyLogged[Index], LogAedir, Display, TEXT("[UISound] %s has no recording yet, plays nothing%s%s"),
			UAedirUISoundTable::GetName(Sound), *Why ? TEXT(" for ") : TEXT(""), Why);
		bEmptyLogged[Index] |= CVarAedirUiSoundLog.GetValueOnGameThread() != 0;
		return;
	}

	if (!bLoaded[Index])
	{
		bLoaded[Index] = true;
		for (const TSoftObjectPtr<USoundBase>& Take : Entry->Takes)
		{
			if (USoundBase* Loaded = Take.LoadSynchronous())
			{
				Takes[Index].Add(Loaded);
				AllTakes.Add(Loaded);
			}
			else
			{
				UE_LOG(LogAedir, Warning, TEXT("[UISound] Missing take %s"), *Take.ToString());
			}
		}
		LastTake[Index] = INDEX_NONE;
	}
	const TArray<TObjectPtr<USoundBase>>& Options = Takes[Index];
	if (Options.IsEmpty())
	{
		return;
	}

	// Never the same take twice running, and each a little higher or lower, so repeats do not tire.
	int32 Chosen = FMath::RandRange(0, Options.Num() - 1);
	if (Options.Num() > 1 && Chosen == LastTake[Index])
	{
		Chosen = (Chosen + FMath::RandRange(1, Options.Num() - 1)) % Options.Num();
	}
	LastTake[Index] = Chosen;
	LastPlayed[Index] = Now;

	const float Pitch = FMath::FRandRange(Entry->PitchMinMax.X, Entry->PitchMinMax.Y);
	const float Volume = Entry->Volume * Table.MasterVolume * FMath::Max(VolumeScale, 0.f) * UAedirSettingsSubsystem::GetValues().EffectsVolume;
	USoundBase* SoundAsset = Options[Chosen];
	UE_CLOG(CVarAedirUiSoundLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[UISound] %s take %d volume %.2f pitch %.3f -> %s%s%s"),
		UAedirUISoundTable::GetName(Sound), Chosen, Volume, Pitch, *SoundAsset->GetName(), *Why ? TEXT(" for ") : TEXT(""), Why);
	UGameplayStatics::PlaySound2D(GetWorld(), SoundAsset, Volume, Pitch, 0.f, nullptr, nullptr, true);
}

void UAedirUISoundSubsystem::WatchPlayer()
{
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const AAedirCreature* Creature = Controller && Controller->IsLocalController() ? Cast<AAedirCreature>(Controller->GetPawn()) : nullptr;
	const UAedirStatsComponent* Stats = Creature ? Creature->Stats.Get() : nullptr;
	if (!Stats || Stats->IsDead())
	{
		WatchedCreature.Reset();
		return;
	}

	const int32 SkillCount = static_cast<int32>(EAedirSkill::Count);
	const int32 Level = UAedirJournalSubsystem::GetCharacterLevel(Stats);
	const bool bNewCreature = WatchedCreature.Get() != Creature || SeenSkillFloors.Num() != SkillCount;
	if (bNewCreature)
	{
		WatchedCreature = Creature;
		SeenSkillFloors.SetNum(SkillCount);
		for (int32 Skill = 0; Skill < SkillCount; ++Skill)
		{
			SeenSkillFloors[Skill] = FMath::FloorToInt(Stats->GetSkill(static_cast<EAedirSkill>(Skill)));
		}
		SeenLevel = Level;
		bStaminaSpent = false;
		return;
	}

	// A skill learned a whole point higher is heard; a new level is heard instead of it.
	bool bSkillRose = false;
	bool bSkillSet = false;
	for (int32 Skill = 0; Skill < SkillCount; ++Skill)
	{
		const int32 Floor = FMath::FloorToInt(Stats->GetSkill(static_cast<EAedirSkill>(Skill)));
		const int32 Rise = Floor - SeenSkillFloors[Skill];
		bSkillRose |= Rise > 0 && Rise <= UISoundSkillJumpPoints;
		bSkillSet |= Rise > UISoundSkillJumpPoints || Rise < 0;
		SeenSkillFloors[Skill] = Floor;
	}
	if (Level > SeenLevel && !bSkillSet)
	{
		PlayNow(EAedirUISound::LevelUp, 1.f, TEXT("a new level"));
	}
	else if (bSkillRose)
	{
		PlayNow(EAedirUISound::SkillUp, 1.f, TEXT("a skill risen"));
	}
	SeenLevel = Level;

	// Stamina all spent is heard once, and again only after it has come well back.
	const UAedirUISoundTable& Table = UAedirUISoundTable::Get();
	const float Share = Stats->GetStaminaFraction();
	if (!bStaminaSpent && Share <= Table.OutOfStaminaShareMinMax.X)
	{
		bStaminaSpent = true;
		PlayNow(EAedirUISound::OutOfStamina, 1.f, TEXT("stamina spent"));
	}
	else if (bStaminaSpent && Share >= Table.OutOfStaminaShareMinMax.Y)
	{
		bStaminaSpent = false;
	}
}
