#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "AedirMeshPointsCommandlet.generated.h"

UCLASS()
class UAedirMeshPointsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UAedirMeshPointsCommandlet();

	// -Mesh= a skeletal mesh, -Lod= its level (0). -Info: its levels and how each is made. -Dump=<file>: the level's points
	// as it was brought in (one "x y z" line each, in order). -Set=<file>: the same lines, moved, written back over the
	// points in that order; everything else (triangles, UVs, weights, material slots, bones) is kept, the mesh rebuilt
	// and saved.
	virtual int32 Main(const FString& Params) override;
};
