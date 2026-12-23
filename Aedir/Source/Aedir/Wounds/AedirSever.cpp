#include "Wounds/AedirSever.h"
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

	// The bones of the body, made to lie in it as the muscle does, and what their cut ends show.
	const TCHAR* const SeverBonesPath = TEXT("/Game/Aedir/Characters/Anatomy/SK_AnatomyBones.SK_AnatomyBones");
	const TCHAR* const SeverBoneCutPath = TEXT("/Game/Aedir/Characters/Anatomy/M_AedirBoneCut.M_AedirBoneCut");
	// The muscle of the piece ends this far inside its flesh, and the skin is cut this little above the cut itself before the
	// cap is made, so what each point of it was on the body is worked out right along the edge.
	constexpr double SeverMuscleInsideCm = 0.1;
	constexpr double SeverEdgeKeepCm = 0.05;
	// Of the bone the limb hangs from, what lies within this of the joint along the limb and across it belongs to the joint.
	constexpr double SeverJointAlongCm = 6.0;
	constexpr double SeverJointAcrossCm = 8.0;
	constexpr double SeverBoneSlideCm = 4.0;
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
	// The body's skin laid flat on the cut lies this far under the cut face made from the limb's outline (cm), so that face
	// is seen where both are.
	constexpr double SeverFillUnderCm = 0.05;
	// A point of the stump's skin moved by the body's own bones by this share or more follows them alone; less, partly the
	// bone the limb hung from.
	constexpr double SeverStumpFollowsShare = 0.3;
	constexpr double SeverBallParentShare = 0.5;
	constexpr double SeverLimbLeastShare = 0.04;
	// The stump's flesh goes back this far under the skin round it, drawn in to this share.
	constexpr double SeverStumpSkirtCm = 1.5;
	constexpr double SeverStumpSkirtShare = 0.8;
	// A cut face's rim: the skin and the fat under it, this wide (cm) round its edge, at most this share of the way to its
	// middle; its edge lies this little inside the skin's cut edge, so none of it stands out past the skin.
	constexpr double SeverRimCm = 0.55;
	constexpr double SeverRimMostShare = 0.3;
	constexpr double SeverCapInsetCm = 0.04;
	// The middle of the cut flesh bulges out this far (cm), as cut muscle does.
	constexpr double SeverFleshBulgeCm = 0.1;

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

	// Puts the bones at a cut, as the body stands, into Into (in the frame Frame, the body's size in the points): on the
	// piece's side all of the limb's bones from a little short of the cut, on the body's the ends of the bones that met there,
	// to a little past it. Each closed where it is cut through.
	void SeverBones(UProceduralMeshComponent* Into, USkeletalMeshComponent* Body, FName SeverBone, FName HungFrom, const FTransform& Frame, const FVector& BodySize,
		const FVector& JointWorld, const FVector& Normal, double ProudCm, bool bPiece)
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
		const int32 Hung = bHungLimb ? Skeleton.FindBoneIndex(HungFrom) : INDEX_NONE;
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
		double Furthest = -SeverBoneSlideCm;
		const FVector Joint = Frame.InverseTransformPosition(JointWorld);
		const FVector Way = Frame.InverseTransformVectorNoScale(Normal);
		UMaterialInterface* CutEnd = LoadObject<UMaterialInterface>(nullptr, SeverBoneCutPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		for (const FSkelMeshRenderSection& Section : Lod.RenderSections)
		{
			FSeverPart Part;
			TArray<int32> FarTriangles;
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
					bAtJoint |= FMath::Abs(Over) < SeverJointAlongCm && (Off - Way * Over).Size() < SeverJointAcrossCm;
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
					Part.Triangles.Append({ Corner[0], Corner[1], Corner[2] });
				}
			}
			UMaterialInterface* Look = Model->GetMaterials().IsValidIndex(Section.MaterialIndex) ? Model->GetMaterials()[Section.MaterialIndex].MaterialInterface.Get() : nullptr;
			if (!Part.Triangles.IsEmpty())
			{
				for (const int32 Vertex : Part.Triangles)
				{
					Furthest = FMath::Max(Furthest, FVector::DotProduct(Part.Vertices[Vertex] - Joint, Way) * (bPiece ? -1.0 : 1.0));
				}
				AtCut.Emplace(Part, Look);
			}
			if (!FarTriangles.IsEmpty())
			{
				Part.Triangles = MoveTemp(FarTriangles);
				Whole.Emplace(MoveTemp(Part), Look);
			}
		}
		// A bone that ends short of the cut comes out of the flesh as far as one cut through.
		const FVector Slide = Way * (bPiece ? -1.0 : 1.0) * FMath::Clamp(ProudCm - Furthest, 0.0, SeverBoneSlideCm);
		for (TPair<FSeverPart, UMaterialInterface*>& Part : AtCut)
		{
			for (FVector& Vertex : Part.Key.Vertices)
			{
				Vertex += Slide;
			}
			Part.Key.AddTo(Into, Part.Value);
		}
		if (Into->GetNumSections() > 0)
		{
			UProceduralMeshComponent* Other = nullptr;
			const FVector Out = bPiece ? Normal : -Normal;
			UKismetProceduralMeshLibrary::SliceProceduralMesh(Into, JointWorld - Out * ProudCm, Out, false, Other, EProcMeshSliceCapOption::CreateNewSectionForCap, CutEnd);
		}
		for (const TPair<FSeverPart, UMaterialInterface*>& Part : Whole)
		{
			Part.Key.AddTo(Into, Part.Value);
		}
		UE_LOG(LogAedir, Log, TEXT("[Sever] the bones of the %s's side at %s: %d parts"), bPiece ? TEXT("piece") : TEXT("body"), *SeverBone.ToString(), Into->GetNumSections());
	}

	// A cut face, made from the outline the slice left (Cap, its corners all on the edge), facing Out: a rim of the skin and
	// the fat under it round each loop of its edge, the flesh inside. The vertex colour's red is 1 at the skin's cut edge and 0
	// from the inner side of the rim on, for the material to draw the skin, the fat and the muscle by.
	struct FSeverCap
	{
		TArray<FVector> Vertices;
		TArray<FVector> Normals;
		TArray<FVector2D> UV;
		TArray<FColor> Colors;
		TArray<int32> Triangles;
		// The outer corners, each with the one after it round its loop.
		TArray<TPair<int32, int32>> Edge;
	};

	FSeverCap SeverRingedCap(const FProcMeshSection& Cap, const FVector& Out)
	{
		FSeverCap Made;
		const int32 Count = Cap.ProcVertexBuffer.Num();
		// The edges round the outline: those of one triangle only.
		TMap<TPair<int32, int32>, int32> Uses;
		for (int32 Index = 0; Index + 2 < Cap.ProcIndexBuffer.Num(); Index += 3)
		{
			for (int32 Side = 0; Side < 3; ++Side)
			{
				const int32 A = static_cast<int32>(Cap.ProcIndexBuffer[Index + Side]);
				const int32 B = static_cast<int32>(Cap.ProcIndexBuffer[Index + (Side + 1) % 3]);
				++Uses.FindOrAdd(TPair<int32, int32>(FMath::Min(A, B), FMath::Max(A, B)));
			}
		}
		TMultiMap<int32, int32> Next;
		for (const TPair<TPair<int32, int32>, int32>& Use : Uses)
		{
			if (Use.Value == 1)
			{
				Next.Add(Use.Key.Key, Use.Key.Value);
				Next.Add(Use.Key.Value, Use.Key.Key);
			}
		}
		// Each loop's middle, for each corner the middle of the loop it is on.
		TArray<int32> LoopOf;
		LoopOf.Init(INDEX_NONE, Count);
		TArray<FVector> Middles;
		TArray<int32> Sizes;
		for (int32 Start = 0; Start < Count; ++Start)
		{
			if (LoopOf[Start] != INDEX_NONE || !Next.Contains(Start))
			{
				continue;
			}
			const int32 Loop = Middles.Add(FVector::ZeroVector);
			Sizes.Add(0);
			TArray<int32> Open = { Start };
			while (!Open.IsEmpty())
			{
				const int32 At = Open.Pop(EAllowShrinking::No);
				if (LoopOf[At] != INDEX_NONE)
				{
					continue;
				}
				LoopOf[At] = Loop;
				Middles[Loop] += Cap.ProcVertexBuffer[At].Position;
				++Sizes[Loop];
				TArray<int32> Beside;
				Next.MultiFind(At, Beside);
				Open.Append(Beside);
			}
		}
		for (int32 Loop = 0; Loop < Middles.Num(); ++Loop)
		{
			Middles[Loop] /= FMath::Max(Sizes[Loop], 1);
		}
		// Outer corners first (the skin's edge, a little in), then the inner ones (the rim's inner side), then the middle of
		// each loop a little raised, for the flesh to bulge.
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const FVector At = Cap.ProcVertexBuffer[Index].Position;
				const FVector Middle = LoopOf[Index] != INDEX_NONE ? Middles[LoopOf[Index]] : At;
				const double Far = FVector::Dist(At, Middle);
				const FVector In = Far > KINDA_SMALL_NUMBER ? (Middle - At) / Far : FVector::ZeroVector;
				const double By = Pass == 0 ? FMath::Min(SeverCapInsetCm, Far * 0.1) : FMath::Min(SeverRimCm, Far * SeverRimMostShare);
				Made.Vertices.Add(At + In * By);
				Made.Normals.Add(Out);
				Made.UV.Add(Cap.ProcVertexBuffer[Index].UV0);
				Made.Colors.Add(FColor(Pass == 0 ? 255 : 0, 0, 0, 255));
			}
		}
		const int32 FirstMiddle = Made.Vertices.Num();
		for (int32 Loop = 0; Loop < Middles.Num(); ++Loop)
		{
			Made.Vertices.Add(Middles[Loop] + Out * SeverFleshBulgeCm);
			Made.Normals.Add(Out);
			Made.UV.Add(FVector2D(0.5, 0.5));
			Made.Colors.Add(FColor(0, 0, 0, 255));
		}
		const auto Face = [&Made, &Out](int32 A, int32 B, int32 C)
		{
			const bool bOut = FVector::DotProduct(FVector::CrossProduct(Made.Vertices[C] - Made.Vertices[A], Made.Vertices[B] - Made.Vertices[A]), Out) >= 0.0;
			Made.Triangles.Append(bOut ? TArray<int32>({ A, B, C }) : TArray<int32>({ A, C, B }));
		};
		// The flesh inside the rim: a fan from each loop's middle where the loop goes round it, else the slice's own triangles.
		for (const TPair<TPair<int32, int32>, int32>& Use : Uses)
		{
			if (Use.Value != 1)
			{
				continue;
			}
			const int32 A = Use.Key.Key;
			const int32 B = Use.Key.Value;
			Face(A, B, Count + B);
			Face(A, Count + B, Count + A);
			Made.Edge.Emplace(A, B);
			if (LoopOf[A] != INDEX_NONE)
			{
				Face(Count + A, Count + B, FirstMiddle + LoopOf[A]);
			}
		}
		return Made;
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

