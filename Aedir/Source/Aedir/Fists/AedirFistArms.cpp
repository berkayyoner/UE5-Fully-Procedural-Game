#include "Fists/AedirFistArms.h"
#include "Aedir.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "EngineUtils.h"
#include "Physics/AedirBalanceComponent.h"

#include "Animation/AedirGaitComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "GameFramework/Character.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirEdgeLog(TEXT("aedir.EdgeLog"), 0, TEXT("Logs how far a swung blade goes flat first: 0 the edge leads, 1 the flat."));
	TAutoConsoleVariable<int32> CVarAedirSwingLog(TEXT("aedir.SwingLog"), 0, TEXT("Logs every frame, for each blade held in the fight stance, the mouse and the arms' aim, the hand and the point against the body, the point's speed and how flat first the blade goes."));
}

namespace
{
	const AAedirItemActor* AedirFistsHeldItem(const AActor* Owner, int32 Slot)
	{
		const AAedirCreature* Creature = Cast<AAedirCreature>(Owner);
		const UAedirInteractionComponent* Interaction = Creature ? Creature->Interaction.Get() : nullptr;
		return Interaction ? Interaction->GetHeldItem(Slot == 0 ? EAedirHand::Left : EAedirHand::Right) : nullptr;
	}
}

bool UAedirFistArms::IsOneHandBlade(const AAedirItemActor* Item)
{
	return Item && Item->ItemClass == EAedirItemClass::Weapon && !Item->bTwoHanded && !Item->bPolearm && !Item->IsShield()
		&& (Item->DamageType == EAedirDamageType::Slash || Item->DamageType == EAedirDamageType::Pierce || Item->DamageType == EAedirDamageType::Blunt);
}

float UAedirFistArms::GetGripGapCm(const AAedirItemActor* Blade) const
{
	return Blade ? FMath::Min(TwoHandGapCm, Blade->GetPommelBelowGripCm() + TwoHandPastPommelCm) : TwoHandGapCm;
}

bool UAedirFistArms::CanTakeBothHands() const
{
	const AAedirItemActor* Right = AedirFistsHeldItem(GetOwner(), 1);
	return IsOneHandBlade(Right) && !AedirFistsHeldItem(GetOwner(), 0);
}

void UAedirFistArms::MeasureBladeGoing(float DeltaTime)
{
	// How each held blade goes across itself at its middle, against the body's own going, measured on the blade as it
	// really moves: the wrist turns it edge on along this, and the log says how flat first it went.
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const AAedirItemActor* Item = bArmed[Slot] ? AedirFistsHeldItem(GetOwner(), Slot) : nullptr;
		const FVector FlatNormal = Item ? Item->GetFlatNormalWorld() : FVector::ZeroVector;
		if (!Item || DeltaTime <= KINDA_SMALL_NUMBER)
		{
			EdgeItemWas[Slot].Reset();
			BladeGoing[Slot] = FVector::ZeroVector;
			BladeGroundLift[Slot] = Item ? BladeGroundLift[Slot] : 0.f;
			continue;
		}
		// Held down low, the blade's lowest point is kept off the ground the soles stand on: the wrist bends it up by as
		// much as it still goes under, and lets that go again as it comes up.
		if (const ACharacter* Holder = Cast<ACharacter>(GetOwner()); Holder && Holder->GetCapsuleComponent())
		{
			const float Feet = static_cast<float>(Holder->GetActorLocation().Z) - Holder->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const float Low = static_cast<float>(Item->GetComponentsBoundingBox(true).Min.Z) - Feet;
			BladeGroundLift[Slot] = FMath::Clamp(BladeGroundLift[Slot] + (BladeGroundClearCm - Low) * BladeGroundLiftRate * DeltaTime, 0.f, BladeGroundLiftMaxDegrees);
		}
		const FVector Axis = Item->GetActorForwardVector();
		const FVector Middle = Item->GetGripWorld() + Axis * (Item->GetWeaponLength() * 0.6f);
		const bool bKnown = EdgeItemWas[Slot].Get() == Item;
		const FVector Going = FVector::VectorPlaneProject(bKnown ? (Middle - EdgeMiddleWas[Slot]) / DeltaTime - GetOwner()->GetVelocity() : FVector::ZeroVector, Axis);
		EdgeMiddleWas[Slot] = Middle;
		EdgeItemWas[Slot] = Item;
		// A blade with no flat has no edge to lead with.
		BladeGoing[Slot] = FlatNormal.IsNearlyZero() ? FVector::ZeroVector : Going;
		const float Speed = static_cast<float>(Going.Size());
		float SweepFlat = -1.f;
		float SweepOff = 0.f;
		// For the log: how far round its length the real blade's flat is off the way it sweeps round (the turn's axis, from
		// how its length turned since last frame), and how flat first that leaves it.
		{
			const FVector Sweep = bKnown ? FVector::CrossProduct(EdgeAxisWas[Slot], Axis) : FVector::ZeroVector;
			const float SweepSpeed = static_cast<float>(Sweep.Size()) / DeltaTime * Item->GetWeaponLength() * 0.6f;
			const float Weight = FlatNormal.IsNearlyZero() ? 0.f
				: FMath::SmoothStep(static_cast<float>(BladeEdgeLeadSpeedMinMax.X), static_cast<float>(FMath::Max(BladeEdgeLeadSpeedMinMax.Y, BladeEdgeLeadSpeedMinMax.X + 1.0)), SweepSpeed);
			float Off = 0.f;
			if (Weight > 0.f)
			{
				const FVector Want = FVector::VectorPlaneProject(Sweep, Axis).GetSafeNormal();
				const FVector Now = FVector::VectorPlaneProject(FlatNormal, Axis).GetSafeNormal();
				Off = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(FVector::CrossProduct(Now, Want), Axis)), static_cast<float>(FVector::DotProduct(Now, Want))));
				// Either face will do: the nearer one.
				Off = Off > 90.f ? Off - 180.f : Off < -90.f ? Off + 180.f : Off;
				SweepFlat = FMath::Abs(static_cast<float>(FVector::DotProduct(FlatNormal, FVector::CrossProduct(Want, Axis))));
				SweepOff = Off;
			}
			EdgeAxisWas[Slot] = Axis;
		}
		if (CVarAedirEdgeLog.GetValueOnGameThread() != 0 && Speed > 150.f && !FlatNormal.IsNearlyZero())
		{
			UE_LOG(LogAedir, Log, TEXT("[Edge] %s slot %d at %.0f cm/s: flat first %.2f, one turn %.2f"), *GetNameSafe(GetOwner()), Slot, Speed, FMath::Abs(static_cast<float>(FVector::DotProduct(Going / Speed, FlatNormal))), OneTurn);
		}
		// The point and the hand against the body (forward, right, up), the point's own speed about the body, and the edge's
		// lead: how far the blade's middle goes flat first, and up or down against the body.
		const FTransform& Body = GetOwner()->GetActorTransform();
		const FVector Tip = Body.InverseTransformPositionNoScale(Item->GetGripWorld() + Axis * Item->GetWeaponLength());
		const FVector TipSpeed = bKnown ? (Tip - SwingTipWas[Slot]) / DeltaTime : FVector::ZeroVector;
		SwingTipWas[Slot] = Tip;
		if (CVarAedirSwingLog.GetValueOnGameThread() != 0 && Alpha[Slot] > 0.f)
		{
			const ACharacter* Character = Cast<ACharacter>(GetOwner());
			const FName HandBone = Slot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
			const FVector HandAt = Character && Character->GetMesh() ? Body.InverseTransformPositionNoScale(Character->GetMesh()->GetBoneLocation(HandBone)) : FVector::ZeroVector;
			const FVector GoingLocal = Body.InverseTransformVectorNoScale(Going);
			const FVector WantLocal = Body.InverseTransformPositionNoScale(FistWorld[Slot]);
			const FVector ShoulderAt = Character && Character->GetMesh() ? Body.InverseTransformPositionNoScale(Character->GetMesh()->GetBoneLocation(Slot == 1 ? TEXT("upperarm_r") : TEXT("upperarm_l"))) : FVector::ZeroVector;
			const float HeadZ = Character && Character->GetMesh() ? static_cast<float>(Body.InverseTransformPositionNoScale(Character->GetMesh()->GetBoneLocation(TEXT("head"))).Z) : 0.f;
			// How near the blade, from the grip to the point, comes to the own head bone.
			const FVector HeadWorld = Character && Character->GetMesh() ? Character->GetMesh()->GetBoneLocation(TEXT("head")) : FVector::ZeroVector;
			const float HeadGap = Character && Character->GetMesh() ? static_cast<float>(FMath::PointDistToSegment(HeadWorld, Item->GetGripWorld(), Item->GetGripWorld() + Axis * Item->GetWeaponLength())) : -1.f;
			const FVector ElbowAt = Character && Character->GetMesh() ? Body.InverseTransformPositionNoScale(Character->GetMesh()->GetBoneLocation(Slot == 1 ? TEXT("lowerarm_r") : TEXT("lowerarm_l"))) : FVector::ZeroVector;
			UE_LOG(LogAedir, Display, TEXT("[Swing] t %.3f slot %d mouse %.3f %.3f aim %.3f %.3f speed %.2f %.2f hand %.1f %.1f %.1f tip %.1f %.1f %.1f tipv %.0f %.0f %.0f mid %.0f flat %.2f going %.2f %.2f %.2f wrist %.1f turn %.1f one %.2f waist %.1f two %.2f itemflat %d punch %.2f want %.1f %.1f %.1f sh %.1f %.1f %.1f el %.1f %.1f %.1f head %.1f sweepflat %.2f headgap %.1f off %.1f"),
				GetWorld()->GetTimeSeconds(), Slot, MouseAim.X, MouseAim.Y, Aim.X, Aim.Y, AimSpeed.X, AimSpeed.Y, HandAt.X, HandAt.Y, HandAt.Z, Tip.X, Tip.Y, Tip.Z, TipSpeed.X, TipSpeed.Y, TipSpeed.Z, Speed,
				Speed > KINDA_SMALL_NUMBER && !FlatNormal.IsNearlyZero() ? FMath::Abs(static_cast<float>(FVector::DotProduct(Going / Speed, FlatNormal))) : -1.f,
				Speed > KINDA_SMALL_NUMBER ? GoingLocal.X / Speed : 0.f, Speed > KINDA_SMALL_NUMBER ? GoingLocal.Y / Speed : 0.f, Speed > KINDA_SMALL_NUMBER ? GoingLocal.Z / Speed : 0.f,
				BladeWristUp[Slot], FistTurn[Slot], OneTurn, WaistYaw, GripAlpha, Item->GetFlatAxisLocal().IsNearlyZero() ? 0 : 1, Punch, WantLocal.X, WantLocal.Y, WantLocal.Z, ShoulderAt.X, ShoulderAt.Y, ShoulderAt.Z, ElbowAt.X, ElbowAt.Y, ElbowAt.Z, HeadZ, SweepFlat, HeadGap, SweepOff);
		}
	}
}

