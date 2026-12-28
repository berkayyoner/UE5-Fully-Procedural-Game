#include "Weather/AedirPrecipitationSubsystem.h"

#include "Aedir.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/DirectionalLight.h"
#include "Components/LightComponent.h"
#include "GameFramework/Pawn.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Canvas.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Creature/AedirCreature.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "MaterialShared.h"
#include "Misc/Paths.h"
#include "RHIShaderPlatform.h"
#include "TextureResource.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSettings.h"
#include "Weather/AedirWeatherSubsystem.h"

CSV_DEFINE_CATEGORY(AedirRain, true);

namespace
{
	TAutoConsoleVariable<int32> CVarAedirRainMarksDump(TEXT("aedir.RainMarksDump"), 0, TEXT("Write the drawn marks of the first drops of rain to Saved/RainMarks.png as they are wiped (1)."));
	TAutoConsoleVariable<int32> CVarAedirRainOldOnset(TEXT("aedir.RainOldOnset"), 0, TEXT("Measuring only."));
	TAutoConsoleVariable<int32> CVarAedirRainFar(TEXT("aedir.RainFar"), 1, TEXT("Draw the far rain, the sheets of streaks and mist past the near drops (1), or not (0)."));
	TAutoConsoleVariable<int32> CVarAedirRainFarLog(TEXT("aedir.RainFarLog"), 0, TEXT("Log the far rain's strength, mist, lean and roof fade twice a second (1)."));
	TAutoConsoleVariable<int32> CVarAedirRainRoofTest(TEXT("aedir.RainRoofTest"), 0, TEXT("Dev: put a roof slab 4 m over the player (1), take it away (0), to see the rain stop under it."));
	const TCHAR* const PrecipFarMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirRainFar.M_AedirRainFar");
	const TCHAR* const PrecipCylinderPath = TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
	const TCHAR* const PrecipCubePath = TEXT("/Engine/BasicShapes/Cube.Cube");
	const TCHAR* const PrecipMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirPrecip.M_AedirPrecip");
	const TCHAR* const PrecipPlanePath = TEXT("/Engine/BasicShapes/Plane.Plane");
	constexpr int32 PrecipRainCount = 2600;
	constexpr int32 PrecipSnowCount = 2200;
	constexpr float PrecipHalfBoxCm = 750.f;
	constexpr float PrecipTopCm = 550.f;
	constexpr float PrecipBottomCm = 300.f;
	constexpr float PrecipRainSpeed = 1100.f;
	constexpr float PrecipSnowSpeed = 130.f;
	constexpr float PrecipRainSideways = 40.f;
	constexpr float PrecipSnowSideways = 60.f;
	constexpr float PrecipWindCmPerShare = 500.f;
	constexpr float PrecipFadeSpeed = 1.2f;
	constexpr float PrecipRoofSeconds = 0.5f;
	constexpr float PrecipRoofLookCm = 3000.f;
	constexpr float PrecipPlaneCm = 100.f;
	const FVector2f PrecipRainSize(30.f, 0.45f);
	const FVector2f PrecipSnowSize(2.6f, 2.6f);
	const FLinearColor PrecipRainColor(0.55f, 0.6f, 0.68f);
	const FLinearColor PrecipSnowColor(0.85f, 0.88f, 0.92f);
	constexpr float PrecipRainStrength = 0.3f;
	constexpr int32 PrecipSplashCount = 260;
	constexpr float PrecipSplashPerSecond = 1400.f;
	constexpr float PrecipSplashLife = 0.16f;
	constexpr float PrecipSplashRadiusCm = 1300.f;
	constexpr float PrecipSplashSizeCm = 3.f;
	constexpr float PrecipSplashStrength = 0.3f;
	const FLinearColor PrecipSplashColor(0.7f, 0.74f, 0.8f);
	constexpr float PrecipSnowStrength = 0.9f;
	// Droplets thrown up where a drop lands: how many, how fast out and up (cm/s), how big, and within what distance of the
	// eye they are thrown at all.
	constexpr int32 PrecipDropletsMin = 2;
	constexpr int32 PrecipDropletsMax = 3;
	constexpr float PrecipDropletOutMin = 25.f;
	constexpr float PrecipDropletOutMax = 70.f;
	constexpr float PrecipDropletUpMin = 70.f;
	constexpr float PrecipDropletUpMax = 140.f;
	constexpr float PrecipDropletGravity = 980.f;
	constexpr float PrecipDropletSizeCm = 0.35f;
	constexpr float PrecipDropletRadiusCm = 600.f;
	constexpr float PrecipDropletStrength = 0.6f;
	const TCHAR* const PrecipMarkMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirRainMarks.M_AedirRainMarks");
	// The marks' texture: how many of its pixels cover how much ground before it repeats. The decal reaches half of that.
	constexpr int32 PrecipMarkPixels = 4096;
	constexpr float PrecipMarkTileCm = 2000.f;
	constexpr float PrecipMarkDepthCm = 1500.f;
	constexpr double PrecipMarkShowAfterSeconds = 1.0;
	// Bodies kept clear of the marks, the nearest of them (as many as the material takes), this far out from their middle.
	constexpr int32 PrecipMarkBodies = 6;
	constexpr float PrecipMarkBodyReachCm = 110.f;
	// Shapes of a mark: this many to a side of their sheet, this many pixels each.
	constexpr int32 PrecipMarkShapeSide = 4;
	constexpr int32 PrecipMarkShapePixels = 32;
	// The marks waiting are drawn into their texture together this often (seconds), not each frame one by one: drawn every
	// frame, thousands a second, they cost the first moments of every rain a tenth of the frame rate.
	constexpr float PrecipMarkDrawSeconds = 0.05f;
	// The far rain is drawn for this long at no strength when it is made, so all it needs to be drawn is ready before the
	// first rain; after that, with no rain, it is moved out of sight rather than hidden and shown again.
	constexpr float PrecipFarWarmSeconds = 1.f;
	constexpr double PrecipFarParkCm = 1.0e6;
}

