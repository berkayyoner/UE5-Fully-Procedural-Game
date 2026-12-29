#include "World/AedirOffscreenBody.h"

#include "Aedir.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Effects/AedirBladeNotchComponent.h"
#include "Engine/World.h"
#include "Game/AedirClasses.h"
#include "GameFramework/GameStateBase.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirClothSoilComponent.h"
#include "Items/AedirInteractionComponent.h"
#include "LandscapeProxy.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Npc/AedirNpc.h"
#include "Physics/AedirBalanceComponent.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "World/AedirOffscreenSettings.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	// A body made of a record is let down onto the ground from this far above it (cm) over its capsule's half height.
	constexpr float OffscreenSpawnLiftCm = 5.f;
	// The ground is looked for this far above and below a place (cm).
	constexpr float OffscreenGroundUpCm = 500.f;
	constexpr float OffscreenGroundDownCm = 3000.f;
	// The land itself is looked for from this far above and below a place (cm), whatever stands on it.
	constexpr float OffscreenLandReachCm = 50000.f;
	// A wound opened off-screen is laid on the skin found by a line from this far out (cm) in to its bone.
	constexpr float OffscreenWoundReachCm = 40.f;
	// Where no skin is found that way, it lies this far out from the bone (cm).
	constexpr float OffscreenWoundFallbackCm = 7.f;
	// Severing a limb off a body made of a record takes this much behind it, so it always parts.
	constexpr float OffscreenSeverJoules = 1.0e6f;

	FAedirOffscreenItem OffscreenItemOf(const AAedirItemActor* Item, EAedirGearSlot Slot, int32 SlotIndex, double Clock, double WorldNow)
	{
		FAedirOffscreenItem Kept;
		const AAedirCatalogItem* Catalog = Cast<AAedirCatalogItem>(Item);
		Kept.CatalogId = Catalog ? Catalog->CatalogId : NAME_None;
		Kept.Slot = Slot;
		Kept.SlotIndex = SlotIndex;
		Kept.Cuts = Item->ClothCuts;
		for (FAedirBloodStain Stain : Item->Stains)
		{
			// As long before the clock as it was before the world's time.
			Stain.ShedTime = static_cast<float>(Clock - (WorldNow - Stain.ShedTime));
			Kept.Stains.Add(Stain);
		}
		if (const UAedirBladeNotchComponent* Notches = Item->FindComponentByClass<UAedirBladeNotchComponent>())
		{
			Kept.Notches = Notches->GetNotches();
		}
		return Kept;
	}
}

AAedirOffscreenStepper::AAedirOffscreenStepper()
{
	PrimaryActorTick.bCanEverTick = false;
	SetCanBeDamaged(false);
	SetActorHiddenInGame(true);
	SetReplicates(false);
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Stats = CreateDefaultSubobject<UAedirStatsComponent>(TEXT("Stats"));
	Wounds = CreateDefaultSubobject<UAedirWoundComponent>(TEXT("Wounds"));
	// Lived only when told to, never by the frame.
	Stats->PrimaryComponentTick.bCanEverTick = true;
	Stats->PrimaryComponentTick.bStartWithTickEnabled = false;
	Wounds->PrimaryComponentTick.bStartWithTickEnabled = false;
}

