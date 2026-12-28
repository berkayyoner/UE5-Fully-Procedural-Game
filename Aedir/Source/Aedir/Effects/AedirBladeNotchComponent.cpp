#include "Effects/AedirBladeNotchComponent.h"

#include "Aedir.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Effects/AedirStrikeMarks.h"
#include "Items/AedirItemActor.h"
#include "Materials/MaterialInterface.h"

namespace
{
	// The mark: torn-out steel dark in the middle, scraped bright round it, drawn on whatever lies in its box.
	constexpr const TCHAR* AedirNotchMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirBladeNotch.M_AedirBladeNotch");
}

UAedirBladeNotchComponent::UAedirBladeNotchComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

UAedirBladeNotchComponent* UAedirBladeNotchComponent::FindOrAdd(AAedirItemActor* Item)
{
	if (!Item)
	{
		return nullptr;
	}
	if (UAedirBladeNotchComponent* Found = Item->FindComponentByClass<UAedirBladeNotchComponent>())
	{
		return Found;
	}
	UAedirBladeNotchComponent* Made = NewObject<UAedirBladeNotchComponent>(Item, TEXT("BladeNotches"));
	Made->RegisterComponent();
	Item->AddInstanceComponent(Made);
	return Made;
}

USceneComponent* UAedirBladeNotchComponent::GetBlade() const
{
	const AAedirItemActor* Item = Cast<AAedirItemActor>(GetOwner());
	return Item ? Item->Mesh.Get() : nullptr;
}

void UAedirBladeNotchComponent::AddNotch(const FVector& WorldPoint, const FVector& WorldAcross, float SizeCm)
{
	const USceneComponent* Blade = GetBlade();
	if (!Blade || WorldAcross.IsNearlyZero())
	{
		return;
	}
	const FTransform& BladeTransform = Blade->GetComponentTransform();
	const FVector Local = BladeTransform.InverseTransformPosition(WorldPoint);
	const FVector LocalAcross = BladeTransform.InverseTransformVectorNoScale(WorldAcross.GetSafeNormal());
	for (FAedirBladeNotch& Old : Notches)
	{
		if (FVector::Dist(BladeTransform.TransformPosition(Old.Local), WorldPoint) < SameNotchCm)
		{
			Old.SizeCm = FMath::Min(Old.SizeCm + SizeCm * DeepenShare, NotchMostCm);
			Redraw();
			return;
		}
	}
	if (Notches.Num() >= MostNotches)
	{
		Notches.RemoveAt(0);
	}
	Notches.Add({ Local, LocalAcross, FMath::Min(SizeCm, NotchMostCm) });
	Redraw();
}

void UAedirBladeNotchComponent::SetNotches(const TArray<FAedirBladeNotch>& InNotches)
{
	Notches = InNotches;
	Redraw();
}

void UAedirBladeNotchComponent::Redraw()
{
	const double Start = FPlatformTime::Seconds();
	USceneComponent* Blade = GetBlade();
	static TWeakObjectPtr<UMaterialInterface> Material;
	if (!Material.IsValid())
	{
		Material = LoadObject<UMaterialInterface>(nullptr, AedirNotchMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		UE_CLOG(!Material.IsValid(), LogAedir, Warning, TEXT("[Notch] %s is missing: edges show no nicks"), AedirNotchMaterialPath);
	}
	if (!Blade || !Material.IsValid())
	{
		return;
	}
	while (Marks.Num() > Notches.Num())
	{
		if (UDecalComponent* Mark = Marks.Pop())
		{
			Mark->DestroyComponent();
		}
	}
	while (Marks.Num() < Notches.Num())
	{
		UDecalComponent* Mark = NewObject<UDecalComponent>(GetOwner());
		Mark->SetDecalMaterial(Material.Get());
		Mark->SetupAttachment(Blade);
		// Its size is in centimetres of the world, whatever the model's scale.
		Mark->SetAbsolute(false, false, true);
		Mark->SetFadeScreenSize(0.f);
		Mark->RegisterComponent();
		Marks.Add(Mark);
	}
	const FTransform& BladeTransform = Blade->GetComponentTransform();
	for (int32 Index = 0; Index < Notches.Num(); ++Index)
	{
		const FAedirBladeNotch& Notch = Notches[Index];
		UDecalComponent* Mark = Marks[Index];
		// Projected through the blade along the flat's normal, long along the edge (the blade's length), a little less wide
		// across it, centred on the edge so half of it lies on the steel.
		const FVector Across = BladeTransform.TransformVectorNoScale(Notch.LocalAcross).GetSafeNormal();
		const FVector Along = Blade->GetForwardVector();
		const FQuat Facing = FMath::Abs(FVector::DotProduct(Across, Along)) < 0.95 ? FRotationMatrix::MakeFromXY(Across, Along).ToQuat() : Across.ToOrientationQuat();
		Mark->SetWorldLocationAndRotation(BladeTransform.TransformPosition(Notch.Local), Facing);
		Mark->DecalSize = FVector(ThroughCm, Notch.SizeCm * 0.5f, Notch.SizeCm * 0.5f * WidthShare);
		Mark->MarkRenderStateDirty();
	}
	UAedirStrikeMarks::CountWork(GetWorld(), FPlatformTime::Seconds() - Start);
}
