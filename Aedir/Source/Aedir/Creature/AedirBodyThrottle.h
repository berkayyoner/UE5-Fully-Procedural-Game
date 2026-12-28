#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirBodyThrottle.generated.h"

class AAedirCreature;
struct FTickFunction;

// A standing body far from the camera that has not been drawn for a moment thinks less often: its own tick and its components'
// (its mind, gait, balance and the rest) run a few times a second instead of every frame. Its skeleton, its movement and its
// physics keep every frame, so it moves and falls as before. Seen again, or come within the distance, it is back to every
// frame at once, in the same frame it is found drawn; the player's body is never slowed.
UCLASS()
class AEDIR_API UAedirBodyThrottle : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirBodyThrottle, STATGROUP_Tickables); }

	// Distance from the camera in cm: a slowed body thinks every frame again nearer than X, and an unseen one is slowed only
	// beyond Y. The gap keeps a body at the edge from switching back and forth.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Performance", meta = (ClampMin = "0.0"))
	FVector2D BodyThrottleDistanceMinMax = FVector2D(3600.f, 4000.f);

	// A body walking or meant to walk is not slowed: its steps are asked for in its own ticks, and the movement takes them
	// frame by frame, so slowed it would walk only in the frames it thought in. Below this speed (cm/s) with nothing asked
	// for, it counts as standing.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Performance", meta = (ClampMin = "0.0"))
	float BodyThrottleStillSpeedCm = 10.f;

	// How long a far body must have gone undrawn (shadows aside) before it thinks less often.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Performance", meta = (ClampMin = "0.0"))
	float BodyThrottleUnseenSeconds = 0.5f;

	// A body new in the world thinks every frame this long, while it stands up and is let into its physics.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Performance", meta = (ClampMin = "0.0"))
	float BodyThrottleSettleSeconds = 3.f;

	// How often a far, unseen body thinks.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Performance", meta = (ClampMin = "0.0"))
	float BodyThrottleTickSeconds = 0.1f;

	// How many bodies now think less often.
	int32 GetThrottledCount() const { return Throttled.Num(); }

private:
	struct FSlowedTick
	{
		// The tick slowed, its owner kept so that a destroyed one is passed over, and its interval before.
		TWeakObjectPtr<UObject> Owner;
		FTickFunction* Tick = nullptr;
		float Before = 0.f;
		float Set = 0.f;
	};

	void Slow(AAedirCreature& Body);
	void Restore(TArray<FSlowedTick>& Ticks);
	void RestoreAll();

	TMap<TWeakObjectPtr<AAedirCreature>, TArray<FSlowedTick>> Throttled;
};