double FAedirOffscreenBody::GetWoundNow(const UWorld* World)
{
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

void FAedirOffscreenBody::StoreVitals(const UAedirStatsComponent& Stats, const UAedirWoundComponent& Wounds, double Clock, double WoundNow, FAedirOffscreenRecord& Record)
{
	Record.Health = Stats.Health;
	Record.MaxHealth = Stats.MaxHealth;
	Record.Blood = Stats.Blood;
	Record.BloodCapacity = Stats.BloodCapacity;
	Record.BloodMaking = Stats.BloodMaking;
	Record.Mana = Stats.Mana;
	Record.MaxMana = Stats.MaxMana;
	Record.Stamina = Stats.Stamina;
	Record.MaxStamina = Stats.MaxStamina;
	Record.Strength = Stats.Strength;
	Record.Athletism = Stats.Athletism;
	Record.Skills = Stats.Skills;
	Record.Hunger = Stats.GetHunger();
	Record.Thirst = Stats.GetThirst();
	Record.Consciousness = Stats.Consciousness;
	Record.bKnockedOut = Stats.bKnockedOut;
	Record.KnockoutSecondsLeft = Stats.KnockoutSecondsLeft;
	Record.DyingSecondsLeft = Stats.bIsDying ? Stats.DyingSeconds : 0.f;
	Record.HealthQuietSeconds = Stats.HealthQuietSeconds;
	Record.ConsciousnessQuietSeconds = Stats.ConsciousnessQuietSeconds;
	if (Stats.bIsDead)
	{
		Record.State = EAedirOffscreenState::Dead;
	}
	else if (Stats.bIsDying)
	{
		Record.State = EAedirOffscreenState::Dying;
	}
	else if (Record.State == EAedirOffscreenState::Dead || Record.State == EAedirOffscreenState::Dying)
	{
		Record.State = EAedirOffscreenState::Down;
	}

	// Each wound opened as long before the clock as it was before the wound clock.
	Record.Wounds = Wounds.ActiveWounds;
	for (FAedirWound& Wound : Record.Wounds)
	{
		Wound.StartServerTime = static_cast<float>(Clock - (WoundNow - static_cast<double>(Wound.StartServerTime)));
	}
	Record.BrokenLimbs = Wounds.BrokenLimbs;
	Record.SeveredBones = Wounds.SeveredBones.Array();
	Record.SeverBleedPerSecond = Wounds.SeverBleedPerSecond;
}

void FAedirOffscreenBody::LoadVitals(const FAedirOffscreenRecord& Record, double Clock, double WoundNow, UAedirStatsComponent& Stats, UAedirWoundComponent& Wounds, bool bBody)
{
	const bool bDying = Record.State == EAedirOffscreenState::Dying;
	const bool bDead = Record.State == EAedirOffscreenState::Dead;
	if (bBody)
	{
		// Through the saved-state way, so what hangs on strength (the body's size) follows; kept off death, which is the
		// body's own to come to.
		Stats.ApplySavedState(FMath::Max(Record.Health, 0.01f), Record.MaxHealth, Record.Mana, Record.MaxMana, Record.Stamina, Record.MaxStamina, Record.Strength, Record.Athletism, Record.Skills, FMath::Max(Record.Blood, 0.01f));
	}
	else
	{
		Stats.MaxHealth = Record.MaxHealth;
		Stats.Mana = Record.Mana;
		Stats.MaxMana = Record.MaxMana;
		Stats.Stamina = Record.Stamina;
		Stats.MaxStamina = Record.MaxStamina;
		Stats.Strength = Record.Strength;
		Stats.Athletism = Record.Athletism;
		Stats.Skills = Record.Skills;
	}
	Stats.Health = Record.Health;
	Stats.Blood = Record.Blood;
	Stats.BloodCapacity = Record.BloodCapacity;
	Stats.BloodMaking = Record.BloodMaking;
	Stats.SetNeeds(Record.Hunger, Record.Thirst);
	Stats.Consciousness = Record.Consciousness;
	Stats.bKnockedOut = Record.bKnockedOut;
	Stats.KnockoutSecondsLeft = Record.KnockoutSecondsLeft;
	Stats.HealthQuietSeconds = Record.HealthQuietSeconds;
	Stats.ConsciousnessQuietSeconds = Record.ConsciousnessQuietSeconds;
	Stats.bIsDying = bDying;
	Stats.DyingSeconds = bDying ? Record.DyingSecondsLeft : 0.f;
	Stats.bIsDead = !bBody && bDead;

	// Each wound opened as long before the wound clock as it was before the clock.
	Wounds.ActiveWounds = Record.Wounds;
	for (FAedirWound& Wound : Wounds.ActiveWounds)
	{
		Wound.StartServerTime = static_cast<float>(WoundNow - (Clock - static_cast<double>(Wound.StartServerTime)));
	}
	if (!bBody)
	{
		Wounds.BrokenLimbs = Record.BrokenLimbs;
		Wounds.SeveredBones = TSet<FName>(Record.SeveredBones);
		Wounds.SeverBleedPerSecond = Record.SeverBleedPerSecond;
		return;
	}
	// A body breaks and loses its limbs as a body does: the hand lets go, the leg gives.
	for (int32 Limb = 0; Limb < 4; ++Limb)
	{
		const int32 Level = AedirOffscreen::BreakLevel(Record.BrokenLimbs, static_cast<EAedirLimb>(Limb));
		if (Level > 0)
		{
			Wounds.BreakLimb(static_cast<EAedirLimb>(Limb), Level);
		}
	}
	if (const ACharacter* Character = Cast<ACharacter>(Wounds.GetOwner()))
	{
		USkeletalMeshComponent* Mesh = Character->GetMesh();
		for (const FName& Bone : Record.SeveredBones)
		{
			if (Mesh && !Wounds.IsSevered(Bone) && Mesh->GetBoneIndex(Bone) != INDEX_NONE)
			{
				const FVector Joint = Mesh->GetBoneLocation(Bone);
				const FVector Axis = (Joint - Mesh->GetBoneLocation(Mesh->GetParentBone(Bone))).GetSafeNormal();
				// Parted the way a blade parts it, so the stump is the body's own; the limb was lost where it was cut, so the piece
				// is taken away as the wound component takes pieces away when limbs are made whole.
				const int32 PiecesBefore = Wounds.CutPieces.Num();
				if (Wounds.TrySever(Bone, Joint, Axis, FVector::ZeroVector, OffscreenSeverJoules, 0.f, true))
				{
					for (int32 Index = Wounds.CutPieces.Num() - 1; Index >= PiecesBefore; --Index)
					{
						if (AActor* Piece = Wounds.CutPieces[Index].Piece.Get())
						{
							Piece->Destroy();
						}
						Wounds.CutPieces.RemoveAt(Index);
					}
				}
			}
		}
	}
	Wounds.SeverBleedPerSecond = Record.SeverBleedPerSecond;
	Stats.OnStatChanged.Broadcast();
}

void FAedirOffscreenBody::LiveVitals(FAedirOffscreenRecord& Record, float Seconds, double Clock, AAedirOffscreenStepper& Stepper)
{
	if (Seconds <= 0.f || Record.State == EAedirOffscreenState::Dead || !Stepper.Stats || !Stepper.Wounds)
	{
		return;
	}
	const double WoundNow = GetWoundNow(Stepper.GetWorld());
	LoadVitals(Record, Clock, WoundNow, *Stepper.Stats, *Stepper.Wounds, false);
	// Wounds first, so the blood they let out is in before the body makes more, as waiting does it.
	Stepper.Wounds->PassTime(Seconds);
	Stepper.Stats->TickComponent(Seconds, LEVELTICK_All, &Stepper.Stats->PrimaryComponentTick);
	StoreVitals(*Stepper.Stats, *Stepper.Wounds, Clock + Seconds, WoundNow, Record);
}

bool FAedirOffscreenBody::ApplyBlow(FAedirOffscreenRecord& Victim, const AedirOffscreen::FBlow& Blow, double Clock, AAedirOffscreenStepper& Stepper, FRandomStream& Random)
{
	if (!Blow.bLanded || Victim.State == EAedirOffscreenState::Dead || !Stepper.Stats || !Stepper.Wounds)
	{
		return false;
	}
	const UAedirWoundComponent* Rules = GetDefault<UAedirWoundComponent>();
	float BloodAtOnce = 0.f;
	bool bWounded = false;
	if (Blow.bWound)
	{
		// A bruise or a split on a bone already bruised or split there grows (opened again); anything else is a new wound.
		FAedirWound* Same = Blow.WoundType == EAedirWoundType::Bruise || Blow.WoundType == EAedirWoundType::Split
			? Victim.Wounds.FindByPredicate([&Blow](const FAedirWound& Wound) { return Wound.Bone == Blow.Bone && (Wound.Type == EAedirWoundType::Bruise || Wound.Type == EAedirWoundType::Split); })
			: nullptr;
		if (Same)
		{
			Same->Type = Blow.WoundType == EAedirWoundType::Split ? EAedirWoundType::Split : Same->Type;
			Same->Severity255 = static_cast<uint8>(FMath::Clamp(Same->Severity255 + FMath::RoundToInt(Blow.Severity * 0.5f * 255.f), 1, 255));
			Same->StartServerTime = static_cast<float>(Clock);
		}
		else if (Victim.Wounds.Num() < 255)
		{
			Victim.Wounds.Add(AedirOffscreen::MakeWound(Victim, Blow, Clock, Random));
		}
		BloodAtOnce = Blow.WoundType == EAedirWoundType::Split ? Rules->SplitBloodAtOnce * Blow.Severity
			: Blow.WoundType == EAedirWoundType::Bruise ? 0.f : Rules->WoundBloodAtOnce * Blow.Severity;
		bWounded = true;
	}
	if (Blow.BreakLevel > 0)
	{
		const int32 Shift = 2 * static_cast<int32>(Blow.BreakLimb);
		if (AedirOffscreen::BreakLevel(Victim.BrokenLimbs, Blow.BreakLimb) < Blow.BreakLevel)
		{
			Victim.BrokenLimbs = static_cast<uint8>((Victim.BrokenLimbs & ~(3 << Shift)) | (Blow.BreakLevel << Shift));
		}
	}

	const double WoundNow = GetWoundNow(Stepper.GetWorld());
	LoadVitals(Victim, Clock, WoundNow, *Stepper.Stats, *Stepper.Wounds, false);
	UAedirStatsComponent& Stats = *Stepper.Stats;
	if (Blow.Harm > 0.f)
	{
		Stats.ApplyDamage(Blow.Harm, Blow.HarmKind);
	}
	if (Blow.Senses > 0.f)
	{
		Stats.LoseConsciousness(Blow.Senses);
	}
	if (Blow.bHead)
	{
		Stats.TakeHeadBlow(Blow.Harm);
	}
	if (BloodAtOnce > 0.f)
	{
		Stats.LoseBlood(BloodAtOnce);
	}
	StoreVitals(Stats, *Stepper.Wounds, Clock, WoundNow, Victim);
	return bWounded;
}

void FAedirOffscreenBody::StoreGear(const AAedirNpc& Npc, double Clock, TArray<FAedirOffscreenItem>& OutGear)
{
	OutGear.Reset();
	const UAedirInteractionComponent* Interaction = Npc.Interaction;
	const UWorld* World = Npc.GetWorld();
	if (!Interaction || !World)
	{
		return;
	}
	const double WorldNow = World->GetTimeSeconds();
	AAedirItemActor* Right = Interaction->GetHeldItem(EAedirHand::Right);
	AAedirItemActor* Left = Interaction->GetHeldItem(EAedirHand::Left);
	if (Right)
	{
		OutGear.Add(OffscreenItemOf(Right, EAedirGearSlot::RightHand, 0, Clock, WorldNow));
	}
	// One held in both hands is kept once.
	if (Left && Left != Right)
	{
		OutGear.Add(OffscreenItemOf(Left, EAedirGearSlot::LeftHand, 0, Clock, WorldNow));
	}
	const TArray<AAedirItemActor*> Waist = Interaction->GetWaistItemsCopy();
	for (int32 Index = 0; Index < Waist.Num(); ++Index)
	{
		if (Waist[Index])
		{
			OutGear.Add(OffscreenItemOf(Waist[Index], EAedirGearSlot::Waist, Index, Clock, WorldNow));
		}
	}
	const TArray<AAedirItemActor*> Backpack = Interaction->GetBackpackItemsCopy();
	for (int32 Index = 0; Index < Backpack.Num(); ++Index)
	{
		if (Backpack[Index])
		{
			OutGear.Add(OffscreenItemOf(Backpack[Index], EAedirGearSlot::Backpack, Index, Clock, WorldNow));
		}
	}
	for (int32 Index = 0; Index < Interaction->WornItems.Num(); ++Index)
	{
		if (const AAedirItemActor* Worn = Interaction->WornItems[Index].Get())
		{
			OutGear.Add(OffscreenItemOf(Worn, EAedirGearSlot::Worn, Index, Clock, WorldNow));
		}
	}
	// What is not of the catalog cannot be made again.
	OutGear.RemoveAll([](const FAedirOffscreenItem& Item) { return Item.CatalogId.IsNone(); });
}

AAedirCatalogItem* FAedirOffscreenBody::SpawnItem(UWorld* World, const FAedirOffscreenItem& Item, const FTransform& Where, double Clock)
{
	AAedirCatalogItem* Spawned = World ? AAedirCatalogItem::SpawnCatalogItem(World, Item.CatalogId, Where) : nullptr;
	if (!Spawned)
	{
		return nullptr;
	}
	if (UAedirBladeNotchComponent* Notches = Spawned->FindComponentByClass<UAedirBladeNotchComponent>())
	{
		Notches->SetNotches(Item.Notches);
	}
	if (!Item.Stains.IsEmpty() || !Item.Cuts.IsEmpty())
	{
		const double WorldNow = World->GetTimeSeconds();
		Spawned->ClothCuts = Item.Cuts;
		Spawned->Stains = Item.Stains;
		for (FAedirBloodStain& Stain : Spawned->Stains)
		{
			Stain.ShedTime = static_cast<float>(WorldNow - (Clock - Stain.ShedTime));
		}
		static_cast<AAedirItemActor*>(Spawned)->RefreshStains();
	}
	return Spawned;
}

void FAedirOffscreenBody::RestoreGear(AAedirNpc& Npc, const TArray<FAedirOffscreenItem>& Gear, double Clock)
{
	UAedirInteractionComponent* Interaction = Npc.Interaction;
	UWorld* World = Npc.GetWorld();
	if (!Interaction || !World)
	{
		return;
	}
	// What it came into the world with goes first: the NPC's own way of giving gear back, given nothing.
	Npc.RestoreGear(TArray<FName>());
	const FTransform AtHand(Npc.GetActorLocation() + FVector(0.f, 0.f, 80.f));
	// The backpack while the hands are free, then what is worn, then the belt, then the hands.
	static const EAedirGearSlot Order[] = { EAedirGearSlot::Backpack, EAedirGearSlot::Worn, EAedirGearSlot::Waist, EAedirGearSlot::RightHand, EAedirGearSlot::LeftHand };
	for (const EAedirGearSlot Slot : Order)
	{
		for (const FAedirOffscreenItem& Item : Gear)
		{
			if (Item.Slot != Slot)
			{
				continue;
			}
			AAedirCatalogItem* Spawned = SpawnItem(World, Item, AtHand, Clock);
			if (!Spawned)
			{
				continue;
			}
			switch (Slot)
			{
			case EAedirGearSlot::Backpack:
				if (Interaction->EquipImmediate(EAedirHand::Right, Spawned))
				{
					Interaction->AddToBackpack(Spawned);
				}
				break;
			case EAedirGearSlot::Worn:
				Spawned->Use(&Npc);
				break;
			case EAedirGearSlot::Waist:
				if (!Interaction->HolsterImmediate(Item.SlotIndex, Spawned))
				{
					Interaction->EquipImmediate(EAedirHand::Right, Spawned);
				}
				break;
			case EAedirGearSlot::RightHand:
				Interaction->EquipImmediate(EAedirHand::Right, Spawned);
				break;
			case EAedirGearSlot::LeftHand:
				Interaction->EquipImmediate(EAedirHand::Left, Spawned);
				break;
			}
		}
	}
}

FVector FAedirOffscreenBody::GetBodyLocation(const AAedirNpc& Npc)
{
	const bool bLying = (Npc.Balance && Npc.Balance->IsRagdoll()) || (Npc.Stats && (Npc.Stats->IsDead() || Npc.Stats->IsDying() || Npc.Stats->IsKnockedOut()));
	const USkeletalMeshComponent* Mesh = Npc.GetMesh();
	if (bLying && Mesh && Mesh->GetBoneIndex(TEXT("pelvis")) != INDEX_NONE)
	{
		return Mesh->GetBoneLocation(TEXT("pelvis"));
	}
	const UCapsuleComponent* Capsule = Npc.GetCapsuleComponent();
	return Npc.GetActorLocation() - FVector(0.f, 0.f, Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 0.f);
}

bool FAedirOffscreenBody::FindGround(const UWorld* World, const FVector& Near, FVector& OutGround, FVector& OutNormal, const AActor* Ignore, UPhysicalMaterial** OutMaterial)
{
	if (!World)
	{
		return false;
	}
	FCollisionObjectQueryParams Ground;
	Ground.AddObjectTypesToQuery(ECC_WorldStatic);
	FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirOffscreenGround), false, Ignore);
	Query.bReturnPhysicalMaterial = OutMaterial != nullptr;
	// Of all that lies under and over the place the nearest to its own height: a room's floor and not the roof over it.
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Near + FVector(0.f, 0.f, OffscreenGroundUpCm), Near - FVector(0.f, 0.f, OffscreenGroundDownCm), Ground, Query);
	const FHitResult* Nearest = nullptr;
	for (const FHitResult& Each : Hits)
	{
		if (!Each.bStartPenetrating && (!Nearest || FMath::Abs(Each.ImpactPoint.Z - Near.Z) < FMath::Abs(Nearest->ImpactPoint.Z - Near.Z)))
		{
			Nearest = &Each;
		}
	}
	if (!Nearest)
	{
		return false;
	}
	const FHitResult& Hit = *Nearest;
	OutGround = Hit.ImpactPoint;
	OutNormal = Hit.ImpactNormal;
	if (OutMaterial)
	{
		*OutMaterial = Hit.PhysMaterial.Get();
	}
	return true;
}

