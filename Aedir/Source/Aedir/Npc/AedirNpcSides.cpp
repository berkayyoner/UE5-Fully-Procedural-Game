#include "Npc/AedirNpcSides.h"

#include "Aedir.h"
#include "Combat/AedirCombatComponent.h"
#include "Creature/AedirBodyList.h"
#include "Creature/AedirGestureComponent.h"
#include "Creature/AedirGroupSettings.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Net/AedirSaveSubsystem.h"
#include "Physics/AedirBalanceComponent.h"
#include "Player/AedirPlayerCharacter.h"

int32 AedirNpcSides::BaseLiking(float GroupLiking, float Spread, const FString& KeyA, const FString& KeyB)
{
	const bool bInOrder = KeyA.Compare(KeyB) <= 0;
	const FString Pair = (bInOrder ? KeyA : KeyB) + TEXT("|") + (bInOrder ? KeyB : KeyA);
	const float Own = static_cast<float>(FCrc::StrCrc32(*Pair) % 2001) / 1000.f - 1.f;
	return FMath::Clamp(FMath::RoundToInt32(GroupLiking + Own * Spread), -100, 100);
}

bool AedirNpcSides::StepsIn(int32 ToVictim, int32 ToAttacker, int32 CloseFriendAbove)
{
	return ToVictim > CloseFriendAbove && ToAttacker <= CloseFriendAbove;
}

bool AedirNpcSides::Dares(bool bArmed, bool bAttackerArmed, float Aggression, float LeastAggression)
{
	return bArmed || !bAttackerArmed || Aggression >= LeastAggression;
}

bool AedirNpcSides::KeepsToOrder(const FOrderInFight& State)
{
	if (State.bFetching || State.bCalledBack)
	{
		return true;
	}
	switch (State.Order)
	{
	case EAedirNpcOrder::GoingTo:
		return true;
	case EAedirNpcOrder::Waiting:
		return State.FoeFromPostCm > (State.bKeeping ? State.PostReachCm.X : State.PostReachCm.Y);
	case EAedirNpcOrder::Following:
		return State.FoeFromLeaderCm > (State.bKeeping ? State.LeashCm.X : State.LeashCm.Y);
	default:
		return false;
	}
}

namespace
{
	bool SidesIsOut(const AAedirCreature* Body)
	{
		return !IsValid(Body) || !Body->Stats || Body->Stats->IsDead() || Body->Stats->IsDying() || Body->Stats->IsKnockedOut();
	}

	bool SidesIsArmed(const AAedirCreature* Body)
	{
		if (!Body || !Body->Interaction)
		{
			return false;
		}
		const AAedirItemActor* Left = Body->Interaction->GetHeldItem(EAedirHand::Left);
		const AAedirItemActor* Right = Body->Interaction->GetHeldItem(EAedirHand::Right);
		return (Left && Left->ItemClass == EAedirItemClass::Weapon) || (Right && Right->ItemClass == EAedirItemClass::Weapon) || Body->Interaction->FindWaistWeaponSlot() != INDEX_NONE;
	}

	bool SidesAreFighting(const AAedirCreature* One, const AAedirCreature* Other)
	{
		return !SidesIsOut(One) && !SidesIsOut(Other) && ((One->Combat && One->Combat->GetAITarget() == Other) || (Other->Combat && Other->Combat->GetAITarget() == One));
	}

	bool SidesIsUnseen(const AAedirCreature* Body)
	{
		static const IConsoleVariable* NotSeen = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.NotSeen"));
		return NotSeen && NotSeen->GetInt() != 0 && Body && Body->IsPlayerControlled();
	}
}

FString AAedirNpc::GetPersonKey(const AAedirCreature* Person)
{
	if (const AAedirNpc* Npc = Cast<AAedirNpc>(Person))
	{
		return TEXT("Npc:") + (Npc->NpcName.IsEmpty() ? Npc->GetName() : Npc->NpcName.ToString());
	}
	const APlayerController* Controller = Person ? Cast<APlayerController>(Person->GetController()) : nullptr;
	return Controller ? UAedirSaveSubsystem::MakePlayerKey(Controller) : FString();
}

