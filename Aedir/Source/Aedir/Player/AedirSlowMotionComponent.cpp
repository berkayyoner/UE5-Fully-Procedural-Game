#include "Player/AedirSlowMotionComponent.h"

#include "Aedir.h"
#include "Components/AudioComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Items/AedirItemTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "Player/AedirPlayerCharacter.h"
#include "Sound/AudioSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWaveProcedural.h"

static TAutoConsoleVariable<int32> CVarAedirSlowMoLog(TEXT("aedir.SlowMoLog"), 0,
	TEXT("1: logs holding the breath (time, stamina, the ring) every tenth of a second and the right hand's and held weapon's motion each half second; 2: every frame, and saves the sounds made to Saved/SlowMotion; 3: the motion every frame too."));

static TAutoConsoleVariable<float> CVarAedirSlowMoSubsteps(TEXT("aedir.SlowMoSubsteps"), -1.f,
	TEXT("Below 0: SubstepScaleShare as set; 0 to 1: used instead, to compare the physics stepped finer in slow motion with it stepped as at full speed."));

static TAutoConsoleVariable<float> CVarAedirSlowMoRingAt(TEXT("aedir.SlowMoRingAt"), -1.f,
	TEXT("Below 0: the screen effect follows holding the breath; 0 to 1: it is held at that point of entering, for still pictures of it."));

UAedirSlowMotionComponent::UAedirSlowMotionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UAedirSlowMotionComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}
	// The screen effect: an unbound post-process on the owner, left off until the breath is held.
	Screen = NewObject<UPostProcessComponent>(Owner, TEXT("SlowMotionScreen"));
	Screen->bUnbound = true;
	Screen->Priority = 10.f;
	Screen->BlendWeight = 1.f;
	Screen->bEnabled = false;
	if (UMaterialInterface* Material = Cast<UMaterialInterface>(ScreenMaterial.TryLoad()))
	{
		ScreenInstance = UMaterialInstanceDynamic::Create(Material, this);
		Screen->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, ScreenInstance));
	}
	else
	{
		UE_LOG(LogAedir, Warning, TEXT("[SlowMo] the screen material %s is missing"), *ScreenMaterial.ToString());
	}
	Screen->RegisterComponent();

	Wave = NewObject<USoundWaveProcedural>(this);
	Wave->SetSampleRate(FMath::Clamp(Sound.SampleRate, 8000, 48000));
	Wave->NumChannels = 1;
	Wave->Duration = INDEFINITELY_LOOPING_DURATION;
	Wave->SoundGroup = SOUNDGROUP_Default;
	Wave->bLooping = false;
	OwnClass = NewObject<USoundClass>(this, TEXT("SlowMotionClass"));
	Wave->SoundClassObject = OwnClass;
	Audio = NewObject<UAudioComponent>(Owner, TEXT("SlowMotionAudio"));
	Audio->bAutoActivate = false;
	Audio->bAllowSpatialization = false;
	Audio->bIsUISound = true;
	Audio->SetSound(Wave);
	Audio->RegisterComponent();

	// The world's sound, low and muffled: everything under the default sound class, which the game's sounds all are.
	if (USoundClass* WorldClass = Cast<USoundClass>(GetDefault<UAudioSettings>()->DefaultSoundClassName.TryLoad()))
	{
		Muffle = NewObject<USoundMix>(this, TEXT("SlowMotionMuffle"));
		FSoundClassAdjuster Adjuster;
		Adjuster.SoundClassObject = WorldClass;
		Adjuster.VolumeAdjuster = WorldVolume;
		Adjuster.PitchAdjuster = WorldPitch;
		Adjuster.LowPassFilterFrequency = WorldLowPassHz;
		Adjuster.bApplyToChildren = true;
		Muffle->SoundClassEffects.Add(Adjuster);
		Muffle->FadeInTime = EaseInSeconds;
		Muffle->FadeOutTime = EaseOutSeconds;
		Muffle->Duration = -1.f;
	}
}

void UAedirSlowMotionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bOwnsTime && GetWorld())
	{
		UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
	}
	bOwnsTime = false;
	RestorePhysicsSteps();
	SetWorldMuffled(false);
	Super::EndPlay(EndPlayReason);
}

