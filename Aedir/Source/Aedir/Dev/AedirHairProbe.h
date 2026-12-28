#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirHairProbe.generated.h"

// For tests: with aedir.HairProbeLog 1, every frame the simulated hair near the view is read back from the graphics card and
// logged: how far each strand's tip hangs from its root (mean and longest, against the styled hang), how fast the tips move
// about their roots and how fast the roots move, in cm per real second, with the frame's real and game time.
UCLASS()
class AEDIR_API UAedirHairProbe : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirHairProbe, STATGROUP_Tickables); }
	virtual void Deinitialize() override;
	// Paused hair is read too: it must stand still, and the first frame after a pause is measured against the last one in it.
	virtual bool IsTickableWhenPaused() const override { return true; }

	// Only hair this near the view (cm) is read.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Dev")
	float HairProbeRangeCm = 1500.f;

private:
	// Sets the thinning and shadow trial (aedir.HairNpcAutoLod, aedir.HairNpcShadow) on every NPC's groom, or undoes it.
	void TryNpcLod();
	bool bNpcTrialOn = false;

	// What is kept between frames for each groom, on the render thread.
	TMap<TWeakObjectPtr<class UGroomComponent>, TSharedPtr<struct FAedirHairProbeState, ESPMode::ThreadSafe>> States;
};
