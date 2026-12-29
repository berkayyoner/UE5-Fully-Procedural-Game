#include "Fists/AedirFistArms.h"
#include "Aedir.h"
#include "PhysicsEngine/BodyInstance.h"
#include "AnimationRuntime.h"
#include "PhysicsEngine/BodySetup.h"
#include "EngineUtils.h"
#include "Engine/OverlapResult.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "LandscapeProxy.h"
#include "Physics/AedirBalanceComponent.h"
#include "Physics/AedirBodyControlComponent.h"

#include "Animation/AedirGaitComponent.h"
#include "Movement/AedirCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "GameFramework/Character.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Wounds/AedirWoundComponent.h"
#include "Combat/AedirDustPuff.h"
#include "Player/AedirPlayerCharacter.h"
#include "Audio/AedirSfxSubsystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarAedirEdgeLog(TEXT("aedir.EdgeLog"), 0, TEXT("Logs how far a swung blade goes flat first: 0 the edge leads, 1 the flat."));
	TAutoConsoleVariable<int32> CVarAedirDualFollow(TEXT("aedir.DualFollow"), 0, TEXT("With a weapon in each hand both go to the side the mouse is drawn to (1), or only the one on that side (0)."));
	TAutoConsoleVariable<int32> CVarAedirFlatCut(TEXT("aedir.FlatCut"), 1, TEXT("A fast cut keeps its point in one plane (1), or is tipped by set shares alone and waves on its way (0)."));
	TAutoConsoleVariable<int32> CVarAedirBladePress(TEXT("aedir.BladePress"), 0, TEXT("A blade pressed on something fixed is held at it with a person's strength however far the mouse runs ahead (1), or pushed on after the mouse (0)."));
	TAutoConsoleVariable<int32> CVarAedirBladeMeetsFixed(TEXT("aedir.BladeMeetsFixed"), 1, TEXT("A blade in the fight stance is stopped by fixed things and bites into wood (1), or goes through them as its pose has it (0)."));
	TAutoConsoleVariable<int32> CVarAedirBladeBites(TEXT("aedir.BladeBites"), 1, TEXT("A blade caught in wood passes the world while it is in it (1), or is kept at the wood's face by the bodies' collision (0)."));
	TAutoConsoleVariable<int32> CVarAedirPoleGuard(TEXT("aedir.PoleGuard"), 1, TEXT("A polearm in both hands is guarded low and long and thrust along its haft (1), or held as a two-handed sword (0)."));
	TAutoConsoleVariable<int32> CVarAedirLostArmGuard(TEXT("aedir.LostArmGuard"), 1, TEXT("An arm cut off or broken past use takes no part in holding a weapon in both hands (1), or is still counted on (0)."));
	TAutoConsoleVariable<int32> CVarAedirHaftedEdgeLead(TEXT("aedir.HaftedEdgeLead"), 1, TEXT("An axe or a halberd swung in the fight stance is turned in the hand so its bit leads (1), or swung as it is held (0)."));
	TAutoConsoleVariable<int32> CVarAedirBladeMeetLog(TEXT("aedir.BladeMeetLog"), 0, TEXT("Logs every frame how near the player's blade lies to every other blade in a hand, which side of it, how fast they go against each other, and when one passes through the other."));
	TAutoConsoleVariable<int32> CVarAedirBladeSpring(TEXT("aedir.BladeSpring"), -1, TEXT("A held weapon's point lags behind the hand on its own spring: 1 on, 0 off, -1 as each body's fists have it (bBladeSpring)."));
	TAutoConsoleVariable<int32> CVarAedirHandMoveLog(TEXT("aedir.HandMoveLog"), 0, TEXT("Logs every frame where each hand's own body is and is turned, where the pose asks it, the turn of its wrist on the forearm and of the hand on what it holds; the value set is logged with it, to mark the part of a test."));
	TAutoConsoleVariable<int32> CVarAedirSwingLog(TEXT("aedir.SwingLog"), 0, TEXT("Logs every frame, for each blade held in the fight stance, the mouse and the arms' aim, the hand and the point against the body, the point's speed and how flat first the blade goes."));
	TAutoConsoleVariable<int32> CVarAedirArmLiveTargets(TEXT("aedir.ArmLiveTargets"), 0, TEXT("Dev: work out how far the hands may go from where the arms really are (1, as before) instead of from their pose (0)."));
}

namespace
{
	const AAedirItemActor* AedirFistsHeldItem(const AActor* Owner, int32 Slot)
	{
		const AAedirCreature* Creature = Cast<AAedirCreature>(Owner);
		const UAedirInteractionComponent* Interaction = Creature ? Creature->Interaction.Get() : nullptr;
		return Interaction ? Interaction->GetHeldItem(Slot == 0 ? EAedirHand::Left : EAedirHand::Right) : nullptr;
	}

	// As much as asked up to Knee, and from there eased in so it never gets past Most.
	float AedirSoftMost(float Asked, float Knee, float Most)
	{
		if (Asked <= Knee || Most <= Knee)
		{
			return FMath::Min(Asked, FMath::Max(Most, Knee));
		}
		return Knee + (Most - Knee) * FMath::Tanh((Asked - Knee) / (Most - Knee));
	}

	// How far the line of the shoulders stands turned from the body's own facing, seen from above (degrees).
	float ShouldersOnBodyDegrees(const USkeletalMeshComponent* Mesh, float BodyYaw)
	{
		if (!Mesh)
		{
			return 0.f;
		}
		const FVector Shoulders = Mesh->GetBoneLocation(TEXT("clavicle_r")) - Mesh->GetBoneLocation(TEXT("clavicle_l"));
		return FMath::UnwindDegrees(FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(Shoulders.Y, Shoulders.X))) - 90.f - BodyYaw);
	}

	// How far the line of the shoulders stands turned on the line of the hips, seen from above (degrees, left positive).
	float ShouldersOnHipsDegrees(const USkeletalMeshComponent* Mesh)
	{
		if (!Mesh)
		{
			return 0.f;
		}
		const FVector Shoulders = Mesh->GetBoneLocation(TEXT("clavicle_r")) - Mesh->GetBoneLocation(TEXT("clavicle_l"));
		const FVector Hips = Mesh->GetBoneLocation(TEXT("thigh_r")) - Mesh->GetBoneLocation(TEXT("thigh_l"));
		return FMath::UnwindDegrees(FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(Shoulders.Y, Shoulders.X) - FMath::Atan2(Hips.Y, Hips.X))));
	}

	// The box of an item's drawn model in the item's own frame, without the root's scale (cm).
	FBox AedirItemBoxLocal(const AAedirItemActor* Item)
	{
		FBox Local(ForceInit);
		if (!Item)
		{
			return Local;
		}
		const FTransform ToItem = FTransform(Item->GetActorQuat(), Item->GetActorLocation()).Inverse();
		TInlineComponentArray<UStaticMeshComponent*> Parts(Item);
		for (const UStaticMeshComponent* Part : Parts)
		{
			if (!Part || !Part->GetStaticMesh() || Part == Item->GetRootComponent() || !Part->IsVisible())
			{
				continue;
			}
			const FBox Box = Part->GetStaticMesh()->GetBoundingBox();
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector P((Corner & 1) ? Box.Max.X : Box.Min.X, (Corner & 2) ? Box.Max.Y : Box.Min.Y, (Corner & 4) ? Box.Max.Z : Box.Min.Z);
				Local += ToItem.TransformPosition(Part->GetComponentTransform().TransformPosition(P));
			}
		}
		return Local;
	}
}

bool UAedirFistArms::IsBladeSpringOn() const
{
	const int32 Console = CVarAedirBladeSpring.GetValueOnGameThread();
	return Console < 0 ? bBladeSpring : Console != 0;
}

float UAedirFistArms::GetEndWristNeutralShare(float AimAcross, const FVector2D& EndAim)
{
	const float From = static_cast<float>(EndAim.X);
	return FMath::SmoothStep(From, FMath::Max(static_cast<float>(EndAim.Y), From + 0.01f), FMath::Abs(AimAcross));
}

bool UAedirFistArms::IsOneHandBlade(const AAedirItemActor* Item)
{
	return Item && Item->ItemClass == EAedirItemClass::Weapon && !Item->bTwoHanded && !Item->bPolearm && !Item->IsShield()
		&& (Item->DamageType == EAedirDamageType::Slash || Item->DamageType == EAedirDamageType::Pierce || Item->DamageType == EAedirDamageType::Blunt);
}

bool UAedirFistArms::IsBothHandsWeapon(const AAedirItemActor* Item)
{
	return Item && Item->ItemClass == EAedirItemClass::Weapon && (Item->bTwoHanded || Item->bPolearm) && !Item->IsShield()
		&& (Item->DamageType == EAedirDamageType::Slash || Item->DamageType == EAedirDamageType::Pierce || Item->DamageType == EAedirDamageType::Blunt);
}

bool UAedirFistArms::IsFistWeapon(const AAedirItemActor* Item)
{
	return IsOneHandBlade(Item) || IsBothHandsWeapon(Item);
}

bool UAedirFistArms::GetItemEnds(const AAedirItemActor* Item, FVector& OutButt, FVector& OutHead)
{
	const FBox Local = AedirItemBoxLocal(Item);
	if (!Local.IsValid)
	{
		return false;
	}
	const FVector Axis = Item->GetActorForwardVector();
	OutButt = Item->GetActorLocation() + Axis * Local.Min.X;
	OutHead = Item->GetActorLocation() + Axis * Local.Max.X;
	return true;
}

bool UAedirFistArms::LeadsHaftedEdge() const
{
	return bHaftedEdgeLead && CVarAedirHaftedEdgeLead.GetValueOnGameThread() != 0;
}

bool UAedirFistArms::IsPoleWeapon(const AAedirItemActor* Item)
{
	return IsBothHandsWeapon(Item) && Item->bPolearm;
}

FVector UAedirFistArms::GetBitAxisLocal(const AAedirItemActor* Item)
{
	const FVector Flat = Item && Item->IsHafted() ? Item->GetFlatAxisLocal() : FVector::ZeroVector;
	if (Flat.IsNearlyZero())
	{
		return FVector::ZeroVector;
	}
	// The head's box, seen from the item itself: across both the haft and the flat it reaches out further on the bit's side
	// than on the back's.
	const FBox Local = AedirItemBoxLocal(Item);
	if (!Local.IsValid)
	{
		return FVector::ZeroVector;
	}
	const FVector Across = FVector::CrossProduct(Flat, FVector::ForwardVector).GetAbs();
	const int32 Wide = Across.X >= Across.Y && Across.X >= Across.Z ? 0 : Across.Y >= Across.Z ? 1 : 2;
	FVector Bit = FVector::ZeroVector;
	Bit[Wide] = Local.Max[Wide] >= -Local.Min[Wide] ? 1.0 : -1.0;
	return Bit;
}

FVector UAedirFistArms::GetBitEdgeLocal(const AAedirItemActor* Item) const
{
	const FVector Bit = GetBitAxisLocal(Item);
	const FBox Local = Bit.IsNearlyZero() ? FBox(ForceInit) : AedirItemBoxLocal(Item);
	if (!Local.IsValid)
	{
		return FVector::ZeroVector;
	}
	const int32 Wide = FMath::Abs(Bit.X) > 0.5 ? 0 : FMath::Abs(Bit.Y) > 0.5 ? 1 : 2;
	FVector Edge = FVector::ZeroVector;
	Edge.X = Local.Max.X - BladeBitBackCm;
	Edge[Wide] = Bit[Wide] > 0.0 ? Local.Max[Wide] - BladeBitInCm : Local.Min[Wide] + BladeBitInCm;
	return Edge;
}

float UAedirFistArms::GetGripGapCm(const AAedirItemActor* Blade) const
{
	// A weapon made for both hands is held as far apart as its handle is made for.
	if (IsBothHandsWeapon(Blade))
	{
		return FMath::Max(Blade->GripSpanCm, TwoHandGapCm);
	}
	return Blade ? FMath::Min(TwoHandGapCm, Blade->GetPommelBelowGripCm() + TwoHandPastPommelCm) : TwoHandGapCm;
}

bool UAedirFistArms::CanTakeBothHands() const
{
	// The left hand empty, or already on the same weapon made for both hands; and both hands there to hold it, neither cut off
	// nor broken (the grip joint is made by the same rule).
	const AAedirItemActor* Right = AedirFistsHeldItem(GetOwner(), 1);
	const AAedirItemActor* Left = AedirFistsHeldItem(GetOwner(), 0);
	const bool bArmsThere = CVarAedirLostArmGuard.GetValueOnGameThread() == 0 || (!bHandUseless[0] && !bHandUseless[1]);
	return bArmsThere && IsFistWeapon(Right) && (!Left || (Left == Right && IsBothHandsWeapon(Right)));
}

bool UAedirFistArms::NeedsBothHands() const
{
	return CanTakeBothHands() && IsBothHandsWeapon(AedirFistsHeldItem(GetOwner(), 1));
}

float UAedirFistArms::MeasureBladeInFixed(const AAedirItemActor* Item, FVector& OutWayOut, UPrimitiveComponent*& OutThing) const
{
	// How deep the held blade, from a little up the grip to the point, lies in anything fixed that stops it: a trunk, a wall,
	// a stone, a table. Not the ground the stance keeps it over, not a body, not another weapon or anything loose.
	OutWayOut = FVector::ZeroVector;
	OutThing = nullptr;
	UWorld* World = GetWorld();
	if (!Item || !World)
	{
		return 0.f;
	}
	const FVector Axis = Item->GetActorForwardVector();
	const FVector From = Item->GetGripWorld() + Axis * BladeFixedFromCm;
	const FVector To = Item->GetGripWorld() + Axis * Item->GetWeaponLength();
	const float Half = FMath::Max(static_cast<float>(FVector::Dist(From, To)) * 0.5f, 1.f);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(BladeFixedRadiusCm, Half + BladeFixedRadiusCm);
	const FQuat Turn = FRotationMatrix::MakeFromZ(Axis).ToQuat();
	const FVector Middle = (From + To) * 0.5;
	FCollisionObjectQueryParams Types(ECC_WorldStatic);
	Types.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirBladeFixed), false, GetOwner());
	Params.AddIgnoredActor(Item);
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, Middle, Turn, Types, Shape, Params);
	const FVector BitLocal = GetBitEdgeLocal(Item);
	const FVector BitEdge = BitLocal.IsNearlyZero() ? FVector::ZeroVector : FTransform(Item->GetActorQuat(), Item->GetActorLocation()).TransformPosition(BitLocal);
	const FCollisionShape BitShape = FCollisionShape::MakeSphere(BladeFixedRadiusCm * 2.f);
	if (!BitEdge.IsNearlyZero())
	{
		TArray<FOverlapResult> AtBit;
		World->OverlapMultiByObjectType(AtBit, BitEdge, FQuat::Identity, Types, BitShape, Params);
		Overlaps.Append(AtBit);
	}
	float Deepest = 0.f;
	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Part = Overlap.GetComponent();
		const AActor* Thing = Overlap.GetActor();
		if (!Part || !Thing || Part->IsSimulatingPhysics() || Part->GetCollisionResponseToChannel(ECC_PhysicsBody) != ECR_Block || Cast<APawn>(Thing) || Cast<APawn>(Thing->GetOwner())
			|| Cast<AAedirItemActor>(Thing) || Thing->IsA<ALandscapeProxy>())
		{
			continue;
		}
		FMTDResult Out;
		if (Part->ComputePenetration(Out, Shape, Middle, Turn) && Out.Distance > Deepest && Out.Direction.Z < BladeFixedGroundNormalZ)
		{
			Deepest = Out.Distance;
			OutWayOut = Out.Direction;
			OutThing = Part;
		}
		// An axe's bit, out from the haft, lies in it as deep as it does.
		if (!BitEdge.IsNearlyZero() && Part->ComputePenetration(Out, BitShape, BitEdge, FQuat::Identity) && Out.Distance > Deepest && Out.Direction.Z < BladeFixedGroundNormalZ)
		{
			Deepest = Out.Distance;
			OutWayOut = Out.Direction;
			OutThing = Part;
		}
	}
	return Deepest;
}

void UAedirFistArms::LogBladeMeet(float DeltaTime)
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const AAedirItemActor* Mine = Character && Character->IsPlayerControlled() ? AedirFistsHeldItem(GetOwner(), bArmed[1] ? 1 : 0) : nullptr;
	if (CVarAedirBladeMeetLog.GetValueOnGameThread() == 0 || !Mine || !GetWorld() || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	// Each blade as the line from its grip to its point: how far apart the two lines come, on which side of the other the
	// player's lies (across both), and how fast the nearest places go against each other. Lying in the other within the
	// blades' own thickness they touch; on the other side the next frame without having touched, one went through.
	const FVector A0 = Mine->GetGripWorld();
	const FVector A1 = A0 + Mine->GetActorForwardVector() * Mine->GetWeaponLength();
	for (TActorIterator<AAedirItemActor> It(GetWorld()); It; ++It)
	{
		const AAedirItemActor* Other = *It;
		if (Other == Mine || Other == AedirFistsHeldItem(GetOwner(), 0) || !Other->IsHeld() || Other->ItemClass != EAedirItemClass::Weapon)
		{
			continue;
		}
		const FVector B0 = Other->GetGripWorld();
		const FVector B1 = B0 + Other->GetActorForwardVector() * Other->GetWeaponLength();
		FVector P;
		FVector Q;
		FMath::SegmentDistToSegmentSafe(A0, A1, B0, B1, P, Q);
		const float Apart = static_cast<float>(FVector::Dist(P, Q));
		if (Apart > 60.f)
		{
			BladeMeetSideWas.Remove(Other);
			BladeMeetTouchFor.Remove(Other);
			continue;
		}
		const FVector Across = FVector::CrossProduct(Mine->GetActorForwardVector(), Other->GetActorForwardVector()).GetSafeNormal();
		const float Side = Across.IsNearlyZero() ? 0.f : static_cast<float>(FVector::DotProduct(P - Q, Across));
		const UPrimitiveComponent* MineBody = Cast<UPrimitiveComponent>(Mine->GetRootComponent());
		const UPrimitiveComponent* OtherBody = Cast<UPrimitiveComponent>(Other->GetRootComponent());
		const FVector Against = (MineBody ? MineBody->GetPhysicsLinearVelocityAtPoint(P) : FVector::ZeroVector) - (OtherBody ? OtherBody->GetPhysicsLinearVelocityAtPoint(Q) : FVector::ZeroVector);
		const float Closing = Across.IsNearlyZero() ? 0.f : -static_cast<float>(FVector::DotProduct(Against, Across)) * FMath::Sign(Side);
		const float* Was = BladeMeetSideWas.Find(Other);
		const bool bTouch = Apart < 2.5f;
		float& TouchFor = BladeMeetTouchFor.FindOrAdd(Other);
		TouchFor = bTouch ? TouchFor + DeltaTime : 0.f;
		// Through the other only where both lines are crossed within their length, near enough to have touched; past either
		// end the side means nothing.
		const float MineAlong = static_cast<float>(FVector::Dist(A0, P)) / FMath::Max(Mine->GetWeaponLength(), 1.f);
		const float OtherAlong = static_cast<float>(FVector::Dist(B0, Q)) / FMath::Max(Other->GetWeaponLength(), 1.f);
		const bool bWithin = MineAlong > 0.03f && MineAlong < 0.97f && OtherAlong > 0.03f && OtherAlong < 0.97f;
		const bool bThrough = Was && bWithin && Apart < 6.f && *Was * Side < 0.f && FMath::Abs(*Was) > 0.6f && FMath::Abs(Side) > 0.6f;
		BladeMeetSideWas.Add(Other, Side);
		UE_LOG(LogAedir, Display, TEXT("[BladeMeet] t %.4f dt %.4f with %s apart %.2f side %.2f closing %.0f against %.0f touch %d for %.3f through %d at %.0f%% %.0f%%"), GetWorld()->GetTimeSeconds(), DeltaTime, *Other->GetName(), Apart, Side, Closing,
			Against.Size(), bTouch ? 1 : 0, TouchFor, bThrough ? 1 : 0, FVector::Dist(A0, P) / FMath::Max(Mine->GetWeaponLength(), 1.f) * 100.f, FVector::Dist(B0, Q) / FMath::Max(Other->GetWeaponLength(), 1.f) * 100.f);
	}
}

void UAedirFistArms::StartShudder(float Joules, const FVector& Way)
{
	// Stopped hard, the blade and the hand on it shudder across, by how hard it was stopped; a new one takes over if bigger.
	const float Size = FMath::Clamp(Joules / FMath::Max(BladeShudderFullJoules, 1.f), 0.f, 1.f) * BladeShudderCm;
	const float Left = ShudderLeft / FMath::Max(BladeShudderSeconds, 0.01f);
	if (Size > ShudderSize * Left && !Way.IsNearlyZero())
	{
		ShudderSize = Size;
		ShudderWay = Way.GetSafeNormal();
		ShudderLeft = BladeShudderSeconds;
	}
}

void UAedirFistArms::ResistBlade(EAedirHand Hand, float KeepShare, float HoldSeconds, float ShudderJoules, const FVector& ShudderWayWorld)
{
	// What the blade went into takes from its going: the arms go on round with what is left of their speed, or spring back.
	if (!bArmed[Index(Hand)])
	{
		return;
	}
	AimSpeed *= KeepShare;
	if (HoldSeconds > 0.f)
	{
		BladeHoldLeft = FMath::Max(BladeHoldLeft, HoldSeconds);
		BladeHoldAim = Aim;
	}
	StartShudder(ShudderJoules, ShudderWayWorld);
}

