#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirWindSubsystem.generated.h"

class UGroomAsset;
class UWindDirectionalSourceComponent;

// The wind on what hangs and burns: hair and beards, cloaks and loose cloth, the flames of fires and torches. It is the wind
// the grass and trees feel (UAedirFoliageSubsystem), so it builds up and dies down with the weather as they do, with gusts
// on top that come and go and turn it a little off its way.
UCLASS()
class AEDIR_API UAedirWindSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// The steady wind in metres a second at dead calm and in the wildest storm, on the weather's own measure.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Wind")
	FVector2D WindSpeedMinMax = FVector2D(0.5, 18.0);

	// How far a gust rises over the steady wind, or a lull falls under it, as a share of it: at calm and in a storm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Wind")
	FVector2D GustShareMinMax = FVector2D(0.3, 0.55);

	// Seconds from one gust to the next at calm and in a storm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Wind")
	FVector2D GustSecondsMinMax = FVector2D(7.0, 2.5);

	// How far a gust turns the wind off its way (degrees) at calm and in a storm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Wind")
	FVector2D GustTurnDegreesMinMax = FVector2D(14.0, 9.0);

	// The share of the wind's speed the air round hair strands moves at: hair is drawn far more by the head it grows on.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Wind", meta = (ClampMin = "0.0"))
	float HairWindShare = 0.3f;

	// The share of the wind's speed that blows on worn cloth.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Wind", meta = (ClampMin = "0.0"))
	float ClothWindShare = 1.f;

	// Seconds between looks for hair grown or cut since.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Wind", meta = (ClampMin = "0.1"))
	float HairLookSeconds = 1.f;

	// The steady wind, from dead calm (0) to the wildest storm (1).
	float GetWindShare() const { return Share; }

	// The wind now with its gust, on the same measure: what a flame leans by.
	float GetGustyShare() const { return GustyShare; }

	// The wind now, gust and all (cm/s).
	FVector GetWindVelocity() const { return Velocity; }

	static const UAedirWindSubsystem* Find(const UWorld* World);

private:
	struct FHairGroom
	{
		TWeakObjectPtr<UGroomAsset> Asset;
		// The air each of its groups was styled to hang in, given back when the game ends.
		TArray<FVector> StillAir;
	};

	void LookForHair();
	void BlowOnHair();
	void BlowOnCloth();
	void ForgetHair();
	void LogWind() const;

	UPROPERTY(Transient)
	TObjectPtr<AActor> ClothWindActor;

	UPROPERTY(Transient)
	TObjectPtr<UWindDirectionalSourceComponent> ClothWind;

	TArray<FHairGroom> Grooms;
	float HairLookLeft = 0.f;
	float GustPhase = 0.f;
	float Share = 0.f;
	float GustyShare = 0.f;
	float SpeedMetres = 0.f;
	FVector Velocity = FVector::ZeroVector;
	float LogLeft = 0.f;
};
