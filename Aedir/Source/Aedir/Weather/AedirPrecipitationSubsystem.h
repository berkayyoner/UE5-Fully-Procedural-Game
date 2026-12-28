#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirPrecipitationSubsystem.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

// Rain and snow around whoever is looking, as many drops as the weather asks for, leaning with the wind. Nothing falls under a roof.
UCLASS()
class AEDIR_API UAedirPrecipitationSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	// Goes on while the game is paused: the photo camera (Z) flies about in a stopped world and the rain must go with it.
	virtual bool IsTickableWhenPaused() const override { return true; }
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	int32 GetActiveRain() const { return Rain.Active; }
	int32 GetActiveSnow() const { return Snow.Active; }

	// The far rain: one cylinder round the eye, just outside the near drops, drawing sheets of streaks and a mist past them so
	// heavy rain reads into the distance without a far drop being made. Its strength follows the weather's rain, it fades under
	// a roof as the near drops do, and the streaks lean with the wind.
	// Radius of the cylinder (cm), a little outside the near drops' box, so nearer things hide it and the drops fill in front.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="100"))
	float FarInnerCm = 800.f;
	// How far above and below the eye the cylinder reaches (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="100"))
	float FarHalfHeightCm = 8000.f;
	// The distances out from the eye of the four sheets of streaks (cm), nearest first; 0 leaves a sheet out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far")
	FVector4 FarSheetsCm = FVector4(1200.0, 2200.0, 3800.0, 6500.0);
	// How strong each sheet's streaks are, nearest first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far")
	FVector4 FarSheetGain = FVector4(1.0, 0.9, 0.8, 0.7);
	// Over how much depth a sheet fades out in front of the ground or a wall behind it (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="1"))
	float FarFadeCm = 400.f;
	// Columns of streaks round each sheet, the same for every sheet so further ones look finer.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="8"))
	float FarColumns = 900.f;
	// How wide a streak is (cm); thinner than a pixel it is drawn a pixel wide and fainter.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0.01"))
	float FarStreakCm = 2.f;
	// The length of one streak and the gap after it (cm), and how much of that the streak takes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="1"))
	float FarStreakCycleCm = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0.05", ClampMax="1"))
	float FarStreakDuty = 0.3f;
	// The share of streak places that hold a streak, from the lightest rain that shows any to the heaviest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far")
	FVector2D FarDensityMinMax = FVector2D(0.2, 0.6);
	// The rain (0..1) at which the streaks start to show, and at which they are full.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far")
	FVector2D FarStreakRainMinMax = FVector2D(0.3, 0.95);
	// How strong the streaks and the mist are in the heaviest rain.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0"))
	float FarStreakStrength = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0", ClampMax="1"))
	float FarMistStrength = 0.55f;
	// How fast the mist thickens with depth (per cm), and the depth past which it thickens no more (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0"))
	float FarMistPerCm = 0.00012f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="100"))
	float FarMistReachCm = 20000.f;
	// How much of the sky light from above and of the sun's or moon's light falls on the far rain. Lamps and fires near the eye
	// are left out: what it draws lies far off.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0"))
	float FarSkyShare = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0"))
	float FarSunShare = 0.5f;
	// Colour of the streaks and of the mist (how much of the light on them they give back).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far")
	FLinearColor FarStreakColor = FLinearColor(0.7f, 0.74f, 0.8f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far")
	FLinearColor FarMistColor = FLinearColor(0.55f, 0.58f, 0.62f);
	// How fast the far rain comes and goes as the rain does (share of full per second), and under a roof.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0.01"))
	float FarFadePerSecond = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0.01"))
	float FarRoofFadePerSecond = 1.2f;
	// How long the streaks' lean takes to follow a change of wind (seconds).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Rain|Far", meta=(ClampMin="0.01"))
	float FarLeanSeconds = 2.f;

private:
	struct FFall
	{
		TArray<FVector> Positions;
		TArray<FVector> Velocities;
		TArray<FTransform> Transforms;
		int32 Active = 0;
		float Fade = 0.f;
	};

	void EnsureMeshes();
	void Spawn(FFall& Fall, int32 Index, const FVector& Center, bool bAnyHeight, const FVector& Wind, float FallSpeed, float Sideways);
	// Splashes where drops meet the ground: each one opens and is gone in a moment.
	void StepSplashes(float DeltaTime, const FVector& Eye);
	// With the world stopped, splashes the eye has left behind stand on the ground round it instead, as far on as they were.
	void BringSplashes(const FVector& Eye);

	void Step(FFall& Fall, UInstancedStaticMeshComponent* Mesh, UMaterialInstanceDynamic* Material, float Wanted, float DeltaTime, float ViewSeconds, const FVector& Eye, const FVector& Wind, float FallSpeed, float Sideways, const FVector2f& Size, bool bAlongFall);

	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> RainMesh;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> SnowMesh;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> SplashMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SplashMaterial;

	// The droplets a drop breaks into on the ground: two or three that hop up and fall back.
	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> DropletMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DropletMaterial;

	FFall Droplets;
	TArray<float> DropletFloor;
	int32 NextDroplet = 0;
	void LaunchDroplets(const FVector& Where);
	void StepDroplets(float DeltaTime, const FVector& Eye);

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RainMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SnowMaterial;

	// The marks of the first drops on dry ground: each drawn into one texture that repeats over the land, laid on it by one
	// decal round the eye, so however many there are they cost one decal. Wiped once the ground is wet all over.
	UPROPERTY(Transient)
	TObjectPtr<class UTextureRenderTarget2D> MarkTarget;

	UPROPERTY(Transient)
	TObjectPtr<class UTexture2D> MarkShapes;

	UPROPERTY(Transient)
	TObjectPtr<class UDecalComponent> MarkDecal;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MarkMaterial;

	TArray<FVector2D> NewMarks;
	// Marks landed since they were last drawn into the texture.
	TArray<FVector2D> WaitingMarks;
	float MarkDrawTimer = 0.f;
	bool bSplashesCleared = true;
	bool bMarksMade = false;
	bool bMarksDrawn = false;
	double MarksMadeTime = 0.0;
	int32 MarksLaid = 0;
	void MakeMarks();
	void StepMarks(const FVector& Eye, float Wetness, bool bRaining, float DeltaTime);
	float MarkDebt = 0.f;

	void EnsureFar();
	void StepFar(float DeltaTime, float ViewSeconds, const FVector& Eye, float WantedRain, const FVector& Wind);

	UPROPERTY(Transient)
	TObjectPtr<class UStaticMeshComponent> FarMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FarMaterial;

	// A slab put over the eye by aedir.RainRoofTest, to see the rain stop under a roof.
	UPROPERTY(Transient)
	TObjectPtr<AActor> RoofTest;

	TWeakObjectPtr<class ADirectionalLight> FarSun;
	FVector FarMeshHalf = FVector::ZeroVector;
	FVector FarMeshMiddle = FVector::ZeroVector;
	FVector2D FarLean = FVector2D::ZeroVector;
	float FarRain = 0.f;
	float FarOpen = 1.f;
	double FarLogTime = 0.0;
	double FarMadeTime = 0.0;
	bool bFarParked = false;
	bool bFarTried = false;

	FFall Rain;
	FFall Snow;
	TArray<FVector> SplashPlaces;
	TArray<float> SplashAges;
	TArray<FTransform> SplashTransforms;
	float SplashDebt = 0.f;
	int32 NextSplash = 0;
	FRandomStream Random;
	float RoofTimer = 0.f;
	bool bUnderRoof = false;
	bool bFailed = false;
};
