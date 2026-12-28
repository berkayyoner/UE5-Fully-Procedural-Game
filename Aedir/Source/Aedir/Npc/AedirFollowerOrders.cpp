#include "Player/AedirPlayerCharacter.h"

#include "Aedir.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Items/AedirInteractionComponent.h"
#include "Npc/AedirNpc.h"
#include "UI/AedirMenuSubsystem.h"

// The right hand's key on a follower: a tap talks, held it opens the orders alone. Anywhere else the key is the hand's.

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
	// An item looked at comes before the follower behind it.
	if (Interaction && Interaction->GetHighlightedItem())
	{
		return false;
	}
	AAedirNpc* Npc = Cast<AAedirNpc>(FindLookTarget(FollowerOrderRangeCm));
	if (!Npc || Npc->Role_Npc != EAedirNpcRole::Follower || !Npc->CanTalkTo(this))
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
