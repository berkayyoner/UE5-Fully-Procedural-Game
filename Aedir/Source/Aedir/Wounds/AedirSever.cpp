#include "Wounds/AedirSever.h"
#include "HAL/IConsoleManager.h"
#include "Engine/SkinnedAssetCommon.h"
#include "TimerManager.h"

#include "Aedir.h"
#include "AnimationRuntime.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GroomBindingAsset.h"
#include "GroomComponent.h"
#include "KismetProceduralMeshLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Wounds/AedirBloodSubsystem.h"
#include "Wounds/AedirCutSection.h"
#include "Wounds/AedirHitchLog.h"
#include "Wounds/AedirStumpSkin.h"

namespace
{
	// A severed part's collision is at least this thick every way.
	constexpr double SeverMinThicknessCm = 4.0;
	// A corner of the body's own on a triangle cut with the limb goes this far under the cut, for the slice to take it off.
	constexpr double SeverBodyCornerUnderCm = 0.5;
	constexpr float SeverPieceLifeSeconds = 240.f;
	// The cut part takes this share of the blade's speed through the cut, at most this fast: a cut limb drops and tumbles,
	// it is not thrown.
	constexpr float SeverPushShare = 0.3f;
	constexpr double SeverPushMaxCmPerSec = 300.0;
	constexpr float SeverMaxDepenetrationCmPerSec = 80.f;
	constexpr float SeverClearSeconds = 0.4f;
	constexpr int32 SeverSpurtDrops = 14;
	constexpr int32 SeverHullPoints = 48;
	// Each part of a cut limb that moves on a bone of its own (the upper arm, the forearm, the hand) collides as its own hull
	// of at most this many of its points, so a bent or slanting limb lies on the ground as it is drawn.
	constexpr int32 SeverPartHullPoints = 40;
	// The bones a cut limb's parts move on: a twist bone or a finger goes with the part it hangs from.
	const TCHAR* const SeverPartBones[] = { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand"), TEXT("thigh"), TEXT("calf"), TEXT("foot"), TEXT("neck"), TEXT("head") };
	// The flesh left on the body where a limb came off.
	const FName SeverStumpTag(TEXT("AedirStump"));
	const TCHAR* const SeverFleshPath = TEXT("/Game/Aedir/Characters/Anatomy/M_AedirMuscleCut.M_AedirMuscleCut");
	const TCHAR* const SeverPlainFleshPath = TEXT("/Game/Aedir/Materials/M_AedirFlesh.M_AedirFlesh");
	const TCHAR* const SeverLimbCutPath = TEXT("/Game/Aedir/Characters/Anatomy/M_AedirLimbCut.M_AedirLimbCut");

	// The bones of the body, made to lie in it as the muscle does, and what their cut ends show.
	const TCHAR* const SeverBonesPath = TEXT("/Game/Aedir/Characters/Anatomy/SK_AnatomyBones.SK_AnatomyBones");
	const TCHAR* const SeverBoneCutPath = TEXT("/Game/Aedir/Characters/Anatomy/M_AedirBoneCut.M_AedirBoneCut");
	// The muscle of the piece ends this far inside its flesh, and the skin is cut this little above the cut itself before the
	// cap is made, so what each point of it was on the body is worked out right along the edge.
	constexpr double SeverMuscleInsideCm = 0.7;
	constexpr double SeverEdgeKeepCm = 0.05;
	// Of the bone the limb hangs from, what lies within this of the joint along the limb and across it belongs to the joint.
	constexpr double SeverJointAlongCm = 6.0;
	TAutoConsoleVariable<int32> CVarAedirSeverFullFaces(TEXT("aedir.SeverFullFaces"), 0, TEXT("A cut neck shows its own vertebra, windpipe, gullet and arteries, a shoulder's face fills the whole opening, and each muscle has its own shade (1); or as before (0)."));

	bool SeverFullFaces()
	{
		return CVarAedirSeverFullFaces.GetValueOnAnyThread() != 0;
	}

	constexpr double SeverJointAcrossCm = 8.0;
	// At the neck only the spine itself, not the ribs and the collar bones beside it.
	constexpr double SeverNeckAcrossCm = 4.0;
	// Skin the lost limb's bones move by more than this share is drawn in with them: the stump wears its own there.
	constexpr double SeverCuffLeastWeight = 0.01;
	// It reaches this far back from the cut at most, and lies this little over the body's own.
	constexpr double SeverCuffMostCm = 10.0;
	// Laid double this much further, so no gap opens where the body's own skin bends a little off it.
	constexpr double SeverCuffOverlapCm = 4.0;
	constexpr double SeverCuffOverCm = 0.03;
	// The body's own skin is hidden this much further round what the limb moves in part, so no stretched edge shows.
	constexpr double SeverHideMarginCm = 1.5;
	// Skin the limb moves less than this share of stays on the stump whole, past the plane too.
	constexpr double SeverStumpKeepsShare = 0.4;
	// A point of the stump's skin moved by the body's own bones by this share or more follows them alone; less, partly the
	// bone the limb hung from.
	constexpr double SeverStumpFollowsShare = 0.3;
	constexpr double SeverBallParentShare = 0.5;
	constexpr double SeverLimbLeastShare = 0.04;
	// The stump's cut face goes back this far under the skin round it, so no gap shows there.
	constexpr float SeverStumpSkirtCm = 0.8f;
	// Near its edge the stump's cut face moves as the skin cut there does; this far in from it (cm), as the bone the limb hung
	// from.
	constexpr float SeverFaceFollowsCm = 3.f;
	// A point of the stump's skin this near the cut is on its edge (cm).
	constexpr double SeverOnCutCm = 0.05;
	// The opening in the body's skin lies no further off the cut than this on the whole (cm).
	constexpr double SeverRimOffCm = 5.0;

	// A part of a layer as it is taken off the body: its points, and where each was on the body in its bind pose (in the
	// second and third UV, off the joint) and faced (the rest of the third, and the fourth).
	struct FSeverPart
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FVector2D> UV;
		TArray<FVector2D> UV1;
		TArray<FVector2D> UV2;
		TArray<FVector2D> UV3;
		TArray<FProcMeshTangent> Tangents;
		// The skin's own vertex colours, when every vertex has one (the skin's material may read them).
		TArray<FColor> Colors;
		// The body's bones that move each vertex and by how much, when every vertex has them (the stump's copy of the skin
		// follows them).
		TArray<FIntVector4> SkinBones;
		TArray<FVector4f> SkinWeights;
		TArray<int32> Triangles;

		int32 Between(int32 A, int32 B, double Share)
		{
			if (SkinBones.Num() == Vertices.Num())
			{
				// Both ends' bones, each by its share, the four that move it most.
				TArray<TPair<int32, float>, TInlineAllocator<8>> Both;
				for (int32 Influence = 0; Influence < 4; ++Influence)
				{
					for (const TPair<int32, float> End : { TPair<int32, float>(A, static_cast<float>(1.0 - Share)), TPair<int32, float>(B, static_cast<float>(Share)) })
					{
						const float Weight = SkinWeights[End.Key][Influence] * End.Value;
						const int32 Bone = SkinBones[End.Key][Influence];
						if (Weight <= 0.f)
						{
							continue;
						}
						if (TPair<int32, float>* Same = Both.FindByPredicate([Bone](const TPair<int32, float>& Each) { return Each.Key == Bone; }))
						{
							Same->Value += Weight;
						}
						else
						{
							Both.Emplace(Bone, Weight);
						}
					}
				}
				Both.Sort([](const TPair<int32, float>& X, const TPair<int32, float>& Y) { return X.Value > Y.Value; });
				FIntVector4 Bones(INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE);
				FVector4f Weights(0.f, 0.f, 0.f, 0.f);
				float All = 0.f;
				for (int32 Influence = 0; Influence < 4 && Influence < Both.Num(); ++Influence)
				{
					All += Both[Influence].Value;
				}
				for (int32 Influence = 0; Influence < 4 && Influence < Both.Num() && All > 0.f; ++Influence)
				{
					Bones[Influence] = Both[Influence].Key;
					Weights[Influence] = Both[Influence].Value / All;
				}
				SkinBones.Add(Bones);
				SkinWeights.Add(Weights);
			}
			if (Colors.Num() == Vertices.Num())
			{
				Colors.Add(FLinearColor::LerpUsingHSV(FLinearColor(Colors[A]), FLinearColor(Colors[B]), static_cast<float>(Share)).ToFColor(false));
			}
			Vertices.Add(FMath::Lerp(Vertices[A], Vertices[B], Share));
			Normals.Add(FMath::Lerp(Normals[A], Normals[B], Share).GetSafeNormal());
			UV.Add(FMath::Lerp(UV[A], UV[B], Share));
			UV1.Add(FMath::Lerp(UV1[A], UV1[B], Share));
			UV2.Add(FMath::Lerp(UV2[A], UV2[B], Share));
			UV3.Add(FMath::Lerp(UV3[A], UV3[B], Share));
			Tangents.Add(FProcMeshTangent(FMath::Lerp(Tangents[A].TangentX, Tangents[B].TangentX, Share).GetSafeNormal(), Tangents[A].bFlipTangentY));
			return Vertices.Num() - 1;
		}

		// Keeps what lies on the side of the plane its normal points to.
		void Cut(const FVector& Origin, const FVector& Normal)
		{
			TArray<double> Over;
			Over.Reserve(Vertices.Num());
			for (const FVector& Vertex : Vertices)
			{
				Over.Add(FVector::DotProduct(Vertex - Origin, Normal));
			}
			TMap<TPair<int32, int32>, int32> Made;
			const auto On = [&](int32 A, int32 B)
			{
				const TPair<int32, int32> Edge(FMath::Min(A, B), FMath::Max(A, B));
				if (const int32* Known = Made.Find(Edge))
				{
					return *Known;
				}
				return Made.Add(Edge, Between(Edge.Key, Edge.Value, FMath::Clamp(Over[Edge.Key] / (Over[Edge.Key] - Over[Edge.Value]), 0.0, 1.0)));
			};
			TArray<int32> Kept;
			for (int32 Index = 0; Index + 2 < Triangles.Num(); Index += 3)
			{
				TArray<int32, TInlineAllocator<4>> Shape;
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const int32 A = Triangles[Index + Corner];
					const int32 B = Triangles[Index + (Corner + 1) % 3];
					if (Over[A] >= 0.0)
					{
						Shape.Add(A);
					}
					if ((Over[A] >= 0.0) != (Over[B] >= 0.0))
					{
						Shape.Add(On(A, B));
					}
				}
				for (int32 Corner = 2; Corner < Shape.Num(); ++Corner)
				{
					Kept.Append({ Shape[0], Shape[Corner - 1], Shape[Corner] });
				}
			}
			Triangles = MoveTemp(Kept);
		}

