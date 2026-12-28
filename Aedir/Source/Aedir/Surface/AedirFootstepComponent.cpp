#include "Surface/AedirFootstepComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "Game/AedirWorldDirector.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "TimerManager.h"
#include "Wounds/AedirBloodSubsystem.h"

#include "Settings/AedirSettingsSubsystem.h"
#include "Animation/AedirGaitComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/DecalComponent.h"
#include "Surface/AedirFootprintSubsystem.h"
#include "Aedir.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Misc/PackageName.h"
#include "Weather/AedirWeatherManager.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/World.h"
#include "Graphics/AedirFoliageSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Math/RotationMatrix.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Surface/AedirPhysicalMaterial.h"
#include "Surface/AedirSurfaceSubsystem.h"

static TAutoConsoleVariable<int32> CVarAedirWhitePrints(TEXT("aedir.WhitePrints"), 0, TEXT("1: footprints are drawn white and full, to see where they lie."));

namespace
{
	constexpr float AedirStepCarryShare = 0.78f;
	constexpr float AedirStepDirtStrength = 0.5f;
	// How deep a print is projected: just the ground's own unevenness, so it does not climb plants and stones beside it.
	constexpr float AedirStepPrintDepthCm = 4.f;
	constexpr float AedirStepHalfWidthCm = 6.f;
	constexpr float AedirStepHalfLengthCm = 14.f;
	constexpr float AedirStepHeelBehindAnkleCm = 6.f;
	constexpr float AedirStepToesPastBallCm = 7.f;
	constexpr float AedirStepPrintLeadSeconds = 0.012f;
	constexpr float AedirStepRunSpeed = 380.f;
	constexpr float AedirStepSnowShare = 0.3f;
	constexpr float AedirStepSoundShare = 0.35f;
	constexpr float AedirStepGrassRadiusCm = 18.f;
	constexpr float AedirFootGroundOffsetCm = 10.f;
	constexpr float AedirSurfaceQueryInterval = 0.1f;
	constexpr float AedirPlantLiftHigh = 0.15f;
	constexpr float AedirPlantLiftLow = 0.05f;
	constexpr float AedirLandingVolumeMultiplier = 2.f;
	constexpr float AedirWetnessDepositRadiusCm = 25.f;
	constexpr float AedirWetnessDepositFraction = 0.8f;
	constexpr float AedirFootWetnessCarryFactor = 0.65f;
	constexpr float AedirFootWetnessThreshold = 0.1f;
	constexpr float AedirSurfaceWetFootThreshold = 0.3f;
	constexpr float AedirSnowWetnessFactor = 0.6f;
	constexpr float AedirWetSoundThreshold = 0.4f;
	constexpr float AedirDecalWetSurfaceThreshold = 0.2f;
	constexpr float AedirDecalFootWetThreshold = 0.15f;
	constexpr float AedirDecalLifeSpanSeconds = 20.f;
	constexpr float AedirFootstepStrengthDivisor = 200.f;
	constexpr float AedirFootstepSpeedDivisor = 600.f;
}

UAedirFootstepComponent::UAedirFootstepComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UAedirFootstepComponent::BeginPlay()
{
	Super::BeginPlay();

	CreatureOwner = Cast<AAedirCreature>(GetOwner());
	if (GetNetMode() != NM_DedicatedServer)
	{
		// What FindStepSound, FindStepEffect and the footprint read: for each ground and gait the first numbered cue that
		// exists. Found once for all bodies, then each body asks for them (the ones already in memory cost nothing).
		static const TArray<FSoftObjectPath> StepAssets = []()
		{
			TArray<FSoftObjectPath> Paths;
			static const TCHAR* const Families[] = { TEXT("Dirt/Footstep_Dirt_Boots"), TEXT("Leaves/Footstep_FootstepLeaves_Boots"), TEXT("Concrete/Footstep_Concrete_Boots"),
				TEXT("Wood/Footstep_Wood_Boots"), TEXT("Gravel/Footstep_Gravel_Boots"), TEXT("Sand/Footstep_Sand_Boots"), TEXT("Metal/Footstep_Metal_Boots"),
				TEXT("Snow/Footstep_Snow"), TEXT("Slush/Footstep_Slush_Boots") };
			static const TCHAR* const Gaits[] = { TEXT("Walk"), TEXT("Run"), TEXT("Land") };
			for (const TCHAR* Family : Families)
			{
				const FString Base = FPaths::GetCleanFilename(Family);
				for (const TCHAR* Gait : Gaits)
				{
					for (int32 Takes = 1; Takes <= 8; ++Takes)
					{
						const FString Name = FString::Printf(TEXT("%s_%s_%d_Cue"), *Base, Gait, Takes);
						const FString Package = FString::Printf(TEXT("/Game/Essential_Foosteps_SK/CUE/%s/%s"), *FPaths::GetPath(Family), *Name);
						if (FPackageName::DoesPackageExist(Package))
						{
							Paths.Add(FSoftObjectPath(Package + TEXT(".") + Name));
							break;
						}
					}
				}
			}
			for (const TCHAR* Effect : { TEXT("PSN_WaterHeavy_Surface"), TEXT("PSN_WaterLight_Surface") })
			{
				Paths.Add(FSoftObjectPath(FString::Printf(TEXT("/Game/A_Surface_Footstep/Niagara_FX/ParticleSystems/%s.%s"), Effect, Effect)));
			}
			Paths.Add(FSoftObjectPath(TEXT("/Game/Aedir/Materials/M_Footprint.M_Footprint")));
			return Paths;
		}();
		StepPreload = UAssetManager::GetStreamableManager().RequestAsyncLoad(StepAssets);
	}
}

void UAedirFootstepComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!CreatureOwner)
	{
		return;
	}

	SurfaceQueryTimer += DeltaTime;
	if (SurfaceQueryTimer >= AedirSurfaceQueryInterval)
	{
		SurfaceQueryTimer = 0.f;
		UpdateSurfaceQuery();
	}

	const UAedirGaitComponent* Gait = CreatureOwner->Gait.Get();
	const UCharacterMovementComponent* Movement = CreatureOwner->GetCharacterMovement();
	if (!Gait || !Movement)
	{
		return;
	}

	const bool bLanded = bWasFalling && Movement->IsMovingOnGround();
	bWasFalling = Movement->IsFalling();

	const FAedirGaitState& GaitState = Gait->GetGaitState();
	const float Lift[2] = { GaitState.LeftFootLift, GaitState.RightFootLift };

	if (!GaitState.bProceduralActive)
	{
		PreviousLift[0] = Lift[0];
		PreviousLift[1] = Lift[1];
		return;
	}

	const FVector FootWorld[2] = { GaitState.LeftFootWorld, GaitState.RightFootWorld };
	const float Speed2D = Movement->Velocity.Size2D();

	static const IConsoleVariable* PrintLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	const USkeletalMeshComponent* PrintBody = CreatureOwner->GetMesh();
	for (int32 FootIndex = 0; FootIndex < 2; ++FootIndex)
	{
		// For the hit log: a moment after a print, how far the middle of the sole has come to rest from it.
		if (PrintLog && PrintLog->GetInt() != 0 && PrintBody && LastPrintTime[FootIndex] > 0.0 && GetWorld()->GetTimeSeconds() - LastPrintTime[FootIndex] > 0.2)
		{
			LastPrintTime[FootIndex] = -1.0;
			const FVector Ankle = PrintBody->GetBoneLocation(FootIndex == 0 ? TEXT("foot_l") : TEXT("foot_r"));
			const FVector Ball = PrintBody->GetBoneLocation(FootIndex == 0 ? TEXT("ball_l") : TEXT("ball_r"));
			const FVector Way = FVector(Ball - Ankle).GetSafeNormal2D();
			const FVector Sole = ((Ankle - Way * AedirStepHeelBehindAnkleCm) + (Ball + Way * AedirStepToesPastBallCm)) * 0.5;
			const FVector Off = Sole - LastPrintAt[FootIndex];
			UE_LOG(LogAedir, Log, TEXT("[Print] %s %s foot rests %.1f cm along, %.1f across from its print, lifted %.2f"), *CreatureOwner->GetName(), FootIndex == 0 ? TEXT("left") : TEXT("right"),
				FVector::DotProduct(Off, Way), FVector::DotProduct(Off, FVector::CrossProduct(FVector::UpVector, Way)), Lift[FootIndex]);
		}
		// A foot that has been up comes down once, however slowly it settles.
		if (Lift[FootIndex] > AedirPlantLiftHigh)
		{
			bFootRaised[FootIndex] = true;
		}
		const bool bPlanted = bLanded || (bFootRaised[FootIndex] && Lift[FootIndex] <= AedirPlantLiftLow);
		if (bPlanted)
		{
			bFootRaised[FootIndex] = false;
		}
		if (bPlanted)
		{
			bStepIsLanding = bLanded;
			ProcessFootPlant(FootIndex, FootWorld[FootIndex], Speed2D, bLanded ? AedirLandingVolumeMultiplier : 1.f);
		}

		PreviousLift[FootIndex] = Lift[FootIndex];
	}
}

