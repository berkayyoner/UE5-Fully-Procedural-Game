#include "AedirCharacterMovementComponent.h"

#include "Aedir.h"
#include "Combat/AedirDustPuff.h"
#include "Combat/AedirCombatComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirGestureComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Character.h"
#include "Items/AedirInteractionComponent.h"
#include "Physics/AedirBalanceComponent.h"
#include "Surface/AedirFootstepComponent.h"
#include "Wounds/AedirWoundComponent.h"

static TAutoConsoleVariable<int32> CVarAedirRunLog(TEXT("aedir.RunLog"), 0, TEXT("Log the stamina of those wanting to run, twice a second."));

namespace
{
	constexpr float AedirLegInjurySpeedPenalty = 0.45f;
	constexpr float AedirDazeSpeedPenalty = 0.3f;
	// Reeling from a blow, the feet are busy catching the body: it barely makes way where it wanted to go.
	constexpr float AedirStaggerSpeedMultiplier = 0.25f;
	constexpr float AedirDiagonalDegrees = 45.f;
	constexpr float AedirSideArcDegrees = 90.f;
	constexpr float AedirBackArcDegrees = 135.f;
	constexpr double AedirRunMinSpeedSquared = 100.0;
	// Running in the fight stance is still slower than an open run, but not held to a walk.
	constexpr float AedirFightStanceRunShare = 0.8f;
	constexpr float AedirBodyMovingSpeed = 20.f;
	constexpr float AedirJumpFireRemainingShare = 0.2f;

	float SmoothStep01(float Alpha)
	{
		const float Clamped = FMath::Clamp(Alpha, 0.f, 1.f);
		return Clamped * Clamped * (3.f - 2.f * Clamped);
	}
}

class FSavedMove_Aedir : public FSavedMove_Character
{
public:
	bool bSavedWantsToRun = false;
	bool bSavedWantsFightStance = false;

	virtual void Clear() override
	{
		FSavedMove_Character::Clear();

		bSavedWantsToRun = false;
		bSavedWantsFightStance = false;
	}

	virtual void SetMoveFor(ACharacter* C, float InDeltaTime, FVector const& NewAccel, FNetworkPredictionData_Client_Character& ClientData) override
	{
		FSavedMove_Character::SetMoveFor(C, InDeltaTime, NewAccel, ClientData);

		if (const UAedirCharacterMovementComponent* Movement = C ? Cast<UAedirCharacterMovementComponent>(C->GetCharacterMovement()) : nullptr)
		{
			bSavedWantsToRun = Movement->bWantsToRun;
			bSavedWantsFightStance = Movement->bWantsFightStance;
		}
	}

	virtual void PrepMoveFor(ACharacter* C) override
	{
		FSavedMove_Character::PrepMoveFor(C);

		if (UAedirCharacterMovementComponent* Movement = C ? Cast<UAedirCharacterMovementComponent>(C->GetCharacterMovement()) : nullptr)
		{
			Movement->bWantsToRun = bSavedWantsToRun;
			Movement->bWantsFightStance = bSavedWantsFightStance;
		}
	}

	virtual uint8 GetCompressedFlags() const override
	{
		uint8 Result = FSavedMove_Character::GetCompressedFlags();

		if (bSavedWantsToRun)
		{
			Result |= FLAG_Custom_0;
		}

		if (bSavedWantsFightStance)
		{
			Result |= FLAG_Custom_1;
		}

		return Result;
	}

	virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* InCharacter, float MaxDelta) const override
	{
		const FSavedMove_Aedir* NewAedirMove = static_cast<const FSavedMove_Aedir*>(NewMove.Get());
		if (!NewAedirMove
			|| bSavedWantsToRun != NewAedirMove->bSavedWantsToRun
			|| bSavedWantsFightStance != NewAedirMove->bSavedWantsFightStance)
		{
			return false;
		}

		return FSavedMove_Character::CanCombineWith(NewMove, InCharacter, MaxDelta);
	}
};

class FNetworkPredictionData_Client_Aedir : public FNetworkPredictionData_Client_Character
{
public:
	FNetworkPredictionData_Client_Aedir(const UCharacterMovementComponent& ClientMovement)
		: FNetworkPredictionData_Client_Character(ClientMovement)
	{
	}