		void AddTo(UProceduralMeshComponent* Mesh, UMaterialInterface* Material) const
		{
			if (!Triangles.IsEmpty())
			{
				const int32 Section = Mesh->GetNumSections();
				Mesh->CreateMeshSection(Section, Vertices, Triangles, Normals, UV, UV1, UV2, UV3, Colors.Num() == Vertices.Num() ? Colors : TArray<FColor>(), Tangents, false);
				Mesh->SetMaterial(Section, Material);
			}
		}
	};

	// A part of the limb that starts this far from the joint is past the cut however the limb is bent: a forearm folded back
	// over the cut's plane is not sliced by it.
	constexpr double SeverFarPartCm = 12.0;

	TArray<bool> SeverFarBones(const FReferenceSkeleton& Skeleton, int32 Root)
	{
		TArray<bool> InLimb;
		TArray<bool> Far;
		InLimb.Init(false, Skeleton.GetNum());
		Far.Init(false, Skeleton.GetNum());
		TArray<FVector> Rest;
		Rest.SetNum(Skeleton.GetNum());
		for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
		{
			const int32 Parent = Skeleton.GetParentIndex(Bone);
			Rest[Bone] = FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, Bone).GetLocation();
			InLimb[Bone] = Bone == Root || (Parent != INDEX_NONE && InLimb[Parent]);
			if (!InLimb[Bone] || Bone == Root)
			{
				continue;
			}
			const FString Name = Skeleton.GetBoneName(Bone).ToString().ToLower();
			bool bPart = false;
			for (const TCHAR* PartBone : SeverPartBones)
			{
				bPart |= Name.StartsWith(PartBone) && !Name.Contains(TEXT("twist"));
			}
			Far[Bone] = Far[Parent] || (bPart && FVector::Dist(Rest[Bone], Rest[Root]) > SeverFarPartCm);
		}
		return Far;
	}

	struct FSeverJoint
	{
		const TCHAR* Bone;
		float Joules;
	};

	const FSeverJoint SeverJoints[] = {
		{ TEXT("hand"), 120.f },
		{ TEXT("lowerarm"), 150.f },
		{ TEXT("upperarm"), 210.f },
		{ TEXT("foot"), 150.f },
		{ TEXT("calf"), 200.f },
		{ TEXT("thigh"), 280.f },
		{ TEXT("neck"), 220.f },
		{ TEXT("head"), 220.f }
	};

	UMaterialInterface* SeverFlesh()
	{
		// A limb's cut face has its own flesh; without it, that of the open wounds.
		if (UMaterialInterface* LimbCut = !SeverFullFaces() ? nullptr : LoadObject<UMaterialInterface>(nullptr, SeverLimbCutPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			return LimbCut;
		}
		UMaterialInterface* Flesh = LoadObject<UMaterialInterface>(nullptr, SeverFleshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		return Flesh ? Flesh : LoadObject<UMaterialInterface>(nullptr, SeverPlainFleshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	// Hangs what was made in Frame from a bone of the body, its points put into that bone's own frame: a bone made thicker or
	// longer one way leans whatever is hung from it as it stands.
	void SeverHangFrom(UProceduralMeshComponent* Part, const FTransform& Frame, USkeletalMeshComponent* Body, FName Bone)
	{
		const FTransform Parent = Body->GetSocketTransform(Bone);
		for (int32 Index = 0; Index < Part->GetNumSections(); ++Index)
		{
			FProcMeshSection Section = *Part->GetProcMeshSection(Index);
			Section.SectionLocalBox.Init();
			for (FProcMeshVertex& Vertex : Section.ProcVertexBuffer)
			{
				Vertex.Position = Parent.InverseTransformPosition(Frame.TransformPosition(Vertex.Position));
				Vertex.Normal = Parent.InverseTransformVectorNoScale(Frame.TransformVectorNoScale(Vertex.Normal));
				Vertex.Tangent.TangentX = Parent.InverseTransformVectorNoScale(Frame.TransformVectorNoScale(Vertex.Tangent.TangentX));
				Section.SectionLocalBox += Vertex.Position;
			}
			Part->SetProcMeshSection(Index, Section);
		}
		Part->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetIncludingScale, Bone);
		Part->SetRelativeTransform(FTransform::Identity);
	}

	// The points of the face a slice closed a cut with, three a triangle. An outline the slice could not close leaves
	// triangles without their points: those are left out.
	void SeverCapPoints(const FProcMeshSection& Cap, TArray<FVector>& Points)
	{
		for (int32 Index = 0; Index + 2 < Cap.ProcIndexBuffer.Num(); Index += 3)
		{
			const int32 Corner[3] = { static_cast<int32>(Cap.ProcIndexBuffer[Index]), static_cast<int32>(Cap.ProcIndexBuffer[Index + 1]), static_cast<int32>(Cap.ProcIndexBuffer[Index + 2]) };
			if (Cap.ProcVertexBuffer.IsValidIndex(Corner[0]) && Cap.ProcVertexBuffer.IsValidIndex(Corner[1]) && Cap.ProcVertexBuffer.IsValidIndex(Corner[2]))
			{
				Points.Append({ Cap.ProcVertexBuffer[Corner[0]].Position, Cap.ProcVertexBuffer[Corner[1]].Position, Cap.ProcVertexBuffer[Corner[2]].Position });
			}
		}
	}

	// The pipes in front of the neck's bone where the cut goes through them: the windpipe, the gullet behind it and an
	// artery on either side. Across: the cut, three points a triangle; Spine: the bone's middle; Front, Side: the body's.
	TArray<FAedirCutTube> SeverNeckTubes(const TArray<FVector>& Across, const FVector& Spine, const FVector& Front, const FVector& Side, const FAedirCutSectionLook& Look)
	{
		// How far the skin of the throat lies in front of the bone.
		double Throat = 0.0;
		for (int32 Index = 0; Index + 2 < Across.Num(); Index += 3)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const FVector A = Across[Index + Corner] - Spine;
				const FVector B = Across[Index + (Corner + 1) % 3] - Spine;
				const double AsideA = FVector::DotProduct(A, Side);
				const double AsideB = FVector::DotProduct(B, Side);
				if ((AsideA >= 0.0) != (AsideB >= 0.0))
				{
					Throat = FMath::Max(Throat, FVector::DotProduct(FMath::Lerp(A, B, AsideA / (AsideA - AsideB)), Front));
				}
			}
		}
		const auto Tube = [](const FVector& At, const FVector2D& AcrossWall)
		{
			FAedirCutTube New;
			New.At = At;
			New.Outer = FMath::Max(AcrossWall.X * 0.5, 0.05);
			New.Inner = FMath::Clamp(New.Outer - AcrossWall.Y, New.Outer * 0.1, New.Outer * 0.95);
			return New;
		};
		TArray<FAedirCutTube> Tubes;
		const double Pipe = Look.WindpipeAcrossWallCm.X * 0.5;
		const double Gullet = Look.GulletAcrossWallCm.X * 0.5;
		const double PipeAt = Throat - Look.WindpipeUnderSkinCm - Pipe;
		// A neck too thin in front of the bone to hold them shows none.
		if (PipeAt < Pipe + 0.5)
		{
			return Tubes;
		}
		Tubes.Add(Tube(Spine + Front * PipeAt, Look.WindpipeAcrossWallCm));
		Tubes.Add(Tube(Spine + Front * (PipeAt - Pipe - Gullet - 0.05) + Side * 0.3, Look.GulletAcrossWallCm));
		for (const double Way : { -1.0, 1.0 })
		{
			Tubes.Add(Tube(Spine + Front * (PipeAt - Pipe * 0.8) + Side * Way * Look.NeckArteryAsideCm, Look.NeckArteryAcrossWallCm));
		}
		return Tubes;
	}

	// Adds those pipes, seen into from Out's side.
	void SeverAddTubes(UProceduralMeshComponent* Into, const TArray<FAedirCutTube>& Tubes, const FVector& Out, double DeepCm)
	{
		if (!Into || Tubes.IsEmpty())
		{
			return;
		}
		const FVector AxisX = FVector::CrossProduct(Out, FMath::Abs(Out.Z) > 0.9 ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal();
		const FVector AxisY = FVector::CrossProduct(Out, AxisX);
		constexpr int32 Sides = 24;
		FSeverPart Part;
		const auto Ring = [&](const FAedirCutTube& Tube, double Wide, double Height, bool bFacesOut, bool bUp, uint8 Red)
		{
			const int32 First = Part.Vertices.Num();
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const double Turn = 2.0 * UE_DOUBLE_PI * Side / Sides;
				const FVector Way = AxisX * FMath::Cos(Turn) + AxisY * FMath::Sin(Turn);
				// Not quite round, and its edge a little torn.
				const double Uneven = 1.0 + 0.05 * FMath::Sin(Turn * 2.0 + Tube.Outer * 9.0) + 0.02 * FMath::Sin(Turn * 7.0);
				Part.Vertices.Add(Tube.At + Way * Wide * Uneven + Out * (Height + (Height > -0.3 ? 0.05 * FMath::Sin(Turn * 5.0 + Tube.Outer * 4.0) : 0.0)));
				Part.Normals.Add(bUp ? Out : bFacesOut ? Way : -Way);
				Part.UV.Add(FVector2D(FVector::DotProduct(Part.Vertices.Last(), AxisX), FVector::DotProduct(Part.Vertices.Last(), AxisY)) / 10.0);
				Part.UV1.Add(FVector2D::ZeroVector);
				Part.UV2.Add(FVector2D::ZeroVector);
				Part.UV3.Add(FVector2D::ZeroVector);
				Part.Tangents.Add(FProcMeshTangent(Out, false));
				Part.Colors.Add(FColor(Red, 128, 0, 255));
			}
			return First;
		};
		const auto Join = [&](int32 A, int32 B)
		{
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const int32 Next = (Side + 1) % Sides;
				Part.Triangles.Append({ A + Side, B + Side, A + Next, A + Next, B + Side, B + Next });
			}
		};
		for (const FAedirCutTube& Tube : Tubes)
		{
			// The wall pale as gristle, redder down the hollow.
			constexpr uint8 Wall = 62;
			constexpr uint8 Inside = 44;
			Join(Ring(Tube, Tube.Outer, -0.7, true, false, Inside), Ring(Tube, Tube.Outer, 0.1, true, false, Wall));
			Join(Ring(Tube, Tube.Outer, 0.1, true, true, Wall), Ring(Tube, Tube.Inner, 0.1, false, true, Wall));
			const int32 Bottom = Ring(Tube, Tube.Inner * 0.9, -DeepCm, false, false, 20);
			Join(Ring(Tube, Tube.Inner, 0.1, false, false, Inside), Bottom);
			const int32 Floor = Ring(Tube, Tube.Inner * 0.9, -DeepCm, false, true, 0);
			for (int32 Side = 2; Side < Sides; ++Side)
			{
				Part.Triangles.Append({ Floor, Floor + Side, Floor + Side - 1 });
			}
		}
		Part.AddTo(Into, SeverFlesh());
	}

	// Puts the bones at a cut, as the body stands, into Into (in the frame Frame, the body's size in the points): on the
	// piece's side all of the limb's bones from a little short of the cut, on the body's the ends of the bones that met there,
	// to a little past it. Each closed where it is cut through; CutEnds is given those faces, three points a triangle.
	void SeverBones(UProceduralMeshComponent* Into, USkeletalMeshComponent* Body, FName SeverBone, FName HungFrom, const FTransform& Frame, const FVector& BodySize,
		const FVector& JointWorld, const FVector& Normal, double ProudCm, const FAedirCutSectionLook& Look, bool bPiece, TArray<FVector>& CutEnds)
	{
		USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, SeverBonesPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		FSkeletalMeshRenderData* Render = Model ? Model->GetResourceForRendering() : nullptr;
		if (!Into || !Render || Render->LODRenderData.IsEmpty() || !Body->GetSkeletalMeshAsset() || Model->GetSkeleton() != Body->GetSkeletalMeshAsset()->GetSkeleton())
		{
			return;
		}
		const FSkeletalMeshLODRenderData& Lod = Render->LODRenderData[0];
		const FRawStaticIndexBuffer16or32Interface* Indices = Lod.MultiSizeIndexContainer.GetIndexBuffer();
		const FPositionVertexBuffer& Points = Lod.StaticVertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& Static = Lod.StaticVertexBuffers.StaticMeshVertexBuffer;
		const FSkinWeightVertexBuffer& Weights = Lod.SkinWeightVertexBuffer;
		if (!Indices || Points.GetNumVertices() == 0 || !Points.GetVertexData() || !Weights.GetDataVertexBuffer()->GetWeightData())
		{
			UE_LOG(LogAedir, Warning, TEXT("Sever: %s cannot be read on the CPU, run the content commandlet."), *Model->GetName());
			return;
		}
		const FReferenceSkeleton& Skeleton = Model->GetRefSkeleton();
		const TArray<FMatrix44f>& RefInverse = Model->GetRefBasesInvMatrix();
		const TArray<FTransform>& Pose = Body->GetComponentSpaceTransforms();
		const int32 Root = Skeleton.FindBoneIndex(SeverBone);
		// The bone a limb hangs from ends at its joint where it is a limb's too; a shoulder blade or a hip bone does not go out
		// through a cut at the arm's or the leg's root.
		const FString HungName = HungFrom.ToString();
		const bool bHungLimb = HungName.StartsWith(TEXT("upperarm")) || HungName.StartsWith(TEXT("lowerarm")) || HungName.StartsWith(TEXT("thigh")) || HungName.StartsWith(TEXT("calf"));
		const bool bNeck = SeverFullFaces() && (SeverBone.ToString().StartsWith(TEXT("neck")) || SeverBone.ToString().StartsWith(TEXT("head")));
		const double JointAcrossCm = bNeck ? SeverNeckAcrossCm : SeverJointAcrossCm;
		const int32 Hung = bHungLimb || bNeck ? Skeleton.FindBoneIndex(HungFrom) : INDEX_NONE;
		TArray<uint8> Kind;
		Kind.Init(0, Skeleton.GetNum());
		TArray<FMatrix> Moved;
		Moved.SetNum(Skeleton.GetNum());
		for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
		{
			const int32 Parent = Skeleton.GetParentIndex(Bone);
			Kind[Bone] = Bone == Root || (Parent != INDEX_NONE && Kind[Parent] == 1) ? 1 : Bone == Hung ? 2 : 0;
			const int32 InBody = Body->GetBoneIndex(Skeleton.GetBoneName(Bone));
			if (InBody != INDEX_NONE && Body->IsBoneHidden(InBody))
			{
				Kind[Bone] = 3;
			}
			Moved[Bone] = FMatrix(RefInverse[Bone]) * (Pose.IsValidIndex(InBody) ? Pose[InBody] : FTransform::Identity).ToMatrixWithScale();
		}
		const TArray<bool> Far = SeverFarBones(Skeleton, Root);
		TArray<TPair<FSeverPart, UMaterialInterface*>> Whole;
		TArray<TPair<FSeverPart, UMaterialInterface*>> AtCut;
		const FVector Joint = Frame.InverseTransformPosition(JointWorld);
		const FVector Way = Frame.InverseTransformVectorNoScale(Normal);
		UMaterialInterface* CutEnd = LoadObject<UMaterialInterface>(nullptr, SeverBoneCutPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		for (const FSkelMeshRenderSection& Section : Lod.RenderSections)
		{
			FSeverPart Part;
			TArray<int32> FarTriangles;
			// At the neck the skull and the jaw stay where they are when the spine is moved out to the cut.
			TArray<int32> StayTriangles;
			TMap<int32, int32> Known;
			const auto BoneOf = [&](int32 Vertex) { return static_cast<int32>(Section.BoneMap[Weights.GetBoneIndex(Vertex, 0)]); };
			for (uint32 Triangle = 0; Triangle < Section.NumTriangles; ++Triangle)
			{
				const uint32 First = Section.BaseIndex + Triangle * 3;
				// Each bone moves whole, its every point on the one bone.
				const int32 Mover = BoneOf(static_cast<int32>(Indices->Get(First)));
				const uint8 Whose = Kind[Mover];
				// 3 is cut off already.
				if (Whose == 0 || Whose == 3)
				{
					continue;
				}
				int32 Corner[3];
				bool bAtJoint = false;
				for (int32 Index = 0; Index < 3; ++Index)
				{
					const int32 Vertex = static_cast<int32>(Indices->Get(First + Index));
					int32* Have = Known.Find(Vertex);
					if (!Have)
					{
						const FMatrix& Move = Moved[BoneOf(Vertex)];
						Part.Vertices.Add(FVector(Move.TransformPosition(FVector(Points.VertexPosition(Vertex)))) * BodySize);
						Part.Normals.Add(FVector(Move.TransformVector(FVector(FVector3f(Static.VertexTangentZ(Vertex))))).GetSafeNormal());
						Part.Tangents.Add(FProcMeshTangent(FVector(Move.TransformVector(FVector(FVector3f(Static.VertexTangentX(Vertex))))).GetSafeNormal(), false));
						Part.UV.Add(FVector2D(Static.GetVertexUV(Vertex, 0)));
						Part.UV1.Add(FVector2D::ZeroVector);
						Part.UV2.Add(FVector2D::ZeroVector);
						Part.UV3.Add(FVector2D::ZeroVector);
						Have = &Known.Add(Vertex, Part.Vertices.Num() - 1);
					}
					Corner[Index] = *Have;
					const FVector Off = Part.Vertices[*Have] - Joint;
					const double Over = FVector::DotProduct(Off, Way);
					bAtJoint |= FMath::Abs(Over) < SeverJointAlongCm && (Off - Way * Over).Size() < JointAcrossCm;
				}
				if (Far[Mover])
				{
					if (bPiece)
					{
						FarTriangles.Append({ Corner[0], Corner[1], Corner[2] });
					}
				}
				// What hung from the joint goes with the piece, what it hung from stays; at a socket the ball stays in it too.
				else if (bPiece ? Whose == 1 : bAtJoint && (Hung != INDEX_NONE ? Whose == 2 : true))
				{
					(bNeck && bPiece && !(bAtJoint || Mover == Root) ? StayTriangles : Part.Triangles).Append({ Corner[0], Corner[1], Corner[2] });
				}
			}
			UMaterialInterface* Look = Model->GetMaterials().IsValidIndex(Section.MaterialIndex) ? Model->GetMaterials()[Section.MaterialIndex].MaterialInterface.Get() : nullptr;
			if (!Part.Triangles.IsEmpty())
			{
				AtCut.Emplace(Part, Look);
			}
			if (!StayTriangles.IsEmpty())
			{
				FSeverPart Stays = Part;
				Stays.Triangles = MoveTemp(StayTriangles);
				Stays.Cut(Joint - (bPiece ? Way : -Way) * ProudCm, bPiece ? Way : -Way);
				Whole.Emplace(MoveTemp(Stays), Look);
			}
			if (!FarTriangles.IsEmpty())
			{
				Part.Triangles = MoveTemp(FarTriangles);
				Whole.Emplace(MoveTemp(Part), Look);
			}
		}
		// The bones are cut ProudCm out of the flesh, square to the cut. What of them is past that goes.
		const FVector Kept = bPiece ? Way : -Way;
		const FVector CutAt = Joint - Kept * ProudCm;
		const auto Outlines = [&](double Slid)
		{
			TArray<TPair<FVector, FVector>> Lines;
			for (const TPair<FSeverPart, UMaterialInterface*>& Part : AtCut)
			{
				const TArray<FVector>& At = Part.Key.Vertices;
				for (int32 Index = 0; Index + 2 < Part.Key.Triangles.Num(); Index += 3)
				{
					TArray<FVector, TInlineAllocator<2>> Ends;
					for (int32 Side = 0; Side < 3; ++Side)
					{
						const FVector* A = &At[Part.Key.Triangles[Index + Side]];
						const FVector* B = &At[Part.Key.Triangles[Index + (Side + 1) % 3]];
						const double OverA = FVector::DotProduct(*A - CutAt, Kept) - Slid;
						const double OverB = FVector::DotProduct(*B - CutAt, Kept) - Slid;
						if ((OverA >= 0.0) != (OverB >= 0.0))
						{
							// From the end above the plane always, so both triangles on an edge find the very same point.
							Ends.Add(OverA >= 0.0 ? FMath::Lerp(*A, *B, OverA / (OverA - OverB)) : FMath::Lerp(*B, *A, OverB / (OverB - OverA)));
						}
					}
					if (Ends.Num() == 2)
					{
						Lines.Emplace(Ends[0] - Kept * Slid, Ends[1] - Kept * Slid);
					}
				}
			}
			return AedirCutSection::JoinLines(Lines);
		};
		// A bone that ends short of the cut, or meets it with the tip of its round end, comes out until its end is a wide one.
		// Never at the neck while the skull moves with it: it would come out of the face.
		const FString Severed = SeverBone.ToString();
		const double SlideMost = !SeverFullFaces() && (Severed.StartsWith(TEXT("neck")) || Severed.StartsWith(TEXT("head"))) ? 0.0 : Look.BoneSlideMostCm;
		double Slid = 0.0;
		TArray<TArray<FVector>> Ends;
		if (SlideMost <= 0.0)
		{
			Ends = Outlines(0.0);
		}
		else
		{
			constexpr int32 Tries = 9;
			TArray<double> Areas;
			for (int32 Try = 0; Try < Tries; ++Try)
			{
				double Area = 0.0;
				for (const TArray<FVector>& Loop : Outlines(SlideMost * Try / (Tries - 1)))
				{
					Area += AedirCutSection::GetLoopArea(Loop, Way);
				}
				Areas.Add(Area);
			}
			const double Widest = FMath::Max(Areas);
			const int32 First = Areas.IndexOfByPredicate([&](double Area) { return Area > 0.0 && Area >= Widest * Look.BoneLeastShare; });
			Slid = First != INDEX_NONE ? SlideMost * First / (Tries - 1) : SlideMost;
			Ends = Outlines(Slid);
		}
		for (TPair<FSeverPart, UMaterialInterface*>& Part : AtCut)
		{
			for (FVector& Vertex : Part.Key.Vertices)
			{
				Vertex -= Kept * Slid;
			}
			Part.Key.Cut(CutAt, Kept);
			Part.Key.AddTo(Into, Part.Value);
		}
		// Its cut ends: the hard bone a ring round the marrow, which lies a little deeper.
		FSeverPart Hard;
		FSeverPart Marrow;
		const FVector Out = -Kept;
		const auto Corner = [](FSeverPart& To, const FVector& At, const FVector& Faces)
		{
			To.Normals.Add(Faces);
			To.UV.Add(FVector2D(At.X, At.Y) / 10.0);
			To.UV1.Add(FVector2D::ZeroVector);
			To.UV2.Add(FVector2D::ZeroVector);
			To.UV3.Add(FVector2D::ZeroVector);
			To.Tangents.Add(FProcMeshTangent(FVector::CrossProduct(Faces, FMath::Abs(Faces.Z) > 0.9 ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal(), false));
			To.Triangles.Add(To.Vertices.Add(At));
		};
		for (int32 Each = 0; Each < Ends.Num(); ++Each)
		{
			const TArray<FVector>& Loop = Ends[Each];
			const double Area = AedirCutSection::GetLoopArea(Loop, Way);
			const TArray<FVector> Filled = AedirCutSection::FillLoop(Loop, Out);
			CutEnds.Append(Filled);
			if (Area < Look.BoneMarrowLeastCm2)
			{
				for (const FVector& At : Filled)
				{
					Corner(Hard, At, Out);
				}
				continue;
			}
			FVector Middle = FVector::ZeroVector;
			for (const FVector& At : Loop)
			{
				Middle += At / Loop.Num();
			}
			TArray<FVector> Inner;
			for (const FVector& At : Loop)
			{
				Inner.Add(FMath::Lerp(Middle, At, Look.BoneMarrowShare));
			}
			const FVector Down = Kept * Look.BoneMarrowDeepCm;
			for (int32 Index = 0; Index < Loop.Num(); ++Index)
			{
				const int32 Next = (Index + 1) % Loop.Num();
				const bool bTurned = FVector::DotProduct(FVector::CrossProduct(Loop[Next] - Loop[Index], Inner[Index] - Loop[Index]), Out) > 0.0;
				const TArray<FVector, TInlineAllocator<6>> Ring = { Loop[Index], Loop[Next], Inner[Index], Loop[Next], Inner[Next], Inner[Index] };
				const TArray<FVector, TInlineAllocator<6>> Wall = { Inner[Index], Inner[Next], Inner[Index] + Down, Inner[Next], Inner[Next] + Down, Inner[Index] + Down };
				const FVector Inward = FVector::VectorPlaneProject(Middle - Inner[Index], Out).GetSafeNormal();
				for (int32 At = 0; At < 6; ++At)
				{
					const int32 Which = bTurned ? At / 3 * 3 + (3 - At % 3) % 3 : At;
					Corner(Hard, Ring[Which], Out);
				}
				for (int32 At = 0; At < 6; ++At)
				{
					const int32 Which = bTurned ? At / 3 * 3 + (3 - At % 3) % 3 : At;
					Corner(Hard, Wall[Which], Inward);
				}
			}
			for (const FVector& At : AedirCutSection::FillLoop(Inner, Out))
			{
				Corner(Marrow, At + Down, Out);
				// The flesh's material, a little of the fat's paleness in it.
				Marrow.Colors.Add(FColor(38, 128, 0, 255));
			}
		}
		Hard.AddTo(Into, CutEnd);
		Marrow.AddTo(Into, SeverFlesh());
		for (const TPair<FSeverPart, UMaterialInterface*>& Part : Whole)
		{
			Part.Key.AddTo(Into, Part.Value);
		}
		UE_LOG(LogAedir, Log, TEXT("[Sever] the bones of the %s's side at %s: %d parts, moved out %.1f cm, %d ends, %d triangles of cut ends"), bPiece ? TEXT("piece") : TEXT("body"), *SeverBone.ToString(), Into->GetNumSections(), Slid, Ends.Num(), CutEnds.Num() / 3);
	}

}

FName AedirSever::FindSeverBone(FName HitBone)
{
	const FString Name = HitBone.ToString().ToLower();
	if (Name.Contains(TEXT("head")) || Name.Contains(TEXT("neck")))
	{
		return FName(TEXT("neck_01"));
	}

	const TCHAR* Suffix = Name.EndsWith(TEXT("_l")) ? TEXT("_l") : (Name.EndsWith(TEXT("_r")) ? TEXT("_r") : nullptr);
	if (!Suffix)
	{
		return NAME_None;
	}
	for (const TCHAR* Part : { TEXT("hand"), TEXT("lowerarm"), TEXT("upperarm"), TEXT("foot"), TEXT("calf"), TEXT("thigh") })
	{
		if (Name.Contains(Part))
		{
			return FName(*(FString(Part) + Suffix));
		}
	}
	// A finger comes off with its hand.
	for (const TCHAR* Finger : { TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") })
	{
		if (Name.Contains(Finger))
		{
			return FName(*(FString(TEXT("hand")) + Suffix));
		}
	}
	return NAME_None;
}

float AedirSever::GetSeverJoules(FName SeverBone)
{
	const FString Name = SeverBone.ToString();
	for (const FSeverJoint& Joint : SeverJoints)
	{
		if (Name.StartsWith(Joint.Bone))
		{
			return Joint.Joules;
		}
	}
	return BIG_NUMBER;
}

AActor* AedirSever::CutLimb(USkeletalMeshComponent* Body, FName SeverBone, const FVector& PlanePoint, const FVector& PlaneNormal, const FVector& Push, float BoneProudCm, FAedirSeverZone* Zone, const FAedirCutSectionLook* SectionLook)
{
	UWorld* World = Body ? Body->GetWorld() : nullptr;
	USkeletalMesh* Asset = Body ? Body->GetSkeletalMeshAsset() : nullptr;
	// Each step's time, for the hitch log.
	double Lap = FPlatformTime::Seconds();
	const auto Timed = [&Lap](const TCHAR* Name)
	{
		const double Now = FPlatformTime::Seconds();
		AedirHitch::Add(Name, (Now - Lap) * 1000.0);
		Lap = Now;
	};
	FSkeletalMeshRenderData* RenderData = Asset ? Asset->GetResourceForRendering() : nullptr;
	const int32 RootIndex = Body ? Body->GetBoneIndex(SeverBone) : INDEX_NONE;
	if (!World || !RenderData || RenderData->LODRenderData.IsEmpty() || RootIndex == INDEX_NONE)
	{
		return nullptr;
	}

	// What is worn over the limb goes with it: every piece of armour or clothing that follows the body's pose.
	// The face runs its own animation on the body's bones, and is cut with it all the same.
	const AAedirCreature* Creature = Cast<AAedirCreature>(Body->GetOwner());
	const USkeletalMeshComponent* FaceMesh = Creature ? Creature->Face.Get() : nullptr;
	TArray<USkeletalMeshComponent*> Layers = { Body };
	// The muscle, there while a cut shows it, goes into a part of the piece of its own: the flesh closes the cut over it.
	USkeletalMeshComponent* Muscle = nullptr;
	for (USceneComponent* Child : Body->GetAttachChildren())
	{
		USkeletalMeshComponent* Worn = Cast<USkeletalMeshComponent>(Child);
		if (Worn && Worn->GetFName() == TEXT("Muscle"))
		{
			Muscle = Worn;
		}
		// The bones are cut as bones (SeverBones).
		if (Worn && Worn->GetFName() == TEXT("Bones"))
		{
			continue;
		}
		if (Worn && (Worn->LeaderPoseComponent.Get() == Body || Worn == FaceMesh) && Worn->IsVisible() && Worn->GetSkeletalMeshAsset())
		{
			Layers.Add(Worn);
		}
	}

	// The body's own skin round the joint that the limb's bones move only in part: hiding those bones would draw it out to a
	// point far off. Where it lies in the rest pose, along the limb and round it, is hidden on the body, and the stump wears a
	// copy of the skin there as it lay.
	FAedirSeverZone Hidden;
	{
		const FReferenceSkeleton& BodySkeleton = Body->GetSkeletalMeshAsset()->GetRefSkeleton();
		const int32 Root = BodySkeleton.FindBoneIndex(SeverBone);
		Hidden.Joint = FAnimationRuntime::GetComponentSpaceTransformRefPose(BodySkeleton, Root).GetLocation();
		// Down the limb: toward the bone below it furthest off (the next joint, not a twist bone at this one).
		FVector Down = FVector::ZeroVector;
		for (int32 Bone = Root + 1; Bone < BodySkeleton.GetNum(); ++Bone)
		{
			if (BodySkeleton.GetParentIndex(Bone) == Root)
			{
				const FVector Toward = FAnimationRuntime::GetComponentSpaceTransformRefPose(BodySkeleton, Bone).GetLocation() - Hidden.Joint;
				Down = Toward.SizeSquared() > Down.SizeSquared() ? Toward : Down;
			}
		}
		const int32 Parent = BodySkeleton.GetParentIndex(Root);
		if (Down.SizeSquared() < 1.0 && Parent != INDEX_NONE)
		{
			Down = Hidden.Joint - FAnimationRuntime::GetComponentSpaceTransformRefPose(BodySkeleton, Parent).GetLocation();
		}
		Hidden.Axis = Down.SizeSquared() < 1.0 ? FVector::UpVector : Down.GetSafeNormal();
		double Behind = 0.0;
		double Beyond = 0.0;
		double Radius = 0.0;
		for (const USkeletalMeshComponent* Layer : TArray<const USkeletalMeshComponent*>{ Body, FaceMesh })
		{
			const USkeletalMesh* LayerAsset = Layer ? Layer->GetSkeletalMeshAsset() : nullptr;
			const FSkeletalMeshRenderData* LayerRender = LayerAsset ? LayerAsset->GetResourceForRendering() : nullptr;
			const int32 LayerRoot = LayerAsset ? LayerAsset->GetRefSkeleton().FindBoneIndex(SeverBone) : INDEX_NONE;
			if (!LayerRender || LayerRender->LODRenderData.IsEmpty() || LayerRoot == INDEX_NONE)
			{
				continue;
			}
			const FReferenceSkeleton& Skeleton = LayerAsset->GetRefSkeleton();
			TArray<bool> InLimb;
			InLimb.Init(false, Skeleton.GetNum());
			for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
			{
				InLimb[Bone] = Bone == LayerRoot || (Skeleton.GetParentIndex(Bone) != INDEX_NONE && InLimb[Skeleton.GetParentIndex(Bone)]);
			}
			const FSkeletalMeshLODRenderData& Lod = LayerRender->LODRenderData[0];
			const FSkinWeightVertexBuffer& Weights = Lod.SkinWeightVertexBuffer;
			for (const FSkelMeshRenderSection& Section : Lod.RenderSections)
			{
				for (uint32 Vertex = Section.BaseVertexIndex; Vertex < Section.BaseVertexIndex + Section.NumVertices; ++Vertex)
				{
					double Share = 0.0;
					double All = 0.0;
					for (uint32 Influence = 0; Influence < Weights.GetMaxBoneInfluences(); ++Influence)
					{
						const double Weight = Weights.GetBoneWeight(Vertex, Influence);
						const int32 Local = Weights.GetBoneIndex(Vertex, Influence);
						All += Weight;
						Share += Section.BoneMap.IsValidIndex(Local) && InLimb.IsValidIndex(Section.BoneMap[Local]) && InLimb[Section.BoneMap[Local]] ? Weight : 0.0;
					}
					Share = All > 0.0 ? Share / All : 0.0;
					if (Share <= SeverCuffLeastWeight || Share >= 1.0 - SeverCuffLeastWeight)
					{
						continue;
					}
					const FVector From = FVector(Lod.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(Vertex)) - Hidden.Joint;
					const double Along = FVector::DotProduct(From, Hidden.Axis);
					Behind = FMath::Max(Behind, -Along);
					Beyond = FMath::Max(Beyond, Along);
					Radius = FMath::Max(Radius, (From - Hidden.Axis * Along).Size());
				}
			}
		}
		Hidden.Behind = static_cast<float>(Behind + SeverHideMarginCm);
		Hidden.Beyond = static_cast<float>(Beyond + SeverHideMarginCm);
		Hidden.Radius = Radius > 0.0 ? static_cast<float>(Radius + SeverHideMarginCm) : 0.f;
		UE_LOG(LogAedir, Log, TEXT("[Sever] %s: the body's own skin hidden round the joint, %.1f cm back and %.1f cm on along the limb, %.1f cm round"),
			*SeverBone.ToString(), Hidden.Behind, Hidden.Beyond, Hidden.Radius);
		if (Zone)
		{
			*Zone = Hidden;
		}
	}
	// Whether a point of the skin in the rest pose lies where the body's own is hidden.
	const auto InHidden = [&Hidden](const FVector& Rest)
	{
		const FVector From = Rest - Hidden.Joint;
		const double Along = FVector::DotProduct(From, Hidden.Axis);
		return Hidden.Radius > 0.f && Along > -Hidden.Behind && Along < Hidden.Beyond && (From - Hidden.Axis * Along).SizeSquared() < FMath::Square(Hidden.Radius);
	};

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// The piece is placed without the body's size as a scale: the physics takes a scaled hull only in a wrapper, and a bare
	// one with a scale breaks its queries, so the size goes into the vertices instead.
	FTransform PieceTransform = Body->GetComponentTransform();
	const FVector BodySize = PieceTransform.GetScale3D();
	PieceTransform.SetScale3D(FVector::OneVector);
	AActor* Piece = World->SpawnActor<AActor>(AActor::StaticClass(), PieceTransform, Params);
	if (!Piece)
	{
		return nullptr;
	}
	UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Piece);
	Mesh->bUseComplexAsSimpleCollision = false;
	Mesh->bUseAsyncCooking = false;
	Piece->SetRootComponent(Mesh);
	Mesh->SetWorldTransform(PieceTransform);
	Mesh->RegisterComponent();
	const auto AddPart = [Piece, Mesh](const TCHAR* Name)
	{
		UProceduralMeshComponent* Part = NewObject<UProceduralMeshComponent>(Piece, Name);
		Part->SetupAttachment(Mesh);
		Part->RegisterComponent();
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Part;
	};
	UProceduralMeshComponent* PieceMuscle = Muscle && Muscle->IsVisible() ? AddPart(TEXT("PieceMuscle")) : nullptr;

	// The cut itself: the plane of the blow through the joint, keeping the side away from the body.
	const FVector JointWorld = Body->GetBoneLocation(SeverBone);
	const FVector ParentWorld = Body->GetBoneLocation(Body->GetParentBone(SeverBone));
	FVector Normal = (JointWorld - ParentWorld).GetSafeNormal();
	// A hip or a shoulder sits out to the side of the trunk, so the way to it from the trunk is no way along the limb: a cut
	// square to that would run down the thigh. There the limb's own way counts for most.
	for (const TPair<const TCHAR*, const TCHAR*>& Ball : { TPair<const TCHAR*, const TCHAR*>(TEXT("thigh"), TEXT("calf")), TPair<const TCHAR*, const TCHAR*>(TEXT("upperarm"), TEXT("lowerarm")) })
	{
		const FName Next(*SeverBone.ToString().Replace(Ball.Key, Ball.Value));
		if (Next != SeverBone && Body->GetBoneIndex(Next) != INDEX_NONE)
		{
			Normal = (Normal * SeverBallParentShare + (Body->GetBoneLocation(Next) - JointWorld).GetSafeNormal()).GetSafeNormal();
			break;
		}
	}
	// The blade decides the tilt of the cut, but never so far that it runs along the limb.
	if (!PlaneNormal.IsNearlyZero())
	{
		const FVector Blade = FVector::DotProduct(PlaneNormal, Normal) >= 0.0 ? PlaneNormal : -PlaneNormal;
		Normal = (Normal + Blade.GetSafeNormal() * 0.6).GetSafeNormal();
	}
	// Seen from the piece. A triangle goes with the limb when any of its corners does, so that the cut runs through whole
	// skin; its corners that are the body's own are let down onto the body's side of the cut, or a body's part beyond the
	// plane (the slope of the shoulders past the root of the neck) would go with the limb as a flap.
	const FVector CutOrigin = PieceTransform.InverseTransformPosition(JointWorld);
	const FVector CutNormal = PieceTransform.InverseTransformVectorNoScale(Normal);
	const auto KeepOnBodySide = [&CutOrigin, &CutNormal](const FVector& Point)
	{
		const double Over = FVector::DotProduct(Point - CutOrigin, CutNormal) + SeverBodyCornerUnderCm;
		return Over > 0.0 ? Point - CutNormal * Over : Point;
	};

	TArray<FVector> HullPoints;
	// The limb's points by the part they move with.
	TMap<FName, TArray<FVector>> PartPoints;
	int32 MadeSections = 0;
	TArray<TPair<FSeverPart, UMaterialInterface*>> Whole;
	// The stump's copies of the skin, each hung on the bone that moves most of it.
	struct FSeverCuff
	{
		FSeverPart Part;
		UMaterialInterface* Material = nullptr;
		FName Bone;
	};
	TArray<FSeverCuff> Cuffs;
	// Where the body goes past the cut with skin the limb's outline does not take in (the side of the chest under an arm cut
	// off at the shoulder, the slope of the shoulders under the neck): flat on the cut, three points a triangle.
	const FString SeverName = SeverBone.ToString();
	const bool bAtTrunk = SeverName.StartsWith(TEXT("upperarm")) || SeverName.StartsWith(TEXT("thigh")) || SeverName.StartsWith(TEXT("neck")) || SeverName.StartsWith(TEXT("head"));
	TArray<FVector> TrunkFace;
	// What is worn over the skin is cut at the plane on its own, after the skin: the cut face is the skin's outline alone,
	// not the clothes' round it.
	TArray<TPair<FSeverPart, UMaterialInterface*>> Worn;
	for (USkeletalMeshComponent* Layer : Layers)
	{
	USkeletalMesh* LayerAsset = Layer->GetSkeletalMeshAsset();
	FSkeletalMeshRenderData* LayerRender = LayerAsset ? LayerAsset->GetResourceForRendering() : nullptr;
	const int32 LayerRoot = LayerAsset ? LayerAsset->GetRefSkeleton().FindBoneIndex(SeverBone) : INDEX_NONE;
	if (!LayerRender || LayerRender->LODRenderData.IsEmpty() || LayerRoot == INDEX_NONE)
	{
		continue;
	}
	const FSkeletalMeshLODRenderData& Lod = LayerRender->LODRenderData[0];
	const FReferenceSkeleton& Skeleton = LayerAsset->GetRefSkeleton();
	const bool bMuscle = Layer == Muscle;
	const FVector JointBind = FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, LayerRoot).GetLocation();

	// Which bones go with the limb.
	TArray<bool> InLimb;
	InLimb.Init(false, Skeleton.GetNum());
	for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
	{
		InLimb[Bone] = Bone == LayerRoot || (Skeleton.GetParentIndex(Bone) != INDEX_NONE && InLimb[Skeleton.GetParentIndex(Bone)]);
	}
	const TArray<bool> Far = SeverFarBones(Skeleton, LayerRoot);
	// What was cut off the limb before is not on it any more.
	TArray<bool> Gone;
	Gone.Init(false, Skeleton.GetNum());
	for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
	{
		const int32 InBody = Body->GetBoneIndex(Skeleton.GetBoneName(Bone));
		const int32 Parent = Skeleton.GetParentIndex(Bone);
		Gone[Bone] = InBody != INDEX_NONE ? Body->IsBoneHidden(InBody) : Parent != INDEX_NONE && Gone[Parent];
	}
	// The part each bone of the limb moves with: itself or the nearest bone above it that is one of the limb's parts.
	TArray<FName> PartOf;
	PartOf.Init(NAME_None, Skeleton.GetNum());
	for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
	{
		if (!InLimb[Bone])
		{
			continue;
		}
		const FString Name = Skeleton.GetBoneName(Bone).ToString().ToLower();
		bool bPart = !Name.Contains(TEXT("twist"));
		if (bPart)
		{
			bPart = false;
			for (const TCHAR* PartBone : SeverPartBones)
			{
				bPart |= Name.StartsWith(PartBone);
			}
		}
		const int32 Parent = Skeleton.GetParentIndex(Bone);
		PartOf[Bone] = bPart || Bone == LayerRoot || Parent == INDEX_NONE ? Skeleton.GetBoneName(Bone) : PartOf[Parent];
	}

	// The vertices as the body stands this very moment, put into the frame of the body.
	// A layer worn over the body follows the body's own pose and keeps none of its own (asking it for one fails): its bones are
	// put where the body's bones of the same name are, in the body's frame.
	TArray<FMatrix44f> RefToLocals;
	const bool bFollower = Layer != Body;
	if (bFollower)
	{
		const TArray<FMatrix44f>& RefInverse = LayerAsset->GetRefBasesInvMatrix();
		const TArray<FTransform>& BodyPose = Body->GetComponentSpaceTransforms();
		RefToLocals.SetNum(RefInverse.Num());
		// A bone the body lacks (the face's own, under the head) stands as the layer's rest pose has it on its parent, as
		// drawn: left where the rest pose has it in the body's frame, the face was torn off the head and stretched.
		TArray<FTransform> LayerPose;
		LayerPose.SetNum(RefInverse.Num());
		for (int32 Bone = 0; Bone < RefInverse.Num(); ++Bone)
		{
			const int32 InBody = Body->GetBoneIndex(Skeleton.GetBoneName(Bone));
			const int32 Parent = Skeleton.GetParentIndex(Bone);
			LayerPose[Bone] = BodyPose.IsValidIndex(InBody) ? BodyPose[InBody]
				: Skeleton.GetRefBonePose()[Bone] * (Parent != INDEX_NONE ? LayerPose[Parent] : FTransform::Identity);
			RefToLocals[Bone] = RefInverse[Bone] * FMatrix44f(LayerPose[Bone].ToMatrixWithScale());
		}
	}
	else
	{
		Layer->CacheRefToLocalMatrices(RefToLocals);
	}
	TArray<FVector3f> Skinned;
	Timed(TEXT("SeverSetUp"));
	// A garment with cloth on it (the shirt, the braies) is asked for its skinned vertices with the cloth's share at nothing:
	// else the engine wants the cloth's own simulated points, which a garment following the body's pose often has none of.
	const float ClothShare = Layer->ClothBlendWeight;
	Layer->ClothBlendWeight = 0.f;
	USkeletalMeshComponent::ComputeSkinnedPositions(Layer, Skinned, RefToLocals, Lod, Lod.SkinWeightVertexBuffer);
	Layer->ClothBlendWeight = ClothShare;
	Timed(TEXT("SeverSkinning"));
	if (Skinned.IsEmpty())
	{
		UE_LOG(LogAedir, Warning, TEXT("Sever: %s cannot be read on the CPU, run the content commandlet."), *LayerAsset->GetName());
		continue;
	}
	const FTransform LayerToBody = bFollower ? FTransform::Identity : Layer->GetComponentTransform().GetRelativeTransform(Body->GetComponentTransform());
	for (FVector3f& Point : Skinned)
	{
		Point = FVector3f(LayerToBody.TransformPosition(FVector(Point)) * BodySize);
	}

	const FRawStaticIndexBuffer16or32Interface* Indices = Lod.MultiSizeIndexContainer.GetIndexBuffer();
	const FSkinWeightVertexBuffer& Weights = Lod.SkinWeightVertexBuffer;
	const FStaticMeshVertexBuffer& Static = Lod.StaticVertexBuffers.StaticMeshVertexBuffer;

	for (int32 SectionIndex = 0; SectionIndex < Lod.RenderSections.Num(); ++SectionIndex)
	{
		const FSkelMeshRenderSection& Section = Lod.RenderSections[SectionIndex];
		TMap<int32, int32> Remap;
		FSeverPart Part;
		TArray<FVector>& Vertices = Part.Vertices;
		TArray<int32> FarTriangles;

		// The bone that moves a vertex most.
		const auto MainBone = [&](int32 Vertex)
		{
			int32 BestBone = INDEX_NONE;
			uint16 BestWeight = 0;
			const int32 LocalVertex = Vertex - Section.BaseVertexIndex;
			for (uint32 Influence = 0; Influence < Weights.GetMaxBoneInfluences(); ++Influence)
			{
				const uint16 Weight = Weights.GetBoneWeight(Vertex, Influence);
				if (Weight > BestWeight)
				{
					BestWeight = Weight;
					BestBone = Section.BoneMap.IsValidIndex(Weights.GetBoneIndex(Vertex, Influence)) ? Section.BoneMap[Weights.GetBoneIndex(Vertex, Influence)] : INDEX_NONE;
				}
			}
			return LocalVertex >= 0 && InLimb.IsValidIndex(BestBone) ? BestBone : INDEX_NONE;
		};

		// How much of a vertex the limb moves in all.
		const auto ShareOf = [&](int32 Vertex, const TArray<bool>& Which)
		{
			double Share = 0.0;
			double All = 0.0;
			for (uint32 Influence = 0; Influence < Weights.GetMaxBoneInfluences(); ++Influence)
			{
				const double Weight = Weights.GetBoneWeight(Vertex, Influence);
				const int32 Local = Weights.GetBoneIndex(Vertex, Influence);
				All += Weight;
				Share += Section.BoneMap.IsValidIndex(Local) && Which[Section.BoneMap[Local]] ? Weight : 0.0;
			}
			return All > 0.0 ? Share / All : 0.0;
		};
		// Each vertex's share of the limb and of what is gone, worked out once: a vertex is in up to a dozen triangles.
		TArray<float> LimbShares;
		TArray<float> GoneShares;
		LimbShares.Init(-1.f, Skinned.Num());
		GoneShares.Init(-1.f, Skinned.Num());
		const auto LimbShare = [&](int32 Vertex)
		{
			float& Known = LimbShares[Vertex];
			Known = Known < 0.f ? static_cast<float>(ShareOf(Vertex, InLimb)) : Known;
			return static_cast<double>(Known);
		};
		const auto GoneShare = [&](int32 Vertex)
		{
			float& Known = GoneShares[Vertex];
			Known = Known < 0.f ? static_cast<float>(ShareOf(Vertex, Gone)) : Known;
			return static_cast<double>(Known);
		};
		// A vertex belongs to the limb when its bones move a fair part of it, so the plane of the cut and not the edge of the
		// limb's own skin ends the piece.
		const auto IsInLimb = [&](int32 Vertex)
		{
			return LimbShare(Vertex) > SeverLimbLeastShare;
		};
		// How a direction on the skin lies as the body stands.
		const auto Turned = [&](int32 Vertex, const FVector3f& Rest)
		{
			FVector3f Sum = FVector3f::ZeroVector;
			for (uint32 Influence = 0; Influence < Weights.GetMaxBoneInfluences(); ++Influence)
			{
				const int32 Local = Weights.GetBoneIndex(Vertex, Influence);
				const float Weight = Weights.GetBoneWeight(Vertex, Influence);
				if (Weight > 0.f && Section.BoneMap.IsValidIndex(Local) && RefToLocals.IsValidIndex(Section.BoneMap[Local]) && !Gone[Section.BoneMap[Local]])
				{
					Sum += FVector3f(RefToLocals[Section.BoneMap[Local]].TransformVector(Rest)).GetSafeNormal() * Weight;
				}
			}
			return LayerToBody.TransformVectorNoScale(FVector(Sum.IsNearlyZero() ? Rest : Sum)).GetSafeNormal();
		};
		const auto AddVertex = [&](FSeverPart& To, int32 Vertex, const FVector& At)
		{
			To.Normals.Add(Turned(Vertex, FVector3f(Static.VertexTangentZ(Vertex))));
			To.UV.Add(FVector2D(Static.GetVertexUV(Vertex, 0)));
			const FVector Bind = FVector(Lod.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(Vertex)) - JointBind;
			const FVector BindNormal = FVector(FVector3f(Static.VertexTangentZ(Vertex)));
			To.UV1.Add(FVector2D(Bind.X, Bind.Y));
			To.UV2.Add(FVector2D(Bind.Z, BindNormal.X));
			To.UV3.Add(FVector2D(BindNormal.Y, BindNormal.Z));
			// The way the skin's normal map turns follows the mesh's own sign for each vertex: drawn always one way, half the
			// skin was lit as if its bumps were turned over, a shade off the body round it.
			To.Tangents.Add(FProcMeshTangent(Turned(Vertex, FVector3f(Static.VertexTangentX(Vertex))), Static.VertexTangentZ(Vertex).W < 0.f));
			if (To.Colors.Num() == To.Vertices.Num())
			{
				const FColorVertexBuffer& Painted = Lod.StaticVertexBuffers.ColorVertexBuffer;
				To.Colors.Add(Painted.GetNumVertices() > static_cast<uint32>(Vertex) ? Painted.VertexColor(Vertex) : FColor::White);
			}
			return To.Vertices.Add(At);
		};
		// Hidden bones are drawn shrunk to one point carried by the bone they hang from: where that bone carries the rest
		// pose's origin (by the feet), not at the joint.
		const FName HangsOn = Body->GetParentBone(SeverBone);
		const FTransform HangsOnRest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Body->GetSkeletalMeshAsset()->GetRefSkeleton(), Body->GetBoneIndex(HangsOn));
		const FVector DrawnInTo = PieceTransform.InverseTransformPosition(Body->GetBoneTransform(Body->GetBoneIndex(HangsOn)).TransformPosition(HangsOnRest.InverseTransformPosition(FVector::ZeroVector)));
		// Where a point of the stump's skin lies: at the cut as the body stands, and further off it drawn in as the body's own is
		// with the limb's bones hidden, so the one runs into the other.
		// On the body's own skin, hidden round the joint, the stump's copy lies as the skin stood.
		const bool bHides = Layer == Body || Layer == FaceMesh;
		const auto CuffPoint = [&](int32 Vertex)
		{
			const FVector Stands(Skinned[Vertex]);
			if (bHides)
			{
				return Stands + Turned(Vertex, FVector3f(Static.VertexTangentZ(Vertex))) * SeverCuffOverCm;
			}
			const double Share = LimbShare(Vertex);
			const double Behind = -FVector::DotProduct(Stands - CutOrigin, CutNormal);
			const double Own = FMath::SmoothStep(SeverCuffLeastWeight * 2.0, 0.15, Share) * (1.0 - FMath::SmoothStep(SeverCuffMostCm * 0.5, SeverCuffMostCm, Behind));
			return FMath::Lerp(FMath::Lerp(Stands, DrawnInTo, Share), Stands, Own) + Turned(Vertex, FVector3f(Static.VertexTangentZ(Vertex))) * SeverCuffOverCm;
		};
		int32 LeftOut = 0;
		// The skin round the joint, by the body's bone it hangs on: cut at the plane, and (the body's own skin that does not
		// go with the limb, or goes with it only in part) whole, wherever the plane runs (under an arm cut off at the shoulder
		// the plane runs down through the side of the chest and the armpit).
		struct FCuffGroup
		{
			FSeverPart Cut;
			TMap<int32, int32> CutRemap;
			FSeverPart Whole;
			TMap<int32, int32> WholeRemap;
		};
		TMap<FName, FCuffGroup> CuffGroups;
		// The body's bones that move a vertex, by the body's own count. What the limb's bones moved of it goes to the body's own
		// bones that move it too, so it goes on moving as the skin beside it does; only what the limb moved alone (the end
		// of the stump) is fixed to the bone the limb hung from, the less the more of it the body's own bones moved.
		const int32 HangsOnIndex = Body->GetBoneIndex(HangsOn);
		const auto BodyBones = [&](int32 Vertex, FIntVector4& OutBones, FVector4f& OutWeights)
		{
			TArray<TPair<int32, float>, TInlineAllocator<12>> Own;
			float Limb = 0.f;
			float Mine = 0.f;
			for (uint32 Influence = 0; Influence < static_cast<uint32>(Lod.SkinWeightVertexBuffer.GetMaxBoneInfluences()); ++Influence)
			{
				const float Weight = Lod.SkinWeightVertexBuffer.GetBoneWeight(Vertex, Influence);
				const int32 Local = Lod.SkinWeightVertexBuffer.GetBoneIndex(Vertex, Influence);
				const int32 Bone = Section.BoneMap.IsValidIndex(Local) ? Section.BoneMap[Local] : INDEX_NONE;
				if (Weight <= 0.f || !InLimb.IsValidIndex(Bone))
				{
					continue;
				}
				const int32 InBody = InLimb[Bone] ? INDEX_NONE : Body->GetBoneIndex(Skeleton.GetBoneName(Bone));
				if (InBody == INDEX_NONE)
				{
					Limb += Weight;
					continue;
				}
				Mine += Weight;
				if (TPair<int32, float>* Same = Own.FindByPredicate([InBody](const TPair<int32, float>& Each) { return Each.Key == InBody; }))
				{
					Same->Value += Weight;
				}
				else
				{
					Own.Emplace(InBody, Weight);
				}
			}
			const float All = FMath::Max(Mine + Limb, UE_KINDA_SMALL_NUMBER);
			const float Fixed = Limb * (1.f - FMath::SmoothStep(0.f, static_cast<float>(SeverStumpFollowsShare), Mine / All));
			for (TPair<int32, float>& Each : Own)
			{
				Each.Value += Mine > 0.f ? (Limb - Fixed) * Each.Value / Mine : 0.f;
			}
			if (Fixed > 0.f || Own.IsEmpty())
			{
				if (TPair<int32, float>* Same = Own.FindByPredicate([HangsOnIndex](const TPair<int32, float>& Each) { return Each.Key == HangsOnIndex; }))
				{
					Same->Value += Fixed;
				}
				else
				{
					Own.Emplace(HangsOnIndex, Own.IsEmpty() ? 1.f : Fixed);
				}
			}
			Own.Sort([](const TPair<int32, float>& X, const TPair<int32, float>& Y) { return X.Value > Y.Value; });
			OutBones = FIntVector4(INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE);
			OutWeights = FVector4f(0.f, 0.f, 0.f, 0.f);
			float Kept = 0.f;
			for (int32 Slot = 0; Slot < 4 && Slot < Own.Num(); ++Slot)
			{
				Kept += Own[Slot].Value;
			}
			for (int32 Slot = 0; Slot < 4 && Slot < Own.Num(); ++Slot)
			{
				OutBones[Slot] = Own[Slot].Key;
				OutWeights[Slot] = Kept > 0.f ? Own[Slot].Value / Kept : 0.f;
			}
		};

		for (uint32 Triangle = 0; Triangle < Section.NumTriangles; ++Triangle)
		{
			const uint32 First = Section.BaseIndex + Triangle * 3;
			const int32 Corners[3] = { static_cast<int32>(Indices->Get(First)), static_cast<int32>(Indices->Get(First + 1)), static_cast<int32>(Indices->Get(First + 2)) };
			const bool bOnLimb = IsInLimb(Corners[0]) || IsInLimb(Corners[1]) || IsInLimb(Corners[2]);
			const auto RestOf = [&](int32 Vertex) { return FVector(Lod.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(Vertex)); };
			const bool bCuff = bHides ? InHidden(RestOf(Corners[0])) || InHidden(RestOf(Corners[1])) || InHidden(RestOf(Corners[2]))
				: LimbShare(Corners[0]) > SeverCuffLeastWeight || LimbShare(Corners[1]) > SeverCuffLeastWeight || LimbShare(Corners[2]) > SeverCuffLeastWeight;
			if (!bMuscle && bCuff)
			{
				bool bNear = true;
				for (const int32 Corner : Corners)
				{
					const int32 Bone = MainBone(Corner);
					bNear &= (Bone == INDEX_NONE || !Far[Bone]) && GoneShare(Corner) <= SeverCuffLeastWeight
						&& (bHides || FVector::DotProduct(FVector(Skinned[Corner]) - CutOrigin, CutNormal) > -(SeverCuffMostCm + SeverCuffOverlapCm));
				}
				const bool bStays = bHides && (!bOnLimb || (LimbShare(Corners[0]) < SeverStumpKeepsShare && LimbShare(Corners[1]) < SeverStumpKeepsShare && LimbShare(Corners[2]) < SeverStumpKeepsShare));
				FCuffGroup& Group = CuffGroups.FindOrAdd(bNear ? HangsOn : NAME_None);
				FSeverPart& Into = bStays ? Group.Whole : Group.Cut;
				TMap<int32, int32>& IntoRemap = bStays ? Group.WholeRemap : Group.CutRemap;
				for (int32 Index = 0; bNear && Index < 3; ++Index)
				{
					int32* Known = IntoRemap.Find(Corners[Index]);
					if (!Known && bHides && Into.SkinBones.Num() == Into.Vertices.Num())
					{
						FIntVector4 MovedBy;
						FVector4f MovedShares;
						BodyBones(Corners[Index], MovedBy, MovedShares);
						Into.SkinBones.Add(MovedBy);
						Into.SkinWeights.Add(MovedShares);
					}
					Into.Triangles.Add(Known ? *Known : IntoRemap.Add(Corners[Index], AddVertex(Into, Corners[Index], CuffPoint(Corners[Index]))));
				}
			}
			if (!bOnLimb)
			{
				continue;
			}
			bool bFar = true;
			bool bGone = false;
			for (const int32 Corner : Corners)
			{
				const int32 Bone = MainBone(Corner);
				bFar &= Bone != INDEX_NONE && Far[Bone];
				bGone |= GoneShare(Corner) > SeverCuffLeastWeight;
			}
			if (bGone)
			{
				++LeftOut;
				continue;
			}
			TArray<int32>& Into = bFar ? FarTriangles : Part.Triangles;
			for (const int32 Corner : Corners)
			{
				int32* Known = Remap.Find(Corner);
				if (!Known)
				{
					if (const int32 Bone = MainBone(Corner); !bMuscle && Bone != INDEX_NONE && InLimb[Bone])
					{
						PartPoints.FindOrAdd(PartOf[Bone]).Add(FVector(Skinned[Corner]));
					}
					const int32 New = AddVertex(Part, Corner, IsInLimb(Corner) ? FVector(Skinned[Corner]) : KeepOnBodySide(FVector(Skinned[Corner])));
					Known = &Remap.Add(Corner, New);
				}
				Into.Add(*Known);
			}
		}

		UE_CLOG(LeftOut > 0, LogAedir, Log, TEXT("[Sever] %s: %d triangles of %s already gone with an earlier cut"), *SeverBone.ToString(), LeftOut, *LayerAsset->GetName());
		if (bMuscle)
		{
			Part.Cut(CutOrigin + CutNormal * SeverMuscleInsideCm, CutNormal);
			Part.Triangles.Append(FarTriangles);
			Part.AddTo(PieceMuscle, Layer->GetMaterial(Section.MaterialIndex));
			continue;
		}
		CuffGroups.Remove(NAME_None);
		if (!CuffGroups.IsEmpty())
		{
			int32 MaterialIndex = Section.MaterialIndex;
			if (const FSkeletalMeshLODInfo* LodInfo = LayerAsset->GetLODInfo(0); LodInfo && LodInfo->LODMaterialMap.IsValidIndex(SectionIndex) && LodInfo->LODMaterialMap[SectionIndex] != INDEX_NONE)
			{
				MaterialIndex = LodInfo->LODMaterialMap[SectionIndex];
			}
			for (TPair<FName, FCuffGroup>& Group : CuffGroups)
			{
				FSeverPart& Cut = Group.Value.Cut;
				if (!Cut.Triangles.IsEmpty())
				{
					// What of the body's own skin goes past the plane at the trunk is laid flat on it, for the stump's cut face to
					// be the body's whole cross-section, not the limb's outline alone.
					if (bHides && bAtTrunk)
					{
						FSeverPart Past = Cut;
						Past.Cut(CutOrigin, CutNormal);
						for (const int32 Vertex : Past.Triangles)
						{
							TrunkFace.Add(FVector::PointPlaneProject(Past.Vertices[Vertex], CutOrigin, CutNormal));
						}
					}
					Cut.Cut(CutOrigin, -CutNormal);
					Cuffs.Add({ MoveTemp(Cut), Layer->GetMaterial(MaterialIndex), Group.Key });
				}
				if (!Group.Value.Whole.Triangles.IsEmpty())
				{
					Cuffs.Add({ MoveTemp(Group.Value.Whole), Layer->GetMaterial(MaterialIndex), Group.Key });
				}
			}
		}
		if (!Part.Triangles.IsEmpty() || !FarTriangles.IsEmpty())
		{
			// A level of detail may map its sections onto the mesh's materials its own way (the face's does): that map wins.
			int32 MaterialIndex = Section.MaterialIndex;
			if (const FSkeletalMeshLODInfo* LodInfo = LayerAsset->GetLODInfo(0); LodInfo && LodInfo->LODMaterialMap.IsValidIndex(SectionIndex) && LodInfo->LODMaterialMap[SectionIndex] != INDEX_NONE)
			{
				MaterialIndex = LodInfo->LODMaterialMap[SectionIndex];
			}
			UE_LOG(LogAedir, Verbose, TEXT("[Sever] %s section %d of %s: %d triangles, material %s"), *SeverBone.ToString(), SectionIndex, *LayerAsset->GetName(), (Part.Triangles.Num() + FarTriangles.Num()) / 3, *GetNameSafe(Layer->GetMaterial(MaterialIndex)));
			if (Layer != Body && Layer != FaceMesh)
			{
				FSeverPart Cloth = Part;
				Cloth.Triangles.Append(FarTriangles);
				Cloth.Cut(CutOrigin, CutNormal);
				Worn.Emplace(MoveTemp(Cloth), Layer->GetMaterial(MaterialIndex));
				FarTriangles.Reset();
			}
			else
			{
				Part.Cut(CutOrigin - CutNormal * SeverEdgeKeepCm, CutNormal);
				Part.AddTo(Mesh, Layer->GetMaterial(MaterialIndex));
				++MadeSections;
			}
			const int32 Step = FMath::Max(Vertices.Num() / SeverHullPoints, 1);
			for (int32 Index = 0; Index < Vertices.Num(); Index += Step)
			{
				HullPoints.Add(Vertices[Index]);
			}
			if (!FarTriangles.IsEmpty())
			{
				Part.Triangles = MoveTemp(FarTriangles);
				Whole.Emplace(MoveTemp(Part), Layer->GetMaterial(MaterialIndex));
			}
		}
		Timed(TEXT("SeverWalk"));
	}
	}

	if (MadeSections == 0)
	{
		Piece->Destroy();
		return nullptr;
	}


	UProceduralMeshComponent* Other = nullptr;
	const int32 SkinSections = Mesh->GetNumSections();
	UKismetProceduralMeshLibrary::SliceProceduralMesh(Mesh, JointWorld, Normal, false, Other, EProcMeshSliceCapOption::CreateNewSectionForCap, SeverFlesh());
	Timed(TEXT("SeverSlice"));
	const TOptional<FProcMeshSection> Cap = Mesh->GetNumSections() > SkinSections ? TOptional<FProcMeshSection>(*Mesh->GetProcMeshSection(SkinSections)) : TOptional<FProcMeshSection>();
	// The outline the slice left, as triangles on the cut: what both cut faces are made over.
	TArray<FVector> Across;
	if (Cap)
	{
		SeverCapPoints(*Cap, Across);
	}
	if (Across.IsEmpty())
	{
		// No outline to be had: a plain round one about as wide as the limb there.
		double Round = 0.0;
		int32 Near = 0;
		for (const FVector& Point : HullPoints)
		{
			if (FVector::Dist(Point, CutOrigin) < 16.0)
			{
				Round += FVector::VectorPlaneProject(Point - CutOrigin, CutNormal).Size();
				++Near;
			}
		}
		Round = Near > 0 ? FMath::Clamp(Round / Near, 2.5, 8.0) : 4.0;
		const FVector AxisX = FVector::CrossProduct(CutNormal, FMath::Abs(CutNormal.Z) > 0.9 ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal() * Round;
		constexpr int32 Sides = 20;
		for (int32 Side = 0; Side < Sides; ++Side)
		{
			Across.Append({ CutOrigin, CutOrigin + AxisX.RotateAngleAxis(360.0 * Side / Sides, CutNormal), CutOrigin + AxisX.RotateAngleAxis(360.0 * (Side + 1) / Sides, CutNormal) });
		}
	}
	// The muscles the cut goes through, off the body's own muscle model as it stands now.
	const FAedirCutSectionLook Plain;
	const FAedirCutSectionLook& Look = SectionLook ? *SectionLook : Plain;
	// At the shoulder, the hip and the neck the limb's skin ends where the trunk's begins, triangle by triangle: the notches
	// that leaves in the piece's edge are evened out, the skin and the face in it alike.
	TArray<FVector> PieceAcross = Across;
	if (bAtTrunk && Cap && Look.EdgeSmoothTimes > 0)
	{
		TArray<FVector> Was;
		TArray<FVector> Now;
		TArray<FVector> Filled;
		double Before = 0.0;
		double After = 0.0;
		for (const TArray<FVector>& Loop : AedirCutSection::FindOutline(Across))
		{
			TArray<FVector> Even = Loop;
			for (int32 Time = 0; Time < Look.EdgeSmoothTimes; ++Time)
			{
				const TArray<FVector> Last = Even;
				for (int32 Index = 0; Index < Even.Num(); ++Index)
				{
					const FVector& A = Last[(Index + Last.Num() - 1) % Last.Num()];
					const FVector& B = Last[(Index + 1) % Last.Num()];
					const double Straight = FVector::DotProduct((Last[Index] - A).GetSafeNormal(), (B - Last[Index]).GetSafeNormal());
					Even[Index] = FMath::Lerp(Last[Index], (A + B) * 0.5, 0.6 * FMath::SmoothStep(0.05, 0.6, 1.0 - Straight));
				}
			}
			Before += AedirCutSection::GetLoopArea(Loop, CutNormal);
			After += AedirCutSection::GetLoopArea(Even, CutNormal);
			Filled.Append(AedirCutSection::FillLoop(Even, CutNormal));
			Was.Append(Loop);
			Now.Append(Even);
		}
		// Not when it would change the cut's shape by much.
		if (!Filled.IsEmpty() && After > Before * 0.75)
		{
			PieceAcross = MoveTemp(Filled);
			for (int32 SectionIndex = 0; SectionIndex < SkinSections; ++SectionIndex)
			{
				FProcMeshSection Skin = *Mesh->GetProcMeshSection(SectionIndex);
				bool bMoved = false;
				for (FProcMeshVertex& Vertex : Skin.ProcVertexBuffer)
				{
					if (FMath::Abs(FVector::DotProduct(Vertex.Position - CutOrigin, CutNormal)) > SeverOnCutCm)
					{
						continue;
					}
					int32 Nearest = INDEX_NONE;
					double Off = FMath::Square(SeverOnCutCm);
					for (int32 Index = 0; Index < Was.Num(); ++Index)
					{
						if (const double Far = FVector::DistSquared(Was[Index], Vertex.Position); Far < Off)
						{
							Off = Far;
							Nearest = Index;
						}
					}
					if (Nearest != INDEX_NONE)
					{
						Vertex.Position = Now[Nearest];
						bMoved = true;
					}
				}
				if (bMoved)
				{
					Mesh->SetProcMeshSection(SectionIndex, Skin);
				}
			}
		}
		UE_LOG(LogAedir, Log, TEXT("[Sever] %s: the piece's edge evened out, %d points, %.1f to %.1f cm2"), *SeverBone.ToString(), Was.Num(), Before, After);
	}
	const TArray<FAedirMuscleLine> MuscleLines = AedirCutSection::FindMuscles(Body, SeverBone, PieceTransform, BodySize, CutOrigin, CutNormal);
	Timed(TEXT("SeverMuscles"));
	const FName HungFrom = Body->GetParentBone(SeverBone);
	UProceduralMeshComponent* PieceBones = AddPart(TEXT("PieceBones"));
	TArray<FVector> PieceBoneEnds;
	SeverBones(PieceBones, Body, SeverBone, HungFrom, PieceTransform, BodySize, JointWorld, Normal, BoneProudCm, Look, true, PieceBoneEnds);
	Timed(TEXT("SeverBones"));
	// In the neck the pipes in front of the bone are cut through too.
	TArray<FAedirCutTube> Tubes;
	if (SeverFullFaces() && SeverName.StartsWith(TEXT("neck")))
	{
		FVector Spine = CutOrigin;
		if (!PieceBoneEnds.IsEmpty())
		{
			Spine = FVector::ZeroVector;
			for (const FVector& Point : PieceBoneEnds)
			{
				Spine += Point / PieceBoneEnds.Num();
			}
			Spine = FVector::PointPlaneProject(Spine, CutOrigin, CutNormal);
		}
		const FVector LeftWay = PieceTransform.InverseTransformVectorNoScale(Body->GetBoneLocation(TEXT("clavicle_l")) - Body->GetBoneLocation(TEXT("clavicle_r")));
		const FVector Side = FVector::VectorPlaneProject(LeftWay, CutNormal).GetSafeNormal();
		if (!Side.IsNearlyZero())
		{
			Tubes = SeverNeckTubes(PieceAcross, Spine, FVector::CrossProduct(CutNormal, Side).GetSafeNormal(), Side, Look);
			SeverAddTubes(PieceBones, Tubes, -CutNormal, Look.TubeDeepCm);
		}
		UE_LOG(LogAedir, Log, TEXT("[Sever] %s: %d pipes cut through"), *SeverBone.ToString(), Tubes.Num());
	}
	const int32 Seed = FMath::Rand() & ~1;
	const FAedirCutFace PieceFace = AedirCutSection::Make(PieceAcross, PieceBoneEnds, MuscleLines, CutOrigin, -CutNormal, Look, Seed, 0.f, Tubes);
	if (!PieceFace.Triangles.IsEmpty())
	{
		Mesh->CreateMeshSection(SkinSections, PieceFace.Vertices, PieceFace.Triangles, PieceFace.Normals, PieceFace.UV, PieceFace.Colors, TArray<FProcMeshTangent>(), false);
		Mesh->SetMaterial(SkinSections, SeverFlesh());
	}
	for (const TPair<FSeverPart, UMaterialInterface*>& Part : Whole)
	{
		Part.Key.AddTo(Mesh, Part.Value);
	}
	for (const TPair<FSeverPart, UMaterialInterface*>& Part : Worn)
	{
		Part.Key.AddTo(Mesh, Part.Value);
	}
	Timed(TEXT("SeverCap"));
	// The bone left on the body: what lies at the joint of the bone the limb hung from, its end standing a little out of the
	// flesh as the piece's does.
	TArray<FVector> StumpBoneEnds;
	if (UProceduralMeshComponent* StumpBones = NewObject<UProceduralMeshComponent>(Body->GetOwner()))
	{
		StumpBones->ComponentTags.Add(SeverStumpTag);
		StumpBones->ComponentTags.Add(SeverBone);
		StumpBones->SetWorldTransform(PieceTransform);
		StumpBones->RegisterComponent();
		StumpBones->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SeverBones(StumpBones, Body, SeverBone, HungFrom, PieceTransform, BodySize, JointWorld, Normal, BoneProudCm, Look, false, StumpBoneEnds);
		SeverAddTubes(StumpBones, Tubes, CutNormal, Look.TubeDeepCm);
		SeverHangFrom(StumpBones, PieceTransform, Body, HungFrom);
	}
	// The stump's cut face, over the limb's outline and what of the trunk the cut goes through beside it. Its edge moves with
	// the skin cut there, its middle with the bone the limb hung from.
	Across.Append(TrunkFace);
	// At the shoulder and the hip the body's own skin that stays goes past the cut here and there, and the opening left in it
	// does not lie flat: the face is made over the whole of that opening, and its edge goes to the skin's, wherever that is.
	TArray<FVector> Rim;
	if (SeverFullFaces() && bAtTrunk && !SeverName.StartsWith(TEXT("neck")) && !SeverName.StartsWith(TEXT("head")))
	{
		TArray<FVector> Skin;
		for (const FSeverCuff& Cuff : Cuffs)
		{
			if (Cuff.Part.SkinBones.Num() == Cuff.Part.Vertices.Num())
			{
				for (const int32 Vertex : Cuff.Part.Triangles)
				{
					Skin.Add(Cuff.Part.Vertices[Vertex]);
				}
			}
		}
		// Of the edges of that skin the opening is the one that lies nearest to the cut; the other is where the copy ends.
		double Flattest = SeverRimOffCm;
		for (TArray<FVector>& Loop : AedirCutSection::FindOutline(Skin))
		{
			double Off = 0.0;
			for (const FVector& Point : Loop)
			{
				Off += FMath::Abs(FVector::DotProduct(Point - CutOrigin, CutNormal)) / Loop.Num();
			}
			if (Loop.Num() >= 12 && Off < Flattest)
			{
				Flattest = Off;
				Rim = MoveTemp(Loop);
			}
		}
		TArray<FVector> Laid;
		for (const FVector& Point : Rim)
		{
			Laid.Add(FVector::PointPlaneProject(Point, CutOrigin, CutNormal));
		}
		double LimbArea = 0.0;
		for (const TArray<FVector>& Loop : AedirCutSection::FindOutline(PieceAcross))
		{
			LimbArea += AedirCutSection::GetLoopArea(Loop, CutNormal);
		}
		const double Area = AedirCutSection::GetLoopArea(Laid, CutNormal);
		const bool bUsed = Area > LimbArea * 0.7 && Area < LimbArea * 2.5;
		UE_LOG(LogAedir, Log, TEXT("[Sever] %s: the opening in the body's skin has %d points, %.1f cm off the cut on the whole, %.0f cm2 to the limb's %.0f: %s"), *SeverBone.ToString(), Rim.Num(), Flattest, Area, LimbArea, bUsed ? TEXT("the face fills it") : TEXT("not used"));
		if (bUsed)
		{
			Across.Append(AedirCutSection::FillLoop(Laid, CutNormal));
		}
		else
		{
			Rim.Reset();
		}
	}
	FAedirCutFace StumpFace = AedirCutSection::Make(Across, StumpBoneEnds, MuscleLines, CutOrigin, CutNormal, Look, Seed + 1, SeverStumpSkirtCm, Tubes);
	for (int32 Index = 0; Index < StumpFace.Vertices.Num() && !Rim.IsEmpty(); ++Index)
	{
		const float Share = 1.f - FMath::SmoothStep(0.f, SeverFaceFollowsCm, StumpFace.FromEdge[Index]);
		if (Share <= 0.f)
		{
			continue;
		}
		const FVector Laid = FVector::PointPlaneProject(StumpFace.Vertices[Index], CutOrigin, CutNormal);
		double Sum = 0.0;
		double All = 0.0;
		for (const FVector& Point : Rim)
		{
			const double Over = FVector::DotProduct(Point - CutOrigin, CutNormal);
			const double Weight = 1.0 / FMath::Square(FVector::DistSquared(Point - CutNormal * Over, Laid) + 0.01);
			Sum += Over * Weight;
			All += Weight;
		}
		StumpFace.Vertices[Index] += CutNormal * (Sum / FMath::Max(All, UE_DOUBLE_SMALL_NUMBER) * Share);
	}
	if (!StumpFace.Triangles.IsEmpty())
	{
		struct FOnEdge
		{
			FVector At;
			FIntVector4 Bones;
			FVector4f Weights;
		};
		TArray<FOnEdge> OnEdge;
		for (const FSeverCuff& Cuff : Cuffs)
		{
			for (int32 Index = 0; Index < Cuff.Part.SkinBones.Num(); ++Index)
			{
				if (FMath::Abs(FVector::DotProduct(Cuff.Part.Vertices[Index] - CutOrigin, CutNormal)) < SeverOnCutCm
					|| Rim.ContainsByPredicate([&](const FVector& Point) { return FVector::DistSquared(Point, Cuff.Part.Vertices[Index]) < FMath::Square(SeverOnCutCm); }))
				{
					OnEdge.Add({ Cuff.Part.Vertices[Index], Cuff.Part.SkinBones[Index], Cuff.Part.SkinWeights[Index] });
				}
			}
		}
		FSeverCuff& Made = Cuffs.AddDefaulted_GetRef();
		Made.Material = SeverFlesh();
		Made.Bone = HungFrom;
		FSeverPart& Part = Made.Part;
		Part.Vertices = StumpFace.Vertices;
		Part.Normals = StumpFace.Normals;
		Part.UV = StumpFace.UV;
		Part.Colors = StumpFace.Colors;
		Part.Triangles = StumpFace.Triangles;
		const int32 HungIndex = Body->GetBoneIndex(HungFrom);
		for (int32 Index = 0; Index < Part.Vertices.Num(); ++Index)
		{
			const FVector& Up = Part.Normals[Index];
			Part.Tangents.Add(FProcMeshTangent(FVector::CrossProduct(Up, FMath::Abs(Up.Z) > 0.9 ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal(), false));
			FIntVector4 Bones(HungIndex, INDEX_NONE, INDEX_NONE, INDEX_NONE);
			FVector4f Weights(1.f, 0.f, 0.f, 0.f);
			const float Skin = 1.f - FMath::SmoothStep(0.f, SeverFaceFollowsCm, StumpFace.FromEdge[Index]);
			const FOnEdge* Nearest = nullptr;
			double Off = TNumericLimits<double>::Max();
			for (int32 Each = 0; Skin > 0.f && Each < OnEdge.Num(); ++Each)
			{
				const double Far = FVector::DistSquared(OnEdge[Each].At, Part.Vertices[Index]);
				if (Far < Off)
				{
					Off = Far;
					Nearest = &OnEdge[Each];
				}
			}
			if (Nearest)
			{
				// The three bones that move the skin there most, and the bone the limb hung from: they are kept by weight, largest first.
				const float Most = FMath::Max(Nearest->Weights[0] + Nearest->Weights[1] + Nearest->Weights[2], UE_KINDA_SMALL_NUMBER);
				for (int32 Slot = 0; Slot < 3; ++Slot)
				{
					Bones[Slot] = Nearest->Bones[Slot];
					Weights[Slot] = Nearest->Weights[Slot] / Most * Skin;
				}
				Bones[3] = HungIndex;
				Weights[3] = 1.f - Skin;
			}
			Part.SkinBones.Add(Bones);
			Part.SkinWeights.Add(Weights);
		}
	}
	UE_LOG(LogAedir, Log, TEXT("[Sever] %s: the cut goes through %d muscles on the piece (%d points) and %d on the body (%d points), by %d lines of the muscle model, bone %d and %d triangles across"), *SeverBone.ToString(),
		PieceFace.Muscles, PieceFace.Vertices.Num(), StumpFace.Muscles, StumpFace.Vertices.Num(), MuscleLines.Num(), PieceBoneEnds.Num() / 3, StumpBoneEnds.Num() / 3);
	Timed(TEXT("SeverStumpFace"));
	// The skin round the end of the stump, as it lay: hiding the limb's bones draws the body's own in to the joint.
	// The body's own skin round the joint follows the body's bones as the skin under it would; what is worn hangs on the bone
	// the limb hung from.
	TArray<UAedirStumpSkinComponent::FPart> Following;
	UAedirStumpSkinComponent* StumpSkin = nullptr;
	UProceduralMeshComponent* StumpWorn = nullptr;
	const FVector Unscale(1.0 / FMath::Max(BodySize.X, UE_KINDA_SMALL_NUMBER), 1.0 / FMath::Max(BodySize.Y, UE_KINDA_SMALL_NUMBER), 1.0 / FMath::Max(BodySize.Z, UE_KINDA_SMALL_NUMBER));
	for (FSeverCuff& Cuff : Cuffs)
	{
		FSeverPart& Part = Cuff.Part;
		// A part with no triangles makes no section, so it is left out here too: each part kept to follow is its section.
		if (Part.Triangles.IsEmpty())
		{
			continue;
		}
		const bool bFollows = Part.SkinBones.Num() == Part.Vertices.Num();
		if (bFollows && !StumpSkin)
		{
			StumpSkin = NewObject<UAedirStumpSkinComponent>(Body->GetOwner());
		}
		if (!bFollows && !StumpWorn)
		{
			StumpWorn = NewObject<UProceduralMeshComponent>(Body->GetOwner());
		}
		UProceduralMeshComponent* Into = bFollows ? StumpSkin : StumpWorn;
		if (!Into)
		{
			continue;
		}
		if (!Into->IsRegistered())
		{
			Into->ComponentTags.Add(SeverStumpTag);
			Into->ComponentTags.Add(SeverBone);
			Into->SetWorldTransform(PieceTransform);
			Into->RegisterComponent();
			Into->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		if (!bFollows)
		{
			Part.AddTo(Into, Cuff.Material);
			continue;
		}
		// In the body's own frame, without its size.
		UAedirStumpSkinComponent::FPart& Kept = Following.AddDefaulted_GetRef();
		for (FVector& Point : Part.Vertices)
		{
			Point *= Unscale;
			Kept.Points.Add(Point);
		}
		Kept.Normals = Part.Normals;
		for (const FProcMeshTangent& Tangent : Part.Tangents)
		{
			Kept.Tangents.Add(Tangent.TangentX);
		}
		Kept.Bones = Part.SkinBones;
		Kept.Weights = Part.SkinWeights;
		Part.AddTo(Into, Cuff.Material);
	}
	if (StumpWorn)
	{
		SeverHangFrom(StumpWorn, PieceTransform, Body, HungFrom);
	}
	if (StumpSkin)
	{
		StumpSkin->AttachToComponent(Body, FAttachmentTransformRules::SnapToTargetIncludingScale);
		StumpSkin->SetRelativeTransform(FTransform::Identity);
		StumpSkin->Follow(Body, MoveTemp(Following), Body->GetComponentSpaceTransforms());
	}
	Timed(TEXT("SeverStump"));
	// Its collision is a hull for each part that moves on a bone of its own, so a bent arm lies on the ground on its upper
	// arm, forearm and hand as drawn, not on one box round all of it. A part that would come out thinner than a finger
	// collides as the box round its points made that thick instead, since a flat hull breaks the physics' queries on it.
	const auto AddHull = [&Mesh](const TArray<FVector>& Points, int32 Most)
	{
		FBox Bounds(Points);
		const FVector Size = Bounds.GetSize();
		TArray<FVector> Hull;
		if (Size.GetMin() >= SeverMinThicknessCm)
		{
			const int32 Step = FMath::Max(Points.Num() / Most, 1);
			for (int32 Index = 0; Index < Points.Num(); Index += Step)
			{
				Hull.Add(Points[Index]);
			}
			// The part's furthest points every way, or thinning out could shave its ends off.
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				const FVector* Low = &Points[0];
				const FVector* High = &Points[0];
				for (const FVector& Point : Points)
				{
					Low = Point[Axis] < (*Low)[Axis] ? &Point : Low;
					High = Point[Axis] > (*High)[Axis] ? &Point : High;
				}
				Hull.Add(*Low);
				Hull.Add(*High);
			}
		}
		else
		{
			const FVector Thin = FVector(SeverMinThicknessCm) - Size;
			Bounds = Bounds.ExpandBy(FVector(FMath::Max(Thin.X, 0.0), FMath::Max(Thin.Y, 0.0), FMath::Max(Thin.Z, 0.0)) * 0.5);
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				Hull.Add(FVector(Corner & 1 ? Bounds.Max.X : Bounds.Min.X, Corner & 2 ? Bounds.Max.Y : Bounds.Min.Y, Corner & 4 ? Bounds.Max.Z : Bounds.Min.Z));
			}
		}
		Mesh->AddCollisionConvexMesh(Hull);
	};
	int32 Hulls = 0;
	for (const TPair<FName, TArray<FVector>>& Part : PartPoints)
	{
		if (Part.Value.Num() >= 8)
		{
			AddHull(Part.Value, SeverPartHullPoints);
			++Hulls;
		}
	}
	if (Hulls == 0)
	{
		AddHull(HullPoints, SeverHullPoints);
	}

	Mesh->SetCollisionProfileName(TEXT("PhysicsActor"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	// What the part weighs on a grown man: a whole arm, a forearm, a leg, a head and so on.
	const FString Part = SeverBone.ToString();
	const float PartKg = Part.StartsWith(TEXT("upperarm")) ? 4.f : Part.StartsWith(TEXT("lowerarm")) ? 2.2f : Part.StartsWith(TEXT("hand")) ? 0.5f
		: Part.StartsWith(TEXT("thigh")) ? 12.f : Part.StartsWith(TEXT("calf")) ? 4.5f : Part.StartsWith(TEXT("foot")) ? 1.2f : Part.StartsWith(TEXT("neck")) || Part.StartsWith(TEXT("head")) ? 5.5f : 3.f;
	Mesh->SetMassOverrideInKg(NAME_None, PartKg, true);
	Mesh->SetLinearDamping(0.1f);
	Mesh->SetAngularDamping(0.6f);
	// Cut off where it overlaps the body it came from: it does not collide with bodies until it has dropped clear, and is never
	// thrown out of whatever it is pushed into faster than a limb falls, so it drops away rather than flying off.
	Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	if (FBodyInstance* PieceBody = Mesh->GetBodyInstance())
	{
		PieceBody->SetMaxDepenetrationVelocity(SeverMaxDepenetrationCmPerSec);
	}
	Mesh->SetSimulatePhysics(true);
	Mesh->AddImpulseAtLocation(Push.GetClampedToMaxSize(SeverPushMaxCmPerSec) * SeverPushShare * Mesh->GetMass(), JointWorld);
	FTimerHandle Clear;
	World->GetTimerManager().SetTimer(Clear, FTimerDelegate::CreateWeakLambda(Mesh, [Mesh]()
	{
		Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	}), SeverClearSeconds, false);
	Piece->SetLifeSpan(SeverPieceLifeSeconds);
	Timed(TEXT("SeverPhysics"));

	if (UAedirBloodSubsystem* Blood = World->GetSubsystem<UAedirBloodSubsystem>())
	{
		for (int32 Index = 0; Index < SeverSpurtDrops; ++Index)
		{
			Blood->SpawnDrop(JointWorld, (Normal * FMath::FRandRange(120.f, 380.f)) + FMath::VRand() * 90.f + FVector(0.f, 0.f, 90.f));
		}
	}

	// Whatever is strapped onto a bone of the limb (a bracer, a greave, what the hand holds) goes with the limb.
	TArray<USceneComponent*> OnLimb;
	for (USceneComponent* Child : Body->GetAttachChildren())
	{
		const FName Socket = Child ? Child->GetAttachSocketName() : NAME_None;
		const FName SocketBone = Socket.IsNone() ? NAME_None : Body->GetSocketBoneName(Socket);
		if (!SocketBone.IsNone() && (SocketBone == SeverBone || Body->BoneIsChildOf(SocketBone, SeverBone)))
		{
			OnLimb.Add(Child);
		}
	}
	for (USceneComponent* Strapped : OnLimb)
	{
		Strapped->AttachToComponent(Mesh, FAttachmentTransformRules::KeepWorldTransform);
		// The stump of what was cut off it before is the piece's own now, and goes when it does.
		if (Strapped->ComponentHasTag(SeverStumpTag))
		{
			Strapped->Rename(nullptr, Piece, REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional);
		}
	}

	// The hair grown on the head goes with the head, still and as it lay: it was left standing on the neck. Unbound from
	// the face it is drawn as it was grown, on the rest pose of the model it was grown on, so it is set where that rest
	// pose's head lies on the piece.
	const FName HairBone = Body->GetBoneIndex(TEXT("head")) != INDEX_NONE && (SeverBone == TEXT("head") || Body->BoneIsChildOf(TEXT("head"), SeverBone)) ? FName(TEXT("head")) : SeverBone;
	const TArray<FTransform>& BodyBones = Body->GetComponentSpaceTransforms();
	const int32 HairBodyIndex = Body->GetBoneIndex(HairBone);
	TArray<TPair<UGroomComponent*, USkeletalMeshComponent*>> Grown;
	for (USkeletalMeshComponent* Layer : Layers)
	{
		for (USceneComponent* Child : Layer->GetAttachChildren())
		{
			UGroomComponent* Hair = Cast<UGroomComponent>(Child);
			const FName Nearest = Hair ? Body->FindClosestBone(Hair->Bounds.Origin) : NAME_None;
			if (Hair && !Nearest.IsNone() && (Nearest == SeverBone || Body->BoneIsChildOf(Nearest, SeverBone)))
			{
				Grown.Emplace(Hair, Layer);
			}
		}
	}
	for (const TPair<UGroomComponent*, USkeletalMeshComponent*>& Pair : Grown)
	{
		UGroomComponent* Hair = Pair.Key;
		// The groom may have been grown on another head and fitted to this one by its binding: its rest pose is that head's.
		const USkeletalMesh* GrownMesh = Hair->BindingAsset && Hair->BindingAsset->GetSourceSkeletalMesh() ? Hair->BindingAsset->GetSourceSkeletalMesh() : Pair.Value->GetSkeletalMeshAsset();
		const FReferenceSkeleton& GrownOn = GrownMesh->GetRefSkeleton();
		FTransform HairRest = FTransform::Identity;
		for (int32 Index = GrownOn.FindBoneIndex(HairBone); Index != INDEX_NONE; Index = GrownOn.GetParentIndex(Index))
		{
			HairRest = HairRest * GrownOn.GetRefBonePose()[Index];
		}
		if (!BodyBones.IsValidIndex(HairBodyIndex) || GrownOn.FindBoneIndex(HairBone) == INDEX_NONE)
		{
			Hair->SetVisibility(false);
			continue;
		}
		// Where the model it grew on lies on the body (the face is fixed to the body's root as it is).
		const FTransform LayerToBody = Pair.Value == Body ? FTransform::Identity : Pair.Value->GetComponentTransform().GetRelativeTransform(Body->GetComponentTransform());
		// Its own simulation is stopped: hanging from roots no longer held by the face, the strands fell off the head. The
		// component takes that only over the groom's own settings.
		Hair->SimulationSettings.bOverrideSettings = true;
		Hair->SimulationSettings.SolverSettings.bEnableSimulation = true;
		Hair->SetEnableSimulation(false);
		Hair->SetBindingAsset(nullptr);
		Hair->AttachToComponent(Mesh, FAttachmentTransformRules::KeepRelativeTransform);
		Hair->SetRelativeTransform(Hair->GetRelativeTransform() * HairRest.Inverse() * BodyBones[HairBodyIndex] * LayerToBody * FTransform(FQuat::Identity, FVector::ZeroVector, BodySize));
		UE_LOG(LogAedir, Log, TEXT("[Sever] the hair goes with the %s (grown on %s, %s off the body)"), *SeverBone.ToString(), *GetNameSafe(GrownMesh), *LayerToBody.GetLocation().ToCompactString());
	}

	Timed(TEXT("SeverHairAndStraps"));
	Body->HideBoneByName(SeverBone, PBO_Term);
	// The armour over the lost limb went with it, and is gone from the body.
	for (USkeletalMeshComponent* Layer : Layers)
	{
		if (Layer != Body && Layer->GetBoneIndex(SeverBone) != INDEX_NONE)
		{
			Layer->HideBoneByName(SeverBone, PBO_None);
		}
	}
	Timed(TEXT("SeverHide"));
	return Piece;
}

bool AedirSever::IsStumpOf(const USceneComponent* Part, FName SeverBone)
{
	return Part && Part->ComponentHasTag(SeverStumpTag) && Part->ComponentHasTag(SeverBone);
}

void AedirSever::RestoreLimb(USkeletalMeshComponent* Body, FName SeverBone)
{
	if (!Body)
	{
		return;
	}
	Body->UnHideBoneByName(SeverBone);
	TArray<USceneComponent*> Children;
	Body->GetChildrenComponents(false, Children);
	for (USceneComponent* Child : Children)
	{
		if (USkeletalMeshComponent* Layer = Cast<USkeletalMeshComponent>(Child); Layer && Layer->GetBoneIndex(SeverBone) != INDEX_NONE)
		{
			Layer->UnHideBoneByName(SeverBone);
		}
		else if (Child && Child->ComponentHasTag(SeverStumpTag) && Child->ComponentHasTag(SeverBone))
		{
			Child->DestroyComponent();
		}
	}
}
