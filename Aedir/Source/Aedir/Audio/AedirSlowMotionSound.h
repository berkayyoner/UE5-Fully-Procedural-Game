#pragma once

#include "CoreMinimal.h"
#include "AedirSlowMotionSound.generated.h"

// How the sounds of holding one's breath are made: a clock whose ticks fall off farther apart and lower as time slows (and
// come back up as it returns), ringing in a large old clock tower, with the breath drawn in, let out, or gasped for.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirSlowMotionSoundTuning
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound", meta=(ClampMin="8000", ClampMax="48000"))
	int32 SampleRate = 32000;

	// The clock: how many ticks are heard as time falls off (or comes back), the gap between them from the first, at full
	// speed, to the last, slowed, in seconds, and their pitch from the last to the first (1 as made).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound", meta=(ClampMin="1", ClampMax="16"))
	int32 TickCount = 6;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	FVector2D TickGapSecondsMinMax = FVector2D(0.085f, 0.42f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	FVector2D TickPitchMinMax = FVector2D(0.5f, 1.f);

	// How loud the first and the last ticks are, 0 to 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	FVector2D TickVolumeMinMax = FVector2D(0.55f, 0.8f);

	// One tick: a hard high click on a lower ring of the clock's body, each fading out in these seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float TickClickHz = 2600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float TickBodyHz = 820.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float TickClickSeconds = 0.009f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float TickBodySeconds = 0.035f;

	// Every other tick is a tock, this much lower.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float TockPitchShare = 0.86f;

	// The tower: how much of the ticks is their echo, how long it rings (seconds to fall silent), how large the room is
	// (1 a hall, 2 a tall tower), how much the stone dulls each echo (0 bright, 1 dull) and the wait before the first one.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound", meta=(ClampMin="0", ClampMax="1"))
	float ReverbMix = 0.32f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float ReverbSeconds = 2.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float ReverbRoomScale = 1.7f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound", meta=(ClampMin="0", ClampMax="0.95"))
	float ReverbDamping = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float ReverbPreDelaySeconds = 0.035f;

	// The breath: how long it is drawn in, let out, and gasped for (the gasp's sharp draw, then its heavy letting out), and
	// how loud, 0 to 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float BreathInSeconds = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float BreathOutSeconds = 0.85f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float GaspInSeconds = 0.24f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float GaspOutSeconds = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float BreathVolume = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float GaspVolume = 0.8f;

	// Where the air rings in the mouth and throat, Hz: drawn in it is higher and thinner, let out lower and fuller.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	FVector2D BreathInFormantsHz = FVector2D(1500.f, 3100.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	FVector2D BreathOutFormantsHz = FVector2D(750.f, 1650.f);

	// A gasp has some voice in it: the throat's pitch in Hz and how much of it is heard, 0 to 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound")
	float GaspVoiceHz = 170.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound", meta=(ClampMin="0", ClampMax="1"))
	float GaspVoiceShare = 0.22f;

	// Leaving is played back softer than entering: the ticks at this share of their loudness.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|SlowMotion|Sound", meta=(ClampMin="0", ClampMax="1"))
	float LeaveTickVolumeShare = 0.7f;
};

// What one sound of holding the breath holds, for the log.
struct FAedirSlowMotionSoundInfo
{
	TArray<float> TickSeconds;
	TArray<float> TickPitches;
	float Seconds = 0.f;
	float Peak = 0.f;
	float Rms = 0.f;
};

namespace AedirSlowMotionSound
{
	enum class EBreath : uint8 { In, Out, Gasp };

	// Makes the sound of entering (bFalling: the ticks fall off, the breath drawn in) or leaving (the ticks speed back up, the
	// breath let out, or gasped for when bGasp), as 16-bit mono at Tuning.SampleRate.
	void Render(const FAedirSlowMotionSoundTuning& Tuning, bool bFalling, bool bGasp, TArray<int16>& OutPcm, FAedirSlowMotionSoundInfo& OutInfo);

	// Writes 16-bit mono samples to a .wav file, to listen to what was made.
	bool SaveWav(const FString& Path, const TArray<int16>& Pcm, int32 SampleRate);
}
