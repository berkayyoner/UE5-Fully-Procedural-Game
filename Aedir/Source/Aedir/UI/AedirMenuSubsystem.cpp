#include "UI/AedirMenuSubsystem.h"

#include "Audio/AedirUISoundSubsystem.h"

#include "Player/AedirPlayerCharacter.h"
#include "UI/SAedirDialogue.h"
#include "UI/SAedirMainMenu.h"

#include "Creature/AedirCreature.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EngineUtils.h"
#include "Creature/AedirStatsComponent.h"
#include "Npc/AedirNpc.h"
#include "Weather/AedirWeatherManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Player/AedirPlayerCharacter.h"
#include "Travel/AedirTravelSubsystem.h"
#include "UI/SAedirCharacterCreation.h"
#include "UI/SAedirMap.h"
#include "UI/SAedirMenu.h"
#include "UI/SAedirPauseMenu.h"
#include "UI/SAedirRadialMenu.h"
#include "UObject/UObjectGlobals.h"
#include "Framework/Application/SlateApplication.h"

namespace
{
	constexpr int32 MenuZOrder = 100;
	// Where the view stands while talking: behind and beside the speaker's own head, looking at the other's face.
	constexpr float DialogueCameraBackCm = 70.f;
	constexpr float DialogueCameraSideCm = 38.f;
	constexpr float DialogueCameraUpCm = 6.f;
	constexpr float DialogueCameraFov = 55.f;
	constexpr float DialogueCameraBlendSeconds = 0.45f;
	// The aim falls a little below the face, so the face sits a little above the middle of the screen, as in Skyrim.
	constexpr float DialogueCameraAimDownCm = 6.f;
	// The head bone sits at the base of the skull; the face is this much above it.
	constexpr float DialogueFaceAboveHeadCm = 7.f;
	constexpr int32 MenuInventoryCategory = 0;
	constexpr int32 MenuMagicCategory = 1;
	constexpr int32 MenuSkillsCategory = 2;
	constexpr int32 MenuMapCategory = 3;
	constexpr int32 MenuJournalCategory = 4;

	UAedirTravelSubsystem* MenuGetTravel(const ULocalPlayer* LocalPlayer)
	{
		return LocalPlayer ? LocalPlayer->GetSubsystem<UAedirTravelSubsystem>() : nullptr;
	}

	// True while one menu is closed only to open another in its place: the old one closes without a sound.
	bool bMenuSwitching = false;

	void MenuSound(const ULocalPlayer* LocalPlayer, EAedirUISound Sound)
	{
		if (!bMenuSwitching)
		{
			UAedirUISoundSubsystem::Play(LocalPlayer ? LocalPlayer->GetWorld() : nullptr, Sound);
		}
	}
}

APlayerController* UAedirMenuSubsystem::PrepareToOpen()
{
	if (CreationWidget.IsValid())
	{
		return nullptr;
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const UAedirTravelSubsystem* Travel = MenuGetTravel(LocalPlayer);
	if (Travel && Travel->IsTravelling())
	{
		return nullptr;
	}

	APlayerController* PlayerController = LocalPlayer ? LocalPlayer->GetPlayerController(LocalPlayer->GetWorld()) : nullptr;
	if (!PlayerController || !GEngine || !GEngine->GameViewport)
	{
		return nullptr;
	}

	bMenuSwitching = true;
	CloseMenu();
	bMenuSwitching = false;
	return PlayerController;
}

void UAedirMenuSubsystem::OpenMenu(int32 StartCategory)
{
	if (StartCategory == MenuMapCategory)
	{
		OpenMap();
	}
	else if (StartCategory == MenuJournalCategory)
	{
		if (!PauseWidget.IsValid())
		{
			OpenPauseMenu(1);
		}
		else
		{
			PauseWidget->SetTab(1);
		}
	}
	else if (MenuWidget.IsValid())
	{
		if (MenuWidget->GetCategory() != StartCategory)
		{
			MenuSound(GetLocalPlayer(), EAedirUISound::MenuTab);
		}
		MenuWidget->SetCategory(StartCategory);
	}
	else
	{
		OpenCategoryMenu(StartCategory);
	}
}

void UAedirMenuSubsystem::OpenCategoryMenu(int32 StartCategory)
{
	APlayerController* PlayerController = PrepareToOpen();
	if (!PlayerController)
	{
		return;
	}

	AAedirCreature* Creature = Cast<AAedirCreature>(PlayerController->GetPawn());

	MenuWidget = SNew(SAedirMenu)
		.Creature(TWeakObjectPtr<AAedirCreature>(Creature))
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAedirMenuSubsystem::CloseMenu));
	MenuWidget->SetCategory(StartCategory);
	GEngine->GameViewport->AddViewportWidgetContent(MenuWidget.ToSharedRef(), MenuZOrder);
	MenuSound(GetLocalPlayer(), StartCategory == MenuInventoryCategory ? EAedirUISound::InventoryOpen : EAedirUISound::MenuOpen);

	BeginUIMode(PlayerController, MenuWidget.ToSharedRef());

	if (Creature)
	{
		Creature->MoveLocal(FVector2D::ZeroVector);
	}
}

