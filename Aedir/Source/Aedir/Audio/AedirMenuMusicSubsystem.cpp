#include "Audio/AedirMenuMusicSubsystem.h"

#include "Aedir.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Game/AedirMenuGameMode.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirMenuMusicLog(TEXT("aedir.MenuMusicLog"), 0, TEXT("Log each pass of the title screen's music (1)."));
}

bool UAedirMenuMusicSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer && Super::ShouldCreateSubsystem(Outer);
}

void UAedirMenuMusicSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	// Only the title screen's world has it.
	bPlaying = Cast<AAedirMenuGameMode>(InWorld.GetAuthGameMode()) != nullptr && Music.LoadSynchronous() != nullptr;
	BeginClock = GetClock();
}

double UAedirMenuMusicSubsystem::GetClock() const
{
	const FAudioDevice* Device = GetWorld() ? GetWorld()->GetAudioDeviceRaw() : nullptr;
	return Device ? Device->GetAudioClock() : FPlatformTime::Seconds();
}

void UAedirMenuMusicSubsystem::StartPass()
{
	USoundBase* Sound = Music.Get();
	UAudioComponent* Pass = Sound ? UGameplayStatics::CreateSound2D(GetWorld(), Sound, Volume, 1.f, 0.f, nullptr, false, true) : nullptr;
	if (!Pass)
	{
		bPlaying = false;
		return;
	}
	// The last pass's tail plays on under this one; older ones have ended and destroyed themselves.
	Passes.RemoveAll([](const TObjectPtr<UAudioComponent>& Old) { return !IsValid(Old) || !Old->IsPlaying(); });
	Passes.Add(Pass);
	Pass->Play();
	PassStartClock = GetClock();
	++PassCount;
	UE_CLOG(CVarAedirMenuMusicLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[MenuMusic] pass %d of %s starts at %.3f, %d still sounding"),
		PassCount, *Sound->GetName(), PassStartClock, Passes.Num());
}

void UAedirMenuMusicSubsystem::Tick(float DeltaTime)
{
	if (!bPlaying)
	{
		return;
	}
	const double Clock = GetClock();
	if (PassStartClock < 0.0 ? Clock - BeginClock >= StartDelaySeconds : Clock - PassStartClock >= LoopSeconds)
	{
		StartPass();
	}
}

TStatId UAedirMenuMusicSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirMenuMusicSubsystem, STATGROUP_Tickables);
}

void UAedirMenuMusicSubsystem::Deinitialize()
{
	for (UAudioComponent* Pass : Passes)
	{
		if (IsValid(Pass))
		{
			Pass->Stop();
		}
	}
	Passes.Reset();
	bPlaying = false;
	Super::Deinitialize();
}
