#include "Wounds/AedirEyeComponent.h"

#include "Aedir.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirEyeLog(
		TEXT("aedir.EyeLog"),
		0,
		TEXT("1 logs the eyes' state and the view's settings when they change and once a second while anything shows."),
		ECVF_Default);
}

UAedirEyeComponent::UAedirEyeComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UAedirEyeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (Creature && Creature->Wounds)
	{
		Creature->Wounds->OnCrushReached.Remove(CrushHandle);
	}
	if (Screen)
	{
		Screen->DestroyComponent();
		Screen = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

USkeletalMeshComponent* UAedirEyeComponent::GetBodyMesh() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	return Character ? Character->GetMesh() : nullptr;
}

double UAedirEyeComponent::GetWoundTime() const
{
	// The time the wounds are stamped in: the server's, else the world's.
	const UWorld* World = GetWorld();
	if (!World)
	{
		return 0.0;
	}
	if (const AGameStateBase* GameState = World->GetGameState())
	{
		const double ServerTime = GameState->GetServerWorldTimeSeconds();
		if (ServerTime > 0.0)
		{
			return ServerTime;
		}
	}
	return World->GetTimeSeconds();
}

namespace
{
	// Where an eye of a body is now, in the world, by the given eye settings: its bone on the face, else on the body, else
	// that far from the head bone.
	bool AedirEyeLocation(const AActor* Owner, bool bLeft, const UAedirEyeComponent& Settings, FVector& OutLocation)
	{
		const ACharacter* Character = Cast<ACharacter>(Owner);
		const USkeletalMeshComponent* Body = Character ? Character->GetMesh() : nullptr;
		if (!Body || Body->GetBoneIndex(Settings.HeadBone) == INDEX_NONE)
		{
			return false;
		}
		const FName Bone = bLeft ? Settings.LeftEyeBone : Settings.RightEyeBone;
		const AAedirCreature* Creature = Cast<AAedirCreature>(Owner);
		const USkeletalMeshComponent* Face = Creature ? Creature->Face.Get() : nullptr;
		if (Face && Face->GetSkeletalMeshAsset() && Face->GetBoneIndex(Bone) != INDEX_NONE)
		{
			OutLocation = Face->GetBoneLocation(Bone);
			return true;
		}
		if (Body->GetBoneIndex(Bone) != INDEX_NONE)
		{
			OutLocation = Body->GetBoneLocation(Bone);
			return true;
		}
		const FVector Offset(Settings.EyeOffsetFromHead.X, bLeft ? -Settings.EyeOffsetFromHead.Y : Settings.EyeOffsetFromHead.Y, Settings.EyeOffsetFromHead.Z);
		OutLocation = Body->GetBoneLocation(Settings.HeadBone) + Owner->GetActorTransform().TransformVectorNoScale(Offset);
		return true;
	}
}

bool UAedirEyeComponent::GetEyeLocation(bool bLeft, FVector& OutLocation) const
{
	return AedirEyeLocation(GetOwner(), bLeft, *this, OutLocation);
}

int32 UAedirEyeComponent::FindEyeAt(const AActor* Body, const FVector& WorldLocation)
{
	const UAedirEyeComponent* Own = Body ? Body->FindComponentByClass<UAedirEyeComponent>() : nullptr;
	const UAedirEyeComponent& Settings = Own ? *Own : *GetDefault<UAedirEyeComponent>();
	int32 Found = INDEX_NONE;
	double Nearest = Settings.EyeReachCm;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FVector EyeAt;
		if (AedirEyeLocation(Body, Side == 0, Settings, EyeAt) && FVector::Dist(EyeAt, WorldLocation) <= Nearest)
		{
			Nearest = FVector::Dist(EyeAt, WorldLocation);
			Found = Side;
		}
	}
	return Found;
}

void UAedirEyeComponent::BeginPlay()
{
	Super::BeginPlay();

	// The wounds tell of a crush as it comes (on the server, which keeps the blows' places).
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (Creature && Creature->Wounds)
	{
		CrushHandle = Creature->Wounds->OnCrushReached.AddUObject(this, &UAedirEyeComponent::OnCrushReached);
	}
}

