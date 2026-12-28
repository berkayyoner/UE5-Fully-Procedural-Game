#include "Game/AedirWorldPlan.h"
#include "Game/AedirWorldPlanSettings.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "LandscapeProxy.h"

namespace
{
	// The noise the woods' shapes are read from: a few octaves, from -1 to 1 roughly.
	float PlanFbm(FVector2D Q, int32 Octaves)
	{
		float Sum = 0.f;
		float Amplitude = 1.f;
		float Norm = 0.f;
		for (int32 Octave = 0; Octave < Octaves; ++Octave)
		{
			Sum += FMath::PerlinNoise2D(Q) * Amplitude;
			Norm += Amplitude;
			Q = Q * 2.03 + FVector2D(1.7, 9.2);
			Amplitude *= 0.5f;
		}
		return Sum / Norm;
	}

	// Points kept apart by at least a distance, looked up by the square of ground they fall on.
	struct FPlanSpacing
	{
		float CellCm = 100.f;
		TMap<FIntPoint, TArray<FVector2D>> Cells;

		explicit FPlanSpacing(float InCellCm) : CellCm(FMath::Max(InCellCm, 1.f)) {}

		FIntPoint CellOf(const FVector2D& P) const { return FIntPoint(FMath::FloorToInt(P.X / CellCm), FMath::FloorToInt(P.Y / CellCm)); }

		bool IsFree(const FVector2D& P, float MinCm) const
		{
			const int32 Reach = FMath::CeilToInt(MinCm / CellCm);
			const FIntPoint C = CellOf(P);
			for (int32 Y = -Reach; Y <= Reach; ++Y)
			{
				for (int32 X = -Reach; X <= Reach; ++X)
				{
					if (const TArray<FVector2D>* Here = Cells.Find(C + FIntPoint(X, Y)))
					{
						for (const FVector2D& Other : *Here)
						{
							if (FVector2D::DistSquared(P, Other) < MinCm * MinCm)
							{
								return false;
							}
						}
					}
				}
			}
			return true;
		}

		void Add(const FVector2D& P) { Cells.FindOrAdd(CellOf(P)).Add(P); }
	};
}

bool FAedirLandGrid::Contains(const FVector2D& Cm) const
{
	const FVector2D L = (Cm - OriginCm) / StepCm;
	return L.X >= 0.0 && L.Y >= 0.0 && L.X <= SizeX - 1 && L.Y <= SizeY - 1;
}

float FAedirLandGrid::HeightAt(const FVector2D& Cm) const
{
	if (IsEmpty())
	{
		return 0.f;
	}
	const FVector2D L = (Cm - OriginCm) / StepCm;
	const int32 X0 = FMath::Clamp(FMath::FloorToInt(L.X), 0, SizeX - 2);
	const int32 Y0 = FMath::Clamp(FMath::FloorToInt(L.Y), 0, SizeY - 2);
	const float FX = FMath::Clamp(static_cast<float>(L.X) - X0, 0.f, 1.f);
	const float FY = FMath::Clamp(static_cast<float>(L.Y) - Y0, 0.f, 1.f);
	const float A = HeightCm[Y0 * SizeX + X0];
	const float B = HeightCm[Y0 * SizeX + X0 + 1];
	const float C = HeightCm[(Y0 + 1) * SizeX + X0];
	const float D = HeightCm[(Y0 + 1) * SizeX + X0 + 1];
	return FMath::Lerp(FMath::Lerp(A, B, FX), FMath::Lerp(C, D, FX), FY);
}

FVector FAedirLandGrid::NormalAt(const FVector2D& Cm) const
{
	const float H = StepCm;
	const float Dx = HeightAt(Cm + FVector2D(H, 0.f)) - HeightAt(Cm - FVector2D(H, 0.f));
	const float Dy = HeightAt(Cm + FVector2D(0.f, H)) - HeightAt(Cm - FVector2D(0.f, H));
	return FVector(-Dx, -Dy, 2.f * H).GetSafeNormal();
}

float FAedirLandGrid::SlopeAt(const FVector2D& Cm) const
{
	const FVector N = NormalAt(Cm);
	return N.Z > UE_KINDA_SMALL_NUMBER ? static_cast<float>(FVector2D(N.X, N.Y).Size() / N.Z) : 100.f;
}

