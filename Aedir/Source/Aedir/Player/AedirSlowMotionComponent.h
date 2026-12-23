#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Audio/AedirSlowMotionSound.h"
#include "AedirSlowMotionComponent.generated.h"

class UAudioComponent;
class UMaterialInstanceDynamic;
class UPostProcessComponent;
class USoundClass;
class USoundMix;
class USoundWaveProcedural;

// Holding one's breath (N, playing alone only): time eases down to half speed while a ring bends the picture on its way off
// the screen and the colours shift and settle, a clock's ticks fall off in a tower's echo, the breath is drawn in and the
// world's sound goes low and muffled. It wears stamina down and ends by itself when there is none left; leaving plays it
// all back the other way, softer, with the breath let out, or gasped for when it ran out.
UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirSlowMotionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirSlowMotionComponent();

	// N: holds the breath, or lets it go.
	UFUNCTION(BlueprintCallable, Category="Aedir|SlowMotion")
	void Toggle();

	UFUNCTION(BlueprintPure, Category="Aedir|SlowMotion")
	bool IsHolding() const { return bHolding; }

	// How far time has eased down, 0 running as normal, 1 at SlowFactor.
	float GetSlowShare() const { return SlowShare; }

	// How fast time runs while it is held, 1 normal.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion", meta=(ClampMin="0.05", ClampMax="1"))
	float SlowFactor = 0.5f;

	// Real seconds time takes to ease down to SlowFactor, and back up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion")
	float EaseInSeconds = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion")
	float EaseOutSeconds = 0.5f;

	// Stamina worn down each real second it is held, and the least there must be to start holding it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion")
	float StaminaDrainPerSecond = 9.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion")
	float MinStaminaToStart = 10.f;

	// How much the longest physics step is shortened with time as it slows: 1 shortens it by the slow factor, 0 leaves it as
	// at full speed. Left as it is, the physics already steps once a drawn frame, on the frame's shorter slowed time, and a
	// swing moves as at full speed in game time, no more shaken; shortened, a frame's time sits right at the step's length,
	// is stepped once or twice by turns, and swings come out up to a third as fast. The finest step is kept above
	// MinSubstepSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion", meta=(ClampMin="0", ClampMax="1"))
	float SubstepScaleShare = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion")
	float MinSubstepSeconds = 1.f / 960.f;

	// The ring: real seconds it takes from the middle to past the screen's corners, how far it goes (1 the screen's half
	// height), how wide it is and how much it bends the picture (a share of the screen).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen")
	float RingSeconds = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen")
	float RingEndRadius = 1.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen")
	float RingWidth = 0.07f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen")
	float RingStrength = 0.035f;

	// The colour shift: how far the colours are split, how much grey and tint at its height while the ring passes, and
	// what of it stays while the breath is held.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen")
	float PeakColourSplit = 0.004f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen", meta=(ClampMin="0", ClampMax="1"))
	float PeakDesaturate = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen", meta=(ClampMin="0", ClampMax="1"))
	float PeakTint = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen")
	float HeldColourSplit = 0.0015f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen", meta=(ClampMin="0", ClampMax="1"))
	float HeldDesaturate = 0.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen", meta=(ClampMin="0", ClampMax="1"))
	float HeldTint = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen")
	FLinearColor Tint = FLinearColor(0.85f, 0.93f, 1.08f, 1.f);

	// Leaving plays the ring and colours back at this share of their strength.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen", meta=(ClampMin="0", ClampMax="1"))
	float LeaveEffectShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Screen")
	FSoftObjectPath ScreenMaterial = FSoftObjectPath(TEXT("/Game/Aedir/PostProcess/M_AedirSlowMotion.M_AedirSlowMotion"));

	// The world's sound while held: how loud, how high (1 as it is) and how muffled (the highest pitch let through, Hz).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound", meta=(ClampMin="0", ClampMax="1"))
	float WorldVolume = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float WorldPitch = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float WorldLowPassHz = 900.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float SoundVolume = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	FAedirSlowMotionSoundTuning Sound;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	// Only playing alone, with nothing in the way (dead, knocked out, the photo camera), may time be slowed.
	bool CanSlowTime(FString& OutWhyNot) const;
	void Enter();
	void Leave(bool bOutOfBreath, bool bQuiet);
	void PlaySound(bool bFalling, bool bGasp);
	void ApplyTime(float Dilation);
	void RestorePhysicsSteps();
	void UpdateScreen(float RealSeconds);
	void SetWorldMuffled(bool bMuffled);
	void LogMotion(float GameSeconds);

	bool bHolding = false;
	// Whether this component has time slowed right now, and so must hand it back.
	bool bOwnsTime = false;
	float SlowShare = 0.f;
	// The ring and colours' way along, 0 to 1; while leaving it runs back down at LeaveEffectShare.
	float RingShare = 0.f;
	bool bRingLeaving = false;
	float RealSecondsHeld = 0.f;

	// The physics step as the settings had it, given back on leaving; and the step last set here, to notice the settings
	// changing it meanwhile.
	float BaseSubstepSeconds = 0.f;
	float SetSubstepSeconds = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> Screen;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ScreenInstance;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> Audio;

	UPROPERTY(Transient)
	TObjectPtr<USoundWaveProcedural> Wave;

	// Its own sound class, outside the world's, so the muffling of the world leaves the clock and breath clear.
	UPROPERTY(Transient)
	TObjectPtr<USoundClass> OwnClass;

	UPROPERTY(Transient)
	TObjectPtr<USoundMix> Muffle;

	bool bMuffled = false;

	// The motion log: the right hand and what it holds, their last places and speeds in game time.
	FVector LastHand = FVector::ZeroVector;
	FVector LastHeld = FVector::ZeroVector;
	FVector LastHandVelocity = FVector::ZeroVector;
	FVector LastHeldVelocity = FVector::ZeroVector;
	int32 MotionFrames = 0;
	float MotionWindowSeconds = 0.f;
	float PeakHandSpeed = 0.f;
	float PeakHeldSpeed = 0.f;
	float PeakHandAccel = 0.f;
	float PeakHeldAccel = 0.f;
	int32 HandReversals = 0;
	int32 HeldReversals = 0;
	int32 WindowFrames = 0;
};
