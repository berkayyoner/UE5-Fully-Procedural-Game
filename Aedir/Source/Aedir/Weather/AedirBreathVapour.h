#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "Weather/AedirWeatherTypes.h"
#include "AedirBreathVapour.generated.h"

class AAedirCreature;
class UInstancedStaticMeshComponent;

// Breath seen in the cold: each creature's out-breath, timed to its breathing (the gait's breath cycle), leaves the nose
// at rest and the mouth when out of breath as a short jet of thin, torn wisps a few centimetres in front of the face, that
// billow, drift with the wind and dissolve within a second or so. Out of breath it comes faster, further and thicker; only
// below VapourBelowC, thicker the colder. The air's temperature comes from the weather and the hour. The wisps are the
// instances of one pooled mesh, each with its own age, thickness and seed for the material; creatures far from the eye
// are not looked at.
UCLASS(NotPlaceable, Transient)
class AEDIR_API AAedirBreathVapour : public AActor
{
	GENERATED_BODY()

public:
	AAedirBreathVapour();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// The air's temperature here and now, in degrees Celsius: the weather's own, warmer in the afternoon and colder before
	// dawn, eased over TemperatureEaseSeconds as the weather changes.
	float GetAirTemperatureC() const { return AirTemperatureC; }

	// How cold it is for breath, 0 none seen to 1 thickest.
	float GetColdShare() const;

	// The air at noon-ish in each weather, before the day's swing (degrees Celsius).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Temperature")
	TMap<EAedirWeather, float> WeatherTemperaturesC;

	// How far the day warms the air above the weather's mean at WarmestHour, and cools it below twelve hours later.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Temperature", meta=(ClampMin="0"))
	float DaySwingC = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Temperature", meta=(ClampMin="0", ClampMax="24"))
	float WarmestHour = 15.f;

	// Seconds the air takes to most of the way to a new weather's temperature.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Temperature", meta=(ClampMin="0", Units="s"))
	float TemperatureEaseSeconds = 8.f;

	// Breath is seen below VapourBelowC, faint at first, thickest at ThickestAtC and colder.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Temperature")
	float VapourBelowC = 7.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Temperature")
	float ThickestAtC = -6.f;

	// Where in the breath cycle (0 to 1, the chest highest at 0.25) the out-breath starts.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0", ClampMax="1"))
	float ExhalePhase = 0.3f;