	virtual FSavedMovePtr AllocateNewMove() override
	{
		return MakeShared<FSavedMove_Aedir>();
	}
};

UAedirCharacterMovementComponent::UAedirCharacterMovementComponent()
{
	bCanWalkOffLedgesWhenCrouching = true;
	GetNavAgentPropertiesRef().bCanCrouch = true;
	SetCrouchedHalfHeight(55.f);
	JumpZVelocity = 420.f;
	AirControl = 0.25f;
	// Soft acceleration and braking give the body weight: a walk takes about half a second to reach speed.
	// Walking into a physics object nudges it instead of launching it.
	// The first touch is an impulse and the push a force, not scaled by mass, so a light item moves more than a boulder but neither flies.
	InitialPushForceFactor = 60.f;
	PushForceFactor = 1500.f;
	TouchForceFactor = 0.25f;
	StandingDownwardForceScale = 0.f;

	// Ground friction steers the velocity towards the input direction, so it stays high; the soft stop comes from the separate braking friction.
	bUseSeparateBrakingFriction = true;
	BrakingFrictionFactor = 1.f;
	BrakingFriction = 1.2f;
	BaseGroundFriction = 8.f;
	BaseBrakingDecelerationWalking = 130.f;
	BaseMaxAcceleration = 190.f;

	GroundFriction = BaseGroundFriction;
	BrakingDecelerationWalking = BaseBrakingDecelerationWalking;
	MaxAcceleration = BaseMaxAcceleration;
}

void UAedirCharacterMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	UpdateSurfaceFriction();

	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (JumpWindupRemaining > 0.f && JumpWindupEaseBack > 0.f)
	{
		JumpWindupRemaining += JumpWindupEaseBack * DeltaTime;
		if (JumpWindupRemaining >= JumpWindupSeconds)
		{
			JumpWindupRemaining = 0.f;
			JumpWindupEaseBack = 0.f;
		}
	}
	else if (JumpWindupRemaining > 0.f)
	{
		JumpWindupRemaining -= DeltaTime;
		if (bJumpWindupHeld)
		{
			JumpWindupRemaining = FMath::Max(JumpWindupRemaining, JumpWindupSeconds * AedirJumpFireRemainingShare + KINDA_SMALL_NUMBER);
		}

		// The push-off fires late in the wind-up, while the legs are already extending again.
		if (!bJumpWindupFired && !bJumpWindupHeld && JumpWindupRemaining <= JumpWindupSeconds * AedirJumpFireRemainingShare && GetCharacterOwner())
		{
			bJumpWindupFired = true;
			GetCharacterOwner()->Jump();
		}

		if (JumpWindupRemaining <= 0.f)
		{
			JumpWindupRemaining = 0.f;
			bJumpWindupFired = false;
		}
	}

	const ACharacter* Character = GetCharacterOwner();
	UAedirStatsComponent* Stats = GetOwnerStats();
	if (Stats)
	{
		const bool bWasOut = bOutOfBreath;
		if (Stats->GetStamina() < MinStaminaToRun)
		{
			bOutOfBreath = true;
		}
		else if (Stats->GetStaminaFraction() >= RunAgainStaminaShare)
		{
			bOutOfBreath = false;
		}
		UE_CLOG(CVarAedirRunLog.GetValueOnGameThread() != 0 && bWasOut != bOutOfBreath, LogAedir, Log, TEXT("[Run] %s %s (stamina %.0f)"),
			*GetNameSafe(Character), bOutOfBreath ? TEXT("is out of breath and cannot run") : TEXT("has its breath back and can run again"), Stats->GetStamina());
	}
	if (const UWorld* World = GetWorld(); World && Stats && bWantsToRun && CVarAedirRunLog.GetValueOnGameThread() != 0 && World->GetTimeSeconds() >= NextRunLogTime)
	{
		NextRunLogTime = World->GetTimeSeconds() + 0.5;
		UE_LOG(LogAedir, Log, TEXT("[Run] %s wants to run: running %d at %.0f cm/s, stamina %.0f"), *GetNameSafe(Character), IsRunningNow() ? 1 : 0, Velocity.Size2D(), Stats->GetStamina());
	}
	if (!bWantsToRun || !Stats || !Character || !Character->HasAuthority())
	{
		return;
	}

	if (IsCrouching() || !IsMovingOnGround() || Velocity.SizeSquared2D() <= AedirRunMinSpeedSquared)
	{
		return;
	}

	if (!Stats->ConsumeStamina(RunStaminaPerSecond * RunStaminaShare * DeltaTime))
	{
		bWantsToRun = false;
	}
	else
	{
		Stats->AddAthleticsExperience(RunAthleticsPerSecond * DeltaTime);
	}
}

