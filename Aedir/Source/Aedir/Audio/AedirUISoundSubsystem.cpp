#include "Audio/AedirUISoundSubsystem.h"

#include "Aedir.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirCreatureTypes.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/StreamableManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirItemActor.h"
#include "Kismet/GameplayStatics.h"
#include "Settings/AedirSettingsSubsystem.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundSubmix.h"
#include "UI/AedirJournalSubsystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirUiSoundLog(TEXT("aedir.UiSoundLog"), 0, TEXT("Log every menu, item and event sound played (1)."));
	TAutoConsoleVariable<float> CVarAedirUiHoverFade(TEXT("aedir.UiHoverFade"), -1.f, TEXT("How long a new menu hover takes to fade the last one out (s), to try it; under 0 the table's own FadeLastSeconds."));

	// The game's whole output (the main submix) recorded to a WAV, to measure the mix: "aedir.RecordMix 1" starts,
	// "aedir.RecordMix 0 <name>" stops and writes Saved/BouncedWavFiles/<name>.wav. Only with an audio device (no -nosound).
	FAutoConsoleCommandWithWorldAndArgs AedirRecordMixCommand(TEXT("aedir.RecordMix"),
		TEXT("Record the game's whole sound output: 1 starts, 0 <name> stops and writes Saved/BouncedWavFiles/<name>.wav."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FAudioDevice* Device = World ? World->GetAudioDeviceRaw() : nullptr;
			if (!Device || Args.IsEmpty())
			{
				UE_LOG(LogAedir, Display, TEXT("[MixRecord] no audio device or no argument"));
				return;
			}
			USoundSubmix& Main = Device->GetMainSubmixObject();
			if (Args[0] == TEXT("1"))
			{
				Main.StartRecordingOutput(Device, 600.f);
				UE_LOG(LogAedir, Display, TEXT("[MixRecord] started at %.3f"), Device->GetAudioClock());
				return;
			}
			const FString Name = Args.IsValidIndex(1) ? Args[1] : TEXT("AedirMix");
			Main.StopRecordingOutput(Device, EAudioRecordingExportType::WavFile, Name, FPaths::ProjectSavedDir() / TEXT("BouncedWavFiles"));
			UE_LOG(LogAedir, Display, TEXT("[MixRecord] stopped at %.3f -> %s.wav"), Device->GetAudioClock(), *Name);
		}));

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

void UAedirUISoundSubsystem::PlayWear(const AAedirCreature* Creature, const AAedirItemActor* Item)
{
	PlayWornChange(Creature, Item, true);
}

void UAedirUISoundSubsystem::PlayTakeOff(const AAedirCreature* Creature, const AAedirItemActor* Item)
{
	PlayWornChange(Creature, Item, false);
}

void UAedirUISoundSubsystem::PlayWornChange(const AAedirCreature* Creature, const AAedirItemActor* Item, bool bPutOn)
{
	if (!Creature || !Item || !Creature->IsPlayerControlled() || !Creature->IsLocallyControlled())
	{
		return;
	}
	UWorld* World = Creature->GetWorld();
	UAedirUISoundSubsystem* Sounds = World ? World->GetSubsystem<UAedirUISoundSubsystem>() : nullptr;
	if (!Sounds)
	{
		return;
	}
	// Worn on the feet: shoes or boots. Cloth or leather: clothing. Mail and plate keep the sound of being taken up or
	// put down.
	const EAedirItemSoundKind Kind = UAedirUISoundTable::GetItemKind(Item);
	if (Item->ArmorAttachBone.ToString().StartsWith(TEXT("foot")))
	{
		Sounds->PlayNow(bPutOn ? EAedirUISound::WearShoes : EAedirUISound::TakeOffShoes, 1.f, *Item->GetName());
	}
	else if (Kind == EAedirItemSoundKind::Clothing || Kind == EAedirItemSoundKind::LightArmour)
	{
		Sounds->PlayNow(bPutOn ? EAedirUISound::WearClothing : EAedirUISound::TakeOffClothing, 1.f, *Item->GetName());
	}
	else
	{
		Sounds->PlayNow(UAedirUISoundTable::GetItemSound(Kind, bPutOn), 1.f, *Item->GetName());
	}
}

void UAedirUISoundSubsystem::PlayRelease(const AAedirCreature* Creature, const AAedirItemActor* Item)
{
	if (!Creature || !Item || !Creature->IsPlayerControlled() || !Creature->IsLocallyControlled())
	{
		return;
	}
	UWorld* World = Creature->GetWorld();
	if (UAedirUISoundSubsystem* Sounds = World ? World->GetSubsystem<UAedirUISoundSubsystem>() : nullptr)
	{
		Sounds->PlayNow(EAedirUISound::ItemRelease, 1.f, *Item->GetName());
	}
}

bool UAedirUISoundSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void UAedirUISoundSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const UAedirUISoundTable& Table = UAedirUISoundTable::Get();
	TArray<FSoftObjectPath> Paths;
	for (int32 Index = 0; Index < static_cast<int32>(EAedirUISound::Count); ++Index)
	{
		if (const FAedirUISoundEntry* Entry = Table.Find(static_cast<EAedirUISound>(Index)))
		{
			for (const TSoftObjectPtr<USoundBase>& Take : Entry->Takes)
			{
				if (!Take.IsNull())
				{
					Paths.AddUnique(Take.ToSoftObjectPath());
				}
			}
		}
	}
	if (!Paths.IsEmpty())
	{
		TakesPreload = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths));
	}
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
	const float Jitter = Entry->VolumeJitterDb > 0.f ? FMath::Pow(10.f, FMath::FRandRange(-Entry->VolumeJitterDb, Entry->VolumeJitterDb) / 20.f) : 1.f;
	const float Volume = Jitter * Entry->Volume * Table.GetGroupGain(Sound) * Table.MasterVolume * FMath::Max(VolumeScale, 0.f) * UAedirSettingsSubsystem::GetValues().EffectsVolume;
	USoundBase* SoundAsset = Options[Chosen];
	// Logged on the sound engine's own clock, the one the mix recording (aedir.RecordMix) runs on.
	const FAudioDevice* Device = GetWorld()->GetAudioDeviceRaw();
	const double AudioClock = Device ? Device->GetAudioClock() : Now;
	UE_CLOG(CVarAedirUiSoundLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[UISound] %.3f %s take %d volume %.2f pitch %.3f -> %s%s%s"),
		AudioClock, UAedirUISoundTable::GetName(Sound), Chosen, Volume, Pitch, *SoundAsset->GetName(), *Why ? TEXT(" for ") : TEXT(""), Why);
	const float HoverFade = CVarAedirUiHoverFade.GetValueOnGameThread();
	const float FadeLast = Sound == EAedirUISound::MenuHover && HoverFade >= 0.f ? HoverFade : Entry->FadeLastSeconds;
	if (FadeLast <= 0.f)
	{
		UGameplayStatics::PlaySound2D(GetWorld(), SoundAsset, Volume, Pitch, 0.f, nullptr, nullptr, true);
		return;
	}
	if (UAudioComponent* Last = LastVoice[Index].Get(); Last && Last->IsPlaying())
	{
		Last->FadeOut(FadeLast, 0.f);
	}
	LastVoice[Index] = UGameplayStatics::SpawnSound2D(GetWorld(), SoundAsset, Volume, Pitch);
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
