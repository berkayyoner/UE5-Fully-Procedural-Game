#include "AedirBakeTrunkRingsCommandlet.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "Graphics/AedirTrunkFit.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SkeletalMeshAttributes.h"

namespace
{
	// The material slot of the model's bark: the one named for it, or the first.
	int32 TrunkBarkSlot(const USkeletalMesh* Model)
	{
		const TArray<FSkeletalMaterial>& Slots = Model->GetMaterials();
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
		{
			if (Slots[Slot].MaterialSlotName.ToString().Contains(TEXT("Bark")) || GetNameSafe(Slots[Slot].MaterialInterface).Contains(TEXT("Bark")))
			{
				return Slot;
			}
		}
		return 0;
	}

	// The bark's triangles of the model as it was brought in, in its own frame, three corners each. Only the model as made has
	// the trunk drawn: the levels kept beside it are a coarse stand-in for one drawn in fine detail on the graphics card.
	bool TrunkBarkTriangles(const USkeletalMesh* Model, TArray<FVector3f>& OutCorners)
	{
		const int32 Bark = TrunkBarkSlot(Model);
		if (const FMeshDescription* Source = Model->GetMeshDescription(0))
		{
			const FSkeletalMeshConstAttributes Attributes(*Source);
			const TVertexAttributesConstRef<FVector3f> Positions = Attributes.GetVertexPositions();
			const TPolygonGroupAttributesConstRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
			const FName BarkName = Model->GetMaterials().IsValidIndex(Bark) ? Model->GetMaterials()[Bark].MaterialSlotName : NAME_None;
			for (const FTriangleID Triangle : Source->Triangles().GetElementIDs())
			{
				const FPolygonGroupID Group = Source->GetTrianglePolygonGroup(Triangle);
				const bool bBark = SlotNames.IsValid() && SlotNames[Group] != NAME_None ? SlotNames[Group] == BarkName : Group.GetValue() == Bark;
				if (!bBark)
				{
					continue;
				}
				for (const FVertexID Vertex : Source->GetTriangleVertices(Triangle))
				{
					OutCorners.Add(Positions[Vertex]);
				}
			}
			if (!OutCorners.IsEmpty())
			{
				return true;
			}
		}
		return false;
	}