void UAedirEyeComponent::OnCrushReached(FName Bone, const FVector& WorldLocation, EAedirCrush Stage)
{
	if (Stage < DestroyCrush)
	{
		return;
	}
	const int32 Side = FindEyeAt(GetOwner(), WorldLocation);
	if (Side != INDEX_NONE)
	{
		CrushedAt[Side] = GetWoundTime();
		ReadWounds();
	}
}

void UAedirEyeComponent::HealEyes()
{
	HealedBefore = GetWoundTime() + KINDA_SMALL_NUMBER;
	ReadWounds();
}

void UAedirEyeComponent::Refresh()
{
	ReadWounds();
}

void UAedirEyeComponent::ReadWounds()
{
	ReadTimer = 0.f;
	FAedirEyeState Read[2];
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const UAedirWoundComponent* Wounds = Creature ? Creature->Wounds.Get() : nullptr;
	USkeletalMeshComponent* Body = GetBodyMesh();
	FVector EyeAt[2];
	if (!Wounds || !Body || !GetEyeLocation(true, EyeAt[0]) || !GetEyeLocation(false, EyeAt[1]))
	{
		Eyes[0] = Read[0];
		Eyes[1] = Read[1];
		return;
	}
	const double Now = GetWoundTime();
	for (const FAedirWound& Wound : Wounds->ActiveWounds)
	{
		if (Wound.StartServerTime <= HealedBefore || Wound.Bone.IsNone() || Body->GetBoneIndex(Wound.Bone) == INDEX_NONE)
		{
			continue;
		}
		// The wound where it lies on the body now, against each eye.
		const FVector At = Body->GetSocketTransform(Wound.Bone, RTS_World).TransformPosition(Wound.Offset);
		const float Age = static_cast<float>(Now - Wound.StartServerTime);
		const float Severity = Wound.GetSeverity();
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (FVector::Dist(At, EyeAt[Side]) > EyeReachCm)
			{
				continue;
			}
			FAedirEyeState& Eye = Read[Side];
			const bool bOpen = Wound.Type != EAedirWoundType::Bruise;
			const bool bOut = (Wound.Type == EAedirWoundType::Cut && (Wound.bToBone || Wound.GetDeepShare() >= DestroyCutDeepShare))
				|| (Wound.Type == EAedirWoundType::Puncture && Severity >= DestroyPunctureSeverity);
			if (bOut && Age < UAedirWoundComponent::GetHealSeconds(Wound.Type, Severity) * DestroyedHealScale)
			{
				Eye.bDestroyed = true;
			}
			if (bOpen)
			{
				// Red while it bleeds, clearing after.
				const float Clot = UAedirWoundComponent::GetClotSeconds(Wound.Type, Severity) * BloodClotScale;
				const float Left = BloodFadeSeconds > KINDA_SMALL_NUMBER ? FMath::Clamp(1.f - (Age - Clot) / BloodFadeSeconds, 0.f, 1.f) : (Age <= Clot ? 1.f : 0.f);
				const float Red = FMath::Lerp(static_cast<float>(BloodMinMax.X), static_cast<float>(BloodMinMax.Y), Severity) * Left;
				Eye.Blood = FMath::Max(Eye.Blood, Red);
			}
		}
	}
	// A crushed eye stays out as long as the crushed flesh takes to heal, as a bruise at its worst.
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (CrushedAt[Side] > HealedBefore && Now - CrushedAt[Side] < UAedirWoundComponent::GetHealSeconds(EAedirWoundType::Bruise, 1.f) * DestroyedHealScale)
		{
			Read[Side].bDestroyed = true;
		}
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (Read[Side].bDestroyed != Eyes[Side].bDestroyed && CVarAedirEyeLog.GetValueOnGameThread() != 0)
		{
			UE_LOG(LogAedir, Display, TEXT("[Eye] %s's %s eye %s"), *GetNameSafe(GetOwner()), Side == 0 ? TEXT("left") : TEXT("right"), Read[Side].bDestroyed ? TEXT("is put out") : TEXT("sees again"));
		}
		Eyes[Side] = Read[Side];
	}
}

bool UAedirEyeComponent::IsLocalView() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->IsLocallyControlled() && Cast<APlayerController>(Pawn->GetController());
}