bool FAedirOffscreenBody::ReadLie(const AAedirNpc& Npc, FVector& OutHead, FVector& OutBelly)
{
	const USkeletalMeshComponent* Mesh = Npc.GetMesh();
	if (!Mesh || Mesh->GetBoneIndex(TEXT("pelvis")) == INDEX_NONE || Mesh->GetBoneIndex(TEXT("neck_01")) == INDEX_NONE || Mesh->GetBoneIndex(TEXT("thigh_l")) == INDEX_NONE || Mesh->GetBoneIndex(TEXT("thigh_r")) == INDEX_NONE)
	{
		return false;
	}
	// To the neck and not the head, which a stump may lack and which hangs its own way.
	const FVector Head = (Mesh->GetBoneLocation(TEXT("neck_01")) - Mesh->GetBoneLocation(TEXT("pelvis"))).GetSafeNormal();
	const FVector Belly = FVector::CrossProduct(Mesh->GetBoneLocation(TEXT("thigh_r")) - Mesh->GetBoneLocation(TEXT("thigh_l")), Head).GetSafeNormal();
	if (Head.IsNearlyZero() || Belly.IsNearlyZero())
	{
		return false;
	}
	OutHead = Head;
	OutBelly = Belly;
	return true;
}

bool FAedirOffscreenBody::LayDown(AAedirNpc& Npc, const FAedirOffscreenRecord& Record)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	USkeletalMeshComponent* Mesh = Npc.GetMesh();
	FVector HeadNow;
	FVector BellyNow;
	const FBodyInstance* Hips = Mesh ? Mesh->GetBodyInstance(TEXT("pelvis")) : nullptr;
	if (!Hips || !Hips->IsInstanceSimulatingPhysics() || !ReadLie(Npc, HeadNow, BellyNow))
	{
		return false;
	}
	FVector Ground = Record.Location;
	FVector Normal = FVector::UpVector;
	FindGround(Npc.GetWorld(), Record.Location, Ground, Normal, &Npc);
	FVector Head = Record.LieHead;
	FVector Belly = Record.LieBelly;
	if (Head.IsNearlyZero() || Belly.IsNearlyZero())
	{
		// Nobody has seen it lying: along the ground some way, the same way each time it is made.
		FRandomStream Dice(Record.Id * 7919 + 17);
		const FVector Some = FRotator(0.f, Record.Yaw + Dice.FRandRange(0.f, 360.f), 0.f).Vector();
		Head = FVector::VectorPlaneProject(Some, Normal).GetSafeNormal();
		const float Roll = Dice.FRandRange(static_cast<float>(Settings.LayRollDegreesMinMax.X), static_cast<float>(Settings.LayRollDegreesMinMax.Y));
		Belly = (Normal * (Dice.FRand() < 0.5f ? 1.f : -1.f)).RotateAngleAxis(Roll, Head);
	}
	const FQuat Turn = FRotationMatrix::MakeFromZX(Head, Belly).ToQuat() * FRotationMatrix::MakeFromZX(HeadNow, BellyNow).ToQuat().Inverse();
	const FVector From = Hips->GetUnrealWorldTransform().GetLocation();
	const FVector To = Ground + Normal * Settings.LayLiftCm * FMath::Max(Record.BodyScale, 0.5f);
	for (FBodyInstance* Piece : Mesh->Bodies)
	{
		if (Piece && Piece->IsValidBodyInstance())
		{
			const FTransform Was = Piece->GetUnrealWorldTransform();
			Piece->SetBodyTransform(FTransform(Turn * Was.GetRotation(), To + Turn.RotateVector(Was.GetLocation() - From)), ETeleportType::TeleportPhysics);
			if (Piece->IsInstanceSimulatingPhysics())
			{
				Piece->SetLinearVelocity(FVector::ZeroVector, false);
				Piece->SetAngularVelocityInRadians(FVector::ZeroVector, false);
			}
		}
	}
	return true;
}