int32 AAedirNpc::GetRelationshipTo(const AAedirCreature* Other) const
{
	if (!Other || Other == this)
	{
		return 100;
	}
	// The one it follows is its friend for as long as it follows.
	if (Role_Npc == EAedirNpcRole::Follower && Order != EAedirNpcOrder::Routine && Leader == Other)
	{
		return 100;
	}
	const FString Key = GetPersonKey(Other);
	const int32 Earned = Key.IsEmpty() ? 0 : GetRelationship(Key);
	if (Other->IsPlayerControlled())
	{
		return Earned;
	}
	const UAedirGroupSettings* Settings = GetDefault<UAedirGroupSettings>();
	float GroupLiking = Settings->NeutralLiking;
	if (Other->GroupId == GroupId && !GroupId.IsNone())
	{
		GroupLiking = Settings->SameGroupLiking;
	}
	else
	{
		const EAedirRelation Relation = GetRelationTo(Other);
		GroupLiking = Relation == EAedirRelation::Ally ? Settings->AllyLiking : Relation == EAedirRelation::Enemy ? Settings->EnemyLiking : Settings->NeutralLiking;
	}
	return FMath::Clamp(AedirNpcSides::BaseLiking(GroupLiking, Settings->PersonalLikingSpread, GetPersonKey(this), Key) + Earned, -100, 100);
}

void AAedirNpc::SetRelationshipTo(const AAedirCreature* Other, int32 Value)
{
	const FString Key = GetPersonKey(Other);
	if (HasAuthority() && Other && Other != this && !Key.IsEmpty())
	{
		ChangeRelationship(Key, FMath::Clamp(Value, -100, 100) - GetRelationshipTo(Other));
	}
}

bool AAedirNpc::IsCloseFriendOf(const AAedirCreature* Other) const
{
	return Other && Other != this && GetRelationshipTo(Other) > CloseFriendAbove;
}

void AAedirNpc::TellWitnesses(AAedirCreature* Victim, AAedirCreature* Attacker)
{
	if (!Victim || !Attacker || Victim == Attacker || !Victim->HasAuthority() || SidesIsUnseen(Attacker) || (Attacker->Gesture && Attacker->Gesture->HasGivenUp()))
	{
		return;
	}
	// Beating a dummy is no fight, nor is a blow meant for someone else that caught one of its own side.
	const bool bPerson = Victim->IsPlayerControlled() || Victim->IsA<AAedirNpc>();
	const bool bMeant = Attacker->IsPlayerControlled() || !Attacker->IsFriendOf(Victim) || (Attacker->Combat && Attacker->Combat->GetAITarget() == Victim);
	if (!bPerson || !bMeant)
	{
		return;
	}
	const bool bAttackerArmed = SidesIsArmed(Attacker);
	for (AAedirCreature* Body : UAedirBodyList::Of(Victim->GetWorld()))
	{
		AAedirNpc* Witness = Cast<AAedirNpc>(Body);
		if (!Witness || Witness == Victim || Witness == Attacker || !Witness->Combat || SidesIsOut(Witness) || (Witness->Gesture && Witness->Gesture->AreHandsUp())
			|| FVector::DistSquared(Witness->GetActorLocation(), Victim->GetActorLocation()) > FMath::Square(Witness->RallyRangeCm))
		{
			continue;
		}
		const bool bGuardsLeader = Witness->Role_Npc == EAedirNpcRole::Follower && Witness->Order != EAedirNpcOrder::Routine && Witness->Leader == Victim;
		// A follower keeps an eye on the one it follows; anyone else has to see or hear it.
		if (!bGuardsLeader && !Witness->Combat->CanNotice(Victim) && !Witness->Combat->CanNotice(Attacker))
		{
			continue;
		}
		const int32 ToVictim = Witness->GetRelationshipTo(Victim);
		const int32 ToAttacker = Witness->GetRelationshipTo(Attacker);
		if (AedirNpcSides::StepsIn(ToVictim, ToAttacker, Witness->CloseFriendAbove)
			&& (bGuardsLeader || AedirNpcSides::Dares(SidesIsArmed(Witness), bAttackerArmed, Witness->Aggression, Witness->UnarmedRallyAggression)))
		{
			UE_CLOG(Witness->Combat->GetAITarget() != Attacker && !Witness->Combat->IsDefending(Witness->GetWorld()->GetTimeSeconds()), LogAedir, Log, TEXT("[NpcSide] %s steps in for %s against %s (relations %d and %d)"), *Witness->GetName(), *Victim->GetName(), *Attacker->GetName(), ToVictim, ToAttacker);
			bGuardsLeader ? Witness->Combat->DefendAgainst(Attacker, Victim) : Witness->Combat->SetAIGrudge(Attacker);
		}
		else if (!Witness->Combat->HasAITarget() && !SidesIsUnseen(Victim))
		{
			Witness->WatchFight(Victim, Attacker);
		}
	}
}

