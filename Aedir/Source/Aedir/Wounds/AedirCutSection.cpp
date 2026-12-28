#include "Wounds/AedirCutSection.h"

#include "Aedir.h"
#include "Async/ParallelFor.h"
#include "Algo/Reverse.h"
#include "AnimationRuntime.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Math/RandomStream.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"

namespace
{
	const TCHAR* const SectionMusclePath = TEXT("/Game/Aedir/Characters/Anatomy/SK_AnatomyMuscle.SK_AnatomyMuscle");
	// Muscle further than this from the joint in the rest pose is not looked at (cm).
	constexpr double SectionReachCm = 30.0;
	// Points of the muscle model nearer than this are one (its seams have several in one place).
	constexpr double SectionWeldCm = 0.005;
	// A surface that goes round more than this share of the cut is the sheath round them all, not one muscle; one crossing
	// the cut for less than this length is a sliver of a tendon.
	constexpr double SectionSheathShare = 0.6;
	constexpr double SectionLeastLineCm = 0.8;
	// The colour's red the flesh material begins to show fat at, and shows it wholly at.
	constexpr float SectionFatFrom = 0.12f;
	constexpr float SectionFatFull = 0.3f;

	double SectionToSegment(const FVector2D& Point, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D Way = B - A;
		const double Share = FMath::Clamp(FVector2D::DotProduct(Point - A, Way) / FMath::Max(Way.SizeSquared(), 1.e-9), 0.0, 1.0);
		return FVector2D::DistSquared(Point, A + Way * Share);
	}

	// Triangles on the cut's plane, three points each.
	struct FSectionShape
	{
		TArray<FVector2D> Points;

		static bool In(const FVector2D& Point, const FVector2D& A, const FVector2D& B, const FVector2D& C)
		{
			const double AB = FVector2D::CrossProduct(B - A, Point - A);
			const double BC = FVector2D::CrossProduct(C - B, Point - B);
			const double CA = FVector2D::CrossProduct(A - C, Point - C);
			constexpr double Slack = 1.e-5;
			return (AB >= -Slack && BC >= -Slack && CA >= -Slack) || (AB <= Slack && BC <= Slack && CA <= Slack);
		}

		bool Has(const FVector2D& Point) const
		{
			for (int32 Index = 0; Index + 2 < Points.Num(); Index += 3)
			{
				if (In(Point, Points[Index], Points[Index + 1], Points[Index + 2]))
				{
					return true;
				}
			}
			return false;
		}
	};

	// One muscle where the cut crosses it: its lines end to end, each run closed from its last point to its first (the
	// model's muscles are open underneath).
	struct FSectionMuscle
	{
		TArray<TArray<FVector2D>> Runs;
		TArray<TPair<FVector2D, FVector2D>> Lines;
		double Area = 0.0;
		double Length = 0.0;
		bool bSheath = false;

		bool Has(const FVector2D& Point) const
		{
			bool bIn = false;
			for (const TArray<FVector2D>& Run : Runs)
			{
				for (int32 Index = 0, Last = Run.Num() - 1; Index < Run.Num(); Last = Index++)
				{
					const FVector2D& A = Run[Index];
					const FVector2D& B = Run[Last];
					if ((A.Y > Point.Y) != (B.Y > Point.Y) && Point.X < (B.X - A.X) * (Point.Y - A.Y) / (B.Y - A.Y) + A.X)
					{
						bIn = !bIn;
					}
				}
			}
			return bIn;
		}
	};
}