bool FAedirOffscreenBody::FindLand(const UWorld* World, const FVector& Near, FVector& OutGround)
{
	if (!World)
	{
		return false;
	}
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Near + FVector(0.f, 0.f, OffscreenLandReachCm), Near - FVector(0.f, 0.f, OffscreenLandReachCm), FCollisionObjectQueryParams(ECC_WorldStatic),
		FCollisionQueryParams(SCENE_QUERY_STAT(AedirOffscreenLand), false));
	const FHitResult* Land = Hits.FindByPredicate([](const FHitResult& Each) { return Each.GetActor() && Each.GetActor()->IsA<ALandscapeProxy>(); });
	if (Land)
	{
		OutGround = Land->ImpactPoint;
		return true;
	}
	// A map without a landscape: whatever ground is nearest the place's own height.
	FVector Normal;
	return FindGround(World, Near, OutGround, Normal);
}

void FAedirOffscreenBody::StoreBody(const AAedirNpc& Npc, double Clock, FAedirOffscreenRecord& Record)
{
	Record.ActorName = Npc.GetFName();
	Record.BodyClass = Npc.GetClass();
	Record.Name = Npc.NpcName.ToString();
	Record.Biography = Npc.Biography.ToString();
	Record.Role = static_cast<uint8>(Npc.Role_Npc);
	Record.GroupId = Npc.GroupId;
	Record.RaceId = Npc.RaceId;
	Record.Aggression = Npc.Aggression;
	Record.Looter = Npc.Looter;
	Record.Location = GetBodyLocation(Npc);
	Record.Yaw = static_cast<float>(Npc.GetActorRotation().Yaw);
	Record.BodyScale = static_cast<float>(Npc.GetActorScale3D().Z);
	Record.LieHead = FVector::ZeroVector;
	Record.LieBelly = FVector::ZeroVector;
	if (Npc.Balance && Npc.Balance->IsRagdoll())
	{
		ReadLie(Npc, Record.LieHead, Record.LieBelly);
	}
	// One with no day of its own keeps to its home, as the body's routine does.
	if (Record.Schedule.IsEmpty())
	{
		FAedirRoutineSlot& Home = Record.Schedule.AddDefaulted_GetRef();
		Home.Activity = EAedirActivity::Idle;
		Home.Place = Npc.GetHomeLocation();
		Home.Yaw = Npc.GetHomeYaw();
	}
	if (Npc.Stats && Npc.Wounds)
	{
		StoreVitals(*Npc.Stats, *Npc.Wounds, Clock, GetWoundNow(Npc.GetWorld()), Record);
	}
	if (Record.State == EAedirOffscreenState::Routine && Record.bKnockedOut)
	{
		Record.State = EAedirOffscreenState::Down;
	}
	StoreGear(Npc, Clock, Record.Gear);
	Record.RelationKeys.Reset();
	Record.RelationValues.Reset();
	for (const FAedirNpcRelationship& Relation : Npc.Relationships)
	{
		Record.RelationKeys.Add(Relation.PlayerKey);
		Record.RelationValues.Add(Relation.Value);
	}
	if (const UAedirClothSoilComponent* Soil = Npc.ClothSoil.Get())
	{
		Soil->GetSoilState(Record.ClothWetness, Record.ClothDirt, Record.ClothMudShare);
	}
}