void UAedirMenuSubsystem::OpenRadialMenu()
{
	APlayerController* PlayerController = PrepareToOpen();
	if (!PlayerController)
	{
		return;
	}

	RadialWidget = SNew(SAedirRadialMenu)
		.OnChosen(FAedirRadialChosen::CreateUObject(this, &UAedirMenuSubsystem::HandleRadialChosen))
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAedirMenuSubsystem::CloseMenu));
	GEngine->GameViewport->AddViewportWidgetContent(RadialWidget.ToSharedRef(), MenuZOrder);
	MenuSound(GetLocalPlayer(), EAedirUISound::MenuOpen);

	BeginUIMode(PlayerController, RadialWidget.ToSharedRef());

	if (AAedirCreature* Creature = Cast<AAedirCreature>(PlayerController->GetPawn()))
	{
		Creature->MoveLocal(FVector2D::ZeroVector);
	}
}

void UAedirMenuSubsystem::OpenPauseMenu(int32 StartTab)
{
	APlayerController* PlayerController = PrepareToOpen();
	if (!PlayerController)
	{
		return;
	}

	PauseWidget = SNew(SAedirPauseMenu)
		.World(TWeakObjectPtr<UWorld>(PlayerController->GetWorld()))
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAedirMenuSubsystem::CloseMenu));
	PauseWidget->SetTab(StartTab);
	GEngine->GameViewport->AddViewportWidgetContent(PauseWidget.ToSharedRef(), MenuZOrder);
	// The journal opens as a book.
	MenuSound(GetLocalPlayer(), StartTab == static_cast<int32>(EAedirPauseTab::Journal) ? EAedirUISound::BookOpen : EAedirUISound::MenuOpen);

	BeginUIMode(PlayerController, PauseWidget.ToSharedRef());

	if (AAedirCreature* Creature = Cast<AAedirCreature>(PlayerController->GetPawn()))
	{
		Creature->MoveLocal(FVector2D::ZeroVector);
	}
}

void UAedirMenuSubsystem::OpenMap()
{
	APlayerController* PlayerController = PrepareToOpen();
	if (!PlayerController)
	{
		return;
	}

	AAedirCreature* Creature = Cast<AAedirCreature>(PlayerController->GetPawn());

	MapWidget = SNew(SAedirMap)
		.Creature(TWeakObjectPtr<AAedirCreature>(Creature))
		.OnQueryTravel(FAedirMapTravelQuery::CreateUObject(this, &UAedirMenuSubsystem::HandleMapTravelQuery))
		.OnTravel(FAedirMapTravelConfirmed::CreateUObject(this, &UAedirMenuSubsystem::HandleMapTravel))
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAedirMenuSubsystem::CloseMenu));
	GEngine->GameViewport->AddViewportWidgetContent(MapWidget.ToSharedRef(), MenuZOrder);
	// The map is a sheet of parchment unrolled.
	MenuSound(GetLocalPlayer(), EAedirUISound::ScrollOpen);

	BeginUIMode(PlayerController, MapWidget.ToSharedRef());

	if (Creature)
	{
		Creature->MoveLocal(FVector2D::ZeroVector);
	}
}

