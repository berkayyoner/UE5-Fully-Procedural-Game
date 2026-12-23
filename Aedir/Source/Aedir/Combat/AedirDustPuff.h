#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "AedirDustPuff.generated.h"

struct FHitResult;

// What a blow or a knock lands on, as far as the dust it throws goes: dry ground or a thing gives the most, a body less,
// wood less again, stone only a little.
UENUM(BlueprintType)
enum class EAedirDustGround : uint8
{
	Dry,
	Body,
	Wood,
	Stone
};

// How a puff looks: how long it lasts, how many specks, how big they start and grow to (cm), how fast they are thrown
// (cm/s), how quickly the air stops them, how thick and what colour.
USTRUCT(BlueprintType)
struct FAedirDustLook
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0.05", Units="s"))
	float LifeSeconds = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="1"))
	int32 Specks = 7;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0", Units="cm"))
	float StartSizeCm = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0", Units="cm"))
	float EndSizeCm = 26.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0"))
	float ThrowSpeed = 140.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0"))
	float Drag = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0", ClampMax="1"))
	float Opacity = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust")
	FLinearColor Color = FLinearColor(0.32f, 0.29f, 0.24f);
};

// A small puff of dust knocked off a body by a solid blow or off the ground by a step: a few soft specks thrown out,
// spreading, growing and fading out within a moment. Seen only, never touched.
UCLASS(NotPlaceable, Transient)
class AEDIR_API AAedirDustPuff : public AActor
{
	GENERATED_BODY()

public:
	AAedirDustPuff();

	// Throws a puff at Point, out along Normal; Strength 0 to 1 sets how much.
	static void Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength);
	// The same, looking as asked rather than as a blow's puff does.
	static void Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength, const FAedirDustLook& Look);

	// A blow or a knock of EnergyJoules from Source puffs dust here, on this machine only: none below JoulesMinMax.X, the
	// most at JoulesMinMax.Y, and nothing while Source puffed a moment before. True if a puff was thrown.
	static bool Knock(UWorld* World, const UObject* Source, const FVector& Point, const FVector& Normal, float EnergyJoules, const FVector2D& JoulesMinMax, const TCHAR* What);

	// How strong a puff a blow of EnergyJoules throws, 0 to 1; false below JoulesMinMax.X.
	static bool StrengthFromJoules(float EnergyJoules, const FVector2D& JoulesMinMax, float& OutStrength);

	// Whether Source may puff again now, taking the turn if it may: once in SourceCooldownSeconds.
	static bool ClaimSource(UWorld* World, const UObject* Source);

	// What the hit landed on, and the share of a blow's energy that comes off it as dust.
	static EAedirDustGround GroundOf(const FHitResult& Hit);
	static float GroundShare(EAedirDustGround Ground);

	// Logs every puff thrown or held back, and why (aedir.DustLog).
	static bool IsLogging();

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// A blow's puff at full strength.
	UPROPERTY(EditAnywhere, Category="Aedir|Dust")
	FAedirDustLook Look;

	// At night a puff is this much as thick and as bright as by day, so it does not stand out lit in the dark; between dusk
	// and full day it goes over by the daylight.
	UPROPERTY(EditAnywhere, Category="Aedir|Dust", meta=(ClampMin="0", ClampMax="1"))
	float NightOpacityShare = 0.15f;

	UPROPERTY(EditAnywhere, Category="Aedir|Dust", meta=(ClampMin="0", ClampMax="1"))
	float NightColorShare = 0.3f;

	// No more than this many puffs hang in the air at once in a world; past it a new one is not thrown.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="1"))
	int32 MaxLivePuffs = 24;

	// One body, item or blow puffs at most once in this long: a blade sliding on the ground or a body rolling in a fall
	// does not throw a cloud every frame.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0", Units="s"))
	float SourceCooldownSeconds = 0.12f;

	// The share of a blow's energy that comes off as dust from a body, from wood and from stone; dry ground or any other
	// thing gives all of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0", ClampMax="1"))
	float BodyDustShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0", ClampMax="1"))
	float WoodDustShare = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Dust", meta=(ClampMin="0", ClampMax="1"))
	float StoneDustShare = 0.25f;

private:
	void Begin(const FVector& Normal, float Strength);

	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> Puffs;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> Material;

	float DaylightOpacity = 1.f;
	TArray<FVector> Places;
	TArray<FVector> Speeds;
	TArray<float> Sizes;
	float Age = 0.f;
	float Amount = 1.f;
	bool bCounted = false;
};

// The puffs of one world: how many hang in the air now, and when each source last threw one.
UCLASS()
class AEDIR_API UAedirDustSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	int32 LivePuffs = 0;
	int32 PuffsThrown = 0;
	int32 PuffsHeldBack = 0;
	TMap<FObjectKey, double> LastPuffTime;
};