bool UAedirEyeComponent::EnsureScreen()
{
	if (Screen)
	{
		return ScreenInstance != nullptr;
	}
	if (bScreenMissing)
	{
		return false;
	}
	UMaterialInterface* Material = Cast<UMaterialInterface>(ScreenMaterial.TryLoad());
	if (!Material)
	{
		bScreenMissing = true;
		UE_LOG(LogAedir, Warning, TEXT("[Eye] the sight material %s is missing"), *ScreenMaterial.ToString());
		return false;
	}
	// An unbound post-process on the body, made only for the one playing it; the interface is drawn after it.
	Screen = NewObject<UPostProcessComponent>(GetOwner(), TEXT("EyeSightScreen"));
	Screen->bUnbound = true;
	Screen->Priority = 11.f;
	Screen->BlendWeight = 1.f;
	Screen->bEnabled = false;
	ScreenInstance = UMaterialInstanceDynamic::Create(Material, this);
	Screen->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, ScreenInstance));
	Screen->RegisterComponent();
	return true;
}

void UAedirEyeComponent::UpdateView(float DeltaTime)
{
	const bool bBlind = IsBlind();
	for (int32 Side = 0; Side < 2; ++Side)
	{
		OutSeconds[Side] = Eyes[Side].bDestroyed ? OutSeconds[Side] + DeltaTime : 0.f;
	}
	BlindSeconds = bBlind ? BlindSeconds + DeltaTime : 0.f;

	float Red[2] = { Eyes[0].bDestroyed ? 0.f : Eyes[0].Blood, Eyes[1].bDestroyed ? 0.f : Eyes[1].Blood };
	float Lost[2] = { 0.f, 0.f };
	float Break = 0.f;
	float Blind = 0.f;
	float Self = 0.f;
	if (bBlind)
	{
		Blind = 1.f;
		Self = BlindSeconds <= BlindDarkSeconds ? 0.f : FMath::SmoothStep(0.f, 1.f, (BlindSeconds - BlindDarkSeconds) / FMath::Max(BlindAdaptSeconds, 0.05f));
		Red[0] = Red[1] = 0.f;
	}
	else
	{
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (!Eyes[Side].bDestroyed)
			{
				continue;
			}
			// Its half blurred, then the other eye's sight widening over it; the other eye's blood spreads with it.
			const float Widen = OutSeconds[Side] <= HalfBlurSeconds ? 0.f : FMath::SmoothStep(0.f, 1.f, (OutSeconds[Side] - HalfBlurSeconds) / FMath::Max(WidenSeconds, 0.05f));
			Lost[Side] = 0.5f * (1.f - Widen);
			Break = FMath::Max(Break, Widen);
			Red[Side] = Red[1 - Side] * Widen;
		}
	}

	const bool bShows = Blind > 0.f || Red[0] > KINDA_SMALL_NUMBER || Red[1] > KINDA_SMALL_NUMBER || Lost[0] > KINDA_SMALL_NUMBER || Lost[1] > KINDA_SMALL_NUMBER || Break > KINDA_SMALL_NUMBER;
	if (!bShows && !Screen)
	{
		return;
	}
	if (!EnsureScreen())
	{
		return;
	}
	Screen->bEnabled = bShows;
	if (bShows)
	{
		ScreenInstance->SetScalarParameterValue(TEXT("RedLeft"), Red[0]);
		ScreenInstance->SetScalarParameterValue(TEXT("RedRight"), Red[1]);
		ScreenInstance->SetScalarParameterValue(TEXT("RedSoftness"), RedSoftness);
		ScreenInstance->SetScalarParameterValue(TEXT("RedLift"), RedLift);
		ScreenInstance->SetVectorParameterValue(TEXT("RedTint"), RedTint);
		ScreenInstance->SetScalarParameterValue(TEXT("LostLeft"), Lost[0]);
		ScreenInstance->SetScalarParameterValue(TEXT("LostRight"), Lost[1]);
		ScreenInstance->SetScalarParameterValue(TEXT("LostBlur"), LostBlurShare);
		ScreenInstance->SetScalarParameterValue(TEXT("LostSeam"), LostSeamShare);
		ScreenInstance->SetScalarParameterValue(TEXT("DepthBreak"), Break);
		ScreenInstance->SetScalarParameterValue(TEXT("DoubleImage"), DoubleImageShare);
		ScreenInstance->SetScalarParameterValue(TEXT("FocusDistance"), FocusDistanceCm);
		ScreenInstance->SetScalarParameterValue(TEXT("FocusDrift"), FocusDriftSpeed);
		ScreenInstance->SetScalarParameterValue(TEXT("Blind"), Blind);
		ScreenInstance->SetScalarParameterValue(TEXT("SelfSight"), Self);
		ScreenInstance->SetScalarParameterValue(TEXT("SelfRadiusMin"), SelfSightRadiusMinMax.X);
		ScreenInstance->SetScalarParameterValue(TEXT("SelfRadiusMax"), FMath::Max(SelfSightRadiusMinMax.Y, SelfSightRadiusMinMax.X + 1.f));
		ScreenInstance->SetScalarParameterValue(TEXT("SelfGain"), SelfSightGain);
		if (Self > 0.f)
		{
			// The body's middle against the view's place: the material measures from there.
			const APawn* Pawn = Cast<APawn>(GetOwner());
			const APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
			const USkeletalMeshComponent* Body = GetBodyMesh();
			const FVector Middle = Body && Body->GetBoneIndex(SelfSightBone) != INDEX_NONE ? Body->GetBoneLocation(SelfSightBone) : GetOwner()->GetActorLocation();
			const FVector ViewAt = Controller && Controller->PlayerCameraManager ? Controller->PlayerCameraManager->GetCameraLocation() : Middle;
			const FVector Relative = Middle - ViewAt;
			ScreenInstance->SetVectorParameterValue(TEXT("SelfCenter"), FLinearColor(static_cast<float>(Relative.X), static_cast<float>(Relative.Y), static_cast<float>(Relative.Z), 0.f));
		}
	}

	const bool bChanged = FMath::Abs(Red[0] - LoggedRed[0]) > 0.05f || FMath::Abs(Red[1] - LoggedRed[1]) > 0.05f || FMath::Abs(Lost[0] - LoggedLost[0]) > 0.05f || FMath::Abs(Lost[1] - LoggedLost[1]) > 0.05f
		|| FMath::Abs(Break - LoggedBreak) > 0.1f || Blind != LoggedBlind || FMath::Abs(Self - LoggedSelf) > 0.1f;
	ShownRed[0] = Red[0];
	ShownRed[1] = Red[1];
	ShownLost[0] = Lost[0];
	ShownLost[1] = Lost[1];
	ShownBreak = Break;
	ShownBlind = Blind;
	ShownSelf = Self;
	LogTimer += DeltaTime;
	if (CVarAedirEyeLog.GetValueOnGameThread() != 0 && (bChanged || (bShows && LogTimer >= 1.f)))
	{
		LogTimer = 0.f;
		LoggedRed[0] = Red[0];
		LoggedRed[1] = Red[1];
		LoggedLost[0] = Lost[0];
		LoggedLost[1] = Lost[1];
		LoggedBreak = Break;
		LoggedBlind = Blind;
		LoggedSelf = Self;
		UE_LOG(LogAedir, Display, TEXT("[Eye] %s"), *Describe());
	}
}

