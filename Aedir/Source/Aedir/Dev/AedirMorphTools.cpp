#include "Dev/AedirMorphTools.h"

#include "Animation/MorphTarget.h"
#include "Engine/SkeletalMesh.h"

#if WITH_EDITOR
#include "MeshDescription.h"
#include "SkeletalMeshAttributes.h"
#include "StaticMeshOperations.h"
#endif

TArray<FVector> UAedirMorphTools::GetLodVertexPositions(USkeletalMesh* Mesh, int32 LodIndex)
{
	TArray<FVector> Positions;
#if WITH_EDITOR
	if (!Mesh || !Mesh->HasMeshDescription(LodIndex))
	{
		return Positions;
	}
	FMeshDescription Description;
	if (!Mesh->CloneMeshDescription(LodIndex, Description))
	{
		return Positions;
	}
	FSkeletalMeshConstAttributes Attributes(Description);
	const TVertexAttributesConstRef<FVector3f> VertexPositions = Attributes.GetVertexPositions();
	Positions.Reserve(Description.Vertices().Num());
	for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
	{
		Positions.Add(FVector(VertexPositions[Vertex]));
	}
#endif
	return Positions;
}

bool UAedirMorphTools::SetLodMorphTarget(USkeletalMesh* Mesh, int32 LodIndex, FName MorphName, const TArray<FVector>& Deltas)
{
#if WITH_EDITOR
	if (!Mesh || MorphName.IsNone() || !Mesh->HasMeshDescription(LodIndex))
	{
		return false;
	}
	FMeshDescription Description;
	if (!Mesh->CloneMeshDescription(LodIndex, Description) || Description.Vertices().Num() != Deltas.Num())
	{
		UE_LOG(LogTemp, Warning, TEXT("[AedirMorphTools] %s LOD %d: %d deltas for %d vertices"), *Mesh->GetName(), LodIndex, Deltas.Num(), Description.Vertices().Num());
		return false;
	}
	FSkeletalMeshAttributes Attributes(Description);
	if (Attributes.GetMorphTargetNames().Contains(MorphName))
	{
		Attributes.UnregisterMorphTargetAttribute(MorphName);
	}
	if (!Attributes.RegisterMorphTargetAttribute(MorphName, false))
	{
		return false;
	}
	TVertexAttributesRef<FVector3f> MorphDeltas = Attributes.GetVertexMorphPositionDelta(MorphName);
	int32 Index = 0;
	for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
	{
		MorphDeltas[Vertex] = FVector3f(Deltas[Index++]);
	}
	Mesh->CreateMeshDescription(LodIndex, MoveTemp(Description));
	USkeletalMesh::FCommitMeshDescriptionParams Params;
	Params.bMarkPackageDirty = true;
	return Mesh->CommitMeshDescription(LodIndex, Params);
#else
	return false;
#endif
}

bool UAedirMorphTools::SetLodVertexPositions(USkeletalMesh* Mesh, int32 LodIndex, const TArray<FVector>& Positions)
{
#if WITH_EDITOR
	if (!Mesh || !Mesh->HasMeshDescription(LodIndex))
	{
		return false;
	}
	FMeshDescription Description;
	if (!Mesh->CloneMeshDescription(LodIndex, Description) || Description.Vertices().Num() != Positions.Num())
	{
		UE_LOG(LogTemp, Warning, TEXT("[AedirMorphTools] %s LOD %d: %d positions for %d vertices"), *Mesh->GetName(), LodIndex, Positions.Num(), Description.Vertices().Num());
		return false;
	}
	FSkeletalMeshAttributes Attributes(Description);
	TVertexAttributesRef<FVector3f> VertexPositions = Attributes.GetVertexPositions();
	int32 Index = 0;
	for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
	{
		VertexPositions[Vertex] = FVector3f(Positions[Index++]);
	}
	// the normals and tangents follow the new shape (hard edges and texture seams kept as the description marks them)
	FStaticMeshOperations::ComputeTriangleTangentsAndNormals(Description);
	FStaticMeshOperations::ComputeTangentsAndNormals(Description, EComputeNTBsFlags::Normals | EComputeNTBsFlags::Tangents | EComputeNTBsFlags::WeightedNTBs);
	Mesh->CreateMeshDescription(LodIndex, MoveTemp(Description));
	USkeletalMesh::FCommitMeshDescriptionParams Params;
	Params.bMarkPackageDirty = true;
	return Mesh->CommitMeshDescription(LodIndex, Params);
#else
	return false;
#endif
}

bool UAedirMorphTools::FinishMorphTargets(USkeletalMesh* Mesh)
{
#if WITH_EDITOR
	if (!Mesh)
	{
		return false;
	}
	Mesh->Build();
	Mesh->PostEditChange();
	Mesh->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}

TArray<FName> UAedirMorphTools::GetMorphTargetNames(USkeletalMesh* Mesh)
{
	TArray<FName> Names;
	if (Mesh)
	{
		for (const UMorphTarget* Morph : Mesh->GetMorphTargets())
		{
			if (Morph)
			{
				Names.Add(Morph->GetFName());
			}
		}
	}
	return Names;
}