bool UAedirCharacterMovementComponent::BeginJumpWindup(bool bKeyHeld)
{
	const UAedirStatsComponent* Stats = GetOwnerStats();
	const bool bEasingBack = JumpWindupRemaining > 0.f && JumpWindupEaseBack > 0.f;
	if ((JumpWindupRemaining > 0.f && !bEasingBack) || !IsMovingOnGround() || (Stats && Stats->GetStamina() < MinStaminaToJump))
	{
		return false;
	}

	// Out of a dip just given up it goes down again from where the body is.
	JumpWindupRemaining = bEasingBack ? JumpWindupRemaining : FMath::Max(JumpWindupSeconds, KINDA_SMALL_NUMBER);
	JumpWindupEaseBack = 0.f;
	bJumpWindupFired = false;
	bJumpWindupHeld = bKeyHeld;
	return true;
}

bool UAedirCharacterMovementComponent::ReleaseJumpWindup()
{
	const bool bWaiting = bJumpWindupHeld;
	bJumpWindupHeld = false;
	return bWaiting;
}

void UAedirCharacterMovementComponent::CancelJumpWindup()
{
	if (!bJumpWindupHeld)
	{
		return;
	}
	bJumpWindupHeld = false;
	JumpWindupEaseBack = FMath::Max(JumpWindupSeconds - JumpWindupRemaining, KINDA_SMALL_NUMBER) / FMath::Max(JumpWindupEaseBackSeconds, 0.05f);
}

float UAedirCharacterMovementComponent::GetJumpWindupAlpha() const
{
	if (JumpWindupRemaining <= 0.f)
	{
		return 0.f;
	}

	return FMath::Clamp(1.f - JumpWindupRemaining / FMath::Max(JumpWindupSeconds, KINDA_SMALL_NUMBER), 0.f, 1.f);
}

void UAedirCharacterMovementComponent::PhysicsRotation(float DeltaTime)
{
	const ACharacter* Character = GetCharacterOwner();
	if (!Character || !Character->GetController() || !UpdatedComponent || !HasValidData())
	{
		return;
	}

	const float CurrentYaw = UpdatedComponent->GetComponentRotation().Yaw;
	const float DesiredYaw = Character->GetControlRotation().Yaw;
	const float YawDelta = FMath::FindDeltaAngleDegrees(CurrentYaw, DesiredYaw);

	const bool bMovingBody = (IsMovingOnGround() && Velocity.Size2D() > AedirBodyMovingSpeed) || IsFalling();

	if (bMovingBody)
	{
		bTurningInPlace = false;

		const float Sign = YawDelta < 0.f ? -1.f : 1.f;
		float Step = 0.f;
		if (FMath::Abs(YawDelta) > BodyLagYawMoving)
		{
			const float Excess = YawDelta - Sign * BodyLagYawMoving;
			// FixedTurn returns an angle wrapped to 0..360, which turned small left steps into large right ones.
			Step = FMath::Clamp(Excess, -RotationRateMoving * DeltaTime, RotationRateMoving * DeltaTime);
		}

		if (FMath::Abs(YawDelta - Step) > MaxBodyHeadYawWhileMoving)
		{
			Step = YawDelta - Sign * MaxBodyHeadYawWhileMoving;
		}

		// The turn eases in and out: the yaw rate may only change at a limited angular acceleration.
		const float TargetRate = DeltaTime > KINDA_SMALL_NUMBER ? Step / DeltaTime : 0.f;
		BodyYawRate = FMath::FInterpConstantTo(BodyYawRate, TargetRate, DeltaTime, BodyTurnAcceleration);
		const float SmoothedStep = FMath::Abs(BodyYawRate * DeltaTime) > FMath::Abs(YawDelta) ? YawDelta : BodyYawRate * DeltaTime;
		SetBodyYaw(CurrentYaw + SmoothedStep);
		return;
	}

	// The head and trunk take the look alone up to StandingTurnYaw, however long it stays there; past it the feet step round.
	if (!bTurningInPlace && FMath::Abs(YawDelta) > FMath::Max(StandingTurnYaw, 0.f))
	{
		bTurningInPlace = true;
		// The turn starts from still: a rate left from turning on the move could swing it the wrong way at first.
		BodyYawRate = 0.f;
	}

	if (!bTurningInPlace)
	{
		BodyYawRate = 0.f;
		return;
	}

	// Turning in place the body gathers its turn and slows it again as the feet step round: started at full rate at once,
	// the capsule wrenched the hips round ahead of the feet.
	const float Accel = FMath::Max(TurnInPlaceAcceleration, 1.f);
	const float Slowing = FMath::Sqrt(2.f * Accel * FMath::Abs(YawDelta));
	const float WantRate = FMath::Sign(YawDelta) * FMath::Min(TurnInPlaceRate, Slowing);
	BodyYawRate = FMath::FInterpConstantTo(BodyYawRate, WantRate, DeltaTime, Accel);
	const float Step = FMath::Abs(BodyYawRate * DeltaTime) > FMath::Abs(YawDelta) ? YawDelta : BodyYawRate * DeltaTime;
	SetBodyYaw(CurrentYaw + Step);

	if (FMath::Abs(FMath::FindDeltaAngleDegrees(CurrentYaw + Step, DesiredYaw)) < StandingTurnFinishYaw)
	{
		bTurningInPlace = false;
		BodyYawRate = 0.f;
	}
}