// Dev: aedir.RainFarSet <Property> <Value> sets one of the rain's tunables on the running game by its name, as text the editor
// would take for it (e.g. "FarSheetsCm (X=1200,Y=2200,Z=3800,W=6500)"), to compare looks without building again.
static FAutoConsoleCommandWithWorldAndArgs GAedirRainFarSet(TEXT("aedir.RainFarSet"), TEXT("Dev: set a rain tunable on the precipitation subsystem: aedir.RainFarSet <Property> <Value>."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UAedirPrecipitationSubsystem* Precip = World ? World->GetSubsystem<UAedirPrecipitationSubsystem>() : nullptr;
		FProperty* Property = Args.Num() >= 2 && Precip ? UAedirPrecipitationSubsystem::StaticClass()->FindPropertyByName(FName(*Args[0])) : nullptr;
		if (!Property || !Property->HasAnyPropertyFlags(CPF_Edit))
		{
			UE_LOG(LogAedir, Warning, TEXT("[RainFar] no such tunable: %s"), Args.Num() > 0 ? *Args[0] : TEXT(""));
			return;
		}
		const FString Value = FString::Join(TArrayView<const FString>(Args.GetData() + 1, Args.Num() - 1), TEXT(" "));
		Property->ImportText_Direct(*Value, Property->ContainerPtrToValuePtr<void>(Precip), Precip, PPF_None);
		FString Now;
		Property->ExportTextItem_Direct(Now, Property->ContainerPtrToValuePtr<void>(Precip), nullptr, Precip, PPF_None);
		UE_LOG(LogAedir, Display, TEXT("[RainFar] %s = %s"), *Args[0], *Now);
	}));

TStatId UAedirPrecipitationSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirPrecipitationSubsystem, STATGROUP_Tickables);
}

bool UAedirPrecipitationSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

void UAedirPrecipitationSubsystem::EnsureMeshes()
{
	if (Holder || bFailed)
	{
		return;
	}

	UWorld* World = GetWorld();
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, PrecipPlanePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, PrecipMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Plane || !Base)
	{
		bFailed = true;
		UE_LOG(LogAedir, Warning, TEXT("Rain and snow have nothing to draw with: %s"), PrecipMaterialPath);
		return;
	}

	Holder = World->SpawnActor<AActor>();
	Holder->SetRootComponent(NewObject<USceneComponent>(Holder));
	Holder->GetRootComponent()->RegisterComponent();
	const auto Make = [&](TObjectPtr<UInstancedStaticMeshComponent>& Mesh, TObjectPtr<UMaterialInstanceDynamic>& Material, FFall& Fall, int32 Count, const FLinearColor& Color)
	{
		Material = UMaterialInstanceDynamic::Create(Base, this);
		Material->SetVectorParameterValue(TEXT("Color"), Color);
		Material->SetScalarParameterValue(TEXT("Strength"), 0.f);
		Mesh = NewObject<UInstancedStaticMeshComponent>(Holder);
		Mesh->SetStaticMesh(Plane);
		Mesh->SetMaterial(0, Material);
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->SetAbsolute(true, true, true);
		Mesh->SetupAttachment(Holder->GetRootComponent());
		// Shown from the start with every drop at no size, never hidden: shown again when the rain began, each set of drops
		// was made anew for drawing in that frame.
		Mesh->RegisterComponent();
		Fall.Positions.SetNumZeroed(Count);
		Fall.Velocities.SetNumZeroed(Count);
		Fall.Transforms.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.f)), Count);
		Mesh->AddInstances(Fall.Transforms, false, true);
	};
	Make(RainMesh, RainMaterial, Rain, PrecipRainCount, PrecipRainColor);
	Make(SnowMesh, SnowMaterial, Snow, PrecipSnowCount, PrecipSnowColor);
	FFall SplashFall;
	Make(SplashMesh, SplashMaterial, SplashFall, PrecipSplashCount, PrecipSplashColor);
	SplashPlaces.SetNumZeroed(PrecipSplashCount);
	SplashAges.Init(PrecipSplashLife, PrecipSplashCount);
	SplashTransforms = MoveTemp(SplashFall.Transforms);
	Make(DropletMesh, DropletMaterial, Droplets, PrecipSplashCount * PrecipDropletsMax, PrecipSplashColor);
	DropletFloor.Init(BIG_NUMBER, PrecipSplashCount * PrecipDropletsMax);
}

void UAedirPrecipitationSubsystem::LaunchDroplets(const FVector& Where)
{
	const int32 Count = Random.RandRange(PrecipDropletsMin, PrecipDropletsMax);
	for (int32 One = 0; One < Count; ++One)
	{
		const int32 Index = NextDroplet;
		NextDroplet = (NextDroplet + 1) % Droplets.Positions.Num();
		const FVector Out = FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f).Vector() * Random.FRandRange(PrecipDropletOutMin, PrecipDropletOutMax);
		Droplets.Positions[Index] = Where;
		Droplets.Velocities[Index] = Out + FVector(0.f, 0.f, Random.FRandRange(PrecipDropletUpMin, PrecipDropletUpMax));
		DropletFloor[Index] = static_cast<float>(Where.Z);
	}
}

void UAedirPrecipitationSubsystem::StepDroplets(float DeltaTime, const FVector& Eye)
{
	bool bAny = false;
	for (int32 Index = 0; Index < Droplets.Positions.Num(); ++Index)
	{
		FVector& Where = Droplets.Positions[Index];
		FVector& Velocity = Droplets.Velocities[Index];
		if (DropletFloor[Index] >= BIG_NUMBER)
		{
			Droplets.Transforms[Index].SetScale3D(FVector(0.f));
			continue;
		}
		Velocity.Z -= PrecipDropletGravity * DeltaTime;
		Where += Velocity * DeltaTime;
		// Back on the ground it is gone.
		if (Where.Z < DropletFloor[Index] && Velocity.Z < 0.f)
		{
			DropletFloor[Index] = BIG_NUMBER;
			Droplets.Transforms[Index].SetScale3D(FVector(0.f));
			continue;
		}
		bAny = true;
		const FVector ToEye = (Eye - Where).GetSafeNormal();
		const FVector Along = Velocity.GetSafeNormal();
		// Stretched a little along the way it flies, as a quick drop looks.
		const float Length = PrecipDropletSizeCm * (1.f + FMath::Min(static_cast<float>(Velocity.Size()) / 300.f, 1.5f));
		Droplets.Transforms[Index] = FTransform(FRotationMatrix::MakeFromXZ(Along.IsNearlyZero() ? FVector::UpVector : Along, ToEye).ToQuat(), Where, FVector(Length / PrecipPlaneCm, PrecipDropletSizeCm / PrecipPlaneCm, 1.f));
	}
	if (const bool bShow = CVarAedirRainOldOnset.GetValueOnGameThread() == 0 || bAny; DropletMesh->IsVisible() != bShow)
	{
		DropletMesh->SetVisibility(bShow);
	}
	if (bAny || Droplets.Active > 0)
	{
		DropletMesh->BatchUpdateInstancesTransforms(0, Droplets.Transforms, true, CVarAedirRainOldOnset.GetValueOnGameThread() != 0, true);
		DropletMaterial->SetScalarParameterValue(TEXT("Strength"), PrecipDropletStrength);
	}
	Droplets.Active = bAny ? 1 : 0;
}

