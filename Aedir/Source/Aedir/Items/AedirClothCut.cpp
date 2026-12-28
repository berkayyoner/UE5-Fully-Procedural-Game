#include "Items/AedirClothCut.h"

#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace AedirClothMarks
{
	constexpr int32 Rows = 5;

	bool Draws(UMaterialInterface* Material)
	{
		const UMaterial* Base = Material ? Material->GetBaseMaterial() : nullptr;
		return Base && (Base->GetName() == TEXT("M_AedirClothWorn") || (Base->GetName() == TEXT("M_AedirLinen") || Base->GetName() == TEXT("M_AedirLinenAged")));
	}

	void Draw(TObjectPtr<UTexture2D>& Data, UMaterialInstanceDynamic* Look, const TArray<FAedirBloodStain>& Stains,
		const TArray<FAedirClothCut>& Cuts, float Now, float DrySeconds, float RunCm)
	{
		if (!Look)
		{
			return;
		}
		if (!Data)
		{
			Data = UTexture2D::CreateTransient(Slots, Rows, PF_A32B32G32R32F);
			if (!Data)
			{
				return;
			}
			Data->SRGB = false;
			Data->Filter = TF_Nearest;
			Data->CompressionSettings = TC_HDR;
			Data->NeverStream = true;
			Data->UpdateResource();
		}
		FLinearColor* Texels = new FLinearColor[Slots * Rows];
		FMemory::Memzero(Texels, sizeof(FLinearColor) * Slots * Rows);
		const int32 StainCount = FMath::Min(Stains.Num(), Slots);
		for (int32 Slot = 0; Slot < StainCount; ++Slot)
		{
			const FAedirBloodStain& Stain = Stains[Slot];
			Texels[Slot] = FLinearColor(Stain.Where.X, Stain.Where.Y, Stain.Where.Z, Stain.Radius);
			Texels[Slots + Slot] = FLinearColor(FMath::Max(Stain.Amount, 0.05f), FMath::Clamp((Now - Stain.ShedTime) / FMath::Max(DrySeconds, 0.01f), 0.f, 1.f),
				FMath::Max(RunCm, Stain.RunCm) * Stain.Amount, static_cast<float>(Stain.Seed));
		}
		// The newest cuts, when there are more than are drawn.
		const int32 CutCount = FMath::Min(Cuts.Num(), CutSlots);
		for (int32 Slot = 0; Slot < CutCount; ++Slot)
		{
			const FAedirClothCut& Cut = Cuts[Cuts.Num() - CutCount + Slot];
			Texels[2 * Slots + Slot] = FLinearColor(Cut.Where.X, Cut.Where.Y, Cut.Where.Z, Cut.bStab ? -Cut.HalfLengthCm : Cut.HalfLengthCm);
			Texels[3 * Slots + Slot] = FLinearColor(Cut.Along.X, Cut.Along.Y, Cut.Along.Z, Cut.HalfWidthCm);
			Texels[4 * Slots + Slot] = FLinearColor(Cut.Normal.X, Cut.Normal.Y, Cut.Normal.Z, static_cast<float>(Cut.Seed));
		}
		FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, Slots, Rows);
		Data->UpdateTextureRegions(0, 1, Region, Slots * sizeof(FLinearColor), sizeof(FLinearColor), reinterpret_cast<uint8*>(Texels),
			[](uint8* Bytes, const FUpdateTextureRegion2D* Regions)
			{
				delete[] reinterpret_cast<FLinearColor*>(Bytes);
				delete Regions;
			});
		Look->SetTextureParameterValue(TEXT("Marks"), Data);
		Look->SetScalarParameterValue(TEXT("StainCount"), static_cast<float>(StainCount));
		Look->SetScalarParameterValue(TEXT("CutCount"), static_cast<float>(CutCount));
	}
}