bool AAedirNpc::LeavesFightAlone(AAedirCreature* Foe)
{
	// Only for those whose trade is not fighting: a bandit falls on whom it will, a follower fights beside its leader.
	if (Role_Npc != EAedirNpcRole::Neutral || !Foe || !Foe->Combat)
	{
		return false;
	}
	AAedirCreature* Fought = Foe->Combat->GetAITarget();
	if (Fought == this)
	{
		return false;
	}
	if (Fought && AedirNpcSides::StepsIn(GetRelationshipTo(Fought), GetRelationshipTo(Foe), CloseFriendAbove)
		&& AedirNpcSides::Dares(SidesIsArmed(this), SidesIsArmed(Foe), Aggression, UnarmedRallyAggression))
	{
		return false;
	}
	if (Fought && !SidesIsUnseen(Fought) && !IsWatchingFight() && Combat && !Combat->HasAITarget()
		&& FVector::DistSquared(Foe->GetActorLocation(), GetActorLocation()) <= FMath::Square(RallyRangeCm) && Combat->CanNotice(Foe))
	{
		WatchFight(Foe, Fought);
	}
	return true;
}

void AAedirNpc::WatchFight(AAedirCreature* One, AAedirCreature* Other)
{
	const UWorld* World = GetWorld();
	if (!World || WatchFightSeconds <= 0.f)
	{
		return;
	}
	UE_CLOG(!IsWatchingFight(), LogAedir, Log, TEXT("[NpcSide] %s stops to watch %s and %s (relations %d and %d)"), *GetName(), *GetNameSafe(One), *GetNameSafe(Other), GetRelationshipTo(One), GetRelationshipTo(Other));
	WatchedFighters[0] = One;
	WatchedFighters[1] = Other;
	WatchUntil = World->GetTimeSeconds() + WatchFightSeconds;
}

bool AAedirNpc::IsWatchingFight() const
{
	return GetWatchedFighter() != nullptr;
}

AAedirCreature* AAedirNpc::GetWatchedFighter() const
{
	const UWorld* World = GetWorld();
	if (!World || World->GetTimeSeconds() >= WatchUntil || (Order != EAedirNpcOrder::Routine && Order != EAedirNpcOrder::Waiting) || bFetchOrdered || (Combat && Combat->HasAITarget()))
	{
		return nullptr;
	}
	// The nearer of the two, one still in the fight before one out of it.
	AAedirCreature* One = WatchedFighters[0].Get();
	AAedirCreature* Other = WatchedFighters[1].Get();
	if (!One || !Other)
	{
		return One ? One : Other;
	}
	if (SidesIsOut(One) != SidesIsOut(Other))
	{
		return SidesIsOut(One) ? Other : One;
	}
	return FVector::DistSquared(One->GetActorLocation(), GetActorLocation()) <= FVector::DistSquared(Other->GetActorLocation(), GetActorLocation()) ? One : Other;
}

bool AAedirNpc::UpdateWatching(float DeltaSeconds)
{
	const AAedirCreature* Fighter = GetWatchedFighter();
	if (!Fighter)
	{
		return false;
	}
	const FVector Here = GetActorLocation();
	if (FVector::DistSquared(Fighter->GetActorLocation(), Here) > FMath::Square(RallyRangeCm))
	{
		WatchUntil = 0.0;
		return false;
	}
	// Watched on for as long as the two go at each other, and a little after.
	const AAedirCreature* One = WatchedFighters[0].Get();
	const AAedirCreature* Other = WatchedFighters[1].Get();
	if (One && Other && SidesAreFighting(One, Other))
	{
		WatchUntil = FMath::Max(WatchUntil, GetWorld()->GetTimeSeconds() + WatchAfterFightSeconds);
	}
	if (FetchItem)
	{
		ClearFetch();
	}
	SetWantsToRun(false);
	MoveLocal(FVector2D::ZeroVector);
	const FVector Middle = One && Other ? (One->GetActorLocation() + Other->GetActorLocation()) * 0.5 : Fighter->GetActorLocation();
	TurnBodyTo(static_cast<float>((Middle - Here).Rotation().Yaw), DeltaSeconds, WatchTurnSpeed);
	return true;
}