float UAedirCharacterMovementComponent::GetMaxSpeed() const
{
	if (MovementMode != MOVE_Walking && MovementMode != MOVE_NavWalking && MovementMode != MOVE_Falling)
	{
		return Super::GetMaxSpeed();
	}
	// On its knees, a body that has given up first comes up to its crouch, then walks.
	if (const AAedirCreature* Kneeler = Cast<AAedirCreature>(GetCharacterOwner()); Kneeler && Kneeler->Gesture && Kneeler->Gesture->GetKneelShare() > 0.f)
	{
		return 0.f;
	}

	float Speed = WalkSpeed;

	if (IsCrouching())
	{
		Speed *= CrouchSpeedMultiplier;
	}
	else if (IsRunningNow())
	{
		Speed *= RunSpeedMultiplier;
	}

	if (bWantsFightStance)
	{
		Speed *= IsRunningNow() ? FMath::Max(FightStanceSpeedMultiplier, AedirFightStanceRunShare) : FightStanceSpeedMultiplier;
	}

	Speed *= GetDirectionalSpeedMultiplier();
	Speed *= StairSpeedScale;

	// A slope slows the body by how steep it is along the way it is going: climbing most, descending less.
	if (IsMovingOnGround() && CurrentFloor.bBlockingHit)
	{
		const FVector FloorNormal = CurrentFloor.HitResult.ImpactNormal;
		const float SlopeAlpha = FMath::Clamp(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FloorNormal.Z), 0.f, 1.f))) / GetWalkableFloorAngle(), 0.f, 1.f);
		const FVector MoveHeading = Velocity.GetSafeNormal2D();
		const float Along = static_cast<float>(FVector::DotProduct(FVector(FloorNormal.X, FloorNormal.Y, 0.f).GetSafeNormal(), MoveHeading));
		// Along < 0: moving against the downhill direction, so uphill.
		const float SlopeScale = Along < 0.f ? SlopeUpSpeedScale : SlopeDownSpeedScale;
		Speed *= FMath::Lerp(1.f, SlopeScale, SlopeAlpha * FMath::Abs(Along));
	}

	if (const UAedirStatsComponent* Stats = GetOwnerStats())
	{
		Speed *= Stats->GetSpeedMultiplier();
	}

	Speed *= 1.f - MaxCarrySlowdown * GetCarryRatio();
	Speed *= GetHandLoadSpeedMultiplier();

	if (const AAedirCreature* Creature = Cast<AAedirCreature>(GetCharacterOwner()); Creature && Creature->Combat)
	{
		const float LegInjury = FMath::Max(
			Creature->Combat->GetLimbInjury(EAedirLimb::LeftLeg),
			Creature->Combat->GetLimbInjury(EAedirLimb::RightLeg));
		Speed *= 1.f - AedirLegInjurySpeedPenalty * LegInjury;
	}
	if (const AAedirCreature* Creature = Cast<AAedirCreature>(GetCharacterOwner()); Creature && Creature->Wounds
		&& (Creature->Wounds->IsLimbBroken(EAedirLimb::LeftLeg) || Creature->Wounds->IsLimbBroken(EAedirLimb::RightLeg)))
	{
		Speed = FMath::Min(Speed, WalkSpeed) * BrokenLegSpeedShare;
	}

	if (const AAedirCreature* Creature = Cast<AAedirCreature>(GetCharacterOwner()); Creature && Creature->Balance)
	{
		Speed *= 1.f - AedirDazeSpeedPenalty * Creature->Balance->GetDazeFactor();

		if (Creature->Balance->IsStaggering())
		{
			Speed *= AedirStaggerSpeedMultiplier;
		}
	}

	if (const UAedirFootstepComponent* Footsteps = GetOwnerFootsteps())
	{
		Speed *= Footsteps->GetSurfaceSpeedMultiplier();
		Speed *= FMath::Lerp(1.f, 0.85f, Footsteps->GetSurfaceSlipperiness());
	}

	return Speed;
}