void UAedirFistArms::LetGoCaught(const TCHAR* Why)
{
	// Out of a bone, the blade tears the wound it bit wider as it comes, the deeper it was in the more, and grates on the bone.
	USkeletalMeshComponent* FromBody = bCaught ? CaughtBody.Get() : nullptr;
	if (FromBody)
	{
		AAedirCreature* Victim = Cast<AAedirCreature>(FromBody->GetOwner());
		const FVector Way = CaughtNormal.GetSafeNormal();
		if (Victim && Victim->Wounds && GetOwner()->HasAuthority())
		{
			Victim->Wounds->SetCutWay(Way * 300.f, FVector::CrossProduct(Way, FVector::UpVector).GetSafeNormal());
			Victim->Wounds->AddWound(CaughtBone, CaughtAnchor, Way, EAedirDamageType::Slash, BoneBiteTearJoules + CaughtBiteCm * BoneBiteTearJoulesPerCm, 0.f, Way * 300.f, 300.f);
			Victim->Wounds->SetCutWay(FVector::ZeroVector, FVector::ZeroVector);
		}
		UAedirSfxSubsystem::Play(this, EAedirSfx::Bone, CaughtAnchor, FMath::Clamp(CaughtBiteCm / FMath::Max(BoneBiteFullCm, 0.1f), 0.3f, 1.f), -1.f, 1.15f);
		bClearingFromBody = true;
		ClearingFor = 0.f;
	}
	if (bCaught)
	{
		UE_LOG(LogAedir, Log, TEXT("[Caught] %s's blade comes out of %s%s: %s after %.2f s (pulled with up to %.0f N against a hold of %.0f N; drawn out %.1f cm, shifted %.1f cm, turned %.0f degrees, bit %.1f cm)"), *GetNameSafe(GetOwner()),
			*GetNameSafe(CaughtThing.Get() ? CaughtThing->GetOwner() : nullptr), FromBody ? TEXT("'s bone") : TEXT(""), Why, CaughtFor, CaughtPullMost, CaughtHoldNewtons, CaughtOutCm, CaughtShiftCm, CaughtTurnDegrees, CaughtBiteCm);
		CaughtLetGoAge = 0.f;
	}
	bCaught = false;
	ClearingFor = 0.f;
	CaughtTension = 0.f;
	CaughtPullNewtons = 0.f;
	CaughtPullMost = 0.f;
	CaughtWrenchFor = 0.f;
	CaughtThing.Reset();
	CaughtBody.Reset();
	if (CaughtJoint)
	{
		CaughtJoint->BreakConstraint();
	}
}

bool UAedirFistArms::LodgeBladeInBody(EAedirHand Hand, USkeletalMeshComponent* Body, FName Bone, const FVector& At, const FVector& WayOut, float BiteCm)
{
	// Bitten into a bone, the blade is held there as one bitten into wood, by the bone of the body it struck.
	const int32 Slot = Index(Hand);
	const AAedirCreature* Own = Cast<AAedirCreature>(GetOwner());
	AAedirItemActor* Held = Own && Own->Interaction ? Own->Interaction->GetHeldItem(Hand) : nullptr;
	if (!Held || !Body || bCaught || !bArmed[Slot] || bDevFrozen || BiteCm <= 0.f)
	{
		return false;
	}
	const FVector Out = WayOut.GetSafeNormal();
	const float AlongCm = static_cast<float>(FVector::DotProduct(At - Held->GetGripWorld(), Held->GetActorForwardVector()));
	const float Deep = FMath::Clamp(BiteCm / FMath::Max(BoneBiteFullCm, 0.1f), 0.f, 1.f);
	MeetOffLine = FVector::ZeroVector;
	if (!BiteBladeInFixed(Slot, Held, AlongCm, At, -Out * BiteCm, Out, Deep, Body, Bone))
	{
		return false;
	}
	CaughtBiteCm = BiteCm;
	CaughtFor = 0.f;
	CaughtTension = 0.f;
	CaughtPullNewtons = 0.f;
	CaughtPullMost = 0.f;
	CaughtWrenchFor = 0.f;
	CaughtOutCm = 0.f;
	CaughtShiftCm = 0.f;
	CaughtTurnDegrees = 0.f;
	CaughtClearFrames = 0;
	CaughtSlot = Slot;
	CaughtThing = Body;
	CaughtNormal = Out;
	CaughtItem = Held;
	bClearingFromBody = false;
	Held->SetLodged(true);
	bCaught = true;
	AimSpeed = FVector2D::ZeroVector;
	HoldArmInFixed(Slot, BladeBiteStopShare);
	StartShudder(BladeShudderFullJoules * Deep, FVector::CrossProduct(Held->GetActorForwardVector(), Out));
	// A dull knock of steel stopping in bone.
	UAedirSfxSubsystem::Play(this, EAedirSfx::Bone, At, FMath::Lerp(0.5f, 1.f, Deep), -1.f, 0.8f);
	if (AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(GetOwner()))
	{
		Player->ShakeViewFromJolt(Deep);
	}
	UE_LOG(LogAedir, Log, TEXT("[Lodged] %s's %s bites %.1f cm into %s's %s and stays; the bone holds it with up to %.0f N (joint %s, the bone %s)"), *GetNameSafe(GetOwner()), *Held->GetName(), BiteCm, *GetNameSafe(Body->GetOwner()), *Bone.ToString(), CaughtHoldNewtons,
		CaughtJoint && CaughtJoint->ConstraintInstance.IsValidConstraintInstance() ? TEXT("made") : TEXT("not made"), Body->GetBodyInstance(Bone) && Body->GetBodyInstance(Bone)->IsInstanceSimulatingPhysics() ? TEXT("simulated") : TEXT("kinematic"));
	return true;
}

float UAedirFistArms::GetCaughtWristHold(int32 Slot) const
{
	if (Slot != CaughtSlot)
	{
		return 0.f;
	}
	return bCaught ? 1.f : 1.f - FMath::SmoothStep(0.f, FMath::Max(BladeCaughtWristEaseSeconds, 0.01f), CaughtLetGoAge);
}

bool UAedirFistArms::BiteBladeInFixed(int32 Slot, const AAedirItemActor* Item, float AlongCm, const FVector& At, const FVector& Sink, const FVector& Normal, float Deep, USkeletalMeshComponent* IntoBody, FName IntoBone)
{
	// The wood holds the blade where it bit: the place on the blade that met it is tied to the world there, as deep in as it
	// bit, by a spring as strong as the wood is and no stronger, holding it least against a pull back out the way it went
	// in, and against its turning with a bounded torque. The arm pulls on it only as hard as its muscles can; which of the two
	// gives decides whether the blade stays. Found a frame late, a fast blade is tied back where it met the wood; gone on
	// past it by more than a blade could have been held, it was not caught.
	const ACharacter* Holder = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* Mesh = Holder ? Holder->GetMesh() : nullptr;
	const FName HandBone = Slot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
	const FBodyInstance* HandBody = Mesh ? Mesh->GetBodyInstance(HandBone) : nullptr;
	const FVector Axis = Item->GetActorForwardVector();
	const FVector OnBlade = Item->GetGripWorld() + Axis * AlongCm + Item->GetActorQuat().RotateVector(MeetOffLine);
	if (!HandBody || !HandBody->IsValidBodyInstance() || !HandBody->IsInstanceSimulatingPhysics() || FVector::Dist(OnBlade, At + Sink) > BladeBiteMostBackCm)
	{
		return false;
	}
	if (!CaughtJoint)
	{
		CaughtJoint = NewObject<UPhysicsConstraintComponent>(GetOwner(), TEXT("AedirBladeCaughtJoint"));
		CaughtJoint->RegisterComponent();
	}
	// The joint's own frame: out of the wood along X, so that way the wood holds least.
	const FVector Out = Normal.GetSafeNormal();
	const FVector Across = FVector::CrossProduct(Out, Axis).GetSafeNormal();
	const FQuat Frame = Across.IsNearlyZero() ? FRotationMatrix::MakeFromX(Out).ToQuat() : FRotationMatrix::MakeFromXY(Out, Across).ToQuat();
	CaughtJoint->SetWorldLocationAndRotation(OnBlade, Frame);
	CaughtJoint->SetLinearXLimit(LCM_Free, 0.f);
	CaughtJoint->SetLinearYLimit(LCM_Free, 0.f);
	CaughtJoint->SetLinearZLimit(LCM_Free, 0.f);
	CaughtJoint->SetAngularSwing1Limit(ACM_Free, 0.f);
	CaughtJoint->SetAngularSwing2Limit(ACM_Free, 0.f);
	CaughtJoint->SetAngularTwistLimit(ACM_Free, 0.f);
	// Its strength in the engine's units (kg cm/s2 for a force, kg cm2/s2 for a torque), its stiffness so the hold is all
	// there at the give, and its damping by the weight it holds.
	// A bone holds as its own; tied to a body, the hold is to its bone's body, so the two drag each other.
	FBodyInstance* Into = IntoBody ? IntoBody->GetBodyInstance(IntoBone) : nullptr;
	if (IntoBody && (!Into || !Into->IsValidBodyInstance()))
	{
		return false;
	}
	const FVector2D& HoldRange = IntoBody ? BoneBiteHoldNewtonsMinMax : BladeBiteHoldNewtonsMinMax;
	const FVector2D& TorqueRange = IntoBody ? BoneBiteHoldTorqueNmMinMax : BladeBiteHoldTorqueNmMinMax;
	const float HoldNewtons = FMath::Lerp(static_cast<float>(HoldRange.X), static_cast<float>(HoldRange.Y), Deep);
	const float HoldTorque = FMath::Lerp(static_cast<float>(TorqueRange.X), static_cast<float>(TorqueRange.Y), Deep);
	const float Force = HoldNewtons * 100.f;
	const float Side = Force * FMath::Max(BladeBiteSideShare, 1.f);
	const float Stiff = Force / FMath::Max(BladeBiteGiveCm, 0.1f);
	const float Kilos = FMath::Max(Item->Weight, 0.1f) + BladeBlowArmKg;
	const float Damp = BladeBiteDampingRatio * 2.f * FMath::Sqrt(Stiff * Kilos);
	FConstraintInstance& Joint = CaughtJoint->ConstraintInstance;
	Joint.SetLinearDriveAccelerationMode(false);
	Joint.SetLinearPositionDrive(true, true, true);
	Joint.SetLinearVelocityDrive(true, true, true);
	Joint.SetLinearPositionTarget(FVector::ZeroVector);
	Joint.SetLinearVelocityTarget(FVector::ZeroVector);
	Joint.SetLinearDriveParams(FVector(Stiff), FVector(Damp), FVector(Force, Side, Side));
	const float Torque = HoldTorque * 10000.f;
	const float TurnStiff = Torque / FMath::DegreesToRadians(FMath::Max(BladeBiteGiveDegrees, 0.5f));
	const float Inertia = Kilos * FMath::Square(FMath::Max(AlongCm, 10.f));
	Joint.SetAngularDriveAccelerationMode(false);
	Joint.SetAngularDriveMode(EAngularDriveMode::SLERP);
	Joint.SetOrientationDriveSLERP(true);
	Joint.SetAngularVelocityDriveSLERP(true);
	Joint.SetAngularOrientationTarget(FQuat::Identity);
	Joint.SetAngularVelocityTarget(FVector::ZeroVector);
	Joint.SetAngularDriveParams(TurnStiff, BladeBiteDampingRatio * 2.f * FMath::Sqrt(TurnStiff * Inertia), Torque);
	CaughtJoint->SetConstrainedComponents(Mesh, HandBone, IntoBody, IntoBody ? IntoBone : NAME_None);
	Joint.SetRefPosition(EConstraintFrame::Frame2, Into ? Into->GetUnrealWorldTransform().InverseTransformPositionNoScale(At + Sink) : At + Sink);
	CaughtBody = IntoBody;
	CaughtBone = IntoBody ? IntoBone : NAME_None;
	if (Into)
	{
		const FTransform BoneFrame = Into->GetUnrealWorldTransform();
		CaughtAnchorLocal = BoneFrame.InverseTransformPositionNoScale(At + Sink);
		CaughtNormalLocal = BoneFrame.InverseTransformVectorNoScale(Normal.GetSafeNormal());
		CaughtTurnLocal = BoneFrame.GetRotation().Inverse() * Item->GetActorQuat();
	}
	CaughtAnchor = At + Sink;
	CaughtTurn = Item->GetActorQuat();
	CaughtAlongCm = AlongCm;
	CaughtOffLine = MeetOffLine;
	CaughtHoldNewtons = HoldNewtons;
	return true;
}

void UAedirFistArms::HoldArmInFixed(int32 Slot, float Share) const
{
	// What holds the blade takes the arm's going: the hand's, forearm's and upper arm's bodies lose this share of how they
	// move against the body.
	const ACharacter* Holder = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* Mesh = Holder ? Holder->GetMesh() : nullptr;
	if (!Mesh || Share <= 0.f)
	{
		return;
	}
	const FVector Body = GetOwner()->GetVelocity();
	const TCHAR* Bones[3] = { TEXT("hand"), TEXT("lowerarm"), TEXT("upperarm") };
	for (const TCHAR* Bone : Bones)
	{
		FBodyInstance* Part = Mesh->GetBodyInstance(FName(*FString::Printf(TEXT("%s%s"), Bone, Slot == 1 ? TEXT("_r") : TEXT("_l"))));
		if (Part && Part->IsValidBodyInstance() && Part->IsInstanceSimulatingPhysics())
		{
			const float Keep = 1.f - FMath::Clamp(Share, 0.f, 1.f);
			Part->SetLinearVelocity(Body + (Part->GetUnrealWorldVelocity() - Body) * Keep, false);
			Part->SetAngularVelocityInRadians(Part->GetUnrealWorldAngularVelocityInRadians() * Keep, false);
		}
	}
}

void UAedirFistArms::MeetFixed(int32 Slot, const AAedirItemActor* Item, const FHitResult& Hit, float AlongCm, const FVector& Came)
{
	// The blade met something fixed. What it brought into it, the blade's weight and the arm's behind it at the speed it came
	// straight in, says what it does there.
	const FVector Normal = Hit.ImpactNormal.IsNearlyZero() ? -Came.GetSafeNormal() : FVector(Hit.ImpactNormal);
	const float Into = FMath::Max(-static_cast<float>(FVector::DotProduct(Came, Normal)), 0.f);
	// Resting on it or drawn away from it, it is not stopped: the arms go where they will.
	if (Into < BladeFixedLeastIntoSpeed)
	{
		return;
	}
	const float Joules = 0.5f * (Item->Weight + BladeBlowArmKg) * FMath::Square(Into / 100.f);
	const bool bWood = AAedirDustPuff::GroundOf(Hit) == EAedirDustGround::Wood;
	// Only an axe's bit, on a haft (battleaxes, greataxes, the halberd's blade), is caught in wood; a sword, a dagger, a
	// spear, a staff or anything blunt stops on it or springs back, and so does the haft or the back of the head.
	const bool bEdge = Item->GetDamageType() == EAedirDamageType::Slash && Item->IsHafted() && !MeetOffLine.IsNearlyZero();
	AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(GetOwner());
	const ACharacter* Holder = Cast<ACharacter>(GetOwner());
	const AAedirCreature* Own = Cast<AAedirCreature>(GetOwner());
	AAedirItemActor* Held = Own && Own->Interaction ? Own->Interaction->GetHeldItem(Slot == 1 ? EAedirHand::Right : EAedirHand::Left) : nullptr;
	const float Hard = FMath::Clamp((Joules - static_cast<float>(BladeBiteJoulesMinMax.X)) / FMath::Max(static_cast<float>(BladeBiteJoulesMinMax.Y - BladeBiteJoulesMinMax.X), 1.f), 0.f, 1.f);
	const float Bite = FMath::Lerp(static_cast<float>(BladeBiteDepthCmMinMax.X), static_cast<float>(BladeBiteDepthCmMinMax.Y), Hard);
	// Where the place on the blade that met it is held: where it met it, on in as deep as it bit (the touch found inside
	// it is already that much in).
	const FVector Sink = -Normal * FMath::Max(Bite - static_cast<float>(Hit.PenetrationDepth), 0.f);
	if (bWood && bEdge && Joules >= BladeBiteJoulesMinMax.X && Held && Holder && Holder->GetMesh() && BiteBladeInFixed(Slot, Item, AlongCm, Hit.Location, Sink, Normal, Hard))
	{
		// An edge into wood bites as deep as the blow was hard, the blow's going spent in it, and stays there as long as the
		// wood holds it against the arm; the blade passes the wood while it is in it.
		CaughtBiteCm = Bite;
		CaughtFor = 0.f;
		CaughtTension = 0.f;
		CaughtPullNewtons = 0.f;
		CaughtPullMost = 0.f;
		CaughtWrenchFor = 0.f;
		CaughtOutCm = 0.f;
		CaughtShiftCm = 0.f;
		CaughtTurnDegrees = 0.f;
		CaughtClearFrames = 0;
		CaughtSlot = Slot;
		CaughtThing = Hit.GetComponent();
		CaughtNormal = Normal;
		CaughtItem = Held;
		if (CVarAedirBladeBites.GetValueOnGameThread() != 0)
		{
			Held->SetInFixed(true);
		}
		bCaught = true;
		AimSpeed = FVector2D::ZeroVector;
		HoldArmInFixed(Slot, BladeBiteStopShare);
		StartShudder(Joules, FVector::CrossProduct(Item->GetActorForwardVector(), Normal));
		if (Player)
		{
			Player->ShakeViewFromJolt(Hard);
		}
		UE_LOG(LogAedir, Log, TEXT("[Caught] %s's blade bites %.1f cm into %s at %.0f cm/s straight in, %.0f J; the wood holds it with up to %.0f N"), *GetNameSafe(GetOwner()), Bite, *GetNameSafe(Hit.GetActor()), Into, Joules, CaughtHoldNewtons);
		return;
	}
	// Stone, metal, or wood struck too lightly or with no edge: the arms go back to where they were as it touched, springing
	// back off it, and the blade shudders.
	Aim = AimShown[1];
	AimSpeed = -AimSpeed * BladeReboundShare;
	StartShudder(Joules, Normal);
	if (Player && Joules > static_cast<float>(BladeBiteJoulesMinMax.X))
	{
		Player->ShakeViewFromJolt(FMath::Clamp(Joules / FMath::Max(BladeShudderFullJoules, 1.f), 0.f, 1.f));
	}
	UE_CLOG(CVarAedirSwingLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Caught] %s's blade is stopped by %s at %.0f cm/s straight in, %.0f J (%s)"), *GetNameSafe(GetOwner()), *GetNameSafe(Hit.GetActor()), Into, Joules,
		bWood && bEdge ? TEXT("wood, too light to bite") : bWood ? TEXT("wood, no axe's bit to bite") : TEXT("does not take an edge"));
}

FVector2D UAedirFistArms::PressKeep(const FVector2D& Wanted) const
{
	// Only its going on into the thing is held back: along it and away from it the mouse has the arms as ever.
	const double Into = BladePress > 0.f ? FVector2D::DotProduct(Wanted - BladePressAim, BladePressWay) - (bPressStuck ? BladeCaughtAheadShare : BladePressAheadShare) : 0.0;
	return Into > 0.0 ? Wanted - BladePressWay * (Into * BladePress) : Wanted;
}

void UAedirFistArms::OnArmHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit)
{
	// What an arm, or the blade that is part of its hand, meets this step, and how hard the two press on each other.
	++ArmHitsAnyCount;
	const FString Bone = Hit.MyBoneName.ToString();
	const AActor* Struck = HitComponent ? HitComponent->GetOwner() : nullptr;
	const bool bWeapon = Struck && Struck != GetOwner();
	// A held weapon, part of the hand's body as it is, tells of what it meets itself.
	const int32 Side = bWeapon ? (Struck == AedirFistsHeldItem(GetOwner(), 1) ? 1 : Struck == AedirFistsHeldItem(GetOwner(), 0) ? 0 : -1) : Bone.EndsWith(TEXT("_l")) ? 0 : Bone.EndsWith(TEXT("_r")) ? 1 : -1;
	if (Side < 0 || (!bWeapon && !Bone.StartsWith(TEXT("hand")) && !Bone.StartsWith(TEXT("lowerarm"))))
	{
		return;
	}
	if (const AAedirItemActor* Thing = Cast<AAedirItemActor>(OtherActor); Thing && (Thing == AedirFistsHeldItem(GetOwner(), 0) || Thing == AedirFistsHeldItem(GetOwner(), 1)))
	{
		return;
	}
	// Both hands' own parts on one handle touch each other all the time.
	if (OtherActor == GetOwner() && (Hit.BoneName.ToString().StartsWith(TEXT("hand")) || Hit.BoneName.ToString().StartsWith(TEXT("lowerarm"))))
	{
		return;
	}
	++ArmHitsHeardCount[Side];
	const float Size = static_cast<float>(NormalImpulse.Size());
	if (Size > ArmHitBiggest[Side])
	{
		ArmHitBiggest[Side] = Size;
		ArmHitWith[Side] = OtherComponent;
	}
	ArmHitImpulse[Side] += Size;
}