float FAedirLandGrid::RiseOverRing(const FVector2D& Cm, float RadiusCm) const
{
	constexpr int32 Samples = 12;
	float Sum = 0.f;
	for (int32 Index = 0; Index < Samples; ++Index)
	{
		const float Angle = UE_TWO_PI * Index / Samples;
		Sum += HeightAt(Cm + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * RadiusCm);
	}
	return HeightAt(Cm) - Sum / Samples;
}

bool AedirWorldPlan::SampleLand(const UWorld* World, float StepCm, FAedirLandGrid& OutGrid)
{
	OutGrid = FAedirLandGrid();
	if (!World)
	{
		return false;
	}
	TArray<const ALandscapeProxy*> Lands;
	FBox Bounds(ForceInit);
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
	{
		Lands.Add(*It);
		Bounds += It->GetComponentsBoundingBox(true);
	}
	if (Lands.IsEmpty() || !Bounds.IsValid)
	{
		return false;
	}
	OutGrid.StepCm = FMath::Max(StepCm, 50.f);
	OutGrid.OriginCm = FVector2D(Bounds.Min.X, Bounds.Min.Y);
	OutGrid.SizeX = FMath::FloorToInt((Bounds.Max.X - Bounds.Min.X) / OutGrid.StepCm) + 1;
	OutGrid.SizeY = FMath::FloorToInt((Bounds.Max.Y - Bounds.Min.Y) / OutGrid.StepCm) + 1;
	OutGrid.HeightCm.SetNumZeroed(OutGrid.SizeX * OutGrid.SizeY);
	const float Middle = static_cast<float>(Bounds.GetCenter().Z);
	for (int32 Y = 0; Y < OutGrid.SizeY; ++Y)
	{
		for (int32 X = 0; X < OutGrid.SizeX; ++X)
		{
			const FVector At(OutGrid.OriginCm.X + X * OutGrid.StepCm, OutGrid.OriginCm.Y + Y * OutGrid.StepCm, Middle);
			float Height = Middle;
			for (const ALandscapeProxy* Land : Lands)
			{
				if (const TOptional<float> Found = Land->GetHeightAtLocation(At))
				{
					Height = Found.GetValue();
					break;
				}
			}
			OutGrid.HeightCm[Y * OutGrid.SizeX + X] = Height;
		}
	}
	return true;
}

float AedirWorldPlan::StreamYAt(float XCm)
{
	return (95.f + 40.f * FMath::Sin(XCm / 100.f / 85.f)) * 100.f;
}

float AedirWorldPlan::StreamDistance(const FVector2D& Cm)
{
	return FMath::Abs(static_cast<float>(Cm.Y) - StreamYAt(static_cast<float>(Cm.X)));
}

float AedirWorldPlan::WoodCover(const FAedirLandGrid& Grid, const FVector2D& Cm, const FVector2D& StartCm, float StartHeightCm)
{
	const UAedirWorldPlanSettings& S = UAedirWorldPlanSettings::Get();
	const FVector2D Q = Cm / (S.WoodNoiseScaleM * 100.f) + FVector2D(31.4, 17.9);
	const float Noise = PlanFbm(Q, 4) * 0.5f + 0.5f;
	const float Rise = FMath::Max(Grid.HeightAt(Cm) - StartHeightCm, 0.f) / 100.f;
	float Cover = static_cast<float>(FMath::GetMappedRangeValueClamped(FVector2D(S.WoodNoiseEdgeMinMax.X, S.WoodNoiseEdgeMinMax.Y), FVector2D(0.f, 1.f), static_cast<double>(Noise + Rise * S.WoodRisePerM)));
	// The camp's clearing and the stream's banks stay open; the wood eases in around them.
	const float FromStart = static_cast<float>(FVector2D::Distance(Cm, StartCm)) / 100.f;
	Cover *= FMath::SmoothStep(S.WoodClearM, S.WoodClearM + 40.f, FromStart);
	Cover *= FMath::SmoothStep(S.StreamClearM, S.StreamClearM + 20.f, StreamDistance(Cm) / 100.f);
	return Cover;
}

