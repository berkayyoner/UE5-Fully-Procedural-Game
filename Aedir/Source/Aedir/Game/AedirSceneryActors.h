#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AedirSceneryActors.generated.h"

class UAudioComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class UStaticMeshComponent;

// A fire: a campfire or a torch's flame. Glowing tongues of flame that flicker and leap, the warm light they throw, the smoke
// that rises from them and their crackle.
UCLASS()
class AEDIR_API AAedirFlame : public AActor
{
	GENERATED_BODY()

public:
	AAedirFlame();

	// Sets how big the fire is: the height of its flames, how bright its light and whether it smokes.
	void Configure(float InFlameHeightCm, float InLightCandelas, bool bInSmoke);

	virtual void Tick(float DeltaSeconds) override;

	// How far the fire's light reaches: this many times its flames' height, at least LightLeastReachCm (cm). Each pixel in
	// reach pays for the light and its shadow, and past a few metres a fire this size adds next to nothing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	float LightReachPerFlameHeight = 18.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	float LightLeastReachCm = 700.f;

	// Seen from further than this (cm) the light is put out, fading over LightFadeRangeCm before it: the flames still glow.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	float LightDrawDistanceCm = 5000.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	float LightFadeRangeCm = 1500.f;

	// Dimmer than this (candelas, by day) the light is off altogether, its shadow with it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	float LightOffBelowCandelas = 30.f;

	// The fire's light as a share of its own brightness at its dimmest flicker and its brightest leap; the wind does not take
	// it past these.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D FlickerMinMax = FVector2D(0.35, 1.2);

	// How far the tongues of flame lean downwind (degrees) in the calmest air and the wildest storm, gusts and all.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D WindLeanDegreesMinMax = FVector2D(4.0, 42.0);

	// How far a tongue flaps about its lean, as a share of the lean, and how many flaps a second it makes, at calm and in a storm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D WindFlapShareMinMax = FVector2D(0.15, 0.35);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D WindFlapRateMinMax = FVector2D(1.3, 4.5);

	// How much the light flutters with the flames, as a share of its brightness, and how quickly, at calm and in a storm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D FlutterShareMinMax = FVector2D(0.22, 0.4);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D FlutterRateMinMax = FVector2D(9.0, 15.0);

	// When the wind gutters the fire its flames sink and its light dims, by this share at most, at calm and in a storm; and
	// how many times a second the wind may catch it so.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D GutterShareMinMax = FVector2D(0.0, 0.35);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D GutterRateMinMax = FVector2D(0.4, 1.4);

	// How far the light wanders about the middle of the flames as they flicker (cm), at calm and in a storm. It also follows
	// the flames as they lean.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Fire")
	FVector2D LightWanderCmMinMax = FVector2D(1.0, 6.0);

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> Tongues;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> TongueMaterial;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UNiagaraComponent> Smoke;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAudioComponent> Crackle;

	float FlameHeightCm = 40.f;
	float LightCandelas = 2500.f;
	bool bSmoke = true;
	float Phase = 0.f;
	// How far along the flutter, the flapping in the wind and the guttering are: carried on from frame to frame, so that a
	// quickening wind does not sweep through many of them at once.
	float FlutterPhase = 0.f;
	float FlapPhase = 0.f;
	float GutterPhase = 0.f;
	// The light's least and greatest brightness and wander since the last log line.
	float LoggedCandelasMin = 0.f;
	float LoggedCandelasMax = 0.f;
	float LoggedWanderMaxCm = 0.f;
	float LoggedTipMaxCm = 0.f;
	float LogLeft = 0.f;
};

// A waterfall: a sheet of water falling from a ledge into a pool, throwing up spray where it lands, roaring.
UCLASS()
class AEDIR_API AAedirWaterfall : public AActor
{
	GENERATED_BODY()

public:
	AAedirWaterfall();

	// The water leaves the ledge at Top and lands at Bottom; the sheet is Width wide.
	void Configure(const FVector& Top, const FVector& Bottom, float WidthCm);

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Sheet;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UAudioComponent> Roar;

	// The spray thrown up where the water lands, loaded once with the fall rather than looked up for every burst.
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> Spray;

	FVector Landing = FVector::ZeroVector;
	FVector Across = FVector::RightVector;
	float Width = 400.f;
	float NextSpray = 0.f;
};