	// Where the triangles cross the level plane at a height: points along each crossing, every so far apart (cm).
	void TrunkSlice(const TArray<FVector3f>& Corners, float Height, float EveryCm, TArray<FVector2f>& OutPoints)
	{
		for (int32 Tri = 0; Tri + 2 < Corners.Num(); Tri += 3)
		{
			FVector2f Ends[2];
			int32 Found = 0;
			for (int32 Side = 0; Side < 3 && Found < 2; ++Side)
			{
				const FVector3f& A = Corners[Tri + Side];
				const FVector3f& B = Corners[Tri + (Side + 1) % 3];
				if ((A.Z - Height) * (B.Z - Height) > 0.f || A.Z == B.Z)
				{
					continue;
				}
				const float Share = (Height - A.Z) / (B.Z - A.Z);
				const FVector3f At = FMath::Lerp(A, B, Share);
				Ends[Found++] = FVector2f(At.X, At.Y);
			}
			if (Found < 2)
			{
				continue;
			}
			const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector2f::Distance(Ends[0], Ends[1]) / EveryCm));
			for (int32 Step = 0; Step <= Steps; ++Step)
			{
				OutPoints.Add(FMath::Lerp(Ends[0], Ends[1], static_cast<float>(Step) / Steps));
			}
		}
	}
	// The rings of the model's trunk every StepCm from its foot to TopCm, each measured Ways ways round, where its bark's
	// triangles cross that height, about the trunk's middle (the branches going out of it left aside).
	bool MeasureTrunkRings(const USkeletalMesh* Model, float StepCm, float TopCm, int32 Ways, TArray<FAedirTrunkRing>& Rings)
	{
		const double Start = FPlatformTime::Seconds();
		TArray<FVector3f> Points;
		if (!TrunkBarkTriangles(Model, Points))
		{
			UE_LOG(LogTemp, Warning, TEXT("[Trunk] %s: its bark cannot be read; its trunk is not baked"), *Model->GetName());
			return false;
		}
		// Each ring is read where the bark crosses its height, within this far of where the trunk's middle stood a ring lower:
		// farther out lie only branches. The lowest ring stands a little up from the model's foot, clear of the ground.
		constexpr float MostOutCm = 60.f;
		constexpr float SliceEveryCm = 0.5f;
		constexpr float FootCm = 2.f;
		const double ReadSeconds = FPlatformTime::Seconds() - Start;
		// Only the triangles low enough to reach a ring and near enough the trunk are gone through for each.
		{
			const float Top = TopCm + FootCm + StepCm;
			TArray<FVector3f> Low;
			for (int32 Tri = 0; Tri + 2 < Points.Num(); Tri += 3)
			{
				const FVector3f& A = Points[Tri];
				const FVector3f& B = Points[Tri + 1];
				const FVector3f& C = Points[Tri + 2];
				if (FMath::Min3(A.Z, B.Z, C.Z) <= Top && FMath::Min3(FVector2f(A.X, A.Y).Size(), FVector2f(B.X, B.Y).Size(), FVector2f(C.X, C.Y).Size()) < MostOutCm * 2.f)
				{
					Low.Append({ A, B, C });
				}
			}
			Points = MoveTemp(Low);
		}
		const float WayAngle = UE_TWO_PI / Ways;
		FVector2D Middle = FVector2D::ZeroVector;
		for (float Height = FootCm; Height <= TopCm + FootCm + KINDA_SMALL_NUMBER; Height += StepCm)
		{
			TArray<FVector2f> Slice;
			TrunkSlice(Points, Height, SliceEveryCm, Slice);
			TArray<FVector2f> Near;
			for (const FVector2f& Point : Slice)
			{
				if (FVector2D::DistSquared(FVector2D(Point), Middle) < FMath::Square(MostOutCm))
				{
					Near.Add(Point);
				}
			}
			if (Near.IsEmpty())
			{
				break;
			}
			// The trunk is the round of bark about the middle: the points within a little more than its last width of the middle
			// found, their mean the middle anew, over again until it stands among them. Branches going out of it lie farther.
			float Within = FMath::Max(Rings.IsEmpty() ? MostOutCm * 0.5f : Rings.Last().Radius * 1.8f, 8.f);
			TArray<FVector2f> Round;
			for (int32 Pass = 0; Pass < 6; ++Pass)
			{
				Round.Reset();
				FVector2D Sum = FVector2D::ZeroVector;
				for (const FVector2f& Point : Near)
				{
					if (FVector2D::DistSquared(FVector2D(Point), Middle) < FMath::Square(Within))
					{
						Round.Add(Point);
						Sum += FVector2D(Point);
					}
				}
				if (Round.IsEmpty())
				{
					Within *= 1.5f;
					continue;
				}
				Middle = Sum / Round.Num();
			}
			if (Round.IsEmpty())
			{
				break;
			}
			// The bark each way round is the nearest of its points that way.
			TArray<float> Reach;
			Reach.Init(TNumericLimits<float>::Max(), Ways);
			for (const FVector2f& Point : Round)
			{
				const FVector2D Out = FVector2D(Point) - Middle;
				const int32 Way = FMath::Clamp(FMath::FloorToInt32(FMath::Fmod(FMath::Atan2(Out.Y, Out.X) + UE_TWO_PI, UE_TWO_PI) / WayAngle), 0, Ways - 1);
				Reach[Way] = FMath::Min(Reach[Way], static_cast<float>(Out.Size()));
			}
			// A way with no bark point of its own takes the mean of its nearest neighbours that have one.
			for (int32 Way = 0; Way < Ways; ++Way)
			{
				if (Reach[Way] != TNumericLimits<float>::Max())
				{
					continue;
				}
				float Total = 0.f;
				int32 Count = 0;
				for (int32 Off = 1; Off < Ways / 2 && Count == 0; ++Off)
				{
					for (const int32 Other : { (Way + Off) % Ways, (Way - Off + Ways) % Ways })
					{
						if (Reach[Other] != TNumericLimits<float>::Max())
						{
							Total += Reach[Other];
							++Count;
						}
					}
				}
				Reach[Way] = Count > 0 ? Total / Count : 0.f;
			}
			FAedirTrunkRing& Ring = Rings.AddDefaulted_GetRef();
			Ring.Height = Height;
			Ring.Middle = Middle;
			Ring.Reach = Reach;
			float Sum = 0.f;
			for (const float Each : Reach)
			{
				Sum += Each;
			}
			Ring.Radius = Sum / Ways;
		}
		UE_LOG(LogTemp, Display, TEXT("[Trunk] %s: %d rings from %d bark triangles near its foot, %.1f ms (%.1f reading the model); %.1f cm round at the foot, %.1f at %.0f cm"), *Model->GetName(), Rings.Num(), Points.Num() / 3,
			(FPlatformTime::Seconds() - Start) * 1000.0, ReadSeconds * 1000.0, Rings.IsEmpty() ? 0.f : Rings[0].Radius, Rings.IsEmpty() ? 0.f : Rings.Last().Radius, Rings.IsEmpty() ? 0.f : Rings.Last().Height);
		return !Rings.IsEmpty();
	}
}