void UAedirPrecipitationSubsystem::Spawn(FFall& Fall, int32 Index, const FVector& Center, bool bAnyHeight, const FVector& Wind, float FallSpeed, float Sideways)
{
	const float Height = bAnyHeight ? Random.FRandRange(-PrecipBottomCm, PrecipTopCm) : PrecipTopCm;
	Fall.Positions[Index] = Center + FVector(Random.FRandRange(-PrecipHalfBoxCm, PrecipHalfBoxCm), Random.FRandRange(-PrecipHalfBoxCm, PrecipHalfBoxCm), Height);
	Fall.Velocities[Index] = Wind + FVector(Random.FRandRange(-Sideways, Sideways), Random.FRandRange(-Sideways, Sideways), -FallSpeed * Random.FRandRange(0.85f, 1.15f));
}

void UAedirPrecipitationSubsystem::Step(FFall& Fall, UInstancedStaticMeshComponent* Mesh, UMaterialInstanceDynamic* Material, float Wanted, float DeltaTime, const FVector& Eye, const FVector& Wind, float FallSpeed, float Sideways, const FVector2f& Size, bool bAlongFall)
{
	Fall.Fade = FMath::FInterpConstantTo(Fall.Fade, bUnderRoof ? 0.f : Wanted, DeltaTime, PrecipFadeSpeed);
	const int32 Count = FMath::RoundToInt(Fall.Positions.Num() * FMath::Clamp(Fall.Fade, 0.f, 1.f));
	if (const bool bShow = CVarAedirRainOldOnset.GetValueOnGameThread() == 0 || Count > 0; Mesh->IsVisible() != bShow)
	{
		Mesh->SetVisibility(bShow);
	}
	if (Count == 0 && Fall.Active == 0)
	{
		return;
	}

	// Newly needed drops start anywhere in the box, so that a change of weather does not arrive as one sheet from above.
	for (int32 Index = Fall.Active; Index < Count; ++Index)
	{
		Spawn(Fall, Index, Eye, true, Wind, FallSpeed, Sideways);
	}
	for (int32 Index = Count; Index < Fall.Active; ++Index)
	{
		Fall.Transforms[Index].SetScale3D(FVector(0.f));
	}
	const int32 Touched = FMath::Max(Count, Fall.Active);
	Fall.Active = Count;

	for (int32 Index = 0; Index < Count; ++Index)
	{
		FVector& Where = Fall.Positions[Index];
		Where += Fall.Velocities[Index] * DeltaTime;
		// A drop the eye has moved away from comes in again on the far side of the box, at the height it fell to, so the
		// box goes with the eye (the free camera too, with time all but stopped) without an edge or an emptied middle.
		const FVector Off = Where - Eye;
		if (FMath::Abs(Off.X) > PrecipHalfBoxCm)
		{
			Where.X -= FMath::Sign(Off.X) * 2.f * PrecipHalfBoxCm;
		}
		if (FMath::Abs(Off.Y) > PrecipHalfBoxCm)
		{
			Where.Y -= FMath::Sign(Off.Y) * 2.f * PrecipHalfBoxCm;
		}
		if (Off.Z > PrecipTopCm)
		{
			Where.Z -= PrecipTopCm + PrecipBottomCm;
		}
		else if (Off.Z < -PrecipBottomCm)
		{
			// Fallen out under the eye: a new drop from the top, if the eye has not just dropped past it (then it wraps).
			if (Off.Z + PrecipBottomCm >= Fall.Velocities[Index].Z * DeltaTime - 1.f)
			{
				Spawn(Fall, Index, Eye, false, Wind, FallSpeed, Sideways);
			}
			else
			{
				Where.Z += PrecipTopCm + PrecipBottomCm;
			}
		}
		const FVector ToEye = (Eye - Where).GetSafeNormal();
		const FVector Along = bAlongFall ? Fall.Velocities[Index].GetSafeNormal() : FVector::UpVector;
		Fall.Transforms[Index] = FTransform(FRotationMatrix::MakeFromXZ(Along, ToEye).ToQuat(), Where, FVector(Size.X / PrecipPlaneCm, Size.Y / PrecipPlaneCm, 1.f));
	}
	if (Touched > 0)
	{
		Mesh->BatchUpdateInstancesTransforms(0, TArrayView<const FTransform>(Fall.Transforms.GetData(), Touched), true, CVarAedirRainOldOnset.GetValueOnGameThread() != 0, true);
	}
}