void UAedirMenuSubsystem::OpenDialogue(AAedirNpc* Npc, bool bOrdersOnly)
{
	APlayerController* PlayerController = PrepareToOpen();
	if (!PlayerController || !Npc)
	{
		return;
	}

	AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(PlayerController->GetPawn());
	DialogueWidget = SNew(SAedirDialogue)
		.Npc(TWeakObjectPtr<AAedirNpc>(Npc))
		.Player(TWeakObjectPtr<AAedirPlayerCharacter>(Player))
		.OrdersOnly(bOrdersOnly)
		.OnClose(FSimpleDelegate::CreateUObject(this, &UAedirMenuSubsystem::CloseMenu));
	GEngine->GameViewport->AddViewportWidgetContent(DialogueWidget.ToSharedRef(), MenuZOrder);

	// The whole world runs on, a fight too.
	BeginUIMode(PlayerController, DialogueWidget.ToSharedRef(), false);

	if (Player)
	{
		Player->MoveLocal(FVector2D::ZeroVector);
		DialogueNpc = Npc;
		// The orders alone are given at a glance: the view stays the player's own and the follower goes on with what it does.
		if (bOrdersOnly)
		{
			return;
		}
		// The view turns to the one spoken to.
		const FRotator Toward = (Npc->GetPawnViewLocation() - Player->GetPawnViewLocation()).Rotation();
		PlayerController->SetControlRotation(FRotator(FMath::Clamp(Toward.Pitch, -20.f, 20.f), Toward.Yaw, 0.f));
		Npc->BeginConversation(Player);
		Npc->Speak(Npc->GetGreeting(Player));
		// In a fight the view stays behind the player, who may have to break off and defend themself.
		if (Npc->IsFighting())
		{
			return;
		}

		// As in Skyrim the view comes in over the shoulder onto the face of the one spoken to.
		// The face itself, wherever the head is, not where the eyes would be on a body of standard height.
		const USkeletalMeshComponent* NpcBody = Npc->GetMesh();
		const FVector NpcFace = NpcBody && NpcBody->GetBoneIndex(TEXT("head")) != INDEX_NONE ? NpcBody->GetBoneLocation(TEXT("head")) + FVector(0.f, 0.f, DialogueFaceAboveHeadCm) : Npc->GetPawnViewLocation();
		const FVector Mine = Player->GetPawnViewLocation();
		const FVector Facing = (NpcFace - Mine).GetSafeNormal2D();
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Facing);
		const FVector CameraAt = Mine - Facing * DialogueCameraBackCm + Side * DialogueCameraSideCm + FVector(0.f, 0.f, DialogueCameraUpCm);
		// The face sits in the middle of the view, a little above it, as in Skyrim.
		const FVector LookAt = NpcFace - FVector(0.f, 0.f, DialogueCameraAimDownCm);
		if (ACameraActor* Camera = GetWorld()->SpawnActor<ACameraActor>(CameraAt, (LookAt - CameraAt).Rotation()))
		{
			Camera->GetCameraComponent()->SetFieldOfView(DialogueCameraFov);
			Camera->GetCameraComponent()->bConstrainAspectRatio = false;
			DialogueCamera = Camera;
			PlayerController->SetViewTargetWithBlend(Camera, DialogueCameraBlendSeconds, VTBlend_EaseInOut, 2.f);
		}
	}
}

void UAedirMenuSubsystem::UpdateDialogue()
{
	// The world runs on through a talk: one of the two dead, down or turned on the other ends it.
	const ULocalPlayer* Local = GetLocalPlayer();
	const APlayerController* Controller = DialogueWidget.IsValid() && Local ? Local->GetPlayerController(GetWorld()) : nullptr;
	const AAedirPlayerCharacter* Player = Controller ? Cast<AAedirPlayerCharacter>(Controller->GetPawn()) : nullptr;
	if (Player && (!DialogueNpc.IsValid() || !DialogueNpc->CanTalkTo(Player) || (Player->Stats && Player->Stats->IsDead())))
	{
		CloseMenu();
	}
}