bool UAedirCharacterMovementComponent::DoJump(bool bReplayingMoves, float DeltaTime)
{
	UAedirStatsComponent* Stats = GetOwnerStats();
	if (Stats && Stats->GetStamina() < MinStaminaToJump)
	{
		return false;
	}

	const float BaseJumpZVelocity = JumpZVelocity;
	const float JumpHeightMultiplier = Stats ? Stats->GetJumpHeightMultiplier() : 1.f;
	const float JumpCarryMultiplier = 1.f - 0.5f * MaxCarrySlowdown * GetCarryRatio();

	JumpZVelocity = BaseJumpZVelocity * JumpHeightMultiplier * JumpCarryMultiplier;
	const bool bJumped = Super::DoJump(bReplayingMoves, DeltaTime);
	JumpZVelocity = BaseJumpZVelocity;

	const ACharacter* Character = GetCharacterOwner();
	if (bJumped && Stats && Character && Character->HasAuthority())
	{
		Stats->ConsumeStamina(JumpStaminaCost);
	}

	return bJumped;
}

void UAedirCharacterMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);

	bWantsToRun = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0;
	bWantsFightStance = (Flags & FSavedMove_Character::FLAG_Custom_1) != 0;
}

FNetworkPredictionData_Client* UAedirCharacterMovementComponent::GetPredictionData_Client() const
{
	if (!ClientPredictionData)
	{
		UAedirCharacterMovementComponent* MutableThis = const_cast<UAedirCharacterMovementComponent*>(this);
		MutableThis->ClientPredictionData = new FNetworkPredictionData_Client_Aedir(*this);
	}

	return ClientPredictionData;
}

void UAedirCharacterMovementComponent::SetWantsToRun(bool bNewWantsToRun)
{
	bWantsToRun = bNewWantsToRun;
}

void UAedirCharacterMovementComponent::SetWantsFightStance(bool bNewWantsFightStance)
{
	bWantsFightStance = bNewWantsFightStance;
}

bool UAedirCharacterMovementComponent::CanRunNow() const
{
	const UAedirStatsComponent* Stats = GetOwnerStats();
	return !Stats || (!bOutOfBreath && Stats->GetStamina() >= MinStaminaToRun);
}

bool UAedirCharacterMovementComponent::IsRunningNow() const
{
	// Shift runs in the fight stance too, to close in or get away.
	return bWantsToRun && !IsCrouching() && CanRunNow();
}

bool UAedirCharacterMovementComponent::IsTurningInPlace() const
{
	return bTurningInPlace;
}

float UAedirCharacterMovementComponent::GetYawDeltaToControl() const
{
	const ACharacter* Character = GetCharacterOwner();
	if (!Character || !Character->GetController() || !UpdatedComponent)
	{
		return 0.f;
	}

	return FMath::FindDeltaAngleDegrees(UpdatedComponent->GetComponentRotation().Yaw, Character->GetControlRotation().Yaw);
}