AAedirNpc* FAedirOffscreenBody::MakeBody(UWorld* World, FAedirOffscreenRecord& Record, double Clock, float DecayShare)
{
	if (!World)
	{
		return nullptr;
	}
	UClass* Class = Record.BodyClass.LoadSynchronous();
	if (!Class)
	{
		Class = AedirClasses::Find<AAedirNpc>(TEXT("BP_AedirNpc"));
	}
	FVector Ground = Record.Location;
	FVector Normal = FVector::UpVector;
	FindGround(World, Record.Location, Ground, Normal);
	const float HalfHeight = Class->GetDefaultObject<AAedirNpc>()->GetCapsuleComponent() ? Class->GetDefaultObject<AAedirNpc>()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
	const FTransform Where(FRotator(0.f, Record.Yaw, 0.f), Ground + FVector(0.f, 0.f, HalfHeight * FMath::Max(Record.BodyScale, 0.5f) + OffscreenSpawnLiftCm));

	FActorSpawnParameters Params;
	// Its own name again, which its looks are drawn from.
	Params.Name = Record.ActorName;
	Params.NameMode = FActorSpawnParameters::ESpawnActorNameMode::Requested;
	Params.bDeferConstruction = true;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	AAedirNpc* Npc = World->SpawnActor<AAedirNpc>(Class, Where, Params);
	if (!Npc)
	{
		return nullptr;
	}
	Npc->Role_Npc = static_cast<EAedirNpcRole>(Record.Role);
	Npc->NpcName = FText::FromString(Record.Name);
	Npc->Biography = FText::FromString(Record.Biography);
	Npc->StartWeapon = NAME_None;
	Npc->Aggression = Record.Aggression;
	Npc->Looter = Record.Looter;
	Npc->FinishSpawning(Where);
	UE_CLOG(Npc->GetFName() != Record.ActorName, LogAedir, Warning, TEXT("[Offscreen] %s came back as %s: its name was still taken"), *Record.ActorName.ToString(), *Npc->GetName());

	// Who it sides with, after the role has given it its usual side as it began.
	if (!Record.RaceId.IsNone())
	{
		Npc->SetRace(Record.RaceId);
	}
	Npc->SetGroupId(Record.GroupId);
	if (Npc->Stats && Npc->Wounds)
	{
		FAedirOffscreenBody::LoadVitals(Record, Clock, GetWoundNow(World), *Npc->Stats, *Npc->Wounds, true);
	}
	RestoreGear(*Npc, Record.Gear, Clock);
	if (!Record.Schedule.IsEmpty())
	{
		Npc->SetHome(Record.Goal.IsZero() ? Record.Location : Record.Goal, Record.GoalYaw);
	}
	Npc->Relationships.Reset();
	for (int32 Index = 0; Index < Record.RelationKeys.Num() && Index < Record.RelationValues.Num(); ++Index)
	{
		Npc->ChangeRelationship(Record.RelationKeys[Index], Record.RelationValues[Index]);
	}
	if (UAedirClothSoilComponent* Soil = Npc->ClothSoil.Get(); Soil && !Record.ClothDirt.IsEmpty())
	{
		Soil->SetSoilState(Record.ClothWetness, Record.ClothDirt, Record.ClothMudShare);
	}
	LayOffscreenWounds(*Npc);
	if (Record.State == EAedirOffscreenState::Dead && Npc->Stats)
	{
		Npc->Stats->Die();
		TintDecay(*Npc, DecayShare);
	}
	return Npc;
}