void UAedirFistArms::SetTwoHand(bool bInTwoHand)
{
	bTwoHand = bInTwoHand && CanTakeBothHands();
	bOffHandOut = false;
}

UAedirFistArms::UAedirFistArms()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);
}

void UAedirFistArms::SpendStamina(float Amount)
{
	if (Amount <= 0.f || !GetOwner())
	{
		return;
	}
	if (GetOwner()->HasAuthority())
	{
		if (UAedirStatsComponent* Stats = GetOwner()->FindComponentByClass<UAedirStatsComponent>())
		{
			Stats->ConsumeStamina(FMath::Min(Amount, Stats->GetStamina()));
		}
	}
	else
	{
		ServerSpendStamina(Amount);
	}
}

void UAedirFistArms::ServerSpendStamina_Implementation(float Amount)
{
	SpendStamina(FMath::Min(Amount, FMath::Max(PunchStaminaCost, BladeSwingStaminaCost)));
}

void UAedirFistArms::SetHeld(EAedirHand Hand, bool bInHeld, float ViewPitchDegrees)
{
	const int32 Slot = Index(Hand);
	// The first button down starts the mouse from the middle across, and up or down where the view looks: looking down, the
	// first blow goes down.
	if (bInHeld && !bHeld[0] && !bHeld[1])
	{
		const float Range = ViewPitchDegrees > 0.f ? ArcUpDegrees : ArcDownDegrees;
		// A blade's arc is tipped with the view itself, so its mouse starts in the middle.
		const bool bBladeArc = bArmed[0] || bArmed[1];
		Aim = FVector2D(0.0, bBladeArc ? 0.f : FMath::Clamp(ViewPitchDegrees / FMath::Max(Range, 1.f), -1.f, 1.f));
		MouseAim = Aim;
		AimSpeed = FVector2D::ZeroVector;
		PendingMouse = FVector2D::ZeroVector;
		MouseCarry = FVector2D::ZeroVector;
		Punch = 0.f;
	}
	bHeld[Slot] = bInHeld;
}

void UAedirFistArms::AddMouse(const FVector2D& Delta)
{
	if (IsSteering())
	{
		PendingMouse += Delta;
		// What the hands lift goes with it.
		if (const AAedirCreature* Own = Cast<AAedirCreature>(GetOwner()); Own && Own->Interaction)
		{
			Own->Interaction->AddLiftMouse(Delta);
		}
	}
}

void UAedirFistArms::KnockBack(EAedirHand Hand, const FVector& Off)
{
	// The blow is over: the arm comes back in to its guard, off what it struck.
	const int32 Slot = Index(Hand);
	KnockOff[Slot] = Off.GetClampedToMaxSize(KnockOffMaxCm);
	KnockOffLeft[Slot] = KnockOff[Slot].IsNearlyZero() ? 0.f : KnockOffSeconds;
	if (PunchSlot == Slot || !(HeldNow(0) && HeldNow(1)))
	{
		Punch = 0.f;
		PunchHoldLeft = 0.f;
		MouseCarry = FVector2D::ZeroVector;
		AimSpeed *= -KnockBackAimShare;
	}
}

bool UAedirFistArms::GetArm(EAedirHand Hand, FVector& OutFistWorld, FVector& OutElbowWorld, float& OutAlpha) const
{
	const int32 Slot = Index(Hand);
	OutFistWorld = FistWorld[Slot];
	OutElbowWorld = ElbowWorld[Slot];
	OutAlpha = ShownAlpha[Slot];
	return OutAlpha > 0.f;
}