void UAedirCharacterMovementComponent::SetBodyYaw(float NewYaw)
{
	FRotator NewRotation = UpdatedComponent->GetComponentRotation();
	NewRotation.Yaw = NewYaw;
	MoveUpdatedComponent(FVector::ZeroVector, NewRotation, false);
}

UAedirStatsComponent* UAedirCharacterMovementComponent::GetOwnerStats() const
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetCharacterOwner());
	return Creature ? Creature->Stats.Get() : nullptr;
}

UAedirFootstepComponent* UAedirCharacterMovementComponent::GetOwnerFootsteps() const
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetCharacterOwner());
	return Creature ? Creature->Footsteps.Get() : nullptr;
}

void UAedirCharacterMovementComponent::UpdateSurfaceFriction()
{
	const UAedirFootstepComponent* Footsteps = GetOwnerFootsteps();
	const float Slipperiness = Footsteps ? Footsteps->GetSurfaceSlipperiness() : 0.f;

	GroundFriction = FMath::Lerp(BaseGroundFriction, 1.2f, Slipperiness);
	BrakingDecelerationWalking = FMath::Lerp(BaseBrakingDecelerationWalking, 40.f, Slipperiness);
	BrakingFriction = FMath::Lerp(1.2f, 0.15f, Slipperiness);
	MaxAcceleration = FMath::Lerp(BaseMaxAcceleration, 110.f, Slipperiness);
}

float UAedirCharacterMovementComponent::GetCarryRatio() const
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetCharacterOwner());
	if (!Creature)
	{
		return 0.f;
	}

	const float Capacity = Creature->GetCarryCapacity();
	return Capacity > 0.f ? FMath::Clamp(Creature->GetCarriedWeight() / Capacity, 0.f, 1.f) : 0.f;
}

float UAedirCharacterMovementComponent::GetHandLoadSpeedMultiplier() const
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetCharacterOwner());
	if (!Creature || !Creature->Interaction)
	{
		return 1.f;
	}

	const float Kilos = Creature->Interaction->GetHandHeldWeight();
	const float SpanKg = HandLoadRunSlowKgMax - HandLoadRunSlowKgMin;
	const float Alpha = SpanKg > KINDA_SMALL_NUMBER
		? FMath::Clamp((Kilos - HandLoadRunSlowKgMin) / SpanKg, 0.f, 1.f)
		: (Kilos > HandLoadRunSlowKgMin ? 1.f : 0.f);
	if (Alpha <= 0.f)
	{
		return 1.f;
	}

	const float RunSlowdown = (1.f - FMath::Clamp(HandLoadRunSpeedShareAtMax, 0.f, 1.f)) * FMath::Pow(Alpha, FMath::Max(HandLoadRunSlowExponent, 0.1f));
	const float Share = IsRunningNow() ? 1.f : FMath::Clamp(HandLoadWalkSlowShare, 0.f, 1.f);
	return 1.f - RunSlowdown * Share;
}

float UAedirCharacterMovementComponent::GetDirectionalSpeedMultiplier() const
{
	const ACharacter* Character = GetCharacterOwner();
	if (!Character)
	{
		return 1.f;
	}

	FVector MoveDirection = GetCurrentAcceleration();
	MoveDirection.Z = 0.0;
	if (MoveDirection.IsNearlyZero())
	{
		MoveDirection = Velocity;
		MoveDirection.Z = 0.0;
	}

	if (!MoveDirection.Normalize())
	{
		return 1.f;
	}

	return GetDirectionalMultiplierFor(MoveDirection);
}

float UAedirCharacterMovementComponent::GetDirectionalSpeedShare(const FVector& Direction) const
{
	FVector Flat(Direction.X, Direction.Y, 0.0);
	if (!GetCharacterOwner() || !Flat.Normalize())
	{
		return 1.f;
	}
	return GetDirectionalMultiplierFor(Flat) / FMath::Max(ForwardSpeedMultiplier, 0.01f);
}

