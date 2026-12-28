#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AedirMorphTools.generated.h"

class USkeletalMesh;

// Editor helpers for writing morph targets onto a built skeletal mesh from editor Python. The MetaHuman build writes the
// body's mesh afresh each time, so the strength morph (the thin body to the strong one) is put back by a script after
// every build. Positions and deltas follow the order of the LOD's mesh description vertices. In builds without the
// editor these do nothing and report failure.
UCLASS()
class AEDIR_API UAedirMorphTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// The LOD's mesh description vertex positions (cm, mesh space), in vertex order. Empty when the LOD has no description.
	UFUNCTION(BlueprintCallable, Category="Aedir|Morph")
	static TArray<FVector> GetLodVertexPositions(USkeletalMesh* Mesh, int32 LodIndex);

	// Writes (or replaces) a morph target on one LOD: one position delta per mesh description vertex. Its normals are left
	// to the mesh build to work out from the moved shape. Call FinishMorphTargets once every LOD is written.
	UFUNCTION(BlueprintCallable, Category="Aedir|Morph")
	static bool SetLodMorphTarget(USkeletalMesh* Mesh, int32 LodIndex, FName MorphName, const TArray<FVector>& Deltas);

	// Moves the LOD's mesh description vertices to new positions (one per vertex, mesh space, cm), keeping everything else:
	// the bony relief sculpted into the thin body after its build. Call FinishMorphTargets once every LOD is written.
	UFUNCTION(BlueprintCallable, Category="Aedir|Morph")
	static bool SetLodVertexPositions(USkeletalMesh* Mesh, int32 LodIndex, const TArray<FVector>& Positions);

	// As SetLodVertexPositions, but the normals the mesh was made with are kept and only turned by as much as the surface
	// turns: where nothing moves nothing changes. How far it turns is read from TurnFrom and TurnTo, the surface's normals
	// before and after at each vertex; given alike to two meshes that meet at a seam, they stay smooth across it. Both
	// empty, it is worked out from the mesh's own triangles.
	UFUNCTION(BlueprintCallable, Category="Aedir|Morph")
	static bool SetLodVertexPositionsKeepNormals(USkeletalMesh* Mesh, int32 LodIndex, const TArray<FVector>& Positions, const TArray<FVector>& TurnFrom, const TArray<FVector>& TurnTo);

	// Rebuilds the mesh with the morph targets written by SetLodMorphTarget and marks it to be saved.
	UFUNCTION(BlueprintCallable, Category="Aedir|Morph")
	static bool FinishMorphTargets(USkeletalMesh* Mesh);

	// The morph target names the mesh carries.
	UFUNCTION(BlueprintCallable, Category="Aedir|Morph")
	static TArray<FName> GetMorphTargetNames(USkeletalMesh* Mesh);
};