void AedirWorldPlan::PlanOutcrops(const FAedirLandGrid& Grid, const FVector2D& StartCm, int32 FamilyCount, TArray<FAedirPlanOutcrop>& Out, const FAedirPlanAsk* Ask)
{
	Out.Reset();
	const UAedirWorldPlanSettings& S = UAedirWorldPlanSettings::Get();
	const int32 Count = Ask ? Ask->OutcropCount : S.OutcropCount;
	const float SpacingCm = Ask ? Ask->OutcropSpacingCm : S.OutcropSpacingM * 100.f;
	const float Threshold = Ask ? FMath::Max(Ask->Ease, 0.05f) : 1.f;
	if (Grid.IsEmpty() || Count <= 0)
	{
		return;
	}
	// Every grid corner that can carry rock, scored by how steep or how high on a crest it is.
	struct FCandidate { FVector2D Cm; float Score; };
	TArray<FCandidate> Candidates;
	const float Margin = S.OutcropBandLengthMinMax.Y * 100.f;
	for (int32 Y = 1; Y < Grid.SizeY - 1; Y += 2)
	{
		for (int32 X = 1; X < Grid.SizeX - 1; X += 2)
		{
			const FVector2D P(Grid.OriginCm.X + X * Grid.StepCm, Grid.OriginCm.Y + Y * Grid.StepCm);
			if (!Grid.Contains(P + FVector2D(Margin, Margin)) || !Grid.Contains(P - FVector2D(Margin, Margin)))
			{
				continue;
			}
			if (FVector2D::Distance(P, StartCm) < S.CampClearM * 100.f + Margin || StreamDistance(P) < (S.StreamClearM + 10.f) * 100.f)
			{
				continue;
			}
			// Round a place, the band and its scree must keep off what is kept clear there.
			if (Ask && !Ask->Allows(P))
			{
				continue;
			}
			const float Slope = Grid.SlopeAt(P);
			const float Rise = Grid.RiseOverRing(P, S.OutcropCrestRadiusM * 100.f) / 100.f;
			const float Steep = Slope / FMath::Max(S.OutcropMinSlope, 0.01f);
			const float Crest = Rise / FMath::Max(S.OutcropCrestRiseM, 0.1f);
			float Score = FMath::Max(Steep, Crest);
			if (Score >= Threshold)
			{
				// Round a place, the nearer rock is the more wanted: it is what is seen from there.
				if (Ask)
				{
					Score = Score / Threshold * (1.2f - 0.6f * static_cast<float>(FVector2D::Distance(P, Ask->FocusCm)) / FMath::Max(Ask->ReachCm, 1.f));
				}
				Candidates.Add({ P, Score });
			}
		}
	}
	FRandomStream Random(S.Seed + 101);
	// Best first, with a little chance so the choice is not a row along one ridge.
	for (FCandidate& C : Candidates)
	{
		C.Score *= Random.FRandRange(0.75f, 1.25f);
	}
	Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Score > B.Score; });
	FPlanSpacing Taken(SpacingCm);
	for (const FCandidate& C : Candidates)
	{
		if (Out.Num() >= Count)
		{
			break;
		}
		if (!Taken.IsFree(C.Cm, SpacingCm))
		{
			continue;
		}
		Taken.Add(C.Cm);
		FAedirPlanOutcrop& O = Out.AddDefaulted_GetRef();
		O.CenterCm = C.Cm;
		const FVector N = Grid.NormalAt(C.Cm);
		const FVector2D Down(N.X, N.Y);
		O.DownhillDir = Down.SizeSquared() > 1e-6 ? Down.GetSafeNormal() : FVector2D(FMath::Cos(Random.FRandRange(0.f, UE_TWO_PI)), 0.f).GetSafeNormal();
		O.BandLengthCm = Random.FRandRange(S.OutcropBandLengthMinMax.X, S.OutcropBandLengthMinMax.Y) * 100.f;
		// One kind of rock over a stretch of hills: the family follows a broad noise, not each outcrop's own dice.
		const float Kind = FMath::PerlinNoise2D(C.Cm / 30000.0 + FVector2D(4.4, 2.2)) * 0.5f + 0.5f;
		O.Family = FMath::Clamp(FMath::FloorToInt(Kind * FamilyCount), 0, FMath::Max(FamilyCount - 1, 0));
	}
}

