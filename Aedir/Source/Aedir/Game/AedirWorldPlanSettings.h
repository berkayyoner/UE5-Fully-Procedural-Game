#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AedirWorldPlanSettings.generated.h"

// How the land is laid out and dressed from its own shape (AedirWorldPlan, UAedirWorldDresser): where rocks break out of
// the hills, where woods stand and how they thin at their edges. Every number the plan and the dresser read is here.
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Aedir World Plan"))
class AEDIR_API UAedirWorldPlanSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UAedirWorldPlanSettings& Get() { return *GetDefault<UAedirWorldPlanSettings>(); }

	// The land is dressed at the start of play (false leaves it as the level has it; aedir.DressWorld dresses it on demand).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan")
	bool bDressWorld = false;

	// Seed of every choice the plan makes; the same seed on the same land gives the same world.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan")
	int32 Seed = 52711;

	// Side of a square of the height grid the plan reads the land on (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan", meta=(ClampMin="1.0", Units="m"))
	float GridStepM = 4.f;

	// Kept clear of everything the plan places: the camp in the middle (m from the player start) and the stream's banks.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan", meta=(Units="m"))
	float CampClearM = 60.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan", meta=(Units="m"))
	float StreamClearM = 14.f;

	// ---- Rock outcrops: tors that break out of steep hillsides and crests in bands along the slope, never alone in a meadow.

	// Ground this steep or steeper can carry an outcrop (rise over run), and this much higher than the land around it
	// within OutcropCrestRadiusM counts as a crest that can carry one too (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops", meta=(ClampMin="0.0"))
	float OutcropMinSlope = 0.22f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops", meta=(Units="m"))
	float OutcropCrestRiseM = 3.5f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops", meta=(Units="m"))
	float OutcropCrestRadiusM = 40.f;

	// How many outcrops at most, and how far apart two must stand at the least (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops", meta=(ClampMin="0"))
	int32 OutcropCount = 34;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops", meta=(Units="m"))
	float OutcropSpacingM = 45.f;

	// Rocks in the band of one outcrop, and how long the band runs along the slope (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops")
	FIntPoint OutcropRocksMinMax = FIntPoint(4, 9);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops", meta=(Units="m"))
	FVector2D OutcropBandLengthMinMax = FVector2D(10.f, 26.f);

	// Scale of the biggest rock of an outcrop, and how much smaller the others get towards the ends of the band (share).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops")
	FVector2D OutcropMainScaleMinMax = FVector2D(1.6f, 2.8f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops")
	FVector2D OutcropSideShareMinMax = FVector2D(0.35f, 0.8f);

	// Share of a rock's height left buried, so it grows out of the hill instead of lying on it.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops")
	FVector2D OutcropBuriedShareMinMax = FVector2D(0.25f, 0.45f);

	// Share of the slope a rock leans with: bedrock follows the hill, a little.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops")
	float OutcropLeanWithSlope = 0.5f;

	// The scree under an outcrop: broken stones fanned out downhill of it, how many and how far (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops")
	FIntPoint OutcropScreeMinMax = FIntPoint(10, 26);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops", meta=(Units="m"))
	FVector2D OutcropScreeReachMinMax = FVector2D(3.f, 14.f);

	// Moss and low clumps at the foot and in the joints of each rock.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Outcrops")
	FIntPoint OutcropMossMinMax = FIntPoint(2, 6);

	// ---- Woods: they stand on the hills and the far ridges, in shapes the noise gives, thinning at their edges.

	// Size of the woods' shapes (m): the noise the wood cover is read from varies over about this distance.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods", meta=(Units="m"))
	float WoodNoiseScaleM = 170.f;

	// Cover from 0 to 1 starts at the first noise value and is full at the second; height over the plain adds to it (per m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods")
	FVector2D WoodNoiseEdgeMinMax = FVector2D(0.5f, 0.55f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods")
	float WoodRisePerM = 0.012f;

	// Trees stand this far apart in full wood and at its edge (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods", meta=(Units="m"))
	FVector2D WoodSpacingFullEdgeM = FVector2D(4.5f, 7.5f);

	// No trees are planted closer to the player start than this (m): the camp's own trees stand there.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods", meta=(Units="m"))
	float WoodClearM = 95.f;

	// Trees are not planted on ground steeper than this (rise over run).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods")
	float WoodMaxSlope = 0.7f;

	// The most trees the dresser plants: a cap on what the woods cost to draw.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods", meta=(ClampMin="0"))
	int32 WoodMaxTrees = 4500;

	// Tree size, as a scale of the model.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods")
	FVector2D WoodTreeScaleMinMax = FVector2D(0.8f, 1.25f);

	// Dead wood on the wood floor: fallen trunks, stumps and roots, per hundred trees.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods")
	float WoodDeadPerHundred = 9.f;

	// Lone trees out in the open land, and how far they keep from the woods (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods")
	int32 WoodLoneTrees = 40;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|WorldPlan|Woods", meta=(Units="m"))
	float WoodLoneClearM = 25.f;
};