float UAedirFootstepComponent::GetSurfaceSlipperiness() const
{
	return CachedSlipperiness;
}

float UAedirFootstepComponent::GetSurfaceSpeedMultiplier() const
{
	return CachedSpeedMultiplier;
}

void UAedirFootstepComponent::ProcessFootPlant(int32 FootIndex, const FVector& FootWorld, float Speed2D, float VolumeMultiplier)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector GroundPoint = FootWorld - FVector(0.f, 0.f, AedirFootGroundOffsetCm);

	FHitResult Hit;
	const bool bHit = UAedirSurfaceSubsystem::QuerySurface(World, GroundPoint, CreatureOwner, Hit);
	const FVector Point = bHit ? Hit.ImpactPoint : GroundPoint;
	const FVector Normal = bHit ? Hit.ImpactNormal : FVector::UpVector;
	const UAedirPhysicalMaterial* Material = bHit ? UAedirSurfaceSubsystem::GetAedirMaterial(Hit) : nullptr;

	UAedirSurfaceSubsystem* Subsystem = GetSurfaceSubsystem();
	const bool bAllowsWetness = !Material || Material->bAllowsWetness;

	const float CellWetness = Subsystem ? Subsystem->GetWetness(Point) : 0.f;
	const float Snow = Subsystem ? Subsystem->GetSnow(Point) : 0.f;
	const float SurfaceWetness = bAllowsWetness ? FMath::Max(CellWetness, Snow * AedirSnowWetnessFactor) : 0.f;

	float& Foot = FootWetness[FootIndex];
	if (Subsystem && bAllowsWetness)
	{
		if (SurfaceWetness > AedirSurfaceWetFootThreshold)
		{
			Foot = FMath::Max(Foot, SurfaceWetness);
		}
		else if (Foot > AedirFootWetnessThreshold)
		{
			const float DryRate = Material ? Material->WetnessDryRatePerSecond : DefaultWetnessDryRatePerSecond;
			Subsystem->AddWetnessInRadius(Point, AedirWetnessDepositRadiusCm, Foot * AedirWetnessDepositFraction, DryRate);
			Foot *= AedirFootWetnessCarryFactor;
		}
	}

	const float Strength = CreatureOwner->Stats ? CreatureOwner->Stats->Strength : 0.f;
	const float Volume = FMath::Clamp(0.25f + Speed2D / AedirFootstepSpeedDivisor, 0.2f, 1.3f) * (1.f + Strength / AedirFootstepStrengthDivisor) * VolumeMultiplier;

	OnFootstep.Broadcast(Point, Material, Volume);

	if (World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	StepGround = bHit ? Hit.GetComponent() : nullptr;
	LeaveStepMarks(FootIndex, Point, Normal, Speed2D, Volume, SurfaceWetness, bHit ? Hit.PhysMaterial.Get() : nullptr);

	if (!Material)
	{
		return;
	}

	const bool bWetFootstep = SurfaceWetness > AedirWetSoundThreshold;
	const bool bLeaveDecal = SurfaceWetness > AedirDecalWetSurfaceThreshold || Foot > AedirDecalFootWetThreshold;
	PlayFootEffects(Material, Point, Normal, Speed2D, Volume, bWetFootstep, bLeaveDecal);
}

