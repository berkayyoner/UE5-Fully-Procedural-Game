#include "Weather/AedirBreathVapour.h"

#include "Aedir.h"
#include "Animation/AedirGaitComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Weather/AedirWeatherManager.h"
#include "Weather/AedirWeatherSubsystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirBreathLog(TEXT("aedir.BreathLog"), 0,
		TEXT("1: logs the air's temperature and how cold it is for breath each second, every breath let, and one wisp of each breath through its life (how far in front of the lips, how big, how thick)."));
	TAutoConsoleVariable<float> CVarAedirAirTemperature(TEXT("aedir.AirTemperature"), -1000.f,
		TEXT("For measuring: holds the air at this many degrees Celsius; below -100 the weather and the hour decide."));

	const TCHAR* const BreathPlanePath = TEXT("/Engine/BasicShapes/Plane.Plane");
	constexpr float BreathPlaneCm = 100.f;
	constexpr double BreathLogInterval = 1.0;
	// Below this the creature is dead (the gait's motion share) and lets no breath.
	constexpr float BreathAliveShare = 0.5f;
	// The material's per-wisp data: its age (0 to 1), its thickness and a seed for its own torn shape.
	constexpr int32 BreathDataFloats = 3;
	// The share of a wisp's life it takes to come up to its thickness as it leaves.
	constexpr float BreathRiseShare = 0.06f;
	// Points of a wisp's life at which the measuring log writes it down.
	constexpr float BreathLogMarks[] = { 0.05f, 0.15f, 0.3f, 0.5f, 0.75f, 0.95f };
}

AAedirBreathVapour::AAedirBreathVapour()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	SetActorEnableCollision(false);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	WeatherTemperaturesC.Add(EAedirWeather::Sunny, 15.f);
	WeatherTemperaturesC.Add(EAedirWeather::ExtraSunny, 22.f);
	WeatherTemperaturesC.Add(EAedirWeather::Cloudy, 11.f);
	WeatherTemperaturesC.Add(EAedirWeather::Rainy, 8.f);
	WeatherTemperaturesC.Add(EAedirWeather::Stormy, 6.f);
	WeatherTemperaturesC.Add(EAedirWeather::Thunderstorm, 9.f);
	WeatherTemperaturesC.Add(EAedirWeather::Snowy, -4.f);
}

void AAedirBreathVapour::BeginPlay()
{
	Super::BeginPlay();

	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, BreathPlanePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* Material = Cast<UMaterialInterface>(BreathMaterial.TryLoad());
	if (!Plane || !Material)
	{
		UE_LOG(LogAedir, Warning, TEXT("[Breath] the wisp mesh or material is missing"));
		SetActorTickEnabled(false);
		return;
	}
	// The pool: one instanced mesh, every wisp one of its instances, shrunk to nothing while it is not in the air.
	const int32 Count = FMath::Clamp(MaxLiveWisps, 1, 256);
	Pool.SetNum(Count);
	Wisps = NewObject<UInstancedStaticMeshComponent>(this);
	Wisps->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Wisps->SetCastShadow(false);
	Wisps->SetMobility(EComponentMobility::Movable);
	Wisps->SetStaticMesh(Plane);
	Wisps->SetMaterial(0, Material);
	Wisps->SetupAttachment(RootComponent);
	Wisps->SetUsingAbsoluteLocation(true);
	Wisps->SetUsingAbsoluteRotation(true);
	Wisps->SetUsingAbsoluteScale(true);
	Wisps->SetWorldTransform(FTransform::Identity);
	Wisps->NumCustomDataFloats = BreathDataFloats;
	Wisps->SetVisibility(false);
	Wisps->RegisterComponent();
	TArray<FTransform> Start;
	Start.Init(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector), Count);
	Wisps->AddInstances(Start, false, true);
}

float AAedirBreathVapour::GetColdShare() const
{
	const float Span = FMath::Max(VapourBelowC - ThickestAtC, 0.1f);
	return FMath::Clamp((VapourBelowC - AirTemperatureC) / Span, 0.f, 1.f);
}