bool UAedirSlowMotionComponent::CanSlowTime(FString& OutWhyNot) const
{
	const UWorld* World = GetWorld();
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(GetOwner());
	if (!World || !Player)
	{
		OutWhyNot = TEXT("no player");
		return false;
	}
	// With others in the world time would slow for them too.
	if (World->GetNetMode() != NM_Standalone || World->GetNumPlayerControllers() > 1)
	{
		OutWhyNot = TEXT("not playing alone");
		return false;
	}
	if (!Player->IsLocallyControlled())
	{
		OutWhyNot = TEXT("not this player's body");
		return false;
	}
	if (Player->IsPhotoCamera())
	{
		OutWhyNot = TEXT("the photo camera holds time");
		return false;
	}
	if (const UAedirStatsComponent* Stats = Player->Stats)
	{
		if (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut())
		{
			OutWhyNot = TEXT("dead or out");
			return false;
		}
	}
	return true;
}

void UAedirSlowMotionComponent::Toggle()
{
	if (bHolding)
	{
		Leave(false, false);
		return;
	}
	FString WhyNot;
	if (!CanSlowTime(WhyNot))
	{
		UE_LOG(LogAedir, Display, TEXT("[SlowMo] N ignored: %s"), *WhyNot);
		return;
	}
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(GetOwner());
	if (Player && Player->Stats && Player->Stats->GetStamina() < MinStaminaToStart)
	{
		UE_LOG(LogAedir, Display, TEXT("[SlowMo] N ignored: stamina %.1f is below %.1f"), Player->Stats->GetStamina(), MinStaminaToStart);
		return;
	}
	Enter();
}

void UAedirSlowMotionComponent::Enter()
{
	bHolding = true;
	bRingLeaving = false;
	RealSecondsHeld = 0.f;
	// The physics step the settings have now is the one given back.
	if (!bOwnsTime)
	{
		BaseSubstepSeconds = UPhysicsSettings::Get()->MaxSubstepDeltaTime;
		SetSubstepSeconds = BaseSubstepSeconds;
	}
	bOwnsTime = true;
	PlaySound(true, false);
	SetWorldMuffled(true);
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(GetOwner());
	UE_LOG(LogAedir, Display, TEXT("[SlowMo] breath held: time eases to %.2f over %.2f s, stamina %.1f, physics step %.5f s"), SlowFactor, EaseInSeconds,
		Player && Player->Stats ? Player->Stats->GetStamina() : -1.f, BaseSubstepSeconds);
}

void UAedirSlowMotionComponent::Leave(bool bOutOfBreath, bool bQuiet)
{
	if (!bHolding)
	{
		return;
	}
	bHolding = false;
	bRingLeaving = true;
	if (!bQuiet)
	{
		PlaySound(false, bOutOfBreath);
	}
	SetWorldMuffled(false);
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(GetOwner());
	UE_LOG(LogAedir, Display, TEXT("[SlowMo] breath let go%s after %.2f real s: stamina %.1f, time eases back over %.2f s"), bOutOfBreath ? TEXT(" (out of stamina, gasping)") : bQuiet ? TEXT(" (quietly)") : TEXT(""),
		RealSecondsHeld, Player && Player->Stats ? Player->Stats->GetStamina() : -1.f, EaseOutSeconds);
}