float UAedirCharacterMovementComponent::GetDirectionalMultiplierFor(const FVector& MoveDirection) const
{
	const ACharacter* Character = GetCharacterOwner();
	if (!Character)
	{
		return 1.f;
	}
	const FVector Forward = Character->GetActorForwardVector().GetSafeNormal2D();
	const double CosAngle = FMath::Clamp(FVector::DotProduct(MoveDirection, Forward), -1.0, 1.0);
	const float AngleDegrees = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(CosAngle)));

	const float FullArc = FMath::Clamp(ForwardFullArcDegrees, 0.f, AedirDiagonalDegrees - 1.f);
	if (AngleDegrees <= FullArc)
	{
		return ForwardSpeedMultiplier;
	}
	if (AngleDegrees <= AedirDiagonalDegrees)
	{
		return FMath::Lerp(ForwardSpeedMultiplier, DiagonalSpeedMultiplier, SmoothStep01((AngleDegrees - FullArc) / (AedirDiagonalDegrees - FullArc)));
	}
	if (AngleDegrees <= AedirSideArcDegrees)
	{
		return FMath::Lerp(DiagonalSpeedMultiplier, SideSpeedMultiplier, SmoothStep01((AngleDegrees - AedirDiagonalDegrees) / (AedirSideArcDegrees - AedirDiagonalDegrees)));
	}
	if (AngleDegrees <= AedirBackArcDegrees)
	{
		return FMath::Lerp(SideSpeedMultiplier, BackSpeedMultiplier, SmoothStep01((AngleDegrees - AedirSideArcDegrees) / (AedirBackArcDegrees - AedirSideArcDegrees)));
	}
	return BackSpeedMultiplier;
}

float UAedirCharacterMovementComponent::GetMaxAcceleration() const
{
	// Getting up to speed any way but ahead is slower by the same share as the speed is.
	const float Base = Super::GetMaxAcceleration();
	if (MovementMode != MOVE_Walking && MovementMode != MOVE_NavWalking)
	{
		return Base;
	}
	return Base * FMath::Lerp(1.f, GetDirectionalSpeedMultiplier() / FMath::Max(ForwardSpeedMultiplier, 0.01f), FMath::Clamp(DirectionalAccelerationShare, 0.f, 1.f));
}

bool UAedirCharacterMovementComponent::IsWalkable(const FHitResult& Hit) const
{
	if (Super::IsWalkable(Hit))
	{
		return true;
	}
	const UStaticMeshComponent* Stone = LowThingCm > 0.f && IsMovingOnGround() && Hit.IsValidBlockingHit() ? Cast<UStaticMeshComponent>(Hit.GetComponent()) : nullptr;
	const UWorld* World = GetWorld();
	if (!Stone || !World || Hit.ImpactNormal.Z < FMath::Cos(FMath::DegreesToRadians(LowThingMostSlopeDegrees)))
	{
		return false;
	}
	// Seen from above, a little further in than where it was touched: is it still no higher than a knee there?
	const double Feet = GetActorFeetLocation().Z;
	const FVector In = -FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.0).GetSafeNormal();
	const FVector Over = Hit.ImpactPoint + In * LowThingLookCm;
	FHitResult Top;
	const FCollisionQueryParams Params(FName(TEXT("AedirLowThing")), false, GetOwner());
	const FVector From(Over.X, Over.Y, Feet + LowThingCm * 3.0);
	return !World->LineTraceSingleByChannel(Top, From, FVector(Over.X, Over.Y, Feet - LowThingCm), ECC_Visibility, Params)
		|| (!Top.bStartPenetrating && Top.ImpactPoint.Z - Feet <= LowThingCm);
}

bool UAedirCharacterMovementComponent::IsLowThing(const FHitResult& Hit) const
{
	const UWorld* World = GetWorld();
	const double Feet = GetActorFeetLocation().Z;
	const FVector In = -FVector(Hit.ImpactNormal.X, Hit.ImpactNormal.Y, 0.0).GetSafeNormal();
	if (LowThingCm <= 0.f || !World || !UpdatedComponent || In.IsNearlyZero() || !IsMovingOnGround() || Hit.ImpactPoint.Z - Feet > LowThingCm)
	{
		return false;
	}
	// Looked at from the body just over that height, at the thigh and at the chest: nothing stands there past the place met.
	const FVector Middle = UpdatedComponent->GetComponentLocation();
	const double Far = FMath::Max(FVector::DotProduct(Hit.ImpactPoint - Middle, In), 0.0) + LowThingLookCm;
	const FCollisionQueryParams Params(FName(TEXT("AedirLowThing")), false, GetOwner());
	for (const double Over : { 4.0, 30.0, 80.0 })
	{
		const FVector From(Middle.X, Middle.Y, Feet + LowThingCm + Over);
		FHitResult Wall;
		if (World->LineTraceSingleByChannel(Wall, From, From + In * Far, ECC_Visibility, Params))
		{
			return false;
		}
	}
	return true;
}