void UAedirFootstepComponent::LeaveStepMarks(int32 FootIndex, const FVector& Point, const FVector& Normal, float Speed2D, float Volume, float SurfaceWetness, const UPhysicalMaterial* Physical)
{
	UWorld* World = GetWorld();
	const int32 Foot = FMath::Clamp(FootIndex, 0, 1);

	// A foot coming down in water stirs it: rings spread from it and it splashes, more the faster the step. The sole comes
	// out wet.
	float WaterZ = 0.f;
	if (AedirWorldDirector::GetWaterSurface(World, Point, WaterZ))
	{
		WaterOnFoot[Foot] = 1.f;
		const float Pace = FMath::Clamp(Speed2D / AedirStepRunSpeed, 0.f, 1.5f);
		if (UNiagaraSystem* Ripple = FindStepEffect(Pace > 0.7f ? TEXT("PSN_WaterHeavy_Surface") : TEXT("PSN_WaterLight_Surface")))
		{
			UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, Ripple, FVector(Point.X, Point.Y, WaterZ), FRotator::ZeroRotator, FVector(FMath::Lerp(0.3f, 0.55f, FMath::Min(Pace, 1.f))));
		}
	}

	// Stepping in it wets the sole, and each step leaves less of it.
	UAedirBloodSubsystem* Blood = World->GetSubsystem<UAedirBloodSubsystem>();
	// A lone drop or two stepped on leave nothing on the sole; a pool where drops ran together does.
	if (Blood && Blood->CountBloodAt(Point, BloodPoolStepRadiusCm) >= FMath::Max(BloodPoolLeastDrops, 1))
	{
		BloodOnFoot[Foot] = 1.f;
	}
	if (SurfaceWetness > AedirDecalWetSurfaceThreshold)
	{
		WaterOnFoot[Foot] = 1.f;
	}

	// What the sole carries is laid over the dirt by how much of it is left, so a bloody or wet print fades step by step back
	// into a plain one instead of turning plain all at once.
	FLinearColor Color(0.11f, 0.085f, 0.06f);
	float Strength = AedirStepDirtStrength;
	float Roughness = 0.95f;
	const auto LayOver = [&](float& OnFoot, const FLinearColor& Its, float Most, float ItsRoughness)
	{
		if (OnFoot <= KINDA_SMALL_NUMBER)
		{
			return;
		}
		const float Share = FMath::Clamp(OnFoot, 0.f, 1.f);
		const float Showing = FMath::Clamp(Share * BloodFadeShowScale, 0.f, 1.f);
		Color = FMath::Lerp(Color, Its, Showing);
		Strength = FMath::Lerp(Strength, Most, Share);
		Roughness = FMath::Lerp(Roughness, ItsRoughness, Showing);
		OnFoot = OnFoot * AedirStepCarryShare;
		if (OnFoot < BloodFadeGoneShare)
		{
			OnFoot = 0.f;
		}
	};
	LayOver(WaterOnFoot[Foot], FLinearColor(0.02f, 0.02f, 0.022f), 0.6f, 0.12f);
	LayOver(BloodOnFoot[Foot], FLinearColor(0.2f, 0.006f, 0.006f), 0.95f, 0.35f);

	// The print lies under the foot as the body has it: from the heel to past the toes, the way the foot points, its middle
	// found on the ground straight under the middle of the sole.
	const USkeletalMeshComponent* Body = CreatureOwner->GetMesh();
	const FName HeelBone = Foot == 0 ? FName(TEXT("foot_l")) : FName(TEXT("foot_r"));
	const FName BallBone = Foot == 0 ? FName(TEXT("ball_l")) : FName(TEXT("ball_r"));
	FVector SoleMiddle = Point;
	FVector FootWay = CreatureOwner->GetActorForwardVector();
	if (Body && Body->GetBoneIndex(HeelBone) != INDEX_NONE && Body->GetBoneIndex(BallBone) != INDEX_NONE)
	{
		const FVector Ankle = Body->GetBoneLocation(HeelBone);
		const FVector Ball = Body->GetBoneLocation(BallBone);
		const FVector Way = FVector(Ball.X - Ankle.X, Ball.Y - Ankle.Y, 0.0).GetSafeNormal();
		if (!Way.IsNearlyZero())
		{
			FootWay = Way;
			// The heel reaches a little behind the ankle and the toes past the ball: the middle of that is the middle of the sole.
			const float Scale = static_cast<float>(CreatureOwner->GetActorScale3D().Z);
			const FVector Heel = Ankle - Way * (AedirStepHeelBehindAnkleCm * Scale);
			const FVector Toes = Ball + Way * (AedirStepToesPastBallCm * Scale);
			// Running, the foot still slides on a little after it is told down.
			SoleMiddle = FVector((Heel.X + Toes.X) * 0.5, (Heel.Y + Toes.Y) * 0.5, Point.Z) + Way * (Speed2D * AedirStepPrintLeadSeconds);
		}
	}
	FVector PrintPoint = SoleMiddle;
	FVector PrintNormal = Normal;
	FHitResult GroundHit;
	FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(AedirStepPrint), false, CreatureOwner);
	if (World->LineTraceSingleByChannel(GroundHit, SoleMiddle + FVector(0.f, 0.f, 60.f), SoleMiddle - FVector(0.f, 0.f, 120.f), ECC_Visibility, GroundParams))
	{
		PrintPoint = GroundHit.ImpactPoint;
		PrintNormal = GroundHit.ImpactNormal;
	}

	static TWeakObjectPtr<UMaterialInterface> StepMaterial;
	if (!StepMaterial.IsValid())
	{
		StepMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Aedir/Materials/M_Footprint.M_Footprint"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	// How far the sole presses the ground in: soft ground gives, stone and wood do not; snow and mud give more.
	float PrintDepth = FootprintSoftDepth;
	{
		const UAedirPhysicalMaterial* OwnGround = Cast<UAedirPhysicalMaterial>(GroundHit.PhysMaterial.Get() ? GroundHit.PhysMaterial.Get() : Physical);
		const EPhysicalSurface Kind = Physical ? Physical->SurfaceType.GetValue() : SurfaceType_Default;
		const FString Family = Kind != SurfaceType_Default ? FString(Kind == SurfaceType2 ? TEXT("Concrete") : Kind == SurfaceType3 ? TEXT("Wood") : TEXT("Dirt")) : GuessStepFamily(SoleMiddle);
		const bool bHard = Family.Contains(TEXT("Concrete")) || Family.Contains(TEXT("Wood")) || Family.Contains(TEXT("Stone")) || Family.Contains(TEXT("Metal")) || Family.Contains(TEXT("Tile"));
		PrintDepth = OwnGround && OwnGround->FootprintDepth >= 0.f ? OwnGround->FootprintDepth : bHard ? FootprintHardDepth : FootprintSoftDepth;
		const UAedirSurfaceSubsystem* Lay = GetSurfaceSubsystem();
		const float SnowHere = Lay ? Lay->GetSnow(PrintPoint) : 0.f;
		PrintDepth *= 1.f + FootprintSnowDepthBonus * FMath::Clamp(SnowHere, 0.f, 1.f) + FootprintWetDepthBonus * FMath::Clamp(SurfaceWetness, 0.f, 1.f) + (bStepIsLanding ? FootprintLandingDepthBonus : 0.f);
	}
	if (UMaterialInterface* Base = StepMaterial.Get())
	{
		const FVector Forward = FVector::VectorPlaneProject(FootWay, PrintNormal).GetSafeNormal();
		const float Scale = static_cast<float>(CreatureOwner->GetActorScale3D().Z);
		LastPrintAt[Foot] = PrintPoint;
		LastPrintTime[Foot] = World->GetTimeSeconds();
		if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(this, Base, FVector(AedirStepPrintDepthCm, AedirStepHalfWidthCm, AedirStepHalfLengthCm) * Scale, PrintPoint, FRotationMatrix::MakeFromXZ(-PrintNormal, Forward).Rotator(), 0.f))
		{
			Decal->SetFadeScreenSize(0.f);
			UMaterialInstanceDynamic* Print = Decal->CreateDynamicMaterialInstance();
			if (UAedirFootprintSubsystem* Footprints = World->GetSubsystem<UAedirFootprintSubsystem>())
			{
				Footprints->Add(Decal, Print, Strength, FootprintFadeGameDays * AAedirWeatherManager::GetDayRealSeconds(), MaxFootprints, PrintDepth);
			}
			if (Print)
			{
				// For looking at the prints: white and full, seen on any ground.
				static const IConsoleVariable* WhitePrints = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.WhitePrints"));
				const bool bWhite = WhitePrints && WhitePrints->GetInt() != 0;
				Print->SetVectorParameterValue(TEXT("Color"), bWhite ? FLinearColor::White : Color);
				Print->SetScalarParameterValue(TEXT("Strength"), bWhite ? 1.f : Strength);
				Print->SetScalarParameterValue(TEXT("Roughness"), Roughness);
				// The print is drawn as a right foot's; the left foot gets it mirrored.
				Print->SetScalarParameterValue(TEXT("Mirror"), Foot == 0 ? 1.f : 0.f);
				Print->SetScalarParameterValue(TEXT("Depth"), PrintDepth);
			}
		}
	}

	// What the ground sounds like, when the surface has no set of its own: boots on dirt, stone or wood, crunching in snow,
	// sloshing when wet; a walk, a run or a landing.
	const EPhysicalSurface Surface = Physical ? Physical->SurfaceType.GetValue() : SurfaceType_Default;
	const UAedirPhysicalMaterial* Own = Cast<UAedirPhysicalMaterial>(Physical);
	const UAedirSurfaceSubsystem* Ground = GetSurfaceSubsystem();
	const float Snow = Ground ? Ground->GetSnow(Point) : 0.f;
	const bool bSnow = Snow > AedirStepSnowShare;
	const bool bWet = !bSnow && SurfaceWetness > AedirWetSoundThreshold;
	if (!Own || Own->FootstepSound.IsNull())
	{
		static const TCHAR* const Families[] = { TEXT("Dirt/Footstep_Dirt_Boots"), TEXT("Leaves/Footstep_FootstepLeaves_Boots"), TEXT("Concrete/Footstep_Concrete_Boots"), TEXT("Wood/Footstep_Wood_Boots") };
		const FString Family = bSnow ? TEXT("Snow/Footstep_Snow") : bWet ? TEXT("Slush/Footstep_Slush_Boots") : Surface != SurfaceType_Default ? Families[FMath::Clamp(static_cast<int32>(Surface), 0, 3)] : GuessStepFamily(Point);
		const TCHAR* Gait = bStepIsLanding ? TEXT("Land") : Speed2D > AedirStepRunSpeed ? TEXT("Run") : TEXT("Walk");
		if (USoundBase* Sound = FindStepSound(Family, Gait))
		{
			UGameplayStatics::PlaySoundAtLocation(this, Sound, Point, Volume * AedirStepSoundShare * UAedirSettingsSubsystem::GetValues().FootstepVolume, 1.f, 0.f, GetStepAttenuation());
		}
	}

	// The ground the foot came down on gives a little, low about the foot: dust, a spray of snow or of water. Faster steps
	// throw more; a landing most.
	const float Pace = FMath::Clamp(Speed2D / AedirStepRunSpeed, 0.f, 1.f);
	const float Chance = FMath::Lerp(StepEffectWalkChance, StepEffectRunChance, Pace);
	if (bStepIsLanding || FMath::FRand() < Chance)
	{
		const float Blend = FMath::Square(Pace);
		const float Landing = bStepIsLanding ? StepDustLandingShare : 1.f;
		const float Scale = static_cast<float>(CreatureOwner ? CreatureOwner->GetActorScale3D().Z : 1.0);
		FAedirDustLook Look;
		Look.LifeSeconds = FMath::Lerp(StepDustWalk.LifeSeconds, StepDustRun.LifeSeconds, Blend);
		Look.Specks = FMath::Max(1, FMath::RoundToInt(FMath::Lerp(static_cast<float>(StepDustWalk.Specks), static_cast<float>(StepDustRun.Specks), Blend) * Landing));
		Look.StartSizeCm = FMath::Lerp(StepDustWalk.StartSizeCm, StepDustRun.StartSizeCm, Blend) * Scale;
		Look.EndSizeCm = FMath::Lerp(StepDustWalk.EndSizeCm, StepDustRun.EndSizeCm, Blend) * Landing * Scale;
		Look.ThrowSpeed = FMath::Lerp(StepDustWalk.ThrowSpeed, StepDustRun.ThrowSpeed, Blend) * Landing * Scale;
		Look.Drag = FMath::Lerp(StepDustWalk.Drag, StepDustRun.Drag, Blend);
		Look.Opacity = FMath::Lerp(StepDustWalk.Opacity, StepDustRun.Opacity, Blend);
		Look.Color = bSnow ? StepDustSnow : bWet ? StepDustWater : Surface == SurfaceType1 ? StepDustGrass : StepDustDirt;
		AAedirDustPuff::Spawn(World, Point, Normal, 1.f, Look);
	}
}