FString UAedirEyeComponent::Describe() const
{
	const UWorld* World = GetWorld();
	return FString::Printf(TEXT("%s t=%.2f left blood %.2f%s, right blood %.2f%s, out %.2f/%.2f s, blind %.2f s | view red %.2f/%.2f blurred %.2f/%.2f break %.2f blind %.0f self %.2f"),
		*GetNameSafe(GetOwner()), World ? World->GetTimeSeconds() : 0.f, Eyes[0].Blood, Eyes[0].bDestroyed ? TEXT(" OUT") : TEXT(""), Eyes[1].Blood, Eyes[1].bDestroyed ? TEXT(" OUT") : TEXT(""),
		OutSeconds[0], OutSeconds[1], BlindSeconds, ShownRed[0], ShownRed[1], ShownLost[0], ShownLost[1], ShownBreak, ShownBlind, ShownSelf);
}

void UAedirEyeComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	ReadTimer += DeltaTime;
	if (ReadTimer >= ReadSeconds)
	{
		ReadWounds();
	}
	if (IsLocalView())
	{
		// Made, switched off, as soon as this body is the one played, so the material is loaded and ready when first needed.
		EnsureScreen();
		UpdateView(DeltaTime);
	}
	else if (Screen)
	{
		Screen->bEnabled = false;
	}
}
