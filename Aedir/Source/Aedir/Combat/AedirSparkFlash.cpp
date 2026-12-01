#include "Combat/AedirSparkFlash.h"

#include "Aedir.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

namespace
{
	// The spray of sparks, from the surface effects library.
	constexpr const TCHAR* AedirSparkSystemPath = TEXT("/Game/A_Surface_Footstep/Niagara_FX/ParticleSystems/PSN_Sparks_Surface.PSN_Sparks_Surface");
	// Its parts that are not sparks.
	const TCHAR* const AedirSparkOffEmitters[] = { TEXT("PEN_SparksFlame"), TEXT("PEN_SparksSmoke"), TEXT("PEN_LightEmitter"), TEXT("PEN_Refraction") };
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

void AAedirSparkFlash::Spawn(UWorld* World, const FVector& Point, const FVector& Normal, float Strength)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const float Share = FMath::Clamp(Strength, 0.f, 1.f);
	static TWeakObjectPtr<UNiagaraSystem> Sparks;
	if (!Sparks.IsValid())
	{
		Sparks = LoadObject<UNiagaraSystem>(nullptr, AedirSparkSystemPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		UE_CLOG(!Sparks.IsValid(), LogAedir, Warning, TEXT("[Sparks] %s is missing: steel strikes no sparks"), AedirSparkSystemPath);
	}
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AAedirSparkFlash* Flash = World->SpawnActor<AAedirSparkFlash>(AAedirSparkFlash::StaticClass(), Point + Normal.GetSafeNormal() * 2.f, FRotator::ZeroRotator, Parameters);
	if (!Flash)
	{
		return;
	}
	if (Sparks.IsValid())
	{
		const FRotator Out = FRotationMatrix::MakeFromZ(Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal()).Rotator();
		// Steel struck on steel throws only small sparks: the library effect's flame, smoke, light and heat haze are made for
		// a grinder on a surface and stand in a fireball the size of a head about a blade.
		if (UNiagaraComponent* Spray = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Sparks.Get(), Point, Out, FVector(FMath::Lerp(static_cast<float>(Flash->SparkScaleMinMax.X), static_cast<float>(Flash->SparkScaleMinMax.Y), Share)), true, false))
		{
			for (const TCHAR* Emitter : AedirSparkOffEmitters)
			{
				Spray->SetEmitterEnable(FName(Emitter), false);
			}
			Spray->Activate(true);
		}
	}
	Flash->Bright = FMath::Lerp(0.35f, 1.f, Share);
	Flash->Light->SetAttenuationRadius(Flash->LightRadiusCm);
	Flash->Light->SetIntensity(Flash->LightCandelas * Flash->Bright);
}

void AAedirSparkFlash::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float T = FMath::Clamp(Age / FMath::Max(LightSeconds, 0.01f), 0.f, 1.f);
	Light->SetIntensity(LightCandelas * Bright * FMath::Square(1.f - T));
	if (T >= 1.f)
	{
		Destroy();
	}
}
