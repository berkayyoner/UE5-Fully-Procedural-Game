#include "Combat/AedirSparkFlash.h"

#include "Aedir.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Effects/AedirStrikeMarks.h"
#include "Weather/AedirWeatherManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	// A spark is a thin glowing streak: a flat square turned to the eye along the way the spark flies, in the additive line
	// glow the lightning is drawn with.
	constexpr const TCHAR* AedirSparkPlanePath = TEXT("/Engine/BasicShapes/Plane.Plane");
	constexpr const TCHAR* AedirSparkMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirBolt.M_AedirBolt");
	constexpr float AedirSparkPlaneCm = 100.f;
	constexpr float AedirSparkGravity = 980.f;
	// Off the place struck the sparks fly out over the face of it more than straight off it.
	constexpr float AedirSparkOutShareMin = 0.15f;
}

AAedirSparkFlash::AAedirSparkFlash()
{
	PrimaryActorTick.bCanEverTick = true;
	SetCanBeDamaged(false);
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	RootComponent = Light;
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(0.f);
	Light->SetLightColor(FLinearColor(1.f, 0.66f, 0.32f));
	Light->SetCastShadows(false);
	Light->SetMobility(EComponentMobility::Movable);
}

int32 AAedirSparkFlash::Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength, float SizeTimes, const AActor* Striker)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return 0;
	}
	const float Share = FMath::Clamp(Strength, 0.f, 1.f);
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAedirSparkFlash* Flash = World->SpawnActor<AAedirSparkFlash>(AAedirSparkFlash::StaticClass(), Point + Normal.GetSafeNormal() * 2.f, FRotator::ZeroRotator, Parameters);
	if (!Flash)
	{
		return 0;
	}
	Flash->SizeScale = FMath::Lerp(static_cast<float>(Flash->SparkSizeScaleMinMax.X), static_cast<float>(Flash->SparkSizeScaleMinMax.Y), Share) * FMath::Max(SizeTimes, 0.f);
	Flash->Striker = Striker;
	Flash->ThrowSparks(Point, Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal(), Share);
	Flash->Bright = FMath::Lerp(0.35f, 1.f, Share);
	Flash->Light->SetAttenuationRadius(Flash->LightRadiusCm);
	Flash->Light->SetIntensity(Flash->LightCandelas * Flash->Bright);
	return Flash->Sparks.Num();
}

