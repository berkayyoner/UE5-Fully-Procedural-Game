#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AedirWaitSettings.generated.h"

// The wait dial (U): how far it turns, how fast the hours then run, and when waiting is refused.
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Aedir Wait"))
class AEDIR_API UAedirWaitSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	// The shortest and the longest wait the dial can be turned to (game hours).
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait")
	FVector2D WaitHoursMinMax = FVector2D(1.f, 24.f);

	// The dial clicks to this many game hours, by drag, wheel or key alike.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0.25, ClampMax=6))
	float HourStep = 1.f;

	// The wait the dial shows when it opens (game hours).
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0))
	float StartWaitHours = 1.f;

	// How quickly the pointer follows the hour it is turned to (per second).
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=1))
	float PointerFollowSpeed = 14.f;

	// Real seconds the hours take to run past: the shortest wait takes the first, the longest the second, in proportion between.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait")
	FVector2D SkipRealSecondsMinMax = FVector2D(2.5f, 9.f);

	// Seconds the dial takes to come up and to go away.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0.05))
	float FadeInSeconds = 0.35f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0.05))
	float FadeOutSeconds = 0.6f;

	// How dark the world behind the dial is while choosing, and while the hours run (so the sky shows through).
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0, ClampMax=1))
	float ChoosingVeil = 0.62f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0, ClampMax=1))
	float SkippingVeil = 0.12f;

	// While the hours run, the dial draws back to this size and lets the sky be seen over it.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0.3, ClampMax=1))
	float SkippingDialScale = 0.62f;

	// The dial's radius at a 1080 pixel high screen.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=120, ClampMax=480))
	float DialRadius = 300.f;

	// A living enemy closer than this refuses the wait, and breaks it off once it comes this close (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0))
	float EnemyNearCm = 2500.f;

	// Bodies (hunger, thirst, blood, health, wounds) catch up on the hours gone by in steps of this many seconds of
	// their own time, at most so many steps each frame.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=1, ClampMax=300))
	float CatchUpStepSeconds = 20.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=1))
	int32 CatchUpStepsPerFrame = 24;

	// While waiting, hunger and thirst may fall slower than on one's feet: with this set, at WaitNeedsRateShare of their usual rate.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait")
	bool bSlowNeedsWhileWaiting = false;

	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0, ClampMax=1))
	float WaitNeedsRateShare = 0.35f;

	// A wait may not run hunger or thirst down below this (points of 100): the dial stops at the hour where the first of them
	// would reach it, so the body is never left to starve or die of thirst in its sleep.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0, ClampMax=100))
	float WaitNeedsFloor = 5.f;

	// A weather change that comes during the wait takes this many real seconds to blow in, so it is seen in the sky.
	UPROPERTY(Config, EditAnywhere, BlueprintReadOnly, Category="Aedir|Wait", meta=(ClampMin=0.1))
	float SkipWeatherTransitionSeconds = 1.5f;
};
