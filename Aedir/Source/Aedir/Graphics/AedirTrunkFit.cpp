#include "Graphics/AedirTrunkFit.h"

#include "Aedir.h"
#include "Engine/SkeletalMesh.h"

namespace
{
	struct FAedirBakedTrunk
	{
		const TCHAR* Model;
		int32 Ways;
		TArray<float> Rings;
	};

	// One model's trunk as the bake wrote it: per ring its height, middle, mean reach and the reach each way round.
#define AEDIR_BAKED_TRUNK(Model, Ways, ...) { Model, Ways, { __VA_ARGS__ } },
	const FAedirBakedTrunk AedirBakedTrunks[] =
	{
#include "Graphics/AedirTrunkRingsBaked.inl"
		// The end, so the table stands even with no model baked.
		{ nullptr, 0, {} }
	};
#undef AEDIR_BAKED_TRUNK
}

const TArray<FAedirTrunkRing>* FAedirTrunkFit::FindRings(const USkeletalMesh* Model)
{
	// Unpacked from the table the first time each model asks.
	static TMap<FString, TArray<FAedirTrunkRing>> Known;
	if (!Model)
	{
		return nullptr;
	}
	const FString Path = FSoftObjectPath(Model).ToString();
	if (const TArray<FAedirTrunkRing>* Found = Known.Find(Path))
	{
		return Found->IsEmpty() ? nullptr : Found;
	}
	TArray<FAedirTrunkRing>& Rings = Known.Add(Path);
	for (const FAedirBakedTrunk& Baked : AedirBakedTrunks)
	{
		if (!Baked.Model || Path != Baked.Model || Baked.Ways < 3)
		{
			continue;
		}
		const int32 Stride = 4 + Baked.Ways;
		for (int32 At = 0; At + Stride <= Baked.Rings.Num(); At += Stride)
		{
			FAedirTrunkRing& Ring = Rings.AddDefaulted_GetRef();
			Ring.Height = Baked.Rings[At];
			Ring.Middle = FVector2D(Baked.Rings[At + 1], Baked.Rings[At + 2]);
			Ring.Radius = Baked.Rings[At + 3];
			Ring.Reach.Append(&Baked.Rings[At + 4], Baked.Ways);
		}
		break;
	}
	UE_CLOG(Rings.IsEmpty(), LogAedir, Warning, TEXT("[Trunk] %s has no baked trunk (run the AedirBakeTrunkRings commandlet); its trees keep a plain round one"), *Path);
	return Rings.IsEmpty() ? nullptr : &Rings;
}

float FAedirTrunkFit::ReachAt(const TArray<FAedirTrunkRing>& Rings, float Height, float Angle, FVector2D& OutMiddle)
{
	if (Rings.IsEmpty())
	{
		OutMiddle = FVector2D::ZeroVector;
		return 0.f;
	}
	int32 Upper = 0;
	while (Upper < Rings.Num() - 1 && Rings[Upper].Height < Height)
	{
		++Upper;
	}
	const int32 Lower = FMath::Max(Upper - 1, 0);
	const float Span = Rings[Upper].Height - Rings[Lower].Height;
	const float Share = Span > KINDA_SMALL_NUMBER ? FMath::Clamp((Height - Rings[Lower].Height) / Span, 0.f, 1.f) : 0.f;
	OutMiddle = FMath::Lerp(Rings[Lower].Middle, Rings[Upper].Middle, Share);
	const int32 Ways = Rings[Lower].Reach.Num();
	// Between the middles of the two ways either side of it.
	const float At = FMath::Fmod(Angle + UE_TWO_PI * 2.f, UE_TWO_PI) / (UE_TWO_PI / Ways) - 0.5f;
	const int32 First = (FMath::FloorToInt32(At) + Ways) % Ways;
	const int32 Second = (First + 1) % Ways;
	const float Across = At - FMath::FloorToFloat(At);
	const float LowReach = FMath::Lerp(Rings[Lower].Reach[First], Rings[Lower].Reach[Second], Across);
	const float HighReach = FMath::Lerp(Rings[Upper].Reach[First], Rings[Upper].Reach[Second], Across);
	return FMath::Lerp(LowReach, HighReach, Share);
}
