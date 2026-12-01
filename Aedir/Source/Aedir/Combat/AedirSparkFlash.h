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

	// Throws sparks at Point, out along Normal; Strength 0 to 1 sets how many and how bright.
	static void Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength);

	virtual void Tick(float DeltaSeconds) override;

	// How long the light lasts, how bright it is at full strength (candelas) and how far it reaches.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0.01", Units="s"))
	float LightSeconds = 0.09f;

	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0"))
	float LightCandelas = 40.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="1", Units="cm"))
	float LightRadiusCm = 180.f;

	// How big the spray of sparks is at full strength, and at the least.
	UPROPERTY(EditAnywhere, Category="Aedir|Sparks", meta=(ClampMin="0"))
	FVector2D SparkScaleMinMax = FVector2D(0.15f, 0.35f);

private:
	UPROPERTY(Transient)
	TObjectPtr<class UPointLightComponent> Light;

	float Age = 0.f;
	float Bright = 0.f;
};
