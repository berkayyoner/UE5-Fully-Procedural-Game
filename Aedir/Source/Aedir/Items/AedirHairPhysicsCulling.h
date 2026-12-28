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

	// The part of an NPC's strands drawn: X of them with its hair this small on screen or smaller, Y (all) with it this large
	// or larger. Size is the hair's height against the view's, so it follows the distance and the zoom. About 0.37 at 1.6 m,
	// 0.13 at 4.5 m, 0.05 at 12 m. The player's own hair is always drawn whole.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	FVector2D HairNpcStrandShareMinMax = FVector2D(0.04f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	FVector2D HairNpcScreenSizeMinMax = FVector2D(0.05f, 0.35f);

	// How the part drawn falls between the two sizes: 1 evenly, more keeps the full hair for close by.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.1"))
	float HairNpcShareFalloff = 1.75f;

	// How often every NPC's hair is sorted into swinging and still.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.02"))
	float HairPhysicsCheckSeconds = 0.1f;

	// How many grooms now hang still.
	int32 GetStilledCount() const { return Stilled.Num(); }

private:
	void Sort();
	void RestoreAll();

	// Draws fewer of an NPC's strands the smaller its hair is on screen.
	void ThinNpcHair();
	void ThinOne(UGroomComponent* Hair) const;
	static void ThinOff(UGroomComponent* Hair);

	// The grooms this has stilled.
	TSet<TWeakObjectPtr<UGroomComponent>> Stilled;

	// The grooms drawn with fewer strands by this.
	TSet<TWeakObjectPtr<UGroomComponent>> Thinned;

	FTimerHandle SortTimer;
};
