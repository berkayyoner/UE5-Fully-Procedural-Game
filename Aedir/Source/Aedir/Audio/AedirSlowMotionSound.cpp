#include "Audio/AedirSlowMotionSound.h"

#include "Algo/Reverse.h"
#include "HAL/PlatformTime.h"
#include "Math/RandomStream.h"
#include "Misc/FileHelper.h"

namespace
{
	// A state-variable filter, used for its band-pass: the ring of air in the mouth and throat.
	struct FAedirBand
	{
		float Low = 0.f;
		float Band = 0.f;

		float Step(float In, float Hz, float Q, float SampleRate)
		{
			const float F = 2.f * FMath::Sin(UE_PI * FMath::Clamp(Hz, 20.f, SampleRate * 0.16f) / SampleRate);
			const float Damp = 1.f / FMath::Max(Q, 0.5f);
			Low += F * Band;
			const float High = In - Low - Damp * Band;
			Band += F * High;
			return Band;
		}
	};

	// One echo line of the tower: a comb whose feedback is dulled by the stone each time round.
	struct FAedirComb
	{
		TArray<float> Line;
		int32 At = 0;
		float Feedback = 0.f;
		float Damping = 0.f;
		float Store = 0.f;

		float Step(float In)
		{
			const float Out = Line[At];
			Store = Out * (1.f - Damping) + Store * Damping;
			Line[At] = In + Store * Feedback;
			At = (At + 1) % Line.Num();
			return Out;
		}
	};

	// Smears the echoes out so they are heard as one ring and not as repeats.
	struct FAedirAllPass
	{
		TArray<float> Line;
		int32 At = 0;
		float Gain = 0.7f;

		float Step(float In)
		{
			const float Held = Line[At];
			const float Out = Held - Gain * In;
			Line[At] = In + Gain * Held;
			At = (At + 1) % Line.Num();
			return Out;
		}
	};