void UAedirMenuSubsystem::OpenMainMenu()
{
	// Whatever was open when the game went back to the title, the pause menu above all, would sit on top of it and take its keys.
	if (MenuWidget.IsValid() || RadialWidget.IsValid() || PauseWidget.IsValid() || MapWidget.IsValid() || DialogueWidget.IsValid() || CreationWidget.IsValid())
	{
		CloseMenu();
		CloseCharacterCreation();
	}
	bPausedByMenu = false;

	const ULocalPlayer* Local = GetLocalPlayer();
	APlayerController* PlayerController = Local ? Local->GetPlayerController(GetWorld()) : nullptr;
	if (!PlayerController || !GEngine || !GEngine->GameViewport)
	{
		return;
	}

	MainMenuWidget = SNew(SAedirMainMenu)
		.World(TWeakObjectPtr<UWorld>(PlayerController->GetWorld()))
		.OnSettings(FSimpleDelegate::CreateUObject(this, &UAedirMenuSubsystem::OpenMainMenuSettings));
	GEngine->GameViewport->AddViewportWidgetContent(MainMenuWidget.ToSharedRef(), MenuZOrder - 1);

	FInputModeUIOnly InputMode;
	InputMode.SetWidgetToFocus(MainMenuWidget.ToSharedRef());
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PlayerController->SetInputMode(InputMode);
	PlayerController->SetShowMouseCursor(true);
}

void UAedirMenuSubsystem::CloseMainMenu()
{
	if (MainMenuWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(MainMenuWidget.ToSharedRef());
	}
	MainMenuWidget.Reset();
}

void UAedirMenuSubsystem::ChooseMainMenuRow(const FString& Name)
{
	// Over the main menu the settings open in the pause menu's pages; a step then picks a row there.
	if (PauseWidget.IsValid())
	{
		PauseWidget->ChooseRowNamed(Name);
	}
	else if (MainMenuWidget.IsValid())
	{
		MainMenuWidget->ChooseRowNamed(Name);
	}
}

void UAedirMenuSubsystem::OpenMainMenuSettings()
{
	OpenPauseMenu(0);
	if (PauseWidget.IsValid())
	{
		PauseWidget->OpenSettingsOnly();
	}
}

void UAedirMenuSubsystem::CloseMenu()
{
	if (MenuWidget.IsValid())
	{
		const TSharedRef<SAedirMenu> ClosingWidget = MenuWidget.ToSharedRef();
		MenuSound(GetLocalPlayer(), ClosingWidget->GetCategory() == MenuInventoryCategory ? EAedirUISound::InventoryClose : EAedirUISound::MenuClose);
		MenuWidget.Reset();
		RemoveUIWidget(ClosingWidget);
	}
	CloseRadialMenu();
	ClosePauseMenu();
	if (MainMenuWidget.IsValid())
	{
		MainMenuWidget->Refocus();
	}
	if (DialogueWidget.IsValid())
	{
		const TSharedRef<SAedirDialogue> ClosingDialogue = DialogueWidget.ToSharedRef();
		DialogueWidget.Reset();
		RemoveUIWidget(ClosingDialogue);
		if (DialogueNpc.IsValid())
		{
			DialogueNpc->EndConversation();
		}
		DialogueNpc.Reset();
		if (ACameraActor* Camera = DialogueCamera.Get())
		{
			const ULocalPlayer* Local = GetLocalPlayer();
			if (APlayerController* Controller = Local ? Local->GetPlayerController(GetWorld()) : nullptr)
			{
				Controller->SetViewTargetWithBlend(Controller->GetPawn(), DialogueCameraBlendSeconds, VTBlend_EaseInOut, 2.f);
			}
			Camera->SetLifeSpan(DialogueCameraBlendSeconds + 0.1f);
		}
		DialogueCamera.Reset();
	}
	CloseMap();
}