void UAedirPrecipitationSubsystem::StepSplashes(float DeltaTime, const FVector& Eye)
{
	UWorld* World = GetWorld();
	const float Share = bUnderRoof ? 0.f : FMath::Clamp(Rain.Fade, 0.f, 1.f);
	const bool bAny = Share > 0.f || SplashAges.ContainsByPredicate([](float Age) { return Age < PrecipSplashLife; });
	if (const bool bShow = CVarAedirRainOldOnset.GetValueOnGameThread() == 0 || bAny; SplashMesh->IsVisible() != bShow)
	{
		SplashMesh->SetVisibility(bShow);
	}
	if (!bAny)
	{
		// The last splashes gone: their crowns are put away at no size once.
		if (!bSplashesCleared)
		{
			for (FTransform& Splash : SplashTransforms)
			{
				Splash.SetScale3D(FVector(0.f));
			}
			SplashMesh->BatchUpdateInstancesTransforms(0, SplashTransforms, true, CVarAedirRainOldOnset.GetValueOnGameThread() != 0, true);
			bSplashesCleared = true;
		}
		return;
	}
	bSplashesCleared = false;

	// Each new splash finds the ground under a random spot near the eye, so it lands on slopes, rocks and roofs alike.
	NewMarks.Reset();
	SplashDebt += PrecipSplashPerSecond * Share * DeltaTime;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirPrecipSplash), false);
	if (const APlayerController* Viewer = World->GetFirstPlayerController())
	{
		Params.AddIgnoredActor(Viewer->GetPawn());
	}
	int32 Tries = FMath::Min(FMath::FloorToInt(SplashDebt), PrecipSplashCount / 4);
	SplashDebt -= FMath::FloorToFloat(SplashDebt);
	while (Tries-- > 0)
	{
		// Closer ground gets more splashes, where they can be seen.
		const float Distance = PrecipSplashRadiusCm * FMath::Square(Random.FRand());
		const FVector Spot = Eye + FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f).Vector() * Distance;
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Spot + FVector(0.f, 0.f, 400.f), Spot - FVector(0.f, 0.f, 900.f), ECC_Visibility, Params))
		{
			SplashPlaces[NextSplash] = Hit.ImpactPoint + FVector(0.f, 0.f, 0.5f);
			SplashAges[NextSplash] = 0.f;
			NextSplash = (NextSplash + 1) % PrecipSplashCount;
			if (Hit.ImpactNormal.Z > 0.5 && !Cast<AAedirCreature>(Hit.GetActor()))
			{
				NewMarks.Add(FVector2D(Hit.ImpactPoint));
			}
			// Close by, where it can be seen, the drop also breaks into a few that hop up and fall back.
			if (Distance < PrecipDropletRadiusCm)
			{
				LaunchDroplets(Hit.ImpactPoint + FVector(0.f, 0.f, 1.f));
			}
		}
	}

	for (int32 Index = 0; Index < PrecipSplashCount; ++Index)
	{
		float& Age = SplashAges[Index];
		if (Age >= PrecipSplashLife)
		{
			SplashTransforms[Index].SetScale3D(FVector(0.f));
			continue;
		}
		Age += DeltaTime;
		// A crown that jumps up, widens and sinks away.
		const float T = FMath::Clamp(Age / PrecipSplashLife, 0.f, 1.f);
		const float Width = PrecipSplashSizeCm * (0.35f + T) / PrecipPlaneCm;
		const float Height = PrecipSplashSizeCm * 0.6f * FMath::Sin(T * PI) / PrecipPlaneCm;
		const FVector Where = SplashPlaces[Index] + FVector(0.f, 0.f, Height * PrecipPlaneCm * 0.5f);
		const FVector ToEye = (Eye - Where).GetSafeNormal2D();
		SplashTransforms[Index] = FTransform(FRotationMatrix::MakeFromXZ(FVector::UpVector, ToEye.IsNearlyZero() ? FVector::ForwardVector : ToEye).ToQuat(), Where, FVector(FMath::Max(Height, 0.01f), Width, 1.f));
	}
	SplashMesh->BatchUpdateInstancesTransforms(0, SplashTransforms, true, CVarAedirRainOldOnset.GetValueOnGameThread() != 0, true);
	SplashMaterial->SetScalarParameterValue(TEXT("Strength"), PrecipSplashStrength);
}

void UAedirPrecipitationSubsystem::MakeMarks()
{
	bMarksMade = true;
	MarksMadeTime = GetWorld()->GetTimeSeconds();
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, PrecipMarkMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Base || !Holder)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Rain] no material for the marks of the first drops: %s"), PrecipMarkMaterialPath);
		return;
	}
	MarkTarget = NewObject<UTextureRenderTarget2D>(this);
	MarkTarget->RenderTargetFormat = RTF_R8;
	MarkTarget->ClearColor = FLinearColor::Black;
	MarkTarget->AddressX = TA_Wrap;
	MarkTarget->AddressY = TA_Wrap;
	MarkTarget->InitAutoFormat(PrecipMarkPixels, PrecipMarkPixels);
	MarkTarget->UpdateResourceImmediate(true);

	// Each shape a drop's splat on the ground: a round middle with an uneven edge, and a few specks thrown off it.
	constexpr int32 Side = PrecipMarkShapeSide * PrecipMarkShapePixels;
	MarkShapes = UTexture2D::CreateTransient(Side, Side, PF_B8G8R8A8);
	MarkShapes->SRGB = false;
	TArray<FColor> Pixels;
	Pixels.Init(FColor(255, 255, 255, 0), Side * Side);
	FRandomStream Shape(7);
	for (int32 Which = 0; Which < PrecipMarkShapeSide * PrecipMarkShapeSide; ++Which)
	{
		const float Turn = Shape.FRandRange(0.f, 2.f * PI);
		const float Waves[3] = { Shape.FRandRange(0.02f, 0.1f), Shape.FRandRange(0.02f, 0.08f), Shape.FRandRange(0.01f, 0.06f) };
		FVector Specks[4];
		for (FVector& Speck : Specks)
		{
			const FVector2D Way = FVector2D(1.0, 0.0).GetRotated(Shape.FRandRange(0.f, 360.f)) * Shape.FRandRange(0.72f, 0.88f);
			Speck = FVector(Way, Shape.FRandRange(0.f, 0.1f));
		}
		for (int32 Y = 0; Y < PrecipMarkShapePixels; ++Y)
		{
			for (int32 X = 0; X < PrecipMarkShapePixels; ++X)
			{
				const FVector2D At((X + 0.5) / PrecipMarkShapePixels * 2.0 - 1.0, (Y + 0.5) / PrecipMarkShapePixels * 2.0 - 1.0);
				const float Round = static_cast<float>(FMath::Atan2(At.Y, At.X)) + Turn;
				const float Edge = 0.62f + Waves[0] * FMath::Sin(Round * 3.f) + Waves[1] * FMath::Sin(Round * 5.f + 1.3f) + Waves[2] * FMath::Sin(Round * 9.f + 0.4f);
				float In = FMath::Clamp((Edge - static_cast<float>(At.Size())) * 10.f, 0.f, 1.f);
				for (const FVector& Speck : Specks)
				{
					In = FMath::Max(In, FMath::Clamp(static_cast<float>(Speck.Z - FVector2D::Distance(At, FVector2D(Speck))) * 14.f, 0.f, 1.f));
				}
				const int32 Column = (Which % PrecipMarkShapeSide) * PrecipMarkShapePixels + X;
				const int32 Row = (Which / PrecipMarkShapeSide) * PrecipMarkShapePixels + Y;
				Pixels[Row * Side + Column].A = static_cast<uint8>(FMath::RoundToInt(In * 255.f));
			}
		}
	}
	FTexture2DMipMap& Mip = MarkShapes->GetPlatformData()->Mips[0];
	FMemory::Memcpy(Mip.BulkData.Lock(LOCK_READ_WRITE), Pixels.GetData(), Pixels.Num() * sizeof(FColor));
	Mip.BulkData.Unlock();
	MarkShapes->UpdateResource();

	MarkMaterial = UMaterialInstanceDynamic::Create(Base, this);
	MarkMaterial->SetTextureParameterValue(TEXT("Marks"), MarkTarget);
	MarkMaterial->SetScalarParameterValue(TEXT("TileCm"), PrecipMarkTileCm);
	MarkMaterial->SetScalarParameterValue(TEXT("ReachCm"), PrecipMarkTileCm * 0.48f);
	MarkMaterial->SetScalarParameterValue(TEXT("Strength"), 0.f);
	MarkDecal = NewObject<UDecalComponent>(Holder);
	MarkDecal->SetAbsolute(true, true, true);
	MarkDecal->SetupAttachment(Holder->GetRootComponent());
	MarkDecal->SetDecalMaterial(MarkMaterial);
	MarkDecal->SortOrder = -21;
	MarkDecal->DecalSize = FVector(PrecipMarkDepthCm, PrecipMarkTileCm * 0.5f, PrecipMarkTileCm * 0.5f);
	MarkDecal->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
	MarkDecal->SetVisibility(false);
	MarkDecal->RegisterComponent();
}