float AAedirBreathVapour::TargetTemperatureC() const
{
	const float Fixed = CVarAedirAirTemperature.GetValueOnGameThread();
	if (Fixed > -100.f)
	{
		return Fixed;
	}
	const UWorld* World = GetWorld();
	const UAedirWeatherSubsystem* Weather = World ? World->GetSubsystem<UAedirWeatherSubsystem>() : nullptr;
	const AAedirWeatherManager* Manager = Weather ? Weather->GetManager() : nullptr;
	const EAedirWeather Now = Manager ? Manager->GetWeather() : EAedirWeather::Sunny;
	const float* Mean = WeatherTemperaturesC.Find(Now);
	// Warmest in the afternoon, coldest twelve hours later, before dawn.
	const float Hour = AAedirWeatherManager::GetHourOfDay(World);
	return (Mean ? *Mean : 15.f) + DaySwingC * FMath::Cos(2.f * UE_PI * (Hour - WarmestHour) / 24.f);
}

void AAedirBreathVapour::UpdateTemperature(float DeltaSeconds)
{
	const float Target = TargetTemperatureC();
	if (!bTemperatureKnown || CVarAedirAirTemperature.GetValueOnGameThread() > -100.f || TemperatureEaseSeconds <= 0.f)
	{
		AirTemperatureC = Target;
		bTemperatureKnown = true;
	}
	else
	{
		AirTemperatureC = FMath::Lerp(Target, AirTemperatureC, FMath::Exp(-DeltaSeconds / TemperatureEaseSeconds));
	}

	const UWorld* World = GetWorld();
	const UAedirWeatherSubsystem* Weather = World ? World->GetSubsystem<UAedirWeatherSubsystem>() : nullptr;
	const AAedirWeatherManager* Manager = Weather ? Weather->GetManager() : nullptr;
	// The weather's wind is in metres a second.
	WindCmPerSecond = Manager ? Manager->GetWindVector() * 100.f : FVector::ZeroVector;
}

void AAedirBreathVapour::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UWorld* World = GetWorld();
	if (!World || !Wisps)
	{
		return;
	}
	UpdateTemperature(DeltaSeconds);

	FVector Eye = FVector::ZeroVector;
	if (const APlayerController* Viewer = World->GetFirstPlayerController(); Viewer && Viewer->PlayerCameraManager)
	{
		Eye = Viewer->PlayerCameraManager->GetCameraLocation();
	}

	const float ColdShare = GetColdShare();
	const bool bLog = CVarAedirBreathLog.GetValueOnGameThread() != 0;
	if (bLog && World->GetTimeSeconds() >= NextLogTime)
	{
		NextLogTime = World->GetTimeSeconds() + BreathLogInterval;
		int32 Live = 0;
		for (const FWisp& Wisp : Pool)
		{
			Live += Wisp.bLive ? 1 : 0;
		}
		UE_LOG(LogAedir, Display, TEXT("[Breath] air %.1f C, cold %.2f, hour %.1f, wind %.0f cm/s, wisps live %d of %d, breaths let %d, wisps held back %d"),
			AirTemperatureC, ColdShare, AAedirWeatherManager::GetHourOfDay(World), WindCmPerSecond.Size(), Live, Pool.Num(), BreathsLet, WispsHeldBack);
	}

	if (ColdShare > 0.f)
	{
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			Breathe(*It, ColdShare, Eye);
		}
	}
	else if (!LastPhases.IsEmpty())
	{
		LastPhases.Reset();
	}
	StepWisps(DeltaSeconds, Eye);
}

