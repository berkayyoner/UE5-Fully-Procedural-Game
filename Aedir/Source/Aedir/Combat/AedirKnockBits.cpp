#include "Combat/AedirKnockBits.h"

#include "Aedir.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// A bit is a small block of the plain shape material, tinted as what it came off.
	constexpr const TCHAR* AedirBitCubePath = TEXT("/Engine/BasicShapes/Cube.Cube");
	constexpr const TCHAR* AedirBitMaterialPath = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	constexpr float AedirBitCubeCm = 100.f;
	constexpr float AedirBitGravity = 980.f;
}

AAedirKnockBits::AAedirKnockBits()
{
	PrimaryActorTick.bCanEverTick = true;
	SetCanBeDamaged(false);
	SetActorEnableCollision(false);
	Pieces = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Pieces"));
	Pieces->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// Too small to cast a shadow worth its cost.
	Pieces->SetCastShadow(false);
	Pieces->SetMobility(EComponentMobility::Movable);
	Pieces->SetAbsolute(true, true, true);
	SetRootComponent(Pieces);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(AedirBitCubePath);
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MaterialFinder(AedirBitMaterialPath);
	CubeShape = CubeFinder.Object;
	CubeMaterial = MaterialFinder.Object;
}

int32 AAedirKnockBits::Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength, EAedirDustGround Ground)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer || Ground == EAedirDustGround::Metal || Ground == EAedirDustGround::Body)
	{
		return 0;
	}
	const AAedirKnockBits* Defaults = GetDefault<AAedirKnockBits>();
	UAedirDustSubsystem* Dust = World->GetSubsystem<UAedirDustSubsystem>();
	if (Dust && Dust->LiveBits >= Defaults->MostLiveBits)
	{
		UE_CLOG(AAedirDustPuff::IsLogging(), LogAedir, Log, TEXT("[Bits] held back: %d in the world already"), Dust->LiveBits);
		return 0;
	}
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAedirKnockBits* Spray = World->SpawnActor<AAedirKnockBits>(AAedirKnockBits::StaticClass(), FTransform(Point), Parameters);
	if (!Spray)
	{
		return 0;
	}
	const FAedirKnockBitsLook& Kind = Ground == EAedirDustGround::Wood ? Defaults->BarkLook : Ground == EAedirDustGround::Stone ? Defaults->GritLook : Defaults->EarthLook;
	Spray->Throw(Point, Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal(), FMath::Clamp(Strength, 0.f, 1.f), Kind);
	// Nothing made (too weak a knock, or nothing to draw them with): nothing to keep.
	if (Spray->Bits.IsEmpty())
	{
		Spray->Destroy();
		return 0;
	}
	Spray->Counted = Spray->Bits.Num();
	if (Dust)
	{
		Dust->LiveBits += Spray->Counted;
	}
	UE_CLOG(AAedirDustPuff::IsLogging(), LogAedir, Log, TEXT("[Bits] %d bits of %s knocked off at %s, strength %.2f; %d in the world"), Spray->Bits.Num(),
		*StaticEnum<EAedirDustGround>()->GetNameStringByValue(static_cast<int64>(Ground)), *Point.ToCompactString(), Strength, Dust ? Dust->LiveBits : 0);
	return Spray->Bits.Num();
}

void AAedirKnockBits::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UAedirDustSubsystem* Dust = GetWorld() ? GetWorld()->GetSubsystem<UAedirDustSubsystem>() : nullptr)
	{
		Dust->LiveBits = FMath::Max(Dust->LiveBits - Counted, 0);
	}
	Counted = 0;
	Super::EndPlay(Reason);
}

void AAedirKnockBits::Throw(const FVector& Point, const FVector& Normal, float Share, const FAedirKnockBitsLook& Kind)
{
	const TObjectPtr<UStaticMesh> Cube = CubeShape;
	const TObjectPtr<UMaterialInterface> Base = CubeMaterial;
	if (!Cube || !Base)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Bits] the shape or its material is missing: nothing is knocked off"));
		return;
	}
	UMaterialInstanceDynamic* Tint = UMaterialInstanceDynamic::Create(Base, this);
	Tint->SetVectorParameterValue(TEXT("Color"), Kind.Color);
	Pieces->SetStaticMesh(Cube);
	Pieces->SetMaterial(0, Tint);

	const int32 Count = FMath::RoundToInt(FMath::Lerp(static_cast<float>(Kind.CountMinMax.X), static_cast<float>(Kind.CountMinMax.Y), Share));
	const FVector Side = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector Over = FVector::CrossProduct(Normal, Side);
	TArray<FTransform> Start;
	Bits.Reset(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Out of where it was struck, spread wide round that way, a little upward.
		const float Turn = FMath::FRandRange(0.f, UE_TWO_PI);
		const FVector Spread = (Side * FMath::Cos(Turn) + Over * FMath::Sin(Turn)) * FMath::FRandRange(0.3f, 1.1f);
		const FVector Way = (Normal * FMath::FRandRange(0.5f, 1.f) + Spread + FVector(0.f, 0.f, 0.3f)).GetSafeNormal();
		FAedirBit& Bit = Bits.AddDefaulted_GetRef();
		Bit.Location = Point + Normal * 0.5f;
		// The harder blow throws them faster and knocks off bigger ones.
		Bit.Velocity = Way * FMath::FRandRange(static_cast<float>(Kind.SpeedMinMax.X), FMath::Lerp(static_cast<float>(Kind.SpeedMinMax.X), static_cast<float>(Kind.SpeedMinMax.Y), FMath::Max(Share, 0.3f)));
		const float Length = FMath::FRandRange(static_cast<float>(Kind.SizeCmMinMax.X), FMath::Lerp(static_cast<float>(Kind.SizeCmMinMax.X), static_cast<float>(Kind.SizeCmMinMax.Y), FMath::Max(Share, 0.25f)));
		Bit.Size = FVector(Length, Length * FMath::FRandRange(0.5f, 0.9f), Length * Kind.FlatShare) / AedirBitCubeCm;
		Bit.Turn = FQuat(FVector(FMath::VRand()), FMath::FRandRange(0.f, UE_TWO_PI));
		Bit.SpinAxis = FMath::VRand();
		Bit.SpinSpeed = FMath::FRandRange(static_cast<float>(SpinMinMax.X), static_cast<float>(SpinMinMax.Y)) * UE_TWO_PI;
		Start.Add(FTransform(Bit.Turn, Bit.Location, Bit.Size));
	}
	Pieces->AddInstances(Start, false, true);
}