TArray<FAedirMuscleLine> AedirCutSection::FindMuscles(const USkeletalMeshComponent* Body, FName SeverBone, const FTransform& Frame, const FVector& BodySize, const FVector& Origin, const FVector& Normal)
{
	TArray<FAedirMuscleLine> Found;
	USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, SectionMusclePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	const FSkeletalMeshRenderData* Render = Model ? Model->GetResourceForRendering() : nullptr;
	const int32 Root = Model ? Model->GetRefSkeleton().FindBoneIndex(SeverBone) : INDEX_NONE;
	if (!Body || !Render || Render->LODRenderData.IsEmpty() || Root == INDEX_NONE)
	{
		return Found;
	}
	const FSkeletalMeshLODRenderData& Lod = Render->LODRenderData[0];
	const FRawStaticIndexBuffer16or32Interface* Indices = Lod.MultiSizeIndexContainer.GetIndexBuffer();
	const FPositionVertexBuffer& Points = Lod.StaticVertexBuffers.PositionVertexBuffer;
	const FSkinWeightVertexBuffer& Weights = Lod.SkinWeightVertexBuffer;
	if (!Indices || Points.GetNumVertices() == 0 || !Points.GetVertexData() || !Weights.GetDataVertexBuffer()->GetWeightData())
	{
		UE_LOG(LogAedir, Warning, TEXT("Sever: %s cannot be read on the CPU, run the content commandlet."), *Model->GetName());
		return Found;
	}
	const FReferenceSkeleton& Skeleton = Model->GetRefSkeleton();
	const TArray<FMatrix44f>& RefInverse = Model->GetRefBasesInvMatrix();
	const TArray<FTransform>& Pose = Body->GetComponentSpaceTransforms();
	const FVector JointBind = FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, Root).GetLocation();
	TArray<FMatrix> Moved;
	TArray<bool> Gone;
	Moved.SetNum(Skeleton.GetNum());
	Gone.Init(false, Skeleton.GetNum());
	for (int32 Bone = 0; Bone < Skeleton.GetNum(); ++Bone)
	{
		const int32 InBody = Body->GetBoneIndex(Skeleton.GetBoneName(Bone));
		Gone[Bone] = InBody == INDEX_NONE || !Pose.IsValidIndex(InBody) || Body->IsBoneHidden(InBody);
		Moved[Bone] = FMatrix(RefInverse[Bone]) * (Gone[Bone] ? FTransform::Identity : Pose[InBody]).ToMatrixWithScale();
	}

	// Each point near the joint once, as the body stands; and which points of the model are one, for which muscle each is of.
	struct FPoint
	{
		FVector At = FVector::ZeroVector;
		double Over = 0.0;
		int32 Same = 0;
		bool bKnown = false;
		bool bUsed = false;
	};
	TArray<FPoint> Known;
	Known.SetNum(Points.GetNumVertices());
	TMap<FIntVector, int32> Places;
	TArray<int32> Muscle;
	const auto Top = [&Muscle](int32 Place)
	{
		while (Muscle[Place] != Place)
		{
			Muscle[Place] = Muscle[Muscle[Place]];
			Place = Muscle[Place];
		}
		return Place;
	};
	for (const FSkelMeshRenderSection& Section : Lod.RenderSections)
	{
		const auto PointOf = [&](int32 Vertex) -> const FPoint&
		{
			FPoint& Point = Known[Vertex];
			if (Point.bKnown)
			{
				return Point;
			}
			Point.bKnown = true;
			const FVector Rest(Points.VertexPosition(Vertex));
			if (FVector::DistSquared(Rest, JointBind) > FMath::Square(SectionReachCm))
			{
				return Point;
			}
			FVector Sum = FVector::ZeroVector;
			double All = 0.0;
			for (uint32 Influence = 0; Influence < Weights.GetMaxBoneInfluences(); ++Influence)
			{
				const double Weight = Weights.GetBoneWeight(Vertex, Influence);
				const int32 Local = Weights.GetBoneIndex(Vertex, Influence);
				if (Weight <= 0.0 || !Section.BoneMap.IsValidIndex(Local) || Gone[Section.BoneMap[Local]])
				{
					continue;
				}
				Sum += Moved[Section.BoneMap[Local]].TransformPosition(Rest) * Weight;
				All += Weight;
			}
			if (All <= 0.0)
			{
				return Point;
			}
			Point.bUsed = true;
			Point.At = Sum / All * BodySize;
			Point.Over = FVector::DotProduct(Point.At - Origin, Normal);
			const FIntVector Place(FMath::RoundToInt32(Rest.X / SectionWeldCm), FMath::RoundToInt32(Rest.Y / SectionWeldCm), FMath::RoundToInt32(Rest.Z / SectionWeldCm));
			if (const int32* Have = Places.Find(Place))
			{
				Point.Same = *Have;
			}
			else
			{
				Point.Same = Places.Add(Place, Muscle.Add(Muscle.Num()));
			}
			return Point;
		};
		for (uint32 Triangle = 0; Triangle < Section.NumTriangles; ++Triangle)
		{
			const uint32 First = Section.BaseIndex + Triangle * 3;
			const FPoint* Corner[3];
			bool bUsed = true;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				Corner[Index] = &PointOf(static_cast<int32>(Indices->Get(First + Index)));
				bUsed &= Corner[Index]->bUsed;
			}
			if (!bUsed)
			{
				continue;
			}
			Muscle[Top(Corner[1]->Same)] = Top(Corner[0]->Same);
			Muscle[Top(Corner[2]->Same)] = Top(Corner[0]->Same);
			TArray<FVector, TInlineAllocator<2>> Ends;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const FPoint* A = Corner[Index];
				const FPoint* B = Corner[(Index + 1) % 3];
				if ((A->Over >= 0.0) != (B->Over >= 0.0))
				{
					// The same way round from either triangle on the edge, so both find the very same point.
					const FPoint* Low = A->Same < B->Same ? A : B;
					const FPoint* High = Low == A ? B : A;
					Ends.Add(FMath::Lerp(Low->At, High->At, Low->Over / (Low->Over - High->Over)));
				}
			}
			if (Ends.Num() == 2)
			{
				Found.Add({ Ends[0], Ends[1], Corner[0]->Same });
			}
		}
	}
	for (FAedirMuscleLine& Line : Found)
	{
		Line.Muscle = Top(Line.Muscle);
	}
	return Found;
}

