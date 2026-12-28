#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirHairPhysicsCulling.generated.h"

class UGroomComponent;

// Hair the player cannot tell apart from still hair does not swing: an NPC's hair keeps its styled hang, going with the
// head, while the NPC is farther from the camera than the far end of the distance pair below, or nearer but out of sight for
// a moment. It swings again once nearer than the near end and in sight, starting afresh from how it hangs then, so it does
// not fling out from all the head moved meanwhile. The player's own hair always swings. Only hair whose swing was on is let
// go of, and only hair this let go of is started again. With many NPCs about, only the nearest few keep their hair swinging.
UCLASS()
class AEDIR_API UAedirHairPhysicsCulling : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	// Distance from the camera in cm: an NPC's hair swings again nearer than X and stops beyond Y. The gap keeps hair at the
	// edge from switching back and forth.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.0"))
	FVector2D HairPhysicsOffDistanceMinMax = FVector2D(1200.f, 1500.f);

	// A nearer NPC's hair stops once the NPC has not been drawn for this long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.0"))
	float HairPhysicsUnseenSeconds = 0.5f;

	// NPCs counted nearest first among those near and in sight: hair past place Y stops swinging, and swings again only once
	// within the first X, so NPCs swapping places at the edge do not switch it back and forth. The player's hair always swings.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0"))
	FIntPoint HairSimNpcCountMinMax = FIntPoint(4, 6);

	// How often every NPC's hair is sorted into swinging and still.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.02"))
	float HairPhysicsCheckSeconds = 0.1f;

	// How many grooms now hang still.
	int32 GetStilledCount() const { return Stilled.Num(); }

private:
	void Sort();
	void RestoreAll();

	// The grooms this has stilled.
	TSet<TWeakObjectPtr<UGroomComponent>> Stilled;

	FTimerHandle SortTimer;
};