void UAedirFistArms::ReadArmHits(float DeltaTime)
{
	USkeletalMeshComponent* HitMesh = Cast<ACharacter>(GetOwner()) ? Cast<ACharacter>(GetOwner())->GetMesh() : nullptr;
	if (HitMesh && !bArmHitsHeard)
	{
		bArmHitsHeard = true;
		HitMesh->OnComponentHit.AddUniqueDynamic(this, &UAedirFistArms::OnArmHit);
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const AAedirItemActor* Now = AedirFistsHeldItem(GetOwner(), Side);
		UPrimitiveComponent* NowPart = Now ? Cast<UPrimitiveComponent>(Now->GetRootComponent()) : nullptr;
		if (ArmHitsHeardOn[Side].Get() != NowPart)
		{
			// Held in both hands it is in both slots: let go of by one, the other still hears it.
			if (UPrimitiveComponent* Before = ArmHitsHeardOn[Side].Get(); Before && Before != ArmHitsHeardOn[1 - Side].Get())
			{
				Before->OnComponentHit.RemoveDynamic(this, &UAedirFistArms::OnArmHit);
			}
			ArmHitsHeardOn[Side] = NowPart;
			if (NowPart)
			{
				NowPart->OnComponentHit.AddUniqueDynamic(this, &UAedirFistArms::OnArmHit);
			}
		}
		ArmTouchNewtons[Side] = DeltaTime > KINDA_SMALL_NUMBER ? ArmHitImpulse[Side] / DeltaTime / 100.f : 0.f;
		ArmTouchWith[Side] = ArmHitImpulse[Side] > 0.f ? ArmHitWith[Side] : nullptr;
		ArmHitImpulse[Side] = ArmHitBiggest[Side] = 0.f;
	}
}

void UAedirFistArms::HoldPressCapped(int32 Slot, const AAedirItemActor* Item, float DeltaTime, UAedirBodyControlComponent* Body)
{
	// The arms have a person's force and no more (UAedirBodyControlComponent::bArmForceCapped): stopped by whatever it may be,
	// a trunk, the ground, a body, another blade, the own body, or stuck in it, they press with what a person presses with.
	// The mouse may run on; the pose stays by the arm, so nothing is wound up to be let loose as the thing gives.
	const ACharacter* Holder = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* HolderMesh = Holder ? Holder->GetMesh() : nullptr;
	if (!HolderMesh || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	float Pressing[2] = { 0.f, 0.f };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FName HandName = Side == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
		const FTransform HandAt = HolderMesh->GetSocketTransform(HandName);
		const bool bBlade = Side == Slot && Item;
		const FVector End = bBlade ? Item->GetGripWorld() + Item->GetActorForwardVector() * Item->GetWeaponLength() : HandAt.GetLocation();
		// Against the body it is on: walking with a blade on a wall is no swing.
		const float Speed = bPressEndKnown[Side] ? static_cast<float>(((End - PressEndWas[Side]) / DeltaTime - GetOwner()->GetVelocity()).Size()) : 0.f;
		PressEndWas[Side] = End;
		bPressEndKnown[Side] = true;
		FVector WayOut = FVector::ZeroVector;
		UPrimitiveComponent* Thing = nullptr;
		const float Depth = bBlade && !bCaught ? MeasureBladeInFixed(Item, WayOut, Thing) : 0.f;
		const bool bStuck = bBlade && bCaught;
		const bool bTouch = bStuck || Depth > 0.f || ArmTouchNewtons[Side] >= PressTouchNewtons;
		const float Still = bStuck ? 1.f : 1.f - FMath::SmoothStep(static_cast<float>(PressStillCmPerSecMinMax.X), FMath::Max(static_cast<float>(PressStillCmPerSecMinMax.Y), static_cast<float>(PressStillCmPerSecMinMax.X) + 1.f), Speed);
		if (bTouch && Still > PressShare[Side])
		{
			PressShare[Side] = Still;
		}
		if (bTouch && Still > 0.f)
		{
			PressShareLeft[Side] = BladePressHoldSeconds;
		}
		else
		{
			PressShareLeft[Side] = FMath::Max(PressShareLeft[Side] - DeltaTime, 0.f);
		}
		if (PressShareLeft[Side] <= 0.f)
		{
			PressShare[Side] = FMath::Max(PressShare[Side] - DeltaTime / FMath::Max(BladePressLetGoSeconds, 0.02f), 0.f);
		}
		Pressing[Side] = PressShare[Side];
		if (!bBlade)
		{
			continue;
		}
		// The blade's pose is kept by the blade: the way on past where it stopped is held back, any other is free.
		if (PressShare[Side] <= 0.f)
		{
			BladePress = 0.f;
			bPressStuck = false;
			continue;
		}
		if (bStuck != bPressStuck || BladePress <= 0.f)
		{
			const FVector2D Going = AimSpeed.Size() > 0.05 ? FVector2D(AimSpeed) : MouseAim - Aim;
			if (bStuck || Going.Size() > 0.01)
			{
				bPressStuck = bStuck;
				BladePressAim = Aim;
				BladePressWay = Going.Size() > 0.01 ? Going.GetSafeNormal() : FVector2D(1.0, 0.0);
			}
			else
			{
				continue;
			}
		}
		if (bPressStuck)
		{
			// Stuck, it is held whichever way the arm goes at it.
			const FVector2D Off = MouseAim - BladePressAim;
			BladePressWay = Off.Size() > 0.01 ? Off.GetSafeNormal() : BladePressWay;
		}
		else if (FVector2D::DotProduct(MouseAim - BladePressAim, BladePressWay) < -BladePressAheadShare)
		{
			// Drawn away from it, it is not pressed on any more.
			PressShareLeft[Side] = 0.f;
		}
		BladePress = PressShare[Side];
		const FVector EndPosed = Body->GetPoseTransform(HandName).TransformPosition(HandAt.InverseTransformPosition(End));
		const float Ahead = WayOut.IsNearlyZero() ? static_cast<float>(FVector::Dist(EndPosed, End)) : -static_cast<float>(FVector::DotProduct(EndPosed - End, WayOut));
		if (bTouch && !bPressStuck && Ahead > BladePressMostCm)
		{
			BladePressAim -= BladePressWay * (FMath::Min(Ahead - BladePressMostCm, 60.f) / 100.0 * (1.0 - FMath::Exp(-BladePressBackRate * DeltaTime)));
		}
	}
	// Both hands on one weapon press with it together.
	if (GripAlpha > 0.5f)
	{
		Pressing[0] = Pressing[1] = FMath::Max(Pressing[0], Pressing[1]);
	}
	Body->SetArmPressing(Pressing[0], Pressing[1]);
}

void UAedirFistArms::HoldPress(int32 Slot, const AAedirItemActor* Item, float DeltaTime)
{
	// A held blade lying against something fixed is pressed on it as a person presses: the mouse may run on ahead, but the arms
	// are sent only a little on past where they are stopped, and push with no more than a person's strength there
	// (UAedirBodyControlComponent::ArmPressTorqueNm). Sent on after the mouse, they pulled ever harder until the blade was
	// forced through or thrown off, and shook between the two.
	ACharacter* Holder = Cast<ACharacter>(GetOwner());
	UAedirBodyControlComponent* Body = Holder ? Holder->FindComponentByClass<UAedirBodyControlComponent>() : nullptr;
	const bool bForceLog = CVarAedirHandMoveLog.GetValueOnGameThread() != 0 && Holder && Holder->IsPlayerControlled();
	const bool bCapped = Body && Body->IsArmForceCapped();
	if (Body && (bCapped || bForceLog))
	{
		ReadArmHits(DeltaTime);
	}
	if (Body && bForceLog)
	{
		// The force at what each arm meets, and what each of its joints asks for and may have.
		FVector LogOut = FVector::ZeroVector;
		UPrimitiveComponent* LogThing = nullptr;
		const float LogDepth = Slot >= 0 && Item ? MeasureBladeInFixed(Item, LogOut, LogThing) : 0.f;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			UE_LOG(LogAedir, Display, TEXT("[ArmForce] phase %d t %.4f dt %.4f slot %d touch %.1f with %s in %.2f stuck %d pull %.1f pressing %.2f grip at %s point at %s chest at %s told %d of %d welded %d listening %d left %.2f |%s"), CVarAedirHandMoveLog.GetValueOnGameThread(), GetWorld()->GetTimeSeconds(), DeltaTime, Side, ArmTouchNewtons[Side],
				ArmTouchWith[Side].IsValid() ? *GetNameSafe(ArmTouchWith[Side]->GetOwner()) : TEXT("-"), Side == Slot ? LogDepth : 0.f, bCaught && Side == CaughtSlot ? 1 : 0, bCaught && Side == CaughtSlot ? CaughtPullNewtons : 0.f, Body->GetArmPressing(Side),
				Side == Slot && Item ? *Item->GetGripWorld().ToCompactString().Replace(TEXT(" "), TEXT("")) : TEXT("-"), Side == Slot && Item ? *(Item->GetGripWorld() + Item->GetActorForwardVector() * Item->GetWeaponLength()).ToCompactString().Replace(TEXT(" "), TEXT("")) : TEXT("-"),
				*Holder->GetMesh()->GetSocketLocation(TEXT("spine_05")).ToCompactString().Replace(TEXT(" "), TEXT("")), ArmHitsHeardCount[Side], ArmHitsAnyCount,
				ArmHitsHeardOn[Side].IsValid() && ArmHitsHeardOn[Side]->IsWelded() ? 1 : 0, ArmHitsHeardOn[Side].IsValid() ? 1 : 0, Body->GetArmLeft(Side), *Body->DescribeArmForces(Side));
		}
	}
	if (bCapped)
	{
		HoldPressCapped(Slot, Item, DeltaTime, Body);
		return;
	}
	bPressStuck = false;
	FVector WayOut;
	UPrimitiveComponent* Thing = nullptr;
	const bool bOn = Slot >= 0 && Item && !bCaught && CVarAedirBladePress.GetValueOnGameThread() != 0;
	const float Depth = bOn ? MeasureBladeInFixed(Item, WayOut, Thing) : 0.f;
	if (Depth > 0.f)
	{
		if (BladePress <= 0.f)
		{
			// Stopped here: the way the mouse was taking the arms is the way into it.
			const FVector2D Going = AimSpeed.Size() > 0.05 ? FVector2D(AimSpeed) : MouseAim - Aim;
			if (Going.Size() > 0.01)
			{
				BladePressWay = Going.GetSafeNormal();
				BladePressAim = Aim;
				BladePress = 1.f;
			}
		}
		BladePressLeft = BladePressHoldSeconds;
	}
	else
	{
		BladePressLeft = FMath::Max(BladePressLeft - DeltaTime, 0.f);
	}
	if (!bOn)
	{
		BladePressLeft = BladePress = 0.f;
	}
	if (BladePress > 0.f)
	{
		// Drawn away from it, or clear of it for a moment, it is let go of over a moment, so nothing jumps.
		const bool bAway = FVector2D::DotProduct(MouseAim - BladePressAim, BladePressWay) < -BladePressAheadShare;
		if (BladePressLeft <= 0.f || bAway)
		{
			BladePress = FMath::Max(BladePress - DeltaTime / FMath::Max(BladePressLetGoSeconds, 0.02f), 0.f);
		}
		else
		{
			BladePress = 1.f;
		}
		// The arms were on ahead of the real blade as it touched: where they are held comes back until the pose has the point no
		// more than BladePressMostCm past where it really is.
		const FName HandBone = Slot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
		if (Depth > 0.f && Body && Holder->GetMesh())
		{
			const FVector Tip = Item->GetGripWorld() + Item->GetActorForwardVector() * Item->GetWeaponLength();
			const FTransform HandNow = Holder->GetMesh()->GetSocketTransform(HandBone);
			const FVector TipPosed = Body->GetPoseTransform(HandBone).TransformPosition(HandNow.InverseTransformPosition(Tip));
			const float Into = -static_cast<float>(FVector::DotProduct(TipPosed - Tip, WayOut));
			const float Over = Into - BladePressMostCm;
			if (Over > 0.f)
			{
				BladePressAim -= BladePressWay * (FMath::Min(Over, 60.f) / 100.0 * (1.0 - FMath::Exp(-BladePressBackRate * DeltaTime)));
			}
		}
	}
	if (Body)
	{
		Body->SetArmPressing(Slot == 0 || GripAlpha > 0.5f ? BladePress : 0.f, Slot == 1 ? BladePress : 0.f);
	}
	UE_CLOG(CVarAedirHandMoveLog.GetValueOnGameThread() != 0 && (Depth > 0.f || BladePress > 0.f), LogAedir, Display, TEXT("[Press] phase %d t %.4f slot %d in %.2f on %s press %.2f held at %.3f %.3f way %.2f %.2f"),
		CVarAedirHandMoveLog.GetValueOnGameThread(), GetWorld()->GetTimeSeconds(), Slot, Depth, *GetNameSafe(Thing), BladePress, BladePressAim.X, BladePressAim.Y, BladePressWay.X, BladePressWay.Y);
}

void UAedirFistArms::UpdateBladeSpring(float DeltaTime)
{
	// Followed the same way at any frame rate: the share closed in a frame grows with its length as a first-order lag does.
	MouseFieldSpeed = FMath::Lerp(MouseFieldSpeed, MouseFieldSpeedRaw, 1.f - FMath::Exp(-FMath::Max(BladeSpringMouseSpeedRate, 0.f) * DeltaTime));
	const AAedirCreature* Own = Cast<AAedirCreature>(GetOwner());
	const UAedirStatsComponent* Stats = Own ? Own->Stats.Get() : nullptr;
	// The arm's strength and breath, as its grip on the weapon has them.
	const float Strong = Stats ? FMath::Clamp(Stats->Strength / FMath::Max(BladeGripRefStrength, 1.f), static_cast<float>(BladeGripStrengthShareMinMax.X), static_cast<float>(BladeGripStrengthShareMinMax.Y)) : 1.f;
	const float Breath = FMath::Lerp(FMath::Clamp(BladeSpringTiredShare, 0.f, 1.f), 1.f, Stats ? Stats->GetStaminaFraction() : 1.f);
	const float Fast = FMath::SmoothStep(static_cast<float>(BladeSpringMouseSpeedMinMax.X), FMath::Max(static_cast<float>(BladeSpringMouseSpeedMinMax.Y), static_cast<float>(BladeSpringMouseSpeedMinMax.X) + 0.01f), MouseFieldSpeed);
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const AAedirItemActor* Item = AedirFistsHeldItem(GetOwner(), Slot);
		BladeSpringHzNow[Slot] = 0.f;
		BladeSpringMostAccelNow[Slot] = 0.f;
		BladePressNow[Slot] = 0.f;
		if (!Item || !bArmed[Slot])
		{
			continue;
		}
		// Its turning weight about the hand, from its mass and length.
		const float Lever = FMath::Max(Item->GetWeaponLength(), 10.f) * 0.01f * BladeSpringTurnShare;
		const float Turning = FMath::Max(Item->Weight, 0.1f) * Lever * Lever;
		const float Heavy = FMath::Clamp(FMath::Sqrt(BladeSpringRefKgM2 / Turning), static_cast<float>(BladeSpringHeavyShareMinMax.X), static_cast<float>(BladeSpringHeavyShareMinMax.Y));
		const float Both = Slot == 1 ? FMath::Lerp(1.f, BladeSpringTwoHandTorqueShare, GetGripAlpha()) : 1.f;
		BladePressNow[Slot] = BladeSpringTorqueNm * Strong * Breath * Both;
		const bool bSpringOn = IsBladeSpringOn();
		if (bSpringOn != bBladeSpringTold[Slot])
		{
			bBladeSpringTold[Slot] = bSpringOn;
			BladeSpringToldItem[Slot] = nullptr;
		}
		if (bSpringOn)
		{
			BladeSpringHzNow[Slot] = FMath::Lerp(static_cast<float>(BladeSpringHzMinMax.X), static_cast<float>(BladeSpringHzMinMax.Y), Fast) * Heavy;
			BladeSpringMostAccelNow[Slot] = BladePressNow[Slot] / Turning;
		}
		if (BladeSpringToldItem[Slot].Get() != Item)
		{
			BladeSpringToldItem[Slot] = Item;
			const float Length = FMath::Max(Item->GetWeaponLength(), 10.f);
			const float Out = BladeSpringArmReachCm + Length * BladeSpringTurnShare;
			const float RefOut = BladeSpringArmReachCm + BladeSpringRefLengthCm * BladeSpringTurnShare;
			UE_LOG(LogAedir, Log, TEXT("[BladeSpring] %s in slot %d: %.0f cm long, %.2f kg; the point goes round at %.0f cm (reach %.0f + length), turning weight %.3f kg m2, spring %.1f-%.1f Hz, arms' pace %.2f of the reference%s"),
				*Item->GetName(), Slot, Length, Item->Weight, BladeSpringArmReachCm + Length, BladeSpringArmReachCm, Turning,
				BladeSpringHzMinMax.X * Heavy, BladeSpringHzMinMax.Y * Heavy, FMath::Clamp(FMath::Sqrt(BladeAimRefKg * RefOut * RefOut / (FMath::Max(Item->Weight, 0.1f) * Out * Out)), BladeAimMinShare, BladeAimMaxShare), bSpringOn ? TEXT("") : TEXT(" (spring off)"));
		}
	}
}