TArray<TArray<FVector>> AedirCutSection::JoinLines(const TArray<TPair<FVector, FVector>>& Lines)
{
	const auto KeyOf = [](const FVector& Point) { return FIntVector(FMath::RoundToInt32(Point.X * 500.0), FMath::RoundToInt32(Point.Y * 500.0), FMath::RoundToInt32(Point.Z * 500.0)); };
	TMultiMap<FIntVector, int32> Meeting;
	TArray<bool> Taken;
	Taken.Init(false, Lines.Num());
	for (int32 Index = 0; Index < Lines.Num(); ++Index)
	{
		const FIntVector A = KeyOf(Lines[Index].Key);
		const FIntVector B = KeyOf(Lines[Index].Value);
		if (A == B)
		{
			Taken[Index] = true;
			continue;
		}
		Meeting.Add(A, Index);
		Meeting.Add(B, Index);
	}
	TArray<TArray<FVector>> Loops;
	// From a loose end first, then what goes round.
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (int32 Start = 0; Start < Lines.Num(); ++Start)
		{
			if (Taken[Start])
			{
				continue;
			}
			const bool bLooseA = Meeting.Num(KeyOf(Lines[Start].Key)) == 1;
			const bool bLooseB = Meeting.Num(KeyOf(Lines[Start].Value)) == 1;
			if (Pass == 0 && !bLooseA && !bLooseB)
			{
				continue;
			}
			Taken[Start] = true;
			const bool bTurned = bLooseB && !bLooseA;
			TArray<FVector> Loop = { bTurned ? Lines[Start].Value : Lines[Start].Key, bTurned ? Lines[Start].Key : Lines[Start].Value };
			for (bool bGoesOn = true; bGoesOn;)
			{
				bGoesOn = false;
				const FIntVector End = KeyOf(Loop.Last());
				for (auto It = Meeting.CreateConstKeyIterator(End); It; ++It)
				{
					const int32 Next = It.Value();
					if (!Taken[Next])
					{
						Taken[Next] = true;
						Loop.Add(KeyOf(Lines[Next].Key) == End ? Lines[Next].Value : Lines[Next].Key);
						bGoesOn = true;
						break;
					}
				}
			}
			if (KeyOf(Loop.Last()) == KeyOf(Loop[0]))
			{
				Loop.Pop();
			}
			if (Loop.Num() >= 3)
			{
				Loops.Add(MoveTemp(Loop));
			}
		}
	}
	return Loops;
}

double AedirCutSection::GetLoopArea(const TArray<FVector>& Loop, const FVector& Normal)
{
	FVector Twice = FVector::ZeroVector;
	for (int32 Index = 1; Index + 1 < Loop.Num(); ++Index)
	{
		Twice += FVector::CrossProduct(Loop[Index] - Loop[0], Loop[Index + 1] - Loop[0]);
	}
	return FMath::Abs(FVector::DotProduct(Twice, Normal)) * 0.5;
}

TArray<FVector> AedirCutSection::FillLoop(const TArray<FVector>& Loop, const FVector& Normal)
{
	TArray<FVector> Filled;
	if (Loop.Num() < 3)
	{
		return Filled;
	}
	const FVector AxisX = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) > 0.9 ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal();
	const FVector AxisY = FVector::CrossProduct(Normal, AxisX);
	TArray<FVector2D> Flat;
	TArray<int32> Left;
	double Twice = 0.0;
	for (int32 Index = 0; Index < Loop.Num(); ++Index)
	{
		Flat.Emplace(FVector::DotProduct(Loop[Index], AxisX), FVector::DotProduct(Loop[Index], AxisY));
		Left.Add(Index);
	}
	for (int32 Index = 0; Index < Flat.Num(); ++Index)
	{
		Twice += FVector2D::CrossProduct(Flat[Index] - Flat[0], Flat[(Index + 1) % Flat.Num()] - Flat[0]);
	}
	if (Twice < 0.0)
	{
		Algo::Reverse(Left);
	}
	// Corner by corner: one that sticks out with no other point in it is taken off.
	while (Left.Num() >= 3)
	{
		int32 Best = INDEX_NONE;
		double BestTurn = -TNumericLimits<double>::Max();
		for (int32 Index = 0; Index < Left.Num(); ++Index)
		{
			const FVector2D& A = Flat[Left[(Index + Left.Num() - 1) % Left.Num()]];
			const FVector2D& B = Flat[Left[Index]];
			const FVector2D& C = Flat[Left[(Index + 1) % Left.Num()]];
			const double Turn = FVector2D::CrossProduct(B - A, C - B);
			bool bFree = Turn > 0.0 || Left.Num() == 3;
			for (int32 Other = 0; bFree && Left.Num() > 3 && Other < Left.Num(); ++Other)
			{
				const FVector2D& Point = Flat[Left[Other]];
				bFree = Point.Equals(A, 1.e-6) || Point.Equals(B, 1.e-6) || Point.Equals(C, 1.e-6)
					|| !(FVector2D::CrossProduct(B - A, Point - A) >= 0.0 && FVector2D::CrossProduct(C - B, Point - B) >= 0.0 && FVector2D::CrossProduct(A - C, Point - C) >= 0.0);
			}
			if (bFree)
			{
				Best = Index;
				break;
			}
			// An outline that crosses itself may have no such corner: then the one that sticks out most.
			if (Turn > BestTurn)
			{
				BestTurn = Turn;
				Best = Index;
			}
		}
		// Corners go round the way that is seen from Normal's side.
		Filled.Append({ Loop[Left[(Best + Left.Num() - 1) % Left.Num()]], Loop[Left[(Best + 1) % Left.Num()]], Loop[Left[Best]] });
		Left.RemoveAt(Best);
	}
	return Filled;
}

