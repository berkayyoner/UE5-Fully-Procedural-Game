#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Combat/AedirDustPuff.h"
#include "AedirKnockBits.generated.h"

// How the bits knocked off one kind of fixed thing look and fly: how many at the least and the most, how big (cm, the
// longest side), how flat for their length, how fast they leave (cm/s), and their colour.
USTRUCT(BlueprintType)
struct FAedirKnockBitsLook
{
	GENERATED_BODY()

	FAedirKnockBitsLook() = default;
	FAedirKnockBitsLook(const FIntPoint& InCount, const FVector2D& InSize, float InFlat, const FVector2D& InSpeed, const FLinearColor& InColor)
		: CountMinMax(InCount), SizeCmMinMax(InSize), FlatShare(InFlat), SpeedMinMax(InSpeed), Color(InColor)
	{
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits")
	FIntPoint CountMinMax = FIntPoint(2, 8);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits")
	FVector2D SizeCmMinMax = FVector2D(0.3f, 1.2f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits", meta=(ClampMin="0.02", ClampMax="1"))
	float FlatShare = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits")
	FVector2D SpeedMinMax = FVector2D(80.f, 260.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits")
	FLinearColor Color = FLinearColor(0.2f, 0.14f, 0.08f);
};

// Bits knocked off a fixed thing by a fist, a head or a foot: flakes of bark off a tree, grit off stone, crumbs of earth off
// the ground. Thrown out of where it was struck, tumbling as they fall, lying a little while where they land, then gone.
// Seen only, never touched.
UCLASS(NotPlaceable, Transient)
class AEDIR_API AAedirKnockBits : public AActor
{
	GENERATED_BODY()

public:
	AAedirKnockBits();

	// Throws bits of what Ground is at Point, out along Normal; Strength 0 to 1 sets how many, how big and how fast. The number
	// thrown (none off metal or a body, or with too many in the world already).
	static int32 Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength, EAedirDustGround Ground);

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// Bark flakes off a trunk, grit off stone, crumbs off dry earth.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits")
	FAedirKnockBitsLook BarkLook = FAedirKnockBitsLook(FIntPoint(3, 12), FVector2D(0.5f, 2.2f), 0.18f, FVector2D(90.f, 320.f), FLinearColor(0.16f, 0.11f, 0.07f));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits")
	FAedirKnockBitsLook GritLook = FAedirKnockBitsLook(FIntPoint(3, 10), FVector2D(0.2f, 0.7f), 0.7f, FVector2D(140.f, 420.f), FLinearColor(0.42f, 0.41f, 0.38f));

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits")
	FAedirKnockBitsLook EarthLook = FAedirKnockBitsLook(FIntPoint(2, 9), FVector2D(0.3f, 1.1f), 0.7f, FVector2D(60.f, 220.f), FLinearColor(0.24f, 0.18f, 0.11f));

	// How much of its speed a bit keeps each second against the air, how fast it tumbles (turns a second, slowest and
	// fastest), how long it lies where it landed and then shrinks away (s), and how long it may fly before it is gone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits", meta=(ClampMin="0", ClampMax="1"))
	float KeptSpeedShare = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits")
	FVector2D SpinMinMax = FVector2D(2.f, 10.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits", meta=(ClampMin="0", Units="s"))
	float LieSeconds = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits", meta=(ClampMin="0.01", Units="s"))
	float FadeSeconds = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits", meta=(ClampMin="0.1", Units="s"))
	float MostFlightSeconds = 3.f;

	// No more than this many bits fly or lie in a world at once; past it a knock throws none.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Bits", meta=(ClampMin="0"))
	int32 MostLiveBits = 160;

private:
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> Pieces;

	// The shape and the material the bits are drawn with, held from the class's defaults so they are cooked with the game.
	UPROPERTY()
	TObjectPtr<class UStaticMesh> CubeShape;

	UPROPERTY()
	TObjectPtr<class UMaterialInterface> CubeMaterial;

	struct FAedirBit
	{
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FQuat Turn = FQuat::Identity;
		FVector SpinAxis = FVector::UpVector;
		float SpinSpeed = 0.f;
		FVector Size = FVector::OneVector;
		float Flight = 0.f;
		bool bLanded = false;
	};
	TArray<FAedirBit> Bits;
	float LandedFor = 0.f;
	bool bAllLanded = false;
	int32 Counted = 0;

	void Throw(const FVector& Point, const FVector& Normal, float Share, const FAedirKnockBitsLook& Kind);
	void StepBits(float DeltaSeconds);
};