FString UAedirFootstepComponent::GuessStepFamily(const FVector& Point) const
{
	// Grass underfoot rustles whatever lies beneath it.
	const UAedirFoliageSubsystem* Foliage = GetWorld() ? GetWorld()->GetSubsystem<UAedirFoliageSubsystem>() : nullptr;
	if (Foliage && Foliage->IsGrassAt(Point, AedirStepGrassRadiusCm))
	{
		return TEXT("Leaves/Footstep_FootstepLeaves_Boots");
	}

	// A surface without a type of its own is told by what its material is called.
	const UPrimitiveComponent* Ground = StepGround.Get();
	const UMaterialInterface* Material = Ground ? Ground->GetMaterial(0) : nullptr;
	const FString Name = Material ? Material->GetName() : FString();
	struct FFamilyWord { const TCHAR* Word; const TCHAR* Family; };
	static const FFamilyWord Words[] =
	{
		{ TEXT("Wood"), TEXT("Wood/Footstep_Wood_Boots") }, { TEXT("Plank"), TEXT("Wood/Footstep_Wood_Boots") },
		{ TEXT("Gravel"), TEXT("Gravel/Footstep_Gravel_Boots") }, { TEXT("Sand"), TEXT("Sand/Footstep_Sand_Boots") },
		{ TEXT("Metal"), TEXT("Metal/Footstep_Metal_Boots") }, { TEXT("Grass"), TEXT("Leaves/Footstep_FootstepLeaves_Boots") },
		{ TEXT("Moss"), TEXT("Leaves/Footstep_FootstepLeaves_Boots") }, { TEXT("Leaves"), TEXT("Leaves/Footstep_FootstepLeaves_Boots") },
		{ TEXT("Stone"), TEXT("Concrete/Footstep_Concrete_Boots") }, { TEXT("Rock"), TEXT("Concrete/Footstep_Concrete_Boots") },
		{ TEXT("Cobble"), TEXT("Concrete/Footstep_Concrete_Boots") }, { TEXT("Concrete"), TEXT("Concrete/Footstep_Concrete_Boots") },
		{ TEXT("Tile"), TEXT("Concrete/Footstep_Concrete_Boots") }, { TEXT("Grid"), TEXT("Concrete/Footstep_Concrete_Boots") },
		{ TEXT("Floor"), TEXT("Concrete/Footstep_Concrete_Boots") }, { TEXT("Brick"), TEXT("Concrete/Footstep_Concrete_Boots") },
	};
	for (const FFamilyWord& Entry : Words)
	{
		if (Name.Contains(Entry.Word))
		{
			return Entry.Family;
		}
	}
	return TEXT("Dirt/Footstep_Dirt_Boots");
}