void UAedirFistArms::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	{
		const UAedirBalanceComponent* OwnBalance = GetOwner() ? GetOwner()->FindComponentByClass<UAedirBalanceComponent>() : nullptr;
		// Lying awake on the ground the arms guard and strike as they do standing, about the chest as it lies; getting up one
		// does as well, the other bearing the body on the ground.
		bOnGround[0] = OwnBalance && OwnBalance->IsHandOnGround(0);
		bOnGround[1] = OwnBalance && OwnBalance->IsHandOnGround(1);
		const bool bRising = OwnBalance && (OwnBalance->IsHoisting() || OwnBalance->IsGettingUp() || OwnBalance->IsSettling());
		CalmLeft = bRising ? RisingCalmSeconds : FMath::Max(CalmLeft - DeltaTime, 0.f);
		bTwoHandPaused = OwnBalance && (OwnBalance->IsRagdoll() || bRising || bOnGround[0] || bOnGround[1]);
		const AAedirCreature* OwnCreature = Cast<AAedirCreature>(GetOwner());
		const UAedirWoundComponent* OwnWounds = OwnCreature ? OwnCreature->Wounds.Get() : nullptr;
		bArmUseless[0] = OwnWounds && OwnWounds->HasUselessArm(true);
		bArmUseless[1] = OwnWounds && OwnWounds->HasUselessArm(false);
	}
	FlinchLeft[0] = FMath::Max(FlinchLeft[0] - DeltaTime, 0.f);
	FlinchLeft[1] = FMath::Max(FlinchLeft[1] - DeltaTime, 0.f);
	for (int32 HeldSlot = 0; HeldSlot < 2; ++HeldSlot)
	{
		HeldLeft[HeldSlot] = FMath::Max(HeldLeft[HeldSlot] - DeltaTime, 0.f);
		if (HeldLeft[HeldSlot] <= 0.f)
		{
			HeldShare[HeldSlot] = 0.f;
		}
	}
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	if (!Owner || DeltaTime <= 0.f)
	{
		return;
	}

	// Which hands hold a blade swung like a fist; both hands on one only while the left is still empty.
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const AAedirItemActor* Item = AedirFistsHeldItem(Owner, Slot);
		bArmed[Slot] = IsOneHandBlade(Item) && AedirFistsHeldItem(Owner, 1 - Slot) != Item;
	}
	if (bTwoHand && !CanTakeBothHands())
	{
		bTwoHand = false;
		bOffHandOut = false;
	}
	// A blade has no still middle: it answers the mouse from the first move.
	const float DeadZone = bArmed[0] || bArmed[1] ? 0.f : CenterDeadZone;

	// Where the mouse stands, as shares of its travel, and how fast it came in towards the middle across. The mouse is
	// eased in over a moment, and the arms follow where it stands as a weight does: fists quickly, a blade more slowly.
	const bool bSteering = IsSteering();
	float Inward = 0.f;
	MouseCarry += PendingMouse;
	const FVector2D MouseNow = MouseSmoothSeconds > KINDA_SMALL_NUMBER ? MouseCarry * (1.f - FMath::Exp(-DeltaTime / MouseSmoothSeconds)) : MouseCarry;
	MouseCarry -= MouseNow;
	if (bSteering && !bDevFrozen)
	{
		const float Before = static_cast<float>(MouseAim.X);
		// One arm alone goes across past the middle only this share of the arc on the other side.
		const double OtherSide = DeadZone + SingleArmAcrossShare * (1.f - DeadZone);
		// A blade alone goes further, so its wrist can turn back in and lay it round behind.
		const double BladeOtherSide = DeadZone + BladeAloneAcrossShare * (1.f - DeadZone);
		const double AcrossMin = HeldNow(1) && !HeldNow(0) ? -(bArmed[1] ? BladeOtherSide : OtherSide) : -1.0;
		const double AcrossMax = HeldNow(0) && !HeldNow(1) ? (bArmed[0] ? BladeOtherSide : OtherSide) : 1.0;
		MouseAim.X = FMath::Clamp(MouseAim.X + MouseNow.X / FMath::Max(MouseFieldAcross, 1.f), AcrossMin, AcrossMax);
		const FVector2D AimBefore(Before, MouseAim.Y);
		MouseAim.Y = FMath::Clamp(MouseAim.Y + MouseNow.Y / FMath::Max(MouseFieldUpDown, 1.f), -1.0, 1.0);
		const float After = static_cast<float>(MouseAim.X);
		// A blade or a fist moved quickly, any way, takes breath: a blade more.
		const float Travel = static_cast<float>(FVector2D::Distance(AimBefore, MouseAim));
		const bool bBladeUp = (HeldNow(0) && bArmed[0]) || (HeldNow(1) && bArmed[1]);
		const bool bFistUp = (HeldNow(0) && !bArmed[0]) || (HeldNow(1) && !bArmed[1]);
		if ((bBladeUp || bFistUp) && Travel / DeltaTime > PunchSlowSpeed)
		{
			SpendStamina(Travel * 0.5f * (bBladeUp ? BladeFastMoveStaminaPerField : FistFastMoveStaminaPerField));
		}
		// Through the middle, only the way in to it counts as coming in.
		const float InwardShare = FMath::Sign(Before) == FMath::Sign(After) ? FMath::Abs(Before) - FMath::Abs(After) : FMath::Abs(Before);
		// A blade drawn fast either way cuts in one turn; it keeps to that while the stroke lasts and lets go of it slowly.
		// The arm's own pace counts as well as the mouse's: the mouse thrown and stopped, the arm is still on its way round
		// behind it, and the cut goes on in its one turn until the arm has got there instead of turning back to two steps.
		const float AcrossSpeed = FMath::Max(FMath::Abs(After - Before) / DeltaTime, FMath::Abs(static_cast<float>(AimSpeed.X)) * BladeOneTurnArmShare);
		const float Fast = FMath::Clamp((AcrossSpeed - BladeOneTurnSpeedMin) / FMath::Max(BladeOneTurnSpeedMax - BladeOneTurnSpeedMin, KINDA_SMALL_NUMBER), 0.f, 1.f);
		OneTurnSlowFor = Fast >= OneTurn ? 0.f : OneTurnSlowFor + DeltaTime;
		OneTurn = Fast > OneTurn ? FMath::FInterpConstantTo(OneTurn, Fast, DeltaTime, BladeOneTurnRiseRate)
			: FMath::FInterpConstantTo(OneTurn, 0.f, DeltaTime, BladeOneTurnFadeRate * FMath::Clamp((OneTurnSlowFor - BladeOneTurnHoldSeconds) / FMath::Max(BladeOneTurnFadeEaseSeconds, 0.01f), 0.f, 1.f));
		Inward = FMath::Max(InwardShare, 0.f) / DeltaTime;
		if (InwardShare > 0.f)
		{
			PunchSlot = Before > 0.f ? 1 : 0;
		}

		// The arms go after the mouse as a weight on a spring, in small steps so a long frame does not throw them off.
		const AAedirItemActor* Blade = AedirFistsHeldItem(Owner, bArmed[1] ? 1 : 0);
		const bool bBladeHeld = (HeldNow(0) && bArmed[0]) || (HeldNow(1) && bArmed[1]);
		float Hz = FistAimHz;
		float Damping = FistAimDamping;
		float MostSpeed = 0.f;
		float MostAccel = 0.f;
		if (bBladeHeld && Blade)
		{
			const float Heavier = FMath::Sqrt(BladeAimRefKg / FMath::Max(Blade->Weight, 0.1f));
			MostAccel = BladeAimMaxAccel * FMath::Clamp(Heavier, BladeAimMinShare, BladeAimMaxShare) * FMath::Lerp(1.f, TwoHandAccelShare, GripAlpha);
			Hz = BladeAimHz * FMath::Clamp(Heavier, BladeAimMinShare, BladeAimMaxShare) * (bTwoHand ? TwoHandAimShare : 1.f);
			Damping = bTwoHand ? TwoHandAimDamping : BladeAimDamping;
			MostSpeed = BladeAimMaxSpeed * FMath::Clamp(Heavier, BladeAimMinShare, BladeAimMaxShare) * (bTwoHand ? TwoHandAimShare : 1.f);
		}
		// Out of breath, slower.
		const UAedirStatsComponent* Breath = Owner->FindComponentByClass<UAedirStatsComponent>();
		const float Tired = Breath && TiredFrom > KINDA_SMALL_NUMBER ? FMath::Clamp((TiredFrom - Breath->GetStaminaFraction()) / TiredFrom, 0.f, 1.f) : 0.f;
		Hz *= FMath::Lerp(1.f, TiredSpeedShare, Tired);
		const float W = UE_TWO_PI * FMath::Max(Hz, 0.5f);
		const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaTime * W / 0.25f), 1, 32);
		const float Step = DeltaTime / Steps;
		// Swung in both hands the blade runs on round past the end of the mouse's field before the arms bring it back.
		const double RunOn = 1.0 + (bBladeHeld ? FMath::Max(TwoHandRunOnShare, 0.f) * GripAlpha : 0.f);
		// The ends of the field the arms may go to: one arm alone no further across than its mouse may go.
		const double XLow = AcrossMin * RunOn;
		const double XHigh = AcrossMax * RunOn;
		// How hard the arms can stop at an end: a blade by its weight, a fist on its spring.
		const double EdgeBrake = MostAccel > 0.f ? MostAccel * FMath::Max(BladeEdgeBrakeShare, 0.1f) * FMath::Lerp(1.f, TiredSpeedShare, Tired) : W * W;
		// Going out towards an end no faster than it can stop by it.
		const auto Brake = [EdgeBrake](double& Speed, double Now, double Low, double High, double Scale)
		{
			Speed = FMath::Min(Speed, FMath::Sqrt(2.0 * EdgeBrake * Scale * FMath::Max(High - Now, 0.0)));
			Speed = FMath::Max(Speed, -FMath::Sqrt(2.0 * EdgeBrake * Scale * FMath::Max(Now - Low, 0.0)));
		};
		for (int32 Index = 0; Index < Steps; ++Index)
		{
			// A blade's weight is felt as how fast it can be got going or stopped: no faster than MostAccel either way, so it
			// starts slowly, and once going it runs on past where the mouse stopped before the arms have it back.
			// A blade's limits are measured with its up and down taken UpDown times shorter, so it goes that much faster there.
			const double UpDown = MostAccel > 0.f ? FMath::Max(BladeAimUpDownSpeedShare, 0.1f) : 1.0;
			FVector2D Accel = (MouseAim - Aim) * (W * W) - AimSpeed * (2.f * Damping * W);
			if (MostAccel > 0.f)
			{
				Accel = FVector2D(Accel.X, Accel.Y / UpDown).GetClampedToMaxSize(MostAccel * FMath::Lerp(1.f, TiredSpeedShare, Tired));
				Accel.Y *= UpDown;
			}
			AimSpeed += Accel * Step;
			if (MostSpeed > 0.f)
			{
				AimSpeed = FVector2D(AimSpeed.X, AimSpeed.Y / UpDown).GetClampedToMaxSize(MostSpeed * FMath::Lerp(1.f, TiredSpeedShare, Tired));
				AimSpeed.Y *= UpDown;
			}
			Brake(AimSpeed.X, Aim.X, XLow, XHigh, 1.0);
			Brake(AimSpeed.Y, Aim.Y, -1.0, 1.0, UpDown);
			Aim += AimSpeed * Step;
			// At an end it stops there, its speed that way spent, rather than pressing on into it.
			if (Aim.X <= XLow || Aim.X >= XHigh)
			{
				Aim.X = FMath::Clamp(Aim.X, XLow, XHigh);
				AimSpeed.X = 0.0;
			}
			if (FMath::Abs(Aim.Y) >= 1.0)
			{
				Aim.Y = FMath::Clamp(Aim.Y, -1.0, 1.0);
				AimSpeed.Y = 0.0;
			}
		}
	}
	PendingMouse = FVector2D::ZeroVector;
	if (!bSteering)
	{
		OneTurn = FMath::FInterpConstantTo(OneTurn, 0.f, DeltaTime, BladeOneTurnFadeRate);
		MouseCarry = FVector2D::ZeroVector;
		MouseAim = Aim;
		AimSpeed = FVector2D::ZeroVector;
	}

	// Fast in towards the middle the arc reaches out; slow, still or let go, it comes back in to the guard.
	float PunchWanted = bSteering ? FMath::Clamp((Inward - PunchSlowSpeed) / FMath::Max(PunchFastSpeed - PunchSlowSpeed, KINDA_SMALL_NUMBER), 0.f, 1.f) : 0.f;
	// Thrown, the punch stays out while the arm, behind the mouse on its spring, is still coming round in to the middle, and
	// PunchHoldSeconds after: it lands straight out in front instead of spending itself at the side on the way in.
	// Coming back from running on past the end of the field is not coming in.
	const bool bArmComingIn = bSteering && Punch > 0.f && FMath::Abs(static_cast<float>(Aim.X)) > CenterDeadZone && FMath::Abs(Aim.X) < 1.0 && FMath::Sign(AimSpeed.X) == -FMath::Sign(Aim.X);
	// Either hand holding a blade makes it a cut: drawn in from the empty hand's side the punch is that hand's, yet the blade
	// is what swings.
	const bool bBladePunch = (bArmed[0] && HeldNow(0)) || (bArmed[1] && HeldNow(1));
	const float HoldShare = bBladePunch ? FMath::Clamp(BladePunchHoldShare, 0.f, 1.f) : 1.f;
	PunchHoldLeft = bArmComingIn ? PunchHoldSeconds * HoldShare : FMath::Max(PunchHoldLeft - DeltaTime, 0.f);
	if (bSteering && PunchHoldLeft > 0.f)
	{
		PunchWanted = FMath::Max(PunchWanted, Punch);
	}
	// Thrown out, the punch waits there for the real hand to get to it, and a moment longer.
	{
		const USkeletalMeshComponent* HandMesh = Owner->GetMesh();
		const FName HandBone = PunchSlot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
		if (!bSteering || Punch < 0.2f || !HandMesh || HandMesh->GetBoneIndex(HandBone) == INDEX_NONE)
		{
			bPunchWaiting = false;
			PunchArrivedLeft = 0.f;
		}
		else if (!bPunchWaiting && PunchArrivedLeft <= 0.f && Punch >= PunchArriveFromShare && PunchWanted >= Punch)
		{
			bPunchWaiting = true;
			PunchWaitFor = 0.f;
			PunchHandLastCm = static_cast<float>(FVector::Dist(HandMesh->GetBoneLocation(HandBone), FistWorld[PunchSlot]));
			PunchStalledFrames = 0;
		}
		else if (bPunchWaiting)
		{
			PunchWaitFor += DeltaTime;
			const float HandCm = static_cast<float>(FVector::Dist(HandMesh->GetBoneLocation(HandBone), FistWorld[PunchSlot]));
			const float Scale = static_cast<float>(Owner->GetActorScale3D().X);
			const bool bThere = HandCm <= PunchArriveCm * Scale;
			// Not a centimetre nearer for a tenth of a second: the arm is as far out as it goes.
			PunchStalledFrames = HandCm >= PunchHandLastCm - 0.1f ? PunchStalledFrames + 1 : 0;
			const bool bStalled = PunchWaitFor > 0.1f && PunchStalledFrames * DeltaTime >= 0.1f;
			if (bThere || bStalled || PunchWaitFor >= PunchArriveMaxSeconds)
			{
				bPunchWaiting = false;
				PunchArrivedLeft = PunchArrivedHoldSeconds * HoldShare;
				static const IConsoleVariable* PunchLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
				UE_CLOG(PunchLog && PunchLog->GetInt() != 0, LogAedir, Log, TEXT("[Fists] %s's punch waited %.2f s out for the hand, %.1f cm off it (%s)"), *GetNameSafe(Owner), PunchWaitFor, HandCm,
					bThere ? TEXT("there") : bStalled ? TEXT("no nearer") : TEXT("out of time"));
			}
			PunchHandLastCm = HandCm;
		}
		else
		{
			PunchArrivedLeft = FMath::Max(PunchArrivedLeft - DeltaTime, 0.f);
		}
		if (bPunchWaiting || PunchArrivedLeft > 0.f)
		{
			PunchWanted = FMath::Max(PunchWanted, Punch);
		}
	}
	if (!bDevFrozen)
	{
		const float Before = Punch;
		const UAedirStatsComponent* Breath = Owner->FindComponentByClass<UAedirStatsComponent>();
		const float Tired = Breath && TiredFrom > KINDA_SMALL_NUMBER ? FMath::Clamp((TiredFrom - Breath->GetStaminaFraction()) / TiredFrom, 0.f, 1.f) : 0.f;
		// An arm someone holds goes out the slower, the harder it is held.
		const float HeldSlow = FMath::Lerp(1.f, HeldPunchSpeedShare, HeldShare[PunchSlot]);
		float Next = FMath::FInterpConstantTo(Punch, PunchWanted, DeltaTime, (PunchWanted > Punch ? PunchOutRate * HeldSlow : bBladePunch ? BladePunchBackRate : PunchBackRate) * FMath::Lerp(1.f, TiredSpeedShare, Tired));
		// Going out costs breath: as far as what is left pays for, and no further. A blade costs more than a fist.
		const float Cost = bArmed[PunchSlot] && HeldNow(PunchSlot) ? BladeSwingStaminaCost : PunchStaminaCost;
		if (Next > Before && Cost > 0.f)
		{
			const UAedirStatsComponent* Stats = Owner->FindComponentByClass<UAedirStatsComponent>();
			if (Stats)
			{
				Next = FMath::Min(Next, Before + Stats->GetStamina() / Cost);
			}
			SpendStamina((Next - Before) * Cost);
		}
		bPunchRising = Next > Before + KINDA_SMALL_NUMBER;
		Punch = Next;
	}
	if (Punch > PeakPunch)
	{
		PeakPunch = Punch;
		PeakAim = Aim;
	}

	// Across the dead zone in the middle the guard stays; past it the fists go round the arc.
	const float AcrossAbs = FMath::Abs(static_cast<float>(Aim.X));
	const float Across = FMath::Sign(static_cast<float>(Aim.X)) * FMath::Max(AcrossAbs - DeadZone, 0.f) / FMath::Max(1.f - DeadZone, KINDA_SMALL_NUMBER);
	const float Theta = FMath::DegreesToRadians(Across * ArcDegrees * 0.5f);
	const float UpDown = static_cast<float>(Aim.Y);

	// The frame of the body, turned with it but always upright.
	const FRotator Yaw(0.f, Owner->GetActorRotation().Yaw, 0.f);
	const FVector Forward = Yaw.RotateVector(FVector::ForwardVector);
	const FVector Right = Yaw.RotateVector(FVector::RightVector);
	const FVector Up = FVector::UpVector;
	const USkeletalMeshComponent* Mesh = Owner->GetMesh();
	if (Mesh)
	{
		for (int32 Arm = 0; Arm < 2; ++Arm)
		{
			const FVector ShoulderAt = Mesh->GetBoneLocation(Arm == 1 ? TEXT("upperarm_r") : TEXT("upperarm_l"));
			const FVector ElbowAt = Mesh->GetBoneLocation(Arm == 1 ? TEXT("lowerarm_r") : TEXT("lowerarm_l"));
			const FVector WristAt = Mesh->GetBoneLocation(Arm == 1 ? TEXT("hand_r") : TEXT("hand_l"));
			const double Length = FVector::Dist(ShoulderAt, ElbowAt) + FVector::Dist(ElbowAt, WristAt);
			PeakStraight[Arm] = FMath::Max(PeakStraight[Arm], Length > KINDA_SMALL_NUMBER ? static_cast<float>(FVector::Dist(ShoulderAt, WristAt) / Length) : 0.f);
			const FVector ChestAt = (Mesh->GetBoneLocation(TEXT("upperarm_l")) + Mesh->GetBoneLocation(TEXT("upperarm_r"))) * 0.5;
			PeakAhead[Arm] = FMath::Max(PeakAhead[Arm], static_cast<float>(FVector::DotProduct(WristAt - ChestAt, Owner->GetActorForwardVector())));
		}
	}
	MeasureBladeGoing(DeltaTime);
	const FVector ShoulderL = Mesh ? Mesh->GetBoneLocation(TEXT("upperarm_l")) : Owner->GetActorLocation() - Right * 18.f + Up * 45.f;
	const FVector ShoulderR = Mesh ? Mesh->GetBoneLocation(TEXT("upperarm_r")) : Owner->GetActorLocation() + Right * 18.f + Up * 45.f;
	const FVector Chest = (ShoulderL + ShoulderR) * 0.5;
	// Every reach and height of the guard and the arcs is for a body of the usual size: a bigger, stronger one reaches as much
	// further as it is bigger, a smaller one less.
	const UAedirStatsComponent* GrowthStats = Owner->FindComponentByClass<UAedirStatsComponent>();
	const float BodyScale = GrowthStats ? GrowthStats->GetStrengthGrowth() : 1.f;

	// Up and down the guard turns round the chest as a whole, so its shape holds.
	const float Phi = FMath::DegreesToRadians(UpDown > 0.f ? UpDown * ArcUpDegrees : UpDown * ArcDownDegrees);

	// The elbow goes from down by the ribs, the two a little apart, to up behind the fist as the arm is drawn round.
	const float Lift = FMath::SmoothStep(ElbowLiftFrom, ElbowLiftTo, AcrossAbs);
	const float HalfSpread = FMath::DegreesToRadians(ElbowSpreadDegrees * 0.5f);
	const float AimSide = FMath::Sign(static_cast<float>(Aim.X));
	const bool bBoth = HeldNow(0) && HeldNow(1);
	// A blade's arc tipped with the view, about the axis across the body through the chest.
	const float ViewPitch = static_cast<float>(FRotator::NormalizeAxis(Owner->GetControlRotation().Pitch));
	const float LookTilt = FMath::DegreesToRadians(FMath::Clamp(ViewPitch * BladeLookTiltShare, -BladeLookTiltDownMaxDegrees, BladeLookTiltUpMaxDegrees));
	float Raised = 0.f;
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const float Side = Slot == 1 ? 1.f : -1.f;
		Alpha[Slot] = FMath::FInterpConstantTo(Alpha[Slot], HeldNow(Slot) ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(RaiseSeconds, KINDA_SMALL_NUMBER));
		// In both hands the left one stays on the grip, whether the blade is up or not, until it is let go.
		if (Slot == 0)
		{
			GripAlpha = bTwoHandPaused ? 0.f : FMath::FInterpConstantTo(GripAlpha, bTwoHand && !bOffHandOut && FlinchLeft[0] <= 0.f ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(RaiseSeconds, KINDA_SMALL_NUMBER));
		}
		Raised = FMath::Max(Raised, Alpha[Slot]);
		// With both arms up, only the arm on the side the mouse is drawn to goes round the arc and only the arm that came in
		// punches; the other keeps its guard. One arm alone goes all the way round.
		const bool bFollows = !bBoth || AimSide == Side;
		const bool bBlade = bArmed[Slot];
		// Over to the other side a blade goes round a shorter way.
		const float ArmTheta = bFollows ? Theta * (bBlade && Theta * Side < 0.f ? BladeCrossArcShare : 1.f) : 0.f;
		const float ArmPunch = (!bBoth || Slot == PunchSlot) ? Punch : 0.f;
		const float Raise = FMath::Max(UpDown, 0.f);
		// The arc: in at the sides, out at the middle as far as the punch carries it.
		const float SinT = FMath::Sin(ArmTheta);
		const float CosT = FMath::Cos(ArmTheta);
		// A blade is held further out, and reaches up further over the head.
		// In both hands, drawn to its own side, it stays nearer the chest, where the second arm reaches it.
		const float FistLower = bBlade ? 0.f : FMath::Max(-UpDown, 0.f);
		const float FistRaise = bBlade ? 0.f : Raise;
		// Lowered, a fist's far points at the sides come in nearer the body (FallingSideInShare), so it comes down from there.
		const float OwnSideRadius = FMath::Lerp(bBlade ? BladeSideRadiusCm : SideRadiusCm, TwoHandSideRadiusCm, Slot == 1 && bBlade ? GripAlpha : 0.f) * (1.f - FistLower * FallingSideInShare);
		const float Radius = FMath::Lerp(bBlade ? BladeGuardForwardCm : GuardForwardCm, bBlade && Theta * Side < 0.f ? BladeCrossRadiusCm : OwnSideRadius, FMath::Abs(SinT)) + ArmPunch * PunchReachCm * (bBlade && Slot == 1 ? FMath::Lerp(1.f, TwoHandPunchReachShare, GripAlpha) : 1.f) * CosT * CosT + (bBlade ? Raise * BladeUpReachCm + ArmPunch * BladeLookUpPunchCm * FMath::Clamp(ViewPitch / FMath::Max(BladeLookUpFullDegrees, 1.f), 0.f, 1.f) + FMath::Max(-UpDown, 0.f) * BladeDownReachCm : FMath::Max(-UpDown, 0.f) * FistDownReachCm);
		const FVector Out = Forward * CosT + Right * SinT;
		const FVector Along = -Forward * SinT + Right * CosT;
		// Round towards the side the height of the middle falls away and turns the other way, so a raised fist comes down
		// across and a lowered one up.
		// A blade goes on up round over the head and back.
		// and further down, to strike low.
		const float ArmUp = bBlade ? FMath::DegreesToRadians(UpDown > 0.f ? UpDown * BladeArcUpDegrees : UpDown * BladeArcDownDegrees) : Phi;
		// A blade keeps some of it the same way at the side, so the sweep is tipped up or down with the mouse.
		const float ArmPhi = ArmUp * (bBlade ? FMath::Lerp(1.f, BladeArcSideKeep, FMath::Abs(SinT)) : 1.f - (1.f + ArcSideReverse) * FMath::Abs(SinT));
		const float SinP = FMath::Sin(ArmPhi);
		const float CosP = FMath::Cos(ArmPhi);
		// Tips a direction of the level guard up round the chest, about the axis across this arm's way out.
		const auto Tip = [&](const FVector& V)
		{
			const double A = FVector::DotProduct(V, Out);
			const double B = FVector::DotProduct(V, Up);
			return V - Out * A - Up * B + Out * (A * CosP - B * SinP) + Up * (A * SinP + B * CosP);
		};
		// A blade held up in the middle is lower, before the chest; raised or drawn round it comes up nearer the fist's height.
		const float Height = GuardHeightCm - (bBlade ? (BladeGuardDropCm * (1.f - FMath::Abs(SinT)) + BladeHoldLowerCm) * (1.f - Raise) : 0.f);
		// Lowered, round at the sides the fist is drawn further back too (FallingSideBackCm), so it is brought down from above
		// and behind rather than swept across from up high.
		const FVector FistFromChest = Tip(Out * Radius + Along * (Side * GuardGapCm * 0.5f) + Up * Height) - Forward * (FMath::Abs(SinT) * FistLower * FallingSideBackCm);
		const FVector GuardPole = -Forward * 0.25f + Right * (Side * FMath::Sin(HalfSpread)) - Up * FMath::Cos(HalfSpread);
		const float LiftAngle = FMath::DegreesToRadians(bBlade ? BladeElbowLiftDegrees : ElbowLiftDegrees);
		// Lifted, the elbow goes back and out behind the fist, about level.
		const FVector LiftPole = (-Forward + Right * Side).GetSafeNormal() * FMath::Cos(LiftAngle) + Up * FMath::Sin(LiftAngle);
		// Only the arm drawn back to its own side lifts its elbow; the one brought across keeps it down.
		// Held in both hands the blade is thrust out by both arms together, the elbows staying down.
		const float PunchLift = PunchElbowLift * (bBlade ? FMath::Lerp(1.f, TwoHandPunchElbowLiftShare, GripAlpha) : 1.f);
		const float OwnLift = FMath::Max(AimSide == Side ? Lift : 0.f, ArmPunch * PunchLift);
		FVector PoleLevel = FMath::Lerp(GuardPole.GetSafeNormal(), LiftPole.GetSafeNormal(), OwnLift).GetSafeNormal();
		// Raised the elbow is held higher (RisingElbowRaise), so a fist going up comes in round from the side and not from
		// below; lowered it is held a little higher too (FallingElbowRaise), so the fist comes straight down. The fist itself
		// stays where it was.
		PoleLevel = (PoleLevel + Up * (FistRaise * RisingElbowRaise + FistLower * FallingElbowRaise)).GetSafeNormal();
		// One arm alone brought across past the middle turns its elbow out from the shoulder, so the arm goes round the body
		// and not into it.
		// A blade's elbow goes out before the chest and down instead (BladeCrossElbowWay).
		if (!bBoth && AimSide != 0.f && AimSide != Side)
		{
			const FVector CrossPole = bBlade ? (Forward * BladeCrossElbowWay.X + Right * (Side * BladeCrossElbowWay.Y) + Up * BladeCrossElbowWay.Z).GetSafeNormal() : (Right * Side + Up * 0.25f).GetSafeNormal();
			// Cut over in one turn the elbow is left where the guard had it and goes out as the cut is let go of, so the arm is
			// not wrung round about its own line at the end of a fast swing.
			const float CrossShare = bBlade ? BladeCrossElbowShare * (1.f - OneTurn) : CrossElbowOut;
			PoleLevel = FMath::Lerp(PoleLevel, CrossPole, CrossShare * FMath::Clamp(FMath::Abs(SinT) / FMath::Max(FMath::Sin(FMath::DegreesToRadians(SingleArmAcrossShare * ArcDegrees * 0.5f)), 0.01f), 0.f, 1.f)).GetSafeNormal();
		}
		const FVector Shoulder = Slot == 1 ? ShoulderR : ShoulderL;
		const float SinL = FMath::Sin(bBlade ? LookTilt : 0.f);
		const float CosL = FMath::Cos(bBlade ? LookTilt : 0.f);
		const auto Look = [&](const FVector& V)
		{
			const double A = FVector::DotProduct(V, Forward);
			const double B = FVector::DotProduct(V, Up);
			return V - Forward * A - Up * B + Forward * (A * CosL - B * SinL) + Up * (A * SinL + B * CosL);
		};
		FistWorld[Slot] = Chest + Look(FistFromChest) * BodyScale;
		// Thrust out in both hands, the blade goes out and a little down, so the arms reach on below the shoulders and the
		// elbows are not drawn up with them.
		if (bBlade)
		{
			FistWorld[Slot] -= Up * (ArmPunch * TwoHandPunchDropCm * BodyScale * (Slot == 1 ? GripAlpha : 0.f));
		}
		const FVector Pole = Look(Tip(PoleLevel));
		// Out at its own side the fist turns over, palm down; brought across or in the guard it stays upright. A blade's wrist
		// turns out the other way there, and the nearer the middle, the more its point is brought round ahead.
		FistTurn[Slot] = (bFollows && AimSide == Side ? FMath::Abs(SinT) : 0.f) * SideFistTurnDegrees * Side;
		// A blade drawn either way: first in, the point kept on the other, then on its own side back out past where it
		// started, across on to a little in.
		// In both hands the second step comes later.
		const float Split = FMath::Clamp(FMath::Lerp(BladeSideTurnSplit, BladeTwoHandTurnSplit, bBlade ? GripAlpha : 0.f), 0.01f, 0.99f);
		const bool bOwnSide = AimSide == Side;
		const float Share = bFollows && AimSide != 0.f ? FMath::Min(FMath::Abs(Across), 1.f) : 0.f;
		if (bBlade)
		{
			// Past the middle of the way to its own side the turn in is left quickly, so the point swings out from the head.
			const float Past = (Share - Split) / (1.f - Split);
			const float OneHandOut = bOwnSide ? 1.f - FMath::Pow(1.f - FMath::Clamp(Past, 0.f, 1.f), FMath::Max(BladeSideOutEase, 1.f)) : Past;
			// In both hands it leaves the first turn slowly and comes slowly into the second.
			const float OutShare = FMath::Lerp(OneHandOut, FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Past, 0.f, 1.f)), bBladeTwoHandEasedTurn ? GripAlpha : 0.f);
			const float SideOut = FMath::Lerp(BladeSideOutDegrees, BladeTwoHandSideOutDegrees, GripAlpha);
			const float CrossEnd = FMath::Lerp(BladeCrossTurnDegrees, BladeTwoHandCrossTurnDegrees, GripAlpha);
			const float SideIn = FMath::Lerp(BladeSideInDegrees, BladeTwoHandSideInDegrees, GripAlpha);
			const float TwoTurns = Share <= Split
				? FMath::Lerp(0.f, bOwnSide ? SideIn : BladeCrossInDegrees, Share / Split)
				: FMath::Lerp(bOwnSide ? SideIn : BladeCrossInDegrees, bOwnSide ? -SideOut : CrossEnd, OutShare);
			// Fast, the wrist goes the one way all along, the edge leading.
			const float OneWay = FMath::Lerp(0.f, bOwnSide ? -SideOut : CrossEnd, Share);
			FistTurn[Slot] = FMath::Lerp(TwoTurns, OneWay, OneTurn) * Side;
		}
		// Either way it keeps looking ahead while the wrist turns in, and lets go of that from there on. Raised or lowered the
		// hand is not turned about the forearm: only the wrist bends, so a blow comes straight down. Cut in one turn, it lets
		// go of looking ahead all along the way.
		const float Ahead = FMath::Lerp(Share <= Split ? 1.f : 1.f - (Share - Split) / (1.f - Split), 1.f - Share, OneTurn);
		BladeAhead[Slot] = bBlade ? Ahead : 0.f;
		// The way the knuckles (and so the blade) lean, tipped up or down round the chest with the arm.
		BladeLean[Slot] = Look(Tip(FMath::Lerp((Up - Forward).GetSafeNormal(), Up, Ahead).GetSafeNormal())).GetSafeNormal();
		// Raised or lowered, the point is no longer bent round ahead and up by the wrist.
		const float Lower = FMath::Max(-UpDown, 0.f);
		BladeAim[Slot] = bBlade ? Ahead * (1.f - Raise) * (1.f - Lower) : 0.f;
		// Up at either side from the middle of the way there on, up raised, down lowered.
		// Brought across to the other side it stays straight.
		const float SideLinear = bFollows && bOwnSide ? FMath::Clamp((FMath::Abs(Across) - Split) / (1.f - Split), 0.f, 1.f) : 0.f;
		// In both hands it bends up eased in and out too, not from the first step past the split at its full pace.
		const float SideStepped = FMath::Lerp(SideLinear, FMath::SmoothStep(0.f, 1.f, SideLinear), bBlade && bBladeTwoHandEasedTurn ? GripAlpha : 0.f);
		// Cut in one turn, the wrist bends up evenly over the whole way out instead of all of it from the split on, so a fast
		// swing does not tip its point up in a second step past the middle.
		const float SideShare = FMath::Lerp(SideStepped, bFollows && bOwnSide ? FMath::SmoothStep(0.f, 1.f, Share) : 0.f, bBlade ? OneTurn : 0.f);
		// Drawn round and raised at once, the larger of the two, not both on top of each other.
		// Raised, the side's bend gives way to the raise's, so over the head the point is not thrown back.
		// A blade moved slowly bends its wrist down as it is raised, and up (in both hands) or a little down (in one) as it is
		// drawn across.
		const float Slow = bBlade ? 1.f - OneTurn : 0.f;
		// On the way out to its own side the wrist is already bent up by the split, so the point keeps looking ahead.
		const bool bOwnWay = bFollows && bOwnSide && AimSide != 0.f;
		const float OwnUp = bBlade && bOwnWay ? FMath::SmoothStep(0.f, Split, Share) * Slow * FMath::Lerp(BladeOwnSideWristUpDegrees, BladeTwoHandOwnSideWristUpDegrees, GripAlpha) : 0.f;
		const float SideBend = FMath::Max(SideShare * FMath::Lerp(BladeSideWristUpDegrees, BladeTwoHandSideWristUpDegrees, bBlade ? GripAlpha : 0.f), OwnUp) * (1.f - Raise);
		const float RaisedBend = FMath::Lerp(FMath::Max(SideBend, Raise * BladeRaiseWristUpDegrees), SideBend - Raise * BladeRaiseSlowWristDownDegrees, Slow);
		BladeWristUp[Slot] = bBlade ? RaisedBend - Lower * BladeLowerWristDownDegrees + BladeGroundLift[Slot] : 0.f;
		// Going by the head on the way across, the blade is bent down out of the way and comes up again at the side.
		if (bBlade)
		{
			const float CrossSlow = bFollows && !bOwnSide && AimSide != 0.f ? Slow : 0.f;
			BladeWristUp[Slot] -= FMath::Sin(UE_PI * FMath::Clamp(FMath::Abs(static_cast<float>(Aim.X)), 0.f, 1.f)) * (1.f - Raise) * BladeSweepWristDownDegrees * (1.f - CrossSlow) * (bOwnWay ? OneTurn : 1.f) * FMath::Lerp(1.f, BladeTwoHandSweepWristDownShare, GripAlpha);
			const float Peak = FMath::Clamp(BladeCrossWristUpPeak, 0.01f, 0.99f);
			const float Bump = Share <= Peak ? FMath::SmoothStep(0.f, 1.f, Share / Peak) : 1.f - FMath::SmoothStep(0.f, 1.f, (Share - Peak) / (1.f - Peak));
			BladeWristUp[Slot] += CrossSlow * (1.f - Raise) * Bump * FMath::Lerp(BladeAloneCrossWristUpDegrees, BladeTwoHandCrossWristUpDegrees, GripAlpha);
			// Going on round past the head on the other side it bends down, most at the peak, and back by the end.
			const FVector Down = BladeCrossWristDownStartPeakEnd;
			const float DownPeak = FMath::Clamp(static_cast<float>(Down.Y), static_cast<float>(Down.X) + 0.01f, static_cast<float>(Down.Z) - 0.01f);
			const float DownBump = Share <= DownPeak ? FMath::SmoothStep(static_cast<float>(Down.X), DownPeak, Share) : 1.f - FMath::SmoothStep(DownPeak, static_cast<float>(Down.Z), Share);
			BladeWristUp[Slot] -= CrossSlow * (1.f - Raise) * DownBump * BladeCrossWristDownDegrees;
			BladeWristUp[Slot] += CrossSlow * (1.f - Raise) * FMath::SmoothStep(DownPeak, static_cast<float>(Down.Z), Share) * BladeCrossEndWristUpDegrees;
		}
		BladeAimWay[Slot] = Look((Forward + Up * BladeGuardUpShare).GetSafeNormal());
		if (bBlade)
		{
			const AAedirItemActor* Seen = AedirFistsHeldItem(Owner, Slot);
			const bool bStill = Alpha[Slot] >= 1.f && Share < 0.1f && Raise < 0.2f && UpDown > -0.2f && ArmPunch < 0.1f && AimSpeed.SizeSquared() < 0.25;
			const FVector Level = Seen ? FVector::VectorPlaneProject(Seen->GetActorForwardVector(), Up) : FVector::ZeroVector;
			if (bStill && Level.Size() > 0.3)
			{
				const float Aside = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Level, Right), FVector::DotProduct(Level, Forward)))) + Side * BladeGuardTipInDegrees;
				BladeTrim[Slot] = FMath::Clamp(BladeTrim[Slot] - FMath::Clamp(Aside, -30.f, 30.f) * FMath::Min(DeltaTime * BladeTrimRate, 0.5f), -BladeTrimMaxDegrees, BladeTrimMaxDegrees);
				const float High = static_cast<float>(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Seen->GetActorForwardVector(), Up), -1.0, 1.0)) - FMath::Asin(FMath::Clamp(FVector::DotProduct(Look((Forward + Up * BladeGuardUpShare).GetSafeNormal()), Up), -1.0, 1.0))));
				BladeTrimUp[Slot] = FMath::Clamp(BladeTrimUp[Slot] - FMath::Clamp(High, -30.f, 30.f) * FMath::Min(DeltaTime * BladeTrimRate, 0.5f), -BladeTrimMaxDegrees, BladeTrimMaxDegrees);
			}
			BladeAimWay[Slot] = BladeAimWay[Slot].RotateAngleAxis(-BladeTrimUp[Slot] * (1.f - Share) * (1.f - Raise) * (1.f - Lower), Right).RotateAngleAxis((BladeTrim[Slot] - Side * BladeGuardTipInDegrees) * (1.f - Share), Up);
		}
		else
		{
			BladeTrim[Slot] = BladeTrimUp[Slot] = 0.f;
		}
		// Cut in one turn, the blade sweeps round level: its point goes from ahead out to the side it is drawn to and on round
		// behind as the arm goes there (and back again coming in), the wrist bending it that way the whole way instead of
		// letting the turn about the forearm stand it up over the head half way.
		if (bBlade && bFollows && AimSide != 0.f)
		{
			const float Flat = OneTurn * FMath::Clamp(BladeFlatCutShare, 0.f, 1.f) * (1.f - Raise) * (1.f - Lower);
			if (Flat > 0.f)
			{
				const float Round = FMath::DegreesToRadians(Share * BladeFlatCutRoundDegrees);
				const FVector FlatWay = Look((Forward * FMath::Cos(Round) + Right * (AimSide * FMath::Sin(Round)) + Up * FMath::Lerp(BladeFlatCutUpStartEnd.X, BladeFlatCutUpStartEnd.Y, Share)).GetSafeNormal());
				// Turned over from the one way to the other, not drawn straight across: the two can be far apart (round behind
				// against ahead), and a straight blend between them falls through nothing half way and flips the point over.
				const FVector From = BladeAimWay[Slot].GetSafeNormal();
				BladeAimWay[Slot] = From.IsNearlyZero() ? FlatWay : FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(From, FlatWay), Flat).RotateVector(From).GetSafeNormal();
				BladeAim[Slot] = FMath::Lerp(BladeAim[Slot], 1.f, Flat);
				BladeWristUp[Slot] *= 1.f - Flat * BladeFlatCutWristShare;
			}
		}
		ElbowWorld[Slot] = (Shoulder + FistWorld[Slot]) * 0.5 + Pole * (40.f * BodyScale);
		// Round at the side the fist alone goes on up or down with the mouse; the elbow stays where it was.
		FistWorld[Slot] += Up * (FMath::Abs(SinT) * (UpDown > 0.f ? UpDown * SideFistRiseCm : UpDown * SideFistDropCm) * BodyScale);
		// A fist is never sent further than its own arm reaches: a shorter body's punch goes out to where its arm, straight,
		// can put the fist, and the arm gets there, instead of straining after a place it cannot reach.
		if (!bBlade && Mesh)
		{
			const FVector ElbowBone = Mesh->GetBoneLocation(Slot == 1 ? TEXT("lowerarm_r") : TEXT("lowerarm_l"));
			const FVector HandBone = Mesh->GetBoneLocation(Slot == 1 ? TEXT("hand_r") : TEXT("hand_l"));
			const float ArmLength = static_cast<float>(FVector::Dist(Shoulder, ElbowBone) + FVector::Dist(ElbowBone, HandBone)) * FistMaxReachShare;
			const FVector FromShoulder = FistWorld[Slot] - Shoulder;
			if (ArmLength > KINDA_SMALL_NUMBER && FromShoulder.Size() > ArmLength)
			{
				FistWorld[Slot] = Shoulder + FromShoulder.GetSafeNormal() * ArmLength;
			}
		}
		// A blade's hand is eased in short of the arm's full length as it nears it: sent past it at the middle of a cut the arm
		// locks straight, the elbow loses its way to bend and the point, on the forearm's line, jumps up and down.
		if (bBlade && Mesh && GripAlpha <= 0.f)
		{
			const FVector ElbowBone = Mesh->GetBoneLocation(Slot == 1 ? TEXT("lowerarm_r") : TEXT("lowerarm_l"));
			const FVector HandBone = Mesh->GetBoneLocation(Slot == 1 ? TEXT("hand_r") : TEXT("hand_l"));
			const float ArmLength = static_cast<float>(FVector::Dist(Shoulder, ElbowBone) + FVector::Dist(ElbowBone, HandBone));
			const float Knee = ArmLength * FMath::Clamp(static_cast<float>(BladeReachEaseMinMax.X), 0.1f, 1.f);
			const float Most = ArmLength * FMath::Clamp(static_cast<float>(BladeReachEaseMinMax.Y), static_cast<float>(BladeReachEaseMinMax.X) + 0.01f, 1.f);
			const FVector FromShoulder = FistWorld[Slot] - Shoulder;
			const float Far = static_cast<float>(FromShoulder.Size());
			if (Far > Knee && Most > Knee)
			{
				FistWorld[Slot] = Shoulder + FromShoulder / Far * (Knee + (Most - Knee) * FMath::Tanh((Far - Knee) / (Most - Knee)));
			}
		}
		// In both hands the grip stays within the second arm's reach, with that arm still bent.
		if (Slot == 1 && bBlade && GripAlpha > 0.f && Mesh)
		{
			const FVector ElbowBone = Mesh->GetBoneLocation(TEXT("lowerarm_l"));
			const float ArmLength = static_cast<float>(FVector::Dist(ShoulderL, ElbowBone) + FVector::Dist(ElbowBone, Mesh->GetBoneLocation(TEXT("hand_l"))));
			const AAedirItemActor* Gripped = AedirFistsHeldItem(Owner, 1);
			// The second hand lies off the first down the grip and across it, to the other side of the hold: with it on the grip,
			// as far off as it really is now, before that a grip's gap down the blade.
			const FVector DownGrip = -(Gripped ? Gripped->GetActorForwardVector() : FVector::ZeroVector) * (Gripped ? GetGripGapCm(Gripped) : 0.f);
			const FVector Second = FistWorld[Slot] + FMath::Lerp(DownGrip, Mesh->GetBoneLocation(TEXT("hand_l")) - Mesh->GetBoneLocation(TEXT("hand_r")), GripAlpha);
			// Where that shoulder is about to be: the trunk turning fast carries it round on ahead of the pose that was read.
			const FVector Pivot(Owner->GetActorLocation().X, Owner->GetActorLocation().Y, ShoulderL.Z);
			const FVector ShoulderSoon = Pivot + FRotator(0.f, WaistYawRate * TwoHandShoulderLeadSeconds, 0.f).RotateVector(ShoulderL - Pivot);
			const FVector Reach = Second - ShoulderSoon;
			const float Most = ArmLength * FMath::Lerp(FMath::Lerp(static_cast<float>(TwoHandSecondReachShare.X), static_cast<float>(TwoHandSecondReachShare.Y), ArmPunch * CosT * CosT), TwoHandSecondReachRaisedShare, Raise);
			const float Beyond = static_cast<float>(Reach.Size()) - Most;
			if (Beyond > 0.f && Most > KINDA_SMALL_NUMBER)
			{
				const FVector Back = Reach.GetSafeNormal() * (Beyond * GripAlpha);
				FistWorld[Slot] -= Back;
				ElbowWorld[Slot] -= Back * 0.5;
			}
		}
		// Thrown back off something fixed, all of it at once, and on again the more slowly the nearer.
		if (KnockOffLeft[Slot] > 0.f)
		{
			KnockOffLeft[Slot] = FMath::Max(KnockOffLeft[Slot] - DeltaTime, 0.f);
			FistWorld[Slot] += KnockOff[Slot] * FMath::SmoothStep(0.f, 1.f, KnockOffLeft[Slot] / FMath::Max(KnockOffSeconds, 0.02f));
		}
		ShownAlpha[Slot] = Alpha[Slot];
		// In both hands and not raised, the blade is carried low before the hips, aslant across with its point out to the
		// right and down, the elbow hanging out at its side; raised, it goes as in one hand.
		const float Rest = Slot == 1 && bBlade ? GripAlpha * (1.f - Alpha[Slot]) : 0.f;
		if (Rest > 0.f)
		{
			// Carried low it turns with the chest as the view turns it, arms and blade together, so turning to look does not
			// lift the second elbow off the side.
			const UAedirGaitComponent* Gait = Owner->FindComponentByClass<UAedirGaitComponent>();
			const FRotator ChestYaw(0.f, Owner->GetActorRotation().Yaw + (Gait ? Gait->GetGaitState().SpineTwistYaw * TwoHandRestFollowTwist : 0.f), 0.f);
			const FVector RestForward = ChestYaw.RotateVector(FVector::ForwardVector);
			const FVector RestRight = ChestYaw.RotateVector(FVector::RightVector);
			const FVector Lay = FRotator(TwoHandRestPitchDegrees, TwoHandRestYawDegrees, 0.f).RotateVector(FVector::ForwardVector);
			const FVector Way = RestForward * Lay.X + RestRight * Lay.Y + Up * Lay.Z;
			const FVector RestPlace = Owner->GetActorLocation() + (RestForward * TwoHandRestForwardCm + RestRight * TwoHandRestSideCm + Up * TwoHandRestHeightCm) * BodyScale;
			const FVector RestPole = (-Up * 0.8f + RestRight * 0.6f - RestForward * 0.2f).GetSafeNormal();
			FistWorld[Slot] = FMath::Lerp(FistWorld[Slot], RestPlace, Rest);
			ElbowWorld[Slot] = FMath::Lerp(ElbowWorld[Slot], (Shoulder + RestPlace) * 0.5 + RestPole * (40.f * BodyScale), Rest);
			BladeAimWay[Slot] = FMath::Lerp(BladeAimWay[Slot], Way, Rest).GetSafeNormal();
			BladeLean[Slot] = FMath::Lerp(BladeLean[Slot], Way, Rest).GetSafeNormal();
			BladeAim[Slot] = FMath::Lerp(BladeAim[Slot], 1.f, Rest);
			BladeAhead[Slot] = FMath::Lerp(BladeAhead[Slot], 1.f, Rest);
			BladeWristUp[Slot] = FMath::Lerp(BladeWristUp[Slot], 0.f, Rest);
			FistTurn[Slot] = FMath::Lerp(FistTurn[Slot], 0.f, Rest);
			ShownAlpha[Slot] = 1.f - (1.f - Alpha[Slot]) * (1.f - GripAlpha);
		}
		// Held, the fist gets only as far from the holding hand as the struggle lets it.
		if (HeldShare[Slot] > 0.f)
		{
			const FVector Kept = HeldAt[Slot] + (FistWorld[Slot] - HeldAt[Slot]).GetClampedToMaxSize(HeldSlackCm * BodyScale);
			const FVector Moved = FMath::Lerp(FistWorld[Slot], Kept, HeldShare[Slot]) - FistWorld[Slot];
			FistWorld[Slot] += Moved;
			ElbowWorld[Slot] += Moved * 0.5;
		}
		// Coming up off the ground the arm goes after where the guard is now, about the chest, at no more than a steady pace.
		const bool bShown = ShownAlpha[Slot] > 0.f;
		if (CalmLeft > 0.f && bShown && bLastShown[Slot])
		{
			const float Step = RisingFistSpeedCm * BodyScale * DeltaTime;
			const FVector FistFrom = LastFistFromChest[Slot] + (FistWorld[Slot] - Chest - LastFistFromChest[Slot]).GetClampedToMaxSize(Step);
			const FVector ElbowFrom = LastElbowFromChest[Slot] + (ElbowWorld[Slot] - Chest - LastElbowFromChest[Slot]).GetClampedToMaxSize(Step);
			FistWorld[Slot] = Chest + FistFrom;
			ElbowWorld[Slot] = Chest + ElbowFrom;
		}
		LastFistFromChest[Slot] = FistWorld[Slot] - Chest;
		LastElbowFromChest[Slot] = ElbowWorld[Slot] - Chest;
		bLastShown[Slot] = bShown;
	}
	const bool bBladeUp = (HeldNow(0) && bArmed[0]) || (HeldNow(1) && bArmed[1]);
	WaistPitch = (UpDown > 0.f ? UpDown * WaistBackDegrees : UpDown * (bBladeUp ? BladeWaistForwardDegrees : WaistForwardDegrees)) * Raised;
	// A bare fist thrown leans the chest in after it (forward is negative here).
	if (!bBladeUp)
	{
		WaistPitch -= Punch * PunchLeanDegrees * Raised;
	}
	// The punching arm's shoulder goes forward with the blow: the right one turns the waist left, the left one right.
	const float PunchTurn = Punch * PunchWaistTurnDegrees * (bBoth ? (PunchSlot == 1 ? -1.f : 1.f) : (HeldNow(1) ? -1.f : 1.f));
	// In the guard the body stands turned to one side; drawn on to that side it goes on round from there, and to the other
	// it comes back through the middle and all the way round that way.
	const float GuardTurn = bBladeUp ? (bArmed[0] && HeldNow(0) && !(bArmed[1] && HeldNow(1)) ? -BladeGuardWaistDegrees : BladeGuardWaistDegrees) : FistGuardWaistDegrees;
	const float MostTurn = bBladeUp ? BladeWaistTurnDegrees : WaistTurnDegrees;
	const float AcrossTurn = Across * GuardTurn >= 0.f ? GuardTurn + Across * MostTurn : FMath::Lerp(GuardTurn, FMath::Sign(Across) * MostTurn, FMath::Min(FMath::Abs(Across), 1.f));
	const float WaistWanted = (AcrossTurn + PunchTurn) * Raised;
	// The waist follows on its own heavier spring, never faster than a trunk turns.
	const float WaistW = UE_TWO_PI * FMath::Max(WaistTurnHz, 0.5f);
	const int32 WaistSteps = FMath::Clamp(FMath::CeilToInt(DeltaTime * WaistW / 0.25f), 1, 32);
	const float WaistStep = DeltaTime / WaistSteps;
	for (int32 Index = 0; Index < WaistSteps; ++Index)
	{
		WaistYawRate += ((WaistWanted - WaistYaw) * WaistW * WaistW - WaistYawRate * 2.f * WaistW) * WaistStep;
		WaistYawRate = FMath::Clamp(WaistYawRate, -WaistTurnMaxDegreesPerSecond, WaistTurnMaxDegreesPerSecond);
		WaistYaw += WaistYawRate * WaistStep;
	}
	HipDrop = FMath::Max(-UpDown, 0.f) * (bBladeUp ? BladeDownHipDropCm : DownHipDropCm) * Raised;
	// A bare punch frame by frame: where the fist is sent and where the hand and shoulder are, against the body.
	if (CVarAedirSwingLog.GetValueOnGameThread() != 0 && !bBladeUp && Punch > 0.05f && Mesh)
	{
		const FTransform& Body = Owner->GetActorTransform();
		const FName HandBone = PunchSlot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
		const FVector WantAt = Body.InverseTransformPositionNoScale(FistWorld[PunchSlot]);
		const FVector HandAt = Body.InverseTransformPositionNoScale(Mesh->GetBoneLocation(HandBone));
		const FVector ShoulderAt = Body.InverseTransformPositionNoScale(Mesh->GetBoneLocation(PunchSlot == 1 ? TEXT("upperarm_r") : TEXT("upperarm_l")));
		// The nearest other body: where its hips are against this one, and how near the knuckles come to any part of it.
		FString Near;
		{
			const FVector Knuckles = Mesh->GetBoneLocation(PunchSlot == 1 ? TEXT("middle_01_r") : TEXT("middle_01_l"));
			const ACharacter* Nearest = nullptr;
			for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
			{
				if (*It != Owner && It->GetMesh() && (!Nearest || FVector::DistSquared(It->GetActorLocation(), Owner->GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), Owner->GetActorLocation())))
				{
					Nearest = *It;
				}
			}
			if (Nearest)
			{
				float Best = 1000.f;
				FName BestBone;
				for (const FBodyInstance* Part : Nearest->GetMesh()->Bodies)
				{
					FVector Closest;
					const float Gap = Part && Part->BodySetup.IsValid() ? Part->GetDistanceToBody(Knuckles, Closest) : -1.f;
					if (Gap >= 0.f && Gap < Best)
					{
						Best = Gap;
						BestBone = Part->BodySetup->BoneName;
					}
				}
				const FVector Hips = Body.InverseTransformPositionNoScale(Nearest->GetMesh()->GetBoneLocation(TEXT("pelvis")));
				Near = FString::Printf(TEXT(" %s hips %.0f %.0f knuckles %.1f off %s"), *Nearest->GetName(), Hips.X, Hips.Y, Best, *BestBone.ToString());
			}
		}
		UE_LOG(LogAedir, Display, TEXT("[Punch] t %.3f slot %d punch %.2f aim %.2f %.2f want %.1f %.1f %.1f hand %.1f %.1f %.1f sh %.1f %.1f %.1f waist %.1f lean %.1f near%s"), GetWorld()->GetTimeSeconds(), PunchSlot, Punch, Aim.X, Aim.Y,
			WantAt.X, WantAt.Y, WantAt.Z, HandAt.X, HandAt.Y, HandAt.Z, ShoulderAt.X, ShoulderAt.Y, ShoulderAt.Z, WaistYaw, WaistPitch, *Near);
	}
}
