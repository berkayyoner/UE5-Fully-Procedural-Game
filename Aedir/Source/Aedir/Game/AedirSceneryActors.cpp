#include "Game/AedirSceneryActors.h"

#include "Components/AudioComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWindSubsystem.h"
#include "Aedir.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWave.h"

namespace
{
	const TCHAR* const ActorsPlanePath = TEXT("/Engine/BasicShapes/Plane.Plane");
	const TCHAR* const SceneryGlowMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirPrecip.M_AedirPrecip");
	const TCHAR* const SceneryWaterMaterialPath = TEXT("/Game/Aedir/Materials/M_AedirStream.M_AedirStream");
	const TCHAR* const ScenerySmokePath = TEXT("/Game/Effects/NS_WellSmoke.NS_WellSmoke");
	const TCHAR* const SceneryFireSoundPath = TEXT("/Game/Free_Sounds_Pack/wav/Fire_Burning_Loop_2.Fire_Burning_Loop_2");
	const TCHAR* const SceneryWaterSoundPath = TEXT("/Game/Aedir/Sounds/S_Rain_Loop.S_Rain_Loop");
	const TCHAR* const ScenerySprayPath = TEXT("/Game/A_Surface_Footstep/Niagara_FX/ParticleSystems/PSN_WaterHeavy_Surface.PSN_WaterHeavy_Surface");
	// The glow of a flame's tongue, hot white-yellow at full and orange as it dies down; a few tongues crossed around the fire.
	const FLinearColor SceneryFlameColor(0.9f, 0.32f, 0.07f);
	constexpr int32 SceneryTongues = 4;
	constexpr float ActorsPlaneCm = 100.f;
	// Water and fire are heard where they are: full near, fading out over a few tens of metres, never inside the head.
	constexpr float SceneryWaterHeardCm = 600.f;
	constexpr float SceneryWaterFadeCm = 4500.f;
	constexpr float SceneryFireHeardCm = 80.f;
	constexpr float SceneryFireFadeCm = 700.f;
	constexpr float SceneryCampfireCm = 55.f;
	constexpr float SceneryFireMinVolume = 0.04f;
	// A fire's light by full day, as a share of its light by night.
	constexpr float SceneryFireDayShare = 0.1f;
	// A small fire is heard softly and lights its own ring and the faces round it, not the whole camp; its flames are low
	// and narrow, more a bed of embers with tongues rising off it than a bonfire.
	constexpr float SceneryFireVolume = 0.35f;
	constexpr float SceneryFireLightShare = 0.35f;
	constexpr float SceneryTongueHeightShare = 0.55f;
	constexpr float SceneryTongueWidthShare = 0.6f;
	// The near fires tell how the wind blows them twice a second, when asked.
	TAutoConsoleVariable<int32> CVarAedirFireWindLog(TEXT("aedir.FireWindLog"), 0, TEXT("Logs how far the wind leans the flames of the fires near the player and how their light flickers and wanders."));
	constexpr float SceneryFireLogSeconds = 0.5f;
	constexpr float SceneryFireLogReachCm = 3000.f;

	void MakeHeardInPlace(UAudioComponent* Audio, float InnerCm, float FadeCm)
	{
		FSoundAttenuationSettings Settings;
		Settings.bAttenuate = true;
		Settings.bSpatialize = true;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(InnerCm, 0.f, 0.f);
		Settings.FalloffDistance = FadeCm;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		Settings.bAttenuateWithLPF = true;
		Settings.LPFRadiusMin = InnerCm;
		Settings.LPFRadiusMax = InnerCm + FadeCm;
		Settings.NonSpatializedRadiusStart = InnerCm * 0.5f;
		Settings.NonSpatializedRadiusEnd = InnerCm * 0.25f;
		Audio->bOverrideAttenuation = true;
		Audio->AttenuationOverrides = Settings;
		Audio->bAllowSpatialization = true;
	}

	template <typename T>
	T* ActorsLoad(const TCHAR* Path)
	{
		return LoadObject<T>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
}

AAedirFlame::AAedirFlame()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(RootComponent);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetLightColor(FLinearColor(1.f, 0.55f, 0.22f));
	Light->SetAttenuationRadius(1600.f);
	Light->SetSourceRadius(12.f);
	Light->SetCastShadows(true);
	// It still lights the fog round it, but does not cast its shadows through the fog: that is the dearest part of it.
	Light->bCastVolumetricShadow = false;

	Tongues = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Tongues"));
	Tongues->SetupAttachment(RootComponent);
	Tongues->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Tongues->SetCastShadow(false);

	Smoke = CreateDefaultSubobject<UNiagaraComponent>(TEXT("Smoke"));
	Smoke->SetupAttachment(RootComponent);
	Smoke->SetAutoActivate(false);