bool AAedirNpc::UpdateOrderInFight(float DeltaSeconds)
{
	const AAedirCreature* Foe = Combat ? Combat->GetAITarget() : nullptr;
	if (!Foe || Role_Npc != EAedirNpcRole::Follower || Order == EAedirNpcOrder::Routine)
	{
		bKeepsOrder = false;
		return false;
	}
	if (!bHasPost && Order == EAedirNpcOrder::Waiting)
	{
		SetPost(GetActorLocation());
	}
	const FVector FoeAt = Foe->GetActorLocation();
	AedirNpcSides::FOrderInFight State;
	State.Order = Order;
	State.bFetching = bFetchOrdered && FetchItem != nullptr;
	if (bCalledBack && (Order != EAedirNpcOrder::Following || !IsValid(Leader) || FVector::Dist2D(Leader->GetActorLocation(), GetActorLocation()) <= CalledBackNearCm))
	{
		bCalledBack = false;
	}
	State.bCalledBack = bCalledBack;
	State.bKeeping = bKeepsOrder;
	State.FoeFromPostCm = static_cast<float>(FVector::Dist2D(FoeAt, PostLocation));
	State.FoeFromLeaderCm = IsValid(Leader) ? static_cast<float>(FVector::Dist2D(FoeAt, Leader->GetActorLocation())) : 0.f;
	State.PostReachCm = FollowerPostReachCmMinMax;
	State.LeashCm = FollowerLeashCmMinMax;
	const bool bKeep = AedirNpcSides::KeepsToOrder(State);
	UE_CLOG(bKeep != bKeepsOrder, LogAedir, Log, TEXT("[NpcOrder] %s %s (order %d, called back %d, fetching %d; %s is %.0f cm from its post, %.0f from its leader)"), *GetName(), bKeep ? TEXT("keeps to its order") : TEXT("takes up the fight"),
		static_cast<int32>(Order), State.bCalledBack ? 1 : 0, State.bFetching ? 1 : 0, *Foe->GetName(), State.FoeFromPostCm, State.FoeFromLeaderCm);
	bKeepsOrder = bKeep;
	if (!bKeep)
	{
		return false;
	}
	Combat->SetAIStandAside(true);
	bFightLoot = false;
	if (State.bFetching)
	{
		UpdateFetch(DeltaSeconds);
		return true;
	}
	UpdateOrders(DeltaSeconds);
	// At its post it stands facing the foe.
	if (Order == EAedirNpcOrder::Waiting && FVector::Dist2D(GetActorLocation(), PostLocation) <= FollowerPostSlackCm)
	{
		TurnBodyTo(static_cast<float>((FoeAt - GetActorLocation()).Rotation().Yaw), DeltaSeconds, WatchTurnSpeed);
	}
	return true;
}

void AAedirNpc::SetPost(const FVector& Where)
{
	PostLocation = Where;
	bHasPost = true;
}

bool AAedirNpc::MayRearm() const
{
	const AAedirItemActor* Weapon = OwnWeapon.Get();
	return Weapon && UnarmedSeconds < RearmMostSeconds && AAedirItemActor::IsPickable(Weapon) && !ItemsGivenUp.Contains(OwnWeapon)
		&& FVector::Dist2D(Weapon->GetBoundsCenterWorld(), GetActorLocation()) <= RearmReachCm;
}

void AAedirNpc::UpdateOwnWeapon(float DeltaSeconds)
{
	// The weapon it fights with is remembered, so that one struck or let go out of its hand is known for its own.
	for (const EAedirHand Hand : { EAedirHand::Right, EAedirHand::Left })
	{
		AAedirItemActor* Held = Interaction ? Interaction->GetHeldItem(Hand) : nullptr;
		if (Held && Held->ItemClass == EAedirItemClass::Weapon)
		{
			OwnWeapon = Held;
			UnarmedSeconds = 0.f;
			return;
		}
	}
	UnarmedSeconds += DeltaSeconds;
}

// aedir.NpcSidesCost <rounds>: how long the relation rules take in the world as it stands, for one asking of one body.
static FAutoConsoleCommandWithWorldAndArgs CmdAedirNpcSidesCost(TEXT("aedir.NpcSidesCost"), TEXT("Times the relation rules and the finding of a follower to order: <rounds>."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const int32 Rounds = Args.IsValidIndex(0) ? FMath::Max(FCString::Atoi(*Args[0]), 1) : 200;
		TArray<AAedirNpc*> People;
		const AAedirPlayerCharacter* Player = nullptr;
		for (AAedirCreature* Body : UAedirBodyList::Of(World))
		{
			if (AAedirNpc* Npc = Cast<AAedirNpc>(Body))
			{
				People.Add(Npc);
			}
			else if (!Player)
			{
				Player = Cast<AAedirPlayerCharacter>(Body);
			}
		}
		int64 Asked = 0;
		int64 Sum = 0;
		const double Start = FPlatformTime::Seconds();
		for (int32 Round = 0; Round < Rounds; ++Round)
		{
			for (const AAedirNpc* One : People)
			{
				for (const AAedirNpc* Other : People)
				{
					Sum += One->GetRelationshipTo(Other);
					++Asked;
				}
			}
		}
		const double Relations = FPlatformTime::Seconds() - Start;
		const double Next = FPlatformTime::Seconds();
		for (int32 Round = 0; Player && Round < Rounds; ++Round)
		{
			bool bTapIsHands = false;
			Sum += Player->FindFollowerToOrder(bTapIsHands) ? 1 : 0;
		}
		const double Finding = FPlatformTime::Seconds() - Next;
		UE_LOG(LogAedir, Display, TEXT("[NpcSidesCost] %d people: one relation %.3f us, finding a follower %.3f us (%lld asked, sum %lld)"), People.Num(), Asked > 0 ? Relations * 1e6 / Asked : 0.0, Finding * 1e6 / Rounds, Asked, Sum);
	}));