void UAedirSlowMotionComponent::PlaySound(bool bFalling, bool bGasp)
{
	if (!Wave || !Audio)
	{
		return;
	}
	TArray<int16> Pcm;
	FAedirSlowMotionSoundInfo Info;
	FAedirSlowMotionSoundTuning Used = Sound;
	Used.SampleRate = Wave->GetSampleRateForCurrentPlatform() > 0.f ? FMath::RoundToInt(Wave->GetSampleRateForCurrentPlatform()) : Sound.SampleRate;
	AedirSlowMotionSound::Render(Used, bFalling, bGasp, Pcm, Info);
	// What was still sounding of the last one is cut off: the new one starts at once.
	Wave->ResetAudio();
	Wave->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * sizeof(int16));
	Audio->SetVolumeMultiplier(SoundVolume);
	if (!Audio->IsPlaying())
	{
		Audio->Play();
	}
	const int32 Log = CVarAedirSlowMoLog.GetValueOnGameThread();
	if (Log != 0)
	{
		FString Ticks;
		for (int32 Index = 0; Index < Info.TickSeconds.Num(); ++Index)
		{
			Ticks += FString::Printf(TEXT(" %.3f s x%.2f;"), Info.TickSeconds[Index], Info.TickPitches[Index]);
		}
		UE_LOG(LogAedir, Display, TEXT("[SlowMo] sound %s: %.2f s, peak %.2f, rms %.3f, ticks:%s"), bFalling ? TEXT("breath in, ticks falling") : bGasp ? TEXT("gasp, ticks rising") : TEXT("breath out, ticks rising"),
			Info.Seconds, Info.Peak, Info.Rms, *Ticks);
		if (Log > 1)
		{
			const FString Path = FPaths::ProjectSavedDir() / TEXT("SlowMotion") / (bFalling ? TEXT("Enter.wav") : bGasp ? TEXT("LeaveGasp.wav") : TEXT("Leave.wav"));
			AedirSlowMotionSound::SaveWav(Path, Pcm, Used.SampleRate);
		}
	}
}

void UAedirSlowMotionComponent::SetWorldMuffled(bool bOn)
{
	if (!Muffle || bOn == bMuffled || !GetWorld())
	{
		return;
	}
	bMuffled = bOn;
	if (bOn)
	{
		UGameplayStatics::PushSoundMixModifier(this, Muffle);
	}
	else
	{
		UGameplayStatics::PopSoundMixModifier(this, Muffle);
	}
}

void UAedirSlowMotionComponent::ApplyTime(float Dilation)
{
	UGameplayStatics::SetGlobalTimeDilation(this, Dilation);
	UPhysicsSettings* Physics = UPhysicsSettings::Get();
	// The settings changed the step meanwhile: that is the one to give back.
	if (!FMath::IsNearlyEqual(Physics->MaxSubstepDeltaTime, SetSubstepSeconds, 1e-6f))
	{
		BaseSubstepSeconds = Physics->MaxSubstepDeltaTime;
	}
	// The longest step, shortened with time by the share asked (none by default, see SubstepScaleShare).
	const float Asked = CVarAedirSlowMoSubsteps.GetValueOnGameThread();
	const float Share = FMath::Lerp(1.f, Dilation, FMath::Clamp(Asked >= 0.f ? Asked : SubstepScaleShare, 0.f, 1.f));
	SetSubstepSeconds = FMath::Max(BaseSubstepSeconds * Share, FMath::Min(MinSubstepSeconds, BaseSubstepSeconds));
	Physics->MaxSubstepDeltaTime = SetSubstepSeconds;
}

void UAedirSlowMotionComponent::RestorePhysicsSteps()
{
	if (BaseSubstepSeconds > 0.f)
	{
		UPhysicsSettings* Physics = UPhysicsSettings::Get();
		if (FMath::IsNearlyEqual(Physics->MaxSubstepDeltaTime, SetSubstepSeconds, 1e-6f))
		{
			Physics->MaxSubstepDeltaTime = BaseSubstepSeconds;
		}
		BaseSubstepSeconds = 0.f;
		SetSubstepSeconds = 0.f;
	}
}

void UAedirSlowMotionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// Everything here runs in real seconds: time itself is what is slowed.
	const float Real = FMath::Min(static_cast<float>(FApp::GetDeltaTime()), 0.1f);
	AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(GetOwner());
	UAedirStatsComponent* Stats = Player ? Player->Stats.Get() : nullptr;
	FString WhyNot;
	const bool bAllowed = CanSlowTime(WhyNot);
	if (bHolding && !bAllowed)
	{
		// Death, a knockout or another player joining ends it quietly; the photo camera only pauses it.
		if (!(Player && Player->IsPhotoCamera()))
		{
			Leave(false, true);
		}
	}
	if (bHolding && bAllowed)
	{
		RealSecondsHeld += Real;
		const float Drain = StaminaDrainPerSecond * Real;
		if (Stats && Drain > 0.f && !Stats->ConsumeStaminaEffort(Drain, true))
		{
			Stats->SetStamina(0.f);
			Leave(true, false);
		}
	}

	const float Target = bHolding ? 1.f : 0.f;
	const float Seconds = FMath::Max(bHolding ? EaseInSeconds : EaseOutSeconds, 0.01f);
	SlowShare = FMath::FInterpConstantTo(SlowShare, Target, Real, 1.f / Seconds);
	const float Dilation = FMath::Lerp(1.f, SlowFactor, FMath::SmoothStep(0.f, 1.f, SlowShare));
	if (bOwnsTime)
	{
		// The photo camera and dying set time themselves; it is left to them meanwhile.
		const bool bOthersHoldTime = Player && (Player->IsPhotoCamera() || (Stats && (Stats->IsDead() || Stats->IsDying())));
		if (!bOthersHoldTime)
		{
			ApplyTime(Dilation);
		}
		if (!bHolding && SlowShare <= 0.f)
		{
			if (!bOthersHoldTime)
			{
				UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
			}
			RestorePhysicsSteps();
			bOwnsTime = false;
		}
	}

	UpdateScreen(Real);

	const int32 Log = CVarAedirSlowMoLog.GetValueOnGameThread();
	if (Log != 0)
	{
		LogMotion(DeltaTime);
		static double NextLog = 0.0;
		const double Now = FPlatformTime::Seconds();
		if ((bOwnsTime || RingShare > 0.f) && (Log > 1 || Now >= NextLog))
		{
			NextLog = Now + 0.1;
			UE_LOG(LogAedir, Display, TEXT("[SlowMo] real dt %.4f game dt %.4f | holding %d share %.3f dilation %.3f (world %.3f) | stamina %.1f | ring %.3f%s | physics step %.5f s"),
				Real, DeltaTime, bHolding ? 1 : 0, SlowShare, Dilation, GetWorld()->GetWorldSettings()->TimeDilation, Stats ? Stats->GetStamina() : -1.f, RingShare, bRingLeaving ? TEXT(" back") : TEXT(""),
				UPhysicsSettings::Get()->MaxSubstepDeltaTime);
		}
	}
}

void UAedirSlowMotionComponent::UpdateScreen(float RealSeconds)
{
	if (!Screen)
	{
		return;
	}
	// The ring runs out from the middle on entering and back in on leaving, in RingSeconds either way.
	const float Speed = 1.f / FMath::Max(RingSeconds, 0.01f);
	RingShare = FMath::FInterpConstantTo(RingShare, bHolding ? 1.f : 0.f, RealSeconds, Speed);
	const float Pinned = CVarAedirSlowMoRingAt.GetValueOnGameThread();
	const bool bOn = RingShare > 0.f || Pinned >= 0.f;
	Screen->bEnabled = bOn && ScreenInstance != nullptr;
	if (!bOn || !ScreenInstance)
	{
		return;
	}
	const float P = Pinned >= 0.f ? FMath::Min(Pinned, 1.f) : RingShare;
	const float Soft = bRingLeaving && Pinned < 0.f ? LeaveEffectShare : 1.f;
	// The ring is strongest near the middle and fades as it leaves the screen; the colours shift most while it passes and
	// settle to what stays while the breath is held.
	const float RingFade = FMath::SmoothStep(0.f, 0.06f, P) * (1.f - FMath::SmoothStep(0.7f, 1.f, P));
	const float Bell = FMath::Sin(UE_PI * FMath::Clamp(P, 0.f, 1.f));
	const float Held = FMath::SmoothStep(0.25f, 1.f, P);
	ScreenInstance->SetScalarParameterValue(TEXT("RingRadius"), P * RingEndRadius);
	ScreenInstance->SetScalarParameterValue(TEXT("RingWidth"), RingWidth);
	ScreenInstance->SetScalarParameterValue(TEXT("RingStrength"), RingStrength * RingFade * Soft);
	ScreenInstance->SetScalarParameterValue(TEXT("ColourSplit"), PeakColourSplit * Bell * Soft + HeldColourSplit * Held);
	ScreenInstance->SetScalarParameterValue(TEXT("Desaturate"), PeakDesaturate * Bell * Soft + HeldDesaturate * Held);
	ScreenInstance->SetScalarParameterValue(TEXT("TintAmount"), PeakTint * Bell * Soft + HeldTint * Held);
	ScreenInstance->SetVectorParameterValue(TEXT("Tint"), Tint);
}