	// The ticks' echo in a large stone room, added on top of the dry sound.
	void AddTowerEcho(const FAedirSlowMotionSoundTuning& Tuning, TArray<float>& Samples)
	{
		const float Rate = static_cast<float>(Tuning.SampleRate);
		const float Room = FMath::Max(Tuning.ReverbRoomScale, 0.1f);
		const float Ring = FMath::Max(Tuning.ReverbSeconds, 0.05f);
		static const float CombMs[] = { 29.7f, 37.1f, 41.1f, 43.7f };
		static const float AllPassMs[] = { 5.f, 1.7f };
		FAedirComb Combs[UE_ARRAY_COUNT(CombMs)];
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(CombMs); ++Index)
		{
			const float Seconds = CombMs[Index] * 0.001f * Room;
			Combs[Index].Line.SetNumZeroed(FMath::Max(FMath::RoundToInt(Seconds * Rate), 1));
			// Each time round the echo loses as much as brings it 60 dB down over the ring's seconds.
			Combs[Index].Feedback = FMath::Pow(10.f, -3.f * Seconds / Ring);
			Combs[Index].Damping = FMath::Clamp(Tuning.ReverbDamping, 0.f, 0.95f);
		}
		FAedirAllPass AllPasses[UE_ARRAY_COUNT(AllPassMs)];
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(AllPassMs); ++Index)
		{
			AllPasses[Index].Line.SetNumZeroed(FMath::Max(FMath::RoundToInt(AllPassMs[Index] * 0.001f * Room * Rate), 1));
		}
		const int32 PreDelay = FMath::Max(FMath::RoundToInt(Tuning.ReverbPreDelaySeconds * Rate), 0);
		const float Mix = FMath::Clamp(Tuning.ReverbMix, 0.f, 1.f);
		TArray<float> Wet;
		Wet.SetNumZeroed(Samples.Num());
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			const float In = Index >= PreDelay ? Samples[Index - PreDelay] * 0.25f : 0.f;
			float Sum = 0.f;
			for (FAedirComb& Comb : Combs)
			{
				Sum += Comb.Step(In);
			}
			for (FAedirAllPass& AllPass : AllPasses)
			{
				Sum = AllPass.Step(Sum);
			}
			Wet[Index] = Sum;
		}
		for (int32 Index = 0; Index < Samples.Num(); ++Index)
		{
			Samples[Index] = Samples[Index] * (1.f - 0.5f * Mix) + Wet[Index] * Mix * 2.f;
		}
	}

	// One tick of the clock at a pitch (1 as made), from its start, added into the samples.
	void AddTick(const FAedirSlowMotionSoundTuning& Tuning, float Start, float Pitch, float Volume, FRandomStream& Random, TArray<float>& Samples)
	{
		const float Rate = static_cast<float>(Tuning.SampleRate);
		const float P = FMath::Max(Pitch, 0.1f);
		const float ClickFade = FMath::Max(Tuning.TickClickSeconds, 0.001f) / P;
		const float BodyFade = FMath::Max(Tuning.TickBodySeconds, 0.001f) / P;
		const int32 First = FMath::RoundToInt(Start * Rate);
		const int32 Length = FMath::RoundToInt(BodyFade * 7.f * Rate);
		const float Phase = Random.FRand() * UE_TWO_PI;
		for (int32 Index = 0; Index < Length && First + Index < Samples.Num(); ++Index)
		{
			if (First + Index < 0)
			{
				continue;
			}
			const float U = Index / Rate;
			const float Click = FMath::Exp(-U / ClickFade) * FMath::Sin(UE_TWO_PI * Tuning.TickClickHz * P * U + Phase);
			const float Body = 0.65f * (1.f - FMath::Exp(-U / 0.0008f)) * FMath::Exp(-U / BodyFade) * FMath::Sin(UE_TWO_PI * Tuning.TickBodyHz * P * U);
			const float Snap = 0.45f * Random.FRandRange(-1.f, 1.f) * FMath::Exp(-U / 0.0012f);
			Samples[First + Index] += Volume * (Click + Body + Snap);
		}
	}

	// Breath through the mouth: air rushing past the two rings of the mouth and throat, the gasp with some voice in it.
	void AddBreath(const FAedirSlowMotionSoundTuning& Tuning, AedirSlowMotionSound::EBreath Kind, float Start, FRandomStream& Random, TArray<float>& Samples)
	{
		using AedirSlowMotionSound::EBreath;
		const float Rate = static_cast<float>(Tuning.SampleRate);
		const bool bGasp = Kind == EBreath::Gasp;
		// The gasp is a sharp draw, a short catch, and a long heavy letting out.
		const float InSeconds = Kind == EBreath::In ? Tuning.BreathInSeconds : bGasp ? Tuning.GaspInSeconds : 0.f;
		const float Catch = bGasp ? 0.07f : 0.f;
		const float OutSeconds = Kind == EBreath::Out ? Tuning.BreathOutSeconds : bGasp ? Tuning.GaspOutSeconds : 0.f;
		const float Total = InSeconds + Catch + OutSeconds;
		const int32 First = FMath::RoundToInt(Start * Rate);
		const int32 Length = FMath::RoundToInt(Total * Rate);
		TArray<float> Breath;
		Breath.SetNumZeroed(Length);
		FAedirBand One, Two, VoiceOne;
		float VoicePhase = 0.f;
		float Air = 0.f;
		for (int32 Index = 0; Index < Length; ++Index)
		{
			const float T = Index / Rate;
			const bool bIn = T < InSeconds;
			float Envelope = 0.f;
			float Lift = 1.f;
			if (bIn)
			{
				// Drawn in: swelling to the end, then shut off quickly as the breath is held.
				const float S = T / FMath::Max(InSeconds, 0.01f);
				const float Close = FMath::Clamp((InSeconds - T) / 0.035f, 0.f, 1.f);
				Envelope = (bGasp ? FMath::Pow(FMath::Sin(UE_HALF_PI * FMath::Min(S / 0.35f, 1.f)), 0.7f) : FMath::Pow(FMath::Sin(UE_HALF_PI * FMath::Min(S / 0.85f, 1.f)), 1.6f)) * Close;
				Lift = 1.f + 0.1f * S + (bGasp ? 0.15f : 0.f);
			}
			else if (T >= InSeconds + Catch)
			{
				// Let out: a quick start, then the air running out.
				const float U = T - InSeconds - Catch;
				const float S = U / FMath::Max(OutSeconds, 0.01f);
				Envelope = (1.f - FMath::Exp(-U / 0.025f)) * FMath::Pow(FMath::Max(1.f - S, 0.f), 1.7f) * (bGasp ? 0.85f : 1.f);
				Lift = 1.f - 0.08f * S;
			}
			const FVector2D Formants = bIn ? Tuning.BreathInFormantsHz : Tuning.BreathOutFormantsHz;
			const float Noise = Random.FRandRange(-1.f, 1.f);
			Air = 0.6f * Air + 0.4f * Noise;
			float Sample = 0.55f * One.Step(Noise, Formants.X * Lift, 3.5f, Rate) + 0.35f * Two.Step(Noise, Formants.Y * Lift, 5.f, Rate) + 0.12f * (Noise - Air);
			if (bGasp)
			{
				// The throat's own sound, a buzz falling in pitch as the gasp is let out, through the same mouth.
				const float Hz = Tuning.GaspVoiceHz * (bIn ? 1.1f : 0.95f - 0.1f * FMath::Clamp((T - InSeconds) / FMath::Max(OutSeconds, 0.01f), 0.f, 1.f));
				VoicePhase = FMath::Fmod(VoicePhase + Hz / Rate, 1.f);
				const float Buzz = 2.f * VoicePhase - 1.f;
				Sample += Tuning.GaspVoiceShare * (bIn ? 1.f : 0.6f) * 2.5f * VoiceOne.Step(Buzz, Formants.X * Lift, 4.f, Rate);
			}
			Breath[Index] = Sample * Envelope;
		}
		float Peak = KINDA_SMALL_NUMBER;
		for (const float Value : Breath)
		{
			Peak = FMath::Max(Peak, FMath::Abs(Value));
		}
		const float Scale = (bGasp ? Tuning.GaspVolume : Tuning.BreathVolume) / Peak;
		for (int32 Index = 0; Index < Length && First + Index < Samples.Num(); ++Index)
		{
			Samples[First + Index] += Breath[Index] * Scale;
		}
	}
}