void AAedirBreathVapour::Breathe(AAedirCreature* Creature, float ColdShare, const FVector& Eye)
{
	if (!Creature || !Creature->Gait || !Creature->GetMesh())
	{
		return;
	}
	if (FVector::DistSquared(Creature->GetActorLocation(), Eye) > FMath::Square(CullDistanceCm))
	{
		LastPhases.Remove(Creature);
		return;
	}
	const FAedirGaitState& Gait = Creature->Gait->GetGaitState();
	float& Last = LastPhases.FindOrAdd(Creature, Gait.BreathPhase);
	const float Was = Last;
	Last = Gait.BreathPhase;
	// The out-breath begins when the cycle passes ExhalePhase (it wraps from 1 to 0 once a breath).
	const bool bCrossed = Was <= Gait.BreathPhase ? (Was < ExhalePhase && Gait.BreathPhase >= ExhalePhase) : (Was < ExhalePhase || Gait.BreathPhase >= ExhalePhase);
	if (!bCrossed || Gait.MotionAlpha < BreathAliveShare)
	{
		return;
	}
	const int32 Let = LetBreath(Creature, Gait.BreathExertion, ColdShare);
	UE_CLOG(CVarAedirBreathLog.GetValueOnGameThread() != 0, LogAedir, Display, TEXT("[Breath] %s out-breath through the %s, exertion %.2f cold %.2f: %d wisps"),
		*GetNameSafe(Creature), Gait.BreathExertion >= MouthFromExertion ? TEXT("mouth") : TEXT("nose"), Gait.BreathExertion, ColdShare, Let);
}

bool AAedirBreathVapour::FindOutlet(const AAedirCreature* Creature, bool bMouth, FVector& OutPlace, FVector& OutDirection) const
{
	const USkeletalMeshComponent* Mesh = Creature->GetMesh();
	const FName HeadBone = Creature->Gait ? Creature->Gait->HeadBoneName : NAME_None;
	if (!Mesh || Mesh->GetBoneIndex(HeadBone) == INDEX_NONE)
	{
		return false;
	}
	// The face looks along whichever of the head bone's axes is nearest the body's forward: the head never turns past a
	// right angle from it.
	const FTransform Head = Mesh->GetSocketTransform(HeadBone);
	const FVector Forward = Creature->GetActorForwardVector();
	const FVector Axes[3] = { Head.GetUnitAxis(EAxis::X), Head.GetUnitAxis(EAxis::Y), Head.GetUnitAxis(EAxis::Z) };
	FVector Facing = Forward;
	double Best = -1.0;
	for (const FVector& Axis : Axes)
	{
		const double Dot = FVector::DotProduct(Axis, Forward);
		if (FMath::Abs(Dot) > Best)
		{
			Best = FMath::Abs(Dot);
			Facing = Dot >= 0.0 ? Axis : -Axis;
		}
	}
	// Down from the face's forward, about the head's own side-to-side axis.
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Facing).GetSafeNormal();
	const float Down = bMouth ? MouthDownDegrees : NoseDownDegrees;
	OutDirection = Side.IsNearlyZero() ? Facing : Facing.RotateAngleAxis(Down, Side).GetSafeNormal();

	const USkeletalMeshComponent* Face = Creature->Face;
	const bool bFace = Face && Face->GetSkeletalMeshAsset();
	if (bMouth && bFace && Face->GetBoneIndex(UpperLipBone) != INDEX_NONE && Face->GetBoneIndex(LowerLipBone) != INDEX_NONE)
	{
		OutPlace = (Face->GetSocketLocation(UpperLipBone) + Face->GetSocketLocation(LowerLipBone)) * 0.5;
		return true;
	}
	if (!bMouth && bFace && Face->GetBoneIndex(NoseTipBone) != INDEX_NONE)
	{
		OutPlace = Face->GetSocketLocation(NoseTipBone);
		return true;
	}
	OutPlace = Head.GetLocation() + Facing * HeadMouthOffsetCm.X + FVector(0.f, 0.f, HeadMouthOffsetCm.Y);
	return true;
}

