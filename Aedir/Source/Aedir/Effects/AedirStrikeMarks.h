#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirStrikeMarks.generated.h"

class AAedirItemActor;
struct FHitResult;

// What a weapon's blow leaves to be seen besides the dust: sparks off steel struck on stone or on steel, chips of wood off a
// blade biting into wood and the cut it leaves there, a scrape on iron, and nicks in a steel edge where it met stone or
// steel, which stay with the blade. Per blow only; nothing here runs between blows but the sparks and chips still in the
// air or lying about.
UCLASS()
class AEDIR_API UAedirStrikeMarks : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// A held weapon struck the world (no body) at Hit, coming into it at IntoSpeed (cm/s) with EnergyJoules behind it.
	static void WorldStrike(const AAedirItemActor* Item, const FHitResult& Hit, float IntoSpeed, float EnergyJoules);

	// Two weapons struck into each other at Point, the way Normal, with EnergyJoules behind the one that came on: each steel
	// edge takes a nick there.
	static void BladesMeet(const AAedirItemActor* Item, const AAedirItemActor* OtherItem, const FVector& Point, const FVector& Normal, float EnergyJoules);

	// Logs each blow's marks, how many sparks and chips, and the time spent on them each second (aedir.StrikeLog).
	static bool IsLogging();

	// The time the sparks, chips and nicks took this frame, counted toward the second's total.
	static void CountWork(const UWorld* World, double Seconds);

	// The sprays of chips still lying about, oldest first.
	const TArray<TWeakObjectPtr<AActor>>& GetChipSprays() const { return ChipSprays; }

	// The cuts in wood and scrapes on iron still on the world, oldest first.
	const TArray<TWeakObjectPtr<class UDecalComponent>>& GetCuts() const { return Cuts; }

	// Keeps a new cut or scrape among those on the world, the oldest past MostCuts taken away.
	void KeepCut(class UDecalComponent* Cut);

	// Keeps a new spray of chips among those lying about, the oldest past MostChipSprays taken away.
	void KeepChipSpray(AActor* Spray);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// Steel on stone throws sparks from the least energy to the most at the greatest (J).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0"))
	FVector2D SparkJoulesMinMax = FVector2D(15.0, 160.0);

	// Sparks off stone are this many times longer and wider than those of two blades meeting: torn off a rough face by a
	// whole swing, they burn longer, and a thin short streak is lost against a sunlit wall.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0.1"))
	float StoneSparkSizeTimes = 2.5f;

	// A blade biting into wood throws chips from the least energy to the most at the greatest (J).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0"))
	FVector2D ChipJoulesMinMax = FVector2D(10.0, 160.0);

	// An edge struck on stone or steel is nicked from the least energy, the nick growing to its largest at the greatest (J).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0"))
	FVector2D NotchJoulesMinMax = FVector2D(35.0, 220.0);

	// How long a nick is along the edge, the least and the largest (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0.05", Units="cm"))
	FVector2D NotchSizeCmMinMax = FVector2D(0.5, 1.6);

	// A nick is only made on the blade within this far of the place struck (cm); farther, the blow met something else.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0", Units="cm"))
	float NotchMostOffBladeCm = 6.f;

	// No more than this many chip sprays lie about at once in a world; a new one past it takes the oldest's place.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="1"))
	int32 MostChipSprays = 16;

	// A blade biting into wood cuts it from the least energy, the cut longest at the greatest (J).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0"))
	FVector2D WoodCutJoulesMinMax = FVector2D(10.0, 200.0);

	// How long the cut is along the edge that bit, the least and the longest (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0.1", Units="cm"))
	FVector2D WoodCutLengthCmMinMax = FVector2D(2.5, 11.0);

	// How deep the edge bites, the least and the deepest (cm): by the blow's energy and how square on it came, a glancing
	// blow only scoring the face.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0", Units="cm"))
	FVector2D WoodCutDepthCmMinMax = FVector2D(0.2, 3.5);

	// How wide the cut lies open on the face, from the shallowest bite to the deepest (cm): the wood is split apart by the
	// wedge of the blade as deep as it went.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0.05", Units="cm"))
	FVector2D WoodCutWidthCmMinMax = FVector2D(0.3, 1.5);

	// The fibre laid bare inside a cut, and the crushed bark of its lips.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks")
	FLinearColor WoodCutInner = FLinearColor(0.62f, 0.5f, 0.32f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks")
	FLinearColor WoodCutRim = FLinearColor(0.11f, 0.075f, 0.04f);

	// How rough the fibre inside a cut is and the crushed bark of its lips, how strongly the grain streaks the fibre, and how
	// thin the cut lies in the crushed bark round it (the larger, the narrower that rim beside it).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0", ClampMax="1"))
	FVector2D WoodCutRoughness = FVector2D(0.85, 0.95);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0", ClampMax="1"))
	float WoodCutGrain = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="1"))
	float WoodCutSquash = 2.5f;

	// Steel striking iron is scraped across it from the least energy, the scrape longest at the greatest (J).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0"))
	FVector2D MetalScrapeJoulesMinMax = FVector2D(15.0, 180.0);

	// How long a scrape on iron is along the swing, the least and the longest (cm), and how wide (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0.1", Units="cm"))
	FVector2D MetalScrapeLengthCmMinMax = FVector2D(1.5, 7.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0.02", Units="cm"))
	FVector2D MetalScrapeWidthCmMinMax = FVector2D(0.12, 0.4);

	// The bright metal under the iron's dark skin, and the scuffed rim round it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks")
	FLinearColor MetalScrapeInner = FLinearColor(0.75f, 0.75f, 0.78f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks")
	FLinearColor MetalScrapeRim = FLinearColor(0.05f, 0.05f, 0.055f);

	// How rough the bright metal of a scrape is and its scuffed rim, and how thin it lies in that rim.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0", ClampMax="1"))
	FVector2D MetalScrapeRoughness = FVector2D(0.45, 0.6);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="1"))
	float MetalScrapeSquash = 3.f;

	// Sparks off steel struck on iron are this many times the size of those of two blades meeting.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0.1"))
	float MetalSparkSizeTimes = 1.f;

	// How far a cut or a scrape is laid into and out of the face struck (cm): enough to lie on a round trunk, little enough
	// not to smear over the next face round a corner.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0.2", Units="cm"))
	float CutThroughCm = 1.5f;

	// How long a cut or a scrape stays on the thing struck (s), and the last seconds of that over which it fades.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="1", Units="s"))
	float CutSeconds = 1800.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="0", Units="s"))
	float CutFadeSeconds = 30.f;

	// No more than this many cuts and scrapes lie on the world at once; a new one past it takes the oldest's place.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|StrikeMarks", meta=(ClampMin="1"))
	int32 MostCuts = 96;

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> Preloaded;

	TArray<TWeakObjectPtr<AActor>> ChipSprays;
	TArray<TWeakObjectPtr<class UDecalComponent>> Cuts;
	double WorkSeconds = 0.0;
	int32 WorkFrames = 0;
	int32 ShotBlow = 0;
	int32 ShotsLeft = 0;
	int32 ShotTaken = 0;
	float ShotWait = 0.f;
	float LogClock = 0.f;
};
