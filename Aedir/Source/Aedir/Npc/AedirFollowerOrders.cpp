#include "Player/AedirPlayerCharacter.h"

#include "Aedir.h"
#include "Combat/AedirCombatComponent.h"
#include "Creature/AedirBodyList.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Npc/AedirNpc.h"
#include "UI/AedirMenuSubsystem.h"

// The right hand's key on a follower: a tap talks, held it opens the orders alone. Anywhere else the key is the hand's.

AAedirNpc* AAedirPlayerCharacter::FindFollowerToOrder(bool& bOutTapIsHands) const
{
	bOutTapIsHands = false;
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	UWorld* World = GetWorld();
	if (!PlayerController || !World)
	{
		return nullptr;
	}
	// An item looked at is taken with a tap, but for what the follower itself has about it.
	const AAedirItemActor* Item = Interaction ? Interaction->GetHighlightedItem() : nullptr;
	const AAedirNpc* ItemHolder = Item ? Cast<AAedirNpc>(Item->Holder) : nullptr;
	const bool bForItem = Item && !(ItemHolder && ItemHolder->Role_Npc == EAedirNpcRole::Follower);
	const auto TakesOrder = [this](const AAedirNpc* Npc) { return Npc && Npc->Role_Npc == EAedirNpcRole::Follower && Npc->CanTalkTo(this); };
	if (AAedirNpc* Looked = Cast<AAedirNpc>(FindLookTarget(FollowerOrderRangeCm)); TakesOrder(Looked))
	{
		bOutTapIsHands = bForItem;
		return Looked;
	}

	// In a fight somebody is often in the way, and one right beside the player is never in the middle of the view: the one
	// best in line for its nearness is meant. The camera is behind the body, so whichever of the two sees it straighter counts.
	FVector Eye;
	FRotator View;
	PlayerController->GetPlayerViewPoint(Eye, View);
	bool bFight = false;
	for (const AAedirCreature* Body : UAedirBodyList::Of(World))
	{
		bFight = bFight || (Body && Body->Combat && Body->Combat->GetAITarget() == this);
	}
	const bool bHolds = Interaction && Interaction->GetHeldItem(EAedirHand::Right);
	const FVector Ahead = FRotator(0.0, View.Yaw, 0.0).Vector();
	const FVector Here = GetActorLocation();
	const auto Off = [&Ahead](const FVector& From, const FVector& To)
	{
		return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Ahead, (To - From).GetSafeNormal2D()), -1.0, 1.0)));
	};
	AAedirNpc* Best = nullptr;
	double BestShare = 1.0;
	double BestOff = 0.0;
	for (AAedirCreature* Body : UAedirBodyList::Of(World))
	{
		AAedirNpc* Npc = Cast<AAedirNpc>(Body);
		if (!TakesOrder(Npc) || (bHolds && !bFight && !Npc->IsFighting()))
		{
			continue;
		}
		const FVector There = Npc->GetActorLocation();
		const double Distance = FVector::Dist(Here, There);
		if (Distance > FollowerOrderRangeCm)
		{
			continue;
		}
		const double Far = FMath::Clamp((Distance - FollowerNearCm) / FMath::Max(FollowerOrderRangeCm - FollowerNearCm, 1.f), 0.0, 1.0);
		const double Allowed = FMath::Lerp(FollowerLookDegreesMinMax.Y, FollowerLookDegreesMinMax.X, Far);
		const double Degrees = FMath::Min(Off(Eye, There), Off(Here, There));
		const double Share = Degrees / FMath::Max(Allowed, 0.1);
		if (Share > BestShare)
		{
			continue;
		}
		// Not through a wall; bodies in between do not matter.
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirFollowerToOrder), false, this);
		Params.AddIgnoredActor(Npc);
		if (Distance > FollowerNearCm && World->LineTraceSingleByObjectType(Hit, GetPawnViewLocation(), Npc->GetPawnViewLocation(), FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			continue;
		}
		Best = Npc;
		BestShare = Share;
		BestOff = Degrees;
	}
	if (Best)
	{
		bOutTapIsHands = bForItem || BestOff > FollowerTapDegrees || !(bFight || Best->IsFighting());
	}
	return Best;
}

bool AAedirPlayerCharacter::PressFollowerKey()
{
	FollowerKeyNpc.Reset();
	if (IsMenuOpen() || IsCharacterCreationOpen())
	{
		return false;
	}
	// Showing a follower the way, this key points the place out as the talk key does.
	if (PointingNpc.IsValid())
	{
		HandleTalkPressed();
		return true;
	}
	AAedirNpc* Npc = FindFollowerToOrder(bFollowerTapIsHands);
	if (!Npc)
	{
		return false;
	}
	FollowerKeyNpc = Npc;
	FollowerKeySeconds = 0.f;
	return true;
}

bool AAedirPlayerCharacter::ReleaseFollowerKey()
{
	AAedirNpc* Npc = FollowerKeyNpc.Get();
	if (!Npc)
	{
		return false;
	}
	FollowerKeyNpc.Reset();
	if (bFollowerTapIsHands)
	{
		HandleHandPressed(EAedirHand::Right);
		HandleHandReleased(EAedirHand::Right);
		return true;
	}
	OpenFollowerMenu(Npc, false);
	return true;
}

void AAedirPlayerCharacter::UpdateFollowerKey(float DeltaSeconds)
{
	const ULocalPlayer* Local = GetController<APlayerController>() ? GetController<APlayerController>()->GetLocalPlayer() : nullptr;
	if (UAedirMenuSubsystem* Menus = Local ? Local->GetSubsystem<UAedirMenuSubsystem>() : nullptr)
	{
		Menus->UpdateDialogue();
	}
	AAedirNpc* Npc = FollowerKeyNpc.Get();
	if (!Npc)
	{
		return;
	}
	FollowerKeySeconds += DeltaSeconds;
	if (FollowerKeySeconds >= FollowerOrderHoldSeconds)
	{
		FollowerKeyNpc.Reset();
		OpenFollowerMenu(Npc, true);
	}
}

void AAedirPlayerCharacter::OpenFollowerMenu(AAedirNpc* Npc, bool bOrdersOnly)
{
	const ULocalPlayer* Local = GetController<APlayerController>() ? GetController<APlayerController>()->GetLocalPlayer() : nullptr;
	UAedirMenuSubsystem* Menus = Local ? Local->GetSubsystem<UAedirMenuSubsystem>() : nullptr;
	if (Menus && !IsMenuOpen() && Npc->CanTalkTo(this))
	{
		UE_LOG(LogAedir, Log, TEXT("[Orders] %s: the %s opened, in a fight %d"), *Npc->NpcName.ToString(), bOrdersOnly ? TEXT("orders") : TEXT("talk"), Npc->IsFighting() ? 1 : 0);
		Menus->OpenDialogue(Npc, bOrdersOnly);
	}
}
