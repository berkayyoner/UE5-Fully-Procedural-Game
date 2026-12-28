#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AedirSparkFlash.generated.h"

// Steel struck hard on steel: a spray of small sparks off the place and a brief warm light from them that dies away within
// a tenth of a second. Seen only, never touched.
UCLASS(NotPlaceable, Transient)
class AEDIR_API AAedirSparkFlash : public AActor
{
	GENERATED_BODY()

public:
	AAedirSparkFlash();

	// Throws sparks at Point, out along Normal; Strength 0 to 1 sets how many, how big and how bright, SizeTimes makes them
	// all that much bigger. Struck, the sparks skip off what they meet but the striker (the weapon that threw them, which
	// is right there as they leave). How many were thrown.
	static int32 Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength, float SizeTimes = 1.f, const AActor* Striker = nullptr);

	virtual void Tick(float DeltaSeconds) override;

	// How long the light lasts, how bright it is at full strength (candelas) and how far it reaches.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0.01", Units="s"))
	float LightSeconds = 0.06f;

	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0"))
	float LightCandelas = 6.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="1", Units="cm"))
	float LightRadiusCm = 70.f;

	// How many sparks fly off at the least and at full strength.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0"))
	FIntPoint SparkCountMinMax = FIntPoint(3, 16);

	// How fast a spark leaves the steel, slowest and fastest.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0", Units="cm/s"))
	FVector2D SparkSpeedMinMax = FVector2D(220.0, 650.0);

	// How long a spark glows before it is out, shortest and longest.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0.01", Units="s"))
	FVector2D SparkLifeMinMax = FVector2D(0.15, 0.4);

	// How wide a spark's glow is; its hot core is about a third of it.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0.01", Units="cm"))
	float SparkWidthCm = 0.25f;

	// A spark's glow is this much as wide (and its streak as long) from the weakest blow to the strongest.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0.01"))
	FVector2D SparkSizeScaleMinMax = FVector2D(0.7, 1.4);

	// A spark meeting the ground or a wall bounces off it keeping this share of its speed, at most this many times.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0", ClampMax="1"))
	float SparkBounceShare = 0.35f;

	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0"))
	int32 SparkMostBounces = 2;

	// A spark is drawn as the streak it makes in this much time, never shorter than SparkLeastLengthCm.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0", Units="s"))
	float SparkStreakSeconds = 0.006f;

	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0.01", Units="cm"))
	float SparkLeastLengthCm = 0.4f;

	// How much of its speed a spark keeps each second against the air.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0", ClampMax="1"))
	float SparkKeptSpeedShare = 0.15f;

	// The colour of a hot spark (bright beyond 1 for its glow).
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks")
	FLinearColor SparkColor = FLinearColor(18.f, 6.f, 1.3f);

	// How many times brighter the sparks glow in full day than at night: the eye, set for the sun, loses a glow that blazes
	// in the dark. Between, as much more as it is day.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="1"))
	float SparkDayGlowTimes = 25.f;

private:
	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> Light;

	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> Streaks;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> StreakMaterial;

	// Each spark: where it is, how it goes, how long it has glowed and will.
	struct FAedirSpark
	{
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 0.f;
		int32 Bounces = 0;
	};
	TArray<FAedirSpark> Sparks;

	void ThrowSparks(const FVector& Point, const FVector& Normal, float Share);
	void StepSparks(float DeltaSeconds);

	float Age = 0.f;
	float Bright = 0.f;
	float SizeScale = 1.f;
	TWeakObjectPtr<const AActor> Striker;
};