void FAedirOffscreenBody::RemoveBody(AAedirNpc& Npc)
{
	TArray<AAedirItemActor*> Carried;
	if (UAedirInteractionComponent* Interaction = Npc.Interaction)
	{
		Carried = Interaction->GetWaistItemsCopy();
		Carried.AddUnique(Interaction->GetHeldItem(EAedirHand::Right));
		Carried.AddUnique(Interaction->GetHeldItem(EAedirHand::Left));
		Carried.Append(Interaction->GetBackpackItemsCopy());
		Carried.Append(Interaction->GetWornItemsCopy());
		Interaction->ReleaseAllItems();
	}
	for (AAedirItemActor* Item : Carried)
	{
		if (IsValid(Item))
		{
			Item->Destroy();
		}
	}
	// Its name is let go of at once, so the body made of it again can take it back.
	Npc.Rename(*MakeUniqueObjectName(Npc.GetOuter(), Npc.GetClass(), TEXT("OffscreenGone")).ToString(), nullptr, REN_DontCreateRedirectors | REN_ForceNoResetLoaders | REN_NonTransactional);
	Npc.Destroy();
}

int32 FAedirOffscreenBody::CountCutPieces(const UAedirWoundComponent& Wounds)
{
	int32 Count = 0;
	for (const auto& Cut : Wounds.CutPieces)
	{
		Count += Cut.Piece.IsValid() ? 1 : 0;
	}
	return Count;
}

