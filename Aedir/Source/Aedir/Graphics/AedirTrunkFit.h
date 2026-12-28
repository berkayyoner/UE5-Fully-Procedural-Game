#pragma once

#include "CoreMinimal.h"

class USkeletalMesh;

// The round of a tree's drawn trunk at one height, in the model's own frame (cm): where its middle stands, how far out the
// bark lies each way round it (the first way along the model's forward, then on round about up), and their mean.
struct FAedirTrunkRing
{
	float Height = 0.f;
	FVector2D Middle = FVector2D::ZeroVector;
	TArray<float> Reach;
	float Radius = 0.f;
};

// The drawn trunks of the tree models, measured from their bark in the editor (the AedirBakeTrunkRings commandlet) and
// built into the game as a table: a ring every so high from the ground up. The game reads only the table, the editor and a
// packaged game alike.
class AEDIR_API FAedirTrunkFit
{
public:
	// The baked rings of the model's trunk; null for a model not in the table.
	static const TArray<FAedirTrunkRing>* FindRings(const USkeletalMesh* Model);

	// How far out the bark lies at a height in the model's frame, the way given (radians round from the model's forward),
	// and where the trunk's middle is there, between the rings either side of it.
	static float ReachAt(const TArray<FAedirTrunkRing>& Rings, float Height, float Angle, FVector2D& OutMiddle);
};