UAedirBakeTrunkRingsCommandlet::UAedirBakeTrunkRingsCommandlet()
{
	IsClient = false;
	IsEditor = true;
	IsServer = false;
	LogToConsole = true;
}

int32 UAedirBakeTrunkRingsCommandlet::Main(const FString& Params)
{
	FString Root = TEXT("/Game/Megaplant_Library/Tree_Norway_Spruce/Tree_Norway_Spruce_01");
	float StepCm = 25.f;
	float TopCm = 400.f;
	int32 Ways = 16;
	FParse::Value(*Params, TEXT("Root="), Root);
	FParse::Value(*Params, TEXT("Step="), StepCm);
	FParse::Value(*Params, TEXT("Top="), TopCm);
	FParse::Value(*Params, TEXT("Ways="), Ways);
	return BakeTrunkRings(Root, StepCm, TopCm, Ways) ? 0 : 1;
}

bool UAedirBakeTrunkRingsCommandlet::BakeTrunkRings(const FString& Root, float StepCm, float TopCm, int32 Ways)
{
	if (StepCm <= 0.f || TopCm < StepCm || Ways < 3)
	{
		UE_LOG(LogTemp, Error, TEXT("[Trunk] bake: step %.1f cm, top %.1f cm, %d ways make no rings"), StepCm, TopCm, Ways);
		return false;
	}
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.SearchAllAssets(true);
	TArray<FAssetData> Found;
	Registry.GetAssetsByPath(FName(*Root), Found, true);
	Found.Sort([](const FAssetData& A, const FAssetData& B) { return A.PackageName.LexicalLess(B.PackageName); });
	FString Table = FString::Printf(TEXT("// The trunks of the tree models under %s, measured from their bark by the AedirBakeTrunkRings commandlet\n")
		TEXT("// (-Step=%g -Top=%g -Ways=%d). Generated, not edited by hand: bake them again when a tree model changes.\n")
		TEXT("// Each model: its path, the ways each ring is measured round, then per ring its height, its middle (X, Y), its mean\n")
		TEXT("// reach and the reach each way round, all in cm in the model's own frame.\n"), *Root, StepCm, TopCm, Ways);
	int32 Baked = 0;
	for (const FAssetData& Asset : Found)
	{
		if (!Asset.IsInstanceOf(USkeletalMesh::StaticClass()))
		{
			continue;
		}
		const USkeletalMesh* Model = Cast<USkeletalMesh>(Asset.GetAsset());
		TArray<FAedirTrunkRing> Rings;
		if (!Model || !MeasureTrunkRings(Model, StepCm, TopCm, Ways, Rings))
		{
			continue;
		}
		Table += FString::Printf(TEXT("AEDIR_BAKED_TRUNK(TEXT(\"%s\"), %d,\n"), *Asset.GetSoftObjectPath().ToString(), Ways);
		for (int32 Index = 0; Index < Rings.Num(); ++Index)
		{
			const FAedirTrunkRing& Ring = Rings[Index];
			Table += FString::Printf(TEXT("\t%.2ff, %.3ff, %.3ff, %.3ff,"), Ring.Height, Ring.Middle.X, Ring.Middle.Y, Ring.Radius);
			for (const float Reach : Ring.Reach)
			{
				Table += FString::Printf(TEXT(" %.3ff,"), Reach);
			}
			Table += TEXT("\n");
		}
		Table += TEXT(")\n");
		++Baked;
	}
	if (Baked == 0)
	{
		UE_LOG(LogTemp, Error, TEXT("[Trunk] bake: no tree model under %s could be measured; the table is left as it was"), *Root);
		return false;
	}
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::GameSourceDir() / TEXT("Aedir/Graphics/AedirTrunkRingsBaked.inl"));
	if (!FFileHelper::SaveStringToFile(Table, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTemp, Error, TEXT("[Trunk] bake: could not write %s"), *Path);
		return false;
	}
	UE_LOG(LogTemp, Display, TEXT("[Trunk] baked the trunks of %d tree models into %s"), Baked, *Path);
	return true;
}
