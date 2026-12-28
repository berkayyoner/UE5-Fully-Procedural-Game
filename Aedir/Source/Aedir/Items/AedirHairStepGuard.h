#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirHairStepGuard.generated.h"

class UGroomComponent;

// Hair keeps calm through a hitch. After a long frame (a stall, a load) the body catches up with where it should be over the
// next few frames, the head darting a few cm in a hundredth of a second, and the strands, whose roots are yanked along, are
// pulled long and flung about for half a second. So on a long frame the hair is set back to its styled hang and held there
// while the body catches up, then the head's speed is handed to it again little by little, so it does not take up the
// walk at once as a jolt. A frame merely longer than the strands' own longest step has the head's speed scaled to the step,
// so the move over the whole frame is not read as a dart over the short step.
UCLASS()
class AEDIR_API UAedirHairStepGuard : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	// A frame at least this long (game seconds) is a hitch: the hair is set back to its hang. Far above a low frame rate's frame,
	// and at most the strands' longest step (0.125 s), so every frame longer than that step is a hitch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.0"))
	float HairHitchFrameSeconds = 0.1f;

	// How long (game seconds) after a hitch the hair is held in its hang while the body catches up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.0"))
	float HairHitchHoldSeconds = 0.15f;

	// Over how long (game seconds) after the hold the head's speed is handed to the hair again, from none to all.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Hair", meta = (ClampMin = "0.0"))
	float HairHitchEaseSeconds = 0.3f;

	// Holds every groom in its hang from the next frame for the hold, then eases it in, as after a hitch: for whoever jumps
	// the world or time at once (a pause let go, a teleport) and knows it before the hair would feel it.
	UFUNCTION(BlueprintCallable, Category = "Aedir|Hair")
	void HoldHair();

private:
	void BeforeTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);
	void RestoreAll();

	// A groom this has changed, with what it had before.
	struct FGuarded
	{
		TWeakObjectPtr<UGroomComponent> Hair;
		float LinearScale = 1.f;
		float AngularScale = 1.f;
		// What this set last, to tell whether someone else changed it meanwhile.
		float SetLinear = 1.f;
		float SetAngular = 1.f;
		bool bSetReset = false;
		// Game seconds left of holding the hair in its hang, then of handing the head's speed back.
		float HoldLeft = 0.f;
		float EaseLeft = 0.f;
	};
	TArray<FGuarded> Guarded;

	// Asked to hold every groom at the start of the next frame.
	bool bHoldAsked = false;

	FDelegateHandle TickHandle;
};
