#include "Effects/AedirWoodChips.h"

#include "Aedir.h"
#include "Combat/AedirDustPuff.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Effects/AedirStrikeMarks.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// A chip is a thin flat block of the plain shape material, tinted as fresh wood.
	constexpr const TCHAR* AedirChipCubePath = TEXT("/Engine/BasicShapes/Cube.Cube");
	constexpr const TCHAR* AedirChipMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	constexpr float AedirChipCubeCm = 100.f;
	constexpr float AedirChipGravity = 980.f;
}

AAedirWoodChips::AAedirWoodChips()
{
	PrimaryActorTick.bCanEverTick = true;
	SetCanBeDamaged(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Movable);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(AedirChipCubePath);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MaterialFinder(AedirChipMaterialPath);
	CubeShape = CubeFinder.Object;
	CubeMaterial = MaterialFinder.Object;
}

AAedirWoodChips* AAedirWoodChips::Spawn(UWorld* World, const FVector& Point, const FVector& Normal, const FVector& Swing, float Strength, const AActor* Striker)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr;
	}
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAedirWoodChips* Spray = World->SpawnActor<AAedirWoodChips>(AAedirWoodChips::StaticClass(), Point, FRotator::ZeroRotator, Parameters);
	if (!Spray)
	{
		return nullptr;
	}
	Spray->Striker = Striker;
	Spray->Throw(Point, Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal(), Swing.GetSafeNormal(), FMath::Clamp(Strength, 0.f, 1.f));
	// Nothing made (too weak a cut, or nothing to draw them with): nothing to keep.
	if (Spray->Chips.IsEmpty())
	{
		Spray->Destroy();
		return nullptr;
	}
	return Spray;
}

UInstancedStaticMeshComponent* AAedirWoodChips::MakeFlakes(UStaticMesh* Cube, UMaterialInterface* Base, const FLinearColor& Color)
{
	UMaterialInstanceDynamic* Tint = UMaterialInstanceDynamic::Create(Base, this);
	Tint->SetVectorParameterValue(TEXT("Color"), Color);
	UInstancedStaticMeshComponent* Flakes = NewObject<UInstancedStaticMeshComponent>(this);
	Flakes->SetStaticMesh(Cube);
	Flakes->SetMaterial(0, Tint);
	Flakes->SetMobility(EComponentMobility::Movable);
	Flakes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// Too small to cast a shadow worth its cost.
	Flakes->SetCastShadow(false);
	Flakes->SetAbsolute(true, true, true);
	Flakes->SetupAttachment(GetRootComponent());
	Flakes->RegisterComponent();
	return Flakes;
}