void UAedirFistArms::UpdateBladeOnFixed(float DeltaTime)
{
	// A blade in the stance meets fixed things as a blade: it is felt for along the way three places on it went since the
	// frame before; what it meets stops it, or takes its edge and holds it.
	ShudderLeft = FMath::Max(ShudderLeft - DeltaTime, 0.f);
	BladeHoldLeft = FMath::Max(BladeHoldLeft - DeltaTime, 0.f);
	const int32 Slot = HeldNow(1) && bArmed[1] ? 1 : HeldNow(0) && bArmed[0] ? 0 : -1;
	const AAedirItemActor* Item = Slot >= 0 ? AedirFistsHeldItem(GetOwner(), Slot) : nullptr;
	UWorld* World = GetWorld();
	CaughtLetGoAge += DeltaTime;
	// Come out of the wood, the blade is solid against the world again once it is clear of it.
	if (AAedirItemActor* Clearing = CaughtItem.Get(); Clearing && !bCaught)
	{
		FVector WayOut;
		UPrimitiveComponent* Thing = nullptr;
		ClearingFor += DeltaTime;
		if (bClearingFromBody)
		{
			// Out of a body, it passes the flesh a moment and is then solid against bodies again.
			if (Clearing != Item || ClearingFor > BladeClearMostSeconds)
			{
				Clearing->SetLodged(false);
				CaughtItem.Reset();
				bClearingFromBody = false;
			}
		}
		else if (Clearing != Item || MeasureBladeInFixed(Clearing, WayOut, Thing) <= 0.f || ClearingFor > BladeClearMostSeconds)
		{
			Clearing->SetInFixed(false);
			// A body it was in may be gone before it could be cleared from it: solid against bodies again all the same.
			Clearing->SetLodged(false);
			CaughtItem.Reset();
		}
	}
	if (!Item || !World || Alpha[Slot] < 0.5f || bDevFrozen || DeltaTime <= KINDA_SMALL_NUMBER || CVarAedirBladeMeetsFixed.GetValueOnGameThread() == 0)
	{
		LetGoCaught(TEXT("the stance was let go"));
		bBladePointsKnown[0] = bBladePointsKnown[1] = false;
		return;
	}
	// Checked by a bone, the arms stay where they were a moment.
	if (BladeHoldLeft > 0.f)
	{
		Aim = BladeHoldAim;
		AimSpeed = FVector2D::ZeroVector;
	}
	const FVector Axis = Item->GetActorForwardVector();
	const FVector Grip = Item->GetGripWorld();
	const float Length = Item->GetWeaponLength();
	// Three places along it, and an axe's bit out from its haft as a fourth.
	static constexpr float Shares[4] = { 0.35f, 0.7f, 1.f, 1.f };
	const FVector BitLocal = GetBitEdgeLocal(Item);
	const FVector GripLocal = FTransform(Item->GetActorQuat(), Item->GetActorLocation()).InverseTransformPosition(Grip);
	// The bit's middle, off the line through the grip: along it as far as the head is, out from it as far as the bit stands.
	const float BitAlong = BitLocal.IsNearlyZero() ? Length : static_cast<float>(BitLocal.X - GripLocal.X);
	const FVector BitOff = BitLocal.IsNearlyZero() ? FVector::ZeroVector : FVector(0.0, BitLocal.Y - GripLocal.Y, BitLocal.Z - GripLocal.Z);
	const int32 PointCount = BitLocal.IsNearlyZero() ? 3 : 4;
	FVector Points[4];
	for (int32 Point = 0; Point < 3; ++Point)
	{
		Points[Point] = Grip + Axis * FMath::Lerp(BladeFixedFromCm, Length, Shares[Point]);
	}
	Points[3] = Grip + Axis * BitAlong + Item->GetActorQuat().RotateVector(BitOff);
	auto AlongOf = [&](int32 Point) { return Point == 3 ? BitAlong : FMath::Lerp(BladeFixedFromCm, Length, Shares[Point]); };
	auto OffOf = [&](int32 Point) { return Point == 3 ? BitOff : FVector::ZeroVector; };
	const bool bKnown = bBladePointsKnown[Slot];
	auto Remember = [&]()
	{
		for (int32 Point = 0; Point < 4; ++Point)
		{
			BladePointsGoingWas[Slot][Point] = bKnown ? FVector((Points[Point] - BladePointsWas[Slot][Point]) / DeltaTime) : FVector::ZeroVector;
			BladePointsWas[Slot][Point] = Points[Point];
		}
		bBladePointsKnown[Slot] = true;
	};
	// The speed a place on the blade came in with: as it went this frame or the one before, whichever was the faster.
	auto CameAt = [&](int32 Point)
	{
		const FVector Now = (Points[Point] - BladePointsWas[Slot][Point]) / DeltaTime;
		const FVector& Before = BladePointsGoingWas[Slot][Point];
		return (Before.SizeSquared() > Now.SizeSquared() ? Before : Now) - GetOwner()->GetVelocity();
	};

	if (bCaught)
	{
		CaughtFor += DeltaTime;
		const UPrimitiveComponent* Thing = CaughtThing.Get();
		const USkeletalMeshComponent* InBody = CaughtBody.Get();
		const FBodyInstance* InBone = InBody ? InBody->GetBodyInstance(CaughtBone) : nullptr;
		if (InBone && InBone->IsValidBodyInstance())
		{
			// In a body the bite goes with the bone it is in.
			const FTransform BoneFrame = InBone->GetUnrealWorldTransform();
			CaughtAnchor = BoneFrame.TransformPositionNoScale(CaughtAnchorLocal);
			CaughtNormal = BoneFrame.TransformVectorNoScale(CaughtNormalLocal);
			CaughtTurn = BoneFrame.GetRotation() * CaughtTurnLocal;
			CaughtClearFrames = 0;
		}
		else if (InBody)
		{
			Thing = nullptr;
		}
		else
		{
			FVector WayOut;
			UPrimitiveComponent* InThing = nullptr;
			const float Depth = MeasureBladeInFixed(Item, WayOut, InThing);
			CaughtClearFrames = Depth > 0.2f ? 0 : CaughtClearFrames + 1;
		}
		// Where the place that bit is now against where the wood holds it: drawn back out the way it went in, shifted, and
		// how the blade is turned from how it bit.
		const FVector Bit = Grip + Axis * CaughtAlongCm + Item->GetActorQuat().RotateVector(CaughtOffLine);
		const FVector Shift = Bit - CaughtAnchor;
		CaughtOutCm = static_cast<float>(FVector::DotProduct(Shift, CaughtNormal));
		CaughtShiftCm = static_cast<float>(Shift.Size());
		CaughtTurnDegrees = FMath::RadiansToDegrees(static_cast<float>(Item->GetActorQuat().AngularDistance(CaughtTurn)));
		// How hard the wood pulls on it now, against how hard it can.
		FVector Pull = FVector::ZeroVector;
		FVector Twist = FVector::ZeroVector;
		if (CaughtJoint)
		{
			CaughtJoint->GetConstraintForce(Pull, Twist);
		}
		CaughtPullNewtons = static_cast<float>(Pull.Size()) / 100.f;
		{
			// The joint holds by its drive, whose force its own reading leaves out (near nothing, in wood or a bone alike): the
			// pull is taken from how far the bite is drawn off where it holds it, as its spring pulls, no more than it can.
			const FVector Off = Bit - CaughtAnchor;
			const float OffOut = FMath::Abs(static_cast<float>(FVector::DotProduct(Off, CaughtNormal)));
			const float OffSide = static_cast<float>(FVector::VectorPlaneProject(Off, CaughtNormal).Size());
			const float Give = FMath::Max(BladeBiteGiveCm, 0.1f);
			const float AlongPull = FMath::Min(CaughtHoldNewtons, CaughtHoldNewtons * OffOut / Give);
			const float SidePull = FMath::Min(CaughtHoldNewtons * FMath::Max(BladeBiteSideShare, 1.f), CaughtHoldNewtons * OffSide / Give);
			CaughtPullNewtons = FMath::Max(CaughtPullNewtons, FMath::Sqrt(AlongPull * AlongPull + SidePull * SidePull));
		}
		UE_CLOG(InBody && CVarAedirSwingLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Lodged] t %.3f pull %.0f N, out %.1f cm, shifted %.1f cm, turned %.0f degrees"), GetWorld()->GetTimeSeconds(), CaughtPullNewtons, CaughtOutCm, CaughtShiftCm, CaughtTurnDegrees);
		CaughtPullMost = FMath::Max(CaughtPullMost, CaughtPullNewtons);
		CaughtTension = FMath::Clamp(CaughtPullNewtons / FMath::Max(CaughtHoldNewtons, 1.f), 0.f, 1.f);
		// The arm has outpulled the wood: drawn out past where it bit, or torn across or turned in it further than the wood
		// gives; or it is found out of it for long, however it came out.
		// Just bitten, the bone's or the wood's hold is given the moment it takes to take the blade's going before it is asked
		// whether it still holds: the blow is found after the step that carried the blade on into the bite.
		const bool bSettling = CaughtFor < (InBody ? BoneBiteSettleSeconds : BladeBiteSettleSeconds);
		// How hard the hand holds the weapon: by Strength and breath, and the less the heavier the weapon, its weight a lever
		// on the fingers against a pull at the blade.
		const AAedirCreature* Own = Cast<AAedirCreature>(GetOwner());
		const UAedirStatsComponent* Stats = Own ? Own->Stats.Get() : nullptr;
		const float Strong = Stats ? FMath::Clamp(Stats->Strength / FMath::Max(BladeGripRefStrength, 1.f), static_cast<float>(BladeGripStrengthShareMinMax.X), static_cast<float>(BladeGripStrengthShareMinMax.Y)) : 1.f;
		const float Breath = FMath::Lerp(BladeGripTiredShare, 1.f, Stats ? Stats->GetStaminaFraction() : 1.f);
		const float Lever = InBody ? FMath::GetMappedRangeValueClamped(BoneWrenchWeaponKgMinMax, BoneWrenchGripShareMinMax, Item->Weight) : 1.f;
		const UAedirBodyControlComponent* Weakness = GetOwner()->FindComponentByClass<UAedirBodyControlComponent>();
		const float GripHolds = BladeGripHoldNewtons * Strong * Breath * Lever * (Weakness ? (GripAlpha > 0.5f ? 0.5f * (Weakness->GetArmLeft(0) + Weakness->GetArmLeft(1)) : Weakness->GetArmLeft(CaughtSlot)) : 1.f);
		// A body falling or reeling away with the blade in its bone drags on it: where the bone holds harder than the hand,
		// the bite keeps the blade and the hand is what gives, the weapon wrenched out of it; a hand that holds harder
		// tears the blade out of the bone instead, as the shift says.
		const float BodyGoing = InBone && InBone->IsValidBodyInstance() ? static_cast<float>((InBone->GetUnrealWorldVelocity() - GetOwner()->GetVelocity()).Size()) : 0.f;
		// Only going on ahead of the blade does it drag on it: shoved along by the blade, or drawn after it, it is the
		// holder's own push or pull, and that never opens the hand.
		const bool bLeads = InBone && InBone->IsValidBodyInstance() && FVector::DotProduct(InBone->GetUnrealWorldVelocity() - GetOwner()->GetVelocity(), -Shift) > 0.0;
		const bool bDragged = InBody && !bSettling && bLeads && BodyGoing >= BoneWrenchBodyCmPerSec;
		const bool bBoneOutholds = bDragged && GripHolds < CaughtHoldNewtons;
		CaughtWrenchFor = bBoneOutholds && CaughtPullNewtons > GripHolds ? CaughtWrenchFor + DeltaTime : 0.f;
		if (CaughtWrenchFor >= BoneWrenchGiveSeconds && GetOwner()->HasAuthority() && Own && Own->Interaction)
		{
			UE_LOG(LogAedir, Log, TEXT("[Drop] %s's %s is wrenched out of the hand: the body it is in falls away at %.0f cm/s and pulls with %.0f N against a grip of %.0f N"), *GetNameSafe(GetOwner()), *Item->GetName(), BodyGoing, CaughtPullNewtons, GripHolds);
			LetGoCaught(TEXT("wrenched out of the hand"));
			Own->Interaction->DropHeld(Slot == 1 ? EAedirHand::Right : EAedirHand::Left);
			return;
		}
		const TCHAR* Out = !Thing || Slot != CaughtSlot ? TEXT("no longer held")
			: bSettling || bBoneOutholds ? nullptr
			: CaughtOutCm > CaughtBiteCm + BladeBiteGiveCm ? TEXT("drawn out")
			: CaughtShiftCm > (InBody ? BoneBiteMostShiftCm : BladeBiteMostShiftCm) ? (InBody ? TEXT("torn loose across the bone") : TEXT("torn loose across the wood"))
			: CaughtTurnDegrees > (InBody ? BoneBiteMostTurnDegrees : BladeBiteMostTurnDegrees) ? TEXT("worked loose by turning")
			: CaughtClearFrames >= BladeCaughtOutFrames ? TEXT("no longer in it") : nullptr;
		if (Out)
		{
			LetGoCaught(Out);
			Remember();
			return;
		}
		// However hard the arm itself pushes or pulls on it, the hand stays closed: the blade works loose, or it stays.
		Remember();
		return;
	}

	if (bKnown && !CaughtItem.IsValid())
	{
		FCollisionObjectQueryParams Types(ECC_WorldStatic);
		Types.AddObjectTypesToQuery(ECC_WorldDynamic);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirBladeMeets), false, GetOwner());
		Params.AddIgnoredActor(Item);
		// The first place along the way, of all of them, that meets something fixed.
		FHitResult First;
		float Soonest = 2.f;
		int32 FirstPoint = 0;
		for (int32 Point = 0; Point < PointCount; ++Point)
		{
			const FVector& From = BladePointsWas[Slot][Point];
			if (FVector::DistSquared(From, Points[Point]) < 0.01)
			{
				continue;
			}
			// On through the frame to come as well: met before the bodies' own collision has slowed it, it meets at the speed
			// it really came.
			TArray<FHitResult> Hits;
			World->SweepMultiByObjectType(Hits, From, Points[Point] + (Points[Point] - From) * BladeFixedAheadShare, FQuat::Identity, Types, FCollisionShape::MakeSphere(BladeFixedRadiusCm), Params);
			for (const FHitResult& Hit : Hits)
			{
				const UPrimitiveComponent* Part = Hit.GetComponent();
				const AActor* Thing = Hit.GetActor();
				if (Part && Thing && !Hit.bStartPenetrating && Hit.Time < Soonest && !Part->IsSimulatingPhysics() && Part->GetCollisionResponseToChannel(ECC_PhysicsBody) == ECR_Block && !Cast<APawn>(Thing)
					&& !Cast<APawn>(Thing->GetOwner()) && !Cast<AAedirItemActor>(Thing) && !Thing->IsA<ALandscapeProxy>() && Hit.ImpactNormal.Z < BladeFixedGroundNormalZ)
				{
					Soonest = Hit.Time;
					First = Hit;
					FirstPoint = Point;
				}
			}
		}
		// The sweep reaches on into the frame to come only to find it early; the blade meets it only once it has really got
		// there this frame, so a fast blade at a low frame rate does not stop short in the air before the thing.
		if (Soonest * (1.f + FMath::Max(BladeFixedAheadShare, 0.f)) <= 1.f)
		{
			MeetOffLine = OffOf(FirstPoint);
			MeetFixed(Slot, Item, First, AlongOf(FirstPoint), CameAt(FirstPoint));
		}
		else
		{
			// Stopped at the surface by the bodies' own collision, the blade is found just inside it instead: it met it there,
			// coming in at the speed its middle and point came.
			FVector WayOut;
			UPrimitiveComponent* Thing = nullptr;
			const float Depth = MeasureBladeInFixed(Item, WayOut, Thing);
			if (Depth > BladeFixedTouchCm && Thing)
			{
				FHitResult Touch;
				Touch.Component = Thing;
				Touch.HitObjectHandle = FActorInstanceHandle(Thing->GetOwner());
				Touch.ImpactNormal = WayOut;
				Touch.Normal = WayOut;
				Touch.PenetrationDepth = Depth;
				// Where on the blade it met: the place along it nearest the thing, from the point back.
				float Nearest = TNumericLimits<float>::Max();
				float Along = Length;
				int32 Met = 2;
				for (int32 Point = PointCount - 1; Point >= 0; --Point)
				{
					FVector Closest;
					const float Away = Thing->GetDistanceToCollision(Points[Point], Closest);
					if (Away >= 0.f && Away < Nearest)
					{
						Nearest = Away;
						Touch.ImpactPoint = Away > 0.f ? Closest : FVector(Points[Point]);
						Touch.Location = Points[Point];
						Along = AlongOf(Point);
						Met = Point;
					}
				}
				MeetOffLine = OffOf(Met);
				// An axe's bit comes in as fast as it went; a blade as its middle and point did.
				const FVector Came = Met == 3 ? CameAt(3) : (CameAt(1) + CameAt(2)) * 0.5;
				MeetFixed(Slot, Item, Touch, Along, Came);
			}
		}
	}
	Remember();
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
			UE_LOG(LogAedir, Display, TEXT("[Swing] t %.3f slot %d mouse %.3f %.3f aim %.3f %.3f speed %.2f %.2f hand %.1f %.1f %.1f tip %.1f %.1f %.1f tipv %.0f %.0f %.0f mid %.0f flat %.2f going %.2f %.2f %.2f wrist %.1f turn %.1f one %.2f waist %.1f two %.2f itemflat %d punch %.2f want %.1f %.1f %.1f sh %.1f %.1f %.1f el %.1f %.1f %.1f head %.1f sweepflat %.2f headgap %.1f off %.1f bit %.2f pole %.2f thrust %.2f"),
				GetWorld()->GetTimeSeconds(), Slot, MouseAim.X, MouseAim.Y, Aim.X, Aim.Y, AimSpeed.X, AimSpeed.Y, HandAt.X, HandAt.Y, HandAt.Z, Tip.X, Tip.Y, Tip.Z, TipSpeed.X, TipSpeed.Y, TipSpeed.Z, Speed,
				Speed > KINDA_SMALL_NUMBER && !FlatNormal.IsNearlyZero() ? FMath::Abs(static_cast<float>(FVector::DotProduct(Going / Speed, FlatNormal))) : -1.f,
				Speed > KINDA_SMALL_NUMBER ? GoingLocal.X / Speed : 0.f, Speed > KINDA_SMALL_NUMBER ? GoingLocal.Y / Speed : 0.f, Speed > KINDA_SMALL_NUMBER ? GoingLocal.Z / Speed : 0.f,
				BladeWristUp[Slot], FistTurn[Slot], OneTurn, WaistYaw, GripAlpha, Item->GetFlatAxisLocal().IsNearlyZero() ? 0 : 1, Punch, WantLocal.X, WantLocal.Y, WantLocal.Z, ShoulderAt.X, ShoulderAt.Y, ShoulderAt.Z, ElbowAt.X, ElbowAt.Y, ElbowAt.Z, HeadZ, SweepFlat, HeadGap, SweepOff,
				Speed > KINDA_SMALL_NUMBER && !GetBitAxisLocal(Item).IsNearlyZero() ? static_cast<float>(FVector::DotProduct(Going / Speed, Item->GetActorQuat().RotateVector(GetBitAxisLocal(Item)))) : -2.f, PoleGuardShare, PoleThrust);
		}
		// How deep the blade shown lies in something fixed, how far the hand's own body is from the hand shown, and how far
		// the mouse has gone on past where the arms are.
		if (CVarAedirSwingLog.GetValueOnGameThread() != 0 && Alpha[Slot] > 0.f)
		{
			FVector WayOut;
			UPrimitiveComponent* Thing = nullptr;
			const float Depth = MeasureBladeInFixed(Item, WayOut, Thing);
			const ACharacter* Character = Cast<ACharacter>(GetOwner());
			const FName HandBone = Slot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
			const FBodyInstance* HandBody = Character && Character->GetMesh() ? Character->GetMesh()->GetBodyInstance(HandBone) : nullptr;
			const float BodyGap = HandBody && HandBody->IsValidBodyInstance() ? static_cast<float>(FVector::Dist(HandBody->GetUnrealWorldTransform().GetLocation(), Character->GetMesh()->GetBoneLocation(HandBone))) : -1.f;
			const FVector GripAt = Item->GetGripWorld();
			const FVector TipAt = GripAt + Axis * Item->GetWeaponLength();
			UE_LOG(LogAedir, Display, TEXT("[Stuck] t %.3f slot %d in %.1f on %s gap %.1f mouseoff %.3f %.3f caught %d tension %.2f pull %.0f N out %.1f shift %.1f turn %.1f grip %.1f %.1f %.1f tip %.1f %.1f %.1f fist asked off the hand %.1f, waist asked %.1f, shoulders on hips %.1f, shoulders on body %.1f, body yaw %.1f"), GetWorld()->GetTimeSeconds(), Slot, Depth, *GetNameSafe(Thing), BodyGap,
				MouseAim.X - Aim.X, MouseAim.Y - Aim.Y, bCaught ? 1 : 0, CaughtTension, CaughtPullNewtons, CaughtOutCm, CaughtShiftCm, CaughtTurnDegrees, GripAt.X, GripAt.Y, GripAt.Z, TipAt.X, TipAt.Y, TipAt.Z,
				FVector::Dist(Character->GetMesh()->GetBoneLocation(HandBone), FistWorld[Slot]),
				WaistYaw, ShouldersOnHipsDegrees(Character->GetMesh()), ShouldersOnBodyDegrees(Character->GetMesh(), GetOwner()->GetActorRotation().Yaw), GetOwner()->GetActorRotation().Yaw);
		}
	}
}

