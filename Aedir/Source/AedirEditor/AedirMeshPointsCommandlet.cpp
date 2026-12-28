#include "AedirMeshPointsCommandlet.h"

#include "AedirEditor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "SkeletalMeshAttributes.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

UAedirMeshPointsCommandlet::UAedirMeshPointsCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UAedirMeshPointsCommandlet::Main(const FString& Params)
{
	FString MeshPath;
	FParse::Value(*Params, TEXT("Mesh="), MeshPath);
	int32 Lod = 0;
	FParse::Value(*Params, TEXT("Lod="), Lod);
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *MeshPath);
	if (!Mesh)
	{
		UE_LOG(LogAedirEditor, Error, TEXT("No skeletal mesh at %s"), *MeshPath);
		return 1;
	}
	if (FParse::Param(*Params, TEXT("Info")))
	{
		for (int32 Level = 0; Level < Mesh->GetLODNum(); ++Level)
		{
			const FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(Level);
			const FMeshDescription* Source = Mesh->HasMeshDescription(Level) ? Mesh->GetMeshDescription(Level) : nullptr;
			UE_LOG(LogAedirEditor, Display, TEXT("[MeshPoints] %s LOD %d: source points %d, reduced %d from LOD %d (triangles %.3f)"), *Mesh->GetName(), Level,
				Source ? Source->Vertices().Num() : -1, Info && Info->bHasBeenSimplified ? 1 : 0, Info ? Info->ReductionSettings.BaseLOD : -1,
				Info ? Info->ReductionSettings.NumOfTrianglesPercentage : 0.f);
		}
		return 0;
	}
	FMeshDescription* Source = Mesh->HasMeshDescription(Lod) ? Mesh->GetMeshDescription(Lod) : nullptr;
	if (!Source)
	{
		UE_LOG(LogAedirEditor, Error, TEXT("%s has no source mesh at LOD %d"), *Mesh->GetName(), Lod);
		return 1;
	}
	FSkeletalMeshAttributes Attributes(*Source);
	TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
	FString DumpFile;
	if (FParse::Value(*Params, TEXT("Dump="), DumpFile))
	{
		TArray<FString> Lines;
		for (const FVertexID Vertex : Source->Vertices().GetElementIDs())
		{
			const FVector3f P = Positions[Vertex];
			Lines.Add(FString::Printf(TEXT("%.6f %.6f %.6f"), P.X, P.Y, P.Z));
		}
		const bool bDone = FFileHelper::SaveStringArrayToFile(Lines, *DumpFile);
		UE_LOG(LogAedirEditor, Display, TEXT("[MeshPoints] %s LOD %d: %d points written to %s (%d)"), *Mesh->GetName(), Lod, Lines.Num(), *DumpFile, bDone ? 1 : 0);
		return bDone ? 0 : 1;
	}
	FString SetFile;
	if (FParse::Value(*Params, TEXT("Set="), SetFile))
	{
		TArray<FString> Lines;
		FFileHelper::LoadFileToStringArray(Lines, *SetFile);
		Lines.RemoveAll([](const FString& Line) { return Line.TrimStartAndEnd().IsEmpty(); });
		if (Lines.Num() != Source->Vertices().Num())
		{
			UE_LOG(LogAedirEditor, Error, TEXT("%s LOD %d has %d points, the file %d"), *Mesh->GetName(), Lod, Source->Vertices().Num(), Lines.Num());
			return 1;
		}
		Mesh->Modify();
		int32 Line = 0;
		double Moved = 0.0;
		for (const FVertexID Vertex : Source->Vertices().GetElementIDs())
		{
			TArray<FString> Parts;
			Lines[Line++].ParseIntoArray(Parts, TEXT(" "));
			const FVector3f P(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]));
			Moved = FMath::Max(Moved, static_cast<double>(FVector3f::Dist(P, Positions[Vertex])));
			Positions[Vertex] = P;
		}
		USkeletalMesh::FCommitMeshDescriptionParams Commit;
		Commit.bMarkPackageDirty = true;
		Mesh->CommitMeshDescription(Lod, Commit);
		Mesh->Build();
		Mesh->PostEditChange();
		UPackage* Package = Mesh->GetOutermost();
		const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Save;
		Save.TopLevelFlags = RF_Public | RF_Standalone;
		const bool bSaved = UPackage::SavePackage(Package, Mesh, *File, Save);
		UE_LOG(LogAedirEditor, Display, TEXT("[MeshPoints] %s LOD %d: %d points set (moved up to %.2f cm), saved %d"), *Mesh->GetName(), Lod, Lines.Num(), Moved, bSaved ? 1 : 0);
		return bSaved ? 0 : 1;
	}
	UE_LOG(LogAedirEditor, Error, TEXT("Give -Info, -Dump= or -Set="));
	return 1;
}