void FAedirOffscreenBody::LayOffscreenWounds(AAedirNpc& Npc)
{
	UAedirWoundComponent* Wounds = Npc.Wounds;
	USkeletalMeshComponent* Mesh = Npc.GetMesh();
	if (!Wounds || !Mesh)
	{
		return;
	}
	bool bLaid = false;
	for (FAedirWound& Wound : Wounds->ActiveWounds)
	{
		if (!FVector(Wound.Normal).IsNearlyZero() || Mesh->GetBoneIndex(Wound.Bone) == INDEX_NONE)
		{
			continue;
		}
		const FTransform Bone = Mesh->GetBoneTransform(Mesh->GetBoneIndex(Wound.Bone));
		FVector Out = Bone.TransformVectorNoScale(FVector(Wound.Along)).GetSafeNormal();
		if (Out.IsNearlyZero())
		{
			Out = FVector::UpVector;
		}
		const FVector Joint = Bone.GetLocation();
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirOffscreenWound), false);
		const bool bSkin = Mesh->LineTraceComponent(Hit, Joint + Out * OffscreenWoundReachCm, Joint, Query);
		const FVector Point = bSkin ? FVector(Hit.ImpactPoint) : Joint + Out * OffscreenWoundFallbackCm;
		const FVector Facing = bSkin ? FVector(Hit.ImpactNormal) : Out;
		Wound.Offset = Bone.InverseTransformPosition(Point);
		Wound.Normal = Bone.InverseTransformVectorNoScale(Facing).GetSafeNormal();
		// A cut runs across the limb.
		const FVector Across = FVector::CrossProduct(FVector(Wound.Normal), FVector::ForwardVector);
		Wound.Along = Across.IsNearlyZero() ? FVector::RightVector : Across.GetSafeNormal();
		bLaid = true;
	}
	if (bLaid)
	{
		Wounds->OnRep_Wounds();
	}
}

void FAedirOffscreenBody::TintDecay(AAedirNpc& Npc, float DecayShare)
{
	const UAedirOffscreenSettings& Settings = UAedirOffscreenSettings::Get();
	const float Share = FMath::Clamp(DecayShare, 0.f, 1.f) * Settings.DecayTintShare;
	USkeletalMeshComponent* Body = Npc.GetMesh();
	if (!Body || Share <= 0.f)
	{
		return;
	}
	FLinearColor Tint = FMath::Lerp(Npc.SkinTint, Settings.DecayTint, Share);
	Tint.A = 1.f;
	for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
	{
		if (UMaterialInstanceDynamic* Skin = Cast<UMaterialInstanceDynamic>(Body->GetMaterial(Slot)))
		{
			Skin->SetVectorParameterValue(TEXT("Tint"), Tint);
		}
	}
}