void UAedirFistArms::LogHandMove(float DeltaTime)
{
	// Where each hand's own body is against the body and where the pose asks it, how its wrist is twisted on the forearm
	// and how it is turned on what it holds, so jumps, jolts and trembling can be measured from frame to frame.
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
	if (CVarAedirHandMoveLog.GetValueOnGameThread() == 0 || !Mesh || !Character->IsPlayerControlled())
	{
		return;
	}
	const FTransform& Body = GetOwner()->GetActorTransform();
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const FBodyInstance* Hand = Mesh->GetBodyInstance(Slot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l")));
		const FBodyInstance* Lower = Mesh->GetBodyInstance(Slot == 1 ? FName(TEXT("lowerarm_r")) : FName(TEXT("lowerarm_l")));
		if (!Hand || !Hand->IsValidBodyInstance() || !Lower || !Lower->IsValidBodyInstance())
		{
			continue;
		}
		const FTransform HandAt = Hand->GetUnrealWorldTransform();
		const FVector At = Body.InverseTransformPositionNoScale(HandAt.GetLocation());
		const FVector Elbow = Body.InverseTransformPositionNoScale(Lower->GetUnrealWorldTransform().GetLocation());
		const FVector ElbowAsked = Body.InverseTransformPositionNoScale(ElbowWorld[Slot]);
		const UAedirBodyControlComponent* BodyEnds = GetOwner()->FindComponentByClass<UAedirBodyControlComponent>();
		const FVector Asked = Body.InverseTransformPositionNoScale(FistWorld[Slot]);
		FQuat Swing;
		FQuat Twist;
		(Lower->GetUnrealWorldTransform().GetRotation().Inverse() * HandAt.GetRotation()).ToSwingTwist(FVector::XAxisVector, Swing, Twist);
		const float WristTwist = FMath::RadiansToDegrees(Twist.GetTwistAngle(FVector::XAxisVector));
		const AAedirItemActor* Item = AedirFistsHeldItem(GetOwner(), Slot);
		// The second hand of a grip on both holds what the first does.
		const AAedirItemActor* On = Item ? Item : bTwoHand && Slot == 0 ? AedirFistsHeldItem(GetOwner(), 1) : nullptr;
		const FQuat OnItemTurn = On ? On->GetActorQuat().Inverse() * HandAt.GetRotation() : FQuat::Identity;
		const FRotator OnItem = OnItemTurn.Rotator();
		// How far the hand turned on what it holds since the frame before (degrees).
		const float OnItemStep = FMath::RadiansToDegrees(static_cast<float>(OnItemTurn.AngularDistance(HandOnItemWas[Slot])));
		HandOnItemWas[Slot] = OnItemTurn;
		const float ItemGap = Item ? static_cast<float>(FVector::Dist(Item->GetGripWorld(), HandAt.GetLocation())) : -1.f;
		const FVector Tip = Item ? Body.InverseTransformPositionNoScale(Item->GetGripWorld() + Item->GetActorForwardVector() * Item->GetWeaponLength()) : FVector::ZeroVector;
		// The middle between the shoulders, in the body's frame.
		const FVector ChestHere = Body.InverseTransformPositionNoScale((Mesh->GetBoneLocation(TEXT("upperarm_l")) + Mesh->GetBoneLocation(TEXT("upperarm_r"))) * 0.5);
		// How far the trunk stands turned: the shoulders' line against the body's right, seen from above (degrees, right positive).
		const FVector ShoulderLine = Body.InverseTransformVectorNoScale(Mesh->GetBoneLocation(TEXT("upperarm_r")) - Mesh->GetBoneLocation(TEXT("upperarm_l")));
		const float TrunkTurn = -FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(ShoulderLine.X, ShoulderLine.Y)));
		// The same for the hips (the line between the thighs), and both as the pose has them: which part of the body swings on.
		const auto AcrossTurn = [&Body](const FVector& LeftAt, const FVector& RightAt)
		{
			const FVector Line = Body.InverseTransformVectorNoScale(RightAt - LeftAt);
			return -FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(Line.X, Line.Y)));
		};
		// The chest's own turn, by where the collarbones start on it, against the shoulders' at their far ends.
		const float ChestTurn = AcrossTurn(Mesh->GetBoneLocation(TEXT("clavicle_l")), Mesh->GetBoneLocation(TEXT("clavicle_r")));
		const float ChestPosedTurn = BodyEnds ? AcrossTurn(BodyEnds->GetPoseTransform(TEXT("clavicle_l")).GetLocation(), BodyEnds->GetPoseTransform(TEXT("clavicle_r")).GetLocation()) : 0.f;
		const float HipsTurn = AcrossTurn(Mesh->GetBoneLocation(TEXT("thigh_l")), Mesh->GetBoneLocation(TEXT("thigh_r")));
		const float HipsPosedTurn = BodyEnds ? AcrossTurn(BodyEnds->GetPoseTransform(TEXT("thigh_l")).GetLocation(), BodyEnds->GetPoseTransform(TEXT("thigh_r")).GetLocation()) : 0.f;
		const float TrunkPosedTurn = BodyEnds ? AcrossTurn(BodyEnds->GetPoseTransform(TEXT("upperarm_l")).GetLocation(), BodyEnds->GetPoseTransform(TEXT("upperarm_r")).GetLocation()) : 0.f;
		const FVector HipsHere = Body.InverseTransformPositionNoScale(Mesh->GetBoneLocation(TEXT("pelvis")));
		// The way the point is asked to go and the way the knuckles are asked to lie, in the body's frame.
		const FVector AimWayHere = Body.InverseTransformVectorNoScale(BladeAimWay[Slot]);
		const FVector LeanHere = Body.InverseTransformVectorNoScale(BladeLean[Slot]);
		// Where the pose has the point, the weapon carried as it sits in the hand now.
		FVector PosedTip = FVector::ZeroVector;
		// Where the pose has the elbow and the hand (the arm as the animation solved it, before the muscles follow).
		FVector PosedElbow = FVector::ZeroVector;
		FVector PosedHand = FVector::ZeroVector;
		// The elbow's turns, posed and as the body has it: the forearm about its own length (twist) and the way it is bent off
		// the upper arm's line, in the upper arm's frame (about its Z and its Y), in degrees.
		const auto ElbowTurns = [](const FQuat& Upper, const FQuat& Lower)
		{
			FQuat Swing;
			FQuat Twist;
			(Upper.Inverse() * Lower).ToSwingTwist(FVector::XAxisVector, Swing, Twist);
			const FVector Turn = Swing.ToRotationVector();
			return FVector(FMath::RadiansToDegrees(Twist.GetTwistAngle(FVector::XAxisVector)), FMath::RadiansToDegrees(Turn.Z), FMath::RadiansToDegrees(Turn.Y));
		};
		const FName UpperBone = Slot == 1 ? FName(TEXT("upperarm_r")) : FName(TEXT("upperarm_l"));
		const FName LowerBone = Slot == 1 ? FName(TEXT("lowerarm_r")) : FName(TEXT("lowerarm_l"));
		FVector ElbowPosed = FVector::ZeroVector;
		const FVector ElbowNow = Mesh ? ElbowTurns(Mesh->GetBoneQuaternion(UpperBone), Mesh->GetBoneQuaternion(LowerBone)) : FVector::ZeroVector;
		if (BodyEnds)
		{
			ElbowPosed = ElbowTurns(BodyEnds->GetPoseTransform(UpperBone).GetRotation(), BodyEnds->GetPoseTransform(LowerBone).GetRotation());
			PosedElbow = Body.InverseTransformPositionNoScale(BodyEnds->GetPoseTransform(Slot == 1 ? FName(TEXT("lowerarm_r")) : FName(TEXT("lowerarm_l"))).GetLocation());
			PosedHand = Body.InverseTransformPositionNoScale(BodyEnds->GetPoseTransform(Slot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"))).GetLocation());
		}
		if (Item && BodyEnds)
		{
			const FName HandBone = Slot == 1 ? FName(TEXT("hand_r")) : FName(TEXT("hand_l"));
			const FTransform HandPosed = BodyEnds->GetPoseTransform(HandBone);
			const FQuat ItemPosed = HandPosed.GetRotation() * (HandAt.GetRotation().Inverse() * Item->GetActorQuat());
			const FVector GripPosed = HandPosed.TransformPositionNoScale(HandAt.InverseTransformPositionNoScale(Item->GetGripWorld()));
			PosedTip = Body.InverseTransformPositionNoScale(GripPosed + ItemPosed.GetForwardVector() * Item->GetWeaponLength());
		}
		// The body's and the view's yaw, and whether the feet are stepping round after the look.
		const ACharacter* Self = Cast<ACharacter>(GetOwner());
		const float ViewYaw = Self ? static_cast<float>(Self->GetControlRotation().Yaw) : 0.f;
		const UAedirCharacterMovementComponent* Steps = Self ? Cast<UAedirCharacterMovementComponent>(Self->GetCharacterMovement()) : nullptr;
		const bool bStepping = Steps && Steps->IsTurningInPlace();
		// How far the body's change of going carries the fists on off their aim, in the body's frame.
		const FVector CarryHere = Body.InverseTransformVectorNoScale(MomentumCarry);
		// The point the fists are placed round (the steadied chest), in the body's frame.
		const FVector FistChestHere = Body.InverseTransformPositionNoScale(FistChestWas);
		// How the hand stands bent on the forearm, read off the bones as they are and as posed: towards the thumb (+) or the
		// little finger, and back (+, the back of the hand towards the forearm) or in towards the palm.
		auto WristBend = [Slot](TFunctionRef<FVector(const TCHAR*)> At) -> FVector2D
		{
			const TCHAR* S = Slot == 1 ? TEXT("_r") : TEXT("_l");
			const FVector HandAtNow = At(*FString::Printf(TEXT("hand%s"), S));
			const FVector Along = (At(*FString::Printf(TEXT("middle_01%s"), S)) - HandAtNow).GetSafeNormal();
			const FVector Thumbward = FVector::VectorPlaneProject(At(*FString::Printf(TEXT("index_01%s"), S)) - At(*FString::Printf(TEXT("pinky_01%s"), S)), Along).GetSafeNormal();
			FVector Back = FVector::CrossProduct(Along, Thumbward);
			if (FVector::DotProduct(At(*FString::Printf(TEXT("thumb_01%s"), S)) - HandAtNow, Back) > 0.0)
			{
				Back = -Back;
			}
			const FVector Forearm = (HandAtNow - At(*FString::Printf(TEXT("lowerarm%s"), S))).GetSafeNormal();
			return FVector2D(-FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Forearm, Thumbward), FVector::DotProduct(Forearm, Along))),
				-FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(Forearm, Back), FVector::DotProduct(Forearm, Along))));
		};
		const FVector2D BendNow = Mesh ? WristBend([Mesh](const TCHAR* Bone) { return Mesh->GetBoneLocation(FName(Bone)); }) : FVector2D::ZeroVector;
		const FVector2D BendPosed = BodyEnds ? WristBend([BodyEnds](const TCHAR* Bone) { return BodyEnds->GetPoseTransform(FName(Bone)).GetLocation(); }) : FVector2D::ZeroVector;
		// The same off the mesh's own reference pose: the hand on the line of the forearm as the model was made.
		FVector2D BendRef = FVector2D::ZeroVector;
		if (Mesh && Mesh->GetSkinnedAsset())
		{
			const FReferenceSkeleton& RefSkeleton = Mesh->GetSkinnedAsset()->GetRefSkeleton();
			BendRef = WristBend([&RefSkeleton](const TCHAR* Bone)
			{
				const int32 BoneIndex = RefSkeleton.FindBoneIndex(FName(Bone));
				return BoneIndex == INDEX_NONE ? FVector::ZeroVector : FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, BoneIndex).GetLocation();
			});
		}
		UE_LOG(LogAedir, Display, TEXT("[WristBend] phase %d slot %d aim %.3f asked up %.1f | now thumbward %.1f back %.1f | posed thumbward %.1f back %.1f | ref thumbward %.1f back %.1f | held %d armed %d | emptyfist %.2f"),
			CVarAedirHandMoveLog.GetValueOnGameThread(), Slot, Aim.X, BladeWristUp[Slot], BendNow.X, BendNow.Y, BendPosed.X, BendPosed.Y, BendRef.X, BendRef.Y, HeldNow(Slot) ? 1 : 0, bArmed[Slot] ? 1 : 0, EmptyHandFist[Slot]);
		UE_LOG(LogAedir, Display, TEXT("[HandMove] phase %d t %.4f dt %.4f slot %d alpha %.2f hand %.2f %.2f %.2f asked %.2f %.2f %.2f wristtwist %.2f onitem %.2f %.2f %.2f onitemstep %.2f itemgap %.2f tip %.2f %.2f %.2f caught %d mouse %.3f %.3f aim %.3f %.3f wristup %.1f elbow %.2f %.2f %.2f elbowasked %.2f %.2f %.2f ends %.2f %s posedtip %.1f %.1f %.1f aimway %.2f %.2f %.2f bladeaim %.2f lean %.2f %.2f %.2f chest %.1f %.1f %.1f waist %.1f trunk %.1f yaw body %.1f view %.1f held %.1f turning %d carry %.1f %.1f %.1f punch %.3f one %.2f fistchest %.2f %.2f %.2f posedelbow %.2f %.2f %.2f posedhand %.2f %.2f %.2f hips %.1f hipsposed %.1f trunkposed %.1f chestturn %.1f chestposed %.1f hipsat %.1f %.1f %.1f elbowturn posed %.1f %.1f %.1f now %.1f %.1f %.1f"),
			CVarAedirHandMoveLog.GetValueOnGameThread(), GetWorld()->GetTimeSeconds(), DeltaTime, Slot, Alpha[Slot], At.X, At.Y, At.Z, Asked.X, Asked.Y, Asked.Z, WristTwist, OnItem.Pitch, OnItem.Yaw, OnItem.Roll, OnItemStep, ItemGap, Tip.X, Tip.Y, Tip.Z, bCaught ? 1 : 0,
			MouseAim.X, MouseAim.Y, Aim.X, Aim.Y, BladeWristUp[Slot], Elbow.X, Elbow.Y, Elbow.Z, ElbowAsked.X, ElbowAsked.Y, ElbowAsked.Z, BodyEnds ? BodyEnds->GetArmEndShare(Slot) : 0.f, BodyEnds ? *BodyEnds->GetArmEndBone(Slot).ToString() : TEXT("-"), PosedTip.X, PosedTip.Y, PosedTip.Z,
			AimWayHere.X, AimWayHere.Y, AimWayHere.Z, BladeAim[Slot], LeanHere.X, LeanHere.Y, LeanHere.Z, ChestHere.X, ChestHere.Y, ChestHere.Z, WaistYaw, TrunkTurn, GetOwner()->GetActorRotation().Yaw, ViewYaw, ViewHoldYaw, bStepping ? 1 : 0, CarryHere.X, CarryHere.Y, CarryHere.Z, Punch, OneTurn, FistChestHere.X, FistChestHere.Y, FistChestHere.Z, PosedElbow.X, PosedElbow.Y, PosedElbow.Z, PosedHand.X, PosedHand.Y, PosedHand.Z, HipsTurn, HipsPosedTurn, TrunkPosedTurn, ChestTurn, ChestPosedTurn, HipsHere.X, HipsHere.Y, HipsHere.Z, ElbowPosed.X, ElbowPosed.Y, ElbowPosed.Z, ElbowNow.X, ElbowNow.Y, ElbowNow.Z);
	}
}

void UAedirFistArms::HoldBladeOn(EAedirHand Hand, float Seconds)
{
	if (bArmed[Index(Hand)])
	{
		BladeBindLeft = FMath::Max(BladeBindLeft, Seconds);
	}
}

void UAedirFistArms::SetGuardHold(bool bHold, float AfterSeconds)
{
	bGuardHoldDown = bHold;
	GuardHoldFor = 0.f;
	GuardHoldAfter = FMath::Max(AfterSeconds, 0.f);
	// Let go, the aim is free again where it is: nothing is moved, so nothing is thrown.
	if (!bHold)
	{
		GuardHoldLimit = 1.f;
	}
}