USoundBase* UAedirFootstepComponent::FindStepSound(const FString& Family, const TCHAR* Gait)
{
	// The cues are numbered by how many takes they shuffle, so the first number that exists is the one.
	const FString Key = Family + Gait;
	static TMap<FString, TWeakObjectPtr<USoundBase>> Found;
	if (const TWeakObjectPtr<USoundBase>* Known = Found.Find(Key); Known && Known->IsValid())
	{
		return Known->Get();
	}
	const FString Base = FPaths::GetCleanFilename(Family);
	for (int32 Takes = 1; Takes <= 8; ++Takes)
	{
		const FString Name = FString::Printf(TEXT("%s_%s_%d_Cue"), *Base, Gait, Takes);
		if (USoundBase* Sound = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("/Game/Essential_Foosteps_SK/CUE/%s/%s.%s"), *FPaths::GetPath(Family), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Found.Add(Key, Sound);
			return Sound;
		}
	}
	return nullptr;
}

USoundAttenuation* UAedirFootstepComponent::GetStepAttenuation()
{
	if (!StepAttenuation)
	{
		// Full within two metres, gone past about twenty; muffled as it fades, and always placed where the foot is.
		StepAttenuation = NewObject<USoundAttenuation>(this);
		FSoundAttenuationSettings& Settings = StepAttenuation->Attenuation;
		Settings.bAttenuate = true;
		Settings.bSpatialize = true;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(200.f, 0.f, 0.f);
		Settings.FalloffDistance = 1800.f;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		Settings.bAttenuateWithLPF = true;
		Settings.LPFRadiusMin = 300.f;
		Settings.LPFRadiusMax = 2000.f;
		Settings.NonSpatializedRadiusStart = 40.f;
		Settings.NonSpatializedRadiusEnd = 10.f;
	}
	return StepAttenuation;
}

