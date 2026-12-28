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

bool UAedirMorphTools::SetLodVertexPositionsKeepNormals(USkeletalMesh* Mesh, int32 LodIndex, const TArray<FVector>& Positions, const TArray<FVector>& TurnFrom, const TArray<FVector>& TurnTo)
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
	// Vertices split at a texture seam count as one point, so the seam does not open in the shading.
	constexpr float WeldPerCm = 1000.f;
	TMap<FIntVector, int32> Welded;
	TArray<int32> PointOf;
	PointOf.SetNumZeroed(Description.Vertices().GetArraySize());
	for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
	{
		const FVector3f At = VertexPositions[Vertex] * WeldPerCm;
		const FIntVector Key(FMath::RoundToInt(At.X), FMath::RoundToInt(At.Y), FMath::RoundToInt(At.Z));
		PointOf[Vertex.GetValue()] = Welded.FindOrAdd(Key, Welded.Num());
	}
	const auto SurfaceNormals = [&Description, &VertexPositions, &PointOf, &Welded]()
	{
		TArray<FVector3f> Normals;
		Normals.SetNumZeroed(Welded.Num());
		for (const FTriangleID Triangle : Description.Triangles().GetElementIDs())
		{
			const TArrayView<const FVertexID> Corners = Description.GetTriangleVertices(Triangle);
			const FVector3f Area = FVector3f::CrossProduct(VertexPositions[Corners[1]] - VertexPositions[Corners[0]], VertexPositions[Corners[2]] - VertexPositions[Corners[0]]);
			for (const FVertexID Corner : Corners)
			{
				Normals[PointOf[Corner.GetValue()]] += Area;
			}
		}
		return Normals;
	};
	TArray<FVector3f> Before = SurfaceNormals();
	int32 Index = 0;
	for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
	{
		VertexPositions[Vertex] = FVector3f(Positions[Index++]);
	}
	TArray<FVector3f> After = SurfaceNormals();
	if (TurnFrom.Num() == Positions.Num() && TurnTo.Num() == Positions.Num())
	{
		Index = 0;
		for (const FVertexID Vertex : Description.Vertices().GetElementIDs())
		{
			Before[PointOf[Vertex.GetValue()]] = FVector3f(TurnFrom[Index]);
			After[PointOf[Vertex.GetValue()]] = FVector3f(TurnTo[Index]);
			++Index;
		}
	}
	TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tangents = Attributes.GetVertexInstanceTangents();
	for (const FVertexInstanceID Instance : Description.VertexInstances().GetElementIDs())
	{
		const int32 Point = PointOf[Description.GetVertexInstanceVertex(Instance).GetValue()];
		const FVector3f Old = Before[Point].GetSafeNormal();
		const FVector3f New = After[Point].GetSafeNormal();
		if (Old.IsZero() || New.IsZero() || Old.Equals(New, UE_KINDA_SMALL_NUMBER))
		{
			continue;
		}
		const FQuat4f Turn = FQuat4f::FindBetweenNormals(Old, New);
		Normals[Instance] = Turn.RotateVector(Normals[Instance]);
		Tangents[Instance] = Turn.RotateVector(Tangents[Instance]);
	}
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
