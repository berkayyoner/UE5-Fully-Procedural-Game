#pragma once

#include "CoreMinimal.h"

class UWorld;

// The land read on a square grid: the ground's height at each corner, for the plan to find slopes, crests and flats.
struct AEDIR_API FAedirLandGrid
{
	FVector2D OriginCm = FVector2D::ZeroVector;
	float StepCm = 400.f;
	int32 SizeX = 0;
	int32 SizeY = 0;
	TArray<float> HeightCm;

	bool IsEmpty() const { return SizeX < 2 || SizeY < 2; }
	bool Contains(const FVector2D& Cm) const;
	// The ground's height between the corners around a point, and the way it faces there.
	float HeightAt(const FVector2D& Cm) const;
	FVector NormalAt(const FVector2D& Cm) const;
	// Rise over run of the ground at a point.
	float SlopeAt(const FVector2D& Cm) const;
	// How much higher a point stands than the mean of the ground in a ring around it (cm): crests are high, hollows low.
	float RiseOverRing(const FVector2D& Cm, float RadiusCm) const;
};

// One outcrop of rock: a band of rocks along the slope with its scree spilled downhill.
struct AEDIR_API FAedirPlanOutcrop
{
	FVector2D CenterCm = FVector2D::ZeroVector;
	// The way down the slope, level, and along it (the band's run).
	FVector2D DownhillDir = FVector2D(1.f, 0.f);
	float BandLengthCm = 1500.f;
	// Which family of rock it is made of (an index into the dresser's families).
	int32 Family = 0;
};

// A tree to stand: where, how big, and how deep in its wood (1 deep inside, 0 lone in the open).
struct AEDIR_API FAedirPlanTree
{
	FVector2D Cm = FVector2D::ZeroVector;
	float Scale = 1.f;
	float Cover = 1.f;
};

// What a plan is asked for when it dresses only the land round one place (the demo's village) rather than the whole land:
// how many outcrops and how far apart, how far out from the place, how gentle a slope still carries rock (1 as the settings
// say, lower for gentler), how many trees at most, and the ground that must be left clear.
struct AEDIR_API FAedirPlanAsk
{
	FVector2D FocusCm = FVector2D::ZeroVector;
	float ReachCm = 24000.f;
	int32 OutcropCount = 20;
	float OutcropSpacingCm = 3200.f;
	float Ease = 1.f;
	int32 MaxTrees = 1400;
	TFunction<bool(const FVector2D&)> KeepClear;

	bool Allows(const FVector2D& Cm) const { return FVector2D::Distance(Cm, FocusCm) <= ReachCm && !(KeepClear && KeepClear(Cm)); }
};

// Lays out the land from its own shape: the plan reads the heights and gives back where each thing goes, the same every
// time for the same land and seed. It places nothing; UAedirWorldDresser stands the things it plans.
namespace AedirWorldPlan
{
	// Reads the ground of every landscape in the world on the grid. False when the world has no landscape.
	AEDIR_API bool SampleLand(const UWorld* World, float StepCm, FAedirLandGrid& OutGrid);

	// The stream's line across the land and how far a point is from it, as the level's stream bed is cut (cm).
	AEDIR_API float StreamYAt(float XCm);
	AEDIR_API float StreamDistance(const FVector2D& Cm);

	// How much wood stands at a point, from 0 (open land) to 1 (deep wood). Start is the middle of the camp.
	AEDIR_API float WoodCover(const FAedirLandGrid& Grid, const FVector2D& Cm, const FVector2D& StartCm, float StartHeightCm);

	// Ask, when given, keeps the plan to the land round one place (see FAedirPlanAsk); without it the whole land is planned.
	AEDIR_API void PlanOutcrops(const FAedirLandGrid& Grid, const FVector2D& StartCm, int32 FamilyCount, TArray<FAedirPlanOutcrop>& Out, const FAedirPlanAsk* Ask = nullptr);
	AEDIR_API void PlanTrees(const FAedirLandGrid& Grid, const FVector2D& StartCm, const TArray<FAedirPlanOutcrop>& Outcrops, TArray<FAedirPlanTree>& Out, const FAedirPlanAsk* Ask = nullptr);
}