UNiagaraSystem* UAedirFootstepComponent::FindStepEffect(const TCHAR* Name)
{
	static TMap<FString, TWeakObjectPtr<UNiagaraSystem>> Found;
	if (const TWeakObjectPtr<UNiagaraSystem>* Known = Found.Find(Name); Known && Known->IsValid())
	{
		return Known->Get();
	}
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *FString::Printf(TEXT("/Game/A_Surface_Footstep/Niagara_FX/ParticleSystems/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	Found.Add(Name, System);
	return System;
}

void UAedirFootstepComponent::PlayFootEffects(const UAedirPhysicalMaterial* Material, const FVector& Location, const FVector& Normal, float Speed2D, float Volume, bool bWetFootstep, bool bLeaveDecal)
{
	if (!Material)
	{
		return;
	}

	const bool bUseWetSound = bWetFootstep && !Material->WetFootstepSound.IsNull();
	const FSoftObjectPath& SoundPath = bUseWetSound ? Material->WetFootstepSound.ToSoftObjectPath() : Material->FootstepSound.ToSoftObjectPath();
	if (USoundBase* Sound = Cast<USoundBase>(ResolveAsset(SoundPath)))
	{
		UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, Volume * UAedirSettingsSubsystem::GetValues().FootstepVolume, 1.f, 0.f, GetStepAttenuation());
	}

	if (UNiagaraSystem* ParticleSystem = Cast<UNiagaraSystem>(ResolveAsset(Material->FootstepParticle.ToSoftObjectPath())))
	{
		const FRotator EffectRotation = FRotationMatrix::MakeFromZ(Normal).Rotator();
		if (UNiagaraComponent* Effect = UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, ParticleSystem, Location, EffectRotation, FVector(1.f), true, false))
		{
			Effect->SetFloatParameter(TEXT("Speed"), Speed2D);
			Effect->Activate(true);
		}
	}

	if (bLeaveDecal && CreatureOwner && !Material->FootprintDecalMaterial.IsNull())
	{
		if (UMaterialInterface* DecalMaterial = Cast<UMaterialInterface>(ResolveAsset(Material->FootprintDecalMaterial.ToSoftObjectPath())))
		{
			const FVector Forward = FVector::VectorPlaneProject(CreatureOwner->GetActorForwardVector(), Normal).GetSafeNormal();
			const FRotator DecalRotation = FRotationMatrix::MakeFromXZ(-Normal, Forward).Rotator();
			const float CreatureScale = CreatureOwner->GetActorScale3D().X;

			if (UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(this, DecalMaterial, FVector(8.f, 12.f, 12.f) * CreatureScale, Location, DecalRotation, AedirDecalLifeSpanSeconds))
			{
				Decal->SetFadeScreenSize(0.f);
			}
		}
	}
}