// aedir.FightSpread: how a fight stands at this moment: how many go at each man, how far they stand from him, and how many
// bodies stand crowded together.
static FAutoConsoleCommandWithWorldAndArgs CmdAedirFightSpread(TEXT("aedir.FightSpread"), TEXT("Logs how many fighters go at each man, their distances and the knots they stand in: [crowd cm]."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const double CrowdCm = Args.IsValidIndex(0) ? FMath::Max(FCString::Atof(*Args[0]), 1.0) : 120.0;
		TArray<const AAedirCreature*> Up;
		for (const AAedirCreature* Body : UAedirBodyList::Of(World))
		{
			if (Body && Body->Combat && !SidesIsOut(Body) && !(Body->Balance && Body->Balance->IsRagdoll()))
			{
				Up.Add(Body);
			}
		}
		TMap<const AAedirCreature*, int32> On;
		TArray<double> FoeCm;
		int32 Nearest = 0;
		for (const AAedirCreature* One : Up)
		{
			const AAedirCreature* Foe = One->Combat->GetAITarget();
			if (!Foe)
			{
				continue;
			}
			On.FindOrAdd(Foe)++;
			const double Cm = FVector::Dist2D(One->GetActorLocation(), Foe->GetActorLocation());
			FoeCm.Add(Cm);
			bool bNearer = false;
			for (const AAedirCreature* Other : Up)
			{
				bNearer |= Other != Foe && Other != One && One->GetRelationTo(Other) == EAedirRelation::Enemy && FVector::Dist2D(One->GetActorLocation(), Other->GetActorLocation()) < Cm;
			}
			Nearest += bNearer ? 0 : 1;
		}
		// Bodies within the crowding distance of one another, one to the next, make one knot.
		TArray<int32> Knot;
		Knot.Init(INDEX_NONE, Up.Num());
		int32 Pressed = 0;
		int32 Largest = 0;
		for (int32 First = 0; First < Up.Num(); ++First)
		{
			for (int32 Other = First + 1; Other < Up.Num(); ++Other)
			{
				Pressed += FVector::Dist2D(Up[First]->GetActorLocation(), Up[Other]->GetActorLocation()) < CrowdCm ? 1 : 0;
			}
			if (Knot[First] != INDEX_NONE)
			{
				continue;
			}
			TArray<int32> Open = { First };
			Knot[First] = First;
			int32 Size = 0;
			while (!Open.IsEmpty())
			{
				const int32 At = Open.Pop();
				++Size;
				for (int32 Other = 0; Other < Up.Num(); ++Other)
				{
					if (Knot[Other] == INDEX_NONE && FVector::Dist2D(Up[At]->GetActorLocation(), Up[Other]->GetActorLocation()) < CrowdCm)
					{
						Knot[Other] = First;
						Open.Add(Other);
					}
				}
			}
			Largest = FMath::Max(Largest, Size);
		}
		int32 By[5] = { 0, 0, 0, 0, 0 };
		for (const TPair<const AAedirCreature*, int32>& Pair : On)
		{
			By[FMath::Min(Pair.Value, 5) - 1]++;
		}
		FoeCm.Sort();
		UE_LOG(LogAedir, Display, TEXT("[FightSpread] t %.1f: %d up, %d fighting; men with 1/2/3/4/5+ on them %d/%d/%d/%d/%d; %d on the nearest foe; foe at %.0f/%.0f/%.0f cm (least, middle, most); %d pairs nearer than %.0f cm, largest knot %d"),
			World ? World->GetTimeSeconds() : 0.0, Up.Num(), FoeCm.Num(), By[0], By[1], By[2], By[3], By[4], Nearest, FoeCm.IsEmpty() ? 0.0 : FoeCm[0], FoeCm.IsEmpty() ? 0.0 : FoeCm[FoeCm.Num() / 2], FoeCm.IsEmpty() ? 0.0 : FoeCm.Last(), Pressed, CrowdCm, Largest);
	}));