void UAedirPrecipitationSubsystem::StepMarks(const FVector& Eye, float Wetness, bool bRaining, float DeltaTime)
{
	if (!bMarksMade)
	{
		MakeMarks();
	}
	if (!MarkDecal || !MarkTarget || !MarkShapes)
	{
		return;
	}
	// Kept drawn at no strength while there are no marks, as the wet decals are, and only once its shaders are ready: shown
	// when the first drops fell, everything round was drawn dark for a moment while they were made.
	const UMaterial* Own = MarkMaterial->GetMaterial();
	const FMaterialResource* Resource = Own ? Own->GetMaterialResource(GMaxRHIShaderPlatform) : nullptr;
	const bool bReady = Resource && Resource->IsCompilationFinished() && GetWorld()->GetTimeSeconds() - MarksMadeTime > PrecipMarkShowAfterSeconds;
	MarkDecal->SetWorldLocation(Eye);
	if (MarkDecal->IsVisible() != bReady)
	{
		MarkDecal->SetVisibility(bReady);
	}
	const UAedirWeatherSettings* Settings = GetDefault<UAedirWeatherSettings>();
	const float Left = 1.f - FMath::SmoothStep(Settings->RainMarksFadeFrom, FMath::Max(Settings->RainMarksGoneAt, Settings->RainMarksFadeFrom + 0.01f), Wetness);
	// Wet all over, or dry again with the rain long over: nothing of the marks is left.
	if (Left <= 0.f || (!bRaining && Wetness <= 0.01f))
	{
		if (bMarksDrawn)
		{
			if (CVarAedirRainMarksDump.GetValueOnGameThread() != 0)
			{
				UKismetRenderingLibrary::ExportRenderTarget(this, MarkTarget, FPaths::ProjectSavedDir(), TEXT("RainMarks.png"));
			}
			UKismetRenderingLibrary::ClearRenderTarget2D(this, MarkTarget, FLinearColor::Black);
			WaitingMarks.Reset();
			MarkMaterial->SetScalarParameterValue(TEXT("Strength"), 0.f);
			UE_LOG(LogAedir, Log, TEXT("[Rain] the marks of the first drops are gone, %d laid, the ground %.2f wet"), MarksLaid, Wetness);
			bMarksDrawn = false;
			MarksLaid = 0;
		}
		return;
	}
	if (!bRaining && !bMarksDrawn)
	{
		return;
	}
	if (bRaining && !bUnderRoof && Rain.Fade > 0.f)
	{
		constexpr float Reach = PrecipMarkTileCm * 0.5f;
		MarkDebt += Settings->RainMarksPerSquareMetre * PI * FMath::Square(Reach * 0.01f) * FMath::Clamp(Rain.Fade, 0.f, 1.f) * FMath::Min(DeltaTime, 0.25f);
		for (; MarkDebt >= 1.f; MarkDebt -= 1.f)
		{
			NewMarks.Add(FVector2D(Eye) + FVector2D(1.0, 0.0).GetRotated(Random.FRandRange(0.f, 360.f)) * (Reach * FMath::Sqrt(Random.FRand())));
		}
	}
	if (bRaining && !NewMarks.IsEmpty() && !bUnderRoof)
	{
		UE_CLOG(!bMarksDrawn, LogAedir, Log, TEXT("[Rain] the first drops mark the ground, %.2f wet"), Wetness);
		bMarksDrawn = true;
		WaitingMarks.Append(NewMarks);
	}
	MarkDrawTimer += DeltaTime;
	if (!WaitingMarks.IsEmpty() && (MarkDrawTimer >= PrecipMarkDrawSeconds || CVarAedirRainOldOnset.GetValueOnGameThread() != 0))
	{
		MarkDrawTimer = 0.f;
		CSV_SCOPED_TIMING_STAT(AedirRain, MarkDraw);
		CSV_CUSTOM_STAT(AedirRain, MarksDrawn, WaitingMarks.Num(), ECsvCustomStatOp::Set);
		// All waiting marks as one list of triangles, two to a mark, laid over what is drawn already.
		const double PixelsPerCm = PrecipMarkPixels / PrecipMarkTileCm;
		const double ShapeUv = 1.0 / PrecipMarkShapeSide;
		FCanvasTriangleItem Marks(FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector, MarkShapes->GetResource());
		Marks.BlendMode = SE_BLEND_Translucent;
		Marks.TriangleList.Reserve(WaitingMarks.Num() * 2);
		for (const FVector2D& Landed : WaitingMarks)
		{
			const double Half = 0.5 * FMath::Lerp(Settings->RainMarkMinCm, FMath::Max(Settings->RainMarkMinCm, Settings->RainMarkMaxCm), FMath::Square(Random.FRand())) * PixelsPerCm;
			const FVector2D At(FMath::Wrap(Landed.X, 0.0, static_cast<double>(PrecipMarkTileCm)) * PixelsPerCm, FMath::Wrap(Landed.Y, 0.0, static_cast<double>(PrecipMarkTileCm)) * PixelsPerCm);
			const int32 Shape = Random.RandRange(0, PrecipMarkShapeSide * PrecipMarkShapeSide - 1);
			const FVector2D Uv(static_cast<double>(Shape % PrecipMarkShapeSide) * ShapeUv, static_cast<double>(Shape / PrecipMarkShapeSide) * ShapeUv);
			const FVector2D Corners[4] = { At + FVector2D(-Half, -Half), At + FVector2D(Half, -Half), At + FVector2D(Half, Half), At + FVector2D(-Half, Half) };
			const FVector2D Uvs[4] = { Uv, Uv + FVector2D(ShapeUv, 0.0), Uv + FVector2D(ShapeUv), Uv + FVector2D(0.0, ShapeUv) };
			for (const int32 Third : { 1, 3 })
			{
				FCanvasUVTri& Tri = Marks.TriangleList.AddDefaulted_GetRef();
				Tri.V0_Pos = Corners[0];
				Tri.V0_UV = Uvs[0];
				Tri.V0_Color = FLinearColor::White;
				Tri.V1_Pos = Corners[Third == 1 ? 1 : 2];
				Tri.V1_UV = Uvs[Third == 1 ? 1 : 2];
				Tri.V1_Color = FLinearColor::White;
				Tri.V2_Pos = Corners[Third == 1 ? 2 : 3];
				Tri.V2_UV = Uvs[Third == 1 ? 2 : 3];
				Tri.V2_Color = FLinearColor::White;
			}
		}
		const TArray<FVector2D> Old = WaitingMarks;
		MarksLaid += WaitingMarks.Num();
		WaitingMarks.Reset();
		UCanvas* Canvas = nullptr;
		FVector2D Size;
		FDrawToRenderTargetContext Context;
		UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, MarkTarget, Canvas, Size, Context);
		if (Canvas && CVarAedirRainOldOnset.GetValueOnGameThread() != 0)
		{
			for (const FVector2D& Landed : Old)
			{
				const double Wide = FMath::Lerp(Settings->RainMarkMinCm, FMath::Max(Settings->RainMarkMinCm, Settings->RainMarkMaxCm), FMath::Square(Random.FRand())) * PixelsPerCm;
				const FVector2D At(FMath::Wrap(Landed.X, 0.0, static_cast<double>(PrecipMarkTileCm)) * PixelsPerCm, FMath::Wrap(Landed.Y, 0.0, static_cast<double>(PrecipMarkTileCm)) * PixelsPerCm);
				const int32 Shape = Random.RandRange(0, PrecipMarkShapeSide * PrecipMarkShapeSide - 1);
				Canvas->K2_DrawTexture(MarkShapes, At - FVector2D(Wide * 0.5), FVector2D(Wide), FVector2D(static_cast<double>(Shape % PrecipMarkShapeSide) * ShapeUv, static_cast<double>(Shape / PrecipMarkShapeSide) * ShapeUv), FVector2D(ShapeUv), FLinearColor::White, BLEND_Translucent);
			}
		}
		else if (Canvas && Canvas->Canvas)
		{
			Canvas->Canvas->DrawItem(Marks);
		}
		UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
	}
	NewMarks.Reset();
	if (bMarksDrawn)
	{
		TArray<FVector, TInlineAllocator<16>> Feet;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			const FVector From = It->GetActorLocation() - Eye;
			if (From.SizeSquared() < FMath::Square(PrecipMarkTileCm * 0.6))
			{
				Feet.Add(From - FVector(0.0, 0.0, It->GetSimpleCollisionHalfHeight()));
			}
		}
		Feet.Sort([](const FVector& A, const FVector& B) { return A.SizeSquared() < B.SizeSquared(); });
		static const FName BodyNames[PrecipMarkBodies] = { TEXT("Body0"), TEXT("Body1"), TEXT("Body2"), TEXT("Body3"), TEXT("Body4"), TEXT("Body5") };
		for (int32 Index = 0; Index < PrecipMarkBodies; ++Index)
		{
			MarkMaterial->SetVectorParameterValue(BodyNames[Index], Feet.IsValidIndex(Index) ? FLinearColor(Feet[Index].X, Feet[Index].Y, Feet[Index].Z, PrecipMarkBodyReachCm) : FLinearColor(0.f, 0.f, 0.f, 0.f));
		}
		MarkMaterial->SetScalarParameterValue(TEXT("Strength"), bUnderRoof ? 0.f : Left * Settings->RainMarkStrength);
	}
}