void UAedirFootstepComponent::UpdateSurfaceQuery()
{
	CachedSlipperiness = 0.f;
	CachedSpeedMultiplier = 1.f;

	UWorld* World = GetWorld();
	const UCapsuleComponent* Capsule = CreatureOwner ? CreatureOwner->GetCapsuleComponent() : nullptr;
	if (!World || !Capsule)
	{
		return;
	}

	const FVector FeetLocation = CreatureOwner->GetActorLocation() - FVector(0.f, 0.f, Capsule->GetScaledCapsuleHalfHeight());

	FHitResult Hit;
	if (!UAedirSurfaceSubsystem::QuerySurface(World, FeetLocation, CreatureOwner, Hit))
	{
		return;
	}

	const UAedirPhysicalMaterial* Material = UAedirSurfaceSubsystem::GetAedirMaterial(Hit);
	if (!Material)
	{
		return;
	}

	const UAedirSurfaceSubsystem* Subsystem = GetSurfaceSubsystem();
	const float Wetness = (Subsystem && Material->bAllowsWetness) ? Subsystem->GetWetness(Hit.ImpactPoint) : 0.f;
	const float Snow = Subsystem ? Subsystem->GetSnow(Hit.ImpactPoint) : 0.f;

	CachedSlipperiness = FMath::Clamp(Material->Slipperiness + Wetness * Material->WetSlipperinessBonus + Snow * Material->SnowSlipperinessBonus, 0.f, 1.f);
	CachedSpeedMultiplier = Material->SpeedMultiplier;
}

UAedirSurfaceSubsystem* UAedirFootstepComponent::GetSurfaceSubsystem() const
{
	UWorld* World = GetWorld();
	return World ? World->GetSubsystem<UAedirSurfaceSubsystem>() : nullptr;
}

UObject* UAedirFootstepComponent::ResolveAsset(const FSoftObjectPath& Path)
{
	if (Path.IsNull())
	{
		return nullptr;
	}

	if (const TObjectPtr<UObject>* Cached = LoadedAssets.Find(Path))
	{
		return Cached->Get();
	}

	UObject* Asset = Path.TryLoad();
	LoadedAssets.Add(Path, Asset);
	return Asset;
}