void AAedirKnockBits::StepBits(float DeltaSeconds)
{
	if (!Pieces || Bits.IsEmpty())
	{
		return;
	}
	const UWorld* World = GetWorld();
	const float Kept = FMath::Pow(FMath::Clamp(KeptSpeedShare, 0.001f, 1.f), DeltaSeconds);
	// Lain long enough, they shrink away together.
	const float Fade = bAllLanded ? 1.f - FMath::Clamp((LandedFor - LieSeconds) / FMath::Max(FadeSeconds, 0.01f), 0.f, 1.f) : 1.f;
	TArray<FTransform> Now;
	Now.SetNum(Bits.Num());
	bool bAll = true;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirKnockBits), false, this);
	for (int32 Index = 0; Index < Bits.Num(); ++Index)
	{
		FAedirBit& Bit = Bits[Index];
		if (!Bit.bLanded)
		{
			Bit.Flight += DeltaSeconds;
			// Moved by its speed at the start and the end of the step alike, so it flies the same arc at any frame rate.
			const FVector Was = Bit.Velocity;
			Bit.Velocity = Bit.Velocity * Kept - FVector(0.f, 0.f, AedirBitGravity * DeltaSeconds);
			const FVector To = Bit.Location + (Was + Bit.Velocity) * (0.5f * DeltaSeconds);
			FHitResult Hit;
			// It lands on the first thing in its way that is not a body; already inside something (still leaving the thing it
			// came off), it flies on out of it.
			const bool bMet = World && World->LineTraceSingleByChannel(Hit, Bit.Location, To, ECC_Visibility, Query) && !Cast<APawn>(Hit.GetActor()) && !Hit.bStartPenetrating;
			if (bMet && Hit.ImpactNormal.Z < 0.4)
			{
				// A steep face (the trunk, a rock's side) does not hold it: it glances off and falls on.
				Bit.Location = FVector(Hit.ImpactPoint) + Hit.ImpactNormal * 0.5f;
				Bit.Velocity = FMath::GetReflectionVector(Bit.Velocity, Hit.ImpactNormal) * 0.3f;
			}
			else if (bMet)
			{
				Bit.bLanded = true;
				Bit.Location = FVector(Hit.ImpactPoint) + Hit.ImpactNormal * (Bit.Size.Z * AedirBitCubeCm * 0.5f);
				// Flat on what it fell on, turned any way about it.
				const FVector Lie = FVector::VectorPlaneProject(Bit.Turn.GetForwardVector(), Hit.ImpactNormal).GetSafeNormal();
				Bit.Turn = FRotationMatrix::MakeFromXZ(Lie.IsNearlyZero() ? FVector::VectorPlaneProject(FVector::ForwardVector, Hit.ImpactNormal).GetSafeNormal() : Lie, Hit.ImpactNormal).ToQuat();
			}
			else if (Bit.Flight > MostFlightSeconds)
			{
				Bit.bLanded = true;
				Bit.Size = FVector::ZeroVector;
			}
			else
			{
				Bit.Location = To;
				Bit.Turn = FQuat(Bit.SpinAxis, Bit.SpinSpeed * DeltaSeconds) * Bit.Turn;
			}
		}
		bAll &= Bit.bLanded;
		Now[Index] = FTransform(Bit.Turn, Bit.Location, Bit.Size * Fade);
	}
	bAllLanded = bAll;
	// The moved instances alone go to the renderer; marking the render state dirty would build the whole mesh again each frame.
	Pieces->BatchUpdateInstancesTransforms(0, Now, true, false, true);
}

void AAedirKnockBits::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bAllLanded)
	{
		LandedFor += DeltaSeconds;
		// Lying still, they need no drawing anew until they begin to shrink.
		if (LandedFor < LieSeconds)
		{
			return;
		}
		if (LandedFor >= LieSeconds + FadeSeconds)
		{
			Destroy();
			return;
		}
	}
	StepBits(DeltaSeconds);
}