TArray<TArray<FVector>> AedirCutSection::FindOutline(const TArray<FVector>& Triangles)
{
	const auto KeyOf = [](const FVector& Point) { return FIntVector(FMath::RoundToInt32(Point.X * 500.0), FMath::RoundToInt32(Point.Y * 500.0), FMath::RoundToInt32(Point.Z * 500.0)); };
	const auto Before = [](const FIntVector& A, const FIntVector& B) { return A.X != B.X ? A.X < B.X : A.Y != B.Y ? A.Y < B.Y : A.Z < B.Z; };
	TMap<TPair<FIntVector, FIntVector>, TPair<int32, TPair<FVector, FVector>>> Sides;
	for (int32 Index = 0; Index + 2 < Triangles.Num(); Index += 3)
	{
		for (int32 Side = 0; Side < 3; ++Side)
		{
			const FVector& A = Triangles[Index + Side];
			const FVector& B = Triangles[Index + (Side + 1) % 3];
			const FIntVector KeyA = KeyOf(A);
			const FIntVector KeyB = KeyOf(B);
			TPair<int32, TPair<FVector, FVector>>& Have = Sides.FindOrAdd(Before(KeyA, KeyB) ? TPair<FIntVector, FIntVector>(KeyA, KeyB) : TPair<FIntVector, FIntVector>(KeyB, KeyA));
			++Have.Key;
			Have.Value = TPair<FVector, FVector>(A, B);
		}
	}
	TArray<TPair<FVector, FVector>> Lines;
	for (const auto& Side : Sides)
	{
		if (Side.Value.Key == 1)
		{
			Lines.Add(Side.Value.Value);
		}
	}
	return JoinLines(Lines);
}