void AAedirSparkFlash::ThrowSparks(const FVector& Point, const FVector& Normal, float Share)
{
	static TWeakObjectPtr<UStaticMesh> Plane;
	static TWeakObjectPtr<UMaterialInterface> Glow;
	if (!Plane.IsValid())
	{
		Plane = LoadObject<UStaticMesh>(nullptr, AedirSparkPlanePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	if (!Glow.IsValid())
	{
		Glow = LoadObject<UMaterialInterface>(nullptr, AedirSparkMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		UE_CLOG(!Glow.IsValid(), LogAedir, Warning, TEXT("[Sparks] %s is missing: steel strikes no sparks"), AedirSparkMaterialPath);
	}
	if (!Plane.IsValid() || !Glow.IsValid())
	{
		return;
	}
	StreakMaterial = UMaterialInstanceDynamic::Create(Glow.Get(), this);
	StreakMaterial->SetVectorParameterValue(TEXT("Color"), SparkColor);
	StreakMaterial->SetScalarParameterValue(TEXT("Strength"), FMath::Lerp(1.f, SparkDayGlowTimes, AAedirWeatherManager::GetDaylight(GetWorld())));
	Streaks = NewObject<UInstancedStaticMeshComponent>(this);
	Streaks->SetStaticMesh(Plane.Get());
	Streaks->SetMaterial(0, StreakMaterial);
	Streaks->SetMobility(EComponentMobility::Movable);
	Streaks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Streaks->SetCastShadow(false);
	Streaks->SetAbsolute(true, true, true);
	Streaks->SetupAttachment(GetRootComponent());
	Streaks->RegisterComponent();

	const int32 Count = FMath::RoundToInt(FMath::Lerp(static_cast<float>(SparkCountMinMax.X), static_cast<float>(SparkCountMinMax.Y), Share));
	const FVector Side = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) < 0.9 ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector Over = FVector::CrossProduct(Normal, Side);
	Sparks.Reset(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Turn = FMath::FRandRange(0.f, UE_TWO_PI);
		const FVector Way = (Normal * FMath::FRandRange(AedirSparkOutShareMin, 1.f) + (Side * FMath::Cos(Turn) + Over * FMath::Sin(Turn)) * FMath::FRandRange(0.4f, 1.f)).GetSafeNormal();
		FAedirSpark& Spark = Sparks.AddDefaulted_GetRef();
		Spark.Location = Point;
		// The hotter blow throws them faster.
		Spark.Velocity = Way * FMath::FRandRange(static_cast<float>(SparkSpeedMinMax.X), FMath::Lerp(static_cast<float>(SparkSpeedMinMax.X), static_cast<float>(SparkSpeedMinMax.Y), FMath::Max(Share, 0.3f)));
		Spark.Life = FMath::FRandRange(static_cast<float>(SparkLifeMinMax.X), static_cast<float>(SparkLifeMinMax.Y));
	}
	TArray<FTransform> Hidden;
	Hidden.Init(FTransform(FQuat::Identity, Point, FVector::ZeroVector), Count);
	Streaks->AddInstances(Hidden, false, true);
	StepSparks(0.f);
}

void AAedirSparkFlash::StepSparks(float DeltaSeconds)
{
	if (!Streaks || Sparks.IsEmpty())
	{
		return;
	}
	FVector Eye = GetActorLocation() + FVector(0.f, 0.f, 100.f);
	if (const APlayerController* Local = GetWorld()->GetFirstPlayerController())
	{
		if (Local->PlayerCameraManager)
		{
			Eye = Local->PlayerCameraManager->GetCameraLocation();
		}
	}
	const float Kept = FMath::Pow(FMath::Clamp(SparkKeptSpeedShare, 0.001f, 1.f), DeltaSeconds);
	TArray<FTransform> Transforms;
	Transforms.Reserve(Sparks.Num());
	FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirSparks), false, this);
	Query.AddIgnoredActor(Striker.Get());
	for (FAedirSpark& Spark : Sparks)
	{
		Spark.Age += DeltaSeconds;
		Spark.Velocity = Spark.Velocity * Kept - FVector(0.f, 0.f, AedirSparkGravity * DeltaSeconds);
		const FVector To = Spark.Location + Spark.Velocity * DeltaSeconds;
		FHitResult Hit;
		// Still glowing, it skips off the ground or the stone it meets, losing most of its speed, and runs on along it.
		if (DeltaSeconds > 0.f && Spark.Bounces < SparkMostBounces && Spark.Age < Spark.Life && GetWorld()->LineTraceSingleByChannel(Hit, Spark.Location, To, ECC_Visibility, Query) && !Hit.bStartPenetrating && !Cast<APawn>(Hit.GetActor()))
		{
			++Spark.Bounces;
			const FVector Face = Hit.ImpactNormal;
			const FVector Off = Spark.Velocity.MirrorByVector(Face);
			const FVector Up = Face * FVector::DotProduct(Off, Face);
			Spark.Velocity = Up * SparkBounceShare + (Off - Up) * FMath::Lerp(SparkBounceShare, 1.f, 0.5f);
			Spark.Location = Hit.ImpactPoint + Face * 0.2f;
		}
		else
		{
			Spark.Location = To;
		}
		const float Left = 1.f - Spark.Age / FMath::Max(Spark.Life, 0.01f);
		if (Left <= 0.f)
		{
			Transforms.Add(FTransform(FQuat::Identity, Spark.Location, FVector::ZeroVector));
			continue;
		}
		// Cooling, it thins and shortens to nothing.
		const float Speed = static_cast<float>(Spark.Velocity.Size());
		const FVector Along = Speed > KINDA_SMALL_NUMBER ? Spark.Velocity / Speed : FVector::UpVector;
		const float Length = FMath::Max(Speed * SparkStreakSeconds, SparkLeastLengthCm) * Left * SizeScale;
		const float Width = SparkWidthCm * FMath::Sqrt(Left) * SizeScale;
		const FVector Middle = Spark.Location - Along * (Length * 0.5f);
		const FQuat Facing = FRotationMatrix::MakeFromXZ(Along, (Eye - Middle).GetSafeNormal()).ToQuat();
		Transforms.Add(FTransform(Facing, Middle, FVector(Length / AedirSparkPlaneCm, Width / AedirSparkPlaneCm, 1.f)));
	}
	// The moved instances alone go to the renderer; marking the render state dirty would build the whole mesh again each frame.
	Streaks->BatchUpdateInstancesTransforms(0, Transforms, true, false, true);
}

void AAedirSparkFlash::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float T = FMath::Clamp(Age / FMath::Max(LightSeconds, 0.01f), 0.f, 1.f);
	Light->SetIntensity(LightCandelas * Bright * FMath::Square(1.f - T));
	const double Start = FPlatformTime::Seconds();
	StepSparks(DeltaSeconds);
	UAedirStrikeMarks::CountWork(GetWorld(), FPlatformTime::Seconds() - Start);
	if (T >= 1.f && Age >= static_cast<float>(SparkLifeMinMax.Y))
	{
		Destroy();
	}
}
