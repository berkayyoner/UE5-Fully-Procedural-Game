#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Math/RandomStream.h"
#include "Subsystems/WorldSubsystem.h"
#include "Wounds/AedirWoundTypes.h"
#include "AedirBloodSubsystem.generated.h"

class UDecalComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class UStaticMeshComponent;
class USceneComponent;
class UProceduralMeshComponent;
struct FHitResult;

// Small falling blood droplet. Splats on the first hit with the world, or runs out of time, and is put away hidden to be
// thrown again: making a drop's body anew for each of the hundreds a cut throws cost frames.
UCLASS()
class AAedirBloodDrop : public AActor
{
	GENERATED_BODY()

public:
	AAedirBloodDrop();

	// Size: how large it is against the largest drop (0 to 1), and the spot it leaves with it. Brings a drop put away back
	// out at Location.
	void Launch(const FVector& Location, const FVector& Velocity, UMaterialInterface* Material, float Size = 1.f);
	// Hidden, still and touching nothing until it is launched again.
	void Park();
	bool IsParked() const { return bParked; }

protected:
	virtual void LifeSpanExpired() override;

private:
	UFUNCTION()
	void OnDropHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit);

	UPROPERTY(VisibleAnywhere, Category="Aedir|Blood")
	TObjectPtr<UStaticMeshComponent> Mesh;

	bool bSplatted = false;
	bool bParked = false;
	float SizeShare = 1.f;
	// Where it left the wound, for how far it flew.
	FVector LaunchedFrom = FVector::ZeroVector;
};

// One drop of a burst, about the burst's own place.
struct FAedirBurstDrop
{
	FVector At = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Radius = 0.3f;
	float Life = 0.3f;
	float Age = 0.f;
};

// The little burst off the skin the moment a wound opens: drops drawn for a fraction of a second, that mark nothing.
UCLASS()
class AAedirBloodBurst : public AActor
{
	GENERATED_BODY()

public:
	AAedirBloodBurst();

	void Throw(TArray<FAedirBurstDrop>&& Thrown, UMaterialInterface* Material);
	virtual void Tick(float DeltaSeconds) override;

private:
	void Build(bool bFirst);

	UPROPERTY(VisibleAnywhere, Category="Aedir|Blood")
	TObjectPtr<UProceduralMeshComponent> Mesh;

	TArray<FAedirBurstDrop> Drops;
};

// A drop of a spray that has yet to leave: when, and off what, the struck body or the thing that struck it, as that moves.
struct FAedirSprayDrop
{
	double At = 0.0;
	TWeakObjectPtr<USceneComponent> Off;
	FName Bone;
	FVector Local = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Size = 1.f;
};

