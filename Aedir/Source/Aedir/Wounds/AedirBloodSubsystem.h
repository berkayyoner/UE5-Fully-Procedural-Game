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
class USceneComponent;
class UProceduralMeshComponent;

// A drop of blood in the air: where it is, how fast it goes, how big it is (its radius, cm), how long it has flown and may
// fly, whether it is mist (a fine speck that hangs a moment and is gone, landing nowhere) and whether it leaves a mark
// where it lands.
struct FAedirFlyingDrop
{
	FVector At = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	float Radius = 0.2f;
	float Age = 0.f;
	float Life = 4.f;
	bool bMist = false;
	bool bMarks = true;
};

// Every drop of blood in the air, drawn as one mesh: each drop drawn out along the way it flies, round at its front and
// pointed behind, the faster the longer; the mist apart in a see-through section of its own.
UCLASS()
class AAedirBloodFlight : public AActor
{
	GENERATED_BODY()

public:
	AAedirBloodFlight();

	// Draws the drops as they are now; StretchSeconds is how far back along its way each is drawn (its streak), TailShare
	// how long its pointed tail is at rest against its radius, MostStretch the longest it is drawn against its radius.
	void Draw(const TArray<FAedirFlyingDrop>& Drops, UMaterialInterface* DropLook, UMaterialInterface* MistLook, float StretchSeconds, float TailShare, float MostStretch);

private:
	UPROPERTY(VisibleAnywhere, Category="Aedir|Blood")
	TObjectPtr<UProceduralMeshComponent> Mesh;

	// How many drops each section has room for now (drops and mist): grown by doubling, so a frame only updates what is there.
	int32 Room[2] = { 0, 0 };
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
	bool bMist = false;
	bool bMarks = true;
};