void AAedirWoodChips::Throw(const FVector& Point, const FVector& Normal, const FVector& Swing, float Share)
{
	const double Start = FPlatformTime::Seconds();
	UStaticMesh* Cube = CubeShape;
	UMaterialInterface* Base = CubeMaterial;
	if (!Cube || !Base)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Chips] the shape or its material is missing: wood throws no chips"));
		return;
	}
	PaleFlakes = MakeFlakes(Cube, Base, PaleColor);
	DarkFlakes = MakeFlakes(Cube, Base, DarkColor);
	DarkOnGroundFlakes = MakeFlakes(Cube, Base, DarkOnGroundColor);

	const int32 Count = FMath::RoundToInt(FMath::Lerp(static_cast<float>(ChipCountMinMax.X), static_cast<float>(ChipCountMinMax.Y), Share));
	const FVector Side = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector Over = FVector::CrossProduct(Normal, Side);
	// The blade's way over the face of the wood: the chips fly on after it as much as out of the cut.
	const FVector OnFace = FVector::VectorPlaneProject(Swing, Normal).GetSafeNormal();
	TArray<FTransform> Pale;
	TArray<FTransform> Dark;
	Chips.Reset(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Turn = FMath::FRandRange(0.f, UE_TWO_PI);
		const FVector Spread = (Side * FMath::Cos(Turn) + Over * FMath::Sin(Turn)) * FMath::FRandRange(0.2f, 0.9f);
		const FVector Way = (Normal * FMath::FRandRange(0.5f, 1.f) + Spread + OnFace * ChipSwingShare).GetSafeNormal();
		FAedirChip& Chip = Chips.AddDefaulted_GetRef();
		Chip.Location = Point + Normal * 0.5f;
		// The harder blow throws them faster and knocks out bigger ones.
		Chip.Velocity = Way * FMath::FRandRange(static_cast<float>(ChipSpeedMinMax.X), FMath::Lerp(static_cast<float>(ChipSpeedMinMax.X), static_cast<float>(ChipSpeedMinMax.Y), FMath::Max(Share, 0.3f)));
		const float Length = FMath::FRandRange(static_cast<float>(ChipLengthCmMinMax.X), FMath::Lerp(static_cast<float>(ChipLengthCmMinMax.X), static_cast<float>(ChipLengthCmMinMax.Y), FMath::Max(Share, 0.25f)));
		Chip.Size = FVector(Length, Length * ChipWidthShare * FMath::FRandRange(0.7f, 1.3f), Length * ChipThickShare) / AedirChipCubeCm;
		Chip.Turn = FQuat(FVector(FMath::VRand()), FMath::FRandRange(0.f, UE_TWO_PI));
		Chip.SpinAxis = FMath::VRand();
		Chip.SpinSpeed = FMath::FRandRange(static_cast<float>(ChipSpinMinMax.X), static_cast<float>(ChipSpinMinMax.Y)) * UE_TWO_PI;
		Chip.bDark = FMath::FRand() < ChipDarkShare;
		TArray<FTransform>& Kind = Chip.bDark ? Dark : Pale;
		Chip.Instance = Kind.Num();
		Kind.Add(FTransform(Chip.Turn, Chip.Location, Chip.Size));
	}
	PaleFlakes->AddInstances(Pale, false, true);
	DarkFlakes->AddInstances(Dark, false, true);
	for (FTransform& Hidden : Dark)
	{
		Hidden.SetScale3D(FVector::ZeroVector);
	}
	DarkOnGroundFlakes->AddInstances(Dark, false, true);
	UAedirStrikeMarks::CountWork(GetWorld(), FPlatformTime::Seconds() - Start);
}