void UAedirSlowMotionComponent::LogMotion(float GameSeconds)
{
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(GetOwner());
	const USkeletalMeshComponent* Body = Player ? Player->GetMesh() : nullptr;
	if (!Body || GameSeconds <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	const AAedirItemActor* Held = Player->Interaction ? Player->Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
	const FVector Hand = Body->GetBoneLocation(TEXT("hand_r"));
	// The far end of what the hand holds moves fastest and shows a shake best.
	const FVector HeldAt = Held ? Held->GetActorLocation() + Held->GetActorForwardVector() * 60.f : Hand;
	if (MotionFrames > 0)
	{
		const FVector HandVelocity = (Hand - LastHand) / GameSeconds;
		const FVector HeldVelocity = (HeldAt - LastHeld) / GameSeconds;
		if (MotionFrames > 1)
		{
			// A shake: the speed's way turning back on itself between frames while the part moves at some speed, and the
			// change of speed in a frame, in game time (a swing in slow motion is the same swing, so the same numbers).
			PeakHandAccel = FMath::Max(PeakHandAccel, static_cast<float>((HandVelocity - LastHandVelocity).Size()) / GameSeconds);
			PeakHeldAccel = FMath::Max(PeakHeldAccel, static_cast<float>((HeldVelocity - LastHeldVelocity).Size()) / GameSeconds);
			HandReversals += HandVelocity.Size() > 30.f && LastHandVelocity.Size() > 30.f && (HandVelocity | LastHandVelocity) < 0.f ? 1 : 0;
			HeldReversals += HeldVelocity.Size() > 30.f && LastHeldVelocity.Size() > 30.f && (HeldVelocity | LastHeldVelocity) < 0.f ? 1 : 0;
		}
		UE_CLOG(CVarAedirSlowMoLog.GetValueOnGameThread() > 2, LogAedir, Display, TEXT("[SlowMoFrame] game %.4f dt %.4f dilation %.3f hand %.0f cm/s change %.0f | held tip %.0f cm/s change %.0f | at %.2f %.2f %.2f tip %.2f %.2f %.2f"),
			GetWorld()->GetTimeSeconds(), GameSeconds, GetWorld()->GetWorldSettings()->TimeDilation, HandVelocity.Size(), (HandVelocity - LastHandVelocity).Size() / GameSeconds, HeldVelocity.Size(),
			(HeldVelocity - LastHeldVelocity).Size() / GameSeconds, Hand.X, Hand.Y, Hand.Z, HeldAt.X, HeldAt.Y, HeldAt.Z);
		PeakHandSpeed = FMath::Max(PeakHandSpeed, static_cast<float>(HandVelocity.Size()));
		PeakHeldSpeed = FMath::Max(PeakHeldSpeed, static_cast<float>(HeldVelocity.Size()));
		LastHandVelocity = HandVelocity;
		LastHeldVelocity = HeldVelocity;
	}
	LastHand = Hand;
	LastHeld = HeldAt;
	++MotionFrames;
	++WindowFrames;
	MotionWindowSeconds += FMath::Min(static_cast<float>(FApp::GetDeltaTime()), 0.1f);
	if (MotionWindowSeconds >= 0.5f)
	{
		UE_LOG(LogAedir, Display, TEXT("[SlowMoMotion] dilation %.3f, %d frames: hand fastest %.0f cm/s, sharpest change %.0f cm/s2, turned back %d | held tip fastest %.0f cm/s, sharpest change %.0f cm/s2, turned back %d"),
			GetWorld()->GetWorldSettings()->TimeDilation, WindowFrames, PeakHandSpeed, PeakHandAccel, HandReversals, PeakHeldSpeed, PeakHeldAccel, HeldReversals);
		MotionWindowSeconds = 0.f;
		WindowFrames = 0;
		PeakHandSpeed = PeakHeldSpeed = PeakHandAccel = PeakHeldAccel = 0.f;
		HandReversals = HeldReversals = 0;
	}
}