UCLASS()
class AEDIR_API UAedirBloodSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// The most drops in the air at once; the oldest goes when a new one needs room.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="1"))
	int32 MaxDrops = 1200;

	// How many drops a cut throws out, back the way the blow came, and a stab.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FIntPoint CutDropsMinMax = FIntPoint(160, 240);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood")
	FIntPoint PunctureDropsMinMax = FIntPoint(20, 34);

	// Drops thrown by a blow are mostly a millimetre or so across (blood spatter from a blow measures 1 to 4 mm, finer in a
	// mist): each drop of a spray is this big (radius, cm) between the least and the most, many small and few large (its
	// share of the way up is a random number raised to DropSizeSkew).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops")
	FVector2D DropRadiusMinMaxCm = FVector2D(0.03f, 0.14f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="1"))
	float DropSizeSkew = 2.5f;

	// A few large drops in every spray, this share of its drops, this big (radius, cm), a little slower than the rest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0", ClampMax="1"))
	float LargeDropShare = 0.06f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops")
	FVector2D LargeDropRadiusMinMaxCm = FVector2D(0.18f, 0.3f);

	// A drop told only its size share (0 to 1) is this big at the least and at the most (radius, cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops")
	FVector2D SizedDropRadiusMinMaxCm = FVector2D(0.08f, 0.3f);

	// The fine mist a blow throws with its drops: this many specks per spray at full force, this big (radius, cm), hanging
	// this long (s), slowed by the air this much (share of their speed lost each second). The mist alone is see-through.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Mist")
	FIntPoint MistSpecksMinMax = FIntPoint(120, 220);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Mist")
	FVector2D MistRadiusMinMaxCm = FVector2D(0.008f, 0.02f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Mist")
	FVector2D MistLifeMinMaxSeconds = FVector2D(0.2f, 0.55f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Mist", meta=(ClampMin="0"))
	float MistDragPerSecond = 5.f;

	// How a drop is drawn in the air: a drop in flight is round, seen drawn out only as the eye or a camera blurs it, back
	// along its way as far as it goes in this long (s); its short tail this long against its radius when it hardly moves, at
	// most this many times its radius in all.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0"))
	float DropStretchSeconds = 0.002f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0"))
	float DropTailShare = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="1"))
	float DropMostStretch = 3.f;

	// A drop that has not landed by then is gone (s); the air slows a drop this much (share of its speed each second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0.1"))
	float DropLifeSeconds = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Drops", meta=(ClampMin="0"))
	float DropDragPerSecond = 0.05f;

	// Where a drop lands it leaves a stain: as wide as the drop spreads (a share of its radius, from a slow drop to one
	// landing at StainFastCmPerSec or faster), drawn out along the way it came by how flat it came in (the length is the
	// width over the sine of the angle it struck at, at most StainMostStretch times), with a tail on its far end the flatter
	// it came, up to StainTailShare of its width.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains")
	FVector2D StainSpreadMinMax = FVector2D(4.f, 7.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="1", Units="cm/s"))
	float StainFastCmPerSec = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="1"))
	float StainMostStretch = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="0"))
	float StainTailShare = 1.2f;

	// Blood on the ground and on walls is wet and bright when it lands and dries dark and dull over this many game hours.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Stains", meta=(ClampMin="0.01"))
	float StainDryGameHours = 1.5f;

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

	// How far to the sides of their way the drops of a spray go (degrees), and how wide they fan out across the way the blow
	// went and the skin faced (degrees to either side): a spray leaves a cut as a flat fan, not a bundle.
	UPROPERTY(EditAnywhere, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="60"))
	float SprayConeDegrees = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="80"))
	float SprayFanDegrees = 35.f;

	// A spray leaves over this long (s), not all in one moment: SprayFromWeaponShare of its drops off the weapon, the fist or
	// the thing that struck, along SprayWeaponSpreadCm of it to either side of where it struck, the rest out of the wound.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float SprayOverSeconds = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0", ClampMax="1"))
	float SprayFromWeaponShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood", meta=(ClampMin="0"))
	float SprayWeaponSpreadCm = 8.f;

	// The burst off the skin as a wound opens: how many drops, for the slightest and the worst, how fast they leave (cm/s),
	// how far to the sides (degrees), how big (radius, cm) and how long they are seen (s). They mark nothing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst")
	FIntPoint BurstDropsMinMax = FIntPoint(10, 34);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst")
	FVector2D BurstSpeedMinMax = FVector2D(25.f, 130.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst", meta=(ClampMin="0", ClampMax="90"))
	float BurstConeDegrees = 35.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst")
	FVector2D BurstDropRadiusMinMaxCm = FVector2D(0.03f, 0.1f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Blood|Burst")
	FVector2D BurstLifeMinMaxSeconds = FVector2D(0.12f, 0.3f);

	static constexpr int32 MaxSplats = 700;
	int32 GetSplatCount() const { return Splats.Num(); }
	int32 GetFlyingCount() const { return Flying.Num(); }
	// Three game days at Skyrim's pace, where a day passes in 72 real minutes.
	static constexpr float SplatLifetime = 3.f * 72.f * 60.f;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// A drop of blood thrown from Location; Size (0 to 1) how big it is between SizedDropRadiusMinMaxCm.
	void SpawnDrop(const FVector& Location, const FVector& Velocity, float Size = 1.f);
	// Outward: off the skin there.
	// Force (0 to 1): how much of the blood a blow throws out, and how fast, by how hard it came.
	// Body and BodyBone: what bleeds; Striker: the weapon, or the body with StrikerBone its fist, that struck it. Without them
	// the drops leave from where they are told.
	void SpawnSpray(const FVector& Location, const FVector& Direction, float Severity, EAedirWoundType Type, const FVector& Outward, float Force = 1.f,
		USceneComponent* Body = nullptr, FName BodyBone = NAME_None, USceneComponent* Striker = nullptr, FName StrikerBone = NAME_None);
	// A stain where blood landed: Radius (cm) as wide as it spread; Velocity how it came, which draws it out along its way
	// and gives it a tail by how flat it came (none, a round spot).
	void SpawnSplat(const FVector& Location, const FVector& Normal, float Radius, const FVector& Velocity = FVector::ZeroVector);
	bool IsBloodAt(const FVector& Location, float RadiusCm);
	// How many splats lie within RadiusCm of the place (each counted by its own size too): one drop is one, a pool many.
	int32 CountBloodAt(const FVector& Location, float RadiusCm) const;

private:
	void Throw(const FVector& Location, const FVector& Velocity, float Radius, bool bMist, bool bMarks, float Life = -1.f);
	void Fly(float DeltaTime);
	UMaterialInterface* GetDropMaterial();
	UMaterialInterface* GetMistMaterial();
	void PruneSplats();

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SplatMaterial;

	UPROPERTY(Transient)
	TObjectPtr<AAedirBloodFlight> Flight;

	TArray<FAedirSprayDrop> Waiting;
	TArray<FAedirFlyingDrop> Flying;
	// What wounds draw with (the blood and wound materials, the muscle and bones under the skin and their looks), loaded in
	// the background as the world begins and kept, so the first cut on a body does not wait for them to load.
	TSharedPtr<struct FStreamableHandle> WoundAssets;
	TArray<TWeakObjectPtr<UDecalComponent>> Splats;
	FRandomStream Random;
};
