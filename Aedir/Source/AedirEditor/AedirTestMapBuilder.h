#pragma once

#include "CoreMinimal.h"

class UPackage;

namespace AedirTestMap
{
	// The one landscape master material: six paint layers, each with its base colour, normal, roughness, displacement,
	// ambient occlusion and metallic maps as parameters, blended by their heights where painted, with Nanite displacement.
	void BuildLandscapeMaterial(TArray<UPackage*>& ToSave);

	// Sets how far the ground's heights lift it in the saved landscape material, leaving the rest of it as it is.
	void FixLandscapeDisplacement(TArray<UPackage*>& ToSave);
	// Each ground layer read twice at the one same size, the mixed height as high as one alone, in the landscape material as
	// it stands.
	void FixLandscapeCode(TArray<UPackage*>& ToSave);

	// The test level: rolling land around a flat clearing and a stream bed, painted with a first pass of the layers, the sky
	// and light, and everything that stands on it saved in the level so it can be edited there.
	void BuildLevel();

	// How far a point, in metres from the middle of the land, is from the stream.
	float TestStreamDistance(float X, float Y);
}