void UAedirPrecipitationSubsystem::EnsureFar()
{
	if (bFarTried || !Holder)
	{
		return;
	}
	bFarTried = true;
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, PrecipCylinderPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, PrecipFarMaterialPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Cylinder || !Base)
	{
		UE_LOG(LogAedir, Warning, TEXT("[RainFar] nothing to draw the far rain with: %s"), PrecipFarMaterialPath);
		return;
	}
	const FBox Box = Cylinder->GetBoundingBox();
	FarMeshHalf = Box.GetExtent();
	FarMeshMiddle = Box.GetCenter();
	FarMaterial = UMaterialInstanceDynamic::Create(Base, this);
	FarMaterial->SetScalarParameterValue(TEXT("Streak"), 0.f);
	FarMaterial->SetScalarParameterValue(TEXT("Mist"), 0.f);
	FarMesh = NewObject<UStaticMeshComponent>(Holder);
	FarMesh->SetStaticMesh(Cylinder);
	FarMesh->SetMaterial(0, FarMaterial);
	FarMesh->SetMobility(EComponentMobility::Movable);
	FarMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FarMesh->SetCastShadow(false);
	FarMesh->SetAbsolute(true, true, true);
	FarMesh->bReceivesDecals = false;
	FarMesh->SetAffectDistanceFieldLighting(false);
	FarMesh->bAffectDynamicIndirectLighting = false;
	// Drawn before every other see-through thing: it all lies past the near drops, which are drawn over it.
	FarMesh->SetTranslucentSortPriority(-10);
	FarMesh->SetupAttachment(Holder->GetRootComponent());
	FarMesh->RegisterComponent();
	FarMadeTime = GetWorld()->GetTimeSeconds();
}