	// The face's bones the breath leaves from: between the lips, and the tip of the nose. Missing ones fall back to the
	// head bone and HeadMouthOffsetCm (forward, up).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Face")
	FName UpperLipBone = FName(TEXT("FACIAL_C_LipUpper"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Face")
	FName LowerLipBone = FName(TEXT("FACIAL_C_LipLower"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Face")
	FName NoseTipBone = FName(TEXT("FACIAL_C_NoseTip"));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath|Face")
	FVector2D HeadMouthOffsetCm = FVector2D(13.0, -4.0);

	// Below this exertion the breath goes out through the nose, above it through the mouth.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0", ClampMax="1"))
	float MouthFromExertion = 0.35f;

	// How far down from the face's forward the breath leaves the nose and the mouth (degrees).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(Units="Degrees"))
	float NoseDownDegrees = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(Units="Degrees"))
	float MouthDownDegrees = 10.f;

	// The first wisp appears this far in front of the lips or nostrils, and is not seen at all closer than that; it comes
	// up to its full thickness over FadeInCm more.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0", Units="cm"))
	float StartAheadCm = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0.1", Units="cm"))
	float FadeInCm = 5.f;

	// A wisp the wind (or a runner's speed) brings back toward the face is gone by the time it is this far in front of the
	// lips or nose (it fades over FadeInCm before that), so it is never drawn over the head.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(Units="cm"))
	float BehindFaceCm = 2.f;

	// Wisps in one breath, let out one after another over the jet's seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="1", ClampMax="12"))
	int32 WispsPerBreath = 6;

	// How wide the breath fans out (half the cone's angle).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0", ClampMax="90", Units="Degrees"))
	float SpreadDegrees = 12.f;

	// Each pair goes from breathing at rest (X) to out of breath (Y): how long the jet lasts, how long a wisp lasts, how
	// big it grows (cm across), how fast the breath leaves (cm/s), how thick a wisp is at its thickest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath")
	FVector2D JetSecondsMinMax = FVector2D(0.35, 0.22);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath")
	FVector2D LifeSecondsMinMax = FVector2D(1.0, 1.3);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath")
	FVector2D EndSizeCmMinMax = FVector2D(12.0, 20.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath")
	FVector2D ExhaleSpeedMinMax = FVector2D(90.0, 170.0);

	// How thick a wisp is just below VapourBelowC (X) and at ThickestAtC (Y), before the out-of-breath scale.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath")
	FVector2D OpacityMinMax = FVector2D(0.1, 0.26);

	// Out of breath a wisp is this many times as thick.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="1"))
	float ExertedOpacityScale = 1.25f;

	// Fresh breath is a jet: a wisp is this much longer than wide along its way as it leaves, round by the end.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0"))
	float JetStretch = 1.5f;

	// A wisp's size as it leaves.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0", Units="cm"))
	float StartSizeCm = 2.f;

	// How quickly the air stops the jet (per second; the jet goes about speed / drag far), how fast the warm breath rises
	// (cm/s), and the share of the wind's speed it is carried at.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0"))
	float Drag = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(Units="cm/s"))
	float RiseSpeed = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0", ClampMax="1"))
	float WindDriftShare = 0.3f;

	// The share of the creature's own speed the breath keeps as it leaves (it is then slowed by the air).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0", ClampMax="1"))
	float CarryShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath")
	FLinearColor Color = FLinearColor(0.82f, 0.84f, 0.87f);

	// No more than this many wisps in the air at once; past it a breath lets no more.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="1", ClampMax="256"))
	int32 MaxLiveWisps = 96;

	// Creatures further than this from the eye let no breath.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Breath", meta=(ClampMin="0", Units="cm"))
	float CullDistanceCm = 2500.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Breath")
	FSoftObjectPath BreathMaterial = FSoftObjectPath(TEXT("/Game/Aedir/Effects/M_AedirBreath.M_AedirBreath"));

private:
	struct FWisp
	{
		TWeakObjectPtr<AAedirCreature> From;
		// Where it left the face, moved on with the creature's speed at that moment, and which way it left.
		FVector Origin = FVector::ZeroVector;
		FVector Direction = FVector::ForwardVector;
		FVector Carry = FVector::ZeroVector;
		FVector Place = FVector::ZeroVector;
		FVector Speed = FVector::ZeroVector;
		FVector Wind = FVector::ZeroVector;
		// Below zero: not yet let out, that many seconds still to wait.
		float Age = 0.f;
		float Life = 1.f;
		float EndSize = 10.f;
		float Opacity = 0.f;
		float Seed = 0.f;
		float Effort = 0.f;
		// 0 for a breath's first wisp to 1 for its last.
		float Order = 0.f;
		// The next of the measuring log's points in its life, or none when it is not logged.
		int32 LogStep = INDEX_NONE;
		bool bMouth = false;
		bool bLive = false;
		// Left the face: its place and way are known.
		bool bOut = false;
	};

	void UpdateTemperature(float DeltaSeconds);
	void Breathe(AAedirCreature* Creature, float ColdShare, const FVector& Eye);
	int32 LetBreath(AAedirCreature* Creature, float Exertion, float ColdShare);
	// Where the breath leaves the face and which way, from the lips or the nose.
	bool FindOutlet(const AAedirCreature* Creature, bool bMouth, FVector& OutPlace, FVector& OutDirection) const;
	void StepWisps(float DeltaSeconds, const FVector& Eye);
	float TargetTemperatureC() const;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Wisps;

	TArray<FWisp> Pool;
	TMap<TWeakObjectPtr<AAedirCreature>, float> LastPhases;
	float AirTemperatureC = 15.f;
	bool bTemperatureKnown = false;
	FVector WindCmPerSecond = FVector::ZeroVector;
	double NextLogTime = 0.0;
	int32 BreathsLet = 0;
	int32 WispsHeldBack = 0;
	bool bWasLive = false;
};

// Puts one breath actor into each game world that draws.
UCLASS()
class AEDIR_API UAedirBreathSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	AAedirBreathVapour* GetVapour() const { return Vapour.Get(); }

private:
	TWeakObjectPtr<AAedirBreathVapour> Vapour;
};