	Crackle = CreateDefaultSubobject<UAudioComponent>(TEXT("Crackle"));
	Crackle->SetupAttachment(RootComponent);
	Crackle->bAutoActivate = false;
}

void AAedirFlame::Configure(float InFlameHeightCm, float InLightCandelas, bool bInSmoke)
{
	FlameHeightCm = InFlameHeightCm;
	LightCandelas = InLightCandelas;
	bSmoke = bInSmoke;
}

void AAedirFlame::BeginPlay()
{
	Super::BeginPlay();
	Phase = FMath::FRandRange(0.f, 100.f);
	// Each fire flickers, flaps and gutters in its own time.
	FlutterPhase = Phase * 9.f;
	FlapPhase = FMath::FRandRange(0.f, 100.f);
	GutterPhase = FMath::FRandRange(0.f, 100.f);
	Light->SetRelativeLocation(FVector(0.f, 0.f, FlameHeightCm * 0.6f));
	Light->SetAttenuationRadius(FMath::Max(LightLeastReachCm, FlameHeightCm * LightReachPerFlameHeight));
	Light->MaxDrawDistance = LightDrawDistanceCm;
	Light->MaxDistanceFadeRange = LightFadeRangeCm;
	Light->MarkRenderStateDirty();

	if (UStaticMesh* Plane = ActorsLoad<UStaticMesh>(ActorsPlanePath))
	{
		Tongues->SetStaticMesh(Plane);
		if (UMaterialInterface* Glow = ActorsLoad<UMaterialInterface>(SceneryGlowMaterialPath))
		{
			TongueMaterial = UMaterialInstanceDynamic::Create(Glow, this);
			TongueMaterial->SetVectorParameterValue(TEXT("Color"), SceneryFlameColor);
			Tongues->SetMaterial(0, TongueMaterial);
		}
		// Upright cards crossed around the middle, so the fire looks round from every side.
		for (int32 Index = 0; Index < SceneryTongues; ++Index)
		{
			Tongues->AddInstance(FTransform(FRotator(0.f, Index * 180.f / SceneryTongues, 90.f), FVector::ZeroVector, FVector(0.01f)));
		}
	}
	if (bSmoke)
	{
		if (UNiagaraSystem* SmokeSystem = ActorsLoad<UNiagaraSystem>(ScenerySmokePath))
		{
			Smoke->SetAsset(SmokeSystem);
			Smoke->SetRelativeLocation(FVector(0.f, 0.f, FlameHeightCm));
			Smoke->SetRelativeScale3D(FVector(FlameHeightCm / 120.f));
			Smoke->Activate(true);
		}
	}
	if (USoundWave* Sound = ActorsLoad<USoundWave>(SceneryFireSoundPath))
	{
		Sound->bLooping = true;
		Crackle->SetSound(Sound);
		MakeHeardInPlace(Crackle, SceneryFireHeardCm * FMath::Clamp(FlameHeightCm / SceneryCampfireCm, 0.3f, 1.f), SceneryFireFadeCm * FMath::Clamp(FlameHeightCm / SceneryCampfireCm, 0.3f, 1.f));
		Crackle->SetVolumeMultiplier(SceneryFireVolume * FMath::Max(SceneryFireMinVolume, FMath::Cube(FMath::Clamp(FlameHeightCm / SceneryCampfireCm, 0.3f, 1.f))));
		Crackle->Play(FMath::FRandRange(0.f, 5.f));
	}
}