void AedirWorldPlan::PlanTrees(const FAedirLandGrid& Grid, const FVector2D& StartCm, const TArray<FAedirPlanOutcrop>& Outcrops, TArray<FAedirPlanTree>& Out, const FAedirPlanAsk* Ask)
{
	Out.Reset();
	const UAedirWorldPlanSettings& S = UAedirWorldPlanSettings::Get();
	const int32 MaxTrees = Ask ? Ask->MaxTrees : S.WoodMaxTrees;
	if (Grid.IsEmpty() || MaxTrees <= 0)
	{
		return;
	}
	const float StartHeight = Grid.HeightAt(StartCm);
	const float FullCm = S.WoodSpacingFullEdgeM.X * 100.f;
	const float EdgeCm = S.WoodSpacingFullEdgeM.Y * 100.f;
	FRandomStream Random(S.Seed + 202);
	FPlanSpacing Taken(FullCm);
	const auto NearOutcrop = [&Outcrops](const FVector2D& P)
	{
		for (const FAedirPlanOutcrop& O : Outcrops)
		{
			if (FVector2D::DistSquared(P, O.CenterCm) < FMath::Square(O.BandLengthCm * 0.6f))
			{
				return true;
			}
		}
		return false;
	};
	// Darts on a jittered grid as fine as full wood, each kept by the cover where it lands and by the room around it.
	struct FDart { FVector2D Cm; float Order; };
	TArray<FDart> Darts;
	const float Cell = FullCm * 0.7f;
	const FVector2D Extent((Grid.SizeX - 1) * Grid.StepCm, (Grid.SizeY - 1) * Grid.StepCm);
	for (float Y = 0.f; Y < Extent.Y; Y += Cell)
	{
		for (float X = 0.f; X < Extent.X; X += Cell)
		{
			Darts.Add({ Grid.OriginCm + FVector2D(X + Random.FRand() * Cell, Y + Random.FRand() * Cell), Random.FRand() });
		}
	}
	Darts.Sort([](const FDart& A, const FDart& B) { return A.Order < B.Order; });
	for (const FDart& Dart : Darts)
	{
		if (Out.Num() >= MaxTrees)
		{
			break;
		}
		if (Ask && !Ask->Allows(Dart.Cm))
		{
			continue;
		}
		const float Cover = WoodCover(Grid, Dart.Cm, StartCm, StartHeight);
		if (Cover <= 0.02f || Random.FRand() > FMath::Sqrt(Cover) || Grid.SlopeAt(Dart.Cm) > S.WoodMaxSlope || NearOutcrop(Dart.Cm))
		{
			continue;
		}
		const float Room = FMath::Lerp(EdgeCm, FullCm, Cover);
		if (!Taken.IsFree(Dart.Cm, Room))
		{
			continue;
		}
		Taken.Add(Dart.Cm);
		// Trees at the wood's edge are smaller and younger; deep in it they are full grown.
		const float Grown = FMath::Lerp(0.8f, 1.f, Cover);
		Out.Add({ Dart.Cm, static_cast<float>(Random.FRandRange(S.WoodTreeScaleMinMax.X, S.WoodTreeScaleMinMax.Y)) * Grown, Cover });
	}
	// A few lone trees out in the open land, well clear of the woods and the camp.
	int32 Lone = 0;
	for (int32 Try = 0; Try < S.WoodLoneTrees * 40 && Lone < S.WoodLoneTrees; ++Try)
	{
		const FVector2D P = Grid.OriginCm + FVector2D(Random.FRand() * Extent.X, Random.FRand() * Extent.Y);
		if (WoodCover(Grid, P, StartCm, StartHeight) > 0.f || FVector2D::Distance(P, StartCm) < S.WoodClearM * 100.f
			|| StreamDistance(P) < S.StreamClearM * 100.f || Grid.SlopeAt(P) > S.WoodMaxSlope * 0.5f || !Taken.IsFree(P, S.WoodLoneClearM * 100.f)
			|| (Ask && !Ask->Allows(P)))
		{
			continue;
		}
		Taken.Add(P);
		Out.Add({ P, static_cast<float>(Random.FRandRange(S.WoodTreeScaleMinMax.Y, S.WoodTreeScaleMinMax.Y * 1.15)), 0.f });
		++Lone;
	}
}