FAedirCutFace AedirCutSection::Make(const TArray<FVector>& Shape, const TArray<FVector>& Bone, const TArray<FAedirMuscleLine>& MuscleLines, const FVector& Origin, const FVector& Out, const FAedirCutSectionLook& Look, int32 Seed, float SkirtCm, const TArray<FAedirCutTube>& Tubes)
{
	FAedirCutFace Face;
	if (Shape.Num() < 3)
	{
		return Face;
	}
	// The plane as a flat map: both sides of one cut are laid out alike whichever way they look.
	const FVector Up = Out.GetSafeNormal();
	const FVector AxisX = FVector::CrossProduct(Up, FMath::Abs(Up.Z) > 0.9 ? FVector::ForwardVector : FVector::UpVector).GetSafeNormal();
	const FVector AxisY = FVector::CrossProduct(Up, AxisX);
	const auto Flat = [&](const FVector& Point) { return FVector2D(FVector::DotProduct(Point - Origin, AxisX), FVector::DotProduct(Point - Origin, AxisY)); };
	FSectionShape Whole;
	FSectionShape Bones;
	FBox2D Bounds(ForceInit);
	double ShapeArea = 0.0;
	for (int32 Index = 0; Index + 2 < Shape.Num(); Index += 3)
	{
		const FVector2D A = Flat(Shape[Index]);
		const FVector2D B = Flat(Shape[Index + 1]);
		const FVector2D C = Flat(Shape[Index + 2]);
		if (FMath::Abs(FVector2D::CrossProduct(B - A, C - A)) < 1.e-6)
		{
			continue;
		}
		Whole.Points.Append({ A, B, C });
		Bounds += A;
		Bounds += B;
		Bounds += C;
	}
	if (Whole.Points.IsEmpty())
	{
		return Face;
	}
	for (const FVector& Point : Bone)
	{
		Bones.Points.Add(Flat(Point));
	}

	// The grid the face is made on. Which of its points lie in the cut is painted triangle by triangle.
	const FVector2D Size = Bounds.GetSize();
	const double Least = FMath::Max(Look.PointsApartCmMinMax.X, 0.05);
	double Step = FMath::Clamp(FMath::Sqrt(Size.X * Size.Y / FMath::Max(Look.MostPoints, 100)), Least, FMath::Max(Look.PointsApartCmMinMax.Y, Least));
	const int32 Wide = FMath::CeilToInt32(Size.X / Step) + 3;
	const int32 High = FMath::CeilToInt32(Size.Y / Step) + 3;
	const FVector2D Corner = Bounds.Min - FVector2D(Step, Step);
	const auto GridAt = [&](int32 X, int32 Y) { return Corner + FVector2D(X * Step, Y * Step); };
	TArray<bool> In;
	In.Init(false, Wide * High);
	for (int32 Index = 0; Index < Whole.Points.Num(); Index += 3)
	{
		const FVector2D& A = Whole.Points[Index];
		const FVector2D& B = Whole.Points[Index + 1];
		const FVector2D& C = Whole.Points[Index + 2];
		ShapeArea += FMath::Abs(FVector2D::CrossProduct(B - A, C - A)) * 0.5;
		const int32 FromX = FMath::Clamp(FMath::FloorToInt32((FMath::Min3(A.X, B.X, C.X) - Corner.X) / Step), 0, Wide - 1);
		const int32 ToX = FMath::Clamp(FMath::CeilToInt32((FMath::Max3(A.X, B.X, C.X) - Corner.X) / Step), 0, Wide - 1);
		const int32 FromY = FMath::Clamp(FMath::FloorToInt32((FMath::Min3(A.Y, B.Y, C.Y) - Corner.Y) / Step), 0, High - 1);
		const int32 ToY = FMath::Clamp(FMath::CeilToInt32((FMath::Max3(A.Y, B.Y, C.Y) - Corner.Y) / Step), 0, High - 1);
		for (int32 Y = FromY; Y <= ToY; ++Y)
		{
			for (int32 X = FromX; X <= ToX; ++X)
			{
				In[Y * Wide + X] = In[Y * Wide + X] || FSectionShape::In(GridAt(X, Y), A, B, C);
			}
		}
	}

	// Its points: the grid's own inside, and one on the edge wherever a line of the grid crosses it.
	TArray<FVector2D> Places;
	TArray<int32> Edge;
	TArray<int32> OnGrid;
	OnGrid.Init(INDEX_NONE, Wide * High);
	for (int32 Index = 0; Index < In.Num(); ++Index)
	{
		if (In[Index])
		{
			OnGrid[Index] = Places.Add(GridAt(Index % Wide, Index / Wide));
		}
	}
	TMap<TPair<int32, int32>, int32> Crossed;
	const auto Crossing = [&](int32 A, int32 B)
	{
		const TPair<int32, int32> Key(FMath::Min(A, B), FMath::Max(A, B));
		if (const int32* Have = Crossed.Find(Key))
		{
			return *Have;
		}
		FVector2D Inside = GridAt((In[A] ? A : B) % Wide, (In[A] ? A : B) / Wide);
		FVector2D Outside = GridAt((In[A] ? B : A) % Wide, (In[A] ? B : A) / Wide);
		for (int32 Halving = 0; Halving < 8; ++Halving)
		{
			const FVector2D Middle = (Inside + Outside) * 0.5;
			(Whole.Has(Middle) ? Inside : Outside) = Middle;
		}
		const int32 Made = Places.Add(Inside);
		Edge.Add(Made);
		return Crossed.Add(Key, Made);
	};
	for (int32 Y = 0; Y + 1 < High; ++Y)
	{
		for (int32 X = 0; X + 1 < Wide; ++X)
		{
			const int32 Around[4] = { Y * Wide + X, Y * Wide + X + 1, (Y + 1) * Wide + X + 1, (Y + 1) * Wide + X };
			TArray<int32, TInlineAllocator<8>> Cell;
			for (int32 Side = 0; Side < 4; ++Side)
			{
				const int32 A = Around[Side];
				const int32 B = Around[(Side + 1) % 4];
				if (In[A])
				{
					Cell.Add(OnGrid[A]);
				}
				if (In[A] != In[B])
				{
					Cell.Add(Crossing(A, B));
				}
			}
			// The grid goes round the way that looks along Out; a face here is seen from the side its corners go round the other way.
			for (int32 Index = 2; Index < Cell.Num(); ++Index)
			{
				Face.Triangles.Append({ Cell[0], Cell[Index], Cell[Index - 1] });
			}
		}
	}
	if (Edge.IsEmpty() || Face.Triangles.IsEmpty())
	{
		Face.Triangles.Reset();
		return Face;
	}

	// The muscles: each one's lines joined end to end.
	TMap<int32, TArray<TPair<FVector2D, FVector2D>>> ByMuscle;
	for (const FAedirMuscleLine& Line : MuscleLines)
	{
		ByMuscle.FindOrAdd(Line.Muscle).Emplace(Flat(Line.A), Flat(Line.B));
	}
	TArray<FSectionMuscle> Muscles;
	for (TPair<int32, TArray<TPair<FVector2D, FVector2D>>>& Pair : ByMuscle)
	{
		FSectionMuscle Muscle;
		Muscle.Lines = MoveTemp(Pair.Value);
		const auto KeyOf = [](const FVector2D& Point) { return FIntPoint(FMath::RoundToInt32(Point.X * 2000.0), FMath::RoundToInt32(Point.Y * 2000.0)); };
		TMultiMap<FIntPoint, int32> Meeting;
		bool bNear = false;
		for (int32 Index = 0; Index < Muscle.Lines.Num(); ++Index)
		{
			Meeting.Add(KeyOf(Muscle.Lines[Index].Key), Index);
			Meeting.Add(KeyOf(Muscle.Lines[Index].Value), Index);
			Muscle.Length += FVector2D::Distance(Muscle.Lines[Index].Key, Muscle.Lines[Index].Value);
			bNear |= Bounds.IsInside(Muscle.Lines[Index].Key);
		}
		if (!bNear || Muscle.Length < SectionLeastLineCm)
		{
			continue;
		}
		TArray<bool> Taken;
		Taken.Init(false, Muscle.Lines.Num());
		// From a loose end first, so an open run is followed from its one end to the other; then what goes round.
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 Start = 0; Start < Muscle.Lines.Num(); ++Start)
			{
				const bool bLooseA = Meeting.Num(KeyOf(Muscle.Lines[Start].Key)) == 1;
				const bool bLooseB = Meeting.Num(KeyOf(Muscle.Lines[Start].Value)) == 1;
				if (Taken[Start] || (Pass == 0 && !bLooseA && !bLooseB))
				{
					continue;
				}
				Taken[Start] = true;
				TArray<FVector2D> Run = bLooseB && !bLooseA ? TArray<FVector2D>({ Muscle.Lines[Start].Value, Muscle.Lines[Start].Key }) : TArray<FVector2D>({ Muscle.Lines[Start].Key, Muscle.Lines[Start].Value });
				for (bool bGoesOn = true; bGoesOn;)
				{
					bGoesOn = false;
					const FIntPoint End = KeyOf(Run.Last());
					for (auto It = Meeting.CreateConstKeyIterator(End); It; ++It)
					{
						const int32 Next = It.Value();
						if (!Taken[Next])
						{
							Taken[Next] = true;
							Run.Add(KeyOf(Muscle.Lines[Next].Key) == End ? Muscle.Lines[Next].Value : Muscle.Lines[Next].Key);
							bGoesOn = true;
							break;
						}
					}
				}
				double Twice = 0.0;
				for (int32 Index = 0, Last = Run.Num() - 1; Index < Run.Num(); Last = Index++)
				{
					Twice += FVector2D::CrossProduct(Run[Last], Run[Index]);
				}
				Muscle.Area += FMath::Abs(Twice) * 0.5;
				Muscle.Runs.Add(MoveTemp(Run));
			}
		}
		Muscle.bSheath = Muscle.Area > ShapeArea * SectionSheathShare;
		Muscles.Add(MoveTemp(Muscle));
	}

	// Which muscle each point is of: the smallest it lies in, else the nearest, so the muscles the model has near the skin
	// go on in to the bone as they do in a limb.
	const int32 Count = Places.Num();
	TArray<int32> Whose;
	Whose.Init(INDEX_NONE, Count);
	TSet<int32> Shown;
	ParallelFor(Count, [&](int32 Index)
	{
		double Smallest = TNumericLimits<double>::Max();
		double Nearest = TNumericLimits<double>::Max();
		int32 NearestIs = INDEX_NONE;
		for (int32 Each = 0; Each < Muscles.Num(); ++Each)
		{
			const FSectionMuscle& Muscle = Muscles[Each];
			if (Muscle.bSheath)
			{
				continue;
			}
			if (Muscle.Area < Smallest && Muscle.Has(Places[Index]))
			{
				Smallest = Muscle.Area;
				Whose[Index] = Each;
			}
			if (Smallest == TNumericLimits<double>::Max())
			{
				for (const TPair<FVector2D, FVector2D>& Line : Muscle.Lines)
				{
					const double Off = SectionToSegment(Places[Index], Line.Key, Line.Value);
					if (Off < Nearest)
					{
						Nearest = Off;
						NearestIs = Each;
					}
				}
			}
		}
		Whose[Index] = Whose[Index] != INDEX_NONE ? Whose[Index] : NearestIs;
	});
	Shown.Append(Whose);
	Face.Muscles = Shown.Num();

	// Never narrower than the grid can show.
	const float SeamWide = FMath::Max(Look.SeamWideCm, static_cast<float>(Step) * 1.1f);
	// How near each point is to another muscle, from the grid's points round it.
	const int32 Reach = FMath::Clamp(FMath::CeilToInt32(SeamWide / Step) + 1, 1, 6);
	TArray<float> ToSeam;
	ToSeam.Init(static_cast<float>(Reach * Step), Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const int32 AtX = FMath::RoundToInt32((Places[Index].X - Corner.X) / Step);
		const int32 AtY = FMath::RoundToInt32((Places[Index].Y - Corner.Y) / Step);
		for (int32 Y = FMath::Max(AtY - Reach, 0); Y <= FMath::Min(AtY + Reach, High - 1); ++Y)
		{
			for (int32 X = FMath::Max(AtX - Reach, 0); X <= FMath::Min(AtX + Reach, Wide - 1); ++X)
			{
				const int32 Other = OnGrid[Y * Wide + X];
				if (Other != INDEX_NONE && Whose[Other] != Whose[Index])
				{
					ToSeam[Index] = FMath::Min(ToSeam[Index], FMath::Max(static_cast<float>(FVector2D::Distance(Places[Other], Places[Index]) - Step * 0.75), 0.f));
				}
			}
		}
	}

	const auto Evened = [&](TArray<float>& Values, int32 Times)
	{
		for (int32 Time = 0; Time < Times; ++Time)
		{
			const TArray<float> Was = Values;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const int32 AtX = FMath::RoundToInt32((Places[Index].X - Corner.X) / Step);
				const int32 AtY = FMath::RoundToInt32((Places[Index].Y - Corner.Y) / Step);
				float Sum = Was[Index] * 2.f;
				float All = 2.f;
				for (int32 Y = FMath::Max(AtY - 1, 0); Y <= FMath::Min(AtY + 1, High - 1); ++Y)
				{
					for (int32 X = FMath::Max(AtX - 1, 0); X <= FMath::Min(AtX + 1, Wide - 1); ++X)
					{
						if (const int32 Other = OnGrid[Y * Wide + X]; Other != INDEX_NONE && Other != Index)
						{
							Sum += Was[Other];
							All += 1.f;
						}
					}
				}
				Values[Index] = Sum / All;
			}
		}
	};

	FRandomStream Random(Seed);
	TArray<float> Stands;
	for (int32 Each = 0; Each < Muscles.Num() + 1; ++Each)
	{
		Stands.Add(Random.FRandRange(static_cast<float>(Look.MuscleOutCmMinMax.X), FMath::Max(static_cast<float>(Look.MuscleOutCmMinMax.Y), static_cast<float>(Look.MuscleOutCmMinMax.X))));
	}
	// Where two muscles meet the face runs from the one to the other, not down the steps of the grid.
	TArray<float> StandAt;
	StandAt.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		StandAt.Add(Stands[Whose[Index] != INDEX_NONE ? Whose[Index] : Muscles.Num()]);
	}
	Evened(StandAt, 2);
	Evened(ToSeam, 1);
	const FVector Shift(Random.FRandRange(0.f, 100.f), Random.FRandRange(0.f, 100.f), Random.FRandRange(0.f, 100.f));
	const auto Noise = [&Shift](const FVector2D& Point, double Across, double Layer) { return FMath::PerlinNoise3D(FVector(Point / FMath::Max(Across, 0.02), Layer) + Shift); };
	FVector2D Middle = FVector2D::ZeroVector;
	for (const int32 Index : Edge)
	{
		Middle += Places[Index] / Edge.Num();
	}
	// Each muscle its own shade, and the shades run into each other over the seam.
	TArray<float> Shades;
	Shades.Reserve(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		FRandomStream Own(Seed / 2 * 7919 + Whose[Index] * 104729);
		Shades.Add(0.5f + Look.MuscleShadeApart * (Own.FRand() - 0.5f));
	}
	Evened(Shades, 1);
	Face.Vertices.SetNum(Count);
	Face.UV.SetNum(Count);
	Face.Colors.SetNum(Count);
	Face.FromEdge.SetNum(Count);
	ParallelFor(Count, [&](int32 Index)
	{
		const FVector2D& At = Places[Index];
		double Off = TNumericLimits<double>::Max();
		for (const int32 Each : Edge)
		{
			Off = FMath::Min(Off, FVector2D::DistSquared(Places[Each], At));
		}
		const float FromEdge = static_cast<float>(FMath::Sqrt(Off));
		double BoneOff = TNumericLimits<double>::Max();
		for (int32 Each = 0; Each + 2 < Bones.Points.Num(); Each += 3)
		{
			for (int32 Side = 0; Side < 3; ++Side)
			{
				BoneOff = FMath::Min(BoneOff, SectionToSegment(At, Bones.Points[Each + Side], Bones.Points[Each + (Side + 1) % 3]));
			}
		}
		const bool bInBone = !Bones.Points.IsEmpty() && Bones.Has(At);
		const float ToBone = bInBone ? 0.f : static_cast<float>(FMath::Sqrt(BoneOff));
		// Along the edge the ring is thinner and thicker; round a small cut never more than a share of the way in.
		const float Rim = FMath::Lerp(static_cast<float>(Look.RimCmMinMax.X), static_cast<float>(Look.RimCmMinMax.Y), FMath::Clamp(0.5f + 0.9f * Noise(At, 2.2, 3.0), 0.f, 1.f));
		const float InRim = FMath::Clamp(FromEdge / FMath::Max(Rim, 0.05f), 0.f, 1.f);
		const float Flesh = FMath::SmoothStep(0.75f, 1.15f, FromEdge / FMath::Max(Rim, 0.05f));
		const float Seam = 1.f - FMath::SmoothStep(0.f, FMath::Max(SeamWide, 0.02f), FMath::Min(ToSeam[Index], ToBone));
		const float Fat = Look.FatUnevenCm * (Noise(At, 0.45, 11.0) - 0.4f) * FMath::SmoothStep(0.f, 0.4f, InRim);
		const float Meat = StandAt[Index]
			+ Look.MuscleSwellCm * FMath::SmoothStep(0.f, 0.9f, FMath::Min(ToSeam[Index] / static_cast<float>(Reach * Step), FMath::Max(FromEdge - Rim, 0.f) / 0.8f))
			+ Look.MuscleUnevenCm * (Noise(At, Look.BundleCm, 5.0) + 0.5f * Noise(At, Look.BundleCm * 0.4, 7.0))
			- Look.SeamDeepCm * Seam;
		// The bone's own cut end lies over the flesh inside its outline.
		const float Height = bInBone ? static_cast<float>(Look.FaceCmMinMax.X)
			: FMath::Clamp(FMath::Lerp(Fat, Meat, Flesh), static_cast<float>(Look.FaceCmMinMax.X), static_cast<float>(Look.FaceCmMinMax.Y));
		Face.Vertices[Index] = Origin + AxisX * At.X + AxisY * At.Y + Up * Height;
		Face.UV[Index] = At / 10.0;
		Face.FromEdge[Index] = FromEdge;
		const float Pale = SectionFatFrom + (SectionFatFull - SectionFatFrom) * Look.SeamPaleShare * Seam;
		// Blood soaks the fat in patches: there it shows as red as the flesh, or half so.
		const float Soaked = Look.FatBloodShare * FMath::SmoothStep(-0.25f, 0.3f, Noise(At, Look.FatBloodCm, 17.0) + 0.35f * Noise(At, Look.FatBloodCm * 0.3, 19.0)) * FMath::SmoothStep(0.15f, 0.6f, InRim);
		const float Ring = FMath::Lerp(FMath::Lerp(1.f, SectionFatFull, InRim), SectionFatFrom + 0.02f, Soaked);
		const float Red = FMath::Lerp(Ring, Seam > 0.f ? FMath::Lerp(Pale, SectionFatFrom, Soaked) : 0.f, Flesh);
		Face.Colors[Index] = FColor(static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Red, 0.f, 1.f) * 255.f)), static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Shades[Index], 0.f, 1.f) * 255.f)), 0, 255);
	});

	// Where a pipe goes in the face is open: its edge there lies under the middle of the pipe's wall.
	TSet<int32> OnTube;
	for (const FAedirCutTube& Tube : Tubes)
	{
		const FVector2D Centre = Flat(Tube.At);
		const double Under = (Tube.Outer + Tube.Inner) * 0.5;
		TArray<bool> Within;
		Within.SetNum(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Within[Index] = FVector2D::DistSquared(Places[Index], Centre) < FMath::Square(Under);
		}
		TArray<int32> Kept;
		Kept.Reserve(Face.Triangles.Num());
		for (int32 Index = 0; Index + 2 < Face.Triangles.Num(); Index += 3)
		{
			if (!Within[Face.Triangles[Index]] || !Within[Face.Triangles[Index + 1]] || !Within[Face.Triangles[Index + 2]])
			{
				Kept.Append({ Face.Triangles[Index], Face.Triangles[Index + 1], Face.Triangles[Index + 2] });
			}
		}
		Face.Triangles = MoveTemp(Kept);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Within[Index])
			{
				const FVector2D Way = (Places[Index] - Centre).GetSafeNormal();
				const FVector2D To = Centre + (Way.IsNearlyZero() ? FVector2D(1.0, 0.0) : Way) * Under;
				Face.Vertices[Index] += AxisX * (To.X - Places[Index].X) + AxisY * (To.Y - Places[Index].Y);
				Places[Index] = To;
				OnTube.Add(Index);
			}
		}
	}

	// The light falls on it as it is made.
	Face.Normals.Init(FVector::ZeroVector, Count);
	TMap<TPair<int32, int32>, int32> Uses;
	for (int32 Index = 0; Index + 2 < Face.Triangles.Num(); Index += 3)
	{
		const int32 A = Face.Triangles[Index];
		const int32 B = Face.Triangles[Index + 1];
		const int32 C = Face.Triangles[Index + 2];
		const FVector Way = FVector::CrossProduct(Face.Vertices[C] - Face.Vertices[A], Face.Vertices[B] - Face.Vertices[A]);
		for (const int32 Each : { A, B, C })
		{
			Face.Normals[Each] += Way;
		}
		for (const TPair<int32, int32> Side : { TPair<int32, int32>(A, B), TPair<int32, int32>(B, C), TPair<int32, int32>(C, A) })
		{
			++Uses.FindOrAdd(TPair<int32, int32>(FMath::Min(Side.Key, Side.Value), FMath::Max(Side.Key, Side.Value)));
		}
	}
	for (FVector& Normal : Face.Normals)
	{
		Normal = Normal.GetSafeNormal();
		Normal = Normal.IsNearlyZero() ? Up : Normal;
	}
	if (SkirtCm > 0.f)
	{
		const FVector Centre = Origin + AxisX * Middle.X + AxisY * Middle.Y;
		TMap<int32, int32> Below;
		const auto Under = [&](int32 Top)
		{
			if (const int32* Have = Below.Find(Top))
			{
				return *Have;
			}
			const FVector At = Face.Vertices[Top];
			const FVector Inward = FVector::VectorPlaneProject(Centre - At, Up).GetSafeNormal();
			const int32 Made = Face.Vertices.Add(At + Inward * SkirtCm * 0.35 - Up * SkirtCm);
			Face.Normals.Add(-Inward);
			const FVector2D Along = Face.UV[Top];
			Face.UV.Add(Along);
			Face.Colors.Add(FColor(255, 0, 0, 255));
			Face.FromEdge.Add(0.f);
			return Below.Add(Top, Made);
		};
		for (const TPair<TPair<int32, int32>, int32>& Use : Uses)
		{
			if (Use.Value == 1)
			{
				const int32 A = Use.Key.Key;
				const int32 B = Use.Key.Value;
				if (OnTube.Contains(A) || OnTube.Contains(B))
				{
					continue;
				}
				const int32 UnderA = Under(A);
				const int32 UnderB = Under(B);
				const bool bOut = FVector::DotProduct(FVector::CrossProduct(Face.Vertices[UnderA] - Face.Vertices[A], Face.Vertices[B] - Face.Vertices[A]), Face.Normals[UnderA]) >= 0.0;
				Face.Triangles.Append(bOut ? TArray<int32>({ A, B, UnderA, B, UnderB, UnderA }) : TArray<int32>({ A, UnderA, B, B, UnderA, UnderB }));
			}
		}
	}
	return Face;
}