UCLASS()
class AEDIR_API UAedirBloodSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// The most drops in the air at once; the oldest goes when a new one needs room.
	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	int32 MaxDrops = 1000;

	// Drops are made ahead and kept put away for the sprays: this many are kept ready, made at most DropsMadePerFrame a
	// frame, so a cut takes them instead of making its own all in one frame.
	UPROPERTY(EditAnywhere, Category="Aedir|Blood", meta=(ClampMin="0"))
	int32 DropsKeptReady = 240;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood", meta=(ClampMin="1"))
	int32 DropsMadePerFrame = 2;

	// How many drops a cut throws out, back the way the blow came: a number between these two, both counted in.
	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	int32 CutDropsMin = 120;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	int32 CutDropsMax = 180;

	// The same for a stab.
	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	int32 PunctureDropsMin = 20;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	int32 PunctureDropsMax = 34;

	// Blood dripping on blood pools: a drop that lands within PoolRadiusCm of drops already lying there joins them. On a
	// slope the pool runs downhill: each drop lands further down, by PoolRunCmPerDrop for every drop under it on a slope of
	// PoolRunSlopeDegrees (more on a steeper one, less on a gentler one), at most PoolRunMaxCm, drawn out along the way it
	// runs. On level ground it spreads instead, each drop under it making it PoolSpreadPerDrop larger, at most
	// PoolSpreadMax times.
	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolRadiusCm = 5.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolRunCmPerDrop = 1.5f;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolRunSlopeDegrees = 10.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolRunMaxCm = 45.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolLevelDegrees = 3.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolSpreadPerDrop = 0.08f;

	UPROPERTY(EditAnywhere, Category="Aedir|Blood")
	float PoolSpreadMax = 2.2f;

	// The drops of a spray leave the wound this share as fast as a cut's or a stab's full speed: at the full speed they flew
	// twice as far as blood does. Measured from the chest: half the speed lands them half as far (half of them within 130 cm
	// instead of 239, nine in ten within 186 instead of 398).
	UPROPERTY(EditAnywhere, Category="Aedir|Blood", meta=(ClampMin="0.05", ClampMax="1"))
	float SpraySpeedShare = 0.35f;

	// How far to the sides of their way the drops of a spray go (degrees).
	UPROPERTY(EditAnywhere, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="60"))
	float SprayConeDegrees = 11.f;

	// A spray leaves over this long (s), not all in one moment: SprayFromWeaponShare of its drops off the weapon, the fist or
	// the thing that struck, along SprayWeaponSpreadCm of it to either side of where it struck, the rest out of the wound.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float SprayOverSeconds = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="1"))
	float SprayFromWeaponShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float SprayWeaponSpreadCm = 8.f;

	// How large the drops of a spray are against the largest, each its own between the two.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0.05", ClampMax="1"))
	float SprayDropSizeMin = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0.05", ClampMax="1"))
	float SprayDropSizeMax = 1.f;

	// The burst off the skin as a wound opens: how many drops, for the slightest and the worst, how fast they leave (cm/s),
	// how far to the sides (degrees), how thick (cm) and how long they are seen (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0"))
	int32 BurstDropsMin = 10;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0"))
	int32 BurstDropsMax = 34;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0"))
	float BurstSpeedMin = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0"))
	float BurstSpeedMax = 130.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0", ClampMax="90"))
	float BurstConeDegrees = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0"))
	float BurstDropMinCm = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0"))
	float BurstDropMaxCm = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0"))
	float BurstMinSeconds = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0"))
	float BurstMaxSeconds = 0.3f;

	static constexpr int32 MaxSplats = 700;
	int32 GetSplatCount() const { return Splats.Num(); }
	// Three game days at Skyrim's pace, where a day passes in 72 real minutes.
	static constexpr float SplatLifetime = 3.f * 72.f * 60.f;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	void SpawnDrop(const FVector& Location, const FVector& Velocity, float Size = 1.f);
	// Outward: off the skin there.
	// Force (0 to 1): how much of the blood a blow throws out, and how fast, by how hard it came.
	// Body and BodyBone: what bleeds; Striker: the weapon, or the body with StrikerBone its fist, that struck it. Without them
	// the drops leave from where they are told.
	void SpawnSpray(const FVector& Location, const FVector& Direction, float Severity, EAedirWoundType Type, const FVector& Outward, float Force = 1.f,
		USceneComponent* Body = nullptr, FName BodyBone = NAME_None, USceneComponent* Striker = nullptr, FName StrikerBone = NAME_None);
	void SpawnSplat(const FVector& Location, const FVector& Normal, float Scale);
	// A drop done with: put away for the next spray.
	void ReturnDrop(AAedirBloodDrop* Drop);
	bool IsBloodAt(const FVector& Location, float RadiusCm);
	// How many splats lie within RadiusCm of the place (each counted by its own size too): one drop is one, a pool many.
	int32 CountBloodAt(const FVector& Location, float RadiusCm) const;

private:
	UMaterialInterface* GetDropMaterial();
	AAedirBloodDrop* MakeDrop(const FVector& Location);
	void PruneDrops();
	void PruneSplats();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DropMaterial;

	// The one look every splat on the ground wears.
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SplatMaterial;

	TArray<FAedirSprayDrop> Waiting;
	TArray<TWeakObjectPtr<AAedirBloodDrop>> Drops;
	TArray<TWeakObjectPtr<AAedirBloodDrop>> Ready;
	// What wounds draw with (the blood and wound materials, the muscle and bones under the skin and their looks), loaded in
	// the background as the world begins and kept, so the first cut on a body does not wait for them to load.
	TSharedPtr<struct FStreamableHandle> WoundAssets;
	TArray<TWeakObjectPtr<UDecalComponent>> Splats;
	FRandomStream Random;
};