void UAedirFistArms::SetTwoHand(bool bInTwoHand)
{
	bTwoHand = (bInTwoHand || NeedsBothHands()) && CanTakeBothHands();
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
		bHandUseless[0] = OwnWounds && OwnWounds->HasUselessHand(true);
		bHandUseless[1] = OwnWounds && OwnWounds->HasUselessHand(false);
	}
	FlinchLeft[0] = FMath::Max(FlinchLeft[0] - DeltaTime, 0.f);
	FlinchLeft[1] = FMath::Max(FlinchLeft[1] - DeltaTime, 0.f);
	// In the fight stance (a mouse button held) the hand not in use, holding nothing, is held shut in a fist: a sword in the
	// one hand swung, or one fist up, the other is a fist too (user rule, 2026-12-27). Out of the stance it hangs relaxed as
	// before. A hand with something to do is left to it: taking the weapon in both hands, holding a body, catching the
	// ground going down or getting up, dead or senseless (its reach, a hold on a hurt place and a big thing in both hands
	// open it in the pose). It closes and opens over a moment.
	if (const AActor* Body = GetOwner())
	{
		const UAedirInteractionComponent* Hands = Body->FindComponentByClass<UAedirInteractionComponent>();
		const UAedirBalanceComponent* Footing = Body->FindComponentByClass<UAedirBalanceComponent>();
		const UAedirStatsComponent* Life = Body->FindComponentByClass<UAedirStatsComponent>();
		const bool bBusyBody = (Footing && (Footing->IsRagdoll() || Footing->IsGettingUp() || Footing->IsHoisting()))
			|| (Life && (Life->IsDead() || Life->IsDying() || Life->IsKnockedOut()));
		const float Close = 1.f - FMath::Exp(-DeltaTime / FMath::Max(EmptyHandFistSeconds, 0.01f));
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			const EAedirHand Hand = Slot == 0 ? EAedirHand::Left : EAedirHand::Right;
			const bool bWant = (bHeld[0] || bHeld[1]) && !bHeld[Slot] && !AedirFistsHeldItem(Body, Slot) && !bHandUseless[Slot] && !bBusyBody
				&& GripAlpha <= 0.f && !(Hands && Hands->IsGrabbingBody(Hand));
			// Out near either end with the weapon in the other hand it eases half open, and shuts for the swing.
			float Shut = 1.f;
			if (bArmed[1 - Slot])
			{
				const float OutAt = FMath::SmoothStep(static_cast<float>(EmptyHandFistEndAimMinMax.X), FMath::Max(static_cast<float>(EmptyHandFistEndAimMinMax.Y), static_cast<float>(EmptyHandFistEndAimMinMax.X) + 0.01f), FMath::Abs(static_cast<float>(Aim.X)));
				const float Swung = FMath::SmoothStep(static_cast<float>(EmptyHandFistSwingSpeedMinMax.X), FMath::Max(static_cast<float>(EmptyHandFistSwingSpeedMinMax.Y), static_cast<float>(EmptyHandFistSwingSpeedMinMax.X) + 0.01f), static_cast<float>(AimSpeed.Size()));
				Shut = FMath::Lerp(1.f, FMath::Clamp(EmptyHandFistEndShare, 0.f, 1.f), OutAt * (1.f - Swung));
			}
			EmptyHandFist[Slot] = FMath::Lerp(EmptyHandFist[Slot], bWant ? Shut : 0.f, Close);
		}
	}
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
		// A weapon made for both hands is in both hands' keeping, swung by the right one with the left closed on it below.
		bArmed[Slot] = IsFistWeapon(Item) && (AedirFistsHeldItem(Owner, 1 - Slot) != Item || (Slot == 1 && IsBothHandsWeapon(Item)));
	}
	// A weapon made for both hands is taken in both as soon as it is held.
	if (NeedsBothHands())
	{
		bTwoHand = true;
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
	// Kept in guard, a weapon's aim is held within a smaller field: the limit comes in from where the aim is, and the mouse
	// meets a give that grows to nothing at the edge, so the aim never stands past it and does not leap when it is let go.
	GuardHoldFor = bGuardHoldDown ? GuardHoldFor + DeltaTime : 0.f;
	BladeBindLeft = FMath::Max(BladeBindLeft - DeltaTime, 0.f);
	const bool bGuardKept = bGuardHoldDown && GuardHoldFor >= GuardHoldAfter && (bArmed[0] || bArmed[1]);
	if (bGuardKept)
	{
		const float From = GuardHoldLimit >= 0.999f ? FMath::Max(static_cast<float>(FMath::Max(FMath::Abs(MouseAim.X), FMath::Abs(MouseAim.Y))), GuardHoldFieldShare) : GuardHoldLimit;
		GuardHoldLimit = FMath::FInterpConstantTo(FMath::Min(From, 0.998f), GuardHoldFieldShare, DeltaTime, (1.f - GuardHoldFieldShare) / FMath::Max(GuardHoldEaseSeconds, 0.01f));
	}
	else
	{
		GuardHoldLimit = 1.f;
	}
	const double GuardEdge = GuardHoldLimit;
	const double GuardKnee = GuardHoldLimit < 0.999f ? GuardHoldFieldShare * (1.f - GuardHoldSoftShare) : 1.0;
	// The mouse's move outward past the knee, given way to less the nearer the edge it goes.
	auto GuardGive = [GuardEdge, GuardKnee](double At, double Move)
	{
		if (GuardEdge >= 0.999 || At * Move <= 0.0 || FMath::Abs(At) <= GuardKnee)
		{
			return Move;
		}
		const double Past = FMath::Clamp((FMath::Abs(At) - GuardKnee) / FMath::Max(GuardEdge - GuardKnee, 0.001), 0.0, 1.0);
		return Move * (1.0 - Past) * (1.0 - Past);
	};
	auto GuardKeep = [GuardEdge](double At) { return GuardEdge >= 0.999 ? At : FMath::Clamp(At, -GuardEdge, GuardEdge); };
	if (bSteering && !bDevFrozen)
	{
		const float Before = static_cast<float>(MouseAim.X);
		// One arm alone goes across past the middle only this share of the arc on the other side.
		const double OtherSide = DeadZone + SingleArmAcrossShare * (1.f - DeadZone);
		// A blade alone goes further, so its wrist can turn back in and lay it round behind.
		const double BladeOtherSide = DeadZone + BladeAloneAcrossShare * (1.f - DeadZone);
		const double AcrossMin = HeldNow(1) && !HeldNow(0) ? -(bArmed[1] ? BladeOtherSide : OtherSide) : -1.0;
		const double AcrossMax = HeldNow(0) && !HeldNow(1) ? (bArmed[0] ? BladeOtherSide : OtherSide) : 1.0;
		MouseAim.X = GuardKeep(FMath::Clamp(MouseAim.X + GuardGive(MouseAim.X, MouseNow.X / FMath::Max(MouseFieldAcross, 1.f)), AcrossMin, AcrossMax));
		const FVector2D AimBefore(Before, MouseAim.Y);
		// A polearm in its guard pushed forward fast is thrust along its haft: that push goes into the thrust, not up.
		const float PushSpeed = DeltaTime > KINDA_SMALL_NUMBER ? static_cast<float>(MouseNow.Y) / FMath::Max(MouseFieldUpDown, 1.f) / DeltaTime : 0.f;
		const bool bPoleReady = bArmed[1] && HeldNow(1) && bTwoHand && IsPoleWeapon(AedirFistsHeldItem(Owner, 1)) && CVarAedirPoleGuard.GetValueOnGameThread() != 0
			&& FMath::Abs(MouseAim.X) <= PoleThrustAimBand && FMath::Abs(MouseAim.Y) <= PoleThrustAimBand;
		// Once thrust, the rest of the same push forward goes on into it, its slower ends too, and does not raise the polearm.
		if (bPoleReady && (PushSpeed > PoleThrustSpeedMinMax.X || (PoleThrustWanted > 0.f && PushSpeed > 0.f)))
		{
			const float Push = FMath::Clamp((PushSpeed - static_cast<float>(PoleThrustSpeedMinMax.X)) / FMath::Max(static_cast<float>(PoleThrustSpeedMinMax.Y - PoleThrustSpeedMinMax.X), 0.01f), 0.f, 1.f);
			// A push that starts a new thrust, or reaches further than the one going, is held out again from where it gets to.
			if (Push > PoleThrustWanted)
			{
				PoleThrustWanted = Push;
				PoleThrustHoldLeft = PoleThrustHoldSeconds;
			}
		}
		else
		{
			MouseAim.Y = FMath::Clamp(MouseAim.Y + GuardGive(MouseAim.Y, MouseNow.Y / FMath::Max(MouseFieldUpDown, 1.f)), -1.0, 1.0);
		}
		MouseAim.Y = GuardKeep(MouseAim.Y);
		// On another blade the mouse leads the arms only a little: the blade presses on it with what the arm has, and the
		// rest of the mouse's way is not stored up to throw it past the other once it slips.
		if (BladeBindLeft > 0.f)
		{
			const FVector2D Lead = MouseAim - FVector2D(Aim);
			const double Most = BladeBindAimLeadShare;
			if (Lead.SizeSquared() > Most * Most)
			{
				MouseAim = FVector2D(Aim) + Lead.GetSafeNormal() * Most;
			}
		}
		const float After = static_cast<float>(MouseAim.X);
		// A blade or a fist moved quickly, any way, takes breath: a blade more.
		const float Travel = static_cast<float>(FVector2D::Distance(AimBefore, MouseAim));
		MouseFieldSpeedRaw = Travel / DeltaTime;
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
			// With the blade's own spring the weight counts as far out as it is carried round, the arm's reach and the length
			// together; without, by its mass alone.
			const float Lever = BladeSpringArmReachCm + FMath::Max(Blade->GetWeaponLength(), 10.f) * BladeSpringTurnShare;
			const float RefLever = BladeSpringArmReachCm + BladeSpringRefLengthCm * BladeSpringTurnShare;
			const float Heavier = IsBladeSpringOn() ? FMath::Sqrt(BladeAimRefKg * RefLever * RefLever / (FMath::Max(Blade->Weight, 0.1f) * Lever * Lever)) : FMath::Sqrt(BladeAimRefKg / FMath::Max(Blade->Weight, 0.1f));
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
			// Going away from where it is wanted (run on past it), the damping rises to settle it there.
			// Pressed on something fixed, the arms go only a little on into it however far the mouse runs ahead (HoldPress).
			const FVector2D ToGo = PressKeep(MouseAim) - Aim;
			const double Along = ToGo.Size() * AimSpeed.Size() > KINDA_SMALL_NUMBER ? FVector2D::DotProduct(ToGo, AimSpeed) / (ToGo.Size() * AimSpeed.Size()) : 1.0;
			const float Settle = FMath::Lerp(Damping, FMath::Max(Damping, ArmSettleDamping), static_cast<float>(FMath::Clamp(-Along, 0.0, 1.0)));
			FVector2D Accel = ToGo * (W * W) - AimSpeed * (2.f * Settle * W);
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
			if (BladePress > 0.f)
			{
				const FVector2D Kept = PressKeep(Aim);
				if (!Kept.Equals(Aim, 1.e-6))
				{
					Aim = Kept;
					AimSpeed -= BladePressWay * FMath::Max(FVector2D::DotProduct(AimSpeed, BladePressWay), 0.0);
				}
			}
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
		MouseFieldSpeedRaw = 0.f;
		OneTurn = FMath::FInterpConstantTo(OneTurn, 0.f, DeltaTime, BladeOneTurnFadeRate);
		MouseCarry = FVector2D::ZeroVector;
		MouseAim = Aim;
		AimSpeed = FVector2D::ZeroVector;
	}
	UpdateBladeOnFixed(DeltaTime);
	{
		const int32 PressSlot = HeldNow(1) && bArmed[1] ? 1 : HeldNow(0) && bArmed[0] ? 0 : -1;
		HoldPress(PressSlot, PressSlot >= 0 ? AedirFistsHeldItem(Owner, PressSlot) : nullptr, DeltaTime);
	}
	UpdateBladeSpring(DeltaTime);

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
	// A polearm's thrust goes out as far as it was pushed, is held there a moment and drawn back; let go, or the polearm gone
	// from the guard, it comes back at once.
	if (!(bSteering && bArmed[1] && HeldNow(1) && bTwoHand && IsPoleWeapon(AedirFistsHeldItem(Owner, 1))))
	{
		PoleThrustWanted = 0.f;
	}
	else if (PoleThrustWanted > 0.f && (PoleThrust >= PoleThrustWanted - 0.02f || bPoleThrustStalled))
	{
		PoleThrustHoldLeft -= DeltaTime;
		if (PoleThrustHoldLeft <= 0.f)
		{
			PoleThrustWanted = 0.f;
		}
	}
	if (!bDevFrozen)
	{
		const float Before = PoleThrust;
		float Next = FMath::FInterpConstantTo(PoleThrust, PoleThrustWanted, DeltaTime, PoleThrustWanted > PoleThrust ? PoleThrustOutRate : PoleThrustBackRate);
		const UAedirStatsComponent* Stats = Owner->FindComponentByClass<UAedirStatsComponent>();
		if (Next > Before && Stats && BladeSwingStaminaCost > 0.f)
		{
			Next = FMath::Min(Next, Before + Stats->GetStamina() / BladeSwingStaminaCost);
			SpendStamina((Next - Before) * BladeSwingStaminaCost);
		}
		bPoleThrustStalled = PoleThrustWanted > Before + 0.02f && Next <= Before + KINDA_SMALL_NUMBER;
		PoleThrust = Next;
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
	LogHandMove(DeltaTime);
	LogBladeMeet(DeltaTime);
	const FVector LiveShoulderL = Mesh ? Mesh->GetBoneLocation(TEXT("upperarm_l")) : Owner->GetActorLocation() - Right * 18.f + Up * 45.f;
	const FVector LiveShoulderR = Mesh ? Mesh->GetBoneLocation(TEXT("upperarm_r")) : Owner->GetActorLocation() + Right * 18.f + Up * 45.f;
	const FVector Chest = (LiveShoulderL + LiveShoulderR) * 0.5;
	// The chest the fists are placed about: the real one's slow drift plus the pose's own chest moving on from its slow drift.
	FVector FistChest = Chest;
	{
		const FTransform Body = Owner->GetActorTransform();
		const UAedirBodyControlComponent* PoseOf = Owner->FindComponentByClass<UAedirBodyControlComponent>();
		const FVector LiveHere = Body.InverseTransformPosition(Chest);
		const FVector PosedHere = PoseOf ? Body.InverseTransformPosition((PoseOf->GetPoseLocation(TEXT("upperarm_l")) + PoseOf->GetPoseLocation(TEXT("upperarm_r"))) * 0.5) : LiveHere;
		if (!bChestSlowKnown)
		{
			ChestLiveSlow = LiveHere;
			ChestPosedSlow = PosedHere;
			bChestSlowKnown = true;
		}
		const double Follow = 1.0 - FMath::Exp(-UE_TWO_PI * FMath::Max(ArmChestSteadyHz, 0.1f) * DeltaTime);
		ChestLiveSlow += (LiveHere - ChestLiveSlow) * Follow;
		ChestPosedSlow += (PosedHere - ChestPosedSlow) * Follow;
		const FVector Steady = ChestLiveSlow + (PosedHere - ChestPosedSlow);
		FistChest = Body.TransformPosition(FMath::Lerp(LiveHere, Steady, static_cast<double>(FMath::Clamp(ArmChestSteadyShare, 0.f, 1.f))));
	}
	FistChestWas = FistChest;
	// Where the pose has the arms, about that same steadied chest: how far each hand may go is worked from this, never from
	// where the muscles have the arms now. Worked from the real hands and shoulders, every shake of theirs came back as a new
	// place to go to, and in both hands, drawn to the right, the two shook each other.
	const UAedirBodyControlComponent* PosedArms = CVarAedirArmLiveTargets.GetValueOnGameThread() == 0 && ArmChestSteadyShare > 0.f ? Owner->FindComponentByClass<UAedirBodyControlComponent>() : nullptr;
	const FVector PosedChest = PosedArms ? (PosedArms->GetPoseLocation(TEXT("upperarm_l")) + PosedArms->GetPoseLocation(TEXT("upperarm_r"))) * 0.5 : FVector::ZeroVector;
	const auto ArmBoneAt = [&](const TCHAR* Bone) { return PosedArms ? FistChest + (PosedArms->GetPoseLocation(Bone) - PosedChest) : Mesh->GetBoneLocation(Bone); };
	const FVector ShoulderL = PosedArms ? ArmBoneAt(TEXT("upperarm_l")) : LiveShoulderL;
	const FVector ShoulderR = PosedArms ? ArmBoneAt(TEXT("upperarm_r")) : LiveShoulderR;
	// The body's turn this frame while its feet step round after the look, held off the fists, and let go of again slowly.
	// Other turns, which follow the view, still carry the fists with them.
	{
		const float BodyYawNow = static_cast<float>(Owner->GetActorRotation().Yaw);
		const UAedirCharacterMovementComponent* Moving = Cast<UAedirCharacterMovementComponent>(Owner->GetCharacterMovement());
		if (bViewHoldKnown && Moving && Moving->IsTurningInPlace())
		{
			ViewHoldYaw -= FMath::FindDeltaAngleDegrees(ViewHoldBodyYawWas, BodyYawNow) * FMath::Clamp(FistViewHoldShare, 0.f, 1.f);
		}
		ViewHoldBodyYawWas = BodyYawNow;
		bViewHoldKnown = true;
		ViewHoldYaw *= FMath::Exp(-UE_TWO_PI * FMath::Max(FistViewHoldLetGoHz, 0.f) * DeltaTime);
		ViewHoldYaw = FMath::Clamp(ViewHoldYaw, -FistViewHoldMostDegrees, FistViewHoldMostDegrees);
	}
	const FQuat ViewHold(FVector::UpVector, FMath::DegreesToRadians(ViewHoldYaw));
	// The body's change of going pushes the fists the other way, held to their aim by a spring of FistMomentumLagSeconds.
	{
		const FVector BodyGoing = Owner->GetVelocity();
		const FVector BodyChange = bMomentumKnown && DeltaTime > KINDA_SMALL_NUMBER ? (BodyGoing - MomentumBodyWas) / DeltaTime : FVector::ZeroVector;
		MomentumBodyWas = BodyGoing;
		bMomentumKnown = true;
		const float W = 1.f / FMath::Max(FistMomentumLagSeconds, 0.02f);
		// Stepped in parts no longer than a fifth of the spring's time, so a long frame does not throw it.
		const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaTime * W * 5.f), 1, 64);
		const float Step = DeltaTime / Steps;
		for (int32 Part = 0; Part < Steps; ++Part)
		{
			MomentumCarryRate += (-BodyChange * FistMomentumShare - MomentumCarry * (W * W) - MomentumCarryRate * (2.f * FistMomentumDamping * W)) * Step;
			MomentumCarry += MomentumCarryRate * Step;
		}
		const float Most = FistMomentumMostCm * static_cast<float>(Owner->GetActorScale3D().Z);
		if (MomentumCarry.Size() > Most)
		{
			MomentumCarry = MomentumCarry.GetSafeNormal() * Most;
			MomentumCarryRate = FVector::VectorPlaneProject(MomentumCarryRate, MomentumCarry.GetSafeNormal());
		}
	}
	// The trunk as it stands turned, the shoulders' line seen from above: how far round a hand, an elbow or a point may go is
	// measured from it, as a shoulder sits on the trunk, so the trunk turned to a side gives the arm the range it adds.
	FVector TrunkRight = Right;
	{
		const FVector Line(ShoulderR.X - ShoulderL.X, ShoulderR.Y - ShoulderL.Y, 0.0);
		if (Mesh && Line.Size() > 5.0 && ArmRangeTrunkShare > 0.f)
		{
			TrunkRight = FMath::Lerp(Right, Line.GetSafeNormal(), FMath::Clamp(ArmRangeTrunkShare, 0.f, 1.f)).GetSafeNormal();
		}
	}
	const FVector TrunkForward = FVector::CrossProduct(TrunkRight, Up).GetSafeNormal();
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
	// A blade's thrust out through a cut goes after the punch on a spring (BladePunchEaseHz), so it starts and stops
	// smoothly: the punch itself goes out and back at even rates, which would jolt the blade at each end.
	if (BladePunchEaseHz > 0.f)
	{
		const float EaseW = UE_TWO_PI * BladePunchEaseHz;
		const int32 EaseSteps = FMath::Clamp(FMath::CeilToInt(DeltaTime * EaseW / 0.25f), 1, 32);
		const float EaseStep = DeltaTime / EaseSteps;
		for (int32 Index = 0; Index < EaseSteps; ++Index)
		{
			BladePunchEasedRate += ((Punch - BladePunchEased) * EaseW * EaseW - BladePunchEasedRate * 2.f * EaseW) * EaseStep;
			BladePunchEased += BladePunchEasedRate * EaseStep;
		}
	}
	else
	{
		BladePunchEased = Punch;
		BladePunchEasedRate = 0.f;
	}
	float Raised = 0.f;
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const float Side = Slot == 1 ? 1.f : -1.f;
		Alpha[Slot] = FMath::FInterpConstantTo(Alpha[Slot], HeldNow(Slot) ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(RaiseSeconds, KINDA_SMALL_NUMBER));
		// In both hands the left one stays on the grip, whether the blade is up or not, until it is let go.
		if (Slot == 0)
		{
			GripAlpha = bTwoHandPaused || (CVarAedirLostArmGuard.GetValueOnGameThread() != 0 && (bHandUseless[0] || bHandUseless[1])) ? 0.f : FMath::FInterpConstantTo(GripAlpha, bTwoHand && !bOffHandOut && FlinchLeft[0] <= 0.f ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(RaiseSeconds, KINDA_SMALL_NUMBER));
		}
		Raised = FMath::Max(Raised, Alpha[Slot]);
		// With both arms up, only the arm on the side the mouse is drawn to goes round the arc and only the arm that came in
		// punches; the other keeps its guard. One arm alone goes all the way round.
		// With a weapon in each hand both go to the side the mouse is drawn to: the one on that side all the way, the other as
		// far across after it as it comes without the two arms or blades meeting (DualCrossShare).
		const bool bDualCross = bBoth && bArmed[0] && bArmed[1] && AimSide != 0.f && AimSide != Side && DualCrossShare > 0.f && CVarAedirDualFollow.GetValueOnGameThread() != 0;
		const bool bFollows = !bBoth || AimSide == Side || bDualCross;
		const bool bBlade = bArmed[Slot];
		const float WayShare = bDualCross ? FMath::Clamp(DualCrossShare, 0.f, 1.f) : 1.f;
		// Over to the other side a blade goes round a shorter way.
		const float ArmTheta = bFollows ? Theta * WayShare * (bBlade && Theta * Side < 0.f ? BladeCrossArcShare : 1.f) : 0.f;
		const float ArmPunch = (!bBoth || Slot == PunchSlot) ? (bBlade ? BladePunchEased : Punch) : 0.f;
		const float Raise = FMath::Max(UpDown, 0.f);
		// The arc: in at the sides, out at the middle as far as the punch carries it.
		const float SinT = FMath::Sin(ArmTheta);
		const float CosT = FMath::Cos(ArmTheta);
		// How far round to the side, for a blade rounded off through the middle (BladeMiddleRoundWidth): it passes the middle
		// from one side to the other without a corner in its reach, height or tip.
		const float RoundW = bBlade ? FMath::Max(BladeMiddleRoundWidth, 0.f) : 0.f;
		const float SideAbs = FMath::Abs(SinT) < RoundW ? 2.f * SinT * SinT / RoundW - FMath::Abs(SinT * SinT * SinT) / (RoundW * RoundW) : FMath::Abs(SinT);
		// A blade is held further out, and reaches up further over the head.
		// In both hands, drawn to its own side, it stays nearer the chest, where the second arm reaches it.
		const float FistLower = bBlade ? 0.f : FMath::Max(-UpDown, 0.f);
		const float FistRaise = bBlade ? 0.f : Raise;
		// Lowered, a fist's far points at the sides come in nearer the body (FallingSideInShare), so it comes down from there.
		const float OwnSideRadius = FMath::Lerp(bBlade ? BladeSideRadiusCm : SideRadiusCm, TwoHandSideRadiusCm, Slot == 1 && bBlade ? GripAlpha : 0.f) * (1.f - FistLower * FallingSideInShare);
		const float Radius = FMath::Lerp(bBlade ? BladeGuardForwardCm : GuardForwardCm, bBlade && Theta * Side < 0.f ? BladeCrossRadiusCm : OwnSideRadius, SideAbs) + ArmPunch * PunchReachCm * (bBlade && Slot == 1 ? FMath::Lerp(1.f, TwoHandPunchReachShare, GripAlpha) : 1.f) * CosT * CosT + (bBlade ? Raise * BladeUpReachCm + ArmPunch * BladeLookUpPunchCm * FMath::Clamp(ViewPitch / FMath::Max(BladeLookUpFullDegrees, 1.f), 0.f, 1.f) + FMath::Max(-UpDown, 0.f) * BladeDownReachCm : FMath::Max(-UpDown, 0.f) * FistDownReachCm);
		const FVector Out = Forward * CosT + Right * SinT;
		const FVector Along = -Forward * SinT + Right * CosT;
		// Round towards the side the height of the middle falls away and turns the other way, so a raised fist comes down
		// across and a lowered one up.
		// A blade goes on up round over the head and back.
		// and further down, to strike low.
		const float ArmUp = bBlade ? FMath::DegreesToRadians(UpDown > 0.f ? UpDown * BladeArcUpDegrees : UpDown * BladeArcDownDegrees) : Phi;
		// A blade keeps some of it the same way at the side, so the sweep is tipped up or down with the mouse.
		const float ArmPhi = ArmUp * (bBlade ? FMath::Lerp(1.f, BladeArcSideKeep, SideAbs) : 1.f - (1.f + ArcSideReverse) * FMath::Abs(SinT));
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
		const float Height = GuardHeightCm - (bBlade ? (BladeGuardDropCm * (1.f - SideAbs) + BladeHoldLowerCm) * (1.f - Raise) : 0.f) - (bDualCross ? DualCrossLowerCm * FMath::Min(FMath::Abs(Across), 1.f) * (1.f - Raise) : 0.f);
		// In both hands, drawn round to its own side, the hands come down towards the belt as the body coils into the wind-up.
		const float TwoHandSideDrop = bBlade && Theta * Side > 0.f ? TwoHandSideDropCm * GripAlpha * SideAbs * (1.f - Raise) : 0.f;
		// Lowered, round at the sides the fist is drawn further back too (FallingSideBackCm), so it is brought down from above
		// and behind rather than swept across from up high.
		// A blade raised over the head in one hand is brought in towards the head's middle line (BladeOverheadInCm), so it
		// stands over the head and not off beside it.
		const float OverheadIn = bBlade ? Raise * FMath::Cos(ArmTheta) * BladeOverheadInCm * (1.f - GripAlpha) : 0.f;
		// Drawn round to its own side, the shoulder opens the arm on out and back behind its line for the wind-up, rather than
		// the waist wringing round further.
		const float ShoulderOpen = bBlade && Theta * Side > 0.f ? SideAbs * SideAbs * (1.f - Raise) : 0.f;
		const FVector ShoulderBack = (-Forward * FMath::Lerp(BladeSideShoulderBackCm, BladeTwoHandSideShoulderBackCm, Slot == 1 ? GripAlpha : 0.f)
			+ Right * (Side * FMath::Lerp(BladeSideShoulderOutCm, BladeTwoHandSideShoulderOutCm, Slot == 1 ? GripAlpha : 0.f))) * ShoulderOpen;
		const FVector FistFromChest = Tip(Out * Radius + Along * (Side * (GuardGapCm * 0.5f - OverheadIn)) + Up * (Height - TwoHandSideDrop)) - Forward * (FMath::Abs(SinT) * FistLower * FallingSideBackCm) + ShoulderBack
			- Forward * (bBlade && Slot == 1 && Theta * Side < 0.f ? BladeTwoHandCrossBackCm * GripAlpha * SideAbs * SideAbs * (1.f - Raise) : 0.f);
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
		if ((!bBoth || bDualCross) && AimSide != 0.f && AimSide != Side)
		{
			const FVector ElbowWay = FMath::Lerp(BladeCrossElbowWay.GetSafeNormal(), BladeTwoHandCrossElbowWay.GetSafeNormal(), Slot == 1 ? GripAlpha : 0.f);
			const FVector CrossPole = bBlade ? (Forward * ElbowWay.X + Right * (Side * ElbowWay.Y) + Up * ElbowWay.Z).GetSafeNormal() : (Right * Side + Up * 0.25f).GetSafeNormal();
			// Cut over in one turn the elbow is left where the guard had it and goes out as the cut is let go of, so the arm is
			// not wrung round about its own line at the end of a fast swing.
			const float CrossShare = bBlade ? BladeCrossElbowShare * (1.f - OneTurn) : CrossElbowOut;
			// Rounded off where it has gone all the way out, so the elbow does not stop short there.
			const float CrossOut = FMath::Clamp(FMath::Abs(SinT) / FMath::Max(FMath::Sin(FMath::DegreesToRadians(SingleArmAcrossShare * ArcDegrees * 0.5f)), 0.01f), 0.f, 1.f);
			PoleLevel = FMath::Lerp(PoleLevel, CrossPole, CrossShare * FMath::Lerp(CrossOut, FMath::SmoothStep(0.f, 1.f, CrossOut), bBlade ? FMath::Clamp(BladeStepRoundShare, 0.f, 1.f) : 0.f)).GetSafeNormal();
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
		FistWorld[Slot] = FistChest + ViewHold.RotateVector(Look(FistFromChest) * BodyScale) + MomentumCarry;
		// Thrust out in both hands, the blade goes out and a little down, so the arms reach on below the shoulders and the
		// elbows are not drawn up with them.
		if (bBlade)
		{
			FistWorld[Slot] -= Up * (ArmPunch * TwoHandPunchDropCm * BodyScale * (Slot == 1 ? GripAlpha : 0.f));
		}
		FVector Pole = ViewHold.RotateVector(Look(Tip(PoleLevel)));
		// How far a slow draw in both hands to this hand's own side keeps its point on the foe (bBladeTwoHandSideOnFoe).
		const float OutNow = FMath::Min(FMath::Abs(Across), 1.f);
		const float SlowOnFoe = bBlade && Slot == 1 && bBladeTwoHandSideOnFoe && bFollows && AimSide == Side && CVarAedirFlatCut.GetValueOnGameThread() != 0
			? GripAlpha * (1.f - OneTurn) * (1.f - Raise) * (1.f - FMath::Max(-UpDown, 0.f)) * FMath::SmoothStep(0.f, 0.12f, OutNow * WayShare)
				* (BladeTwoHandSideOnFoeAims.Y >= 1.0 ? 1.f : 1.f - FMath::SmoothStep(FMath::Clamp(static_cast<float>(BladeTwoHandSideOnFoeAims.Y), 0.f, 0.99f), 1.f, OutNow * WayShare)) : 0.f;
		// The elbow out of the blade's way in both hands (bBladeTwoHandClearElbow).
		if (bBlade && Slot == 1 && bBladeTwoHandClearElbow && bFollows)
		{
			const float From = static_cast<float>(BladeTwoHandClearElbowAims.X);
			const float Clear = GripAlpha * (1.f - Raise) * FMath::Clamp(BladeTwoHandClearElbowShare, 0.f, 1.f)
				* FMath::Max(OneTurn, bBladeTwoHandSideOnFoe && AimSide == Side ? FMath::SmoothStep(0.f, 0.3f, OutNow) : 0.f)
				* (1.f - FMath::SmoothStep(From, FMath::Max(static_cast<float>(BladeTwoHandClearElbowAims.Y), From + 0.01f), OutNow));
			const FVector ClearWay = (TrunkForward * BladeTwoHandClearElbowWay.X + TrunkRight * (Side * BladeTwoHandClearElbowWay.Y) + Up * BladeTwoHandClearElbowWay.Z).GetSafeNormal();
			Pole = FMath::Lerp(Pole.GetSafeNormal(), ClearWay, Clear).GetSafeNormal();
		}
		// Raised over the head a blade's elbow goes out to the side, as a shoulder can turn it there.
		if (bBlade && Raise > 0.f)
		{
			const FVector Overhead = (Forward * BladeOverheadElbowWay.X + Right * (Side * BladeOverheadElbowWay.Y) + Up * BladeOverheadElbowWay.Z).GetSafeNormal();
			Pole = FMath::Lerp(Pole, Overhead, FMath::SmoothStep(0.f, 1.f, Raise) * BladeOverheadElbowShare).GetSafeNormal();
		}
		// Out at its own side the fist turns over, palm down; brought across or in the guard it stays upright. A blade's wrist
		// turns out the other way there, and the nearer the middle, the more its point is brought round ahead.
		FistTurn[Slot] = (bFollows && AimSide == Side ? FMath::Abs(SinT) : 0.f) * SideFistTurnDegrees * Side;
		// A blade drawn either way: first in, the point kept on the other, then on its own side back out past where it
		// started, across on to a little in.
		// In both hands the second step comes later.
		const bool bOwnSide = AimSide == Side;
		const float Split = FMath::Clamp(FMath::Lerp(bOwnSide ? BladeSideTurnSplit : BladeCrossTurnSplit, bOwnSide ? BladeTwoHandSideTurnSplit : BladeTwoHandTurnSplit, bBlade ? GripAlpha : 0.f), 0.01f, 0.99f);
		const float Share = bFollows && AimSide != 0.f ? FMath::Min(FMath::Abs(Across), 1.f) * WayShare : 0.f;
		if (bBlade)
		{
			// Past the middle of the way to its own side the turn in is left quickly, so the point swings out from the head.
			const float Past = (Share - Split) / (1.f - Split);
			const float OneHandOut = bOwnSide ? 1.f - FMath::Pow(1.f - FMath::Clamp(Past, 0.f, 1.f), FMath::Max(BladeSideOutEase, 1.f)) : Past;
			// In both hands it leaves the first turn slowly and comes slowly into the second.
			// Rounded off, the quick leaving starts from rest at the split, with no corner there.
			const float Round = FMath::Clamp(BladeStepRoundShare, 0.f, 1.f);
			const float OneHandRound = FMath::Lerp(OneHandOut, FMath::SmoothStep(0.f, 1.f, FMath::Clamp(OneHandOut, 0.f, 1.f)), bOwnSide ? Round : 0.f);
			const float OutShare = FMath::Lerp(OneHandRound, FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Past, 0.f, 1.f)), bBladeTwoHandEasedTurn ? GripAlpha : 0.f);
			// The first step eased in and out too: from rest in the middle, and to rest at the split.
			const float InShare = FMath::Lerp(Share / Split, FMath::SmoothStep(0.f, 1.f, FMath::Min(Share / Split, 1.f)), Round);
			const float SideOut = FMath::Lerp(BladeSideOutDegrees, BladeTwoHandSideOutDegrees, GripAlpha);
			const float CrossEnd = FMath::Lerp(BladeCrossTurnDegrees, BladeTwoHandCrossTurnDegrees, GripAlpha);
			const float SideIn = FMath::Lerp(BladeSideInDegrees, BladeTwoHandSideInDegrees, GripAlpha);
			const float TwoTurns = Share <= Split
				? FMath::Lerp(0.f, bOwnSide ? SideIn : BladeCrossInDegrees, InShare)
				: FMath::Lerp(bOwnSide ? SideIn : BladeCrossInDegrees, bOwnSide ? -SideOut : CrossEnd, OutShare);
			// Fast, the wrist goes the one way all along, the edge leading.
			const float OneWay = FMath::Lerp(0.f, bOwnSide ? -SideOut : CrossEnd, Share);
			FistTurn[Slot] = FMath::Lerp(TwoTurns, OneWay, FMath::Max(OneTurn, SlowOnFoe)) * Side;
		}
		// Either way it keeps looking ahead while the wrist turns in, and lets go of that from there on. Raised or lowered the
		// hand is not turned about the forearm: only the wrist bends, so a blow comes straight down. Cut in one turn, it lets
		// go of looking ahead all along the way.
		// Let go of from rest and come to rest at the end, as the turns are rounded off (BladeStepRoundShare).
		const float AheadGone = FMath::Clamp((Share - Split) / (1.f - Split), 0.f, 1.f);
		const float Ahead = FMath::Lerp(1.f - FMath::Lerp(AheadGone, FMath::SmoothStep(0.f, 1.f, AheadGone), FMath::Clamp(BladeStepRoundShare, 0.f, 1.f)), 1.f - Share, OneTurn);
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
		// In one hand rounded off at the split too (BladeStepRoundShare).
		const float SideStepped = FMath::Lerp(SideLinear, FMath::SmoothStep(0.f, 1.f, SideLinear), bBlade ? FMath::Max(bBladeTwoHandEasedTurn ? GripAlpha : 0.f, FMath::Clamp(BladeStepRoundShare, 0.f, 1.f)) : 0.f);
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
			const float Bump = Share <= Peak ? FMath::SmoothStep(0.f, 1.f, Share / Peak) : 1.f - FMath::SmoothStep(Peak, FMath::Max(BladeCrossWristUpEnd, Peak + 0.01f), Share);
			BladeWristUp[Slot] += CrossSlow * (1.f - Raise) * Bump * FMath::Lerp(BladeAloneCrossWristUpDegrees, BladeTwoHandCrossWristUpDegrees, GripAlpha);
			// Going on round past the head on the other side it bends down, most at the peak, and back by the end.
			const FVector Down = BladeCrossWristDownStartPeakEnd;
			const float DownPeak = FMath::Clamp(static_cast<float>(Down.Y), static_cast<float>(Down.X) + 0.01f, static_cast<float>(Down.Z) - 0.01f);
			const float DownBump = Share <= DownPeak ? FMath::SmoothStep(static_cast<float>(Down.X), DownPeak, Share) : 1.f - FMath::SmoothStep(DownPeak, static_cast<float>(Down.Z), Share);
			BladeWristUp[Slot] -= CrossSlow * (1.f - Raise) * DownBump * BladeCrossWristDownDegrees;
			BladeWristUp[Slot] += CrossSlow * (1.f - Raise) * FMath::SmoothStep(DownPeak, static_cast<float>(Down.Z), Share) * FMath::Lerp(BladeCrossEndWristUpDegrees, BladeTwoHandCrossEndWristUpDegrees, bBlade ? GripAlpha : 0.f);
		}
		// In one hand out at the very end either way, and in both at the other side's, back to the wrist as in guard; still
		// lifted off the ground if it meets it.
		if (bBlade)
		{
			const float Neutral = GetEndWristNeutralShare(static_cast<float>(Aim.X), BladeOneHandEndWristNeutralAimMinMax) * (bOwnSide ? 1.f - GripAlpha : 1.f);
			BladeWristUp[Slot] = BladeGroundLift[Slot] + (BladeWristUp[Slot] - BladeGroundLift[Slot]) * (1.f - Neutral);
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
				BladeTrim[Slot] = FMath::Clamp(BladeTrim[Slot] - FMath::Clamp(Aside, -30.f, 30.f) * (1.f - FMath::Exp(-DeltaTime * BladeTrimRate)), -BladeTrimMaxDegrees, BladeTrimMaxDegrees);
				const float High = static_cast<float>(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(Seen->GetActorForwardVector(), Up), -1.0, 1.0)) - FMath::Asin(FMath::Clamp(FVector::DotProduct(Look((Forward + Up * BladeGuardUpShare).GetSafeNormal()), Up), -1.0, 1.0))));
				BladeTrimUp[Slot] = FMath::Clamp(BladeTrimUp[Slot] - FMath::Clamp(High, -30.f, 30.f) * (1.f - FMath::Exp(-DeltaTime * BladeTrimRate)), -BladeTrimMaxDegrees, BladeTrimMaxDegrees);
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
		// Drawn slowly across in both hands, the forearm keeps the point on the foe the same way (BladeTwoHandCrossOnFoeAims).
		const FVector OnFoe = BladeTwoHandCrossOnFoeAims;
		BladeFlat[Slot] = bBlade && Slot == 1 && bFollows && !bOwnSide && AimSide != 0.f && CVarAedirFlatCut.GetValueOnGameThread() != 0
			? GripAlpha * (1.f - OneTurn) * (1.f - Raise) * (1.f - Lower) * FMath::SmoothStep(0.f, FMath::Max(static_cast<float>(OnFoe.X), 0.01f), Share)
				* (1.f - FMath::SmoothStep(static_cast<float>(OnFoe.Y), FMath::Max(static_cast<float>(OnFoe.Z), static_cast<float>(OnFoe.Y) + 0.01f), Share)) : 0.f;
		if (SlowOnFoe > 0.f)
		{
			const float From = FMath::Clamp(static_cast<float>(BladeTwoHandSideOnFoeAims.X), 0.f, 0.95f);
			const float Out01 = FMath::SmoothStep(From, 1.f, Share);
			const float RoundTo = FMath::DegreesToRadians(BladeTwoHandSideOnFoeRoundDegrees * Out01);
			const float TipTo = FMath::DegreesToRadians(FMath::Lerp(static_cast<float>(BladeTwoHandSideOnFoeUpDegrees.X), static_cast<float>(BladeTwoHandSideOnFoeUpDegrees.Y), Out01));
			const FVector SlowWay = Look(((Forward * FMath::Cos(RoundTo) + Right * (Side * FMath::Sin(RoundTo))) * FMath::Cos(TipTo) + Up * FMath::Sin(TipTo)).GetSafeNormal());
			const FVector Before = BladeAimWay[Slot].GetSafeNormal();
			BladeAimWay[Slot] = Before.IsNearlyZero() ? SlowWay : FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Before, SlowWay), SlowOnFoe).RotateVector(Before).GetSafeNormal();
			BladeAim[Slot] = FMath::Lerp(BladeAim[Slot], 1.f, SlowOnFoe);
			BladeWristUp[Slot] *= 1.f - SlowOnFoe;
			BladeFlat[Slot] = FMath::Max(BladeFlat[Slot], SlowOnFoe);
		}
		if (bBlade && bFollows && AimSide != 0.f)
		{
			const float Flat = OneTurn * FMath::Clamp(BladeFlatCutShare, 0.f, 1.f) * (1.f - Raise) * (1.f - Lower);
			if (Flat > 0.f)
			{
				const float Round = FMath::DegreesToRadians(Share * BladeFlatCutRoundDegrees);
				float TipUp = FMath::Lerp(static_cast<float>(BladeFlatCutUpStartEnd.X), static_cast<float>(BladeFlatCutUpStartEnd.Y), Share);
				if (CVarAedirFlatCut.GetValueOnGameThread() != 0)
				{
					const FVector2D PointUp = FMath::Lerp(BladeFlatCutPointUpMiddleEndCm, BladeTwoHandFlatCutPointUpMiddleEndCm, Slot == 1 ? static_cast<double>(GripAlpha) : 0.0);
					// As much as brings the point to the height it has at the ends, from where the hand is now.
					const AAedirItemActor* Cutting = AedirFistsHeldItem(Owner, Slot);
					const float Length = Cutting ? FMath::Max(Cutting->GetWeaponLength(), 20.f) : 80.f;
					const float Rise = FMath::Lerp(static_cast<float>(PointUp.X), static_cast<float>(PointUp.Y), FMath::SmoothStep(0.f, 1.f, Share)) * BodyScale - static_cast<float>(FVector::DotProduct(FistWorld[Slot] - Chest, Up));
					const float Most = FMath::Sin(FMath::DegreesToRadians(FMath::Clamp(BladeFlatCutTipMostDegrees, 0.f, 80.f)));
					TipUp = FMath::Tan(FMath::Asin(FMath::Clamp(Rise / Length, -Most, Most)));
					BladeFlat[Slot] = FMath::Max(BladeFlat[Slot], Flat);
				}
				const FVector FlatWay = Look((Forward * FMath::Cos(Round) + Right * (AimSide * FMath::Sin(Round)) + Up * TipUp).GetSafeNormal());
				// Turned over from the one way to the other, not drawn straight across: the two can be far apart (round behind
				// against ahead), and a straight blend between them falls through nothing half way and flips the point over.
				const FVector From = BladeAimWay[Slot].GetSafeNormal();
				BladeAimWay[Slot] = From.IsNearlyZero() ? FlatWay : FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(From, FlatWay), Flat).RotateVector(From).GetSafeNormal();
				BladeAim[Slot] = FMath::Lerp(BladeAim[Slot], 1.f, Flat);
				BladeWristUp[Slot] *= 1.f - Flat * BladeFlatCutWristShare;
			}
		}
		// The point kept short of going round behind the back on its own side.
		if (bBlade)
		{
			const FVector Way = BladeAimWay[Slot];
			const double WayAhead = FVector::DotProduct(Way, TrunkForward);
			const double WayOut = FVector::DotProduct(Way, TrunkRight) * Side;
			const double WayFlat = FMath::Sqrt(WayAhead * WayAhead + WayOut * WayOut);
			const float Around = FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(WayOut, WayAhead)));
			if (WayFlat > 0.05 && Around > 0.f)
			{
				const float Kept = FMath::DegreesToRadians(AedirSoftMost(Around, static_cast<float>(BladePointAroundDegreesMinMax.X), static_cast<float>(BladePointAroundDegreesMinMax.Y)));
				BladeAimWay[Slot] = (Up * FVector::DotProduct(Way, Up) + (TrunkForward * FMath::Cos(Kept) + TrunkRight * (Side * FMath::Sin(Kept))) * WayFlat).GetSafeNormal();
			}
		}
		ElbowWorld[Slot] = (Shoulder + FistWorld[Slot]) * 0.5 + Pole * (40.f * BodyScale);
		// Round at the side the fist alone goes on up or down with the mouse; the elbow stays where it was.
		FistWorld[Slot] += Up * (FMath::Abs(SinT) * (UpDown > 0.f ? UpDown * SideFistRiseCm : UpDown * SideFistDropCm) * BodyScale);
		// A fist is never sent further than its own arm reaches: a shorter body's punch goes out to where its arm, straight,
		// can put the fist, and the arm gets there, instead of straining after a place it cannot reach.
		if (!bBlade && Mesh)
		{
			const FVector ElbowBone = ArmBoneAt(Slot == 1 ? TEXT("lowerarm_r") : TEXT("lowerarm_l"));
			const FVector HandBone = ArmBoneAt(Slot == 1 ? TEXT("hand_r") : TEXT("hand_l"));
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
			const FVector ElbowBone = ArmBoneAt(Slot == 1 ? TEXT("lowerarm_r") : TEXT("lowerarm_l"));
			const FVector HandBone = ArmBoneAt(Slot == 1 ? TEXT("hand_r") : TEXT("hand_l"));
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
		// Kept where a shoulder and an elbow can really put them: the hand eased in short of going round behind the body on
		// its own side or too far over across the chest, seen from above about the shoulder, at the same distance and
		// height; and the elbow short of going behind the trunk.
		{
			const FVector FromShoulder = FistWorld[Slot] - Shoulder;
			const double ReachAhead = FVector::DotProduct(FromShoulder, TrunkForward);
			const double ReachOut = FVector::DotProduct(FromShoulder, TrunkRight) * Side;
			const double Flat = FMath::Sqrt(ReachAhead * ReachAhead + ReachOut * ReachOut);
			if (Flat > 1.0)
			{
				const float Around = FMath::RadiansToDegrees(static_cast<float>(FMath::Atan2(ReachOut, ReachAhead)));
				const FVector2D OwnWay = bBlade ? BladeReachAroundDegreesMinMax : FistReachAroundDegreesMinMax;
				const float Kept = Around >= 0.f
					? AedirSoftMost(Around, static_cast<float>(OwnWay.X), static_cast<float>(OwnWay.Y))
					: -AedirSoftMost(-Around, static_cast<float>(ReachAcrossDegreesMinMax.X), static_cast<float>(ReachAcrossDegreesMinMax.Y));
				if (!FMath::IsNearlyEqual(Kept, Around, 0.01f))
				{
					const float Rad = FMath::DegreesToRadians(Kept);
					const FVector Level = FromShoulder - TrunkForward * ReachAhead - TrunkRight * (ReachOut * Side);
					FistWorld[Slot] = Shoulder + Level + (TrunkForward * FMath::Cos(Rad) + TrunkRight * (Side * FMath::Sin(Rad))) * Flat;
				}
			}
			const FVector2D ElbowBehind = bBlade ? BladeElbowBehindCmMinMax : FistElbowBehindCmMinMax;
			const float Behind = -static_cast<float>(FVector::DotProduct(ElbowWorld[Slot] - Shoulder, TrunkForward)) / FMath::Max(BodyScale, 0.1f);
			const float KeptBehind = AedirSoftMost(Behind, static_cast<float>(ElbowBehind.X), static_cast<float>(ElbowBehind.Y));
			ElbowWorld[Slot] += TrunkForward * ((Behind - KeptBehind) * BodyScale);
		}
		// In both hands the grip stays within the second arm's reach, with that arm still bent: after the first hand is kept
		// round in front, which could carry it on out of the second's reach.
		if (Slot == 1 && bBlade && GripAlpha > 0.f && Mesh)
		{
			const FVector ElbowBone = ArmBoneAt(TEXT("lowerarm_l"));
			const float ArmLength = static_cast<float>(FVector::Dist(ShoulderL, ElbowBone) + FVector::Dist(ElbowBone, ArmBoneAt(TEXT("hand_l"))));
			const AAedirItemActor* Gripped = AedirFistsHeldItem(Owner, 1);
			// The second hand lies off the first down the grip and across it, to the other side of the hold: with it on the grip,
			// as far off as the pose has it, before that a grip's gap down the blade.
			const FVector DownGrip = -(Gripped ? Gripped->GetActorForwardVector() : FVector::ZeroVector) * (Gripped ? GetGripGapCm(Gripped) : 0.f);
			const FVector Second = FistWorld[Slot] + FMath::Lerp(DownGrip, ArmBoneAt(TEXT("hand_l")) - ArmBoneAt(TEXT("hand_r")), GripAlpha);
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
		// With the forearm stood up (raised, or on the way over the top in a blow), a blade's knuckles lie in the upright plane
		// through the forearm and the way ahead, so the blade turns over the top straight: leant up and back as in the guard,
		// they ran along the forearm as it stood up over the head, and the blade fell off round to one side on the way over.
		const FVector Forearm = (FistWorld[Slot] - ElbowWorld[Slot]).GetSafeNormal();
		const float StoodUp = FMath::SmoothStep(static_cast<float>(BladeOverTopForearmUpMinMax.X), static_cast<float>(FMath::Max(BladeOverTopForearmUpMinMax.Y, BladeOverTopForearmUpMinMax.X + 0.01)), static_cast<float>(FVector::DotProduct(Forearm, Up)))
			* (1.f - FMath::Clamp(static_cast<float>(FMath::Abs(Aim.X)), 0.f, 1.f));
		if (bBlade && BladeOverTopLeanShare > 0.f)
		{
			const FVector OverTop = FVector::CrossProduct(Forearm, Right).GetSafeNormal();
			const float OverShare = StoodUp * BladeOverTopLeanShare;
			if (!OverTop.IsNearlyZero() && OverShare > 0.f)
			{
				BladeLean[Slot] = FMath::Lerp(BladeLean[Slot], OverTop, FMath::Clamp(OverShare, 0.f, 1.f)).GetSafeNormal();
			}
		}
		// Raised in one hand the point is laid back over the top in the upright plane through the hand, from the way it had
		// ahead round over the head to behind, the higher the further, so a blow from there comes back over the top and down
		// the middle: left to the wrist alone, the hand went from pointing back to pointing ahead the short way round, about
		// the upright forearm, and the point swung out round one side on the way.
		if (bBlade && BladeOverTopAimShare > 0.f && GripAlpha < 1.f)
		{
			const float Over = FMath::SmoothStep(0.f, 1.f, Raise) * (1.f - FMath::Clamp(static_cast<float>(FMath::Abs(Aim.X)), 0.f, 1.f)) * BladeOverTopAimShare * (1.f - GripAlpha);
			if (Over > 0.f)
			{
				const FVector Way = BladeAimWay[Slot];
				const double WayAhead = FVector::DotProduct(Way, Forward);
				const double WayUp = FVector::DotProduct(Way, Up);
				const double From = FMath::Atan2(WayUp, WayAhead);
				const double To = From + (FMath::DegreesToRadians(static_cast<double>(BladeOverTopBackDegrees)) - From) * Over;
				const double Upright = FMath::Sqrt(WayAhead * WayAhead + WayUp * WayUp);
				// The point's lean in or out of the guard goes as soon as the blade leaves it, gone by half way up.
				const FVector Laid = (Forward * FMath::Cos(To) + Up * FMath::Sin(To)) * Upright + Right * (FVector::DotProduct(Way, Right) * (1.f - FMath::SmoothStep(0.f, 0.5f, Over)));
				BladeAimWay[Slot] = Laid.GetSafeNormal();
				BladeAim[Slot] = FMath::Lerp(BladeAim[Slot], 1.f, Over);
				BladeAhead[Slot] = FMath::Lerp(BladeAhead[Slot], 1.f, Over);
				BladeWristUp[Slot] = FMath::Lerp(BladeWristUp[Slot], 0.f, Over);
			}
		}
		// A blow from over the head is carried by the arm: while the hand is still up above the shoulder and above where it
		// is sent, the point keeps its turn on the forearm as it really stands, so the shoulder and the elbow bring the blade
		// over and down and the wrist only finishes the blow as the arm gets there. Turned by the wrist alone, on ahead of the
		// arm, the point went from behind to ahead round one side.
		// Only shortly after it was really raised: the hand shoved up by anything else (the two arms pressing on each other out
		// at the side) is no blow, and taken for one it swung the blade round, which shoved the hand further.
		BladeRaisedLately[Slot] = FMath::Max(Raise, BladeRaisedLately[Slot] - DeltaTime / FMath::Max(BladeCarryRaisedSeconds, 0.05f));
		const float CarryShare = FMath::Lerp(BladeCarryShare, BladeTwoHandCarryShare, GripAlpha) * FMath::SmoothStep(0.f, 0.3f, BladeRaisedLately[Slot]);
		if (bBlade && CarryShare > 0.f && Mesh)
		{
			const FVector HandLive = Mesh->GetBoneLocation(Slot == 1 ? TEXT("hand_r") : TEXT("hand_l"));
			const FVector LiveForearm = HandLive - Mesh->GetBoneLocation(Slot == 1 ? TEXT("lowerarm_r") : TEXT("lowerarm_l"));
			const float CarryScale = FMath::Max(BodyScale, 0.1f);
			const float AboveSent = static_cast<float>(FVector::DotProduct(HandLive - FistWorld[Slot], Up)) / CarryScale;
			const float AboveShoulder = static_cast<float>(FVector::DotProduct(HandLive - Shoulder, Up)) / CarryScale;
			const float Carry = CarryShare
				* FMath::SmoothStep(static_cast<float>(BladeCarryAboveSentCmMinMax.X), FMath::Max(static_cast<float>(BladeCarryAboveSentCmMinMax.Y), static_cast<float>(BladeCarryAboveSentCmMinMax.X) + 0.1f), AboveSent)
				* FMath::SmoothStep(static_cast<float>(BladeCarryAboveShoulderCmMinMax.X), FMath::Max(static_cast<float>(BladeCarryAboveShoulderCmMinMax.Y), static_cast<float>(BladeCarryAboveShoulderCmMinMax.X) + 0.1f), AboveShoulder);
			const double ForearmAhead = FVector::DotProduct(LiveForearm, Forward);
			const double ForearmUp = FVector::DotProduct(LiveForearm, Up);
			if (Carry > 0.f && FMath::Abs(ForearmAhead) + FMath::Abs(ForearmUp) > 1.0)
			{
				const FVector Way = BladeAimWay[Slot];
				const double WayAhead = FVector::DotProduct(Way, Forward);
				const double WayUp = FVector::DotProduct(Way, Up);
				const double From = FMath::Atan2(WayUp, WayAhead);
				const double Kept = FMath::Atan2(ForearmUp, ForearmAhead) + FMath::DegreesToRadians(static_cast<double>(BladeCarryTurnDegrees));
				const double To = From + FMath::UnwindRadians(Kept - From) * Carry;
				const double Upright = FMath::Max(FMath::Sqrt(WayAhead * WayAhead + WayUp * WayUp), 0.5);
				const FVector Laid = (Forward * FMath::Cos(To) + Up * FMath::Sin(To)) * Upright + Right * (FVector::DotProduct(Way, Right) * (1.f - Carry));
				BladeAimWay[Slot] = Laid.GetSafeNormal();
				BladeAim[Slot] = FMath::Lerp(BladeAim[Slot], 1.f, Carry);
				BladeAhead[Slot] = FMath::Lerp(BladeAhead[Slot], 1.f, Carry);
				BladeWristUp[Slot] = FMath::Lerp(BladeWristUp[Slot], 0.f, Carry);
			}
		}
		// Thrown back off something fixed, all of it at once, and on again the more slowly the nearer.
		if (KnockOffLeft[Slot] > 0.f)
		{
			KnockOffLeft[Slot] = FMath::Max(KnockOffLeft[Slot] - DeltaTime, 0.f);
			FistWorld[Slot] += KnockOff[Slot] * FMath::SmoothStep(0.f, 1.f, KnockOffLeft[Slot] / FMath::Max(KnockOffSeconds, 0.02f));
		}
		ShownAlpha[Slot] = Alpha[Slot];
		// Sent out to the edge of the mouse's field the arm is tensed for the end of its range. An arm that does not follow
		// the mouse keeps its guard, well inside.
		const float FieldEdge = bFollows || (bBlade && GripAlpha > 0.f) ? static_cast<float>(FMath::Max(FMath::Abs(Aim.X), FMath::Abs(Aim.Y))) : 0.f;
		const float EdgeSoon = FieldEdge + FMath::Max(FieldEdge - FieldEdgeWas[Slot], 0.f) / FMath::Max(DeltaTime, KINDA_SMALL_NUMBER) * ArmTenseFieldLeadSeconds;
		FieldEdgeWas[Slot] = FieldEdge;
		ReachEnd[Slot] = Alpha[Slot] * (bBlade ? 1.f : ArmTenseFieldFistShare) * FMath::SmoothStep(static_cast<float>(ArmTenseFieldShareMinMax.X), FMath::Max(static_cast<float>(ArmTenseFieldShareMinMax.Y), static_cast<float>(ArmTenseFieldShareMinMax.X) + 0.01f), EdgeSoon);
		if (Slot == 1)
		{
			if (UAedirBodyControlComponent* BodyEnds = Owner->FindComponentByClass<UAedirBodyControlComponent>())
			{
				BodyEnds->SetArmReachEnds(ReachEnd[0], ReachEnd[1]);
				BodyEnds->SetArmSteady(FMath::Max(Alpha[0], GripAlpha), Alpha[1]);
			}
		}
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
			const FVector RestPlace = Owner->GetActorLocation() + (RestForward * (bTwoHandRestLow ? TwoHandRestLowForwardCm : TwoHandRestForwardCm) + RestRight * (bTwoHandRestLow ? TwoHandRestLowSideCm : TwoHandRestSideCm) + Up * (bTwoHandRestLow ? TwoHandRestLowHeightCm : TwoHandRestHeightCm)) * BodyScale;
			const float RestYaw = bTwoHandRestLow ? TwoHandRestLowYawDegrees : TwoHandRestYawDegrees;
			float RestPitch = bTwoHandRestLow ? TwoHandRestLowPitchDegrees : TwoHandRestPitchDegrees;
			const ACharacter* Stander = Cast<ACharacter>(Owner);
			const AAedirItemActor* Resting = AedirFistsHeldItem(Owner, Slot);
			if (bTwoHandRestLow && Stander && Stander->GetCapsuleComponent() && Stander->GetCharacterMovement() && Resting)
			{
				// The ground under the point, as the slope stood on goes on out there.
				const FVector RestOut = RestForward * FMath::Cos(FMath::DegreesToRadians(RestYaw)) + RestRight * FMath::Sin(FMath::DegreesToRadians(RestYaw));
				const FFindFloorResult& Floor = Stander->GetCharacterMovement()->CurrentFloor;
				const FVector Slope = Floor.IsWalkableFloor() ? FVector(Floor.HitResult.ImpactNormal) : Up;
				const double LengthCm = FMath::Max(static_cast<double>(Resting->GetWeaponLength()), 20.0);
				const FVector Feet = Owner->GetActorLocation() - Up * Stander->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				const FVector Over = RestPlace + RestOut * LengthCm - Feet;
				const double GroundUp = FVector::DotProduct(Slope, Up) > 0.3 ? -(Slope.X * Over.X + Slope.Y * Over.Y) / Slope.Z : 0.0;
				const double Lowest = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp((GroundUp + TwoHandRestLowGroundCm - FVector::DotProduct(RestPlace - Feet, Up)) / LengthCm, -1.0, 0.7)));
				RestPitch = FMath::Max(RestPitch, static_cast<float>(Lowest));
				TwoHandRestPitchNow = TwoHandRestPitchNow <= -500.f ? RestPitch : FMath::Lerp(TwoHandRestPitchNow, RestPitch, 1.f - FMath::Exp(-DeltaTime * 8.f));
				RestPitch = TwoHandRestPitchNow;
			}
			const FVector Lay = FRotator(RestPitch, RestYaw, 0.f).RotateVector(FVector::ForwardVector);
			const FVector Way = RestForward * Lay.X + RestRight * Lay.Y + Up * Lay.Z;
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
		// A polearm up in the guard in both hands is held low and long, as a halberd is: its butt behind the hip of the rear
		// hand, low by the body, the haft running from there forward and a little up and in, so its head stands before the
		// foe's chest; the right hand is on the haft up from the left, which is near the butt. Drawn round, raised or lowered
		// it gives way to the arc. Thrust, both hands drive it on along its own line.
		const AAedirItemActor* Polearm = Slot == 1 && bBlade ? AedirFistsHeldItem(Owner, 1) : nullptr;
		if (Slot == 1)
		{
			PoleGuardShare = 0.f;
		}
		if (IsPoleWeapon(Polearm) && GripAlpha > 0.f && CVarAedirPoleGuard.GetValueOnGameThread() != 0)
		{
			const float FadeFrom = static_cast<float>(PoleGuardFadeMinMax.X);
			const float FadeTo = FMath::Max(static_cast<float>(PoleGuardFadeMinMax.Y), FadeFrom + 0.01f);
			const float Away = FMath::Max3(FMath::Abs(static_cast<float>(Aim.X)), Raise, Lower);
			const float Guard = GripAlpha * Alpha[Slot] * (1.f - FMath::SmoothStep(FadeFrom, FadeTo, Away));
			PoleGuardShare = Guard;
			if (Guard > 0.f)
			{
				const FVector Lay = FRotator(PoleGuardPitchDegrees, PoleGuardYawDegrees, 0.f).RotateVector(FVector::ForwardVector);
				FVector Way = Forward * Lay.X + Right * Lay.Y + Up * Lay.Z;
				const FVector Butt = Owner->GetActorLocation() + (Forward * PoleGuardButtForwardCm + Right * PoleGuardButtSideCm + Up * PoleGuardButtHeightCm) * BodyScale;
				// Its head is laid on what the eyes look at, as far out along their line as the head reaches.
				if (PoleGuardViewShare > 0.f)
				{
					FVector EyeAt;
					FRotator EyeTurn;
					Owner->GetActorEyesViewPoint(EyeAt, EyeTurn);
					const FBox Reach = AedirItemBoxLocal(Polearm);
					const float LengthCm = Reach.IsValid ? static_cast<float>(Reach.Max.X - Reach.Min.X) : Polearm->GetWeaponLength();
					const FVector HeadAt = Butt + Way * LengthCm;
					const FVector Looked = EyeAt + EyeTurn.Vector() * FVector::Dist(EyeAt, HeadAt) - Up * (PoleGuardViewBelowCm * BodyScale);
					const FVector ToLooked = (Looked - Butt).GetSafeNormal();
					const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Way, ToLooked)), -1.f, 1.f)));
					const float ViewShare = Off > KINDA_SMALL_NUMBER ? FMath::Min(PoleGuardViewShare, PoleGuardViewMostDegrees / Off) : 0.f;
					Way = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Way, ToLooked), ViewShare).RotateVector(Way).GetSafeNormal();
				}
				// Held still, the pose is tipped by what the real haft misses its pitch by.
				const float WantedPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(Way.Z), -1.f, 1.f)));
				const float RealPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(Polearm->GetActorForwardVector().Z), -1.f, 1.f)));
				if (Guard >= 0.9f && PoleThrust < 0.05f && AimSpeed.SizeSquared() < 0.25 && !bCaught)
				{
					PoleTrimDown = FMath::Clamp(PoleTrimDown + (RealPitch - WantedPitch) * (1.f - FMath::Exp(-DeltaTime * PoleGuardTrimRate)), -PoleGuardTrimMaxDegrees, PoleGuardTrimMaxDegrees);
				}
				const FVector TipAxis = FVector::CrossProduct(Up, Way).GetSafeNormal();
				if (!TipAxis.IsNearlyZero())
				{
					Way = Way.RotateAngleAxis(PoleTrimDown, TipAxis).GetSafeNormal();
				}
				// From the butt up the haft to where the right hand holds it.
				const FBox PoleBox = AedirItemBoxLocal(Polearm);
				const float Hold = Polearm->GripLocalCm + Polearm->HeldGripShiftCm;
				const float ButtCm = PoleBox.IsValid ? Hold - static_cast<float>(PoleBox.Min.X) : Polearm->GetPommelBelowGripCm();
				const FVector Place = Butt + Way * ButtCm;
				// Held still, the hand is asked off its place by as much as the real one misses it, kept in the body's frame.
				if (Guard >= 0.9f && PoleThrust < 0.05f && AimSpeed.SizeSquared() < 0.25 && !bCaught && Mesh)
				{
					const FVector Miss = Place - Mesh->GetBoneLocation(TEXT("hand_r"));
					const FVector MissLocal(FVector::DotProduct(Miss, Forward), FVector::DotProduct(Miss, Right), FVector::DotProduct(Miss, Up));
					PoleHandTrim = (PoleHandTrim + MissLocal * (1.f - FMath::Exp(-DeltaTime * PoleGuardHandTrimRate))).GetClampedToMaxSize(PoleGuardHandTrimMaxCm);
				}
				const FVector Hand = Place + Forward * PoleHandTrim.X + Right * PoleHandTrim.Y + Up * PoleHandTrim.Z + (Way * PoleThrustReachCm - Up * PoleThrustDropCm) * (PoleThrust * BodyScale);
				const FVector GuardPoleWay = (-Up * 0.8f + Right * 0.5f - Forward * 0.2f).GetSafeNormal();
				FistWorld[Slot] = FMath::Lerp(FistWorld[Slot], Hand, Guard);
				ElbowWorld[Slot] = FMath::Lerp(ElbowWorld[Slot], (Shoulder + Hand) * 0.5 + GuardPoleWay * (40.f * BodyScale), Guard);
				BladeAimWay[Slot] = FMath::Lerp(BladeAimWay[Slot], Way, Guard).GetSafeNormal();
				BladeLean[Slot] = FMath::Lerp(BladeLean[Slot], Way, Guard).GetSafeNormal();
				BladeAim[Slot] = FMath::Lerp(BladeAim[Slot], 1.f, Guard);
				BladeAhead[Slot] = FMath::Lerp(BladeAhead[Slot], 1.f, Guard);
				BladeWristUp[Slot] = FMath::Lerp(BladeWristUp[Slot], 0.f, Guard);
				FistTurn[Slot] = FMath::Lerp(FistTurn[Slot], 0.f, Guard);
			}
		}
		// Held, the fist gets only as far from the holding hand as the struggle lets it.
		if (HeldShare[Slot] > 0.f)
		{
			const FVector Kept = HeldAt[Slot] + (FistWorld[Slot] - HeldAt[Slot]).GetClampedToMaxSize(HeldSlackCm * BodyScale);
			const FVector Moved = FMath::Lerp(FistWorld[Slot], Kept, HeldShare[Slot]) - FistWorld[Slot];
			FistWorld[Slot] += Moved;
			ElbowWorld[Slot] += Moved * 0.5;
		}
		// Stopped hard, the hand on the blade shudders.
		if (ShudderLeft > 0.f && bArmed[Slot])
		{
			const float Gone = BladeShudderSeconds - ShudderLeft;
			FistWorld[Slot] += ShudderWay * (ShudderSize * (ShudderLeft / FMath::Max(BladeShudderSeconds, 0.01f)) * FMath::Sin(UE_TWO_PI * BladeShudderHz * Gone));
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
	// The aim this frame's pose is made from, for the blade to be met along next frame.
	AimShown[1] = AimShown[0];
	AimShown[0] = Aim;
	const bool bBladeUp = (HeldNow(0) && bArmed[0]) || (HeldNow(1) && bArmed[1]);
	WaistPitch = (UpDown > 0.f ? UpDown * WaistBackDegrees : UpDown * (bBladeUp ? BladeWaistForwardDegrees : WaistForwardDegrees)) * Raised;
	// A bare fist thrown leans the chest in after it (forward is negative here).
	if (!bBladeUp)
	{
		WaistPitch -= Punch * PunchLeanDegrees * Raised;
	}
	// A polearm thrust leans the chest in after it.
	WaistPitch -= PoleThrust * PoleThrustLeanDegrees * Raised;
	// The punching arm's shoulder goes forward with the blow: the right one turns the waist left, the left one right.
	const float PunchTurn = Punch * PunchWaistTurnDegrees * (bBoth ? (PunchSlot == 1 ? -1.f : 1.f) : (HeldNow(1) ? -1.f : 1.f));
	// In the guard the body stands turned to one side; drawn on to that side it goes on round from there, and to the other
	// it comes back through the middle and all the way round that way.
	// A polearm's low guard stands the other way round, the rear hand's shoulder back.
	const float GuardTurn = FMath::Lerp(bBladeUp ? (bArmed[0] && HeldNow(0) && !(bArmed[1] && HeldNow(1)) ? -BladeGuardWaistDegrees : BladeGuardWaistDegrees) : FistGuardWaistDegrees, PoleGuardWaistDegrees, PoleGuardShare);
	const float MostTurn = bBladeUp ? BladeWaistTurnDegrees : WaistTurnDegrees;
	// To the guard's own side a blade goes on round from the guard only to BladeWaistGuardSideDegrees in all.
	const float GuardSideLess = bBladeUp ? (BladeWaistGuardSideDegrees - BladeGuardWaistDegrees - BladeWaistTurnDegrees) * (1.f - PoleGuardShare) : 0.f;
	const float AcrossTurn = Across * GuardTurn >= 0.f ? GuardTurn + Across * (MostTurn + GuardSideLess) : FMath::Lerp(GuardTurn, FMath::Sign(Across) * MostTurn, FMath::Min(FMath::Abs(Across), 1.f));
	const float SecondArmTurn = bBladeUp && Across > 0.f ? TwoHandSideWaistMoreDegrees * GripAlpha * (1.f - PoleGuardShare) * FMath::SmoothStep(0.f, 1.f, FMath::Min(Across, 1.f)) : 0.f;
	const float WaistWanted = (AcrossTurn + SecondArmTurn + PunchTurn) * Raised;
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
		UE_LOG(LogAedir, Display, TEXT("[Punch] t %.3f slot %d punch %.2f aim %.2f %.2f want %.1f %.1f %.1f hand %.1f %.1f %.1f sh %.1f %.1f %.1f waist %.1f lean %.1f handnow %.0f near%s"), GetWorld()->GetTimeSeconds(), PunchSlot, Punch, Aim.X, Aim.Y,
			WantAt.X, WantAt.Y, WantAt.Z, HandAt.X, HandAt.Y, HandAt.Z, ShoulderAt.X, ShoulderAt.Y, ShoulderAt.Z, WaistYaw, WaistPitch,
			static_cast<float>((Mesh->GetPhysicsLinearVelocity(HandBone) - Owner->GetVelocity()).Size()), *Near);
	}
}