void AAedirWoodChips::StepChips(float DeltaSeconds)
{
	if (!PaleFlakes || !DarkFlakes || !DarkOnGroundFlakes || Chips.IsEmpty())
	{
		return;
	}
	const UWorld* World = GetWorld();
	const float Kept = FMath::Pow(FMath::Clamp(ChipKeptSpeedShare, 0.001f, 1.f), DeltaSeconds);
	// Lain long enough, they shrink away together.
	const float Fade = bAllLanded ? 1.f - FMath::Clamp((LandedFor - LieSeconds) / FMath::Max(FadeSeconds, 0.01f), 0.f, 1.f) : 1.f;
	TArray<FTransform> Pale;
	TArray<FTransform> Dark;
	Pale.SetNum(PaleFlakes->GetInstanceCount());
	Dark.SetNum(DarkFlakes->GetInstanceCount());
	TArray<FTransform> DarkOnGround;
	DarkOnGround.SetNum(DarkOnGroundFlakes->GetInstanceCount());
	bool bAll = true;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirWoodChips), false, this);
	Query.AddIgnoredActor(Striker.Get());
	for (FAedirChip& Chip : Chips)
	{
		if (!Chip.bLanded)
		{
			Chip.Flight += DeltaSeconds;
			Chip.Velocity = Chip.Velocity * Kept - FVector(0.f, 0.f, AedirChipGravity * DeltaSeconds);
			const FVector To = Chip.Location + Chip.Velocity * DeltaSeconds;
			FHitResult Hit;
			// It lands on the first thing below or ahead of it that is not a body: the ground, a stone, the log itself.
			// Already against it at the start of its fall this frame (come to rest on its face last frame), it lies where it is
			// rather than falling on through it; on its first frame it is still coming out of the cut.
			if (World && World->LineTraceSingleByChannel(Hit, Chip.Location, To, ECC_Visibility, Query) && !Cast<APawn>(Hit.GetActor()) && (!Hit.bStartPenetrating || Chip.Flight > DeltaSeconds * 1.5f))
			{
				Chip.bLanded = true;
				Chip.bOffWood = AAedirDustPuff::GroundOf(Hit) != EAedirDustGround::Wood;
				Chip.Location = (Hit.bStartPenetrating ? Chip.Location : FVector(Hit.ImpactPoint)) + Hit.ImpactNormal * (Chip.Size.Z * AedirChipCubeCm * 0.5f);
				// Flat on what it fell on, turned any way about it.
				const FVector Lie = FVector::VectorPlaneProject(Chip.Turn.GetForwardVector(), Hit.ImpactNormal).GetSafeNormal();
				Chip.Turn = FRotationMatrix::MakeFromXZ(Lie.IsNearlyZero() ? FVector::VectorPlaneProject(FVector::ForwardVector, Hit.ImpactNormal).GetSafeNormal() : Lie, Hit.ImpactNormal).ToQuat();
			}
			else if (Chip.Flight > MostFlightSeconds)
			{
				Chip.bLanded = true;
				Chip.Size = FVector::ZeroVector;
			}
			else
			{
				Chip.Location = To;
				Chip.Turn = FQuat(Chip.SpinAxis, Chip.SpinSpeed * DeltaSeconds) * Chip.Turn;
			}
		}
		bAll &= Chip.bLanded;
		const FTransform Drawn(Chip.Turn, Chip.Location, Chip.Size * Fade);
		if (!Chip.bDark)
		{
			Pale[Chip.Instance] = Drawn;
			continue;
		}
		// A dark chip is drawn in one of its two colours, the other kept at no size.
		const FTransform None(Chip.Turn, Chip.Location, FVector::ZeroVector);
		Dark[Chip.Instance] = Chip.bOffWood ? None : Drawn;
		DarkOnGround[Chip.Instance] = Chip.bOffWood ? Drawn : None;
	}
	bAllLanded = bAll;
	if (!Pale.IsEmpty())
	{
		// The moved instances alone go to the renderer; marking the render state dirty would build the whole mesh again each frame.
		PaleFlakes->BatchUpdateInstancesTransforms(0, Pale, true, false, true);
	}
	if (!Dark.IsEmpty())
	{
		DarkFlakes->BatchUpdateInstancesTransforms(0, Dark, true, false, true);
		DarkOnGroundFlakes->BatchUpdateInstancesTransforms(0, DarkOnGround, true, false, true);
	}
}

int32 AAedirWoodChips::GetLyingChips(FVector& OutMiddle) const
{
	int32 Lying = 0;
	FVector Sum = FVector::ZeroVector;
	FVector All = FVector::ZeroVector;
	for (const FAedirChip& Chip : Chips)
	{
		All += Chip.Location;
		// One fallen out of the world and gone is not lying anywhere.
		if (Chip.bLanded && !Chip.Size.IsNearlyZero())
		{
			Sum += Chip.Location;
			++Lying;
		}
	}
	OutMiddle = Lying > 0 ? Sum / Lying : (Chips.IsEmpty() ? GetActorLocation() : All / Chips.Num());
	return Lying;
}

int32 AAedirWoodChips::GetDarkChips(int32& OutOffWood) const
{
	int32 Dark = 0;
	OutOffWood = 0;
	for (const FAedirChip& Chip : Chips)
	{
		Dark += Chip.bDark ? 1 : 0;
		OutOffWood += Chip.bDark && Chip.bLanded && Chip.bOffWood ? 1 : 0;
	}
	return Dark;
}

void AAedirWoodChips::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double Start = FPlatformTime::Seconds();
	if (bAllLanded)
	{
		LandedFor += DeltaSeconds;
		// Lying still, they need no drawing anew until they begin to shrink.
		if (LandedFor < LieSeconds)
		{
			UAedirStrikeMarks::CountWork(GetWorld(), FPlatformTime::Seconds() - Start);
			return;
		}
		if (LandedFor >= LieSeconds + FadeSeconds)
		{
			Destroy();
			return;
		}
	}
	StepChips(DeltaSeconds);
	UAedirStrikeMarks::CountWork(GetWorld(), FPlatformTime::Seconds() - Start);
}