void UAedirPrecipitationSubsystem::StepFar(float DeltaTime, const FVector& Eye, float WantedRain, const FVector& Wind)
{
	UWorld* World = GetWorld();
	// The roof slab for looking at the rain under a roof, put over the player where it stands now.
	const bool bRoofTest = CVarAedirRainRoofTest.GetValueOnGameThread() != 0;
	if (bRoofTest && !RoofTest)
	{
		const APlayerController* Viewer = World->GetFirstPlayerController();
		const APawn* Pawn = Viewer ? Viewer->GetPawn() : nullptr;
		if (UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, PrecipCubePath, nullptr, LOAD_NoWarn | LOAD_Quiet); Cube && Pawn)
		{
			AStaticMeshActor* Slab = World->SpawnActor<AStaticMeshActor>(Pawn->GetActorLocation() + FVector(0.f, 0.f, 400.f), FRotator::ZeroRotator);
			Slab->SetMobility(EComponentMobility::Movable);
			Slab->GetStaticMeshComponent()->SetStaticMesh(Cube);
			Slab->SetActorScale3D(FVector(12.f, 12.f, 0.3f));
			RoofTest = Slab;
			RoofTimer = 0.f;
			UE_LOG(LogAedir, Display, TEXT("[RainFar] roof slab over %s"), *Pawn->GetActorLocation().ToCompactString());
		}
	}
	else if (!bRoofTest && RoofTest)
	{
		RoofTest->Destroy();
		RoofTest = nullptr;
		RoofTimer = 0.f;
	}

	EnsureFar();
	if (!FarMesh)
	{
		return;
	}
	// Comes and goes with the rain, slower than the near drops so the far sheets do not snap on at a storm's start; under a
	// roof it goes as fast as they do.
	const bool bOn = CVarAedirRainFar.GetValueOnGameThread() != 0;
	FarRain = FMath::FInterpConstantTo(FarRain, bOn ? WantedRain : 0.f, DeltaTime, FarFadePerSecond);
	FarOpen = FMath::FInterpConstantTo(FarOpen, bUnderRoof ? 0.f : 1.f, DeltaTime, FarRoofFadePerSecond);
	const float Shown = FarRain * FarOpen;
	const float Streak = FarStreakStrength * FMath::SmoothStep(static_cast<float>(FarStreakRainMinMax.X), static_cast<float>(FMath::Max(FarStreakRainMinMax.Y, FarStreakRainMinMax.X + 0.01)), FarRain) * FarOpen;
	const float Mist = FarMistStrength * Shown;
	// The lean follows the wind the near drops are blown by, eased the same at any frame rate.
	const FVector2D WantedLean = FVector2D(Wind) / PrecipRainSpeed;
	FarLean += (WantedLean - FarLean) * (1.f - FMath::Exp(-DeltaTime / FarLeanSeconds));

	const bool bWarming = World->GetTimeSeconds() - FarMadeTime < PrecipFarWarmSeconds;
	const bool bVisible = Streak > 0.001f || Mist > 0.001f || bWarming;
	if (CVarAedirRainFarLog.GetValueOnGameThread() != 0 && World->GetTimeSeconds() - FarLogTime >= 0.5)
	{
		FarLogTime = World->GetTimeSeconds();
		UE_LOG(LogAedir, Display, TEXT("[RainFar] t %.2f dt %.4f rain %.3f far %.3f open %.3f streak %.3f mist %.3f lean %.3f %.3f roof %d shown %d"),
			FarLogTime, DeltaTime, WantedRain, FarRain, FarOpen, Streak, Mist, static_cast<float>(FarLean.X), static_cast<float>(FarLean.Y), bUnderRoof ? 1 : 0, bVisible ? 1 : 0);
	}
	if (const bool bShow = CVarAedirRainOldOnset.GetValueOnGameThread() == 0 || bVisible; FarMesh->IsVisible() != bShow)
	{
		FarMesh->SetVisibility(bShow);
	}
	if (!bVisible)
	{
		// No far rain: moved far below the eye, out of every view, kept ready rather than hidden.
		if (!bFarParked)
		{
			FarMesh->SetWorldLocation(Eye - FVector(0.0, 0.0, PrecipFarParkCm));
			FarMaterial->SetScalarParameterValue(TEXT("Streak"), 0.f);
			FarMaterial->SetScalarParameterValue(TEXT("Mist"), 0.f);
			bFarParked = true;
		}
		return;
	}
	bFarParked = false;
	const FVector Scale(FarInnerCm / FMath::Max(FarMeshHalf.X, 1.0), FarInnerCm / FMath::Max(FarMeshHalf.Y, 1.0), FarHalfHeightCm / FMath::Max(FarMeshHalf.Z, 1.0));
	FarMesh->SetWorldLocationAndRotation(Eye - FarMeshMiddle * Scale, FRotator::ZeroRotator);
	FarMesh->SetWorldScale3D(Scale);
	FarMaterial->SetScalarParameterValue(TEXT("Streak"), Streak);
	FarMaterial->SetScalarParameterValue(TEXT("Mist"), Mist);
	FarMaterial->SetScalarParameterValue(TEXT("Density"), FMath::Lerp(static_cast<float>(FarDensityMinMax.X), static_cast<float>(FarDensityMinMax.Y), FMath::Clamp(FarRain, 0.f, 1.f)));
	FarMaterial->SetVectorParameterValue(TEXT("LeanCm"), FLinearColor(static_cast<float>(FarLean.X), static_cast<float>(FarLean.Y), 0.f));
	FarMaterial->SetVectorParameterValue(TEXT("Sheets"), FLinearColor(static_cast<float>(FarSheetsCm.X), static_cast<float>(FarSheetsCm.Y), static_cast<float>(FarSheetsCm.Z), static_cast<float>(FarSheetsCm.W)));
	FarMaterial->SetVectorParameterValue(TEXT("SheetGain"), FLinearColor(static_cast<float>(FarSheetGain.X), static_cast<float>(FarSheetGain.Y), static_cast<float>(FarSheetGain.Z), static_cast<float>(FarSheetGain.W)));
	FarMaterial->SetScalarParameterValue(TEXT("FadeCm"), FarFadeCm);
	FarMaterial->SetScalarParameterValue(TEXT("Columns"), FMath::RoundToFloat(FarColumns));
	FarMaterial->SetScalarParameterValue(TEXT("StreakCm"), FarStreakCm);
	FarMaterial->SetScalarParameterValue(TEXT("StreakLenCm"), FarStreakCycleCm);
	FarMaterial->SetScalarParameterValue(TEXT("Duty"), FarStreakDuty);
	FarMaterial->SetScalarParameterValue(TEXT("FallCm"), PrecipRainSpeed);
	FarMaterial->SetScalarParameterValue(TEXT("MistDensity"), FarMistPerCm);
	FarMaterial->SetScalarParameterValue(TEXT("MistFarCm"), FarMistReachCm);
	FarMaterial->SetScalarParameterValue(TEXT("InnerCm"), FarInnerCm);
	// The sun's or moon's light as it falls now (the weather and the hour set it; a flash of lightning brightens it), spread
	// over the drops as on a matte surface.
	if (!FarSun.IsValid())
	{
		for (TActorIterator<ADirectionalLight> It(World); It; ++It)
		{
			FarSun = *It;
			break;
		}
	}
	const ULightComponent* SunLight = FarSun.IsValid() ? FarSun->GetLightComponent() : nullptr;
	const FLinearColor Sun = SunLight && SunLight->IsVisible() ? SunLight->GetColoredLightBrightness() * (FarSunShare / PI) : FLinearColor::Black;
	FarMaterial->SetVectorParameterValue(TEXT("Sun"), Sun);
	FarMaterial->SetScalarParameterValue(TEXT("SkyShare"), FarSkyShare);
	FarMaterial->SetVectorParameterValue(TEXT("StreakColor"), FarStreakColor);
	FarMaterial->SetVectorParameterValue(TEXT("MistColor"), FarMistColor);
}

void UAedirPrecipitationSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || DeltaTime <= 0.f)
	{
		return;
	}
	const UAedirWeatherSubsystem* Weather = World->GetSubsystem<UAedirWeatherSubsystem>();
	const AAedirWeatherManager* Manager = Weather ? Weather->GetManager() : nullptr;
	const APlayerController* Viewer = World->GetFirstPlayerController();
	if (!Manager || !Viewer || !Viewer->PlayerCameraManager)
	{
		return;
	}
	const float WantedRain = FMath::Clamp(Manager->GetRainIntensity(), 0.f, 1.f);
	const float WantedSnow = FMath::Clamp(Manager->GetSnowIntensity(), 0.f, 1.f);
	// The rain and snow are made ready from the start, not on the first frame it rains: made then, their loading and first
	// drawing would stall that frame and the view would flicker as the rain begins.
	EnsureMeshes();
	if (!Holder)
	{
		return;
	}

	const FVector Eye = Viewer->PlayerCameraManager->GetCameraLocation();
	RoofTimer -= DeltaTime;
	if (RoofTimer <= 0.f)
	{
		RoofTimer = PrecipRoofSeconds;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirPrecipRoof), false, Viewer->GetPawn());
		bUnderRoof = World->LineTraceTestByChannel(Eye, Eye + FVector(0.f, 0.f, PrecipRoofLookCm), ECC_Visibility, Params);
	}

	CSV_SCOPED_TIMING_STAT(AedirRain, Tick);
	CSV_CUSTOM_STAT(AedirRain, Rain, WantedRain, ECsvCustomStatOp::Set);
	CSV_CUSTOM_STAT(AedirRain, Wetness, Manager->GetGroundWetness(), ECsvCustomStatOp::Set);
	CSV_CUSTOM_STAT(AedirRain, Drops, Rain.Active, ECsvCustomStatOp::Set);
	const FVector Wind = FRotator(0.f, AAedirWeatherManager::WeatherWindYawDegrees, 0.f).Vector() * (Manager->GetWindShare() * PrecipWindCmPerShare);
	Step(Rain, RainMesh, RainMaterial, WantedRain, DeltaTime, Eye, Wind, PrecipRainSpeed, PrecipRainSideways, PrecipRainSize, true);
	Step(Snow, SnowMesh, SnowMaterial, WantedSnow, DeltaTime, Eye, Wind * 0.6f, PrecipSnowSpeed, PrecipSnowSideways, PrecipSnowSize, false);
	StepSplashes(DeltaTime, Eye);
	StepDroplets(DeltaTime, Eye);
	StepMarks(Eye, Manager->GetGroundWetness(), WantedRain > 0.f, DeltaTime);
	StepFar(DeltaTime, Eye, WantedRain, Wind);
	RainMaterial->SetScalarParameterValue(TEXT("Strength"), PrecipRainStrength);
	SnowMaterial->SetScalarParameterValue(TEXT("Strength"), PrecipSnowStrength);
}