void AedirSlowMotionSound::Render(const FAedirSlowMotionSoundTuning& Tuning, bool bFalling, bool bGasp, TArray<int16>& OutPcm, FAedirSlowMotionSoundInfo& OutInfo)
{
	const float Rate = static_cast<float>(FMath::Clamp(Tuning.SampleRate, 8000, 48000));
	FRandomStream Random(static_cast<int32>(FPlatformTime::Cycles()));
	OutInfo = FAedirSlowMotionSoundInfo();

	// The ticks as time falls off: close together at full speed and high, farther apart and lower as it slows. Leaving plays
	// them the other way about, softer.
	const int32 Count = FMath::Max(Tuning.TickCount, 1);
	TArray<float> Gaps, Pitches, Volumes;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float S = Count > 1 ? static_cast<float>(Index) / (Count - 1) : 0.f;
		const float Eased = FMath::SmoothStep(0.f, 1.f, S);
		Pitches.Add(FMath::Lerp(static_cast<float>(Tuning.TickPitchMinMax.Y), static_cast<float>(Tuning.TickPitchMinMax.X), Eased) * (Index % 2 == 1 ? Tuning.TockPitchShare : 1.f));
		Volumes.Add(FMath::Lerp(static_cast<float>(Tuning.TickVolumeMinMax.Y), static_cast<float>(Tuning.TickVolumeMinMax.X), Eased));
		if (Index < Count - 1)
		{
			const float G = Count > 2 ? static_cast<float>(Index) / (Count - 2) : 0.f;
			// The gaps lengthen faster and faster, so the last ticks seem to hang.
			Gaps.Add(FMath::Lerp(static_cast<float>(Tuning.TickGapSecondsMinMax.X), static_cast<float>(Tuning.TickGapSecondsMinMax.Y), G * G));
		}
	}
	if (!bFalling)
	{
		Algo::Reverse(Pitches);
		Algo::Reverse(Volumes);
		Algo::Reverse(Gaps);
	}
	float At = 0.02f;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		OutInfo.TickSeconds.Add(At);
		OutInfo.TickPitches.Add(Pitches[Index]);
		if (Index < Gaps.Num())
		{
			At += Gaps[Index];
		}
	}
	const AedirSlowMotionSound::EBreath Breath = bFalling ? EBreath::In : bGasp ? EBreath::Gasp : EBreath::Out;
	const float BreathSeconds = Breath == EBreath::In ? Tuning.BreathInSeconds : Breath == EBreath::Out ? Tuning.BreathOutSeconds : Tuning.GaspInSeconds + 0.07f + Tuning.GaspOutSeconds;
	OutInfo.Seconds = FMath::Max(At + 0.1f + FMath::Max(Tuning.ReverbSeconds, 0.05f) + Tuning.ReverbPreDelaySeconds, BreathSeconds + 0.05f);
	const int32 Length = FMath::CeilToInt(OutInfo.Seconds * Rate);

	FAedirSlowMotionSoundTuning Used = Tuning;
	Used.SampleRate = static_cast<int32>(Rate);
	TArray<float> Ticks;
	Ticks.SetNumZeroed(Length);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		AddTick(Used, OutInfo.TickSeconds[Index], Pitches[Index], Volumes[Index], Random, Ticks);
	}
	AddTowerEcho(Used, Ticks);
	// The ticks are brought to the loudness asked of the loudest of them.
	float TickPeak = KINDA_SMALL_NUMBER;
	for (const float Value : Ticks)
	{
		TickPeak = FMath::Max(TickPeak, FMath::Abs(Value));
	}
	const float TickScale = FMath::Max(Tuning.TickVolumeMinMax.X, Tuning.TickVolumeMinMax.Y) * (bFalling ? 1.f : Tuning.LeaveTickVolumeShare) / TickPeak;

	TArray<float> Mixed;
	Mixed.SetNumZeroed(Length);
	AddBreath(Used, Breath, 0.f, Random, Mixed);
	OutPcm.SetNumUninitialized(Length);
	double Square = 0.0;
	for (int32 Index = 0; Index < Length; ++Index)
	{
		// Rounded off softly near full scale rather than clipped; faded at the very end so it stops without a click.
		const float Tail = FMath::Clamp((Length - Index) / (0.02f * Rate), 0.f, 1.f);
		const float Value = FMath::Tanh(Mixed[Index] + Ticks[Index] * TickScale) * Tail;
		OutInfo.Peak = FMath::Max(OutInfo.Peak, FMath::Abs(Value));
		Square += Value * Value;
		OutPcm[Index] = static_cast<int16>(FMath::Clamp(Value, -1.f, 1.f) * 32767.f);
	}
	OutInfo.Rms = Length > 0 ? static_cast<float>(FMath::Sqrt(Square / Length)) : 0.f;
}

bool AedirSlowMotionSound::SaveWav(const FString& Path, const TArray<int16>& Pcm, int32 SampleRate)
{
	TArray<uint8> Bytes;
	const uint32 DataBytes = Pcm.Num() * sizeof(int16);
	auto Put32 = [&Bytes](uint32 Value) { Bytes.Append(reinterpret_cast<const uint8*>(&Value), 4); };
	auto Put16 = [&Bytes](uint16 Value) { Bytes.Append(reinterpret_cast<const uint8*>(&Value), 2); };
	Bytes.Append(reinterpret_cast<const uint8*>("RIFF"), 4);
	Put32(36 + DataBytes);
	Bytes.Append(reinterpret_cast<const uint8*>("WAVEfmt "), 8);
	Put32(16);
	Put16(1);
	Put16(1);
	Put32(SampleRate);
	Put32(SampleRate * 2);
	Put16(2);
	Put16(16);
	Bytes.Append(reinterpret_cast<const uint8*>("data"), 4);
	Put32(DataBytes);
	Bytes.Append(reinterpret_cast<const uint8*>(Pcm.GetData()), DataBytes);
	return FFileHelper::SaveArrayToFile(Bytes, *Path);
}