void UAedirMenuSubsystem::CloseRadialMenu()
{
	if (!RadialWidget.IsValid())
	{
		return;
	}

	const TSharedRef<SAedirRadialMenu> ClosingWidget = RadialWidget.ToSharedRef();
	MenuSound(GetLocalPlayer(), EAedirUISound::MenuClose);
	RadialWidget.Reset();
	RemoveUIWidget(ClosingWidget);
}

void UAedirMenuSubsystem::ClosePauseMenu()
{
	if (!PauseWidget.IsValid())
	{
		return;
	}

	const TSharedRef<SAedirPauseMenu> ClosingWidget = PauseWidget.ToSharedRef();
	MenuSound(GetLocalPlayer(), ClosingWidget->GetTab() == static_cast<int32>(EAedirPauseTab::Journal) ? EAedirUISound::BookClose : EAedirUISound::MenuClose);
	PauseWidget.Reset();
	RemoveUIWidget(ClosingWidget);
}

void UAedirMenuSubsystem::CloseMap()
{
	if (!MapWidget.IsValid())
	{
		return;
	}

	const TSharedRef<SAedirMap> ClosingWidget = MapWidget.ToSharedRef();
	MenuSound(GetLocalPlayer(), EAedirUISound::ScrollClose);
	MapWidget.Reset();
	RemoveUIWidget(ClosingWidget);
}

void UAedirMenuSubsystem::ToggleMenu()
{
	if (IsMenuOpen())
	{
		CloseMenu();
	}
	else
	{
		OpenRadialMenu();
	}
}

void UAedirMenuSubsystem::TogglePauseMenu(int32 StartTab)
{
	if (PauseWidget.IsValid())
	{
		ClosePauseMenu();
	}
	else
	{
		OpenPauseMenu(StartTab);
	}
}

bool UAedirMenuSubsystem::IsMenuOpen() const
{
	return MenuWidget.IsValid() || RadialWidget.IsValid() || PauseWidget.IsValid() || MapWidget.IsValid() || DialogueWidget.IsValid();
}

bool UAedirMenuSubsystem::IsListMenuOpen() const
{
	return MenuWidget.IsValid() || PauseWidget.IsValid();
}

void UAedirMenuSubsystem::HandleRadialChosen(EAedirRadialOption Option)
{
	switch (Option)
	{
	case EAedirRadialOption::Skills:
		OpenCategoryMenu(MenuSkillsCategory);
		break;
	case EAedirRadialOption::Magic:
		OpenCategoryMenu(MenuMagicCategory);
		break;
	case EAedirRadialOption::Inventory:
		OpenCategoryMenu(MenuInventoryCategory);
		break;
	case EAedirRadialOption::Map:
		OpenMap();
		break;
	default:
		break;
	}
}

FText UAedirMenuSubsystem::HandleMapTravelQuery(FName MarkerId)
{
	const UAedirTravelSubsystem* Travel = MenuGetTravel(GetLocalPlayer());
	return Travel ? Travel->GetFastTravelBlockReason(MarkerId) : FText::GetEmpty();
}

void UAedirMenuSubsystem::HandleMapTravel(FName MarkerId)
{
	UAedirTravelSubsystem* Travel = MenuGetTravel(GetLocalPlayer());
	CloseMenu();
	if (Travel)
	{
		Travel->BeginFastTravel(MarkerId);
	}
}

void UAedirMenuSubsystem::OpenCharacterCreation()
{
	if (IsMenuOpen() || CreationWidget.IsValid())
	{
		return;
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	APlayerController* PlayerController = LocalPlayer ? LocalPlayer->GetPlayerController(LocalPlayer->GetWorld()) : nullptr;
	if (!PlayerController || !GEngine || !GEngine->GameViewport)
	{
		return;
	}

	CreationWidget = SNew(SAedirCharacterCreation)
		.OnConfirm(FAedirRaceChosenDelegate::CreateUObject(this, &UAedirMenuSubsystem::HandleRaceConfirmed))
		.OnCancel(FSimpleDelegate::CreateUObject(this, &UAedirMenuSubsystem::CloseCharacterCreation));
	GEngine->GameViewport->AddViewportWidgetContent(CreationWidget.ToSharedRef(), MenuZOrder);

	BeginUIMode(PlayerController, CreationWidget.ToSharedRef());
}

bool UAedirMenuSubsystem::IsCharacterCreationOpen() const
{
	return CreationWidget.IsValid();
}

void UAedirMenuSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMap.AddUObject(this, &UAedirMenuSubsystem::HandlePreLoadMap);
}

