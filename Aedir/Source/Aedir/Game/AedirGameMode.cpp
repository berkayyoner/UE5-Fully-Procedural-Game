#include "Game/AedirGameMode.h"

#include "Aedir.h"
#include "Game/AedirWorldDirector.h"
#include "Game/AedirVillage.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Net/AedirSaveSubsystem.h"
#include "Net/AedirSessionSubsystem.h"
#include "TimerManager.h"
#include "HUD/AedirHUD.h"
#include "Player/AedirPlayerCharacter.h"

AAedirGameMode::AAedirGameMode()
{
	DefaultPawnClass = AAedirPlayerCharacter::StaticClass();
	HUDClass = AAedirHUD::StaticClass();
}

void AAedirGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	UAedirSessionSubsystem* Sessions = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAedirSessionSubsystem>() : nullptr;
	bLeavingForTitleScreen = Sessions && Sessions->ShouldOpenTitleScreenFirst(GetWorld());
}

void AAedirGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);

	if (ErrorMessage.IsEmpty() && GetNumPlayers() >= MaxCoopPlayers)
	{
		ErrorMessage = TEXT("Server full");
		UE_LOG(LogAedir, Warning, TEXT("Rejected connection from %s: server full (%d/%d)"), *Address, GetNumPlayers(), MaxCoopPlayers);
	}
}

void AAedirGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	if (bLeavingForTitleScreen)
	{
		return;
	}

	Super::HandleStartingNewPlayer_Implementation(NewPlayer);

	UE_LOG(LogAedir, Log, TEXT("Player joined: %s (%d players)"), *GetNameSafe(NewPlayer), GetNumPlayers());
}

void AAedirGameMode::StartPlay()
{
	Super::StartPlay();

	// The editor's Simulate has no player to show the title screen to, so its world is filled as usual.
	if (bLeavingForTitleScreen && !GetWorld()->GetFirstPlayerController())
	{
		bLeavingForTitleScreen = false;
	}

	// The title screen opens on the next frame, once this world has finished starting.
	if (bLeavingForTitleScreen)
	{
		GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (UAedirSessionSubsystem* Sessions = GetGameInstance()->GetSubsystem<UAedirSessionSubsystem>())
			{
				Sessions->OpenTitleScreen();
			}
		}));
		return;
	}

	AedirWorldDirector::PopulateTestMap(GetWorld());
	AedirWorldDirector::PopulateNatureMap(GetWorld());
	AedirWorldDirector::AddScenery(GetWorld());
	AedirWorldDirector::LayOutDemoArmoury(GetWorld());

	// The demo's village and its pen beside the camp; the player starts in the pen.
	if (GetNetMode() != NM_Client && GetWorld()->GetMapName().Contains(TEXT("Lvl_AedirTest")))
	{
		for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
		{
			if (UAedirVillageSubsystem* Village = GetWorld()->GetSubsystem<UAedirVillageSubsystem>())
			{
				Village->BuildVillage(It->GetActorLocation(), It->GetActorRotation().Yaw);
			}
			break;
		}
	}

	// A save chosen on the title screen is read once the host stands in the world.
	UAedirSaveSubsystem* Saves = GetGameInstance()->GetSubsystem<UAedirSaveSubsystem>();
	if (Saves && !Saves->PendingLoadSlot.IsEmpty())
	{
		FTimerHandle LoadTimer;
		GetWorldTimerManager().SetTimer(LoadTimer, FTimerDelegate::CreateWeakLambda(this, [Saves]()
		{
			const FString Slot = Saves->PendingLoadSlot;
			Saves->PendingLoadSlot.Reset();
			Saves->LoadWorld(Slot);
		}), 0.3f, false);
	}
}

void AAedirGameMode::Logout(AController* Exiting)
{
	Super::Logout(Exiting);

	UE_LOG(LogAedir, Log, TEXT("Player left: %s (%d players)"), *GetNameSafe(Exiting), GetNumPlayers());
}