AActor* AedirSever::CutLimb(USkeletalMeshComponent* Body, FName SeverBone, const FVector& PlanePoint, const FVector& PlaneNormal, const FVector& Push, float BoneProudCm, FAedirSeverZone* Zone)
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
	USkeletalMeshComponent::ComputeSkinnedPositions(Layer, Skinned, RefToLocals, Lod, Lod.SkinWeightVertexBuffer);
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
					// What of the body's own skin goes past the plane is laid flat on it, a hair under the cut face, as flesh
					// cut through: the cut face is the body's whole cross-section, not the limb's outline alone.
					if (bHides)
					{
						FSeverPart Flat = Cut;
						Flat.Cut(CutOrigin, CutNormal);
						FSeverPart Face;
						TMap<int32, int32> FaceRemap;
						const auto Laid = [&](int32 Vertex)
						{
							if (const int32* Known = FaceRemap.Find(Vertex))
							{
								return *Known;
							}
							const double Over = FVector::DotProduct(Flat.Vertices[Vertex] - CutOrigin, CutNormal);
							Face.Vertices.Add(Flat.Vertices[Vertex] - CutNormal * (Over + SeverFillUnderCm));
							Face.Normals.Add(CutNormal);
							Face.UV.Add(Flat.UV[Vertex]);
							Face.UV1.Add(Flat.UV1[Vertex]);
							Face.UV2.Add(Flat.UV2[Vertex]);
							Face.UV3.Add(Flat.UV3[Vertex]);
							Face.Tangents.Add(Flat.Tangents[Vertex]);
							if (Flat.SkinBones.Num() == Flat.Vertices.Num())
							{
								Face.SkinBones.Add(Flat.SkinBones[Vertex]);
								Face.SkinWeights.Add(Flat.SkinWeights[Vertex]);
							}
							// Flesh all over (the cut face's vertex red is 1 only at the skin's cut edge).
							Face.Colors.Add(FColor::Black);
							return FaceRemap.Add(Vertex, Face.Vertices.Num() - 1);
						};
						for (int32 Index = 0; Index + 2 < Flat.Triangles.Num(); Index += 3)
						{
							const int32 A = Laid(Flat.Triangles[Index]);
							int32 B = Laid(Flat.Triangles[Index + 1]);
							int32 C = Laid(Flat.Triangles[Index + 2]);
							const FVector Facing = FVector::CrossProduct(Face.Vertices[C] - Face.Vertices[A], Face.Vertices[B] - Face.Vertices[A]);
							if (Facing.SizeSquared() < 1.e-6)
							{
								continue;
							}
							if (FVector::DotProduct(Facing, CutNormal) < 0.0)
							{
								Swap(B, C);
							}
							Face.Triangles.Append({ A, B, C });
						}
						if (!Face.Triangles.IsEmpty())
						{
							Cuffs.Add({ MoveTemp(Face), SeverFlesh(), Group.Key });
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

	const FTransform& ToBody = PieceTransform;
	UProceduralMeshComponent* Other = nullptr;
	const int32 SkinSections = Mesh->GetNumSections();
	UKismetProceduralMeshLibrary::SliceProceduralMesh(Mesh, JointWorld, Normal, false, Other, EProcMeshSliceCapOption::CreateNewSectionForCap, SeverFlesh());
	Timed(TEXT("SeverSlice"));
	const TOptional<FProcMeshSection> Cap = Mesh->GetNumSections() > SkinSections ? TOptional<FProcMeshSection>(*Mesh->GetProcMeshSection(SkinSections)) : TOptional<FProcMeshSection>();
	// The piece's cut face: the skin's outline, its rim of skin and fat, the flesh inside.
	const FVector PieceOut = PieceTransform.InverseTransformVectorNoScale(-Normal);
	const FSeverCap PieceCap = Cap ? SeverRingedCap(*Cap, PieceOut) : FSeverCap();
	if (!PieceCap.Triangles.IsEmpty())
	{
		Mesh->CreateMeshSection(SkinSections, PieceCap.Vertices, PieceCap.Triangles, PieceCap.Normals, PieceCap.UV, PieceCap.Colors, TArray<FProcMeshTangent>(), false);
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
	// The bone: the limb's own, and what lies at the joint of the bone it hung from, each side's end standing a little out
	// of its flesh.
	const FName HungFrom = Body->GetParentBone(SeverBone);
	Timed(TEXT("SeverCap"));
	UProceduralMeshComponent* PieceBones = AddPart(TEXT("PieceBones"));
	SeverBones(PieceBones, Body, SeverBone, HungFrom, PieceTransform, BodySize, JointWorld, Normal, BoneProudCm, true);
	if (UProceduralMeshComponent* StumpBones = NewObject<UProceduralMeshComponent>(Body->GetOwner()))
	{
		StumpBones->ComponentTags.Add(SeverStumpTag);
		StumpBones->ComponentTags.Add(SeverBone);
		StumpBones->SetWorldTransform(PieceTransform);
		StumpBones->RegisterComponent();
		StumpBones->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SeverBones(StumpBones, Body, SeverBone, HungFrom, PieceTransform, BodySize, JointWorld, Normal, BoneProudCm, false);
		SeverHangFrom(StumpBones, PieceTransform, Body, HungFrom);
	}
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
	Timed(TEXT("SeverBones"));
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

	// What stays on the body ends in flesh too, where the bone was.
	const FName ParentBone = Body->GetParentBone(SeverBone);
	double Radius = 0.0;
	int32 Near = 0;
	for (const FVector& Point : HullPoints)
	{
		const double Off = FVector::VectorPlaneProject(ToBody.TransformPosition(Point) - JointWorld, Normal).Size();
		if (FVector::Dist(ToBody.TransformPosition(Point), JointWorld) < 16.0)
		{
			Radius += Off;
			++Near;
		}
	}
	Radius = Near > 0 ? FMath::Clamp(Radius / Near, 2.5, 8.0) : 4.0;
	if (UProceduralMeshComponent* Stump = NewObject<UProceduralMeshComponent>(Body->GetOwner()))
	{
		TArray<FVector> Vertices;
		TArray<int32> Triangles;
		TArray<FVector> Normals;
		TArray<FVector2D> UV;
		const int32 Sides = 14;
		const FVector AxisX = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) > 0.9 ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal();
		const FVector AxisY = FVector::CrossProduct(Normal, AxisX);
		const FTransform& Parent = Body->GetSocketTransform(ParentBone);
		TArray<FColor> Colors;
		if (!PieceCap.Triangles.IsEmpty())
		{
			// The very shape the limb was cut across, facing out, with its rim of skin and fat; behind its edge the flesh goes
			// back in under the skin round it.
			const auto ToParent = [&](const FVector& Local) { return Parent.InverseTransformPosition(PieceTransform.TransformPosition(Local)); };
			const FVector StumpOut = Parent.InverseTransformVectorNoScale(Normal);
			const int32 Rims = Cap->ProcVertexBuffer.Num() * 2;
			for (int32 Index = 0; Index < PieceCap.Vertices.Num(); ++Index)
			{
				// The middle bulges the other way on the stump.
				Vertices.Add(ToParent(PieceCap.Vertices[Index] + (Index >= Rims ? PieceTransform.InverseTransformVectorNoScale(Normal) * (SeverFleshBulgeCm * 2.0) : FVector::ZeroVector)));
				Normals.Add(StumpOut);
				UV.Add(PieceCap.UV[Index]);
				Colors.Add(PieceCap.Colors[Index]);
			}
			for (int32 Index = 0; Index + 2 < PieceCap.Triangles.Num(); Index += 3)
			{
				Triangles.Append({ PieceCap.Triangles[Index], PieceCap.Triangles[Index + 2], PieceCap.Triangles[Index + 1] });
			}
			// Back along the limb, not along a slanting cut; at a socket the way the cut faces is all there is to go by.
			const bool bAlongLimb = !Body->GetParentBone(ParentBone).IsNone() && FVector::DotProduct((Body->GetBoneLocation(ParentBone) - JointWorld).GetSafeNormal(), -Normal) > 0.6;
			const FVector Back = PieceTransform.InverseTransformVectorNoScale(bAlongLimb ? (Body->GetBoneLocation(ParentBone) - JointWorld).GetSafeNormal() : -Normal) * SeverStumpSkirtCm;
			FVector Middle = FVector::ZeroVector;
			for (const FProcMeshVertex& Vertex : Cap->ProcVertexBuffer)
			{
				Middle += Vertex.Position / Cap->ProcVertexBuffer.Num();
			}
			for (const TPair<int32, int32>& Edge : PieceCap.Edge)
			{
				const int32 From = Vertices.Num();
				for (const int32 Top : { Edge.Key, Edge.Value })
				{
					const FVector At = PieceCap.Vertices[Top];
					const FVector Out = Parent.InverseTransformVectorNoScale(PieceTransform.TransformVectorNoScale((At - Middle).GetSafeNormal()));
					Vertices.Append({ ToParent(At), ToParent(Middle + (At - Middle) * SeverStumpSkirtShare + Back) });
					Normals.Append({ Out, Out });
					UV.Append({ PieceCap.UV[Top], PieceCap.UV[Top] + FVector2D(0.3, 0.3) });
					Colors.Append({ FColor(255, 0, 0, 255), FColor(255, 0, 0, 255) });
				}
				const double Round = FVector::DotProduct(FVector::CrossProduct(Vertices[From + 1] - Vertices[From], Vertices[From + 2] - Vertices[From]), Normals[From]);
				if (Round > 0.0)
				{
					Triangles.Append({ From, From + 1, From + 2, From + 2, From + 1, From + 3 });
				}
				else
				{
					Triangles.Append({ From, From + 2, From + 1, From + 2, From + 3, From + 1 });
				}
			}
		}
		else
		{
			Vertices.Add(Parent.InverseTransformPosition(JointWorld));
			Normals.Add(Parent.InverseTransformVectorNoScale(Normal));
			UV.Add(FVector2D(0.5, 0.5));
			for (int32 Index = 0; Index <= Sides; ++Index)
			{
				const double Angle = UE_TWO_PI * Index / Sides;
				const double Rough = Radius * (1.0 + 0.12 * FMath::Sin(Angle * 5.0));
				Vertices.Add(Parent.InverseTransformPosition(JointWorld + (AxisX * FMath::Cos(Angle) + AxisY * FMath::Sin(Angle)) * Rough - Normal * 1.5));
				Normals.Add(Parent.InverseTransformVectorNoScale(Normal));
				UV.Add(FVector2D(0.5 + 0.5 * FMath::Cos(Angle), 0.5 + 0.5 * FMath::Sin(Angle)));
			}
			for (int32 Index = 0; Index < Sides; ++Index)
			{
				Triangles.Append({ 0, Index + 1, Index + 2, 0, Index + 2, Index + 1 });
			}
		}
		Stump->ComponentTags.Add(SeverStumpTag);
		Stump->ComponentTags.Add(SeverBone);
		Stump->SetupAttachment(Body, ParentBone);
		Stump->RegisterComponent();
		Stump->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Stump->CreateMeshSection(0, Vertices, Triangles, Normals, UV, Colors, TArray<FProcMeshTangent>(), false);
		Stump->SetMaterial(0, SeverFlesh());
	}

	Timed(TEXT("SeverStump"));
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