void UAedirMenuSubsystem::HandlePreLoadMap(const FString& MapName)
{
	if (!MainMenuWidget.IsValid())
	{
		return;
	}
	CloseMainMenu();
	const ULocalPlayer* Local = GetLocalPlayer();
	if (APlayerController* PlayerController = Local ? Local->GetPlayerController(GetWorld()) : nullptr)
	{
		PlayerController->SetInputMode(FInputModeGameOnly());
		PlayerController->SetShowMouseCursor(false);
	}
	if (GEngine && GEngine->GameViewport)
	{
		FSlateApplication::Get().SetAllUserFocusToGameViewport();
	}
}

void UAedirMenuSubsystem::Deinitialize()
{
	FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadMapHandle);
	CloseMainMenu();
	if (GEngine && GEngine->GameViewport)
	{
		if (MenuWidget.IsValid())
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(MenuWidget.ToSharedRef());
		}
		if (RadialWidget.IsValid())
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(RadialWidget.ToSharedRef());
		}
		if (PauseWidget.IsValid())
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(PauseWidget.ToSharedRef());
		}
		if (MapWidget.IsValid())
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(MapWidget.ToSharedRef());
		}
		if (CreationWidget.IsValid())
		{
			GEngine->GameViewport->RemoveViewportWidgetContent(CreationWidget.ToSharedRef());
		}
	}
	MenuWidget.Reset();
	RadialWidget.Reset();
	PauseWidget.Reset();
	MapWidget.Reset();
	CreationWidget.Reset();

	UWorld* World = GetWorld();
	if (bPausedByMenu && World)
	{
		UGameplayStatics::SetGamePaused(World, false);
	}
	bPausedByMenu = false;

	Super::Deinitialize();
}

void UAedirMenuSubsystem::BeginUIMode(APlayerController* PlayerController, const TSharedRef<SWidget>& FocusWidget, bool bPause)
{
	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(FocusWidget);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	PlayerController->SetInputMode(InputMode);
	PlayerController->SetShowMouseCursor(true);

	UWorld* World = GetWorld();
	if (bPause && World && World->GetNetMode() == NM_Standalone)
	{
		UGameplayStatics::SetGamePaused(World, true);
		bPausedByMenu = true;
	}
}

void UAedirMenuSubsystem::RemoveUIWidget(const TSharedRef<SWidget>& ClosingWidget)
{
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(ClosingWidget);
	}

	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	APlayerController* PlayerController = LocalPlayer ? LocalPlayer->GetPlayerController(LocalPlayer->GetWorld()) : nullptr;
	if (PlayerController)
	{
		PlayerController->SetShowMouseCursor(false);
		PlayerController->SetInputMode(FInputModeGameOnly());
	}

	UWorld* World = GetWorld();
	if (bPausedByMenu && World)
	{
		UGameplayStatics::SetGamePaused(World, false);
	}
	bPausedByMenu = false;
}

void UAedirMenuSubsystem::CloseCharacterCreation()
{
	if (!CreationWidget.IsValid())
	{
		return;
	}

	const TSharedRef<SAedirCharacterCreation> ClosingWidget = CreationWidget.ToSharedRef();
	CreationWidget.Reset();
	RemoveUIWidget(ClosingWidget);
}

void UAedirMenuSubsystem::HandleRaceConfirmed(FName RaceId)
{
	ULocalPlayer* LocalPlayer = GetLocalPlayer();
	APlayerController* PlayerController = LocalPlayer ? LocalPlayer->GetPlayerController(LocalPlayer->GetWorld()) : nullptr;
	AAedirPlayerCharacter* Player = PlayerController ? Cast<AAedirPlayerCharacter>(PlayerController->GetPawn()) : nullptr;
	if (Player)
	{
		Player->ServerChooseRace(RaceId);
	}

	CloseCharacterCreation();
}