int32 AAedirBreathVapour::LetBreath(AAedirCreature* Creature, float Exertion, float ColdShare)
{
	const float Effort = FMath::Clamp(Exertion, 0.f, 1.f);
	const bool bMouth = Effort >= MouthFromExertion;
	const int32 Want = FMath::Clamp(WispsPerBreath, 1, 12);
	const float Jet = FMath::Lerp(static_cast<float>(JetSecondsMinMax.X), static_cast<float>(JetSecondsMinMax.Y), Effort);
	const float Thick = FMath::Lerp(static_cast<float>(OpacityMinMax.X), static_cast<float>(OpacityMinMax.Y), ColdShare) * FMath::Lerp(1.f, ExertedOpacityScale, Effort);
	int32 Let = 0;
	for (int32 Index = 0; Index < Pool.Num() && Let < Want; ++Index)
	{
		FWisp& Wisp = Pool[Index];
		if (Wisp.bLive)
		{
			continue;
		}
		// One after another over the jet: the first strongest, the last as the breath gives out.
		const float Order = Want > 1 ? static_cast<float>(Let) / static_cast<float>(Want - 1) : 0.f;
		Wisp = FWisp();
		Wisp.From = Creature;
		Wisp.bLive = true;
		Wisp.bMouth = bMouth;
		Wisp.Effort = Effort;
		Wisp.Order = Order;
		Wisp.Age = -Order * Jet;
		Wisp.Life = FMath::Lerp(static_cast<float>(LifeSecondsMinMax.X), static_cast<float>(LifeSecondsMinMax.Y), Effort) * FMath::FRandRange(0.8f, 1.1f);
		Wisp.EndSize = FMath::Lerp(static_cast<float>(EndSizeCmMinMax.X), static_cast<float>(EndSizeCmMinMax.Y), Effort) * FMath::Lerp(0.8f, 1.f, ColdShare)
			* FMath::FRandRange(0.75f, 1.2f) * FMath::Lerp(1.f, 0.8f, Order);
		Wisp.Opacity = Thick * FMath::Lerp(1.f, 0.55f, Order) * FMath::FRandRange(0.8f, 1.15f);
		Wisp.Seed = FMath::FRand();
		Wisp.Wind = WindCmPerSecond * WindDriftShare;
		Wisp.LogStep = Let == 0 && CVarAedirBreathLog.GetValueOnGameThread() != 0 ? 0 : INDEX_NONE;
		++Let;
	}
	WispsHeldBack += Want - Let;
	BreathsLet += Let > 0 ? 1 : 0;
	return Let;
}