void AAedirFlame::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Phase += DeltaSeconds;
	// The wind now, gusts and all: dead calm (0) to the wildest storm (1), and the level way it blows here.
	const UAedirWindSubsystem* Wind = UAedirWindSubsystem::Find(GetWorld());
	const float Blow = Wind ? Wind->GetGustyShare() : 0.f;
	const FVector WindVelocity = Wind ? Wind->GetWindVelocity() : FVector::ZeroVector;
	const bool bStill = WindVelocity.IsNearlyZero();
	FVector Downwind = GetActorTransform().InverseTransformVectorNoScale(WindVelocity).GetSafeNormal2D();
	if (Downwind.IsNearlyZero())
	{
		Downwind = FVector::ForwardVector;
	}
	const auto InWind = [Blow](const FVector2D& MinMax) { return static_cast<float>(FMath::Lerp(MinMax.X, MinMax.Y, static_cast<double>(Blow))); };
	FlutterPhase += DeltaSeconds * InWind(FlutterRateMinMax);
	FlapPhase += DeltaSeconds * InWind(WindFlapRateMinMax);
	GutterPhase += DeltaSeconds * InWind(GutterRateMinMax);

	// Fire breathes: a slow swell, a quicker flutter, and now and then a leap. The wind quickens and deepens the flutter, and
	// now and then catches the fire so that it gutters: the flames sink and the light dims for a moment.
	const float Swell = 0.5f + 0.5f * FMath::Sin(Phase * 2.1f) * FMath::Sin(Phase * 0.7f + 1.3f);
	const float Flutter = FMath::PerlinNoise1D(FlutterPhase);
	const float Gutter = bStill ? 0.f : InWind(GutterShareMinMax) * FMath::SmoothStep(0.2f, 0.55f, FMath::PerlinNoise1D(GutterPhase));
	const float Flicker = FMath::Clamp(0.75f + 0.18f * Swell + InWind(FlutterShareMinMax) * Flutter - Gutter, static_cast<float>(FlickerMinMax.X), static_cast<float>(FlickerMinMax.Y));
	// By day a fire hardly lights what the sun already does; at dusk and at night it lights all round it.
	const float Glow = FMath::Lerp(1.f, SceneryFireDayShare, AAedirWeatherManager::GetDaylight(GetWorld()));
	const float Candelas = LightCandelas * SceneryFireLightShare * Flicker * Glow;
	Light->SetIntensity(Candelas);
	// By day it is too dim to see against the sun: off, and nothing paid for it.
	const bool bLit = LightCandelas * SceneryFireLightShare * Glow > LightOffBelowCandelas;
	if (Light->IsVisible() != bLit)
	{
		Light->SetVisibility(bLit);
	}
	if (TongueMaterial)
	{
		TongueMaterial->SetScalarParameterValue(TEXT("Strength"), Flicker);
	}

	// The tongues lean downwind, each its own way about the lean, and flap as the wind tugs at them; leaning, they burn lower.
	const float Lean = bStill ? 0.f : FMath::DegreesToRadians(InWind(WindLeanDegreesMinMax));
	const FVector LeanAxis = FVector::CrossProduct(FVector::UpVector, Downwind).GetSafeNormal();
	FVector LeanSum = FVector::ZeroVector;
	for (int32 Index = 0; Index < Tongues->GetInstanceCount(); ++Index)
	{
		const float Own = FMath::PerlinNoise1D(Phase * 6.f + Index * 3.7f);
		const float Flap = InWind(WindFlapShareMinMax) * FMath::PerlinNoise1D(FlapPhase + Index * 5.3f);
		const float TongueLean = Lean * (0.85f + 0.3f * Own + Flap);
		const float Height = FlameHeightCm * SceneryTongueHeightShare * (0.75f + 0.35f * Own + 0.15f * Swell) * (1.f - Gutter) * FMath::Cos(TongueLean);
		const float Width = FlameHeightCm * SceneryTongueWidthShare * (0.45f - 0.08f * Own);
		const FQuat Tilt(LeanAxis, TongueLean);
		const FQuat Turn = FRotator(0.f, Index * 180.f / SceneryTongues + 8.f * FMath::Sin(Phase * 1.3f + Index), 90.f).Quaternion();
		const FVector Middle = Tilt.RotateVector(FVector(0.f, 0.f, Height * 0.5f));
		LeanSum += Middle;
		Tongues->UpdateInstanceTransform(Index, FTransform(Tilt * Turn, Middle, FVector(Width / ActorsPlaneCm, 1.f, Height / ActorsPlaneCm)), false, false, true);
	}

	// The light sits in the middle of the flames and goes where they go: downwind as they lean, and about as they flicker.
	const FVector Rest(0.f, 0.f, FlameHeightCm * 0.6f);
	FVector LightAt = Rest;
	if (!bStill && Tongues->GetInstanceCount() > 0)
	{
		const FVector Leaning = LeanSum / Tongues->GetInstanceCount();
		LightAt = Rest + FVector(Leaning.X, Leaning.Y, 0.f);
		LightAt += InWind(LightWanderCmMinMax) * FVector(FMath::PerlinNoise1D(FlutterPhase * 0.5f + 11.f), FMath::PerlinNoise1D(FlutterPhase * 0.5f + 23.f), 0.5f * FMath::PerlinNoise1D(FlutterPhase * 0.5f + 37.f));
	}
	// A moved light has its shadow drawn again: it is only moved while it is lit.
	if (bLit && !Light->GetRelativeLocation().Equals(LightAt, 0.1))
	{
		Light->SetRelativeLocation(LightAt);
	}

	if (CVarAedirFireWindLog.GetValueOnGameThread() != 0)
	{
		const float Tip = FlameHeightCm * SceneryTongueHeightShare * FMath::Sin(Lean);
		LoggedCandelasMin = LogLeft <= 0.f ? Candelas : FMath::Min(LoggedCandelasMin, Candelas);
		LoggedCandelasMax = LogLeft <= 0.f ? Candelas : FMath::Max(LoggedCandelasMax, Candelas);
		LoggedWanderMaxCm = LogLeft <= 0.f ? 0.f : LoggedWanderMaxCm;
		LoggedWanderMaxCm = FMath::Max(LoggedWanderMaxCm, static_cast<float>(FVector::Dist(LightAt, Rest)));
		LoggedTipMaxCm = LogLeft <= 0.f ? Tip : FMath::Max(LoggedTipMaxCm, Tip);
		if (LogLeft <= 0.f)
		{
			LogLeft = SceneryFireLogSeconds;
		}
		LogLeft -= DeltaSeconds;
		const APlayerController* Viewer = GetWorld()->GetFirstPlayerController();
		const APawn* Body = Viewer ? Viewer->GetPawn() : nullptr;
		if (LogLeft <= 0.f && Body && FVector::Dist(Body->GetActorLocation(), GetActorLocation()) < SceneryFireLogReachCm)
		{
			UE_LOG(LogAedir, Display, TEXT("[FireWind] %s at %s height %.0f: wind %.3f lean %.1f deg tip %.1f cm (max %.1f) gutter %.2f | light %.0f..%.0f cd wander max %.1f cm at %s lit %d"),
				*GetName(), *GetActorLocation().ToCompactString(), FlameHeightCm, Blow, FMath::RadiansToDegrees(Lean), Tip, LoggedTipMaxCm, Gutter,
				LoggedCandelasMin, LoggedCandelasMax, LoggedWanderMaxCm, *LightAt.ToCompactString(), bLit ? 1 : 0);
		}
	}
}