bool UAedirCharacterMovementComponent::StepUp(const FVector& GravDir, const FVector& Delta, const FHitResult& Hit, FStepDownResult* OutStepDownResult)
{
	const bool bUp = Super::StepUp(GravDir, Delta, Hit, OutStepDownResult);
	const UWorld* World = GetWorld();
	if (bUp || !bLogStepRefused || !World || World->GetTimeSeconds() < NextStepRefusedLog)
	{
		return bUp;
	}
	NextStepRefusedLog = World->GetTimeSeconds() + 0.2;
	const double Feet = GetActorFeetLocation().Z;
	const FVector In = Delta.GetSafeNormal2D();
	FString Tops;
	const FCollisionQueryParams Params(FName(TEXT("AedirStepLog")), false, GetOwner());
	for (const double Further : { 5.0, 20.0, 45.0 })
	{
		const FVector Over = Hit.ImpactPoint + In * Further;
		FHitResult Top;
		const bool bTop = World->LineTraceSingleByChannel(Top, FVector(Over.X, Over.Y, Feet + 180.0), FVector(Over.X, Over.Y, Feet - 60.0), ECC_Visibility, Params);
		Tops += FString::Printf(TEXT(" %.0f cm in %.0f up slope %.0f;"), Further, bTop ? Top.ImpactPoint.Z - Feet : -999.0, bTop ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Top.ImpactNormal.Z, -1.0, 1.0))) : 0.0);
	}
	UE_LOG(LogAedir, Log, TEXT("[StepRefused] t %.2f %s: touched %.1f cm over the feet, slope %.0f deg, step at most %.0f cm, may be stepped on %d, walkable %d, moving %.1f cm;%s"), World->GetTimeSeconds(), *GetNameSafe(Hit.GetActor()), Hit.ImpactPoint.Z - Feet,
		FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Hit.ImpactNormal.Z, -1.0, 1.0))), MaxStepHeight, CanStepUp(Hit) ? 1 : 0, IsWalkable(Hit) ? 1 : 0, Delta.Size(), *Tops);
	return bUp;
}

void UAedirCharacterMovementComponent::HandleImpact(const FHitResult& Hit, float TimeSlice, const FVector& MoveDelta)
{
	Super::HandleImpact(Hit, TimeSlice, MoveDelta);
	// Run into a wall or anything fixed, the body knocks dust off it by how fast it came straight into it. Another body,
	// a loose thing or ground it can stand on is not a wall.
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetCharacterOwner());
	const UPrimitiveComponent* Other = Hit.GetComponent();
	if (!Creature || !Creature->Combat || !Hit.bBlockingHit || IsWalkable(Hit) || Cast<APawn>(Hit.GetActor()) || (Other && Other->IsSimulatingPhysics()))
	{
		return;
	}
	const FVector Normal = Hit.ImpactNormal.GetSafeNormal();
	const float Into = FMath::Max(-static_cast<float>(FVector::DotProduct(Velocity, Normal)), 0.f);
	const float Energy = UAedirCombatComponent::ComputeImpactEnergy(BumpDustBodyKg, Into) * AAedirDustPuff::GroundShare(AAedirDustPuff::GroundOf(Hit));
	UE_CLOG(AAedirDustPuff::IsLogging() && Into > 50.f, LogAedir, Log, TEXT("[Dust] %s runs into %s at %.0f cm/s: %.0f J"), *Creature->GetName(), *GetNameSafe(Hit.GetActor()), Into, Energy);
	Creature->Combat->KnockDustBetween(Hit.ImpactPoint, Normal, Energy, BumpDustJoulesMinMax, TEXT("body running into a wall"));
}