void AAedirBreathVapour::StepWisps(float DeltaSeconds, const FVector& Eye)
{
	TArray<FTransform> Now;
	Now.Reserve(Pool.Num());
	bool bAnyLive = false;
	float Data[BreathDataFloats] = { 0.f, 0.f, 0.f };
	const float Slow = FMath::Exp(-Drag * DeltaSeconds);
	for (int32 Index = 0; Index < Pool.Num(); ++Index)
	{
		FWisp& Wisp = Pool[Index];
		const FTransform Hidden(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
		if (!Wisp.bLive)
		{
			Now.Add(Hidden);
			continue;
		}
		Wisp.Age += DeltaSeconds;
		if (Wisp.Age < 0.f)
		{
			Now.Add(Hidden);
			bAnyLive = true;
			continue;
		}
		if (!Wisp.bOut)
		{
			// Let out now, from where the lips or nose are at this moment.
			AAedirCreature* Creature = Wisp.From.Get();
			FVector Place;
			FVector Direction;
			if (!Creature || !FindOutlet(Creature, Wisp.bMouth, Place, Direction))
			{
				Wisp.bLive = false;
				Now.Add(Hidden);
				continue;
			}
			const float Speed = FMath::Lerp(static_cast<float>(ExhaleSpeedMinMax.X), static_cast<float>(ExhaleSpeedMinMax.Y), Wisp.Effort);
			Wisp.bOut = true;
			Wisp.Carry = Creature->GetVelocity() * CarryShare;
			Wisp.Direction = Direction;
			Wisp.Origin = Place;
			Wisp.Place = Place + Direction * StartAheadCm;
			Wisp.Speed = FMath::VRandCone(Direction, FMath::DegreesToRadians(SpreadDegrees)) * Speed * FMath::FRandRange(0.8f, 1.f) * FMath::Lerp(1.f, 0.5f, Wisp.Order) + Wisp.Carry;
		}
		const float T = Wisp.Age / Wisp.Life;
		if (T >= 1.f)
		{
			Wisp.bLive = false;
			Now.Add(Hidden);
			continue;
		}
		bAnyLive = true;
		// The breath's own push dies away in the air, the wind carries it on and its warmth lifts it.
		Wisp.Speed = Wisp.Speed * Slow + (Wisp.Wind + FVector(0.f, 0.f, RiseSpeed)) * (1.f - Slow);
		Wisp.Place += Wisp.Speed * DeltaSeconds;
		Wisp.Origin += Wisp.Carry * DeltaSeconds;
		// Not seen until it is StartAheadCm out from the lips, then up to its thickness over FadeInCm more; and gone again
		// as the wind or a runner's own speed brings it back past the face, so that it is never drawn over the head.
		const FVector Out = Wisp.Place - Wisp.Origin;
		const float Ahead = FVector::DotProduct(Out, Wisp.Direction);
		const float FadeCm = FMath::Max(FadeInCm, 0.1f);
		const float Shown = FMath::Clamp((static_cast<float>(Out.Size()) - StartAheadCm) / FadeCm, 0.f, 1.f) * FMath::Clamp((Ahead - BehindFaceCm) / FadeCm, 0.f, 1.f);
		const float Rise = FMath::Min(T / BreathRiseShare, 1.f);
		const float Thickness = Wisp.Opacity * Shown * Rise;
		// A narrow jet at first, billowing out quickly and then slowly.
		const float Grow = FMath::Lerp(StartSizeCm, Wisp.EndSize, 1.f - FMath::Pow(1.f - T, 3.f));
		const float Stretch = 1.f + JetStretch * FMath::Square(1.f - T);
		const FVector ToEye = (Eye - Wisp.Place).GetSafeNormal();
		const FVector Along = Wisp.Speed - ToEye * FVector::DotProduct(Wisp.Speed, ToEye);
		const FQuat Facing = Along.SizeSquared() > 1.f ? FRotationMatrix::MakeFromZX(ToEye, Along).ToQuat() : FRotationMatrix::MakeFromZ(ToEye).ToQuat();
		const float Size = Grow / BreathPlaneCm;
		Now.Add(FTransform(Facing, Wisp.Place, FVector(Size * Stretch, Size, 1.f)));
		Data[0] = T;
		Data[1] = Thickness;
		Data[2] = Wisp.Seed;
		Wisps->SetCustomData(Index, MakeArrayView(Data, BreathDataFloats), false);

		if (Wisp.LogStep != INDEX_NONE && Wisp.LogStep < UE_ARRAY_COUNT(BreathLogMarks) && T >= BreathLogMarks[Wisp.LogStep])
		{
			UE_LOG(LogAedir, Display, TEXT("[Breath] wisp life %.2f (%.2f s): %.1f cm in front of the %s (%.1f cm away), %.1f cm across (%.1f long), thickness %.3f"),
				T, Wisp.Age, Ahead, Wisp.bMouth ? TEXT("lips") : TEXT("nose"), Out.Size(), Grow, Grow * Stretch, Thickness);
			++Wisp.LogStep;
		}
	}
	if (bAnyLive || bWasLive)
	{
		Wisps->SetVisibility(bAnyLive);
		Wisps->BatchUpdateInstancesTransforms(0, Now, true, false, true);
	}
	bWasLive = bAnyLive;
}

bool UAedirBreathSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UAedirBreathSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Params.ObjectFlags |= RF_Transient;
	Vapour = InWorld.SpawnActor<AAedirBreathVapour>(AAedirBreathVapour::StaticClass(), FTransform::Identity, Params);
}