AAedirWaterfall::AAedirWaterfall()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Sheet = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Sheet"));
	Sheet->SetupAttachment(RootComponent);
	Sheet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Sheet->SetCastShadow(false);
	Roar = CreateDefaultSubobject<UAudioComponent>(TEXT("Roar"));
	Roar->SetupAttachment(RootComponent);
	Roar->bAutoActivate = false;
}

void AAedirWaterfall::Configure(const FVector& Top, const FVector& Bottom, float WidthCm)
{
	SetActorLocation(Top);
	Landing = Bottom;
	Width = WidthCm;
	const FVector Fall = Bottom - Top;
	const FVector Down = Fall.GetSafeNormal();
	Across = FVector::CrossProduct(Down, FVector::UpVector).GetSafeNormal();
	if (Across.IsNearlyZero())
	{
		Across = FVector::RightVector;
	}
	if (UStaticMesh* Plane = ActorsLoad<UStaticMesh>(ActorsPlanePath))
	{
		Sheet->SetStaticMesh(Plane);
		if (UMaterialInterface* Water = ActorsLoad<UMaterialInterface>(SceneryWaterMaterialPath))
		{
			Sheet->SetMaterial(0, Water);
		}
		// The sheet runs from the ledge to the pool along its length, as wide as the fall.
		const FVector Normal = FVector::CrossProduct(Across, Down).GetSafeNormal();
		Sheet->SetWorldRotation(FRotationMatrix::MakeFromXZ(Down, Normal).Rotator());
		Sheet->SetWorldLocation((Top + Bottom) * 0.5);
		Sheet->SetWorldScale3D(FVector(Fall.Size() / ActorsPlaneCm, Width / ActorsPlaneCm, 1.f));
	}
	Spray = ActorsLoad<UNiagaraSystem>(ScenerySprayPath);
	if (USoundWave* Sound = ActorsLoad<USoundWave>(SceneryWaterSoundPath))
	{
		Sound->bLooping = true;
		Roar->SetSound(Sound);
		MakeHeardInPlace(Roar, SceneryWaterHeardCm, SceneryWaterFadeCm);
		Roar->SetWorldLocation(Bottom);
		Roar->SetVolumeMultiplier(1.f);
		Roar->Play();
	}
}

void AAedirWaterfall::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	NextSpray -= DeltaSeconds;
	if (NextSpray > 0.f)
	{
		return;
	}
	// Where the water lands it bursts up again and again along the width of the fall.
	NextSpray = FMath::FRandRange(0.08f, 0.2f);
	if (Spray)
	{
		// Each burst borrows a spray from the pool and hands it back when it has played, instead of making a new one.
		const FVector Where = Landing + Across * FMath::FRandRange(-0.45f, 0.45f) * Width;
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, Spray, Where, FRotator::ZeroRotator, FVector(FMath::FRandRange(0.5f, 0.9f)), true, true, ENCPoolMethod::AutoRelease);
	}
}
