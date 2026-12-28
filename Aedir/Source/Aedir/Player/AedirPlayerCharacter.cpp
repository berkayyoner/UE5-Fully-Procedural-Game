#include "AedirPlayerCharacter.h"
#include "Physics/AedirFrameMath.h"
#include "Animation/MorphTarget.h"
#include "PhysicsEngine/BodySetup.h"
#include "Containers/Ticker.h"
#include "Aedir.h"
#include "Audio/AedirSfxSubsystem.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/SkeletalMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "Misc/App.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "Travel/AedirTravelSubsystem.h"
#include "EngineUtils.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "PhysicsEngine/ConstraintInstance.h"
#include "LandscapeProxy.h"
#include "Components/DecalComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Npc/AedirTrainingDummy.h"
#include "Wounds/AedirWoundComponent.h"
#include "Engine/Texture.h"
#include "Materials/Material.h"
#include "Net/AedirSaveSubsystem.h"
#include "UI/AedirMenuSubsystem.h"

#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "AnimationRuntime.h"
#include "Engine/StaticMeshActor.h"

#include "Settings/AedirSettingsSubsystem.h"
#include "Engine/GameInstance.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Combat/AedirCombatComponent.h"
#include "Combat/AedirDustPuff.h"
#include "Fists/AedirFistArms.h"
#include "Animation/AedirGaitComponent.h"
#include "Creature/AedirGestureComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Movement/AedirCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Dev/AedirDevTools.h"
#include "Surface/AedirFootprintSubsystem.h"
#include "Physics/AedirBodyControlComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "Dev/AedirConsoleCommands.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMeshActor.h"
#include "Game/AedirEntities.h"
#include "Weather/AedirPrecipitationSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Graphics/AedirFoliageSubsystem.h"
#include "UI/SAedirConsole.h"
#include "GameFramework/SpringArmComponent.h"
#include "Animation/AedirProceduralAnimInstance.h"
#include "Player/AedirCameraBoom.h"
#include "Items/AedirItemOutlineComponent.h"
#include "Player/AedirSlowMotionComponent.h"
#include "Player/AedirOrbitCamera.h"
#include "Wounds/AedirEyeComponent.h"
#include "Items/AedirInteractionComponent.h"
#include "Physics/AedirBalanceComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Game/AedirGameMode.h"
#include "Items/AedirCatalogItem.h"
#include "Items/AedirClothSoilComponent.h"
#include "Items/AedirItemActor.h"
#include "Components/BoxComponent.h"
#include "TimerManager.h"
#include "UI/AedirJournalSubsystem.h"
#include "UI/AedirMenuSubsystem.h"
#include "Weather/AedirWeatherEffectsComponent.h"
#include "Weather/AedirWeatherManager.h"
#include "GroomComponent.h"
#include "NiagaraComponent.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWaveProcedural.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "GroomAsset.h"
#include "GroomBindingAsset.h"
#include "UI/AedirWaitSubsystem.h"

static TAutoConsoleVariable<int32> CVarAedirKeyLog(TEXT("aedir.KeyLog"), 0, TEXT("Logs the jump and the crouch key as they are heard (1)."));
static TAutoConsoleVariable<int32> CVarAedirCameraLog(TEXT("aedir.CameraLog"), 0, TEXT("Logs every frame the view the player saw last frame (location, rotation, field of view) beside the body's state: down, getting up, finding its feet, fight stance, photo camera."));
static TAutoConsoleVariable<int32> CVarAedirShakeLog(TEXT("aedir.ShakeLog"), 0, TEXT("Logs every frame the view's shake while it is shaken: how far it is thrown now, in degrees."));
static TAutoConsoleVariable<int32> CVarAedirAutoGetUp(TEXT("aedir.AutoGetUp"), 0, TEXT("1: the player's body gets up by itself whenever it can, for tests left to run on their own."));

namespace
{
}

namespace
{
	TAutoConsoleVariable<int32> CVarAedirNewFists(TEXT("aedir.NewFists"), 1, TEXT("Empty hands fight with the rebuilt fists (1) or the older fist code (0)."));
	constexpr float AedirGuestStoreSeconds = 60.f;
	constexpr float AedirConsolePickRangeCm = 20000.f;
	constexpr float AedirConsolePickRadiusCm = 4.f;
	constexpr float AedirPointRangeCm = 8000.f;
	constexpr float AedirPointBehindCm = 40.f;
	constexpr float AedirPointItemWidthCm = 18.f;
	constexpr float AedirPointItemWidthShare = 0.012f;
	constexpr float AedirTalkRangeCm = 300.f;
	constexpr float PlayerCharacterCreationDelaySeconds = 0.8f;
	constexpr float PlayerTutorialTurnDegrees = 15.f;
	// The engine turns the view 2.5 degrees for each unit of mouse input; going round the body turns the camera the same.
	constexpr float PlayerOrbitDegreesPerInput = 2.5f;
	// Locking on, anyone not an enemy counts as this much further off the view (in radians) as an enemy.
	constexpr float PlayerLockOnNonEnemyPenalty = 10.f;
	// One frame turning a held item further than this is a tumble, not a swing.
	constexpr float BladeWatchFlipDegrees = 20.f;

	FName PlayerTutorialQuestId()
	{
		return FName(TEXT("Awakening"));
	}

	const FAedirQuest* PlayerFindQuest(const UAedirJournalSubsystem* Journal, FName QuestId)
	{
		return Journal->GetQuests().FindByPredicate([QuestId](const FAedirQuest& Quest)
		{
			return Quest.Id == QuestId;
		});
	}

	FAedirQuest PlayerBuildAwakeningQuest()
	{
		FAedirQuest Quest;
		Quest.Id = PlayerTutorialQuestId();
		Quest.Title = FText::FromString(TEXT("Awakening"));
		Quest.Description = FText::FromString(TEXT("You come to your senses on the training grounds of Aedir. Learn how to move, fight and take what you need."));

		const TCHAR* const ObjectiveTexts[] =
		{
			TEXT("Look around with the mouse"),
			TEXT("Pick up an item (Q or E)"),
			TEXT("Raise your fists (hold left or right mouse button)"),
			TEXT("Open your menu (Tab)")
		};
		for (const TCHAR* ObjectiveText : ObjectiveTexts)
		{
			FAedirQuestObjective Objective;
			Objective.Text = FText::FromString(ObjectiveText);
			Quest.Objectives.Add(Objective);
		}

		return Quest;
	}
}

AAedirPlayerCharacter::AAedirPlayerCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;

	CameraBoom = CreateDefaultSubobject<UAedirCameraBoom>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetCapsuleComponent());
	CameraBoom->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
	CameraBoom->TargetArmLength = ThirdPersonArmLength;
	CameraBoom->SocketOffset = ThirdPersonShoulderOffset;
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bDoCollisionTest = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 14.f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;


	WeatherEffects = CreateDefaultSubobject<UAedirWeatherEffectsComponent>(TEXT("WeatherEffects"));
	FistArms = CreateDefaultSubobject<UAedirFistArms>(TEXT("FistArms"));
	SlowMotion = CreateDefaultSubobject<UAedirSlowMotionComponent>(TEXT("SlowMotion"));
	PhotoOrbit = CreateDefaultSubobject<UAedirOrbitCameraComponent>(TEXT("PhotoOrbit"));
	EyeSight = CreateDefaultSubobject<UAedirEyeComponent>(TEXT("EyeSight"));
	ItemOutline = CreateDefaultSubobject<UAedirItemOutlineComponent>(TEXT("ItemOutline"));

	Hair = CreateDefaultSubobject<UGroomComponent>(TEXT("Hair"));
	Hair->SetupAttachment(Face ? Face.Get() : GetMesh());
	Hair->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	const auto FaceGroom = [](const TCHAR* Name, const TCHAR* CoverBone, float WidthScale)
	{
		FAedirFaceGroom Entry;
		Entry.WidthScale = WidthScale;
		Entry.Groom = FSoftObjectPath(FString::Printf(TEXT("/Game/Grooms/MetaHuman/%s/%s.%s"), Name, Name, Name));
		Entry.Binding = FSoftObjectPath(FString::Printf(TEXT("/Game/Grooms/MetaHuman/GB_AedirMan_%s.GB_AedirMan_%s"), Name, Name));
		Entry.CoverBone = CoverBone;
		return Entry;
	};
	FaceGrooms = { FaceGroom(TEXT("Beard_M_Stubble"), TEXT("FACIAL_C_Jaw"), 4.f), FaceGroom(TEXT("Mustache_M_Stubble"), TEXT("FACIAL_C_Jaw"), 4.f),
		FaceGroom(TEXT("Eyebrows_M_Thick"), TEXT("FACIAL_C_Forehead"), 2.f), FaceGroom(TEXT("Peachfuzz_M_Thin"), TEXT("FACIAL_C_Jaw"), 2.f) };
}

void AAedirPlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseConsole();
	Super::EndPlay(EndPlayReason);
}

namespace
{
	// Hair grows on the face it was bound to, and on the trial bodies' copies of that face, which have the same triangles and
	// the same head (aedir.BodyTrial).
	bool GrowsOnFace(const UGroomBindingAsset* Binding, const USkeletalMesh* FaceMesh)
	{
		return Binding && FaceMesh && (Binding->GetTargetSkeletalMesh() == FaceMesh
			|| (Binding->GetTargetSkeletalMesh() && FaceMesh->GetPathName().StartsWith(TEXT("/Game/Aedir/Characters/BodyTrial/"))));
	}
}

void AAedirPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
	ApplyLook();

	// The hair grows on the face it was bound to; on another head (or none) it is left off rather than floating.
	UGroomAsset* Groom = Cast<UGroomAsset>(HairGroom.TryLoad());
	UGroomBindingAsset* Binding = Cast<UGroomBindingAsset>(HairBinding.TryLoad());
	const USkeletalMeshComponent* Head = Face && Face->GetSkeletalMeshAsset() ? Face.Get() : nullptr;
	if (Hair && Groom && Binding && Head && GrowsOnFace(Binding, Head->GetSkeletalMeshAsset()))
	{
		// It swings under the physics set on the groom itself, carried onto the component's own settings: only with those
		// may the free camera let go of its simulation (SetEnableSimulation is ignored otherwise, and the strands, stepped by
		// time all but stopped, took the head's least wobble over a sliver of a second for a great speed and flew about).
		Hair->SetGroomAsset(Groom, Binding);
		if (!Groom->GetHairGroupsPhysics().IsEmpty())
		{
			const FHairGroupsPhysics& Physics = Groom->GetHairGroupsPhysics()[0];
			FHairSimulationSettings& Own = Hair->SimulationSettings;
			Own.bOverrideSettings = true;
			Own.SolverSettings.bEnableSimulation = Physics.SolverSettings.EnableSimulation;
			Own.ExternalForces.GravityVector = Physics.ExternalForces.GravityVector;
			Own.ExternalForces.AirDrag = Physics.ExternalForces.AirDrag;
			Own.ExternalForces.AirVelocity = Physics.ExternalForces.AirVelocity;
			Own.MaterialConstraints.BendDamping = Physics.MaterialConstraints.BendConstraint.BendDamping;
			Own.MaterialConstraints.BendStiffness = Physics.MaterialConstraints.BendConstraint.BendStiffness;
			Own.MaterialConstraints.StretchDamping = Physics.MaterialConstraints.StretchConstraint.StretchDamping;
			Own.MaterialConstraints.StretchStiffness = Physics.MaterialConstraints.StretchConstraint.StretchStiffness;
			Own.MaterialConstraints.StaticFriction = Physics.MaterialConstraints.CollisionConstraint.StaticFriction;
			Own.MaterialConstraints.KineticFriction = Physics.MaterialConstraints.CollisionConstraint.KineticFriction;
			Own.MaterialConstraints.StrandsViscosity = Physics.MaterialConstraints.CollisionConstraint.StrandsViscosity;
			Own.MaterialConstraints.CollisionRadius = Physics.MaterialConstraints.CollisionConstraint.CollisionRadius;
			Hair->UpdateHairSimulation();
		}
		UMaterialInterface* HairLook = Cast<UMaterialInterface>(HairMaterial.TryLoad());
		for (int32 Slot = 0; Slot < Hair->GetNumMaterials(); ++Slot)
		{
			if (HairLook)
			{
				Hair->SetMaterial(Slot, HairLook);
			}
			if (UMaterialInstanceDynamic* Look = Hair->CreateDynamicMaterialInstance(Slot))
			{
				Look->SetScalarParameterValue(TEXT("hairMelanin"), HairMelanin);
				Look->SetScalarParameterValue(TEXT("hairRedness"), HairRedness);
			}
		}
		UE_LOG(LogAedir, Log, TEXT("[Hair] %s grows %s on %s, %d material slots, look %s"), *GetName(), *Groom->GetName(), *Head->GetSkeletalMeshAsset()->GetName(), Hair->GetNumMaterials(), *GetNameSafe(HairLook));
		GetWorldTimerManager().SetTimer(HairHelmetTimer, this, &AAedirPlayerCharacter::UpdateHairUnderHelmet, 0.25f, true);
	}
	else if (Hair)
	{
		Hair->SetVisibility(false);
		UE_LOG(LogAedir, Warning, TEXT("[Hair] %s has no hair: groom %d, binding %d, head %d"), *GetName(), Groom ? 1 : 0, Binding ? 1 : 0, Head ? 1 : 0);
	}

	// The face's own hair, each bound to this face (left off on another), coloured as the hair is.
	if (Face && Face->GetSkeletalMeshAsset())
	{
		UMaterialInterface* HairLook = Cast<UMaterialInterface>(HairMaterial.TryLoad());
		for (const FAedirFaceGroom& Entry : FaceGrooms)
		{
			UGroomAsset* FaceGroomAsset = Cast<UGroomAsset>(Entry.Groom.TryLoad());
			UGroomBindingAsset* FaceBinding = Cast<UGroomBindingAsset>(Entry.Binding.TryLoad());
			if (!FaceGroomAsset || !FaceBinding || !GrowsOnFace(FaceBinding, Face->GetSkeletalMeshAsset()))
			{
				UE_LOG(LogAedir, Warning, TEXT("[Hair] %s leaves %s off: groom %d, binding %d"), *GetName(), *Entry.Groom.GetAssetName(), FaceGroomAsset ? 1 : 0, FaceBinding ? 1 : 0);
				continue;
			}
			UGroomComponent* Part = NewObject<UGroomComponent>(this, NAME_None, RF_Transient);
			Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Part->SetupAttachment(Face);
			Part->SetGroomAsset(FaceGroomAsset, FaceBinding);
			if (!FaceGroomAsset->GetHairGroupsRendering().IsEmpty() && !FMath::IsNearlyEqual(Entry.WidthScale, 1.f))
			{
				Part->SetHairWidth(FaceGroomAsset->GetHairGroupsRendering()[0].GeometrySettings.HairWidth * Entry.WidthScale);
			}
			Part->RegisterComponent();
			for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
			{
				if (HairLook)
				{
					Part->SetMaterial(Slot, HairLook);
				}
				if (UMaterialInstanceDynamic* Look = Part->CreateDynamicMaterialInstance(Slot))
				{
					Look->SetScalarParameterValue(TEXT("hairMelanin"), HairMelanin);
					Look->SetScalarParameterValue(TEXT("hairRedness"), HairRedness);
				}
			}
			FaceGroomParts.Add(Part);
			FaceGroomCoverBones.Add(Entry.CoverBone);
			UE_LOG(LogAedir, Log, TEXT("[Hair] %s grows %s on %s"), *GetName(), *FaceGroomAsset->GetName(), *Face->GetSkeletalMeshAsset()->GetName());
		}
		if (!FaceGroomParts.IsEmpty() && !GetWorldTimerManager().IsTimerActive(HairHelmetTimer))
		{
			GetWorldTimerManager().SetTimer(HairHelmetTimer, this, &AAedirPlayerCharacter::UpdateHairUnderHelmet, 0.25f, true);
		}
	}

	// The camera settings of the code win over values stored on the boom in older blueprints.
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UAedirSettingsSubsystem* Settings = GameInstance->GetSubsystem<UAedirSettingsSubsystem>())
		{
			Settings->ApplyWhenWorldReady();
		}
	}

	CameraZoomTargetCm = FMath::Clamp(ThirdPersonArmLength, CameraZoomMinCm, CameraZoomMaxCm);
	if (CameraBoom)
	{
		CameraBoom->TargetArmLength = CameraZoomTargetCm;
		CameraBoom->SocketOffset = ThirdPersonShoulderOffset;
	}

	if (HasAuthority() && GroupId.IsNone())
	{
		GroupId = FName(TEXT("Heroes"));
		OnGroupIdChanged.Broadcast(GroupId);
	}

	if (HasAuthority())
	{
		EnsureStarterQuest();
	}

	ApplyViewPitchLimits();

	SendGuestCharacter();

	if (GetNetMode() != NM_DedicatedServer)
	{
		GetWorldTimerManager().SetTimer(CharacterCreationTimer, this, &AAedirPlayerCharacter::MaybeOpenCharacterCreation, PlayerCharacterCreationDelaySeconds, false);
	}

#if !UE_BUILD_SHIPPING
	// Test helper: "-AedirStartup=\"SpawnEnemy 1 1;SpawnItem Longsword hold\"" runs console commands once after the local player spawned.
	static bool bStartupCommandsRan = false;
	FString StartupCommands;
	if (!bStartupCommandsRan && IsLocallyControlled() && FParse::Value(FCommandLine::Get(), TEXT("AedirStartup="), StartupCommands))
	{
		bStartupCommandsRan = true;

		// "Wait 3" between the commands delays everything after it, so a whole test can be scripted from the command line.
		TArray<FString> Commands;
		StartupCommands.ParseIntoArray(Commands, TEXT(";"), true);
		float Delay = 2.f;
		TSharedRef<TArray<TPair<float, FString>>> Steps = MakeShared<TArray<TPair<float, FString>>>();
		for (const FString& RawCommand : Commands)
		{
			const FString Command = RawCommand.TrimStartAndEnd();
			if (Command.StartsWith(TEXT("Wait "), ESearchCase::IgnoreCase))
			{
				Delay += FCString::Atof(*Command.RightChop(5));
				continue;
			}

			Steps->Add(TPair<float, FString>(Delay, Command));
		}
		// Their clock goes with the game's time, and by the real time while the game is paused (the photo camera), so a
		// script goes on through a pause; the commands run in their order.
		TWeakObjectPtr<AAedirPlayerCharacter> Self(this);
		TSharedRef<float> Clock = MakeShared<float>(0.f);
		TSharedRef<int32> Next = MakeShared<int32>(0);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self, Steps, Clock, Next](float RealSeconds)
		{
			UWorld* World = Self.IsValid() ? Self->GetWorld() : nullptr;
			if (!World)
			{
				return false;
			}
			*Clock += World->IsPaused() ? RealSeconds : World->GetDeltaSeconds();
			while (Steps->IsValidIndex(*Next) && (*Steps)[*Next].Key <= *Clock)
			{
				if (APlayerController* PlayerController = Cast<APlayerController>(Self->GetController()))
				{
					PlayerController->ConsoleCommand((*Steps)[*Next].Value);
				}
				++*Next;
			}
			return Steps->IsValidIndex(*Next);
		}));
	}
	else if (!bStartupCommandsRan && bSpawnTestItemsOnStart && IsLocallyControlled() && HasAuthority())
	{
		// Grab and inventory tests need something to pick up, so a few catalog items drop in front of the player.
		FTimerHandle TestItemTimer;
		GetWorldTimerManager().SetTimer(TestItemTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			for (const TCHAR* ItemId : { TEXT("RustySword"), TEXT("IronSword"), TEXT("SteelSword"), TEXT("SteelLongsword"), TEXT("BloodySword"), TEXT("SilverShortsword"), TEXT("ElvenBattleaxe"), TEXT("Axe"), TEXT("RustyIronMace") })
			{
				UAedirDevTools::Execute(this, TEXT("SpawnItem"), ItemId);
			}
		}), 1.5f, false);
	}
#endif
}

void AAedirPlayerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	ApplyViewPitchLimits();

	// BeginPlay usually runs before possession, so the local journal is filled here.
	if (IsLocallyControlled())
	{
		EnsureStarterQuest();
	}
}

void AAedirPlayerCharacter::ShakeView(float Degrees, float Seconds)
{
	// A kick rather than a tremble: the view is thrown up and a little to a side at once, and the spring brings it back
	// with a sway or two. A kick still going takes the new one on top, up to twice the bigger of the two.
	const float W = UE_TWO_PI * FMath::Max(ViewKickHz, 0.3f);
	const float Side = FMath::FRandRange(-1.f, 1.f);
	// Set off at this speed, the spring's first swing goes about as far as the degrees asked.
	const FVector Push = FVector(Degrees, Degrees * 0.45f * Side, Degrees * 0.6f * -Side) * (W * 1.35f);
	ViewKickSpeed = (ViewKickSpeed + Push).GetClampedToMaxSize(FMath::Max(ViewKickSpeed.Size(), Push.Size()) * 2.f);
	UE_LOG(LogAedir, Log, TEXT("[Shake] %s's view shakes %.2f degrees for %.2f s"), *GetName(), Degrees, Seconds);
}

void AAedirPlayerCharacter::ShakeViewFromHurt(float Damage)
{
	if (Damage >= ShakeMinDamage && IsLocallyControlled())
	{
		ShakeView(FMath::Lerp(HurtShakeDegreesMin, HurtShakeDegreesMax, FMath::Clamp(Damage / FMath::Max(HurtShakeFullDamage, 1.f), 0.f, 1.f)), HurtShakeSeconds);
	}
}

void AAedirPlayerCharacter::ShakeViewFromStrike(float Damage)
{
	if (Damage >= ShakeMinDamage)
	{
		ShakeViewFromJolt(FMath::Clamp(Damage / FMath::Max(StrikeShakeFullDamage, 1.f), 0.f, 1.f));
	}
}

void AAedirPlayerCharacter::ShakeViewFromJolt(float Share)
{
	// A short stiff shake, not a kick: a bigger one takes over from what is left of a smaller one still going.
	if (!IsLocallyControlled())
	{
		return;
	}
	const float Degrees = FMath::Lerp(StrikeShakeDegreesMin, StrikeShakeDegreesMax, FMath::Clamp(Share, 0.f, 1.f));
	const float Left = FMath::Max(1.f - StrikeJoltAge / FMath::Max(StrikeShakeSeconds, 0.02f), 0.f);
	if (Degrees > StrikeJoltDegrees * Left)
	{
		const float Side = FMath::FRandRange(-1.f, 1.f);
		StrikeJoltDegrees = Degrees;
		StrikeJoltWay = FVector(1.f, 0.5f * Side, -0.6f * Side).GetSafeNormal();
		StrikeJoltAge = 0.f;
		UE_LOG(LogAedir, Log, TEXT("[Shake] %s's view jolts %.2f degrees for %.2f s"), *GetName(), Degrees, StrikeShakeSeconds);
	}
}

namespace
{
	constexpr int32 HeartSampleRate = 48000;
	// One beat: the "lub", a low thump falling in pitch, and the "dub" after it, a little higher, softer and shorter.
	constexpr float HeartBeatSeconds = 0.6f;
	constexpr float HeartDubAfterSeconds = 0.26f;
	constexpr float HeartPulseSeconds = 0.35f;
}

void AAedirPlayerCharacter::BuildHeartbeat()
{
	const int32 Count = FMath::RoundToInt(HeartBeatSeconds * HeartSampleRate);
	HeartBeatPcm.SetNumZeroed(Count * 2);
	int16* Samples = reinterpret_cast<int16*>(HeartBeatPcm.GetData());
	double PhaseLub = 0.0;
	double PhaseDub = 0.0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float T = static_cast<float>(Index) / HeartSampleRate;
		// The lub: 58 Hz falling to 38, coming up in a few milliseconds and dying away over a twentieth of a second.
		const float LubPitch = FMath::Lerp(58.f, 38.f, FMath::Clamp(T / 0.14f, 0.f, 1.f));
		PhaseLub += UE_TWO_PI * LubPitch / HeartSampleRate;
		const float Lub = (1.f - FMath::Exp(-T / 0.006f)) * FMath::Exp(-T / 0.05f) * FMath::Sin(static_cast<float>(PhaseLub));
		// The dub, 70 Hz falling to 48.
		const float U = T - HeartDubAfterSeconds;
		float Dub = 0.f;
		if (U > 0.f)
		{
			const float DubPitch = FMath::Lerp(70.f, 48.f, FMath::Clamp(U / 0.11f, 0.f, 1.f));
			PhaseDub += UE_TWO_PI * DubPitch / HeartSampleRate;
			Dub = 0.7f * (1.f - FMath::Exp(-U / 0.005f)) * FMath::Exp(-U / 0.038f) * FMath::Sin(static_cast<float>(PhaseDub));
		}
		// Faded out at the very end, so beats laid one after another meet without a click.
		const float Tail = FMath::Clamp((HeartBeatSeconds - T) / 0.02f, 0.f, 1.f);
		Samples[Index] = static_cast<int16>(FMath::Clamp((Lub + Dub) * 0.85f * Tail, -1.f, 1.f) * 32767.f);
	}
	HeartWave = NewObject<USoundWaveProcedural>(this);
	HeartWave->SetSampleRate(HeartSampleRate);
	HeartWave->NumChannels = 1;
	HeartWave->Duration = INDEFINITELY_LOOPING_DURATION;
	HeartWave->SoundGroup = SOUNDGROUP_Default;
	HeartWave->bLooping = false;
	HeartAudio = NewObject<UAudioComponent>(this);
	HeartAudio->bAutoActivate = false;
	HeartAudio->bAllowSpatialization = false;
	HeartAudio->bIsUISound = true;
	HeartAudio->SetSound(HeartWave);
	HeartAudio->RegisterComponent();
}

void AAedirPlayerCharacter::BodyWatch(float Seconds)
{
	static const FName Parts[] = { TEXT("pelvis"), TEXT("calf_l"), TEXT("calf_r"), TEXT("hand_l"), TEXT("hand_r") };
	constexpr int32 PartCount = UE_ARRAY_COUNT(Parts);
	struct FBodyWatch
	{
		FTimerHandle Timer;
		double Start = 0.0;
		double Last = 0.0;
		double NextLog = 0.0;
		FVector Was[PartCount];
		float Peak[PartCount] = {};
		float PeakAt[PartCount] = {};
		float Window[PartCount] = {};
		bool bSeen = false;
	};
	TSharedRef<FBodyWatch> Watch = MakeShared<FBodyWatch>();
	Watch->Start = GetWorld()->GetTimeSeconds();
	const float Total = FMath::Clamp(Seconds, 0.2f, 30.f);
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Total]()
	{
		const USkeletalMeshComponent* Body = GetMesh();
		const double Now = GetWorld()->GetTimeSeconds();
		if (!Body)
		{
			return;
		}
		const float Dt = static_cast<float>(Now - Watch->Last);
		const float T = static_cast<float>(Now - Watch->Start);
		for (int32 Index = 0; Index < PartCount; ++Index)
		{
			const FVector At = Body->GetBoneLocation(Parts[Index]);
			if (Watch->bSeen && Dt > KINDA_SMALL_NUMBER)
			{
				const float Speed = static_cast<float>(FVector::Dist(At, Watch->Was[Index])) / Dt;
				Watch->Window[Index] = FMath::Max(Watch->Window[Index], Speed);
				if (Speed > Watch->Peak[Index])
				{
					Watch->Peak[Index] = Speed;
					Watch->PeakAt[Index] = T;
				}
			}
			Watch->Was[Index] = At;
		}
		Watch->bSeen = true;
		Watch->Last = Now;
		if (Now >= Watch->NextLog)
		{
			Watch->NextLog = Now + 0.05;
			// What has the right hand: a draw pulling it up, the wrist turned by the belt, or a weapon hanging at the side.
			FVector PullAt, AimWay;
			float PullAlpha = 0.f, AimShare = 0.f;
			const bool bPull = Interaction && Interaction->GetDrawPull(EAedirHand::Right, PullAt, PullAlpha);
			const bool bAim = Interaction && Interaction->GetHolsterAim(EAedirHand::Right, AimWay, AimShare);
			const AAedirItemActor* HeldNow = Interaction ? Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
			const UPrimitiveComponent* HeldMesh = HeldNow ? Cast<UPrimitiveComponent>(HeldNow->GetRootComponent()) : nullptr;
			UE_LOG(LogAedir, Display, TEXT("[BodyWatch] t=%.2f fastest cm/s: pelvis %.0f, knees %.0f %.0f, hands %.0f %.0f | pull %.2f aim %.2f hanging %d | held welded %d solid to bodies %d"), T, Watch->Window[0], Watch->Window[1], Watch->Window[2], Watch->Window[3], Watch->Window[4],
				bPull ? PullAlpha : -1.f, bAim ? AimShare : -1.f, Combat && Combat->IsHangingWeapon(EAedirHand::Right) ? 1 : 0, HeldMesh && HeldMesh->IsWelded() ? 1 : 0,
				HeldMesh && HeldMesh->GetCollisionResponseToChannel(ECC_PhysicsBody) == ECR_Block && HeldMesh->IsCollisionEnabled() ? 1 : 0);
			FMemory::Memzero(Watch->Window, sizeof(Watch->Window));
		}
		if (T >= Total)
		{
			FString Peaks;
			for (int32 Index = 0; Index < PartCount; ++Index)
			{
				Peaks += FString::Printf(TEXT(" %s %.0f at %.2f s;"), *Parts[Index].ToString(), Watch->Peak[Index], Watch->PeakAt[Index]);
			}
			UE_LOG(LogAedir, Display, TEXT("[BodyWatch] fastest:%s"), *Peaks);
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 0.001f, Params);
}

void AAedirPlayerCharacter::LegWatch(float Seconds)
{
	struct FLegWatch
	{
		FTimerHandle Timer;
		double Start = 0.0;
		double NextLog = 0.0;
		float Nearest = UE_BIG_NUMBER;
		FString Where;
	};
	TSharedRef<FLegWatch> Watch = MakeShared<FLegWatch>();
	Watch->Start = GetWorld()->GetTimeSeconds();
	const float Total = FMath::Clamp(Seconds, 0.2f, 30.f);
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Total]()
	{
		const USkeletalMeshComponent* Body = GetMesh();
		const double Now = GetWorld()->GetTimeSeconds();
		if (!Body || !Interaction)
		{
			return;
		}
		// The legs as rods: thigh to knee and knee to ankle, as thick as they are.
		static const TCHAR* const Legs[][3] = { { TEXT("thigh_l"), TEXT("calf_l"), TEXT("thigh") }, { TEXT("calf_l"), TEXT("foot_l"), TEXT("shin") }, { TEXT("thigh_r"), TEXT("calf_r"), TEXT("thigh") }, { TEXT("calf_r"), TEXT("foot_r"), TEXT("shin") } };
		float FrameNearest = UE_BIG_NUMBER;
		FString FrameWhere;
		for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
		{
			const AAedirItemActor* Item = Interaction->GetHeldItem(Hand);
			if (!Item)
			{
				continue;
			}
			const FVector Half = Item->GetShownHalfSizeCm();
			const EAxis::Type Long = Half.X >= Half.Y && Half.X >= Half.Z ? EAxis::X : Half.Y >= Half.Z ? EAxis::Y : EAxis::Z;
			const float Reach = static_cast<float>(Long == EAxis::X ? Half.X : Long == EAxis::Y ? Half.Y : Half.Z);
			const FVector Axis = Item->GetActorTransform().GetUnitAxis(Long);
			const FVector Middle = Item->GetBoundsCenterWorld();
			for (const auto& Leg : Legs)
			{
				const bool bThigh = FCString::Strcmp(Leg[2], TEXT("thigh")) == 0;
				FVector OnItem, OnLeg;
				FMath::SegmentDistToSegmentSafe(Middle - Axis * Reach, Middle + Axis * Reach, Body->GetBoneLocation(Leg[0]), Body->GetBoneLocation(Leg[1]), OnItem, OnLeg);
				const float Gap = static_cast<float>(FVector::Dist(OnItem, OnLeg)) - (bThigh ? 8.f : 5.5f);
				if (Gap < FrameNearest)
				{
					FrameNearest = Gap;
					FrameWhere = FString::Printf(TEXT("%s's %s, %.0f cm along it from its middle"), *Item->GetName(), Leg[0], FVector::DotProduct(OnItem - Middle, Axis));
				}
			}
		}
		if (FrameNearest < Watch->Nearest)
		{
			Watch->Nearest = FrameNearest;
			Watch->Where = FString::Printf(TEXT("%s at %.2f s"), *FrameWhere, Now - Watch->Start);
		}
		if (Now >= Watch->NextLog && FrameNearest < UE_BIG_NUMBER)
		{
			Watch->NextLog = Now + 0.1;
			UE_LOG(LogAedir, Display, TEXT("[LegWatch] t=%.2f nearest %.1f cm (%s)"), Now - Watch->Start, FrameNearest, *FrameWhere);
		}
		if (Now - Watch->Start > Total)
		{
			UE_LOG(LogAedir, Display, TEXT("[LegWatch] the nearest it came to the legs was %.1f cm: %s"), Watch->Nearest, *Watch->Where);
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 0.001f, Params);
}

void AAedirPlayerCharacter::PelvisWatch(float Seconds)
{
	struct FPelvisWatch
	{
		FTimerHandle Timer;
		double Start = 0.0;
		float Most[2] = { 0.f, 0.f };
	};
	TSharedRef<FPelvisWatch> Watch = MakeShared<FPelvisWatch>();
	Watch->Start = GetWorld()->GetTimeSeconds();
	const float Total = FMath::Clamp(Seconds, 0.2f, 30.f);
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Total]()
	{
		const USkeletalMeshComponent* Body = GetMesh();
		if (!Body)
		{
			return;
		}
		const double Now = GetWorld()->GetTimeSeconds();
		const float Floor = static_cast<float>(GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		const FVector Right = GetActorRightVector();
		const auto Tip = [&](const TCHAR* LeftBone, const TCHAR* RightBone)
		{
			const FVector Across = Body->GetBoneLocation(RightBone) - Body->GetBoneLocation(LeftBone);
			return FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(-Across.Z), static_cast<float>(FMath::Max(FMath::Abs(FVector::DotProduct(Across, Right)), 1.0))));
		};
		const float Hips = Tip(TEXT("thigh_l"), TEXT("thigh_r"));
		const float Chest = Tip(TEXT("upperarm_l"), TEXT("upperarm_r"));
		Watch->Most[0] = FMath::Max(Watch->Most[0], FMath::Abs(Hips));
		Watch->Most[1] = FMath::Max(Watch->Most[1], FMath::Abs(Chest));
		UE_LOG(LogAedir, Display, TEXT("[PelvisWatch] t=%.2f ankles %.0f %.0f up, the pelvis tipped %.1f deg, the chest %.1f deg"), Now - Watch->Start,
			Body->GetBoneLocation(TEXT("foot_l")).Z - Floor, Body->GetBoneLocation(TEXT("foot_r")).Z - Floor, Hips, Chest);
		if (Now - Watch->Start > Total)
		{
			UE_LOG(LogAedir, Display, TEXT("[PelvisWatch] the pelvis tipped at most %.1f deg, the chest %.1f deg"), Watch->Most[0], Watch->Most[1]);
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 0.05f, true);
}

void AAedirPlayerCharacter::RiseWatch(float Seconds)
{
	struct FRiseWatch
	{
		FTimerHandle Timer;
		double Start = 0.0;
	};
	TSharedRef<FRiseWatch> Watch = MakeShared<FRiseWatch>();
	Watch->Start = GetWorld()->GetTimeSeconds();
	const float Total = FMath::Clamp(Seconds, 0.2f, 30.f);
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Total]()
	{
		const double Now = GetWorld()->GetTimeSeconds();
		UE_LOG(LogAedir, Display, TEXT("[RiseWatch] t=%.2f %s"), Now - Watch->Start, Balance ? *Balance->DescribeRise() : TEXT("no balance"));
		if (Now - Watch->Start > Total)
		{
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 0.1f, true);
}

void AAedirPlayerCharacter::FallWatch(float Seconds)
{
	struct FFallWatch
	{
		FTimerHandle Timer;
		double Start = 0.0;
		double NextLog = 0.0;
		float FloorZ = 0.f;
		FString First;
	};
	TSharedRef<FFallWatch> Watch = MakeShared<FFallWatch>();
	Watch->Start = GetWorld()->GetTimeSeconds();
	Watch->FloorZ = static_cast<float>(GetActorLocation().Z - GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
	const float Total = FMath::Clamp(Seconds, 0.2f, 30.f);
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Total]()
	{
		const USkeletalMeshComponent* Body = GetMesh();
		const double Now = GetWorld()->GetTimeSeconds();
		if (!Body)
		{
			return;
		}
		static const TCHAR* const Parts[] = { TEXT("pelvis"), TEXT("spine_05"), TEXT("head"), TEXT("calf_l"), TEXT("calf_r") };
		float Heights[5];
		for (int32 Index = 0; Index < 5; ++Index)
		{
			Heights[Index] = static_cast<float>(Body->GetBoneLocation(Parts[Index]).Z) - Watch->FloorZ;
			if (Watch->First.IsEmpty() && Heights[Index] < 18.f)
			{
				Watch->First = FString::Printf(TEXT("%s at %.2f s"), Parts[Index], Now - Watch->Start);
				UE_LOG(LogAedir, Display, TEXT("[FallWatch] the first to come down to the ground is the %s"), *Watch->First);
			}
		}
		if (Now >= Watch->NextLog)
		{
			Watch->NextLog = Now + 0.1;
			UE_LOG(LogAedir, Display, TEXT("[FallWatch] t=%.2f hips %.0f chest %.0f head %.0f knees %.0f %.0f cm"), Now - Watch->Start, Heights[0], Heights[1], Heights[2], Heights[3], Heights[4]);
		}
		if (Now - Watch->Start > Total)
		{
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 0.001f, Params);
}

void AAedirPlayerCharacter::CameraWatch(float Seconds)
{
	CameraWatchLeft = FMath::Max(Seconds, 0.1f);
	CameraWatchMin = CameraWatchPelvisMin = FVector(UE_BIG_NUMBER);
	CameraWatchMax = CameraWatchPelvisMax = FVector(-UE_BIG_NUMBER);
	CameraWatchTurnMax = FVector2D::ZeroVector;
}

void AAedirPlayerCharacter::UpdateCameraMotionShare(float DeltaSeconds)
{
	// Standing and walking the camera takes little of the body's sway and smooths it; running, more of it, followed closely.
	CameraMotionPace = AedirFrame::Ease(CameraMotionPace, static_cast<float>(GetVelocity().Size2D()), DeltaSeconds, 3.f);
	const float Pace = FMath::SmoothStep(static_cast<float>(CameraMotionSpeedMinMax.X), FMath::Max(static_cast<float>(CameraMotionSpeedMinMax.Y), static_cast<float>(CameraMotionSpeedMinMax.X) + 1.f), CameraMotionPace);
	CameraMotionShare = UAedirSettingsSubsystem::GetValues().CameraBodyMotion * FMath::Lerp(static_cast<float>(CameraMotionShareMinMax.X), static_cast<float>(CameraMotionShareMinMax.Y), Pace);
	CameraMotionFollow = FMath::Lerp(static_cast<float>(CameraMotionFollowSpeedMinMax.X), static_cast<float>(CameraMotionFollowSpeedMinMax.Y), Pace);
	const UAedirFistArms* Fists = FindComponentByClass<UAedirFistArms>();
	const float Raised = FMath::Max((Combat && Combat->IsInFightStance()) ? 1.f : 0.f, Fists ? FMath::Max(Fists->GetRaised(EAedirHand::Left), Fists->GetRaised(EAedirHand::Right)) : 0.f);
	CameraStanceBlend = AedirFrame::Ease(CameraStanceBlend, Raised, DeltaSeconds, 4.f);
	CameraMotionShare *= FMath::Lerp(1.f, CameraStanceMotionShare, CameraStanceBlend);
}

void AAedirPlayerCharacter::UpdateCameraBack(const USkeletalMeshComponent* BodyMesh, float DeltaSeconds)
{
	const float Motion = CameraMotionShare;
	const auto Bone = [BodyMesh](const TCHAR* Name) { return BodyMesh->GetBoneIndex(Name) != INDEX_NONE; };
	if (!BodyMesh || Motion <= 0.f || !Bone(TEXT("spine_05")) || !Bone(TEXT("spine_01")) || !Bone(TEXT("upperarm_l")) || !Bone(TEXT("upperarm_r")) || DeltaSeconds <= KINDA_SMALL_NUMBER)
	{
		// Down, riding the head or looking through the free camera the back is not ridden: what it gave eases away.
		CameraBackOffset = AedirFrame::Ease(CameraBackOffset, FVector::ZeroVector, DeltaSeconds, 6.f);
		CameraBackTurn = AedirFrame::Ease(CameraBackTurn, FRotator::ZeroRotator, DeltaSeconds, 6.f);
		bCameraBackReady = false;
		return;
	}
	const FTransform Actor = GetActorTransform();
	const FVector Back = Actor.InverseTransformPositionNoScale(BodyMesh->GetBoneLocation(TEXT("spine_05")));
	const FVector Across = Actor.InverseTransformVectorNoScale(BodyMesh->GetBoneLocation(TEXT("upperarm_r")) - BodyMesh->GetBoneLocation(TEXT("upperarm_l")));
	const FVector Trunk = Actor.InverseTransformVectorNoScale(BodyMesh->GetBoneLocation(TEXT("spine_05")) - BodyMesh->GetBoneLocation(TEXT("spine_01")));
	// The shoulders' roll (right one down positive) and the trunk's pitch (leaning forward positive), in degrees.
	const FVector2D Angles(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(-Across.Z), static_cast<float>(FMath::Max(FMath::Abs(Across.Y), 1.0)))),
		FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Trunk.X), static_cast<float>(FMath::Max(Trunk.Z, 1.0)))));
	if (!bCameraBackReady)
	{
		CameraBackBaseline = Back;
		CameraBackAngleBaseline = Angles;
		bCameraBackReady = true;
	}
	const float Settle = FMath::Clamp(UE_TWO_PI * CameraBackBaselineHz * DeltaSeconds, 0.f, 1.f);
	CameraBackBaseline += (Back - CameraBackBaseline) * Settle;
	CameraBackAngleBaseline += (Angles - CameraBackAngleBaseline) * Settle;
	// The pelvis already gives the pivot its share of the motion; the back adds what it moves beyond that.
	const FVector Moved = Back - CameraBackBaseline;
	const FVector Wanted = FVector(Moved.X * CameraBackForwardShare, Moved.Y * CameraBackSideShare, Moved.Z * CameraBackUpShare) * Motion;
	CameraBackOffset = AedirFrame::Ease(CameraBackOffset, Wanted.GetClampedToMaxSize(25.f), DeltaSeconds, FMath::Min(CameraBackFollowSpeed, CameraMotionFollow));
	const FVector2D Turned = (Angles - CameraBackAngleBaseline) * (Motion * FMath::Lerp(1.f, CameraStanceTurnShare, CameraStanceBlend));
	// The back's own roll and pitch, and the sway and the bob of it as well: a step to the side tips the view a little that
	// way, and each footfall nods it.
	const FRotator WantedTurn(FMath::Clamp(-Turned.Y * CameraBackPitchShare - static_cast<float>(Moved.Z) * CameraBackBobPitchPerCm * Motion, -4.f, 4.f), 0.f,
		FMath::Clamp(Turned.X * CameraBackRollShare + static_cast<float>(Moved.Y) * CameraBackSwayRollPerCm * Motion, -5.f, 5.f));
	CameraBackTurn = AedirFrame::Ease(CameraBackTurn, WantedTurn, DeltaSeconds, FMath::Min(CameraBackFollowSpeed, CameraMotionFollow));
	if (CameraWatchLeft > 0.f)
	{
		CameraWatchLeft -= DeltaSeconds;
		CameraWatchMin = CameraWatchMin.ComponentMin(CameraBackOffset + CameraRelative);
		CameraWatchMax = CameraWatchMax.ComponentMax(CameraBackOffset + CameraRelative);
		CameraWatchPelvisMin = CameraWatchPelvisMin.ComponentMin(CameraRelative);
		CameraWatchPelvisMax = CameraWatchPelvisMax.ComponentMax(CameraRelative);
		CameraWatchTurnMax = FVector2D(FMath::Max(CameraWatchTurnMax.X, FMath::Abs(static_cast<float>(CameraBackTurn.Roll))), FMath::Max(CameraWatchTurnMax.Y, FMath::Abs(static_cast<float>(CameraBackTurn.Pitch))));
		UE_CLOG(CameraWatchLeft <= 0.f, LogAedir, Display, TEXT("[CameraWatch] the pivot went %.1f cm up and down, %.1f side to side, %.1f fore and aft (from the pelvis alone %.1f, %.1f, %.1f); the view rolled up to %.1f deg and pitched up to %.1f deg (speed %.0f cm/s)"),
			CameraWatchMax.Z - CameraWatchMin.Z, CameraWatchMax.Y - CameraWatchMin.Y, CameraWatchMax.X - CameraWatchMin.X,
			CameraWatchPelvisMax.Z - CameraWatchPelvisMin.Z, CameraWatchPelvisMax.Y - CameraWatchPelvisMin.Y, CameraWatchPelvisMax.X - CameraWatchPelvisMin.X, CameraWatchTurnMax.X, CameraWatchTurnMax.Y, GetVelocity().Size2D());
	}
}

float AAedirPlayerCharacter::GetHeartPulse() const
{
	const double Since = FPlatformTime::Seconds() - LastHeartBeatSeconds;
	return Since < 0.0 ? 0.f : FMath::Clamp(1.f - static_cast<float>(Since) / HeartPulseSeconds, 0.f, 1.f);
}

void AAedirPlayerCharacter::UpdateHurtFeel()
{
	const bool bDead = !Stats || Stats->IsDead();
	const float Health = Stats ? Stats->GetHealth() / FMath::Max(Stats->GetMaxHealth(), 1.f) : 1.f;
	HurtShare = bDead ? 0.f : FMath::Clamp((HurtFromHealthShare - Health) / FMath::Max(HurtFromHealthShare, 0.01f), 0.f, 1.f);
	if (!HeartWave && HurtShare > 0.f)
	{
		BuildHeartbeat();
	}
	const bool bBeat = HurtShare > 0.f && HeartAudio && HeartWave;
	if (bBeat != bHeartBeating)
	{
		bHeartBeating = bBeat;
		UE_LOG(LogAedir, Log, TEXT("[Heart] %s"), bBeat ? *FString::Printf(TEXT("starts to be heard, health %.0f%%"), Health * 100.f) : bDead ? TEXT("stops: dead") : TEXT("is no longer heard"));
		if (!bBeat && HeartAudio)
		{
			HeartAudio->Stop();
			if (HeartWave)
			{
				HeartWave->ResetAudio();
			}
		}
	}
	if (!bBeat)
	{
		return;
	}
	if (!HeartAudio->IsPlaying())
	{
		HeartAudio->Play();
	}
	const double Now = FPlatformTime::Seconds();
	HeartAudio->SetVolumeMultiplier(FMath::Lerp(static_cast<float>(HeartVolumeMinMax.X), static_cast<float>(HeartVolumeMinMax.Y), HurtShare));
	const double Beat = Wounds ? Wounds->GetLastHeartBeat() : -1.0;
	if (Beat > HeardHeartBeat)
	{
		HeardHeartBeat = Beat;
		const float Bpm = Wounds->GetHeartBpm();
		HeartWave->QueueAudio(HeartBeatPcm.GetData(), HeartBeatPcm.Num());
		LastHeartBeatSeconds = Now;
		static const IConsoleVariable* HitLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		UE_CLOG(HitLog && HitLog->GetInt() != 0, LogAedir, Log, TEXT("[Heart] beat at %.0f a minute, volume %.2f, health %.0f%%"), Bpm, HeartAudio->VolumeMultiplier, Health * 100.f);
	}
}

void AAedirPlayerCharacter::HeartWav()
{
	if (!HeartBeatPcm.Num())
	{
		BuildHeartbeat();
	}
	// A plain 16-bit mono wave file.
	TArray<uint8> File;
	const auto Add32 = [&File](uint32 V) { File.Append(reinterpret_cast<uint8*>(&V), 4); };
	const auto Add16 = [&File](uint16 V) { File.Append(reinterpret_cast<uint8*>(&V), 2); };
	const auto AddTag = [&File](const char* Tag) { File.Append(reinterpret_cast<const uint8*>(Tag), 4); };
	AddTag("RIFF");
	Add32(36 + HeartBeatPcm.Num());
	AddTag("WAVE");
	AddTag("fmt ");
	Add32(16);
	Add16(1);
	Add16(1);
	Add32(HeartSampleRate);
	Add32(HeartSampleRate * 2);
	Add16(2);
	Add16(16);
	AddTag("data");
	Add32(HeartBeatPcm.Num());
	File.Append(HeartBeatPcm);
	const FString Path = FPaths::ProjectSavedDir() / TEXT("Heartbeat.wav");
	FFileHelper::SaveArrayToFile(File, *Path);
	UE_LOG(LogAedir, Display, TEXT("[Dev] One heartbeat written to %s"), *FPaths::ConvertRelativePathToFull(Path));
}

void AAedirPlayerCharacter::ApplyLook()
{
	if (!FollowCamera)
	{
		return;
	}
	FPostProcessSettings& Look = FollowCamera->PostProcessSettings;
	Look.bOverride_ColorSaturation = true;
	Look.ColorSaturation = FVector4(1.f, 1.f, 1.f, LookSaturation);
	Look.bOverride_ColorSaturationHighlights = true;
	Look.ColorSaturationHighlights = FVector4(1.f, 1.f, 1.f, LookHighlightSaturation);
	Look.bOverride_ColorContrast = true;
	Look.ColorContrast = FVector4(1.f, 1.f, 1.f, LookContrast);
	Look.bOverride_ColorOffsetShadows = true;
	Look.ColorOffsetShadows = FVector4(0.f, 0.f, 0.f, LookShadowLift);
	Look.bOverride_FilmToe = true;
	Look.FilmToe = LookFilmToe;
	Look.bOverride_LocalExposureShadowContrastScale = true;
	Look.LocalExposureShadowContrastScale = LookShadowContrastScale;
	Look.bOverride_LocalExposureHighlightContrastScale = true;
	Look.LocalExposureHighlightContrastScale = LookHighlightContrastScale;
	FollowCamera->PostProcessBlendWeight = 1.f;
}

static TAutoConsoleVariable<int32> CVarAedirLook(TEXT("aedir.Look"), 1, TEXT("1: the camera's own softer grading of the world (LookSaturation and on); 0: the engine's and the level's alone, to compare."));

FString AAedirPlayerCharacter::DevLookInfo() const
{
	const FPostProcessSettings* Look = FollowCamera ? &FollowCamera->PostProcessSettings : nullptr;
	return FString::Printf(TEXT("[Look] grading %s, saturation %.2f, darkness %.2f, time %.2f, knocked out %d, dead %d"), CVarAedirLook.GetValueOnGameThread() != 0 ? TEXT("on") : TEXT("off"),
		Look ? Look->ColorSaturation.W : 0.f, SenseDarkness, GetWorld() ? GetWorld()->GetWorldSettings()->TimeDilation : 1.f, Stats && Stats->IsKnockedOut() ? 1 : 0, Stats && Stats->IsDead() ? 1 : 0);
}

void AAedirPlayerCharacter::UpdateSenseView()
{
	// Read in real seconds: dying slows time itself.
	const float Real = static_cast<float>(FApp::GetDeltaTime());
	const bool bAlone = GetNetMode() == NM_Standalone;
	const bool bDead = Stats && Stats->IsDead();
	float Grey = 0.f;
	if (bDead)
	{
		DeathRealSeconds = DeathRealSeconds < 0.f ? 0.f : DeathRealSeconds + Real;
		const float Slow = FMath::SmoothStep(0.f, FMath::Max(DeathSlowSeconds, 0.01f), DeathRealSeconds);
		if (bAlone && !bPhotoCamera)
		{
			UGameplayStatics::SetGlobalTimeDilation(this, FMath::Lerp(1.f, DeathTimeDilation, Slow));
		}
		Grey = FMath::SmoothStep(0.f, FMath::Max(DeathGreySeconds, 0.01f), DeathRealSeconds);
		SenseDarkness = DeathDarkness * FMath::SmoothStep(0.f, FMath::Max(DeathDarkSeconds, 0.01f), DeathRealSeconds);
	}
	else
	{
		// Back from the dead (brought round, or a new body): time runs as it did.
		if (DeathRealSeconds >= 0.f)
		{
			DeathRealSeconds = -1.f;
			if (bAlone && !bPhotoCamera)
			{
				UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
			}
		}
		const bool bOut = Stats && Stats->IsKnockedOut();
		const float In = Real / FMath::Max(KnockoutFadeSeconds, 0.01f);
		SenseOutShare = bOut ? FMath::Min(SenseOutShare + In, 1.f) : FMath::Max(SenseOutShare - Real / FMath::Max(WakeDarkSeconds, 0.01f), 0.f);
		SenseGreyShare = bOut ? FMath::Min(SenseGreyShare + In, 1.f) : FMath::Max(SenseGreyShare - Real / FMath::Max(WakeColourSeconds, 0.01f), 0.f);
		SenseDarkness = KnockoutDarkness * FMath::SmoothStep(0.f, 1.f, SenseOutShare);
		Grey = FMath::SmoothStep(0.f, 1.f, SenseGreyShare);
	}
	if (FollowCamera)
	{
		const bool bGraded = CVarAedirLook.GetValueOnGameThread() != 0;
		FollowCamera->PostProcessSettings.ColorSaturation = FVector4(1.f, 1.f, 1.f, (bGraded ? LookSaturation : 1.f) * (1.f - Grey));
		FollowCamera->PostProcessSettings.ColorSaturationHighlights = FVector4(1.f, 1.f, 1.f, (bGraded ? LookHighlightSaturation : 1.f) * (1.f - Grey));
		FollowCamera->PostProcessSettings.bOverride_ColorSaturationHighlights = bGraded;
		FollowCamera->PostProcessSettings.bOverride_ColorContrast = bGraded;
		FollowCamera->PostProcessSettings.bOverride_ColorOffsetShadows = bGraded;
		FollowCamera->PostProcessSettings.bOverride_FilmToe = bGraded;
		FollowCamera->PostProcessSettings.bOverride_LocalExposureShadowContrastScale = bGraded;
		FollowCamera->PostProcessSettings.bOverride_LocalExposureHighlightContrastScale = bGraded;
	}
}

void AAedirPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!IsLocallyControlled())
	{
		return;
	}
	UpdateSenseView();
	UpdateHurtFeel();

	if (!IsMenuOpen() && !IsCharacterCreationOpen())
	{
		const APlayerController* PlayerController = Cast<APlayerController>(GetController());
		const float ForwardKeyValue = IsWalkKeyDown(PlayerController, EKeys::W) ? 1.f : 0.f;
		const float BackwardKeyValue = IsWalkKeyDown(PlayerController, EKeys::S) ? 1.f : 0.f;
		const float RightKeyValue = IsWalkKeyDown(PlayerController, EKeys::D) ? 1.f : 0.f;
		const float LeftKeyValue = IsWalkKeyDown(PlayerController, EKeys::A) ? 1.f : 0.f;
		const FVector2D MoveInput = FVector2D(RightKeyValue - LeftKeyValue, ForwardKeyValue - BackwardKeyValue) + DevAutoMove;
		if (bNoclip)
		{
			// Flying, forward is where the view looks, up or down too; Space rises and Ctrl sinks, Shift goes faster.
			const FRotationMatrix View(GetControlRotation());
			const float Rise = (IsWalkKeyDown(PlayerController, EKeys::SpaceBar) ? 1.f : 0.f) - (IsWalkKeyDown(PlayerController, EKeys::LeftControl) ? 1.f : 0.f);
			const FVector Way = View.GetUnitAxis(EAxis::X) * MoveInput.Y + View.GetUnitAxis(EAxis::Y) * MoveInput.X + FVector::UpVector * Rise;
			if (UCharacterMovementComponent* Move = GetCharacterMovement())
			{
				Move->MaxFlySpeed = NoclipSpeed * (PlayerController && PlayerController->IsInputKeyDown(EKeys::LeftShift) ? NoclipFastShare : 1.f);
			}
			AddMovementInput(Way.GetClampedToMaxSize(1.0), 1.f);
		}
		else
		{
			MoveLocal(MoveInput.GetClampedToMaxSize(1.0));
		}
		// Down on the ground the walking keys get the body up: held, it lifts its hips up and over to the way they go, as seen
		// from the camera, and turns round to face it; let go, it sinks back.
		DevHeldKeysLeft = FMath::Max(DevHeldKeysLeft - DeltaSeconds, 0.f);
		const FVector2D Keys = DevHeldKeysLeft > 0.f ? FVector2D(DevHeldKeys.Y, DevHeldKeys.X) : FVector2D(MoveInput.X, MoveInput.Y);
		if (Balance && (Balance->IsRagdoll() || Balance->IsGettingUp()) && Keys.Size() > 0.5)
		{
			const FRotator CameraYaw(0.f, GetControlRotation().Yaw, 0.f);
			const FVector KeyWay = FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::X) * Keys.Y + FRotationMatrix(CameraYaw).GetUnitAxis(EAxis::Y) * Keys.X;
			Balance->RequestGetUp(KeyWay.GetClampedToMaxSize(1.0));
		}
		// For tests left to run by themselves: the body gets up on its own whenever it can, the way it lies.
		static const IConsoleVariable* AutoGetUp = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.AutoGetUp"));
		if (AutoGetUp && AutoGetUp->GetInt() != 0 && Balance && (Balance->IsRagdoll() || Balance->IsGettingUp()))
		{
			Balance->RequestGetUp(FVector::ZeroVector);
		}
	}

	UpdateLockOn(DeltaSeconds);
	UpdateTutorialObjectives();
	UpdateFollowerKey(DeltaSeconds);
	UpdateHandUseHold(DeltaSeconds);
	UpdateSwingInput(DeltaSeconds);

	// The view as it was drawn last frame, against what the body was doing: for finding where it jumps.
	if (CVarAedirCameraLog.GetValueOnGameThread() != 0)
	{
		const APlayerController* ViewController = Cast<APlayerController>(GetController());
		if (ViewController && ViewController->PlayerCameraManager)
		{
			const FMinimalViewInfo& Seen = ViewController->PlayerCameraManager->GetCameraCacheView();
			UE_LOG(LogAedir, Log, TEXT("[CameraLog] t %.3f loc %.1f %.1f %.1f rot %.2f %.2f %.2f fov %.1f | control %.2f %.2f | down %d hoist %d up %d settle %d fight %.2f photo %d | arm %.1f pivot %.1f %.1f %.1f back %.1f %.1f %.1f turn %.2f %.2f | actor %.1f %.1f %.1f yaw %.1f"),
				GetWorld()->GetTimeSeconds(), Seen.Location.X, Seen.Location.Y, Seen.Location.Z, Seen.Rotation.Pitch, Seen.Rotation.Yaw, Seen.Rotation.Roll, Seen.FOV,
				GetControlRotation().Pitch, GetControlRotation().Yaw, Balance && Balance->IsRagdoll() ? 1 : 0, Balance && Balance->IsHoisting() ? 1 : 0, Balance && Balance->IsGettingUp() ? 1 : 0,
				Balance && Balance->IsSettling() ? 1 : 0, FightCameraAlpha, bPhotoCamera ? 1 : 0, CameraBoom ? CameraBoom->TargetArmLength : 0.f, CameraRelative.X, CameraRelative.Y, CameraRelative.Z,
				CameraBackOffset.X, CameraBackOffset.Y, CameraBackOffset.Z, CameraBackTurn.Pitch, CameraBackTurn.Roll, GetActorLocation().X, GetActorLocation().Y, GetActorLocation().Z, GetActorRotation().Yaw);
		}
	}

	if (bDebugBody)
	{
		DrawDebugBody();
	}
}

void AAedirPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (!PlayerInputComponent)
	{
		return;
	}


	// The mouse and Z are heard while the game is paused too: the photo camera stops the world and still goes round it.
	PlayerInputComponent->BindAxisKey(EKeys::MouseX, this, &AAedirPlayerCharacter::HandleMouseX).bExecuteWhenPaused = true;
	PlayerInputComponent->BindAxisKey(EKeys::MouseY, this, &AAedirPlayerCharacter::HandleMouseY).bExecuteWhenPaused = true;
	PlayerInputComponent->BindAxisKey(EKeys::MouseWheelAxis, this, &AAedirPlayerCharacter::HandleMouseWheel).bExecuteWhenPaused = true;

	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Pressed, this, &AAedirPlayerCharacter::HandleRunPressed);
	PlayerInputComponent->BindKey(EKeys::LeftShift, IE_Released, this, &AAedirPlayerCharacter::HandleRunReleased);

	PlayerInputComponent->BindKey(EKeys::LeftControl, IE_Pressed, this, &AAedirPlayerCharacter::HandleCrouchPressed);
	PlayerInputComponent->BindKey(EKeys::LeftControl, IE_Released, this, &AAedirPlayerCharacter::HandleCrouchReleased);

	PlayerInputComponent->BindKey(EKeys::V, IE_Pressed, this, &AAedirPlayerCharacter::HandleViewTogglePressed);
	PlayerInputComponent->BindKey(EKeys::V, IE_Released, this, &AAedirPlayerCharacter::HandleViewToggleReleased);
	PlayerInputComponent->BindKey(EKeys::Z, IE_Pressed, this, &AAedirPlayerCharacter::HandleHeadCameraPressed).bExecuteWhenPaused = true;

	PlayerInputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AAedirPlayerCharacter::HandleMenuTogglePressed);
	PlayerInputComponent->BindKey(EKeys::J, IE_Pressed, this, &AAedirPlayerCharacter::HandleJournalPressed);
	PlayerInputComponent->BindKey(EKeys::M, IE_Pressed, this, &AAedirPlayerCharacter::HandleMapPressed);
	PlayerInputComponent->BindKey(EKeys::K, IE_Pressed, this, &AAedirPlayerCharacter::HandleSkillsPressed);
	PlayerInputComponent->BindKey(EKeys::U, IE_Pressed, this, &AAedirPlayerCharacter::HandleWaitPressed);
	PlayerInputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AAedirPlayerCharacter::HandlePausePressed);

	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AAedirPlayerCharacter::HandleJumpPressed);
	PlayerInputComponent->BindKey(EKeys::SpaceBar, IE_Released, this, &AAedirPlayerCharacter::HandleJumpReleased);

	// The left mouse button works the right hand and the right button the left hand.
	PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AAedirPlayerCharacter::HandleRightGuardPressed);
	PlayerInputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &AAedirPlayerCharacter::HandleRightGuardReleased);
	PlayerInputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AAedirPlayerCharacter::HandleLeftGuardPressed);
	PlayerInputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &AAedirPlayerCharacter::HandleLeftGuardReleased);

	PlayerInputComponent->BindKey(EKeys::Q, IE_Pressed, this, &AAedirPlayerCharacter::HandleLeftHandPressed);
	PlayerInputComponent->BindKey(EKeys::Q, IE_Released, this, &AAedirPlayerCharacter::HandleLeftHandReleased);
	PlayerInputComponent->BindKey(EKeys::E, IE_Pressed, this, &AAedirPlayerCharacter::HandleRightHandPressed);
	PlayerInputComponent->BindKey(EKeys::E, IE_Released, this, &AAedirPlayerCharacter::HandleRightHandReleased);

	// A hand goes across the body to the belt, so T works the left side of the belt with the right hand and Y the right side with the left.
	// T uses what the right hand holds, Y what the left one holds.
	PlayerInputComponent->BindKey(EKeys::T, IE_Pressed, this, &AAedirPlayerCharacter::HandleRightUsePressed);
	PlayerInputComponent->BindKey(EKeys::T, IE_Released, this, &AAedirPlayerCharacter::HandleRightUseReleased);
	PlayerInputComponent->BindKey(EKeys::Y, IE_Pressed, this, &AAedirPlayerCharacter::HandleLeftUsePressed);
	PlayerInputComponent->BindKey(EKeys::Y, IE_Released, this, &AAedirPlayerCharacter::HandleLeftUseReleased);

	PlayerInputComponent->BindKey(EKeys::F, IE_Pressed, this, &AAedirPlayerCharacter::HandleTalkPressed);
	PlayerInputComponent->BindKey(EKeys::G, IE_Pressed, this, &AAedirPlayerCharacter::HandleHeadbuttPressed);
	PlayerInputComponent->BindKey(EKeys::X, IE_Pressed, this, &AAedirPlayerCharacter::HandleChangeHandsPressed);
	PlayerInputComponent->BindKey(EKeys::LeftAlt, IE_Pressed, this, &AAedirPlayerCharacter::HandleThrustPressed);
	PlayerInputComponent->BindKey(EKeys::LeftAlt, IE_Released, this, &AAedirPlayerCharacter::HandleThrustReleased);
	PlayerInputComponent->BindKey(EKeys::R, IE_Pressed, this, &AAedirPlayerCharacter::HandleTurnWeaponPressed);
	// The key under Esc types " on a Turkish keyboard, and is known by that.
	PlayerInputComponent->BindKey(EKeys::Tilde, IE_Pressed, this, &AAedirPlayerCharacter::ToggleConsole);
	PlayerInputComponent->BindKey(EKeys::Quote, IE_Pressed, this, &AAedirPlayerCharacter::ToggleConsole);
	PlayerInputComponent->BindKey(EKeys::C, IE_Pressed, this, &AAedirPlayerCharacter::HandleDynamicKickPressed);
	PlayerInputComponent->BindKey(EKeys::B, IE_Pressed, this, &AAedirPlayerCharacter::HandlePointPressed);
	PlayerInputComponent->BindKey(EKeys::H, IE_Pressed, this, &AAedirPlayerCharacter::HandleSurrenderPressed);
	PlayerInputComponent->BindKey(EKeys::H, IE_Released, this, &AAedirPlayerCharacter::HandleSurrenderReleased);
	PlayerInputComponent->BindKey(EKeys::CapsLock, IE_Pressed, this, &AAedirPlayerCharacter::HandleLockOnTogglePressed);
	if (SlowMotion)
	{
		PlayerInputComponent->BindKey(EKeys::N, IE_Pressed, SlowMotion.Get(), &UAedirSlowMotionComponent::Toggle);
	}
}

bool AAedirPlayerCharacter::HasHandsUp() const
{
	return Gesture && Gesture->AreHandsUp();
}

void AAedirPlayerCharacter::HandlePointPressed()
{
	if (Gesture && !IsMenuOpen() && !IsCharacterCreationOpen())
	{
		Gesture->SetPointing(!Gesture->IsPointing());
	}
}

void AAedirPlayerCharacter::HandleSurrenderPressed()
{
	if (!Gesture || IsMenuOpen() || IsCharacterCreationOpen() || (Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut())))
	{
		return;
	}
	// Held, the hands go up; pressed again once they are up, they come down.
	Gesture->SetSurrendering(!Gesture->HasSurrendered());
}

void AAedirPlayerCharacter::HandleSurrenderReleased()
{
	// Let go before the hands are up, they go down again.
	if (Gesture && Gesture->IsSurrendering() && !Gesture->HasSurrendered())
	{
		Gesture->SetSurrendering(false);
	}
}

void AAedirPlayerCharacter::HandleLockOnTogglePressed()
{
	bLockOnEnabled = !bLockOnEnabled;
	LockOnTarget.Reset();
	if (const APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		if (UAedirTravelSubsystem* Travel = PlayerController->GetLocalPlayer() ? PlayerController->GetLocalPlayer()->GetSubsystem<UAedirTravelSubsystem>() : nullptr)
		{
			Travel->ShowNotification(bLockOnEnabled ? NSLOCTEXT("Aedir", "LockOnOn", "Target lock on") : NSLOCTEXT("Aedir", "LockOnOff", "Target lock off"), 2.f);
		}
	}
}

AAedirCreature* AAedirPlayerCharacter::FindLockOnTarget(float ConeDegrees) const
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController || !GetWorld())
	{
		return nullptr;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	PlayerController->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector Look = ViewRotation.Vector();
	const float MinCos = FMath::Cos(FMath::DegreesToRadians(ConeDegrees > 0.f ? ConeDegrees : LockOnConeDegrees));

	// The living creature nearest to where the view points, among those close enough; a little further away counts a little.
	AAedirCreature* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		AAedirCreature* Other = *It;
		// Never a friend; an enemy always before anyone else in view.
		if (!Other || Other == this || (Other->Stats && Other->Stats->IsDead()) || IsFriendOf(Other))
		{
			continue;
		}
		// One lying on the ground lies well below the level view: it is found by which way round it lies, not how far down.
		const USkeletalMeshComponent* OtherMesh = Other->GetMesh();
		const bool bDown = Other->Balance && Other->Balance->IsRagdoll() && OtherMesh && OtherMesh->GetBoneIndex(TEXT("spine_03")) != INDEX_NONE;
		const FVector Chest = bDown ? OtherMesh->GetBoneLocation(TEXT("spine_03")) : Other->GetActorLocation() + FVector(0.f, 0.f, 40.f);
		const FVector To = Chest - ViewLocation;
		const float Distance = static_cast<float>((bDown ? Chest - GetActorLocation() : Other->GetActorLocation() - GetActorLocation()).Size2D());
		const float Cos = static_cast<float>(bDown ? FVector::DotProduct(To.GetSafeNormal2D(), Look.GetSafeNormal2D()) : FVector::DotProduct(To.GetSafeNormal(), Look));
		if (Distance > LockOnRangeCm || Cos < MinCos)
		{
			continue;
		}
		const float Score = FMath::Acos(FMath::Clamp(Cos, -1.f, 1.f)) + Distance / LockOnRangeCm * 0.25f + (IsEnemyOf(Other) ? 0.f : PlayerLockOnNonEnemyPenalty);
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Other;
		}
	}
	return Best;
}

FName AAedirPlayerCharacter::FindLockOnBone(const AAedirCreature* Target) const
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	const USkeletalMeshComponent* TargetMesh = Target ? Target->GetMesh() : nullptr;
	if (!PlayerController || !TargetMesh)
	{
		return NAME_None;
	}
	FVector ViewLocation;
	FRotator ViewRotation;
	PlayerController->GetPlayerViewPoint(ViewLocation, ViewRotation);
	const FVector Look = ViewRotation.Vector();
	static const FName Bones[] = { TEXT("head"), TEXT("neck_01"), TEXT("spine_05"), TEXT("spine_04"), TEXT("spine_03"), TEXT("spine_02"), TEXT("pelvis"),
		TEXT("clavicle_l"), TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("clavicle_r"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"),
		TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r") };
	FName Best = NAME_None;
	double BestCos = -2.0;
	for (const FName& Bone : Bones)
	{
		if (TargetMesh->GetBoneIndex(Bone) == INDEX_NONE)
		{
			continue;
		}
		const double Cos = FVector::DotProduct((TargetMesh->GetBoneLocation(Bone) - ViewLocation).GetSafeNormal(), Look);
		if (Cos > BestCos)
		{
			BestCos = Cos;
			Best = Bone;
		}
	}
	return Best;
}

void AAedirPlayerCharacter::UpdateLockOn(float DeltaSeconds)
{
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	// The older guard, or a fist's (or blade's) button held down.
	const bool bOldGuard = Combat && Combat->IsInFightStance();
	const bool bGuard = bOldGuard || (FistArms && FistArms->IsSteering());
	// Down, getting up, or walking after its fall: the view lets go until the feet are back under the body.
	const bool bDown = Balance && (Balance->IsRagdoll() || Balance->IsGettingUp() || Balance->IsStumbling());
	if (!bLockOnEnabled || !bGuard || bDown || !PlayerController || IsMenuOpen())
	{
		LockOnTarget.Reset();
		return;
	}

	AAedirCreature* Target = LockOnTarget.Get();
	// The one locked on to has fallen: the view goes on to whoever is nearest to where it looks, further round than a new lock.
	const bool bKilled = (Target && Target->Stats && Target->Stats->IsDead()) || LockOnTarget.IsStale();
	const bool bLost = !Target || (Target->Stats && Target->Stats->IsDead()) || FVector::Dist(Target->GetActorLocation(), GetActorLocation()) > LockOnRangeCm * 1.4f;
	// Held on someone who is no enemy, the view goes over to an enemy as soon as one comes into it.
	const AAedirCreature* Better = !bLost && !IsEnemyOf(Target) ? FindLockOnTarget() : nullptr;
	if (bLost || (Better && Better != Target && IsEnemyOf(Better)))
	{
		Target = FindLockOnTarget(bKilled ? LockOnSwitchConeDegrees : 0.f);
		LockOnTarget = Target;
		LockOnBone = FindLockOnBone(Target);
		UE_CLOG(Target != nullptr, LogAedir, Log, TEXT("[LockOn] The view locks on %s's %s."), *GetNameSafe(Target), *LockOnBone.ToString());
	}
	if (!Target)
	{
		if (!bOldGuard)
		{
			return;
		}
		// With nobody to look at, the guard still brings the view down over the shoulder.
		FRotator Control = PlayerController->GetControlRotation();
		const float Pitch = AedirFrame::Ease(static_cast<float>(FRotator::NormalizeAxis(Control.Pitch)), FightViewPitch, DeltaSeconds, FightViewPitchSpeed);
		PlayerController->SetControlRotation(FRotator(Pitch, Control.Yaw, Control.Roll));
		return;
	}

	// The view turns to a little under the target's head, or where its body lies, and keeps it there while the guard is held:
	// standing, that is straight across at him, not down at his belly.
	FVector Aim = Target->GetActorLocation() + FVector(0.f, 0.f, 30.f);
	// The part it locked on to, while it is still on the body; else a little under the head.
	const bool bBoneOn = !LockOnBone.IsNone() && !(Target->Wounds && [&]()
	{
		const USkeletalMeshComponent* TargetMesh = Target->GetMesh();
		for (FName Bone = LockOnBone; !Bone.IsNone() && TargetMesh; Bone = TargetMesh->GetParentBone(Bone))
		{
			if (Target->Wounds->IsSevered(Bone))
			{
				return true;
			}
		}
		return false;
	}());
	if (const USkeletalMeshComponent* TargetMesh = Target->GetMesh(); bBoneOn && TargetMesh && TargetMesh->GetBoneIndex(LockOnBone) != INDEX_NONE)
	{
		Aim = TargetMesh->GetBoneLocation(LockOnBone);
	}
	else if (const USkeletalMeshComponent* HeadMesh = Target->GetMesh(); HeadMesh && HeadMesh->GetBoneIndex(TEXT("head")) != INDEX_NONE)
	{
		Aim = HeadMesh->GetBoneLocation(TEXT("head")) - FVector(0.f, 0.f, LockOnAimBelowHeadCm);
	}
	// Measured from the player's own head, not from the camera: the camera rises and sinks with the view's tilt, and
	// measured from it the view would chase itself up or down.
	// A standing one is looked at from the camera itself, so the part it locked on to sits in the middle of the view: from
	// the head, with the camera above and behind it, the middle of the view fell on the belly. The camera turning about the
	// player as the view tips only shifts its place a little each frame, and the turn below follows it there smoothly.
	const bool bFromCamera = !(Target->Balance && Target->Balance->IsRagdoll()) && PlayerController->PlayerCameraManager;
	const FVector Pivot = bFromCamera ? PlayerController->PlayerCameraManager->GetCameraLocation()
		: GetMesh() && GetMesh()->GetBoneIndex(TEXT("head")) != INDEX_NONE ? GetMesh()->GetBoneLocation(TEXT("head")) : GetPawnViewLocation();
	// Close in, the height between the two counts as if seen from LockOnLevelDistanceCm away, or the view would tip down
	// steeply at a foe at arm's length.
	// One lying down is looked at in the middle of the body, the place followed smoothly, and the way to turn is taken from
	// the player's own feet: the head of a body on the ground is thrown about and lies near the player's own, which itself
	// moves as the body turns, and turning after it the view went round and round.
	const bool bTargetDown = Target->Balance && Target->Balance->IsRagdoll();
	if (bTargetDown)
	{
		if (const USkeletalMeshComponent* TargetMesh = Target->GetMesh(); TargetMesh && TargetMesh->GetBoneIndex(TEXT("spine_03")) != INDEX_NONE)
		{
			Aim = TargetMesh->GetBoneLocation(TEXT("spine_03"));
		}
		LockOnDownAim = LockOnDownAimOf.Get() == Target ? AedirFrame::Ease(LockOnDownAim, Aim, DeltaSeconds, LockOnDownAimFollowSpeed) : Aim;
		LockOnDownAimOf = Target;
		Aim = LockOnDownAim;
	}
	else
	{
		LockOnDownAimOf.Reset();
	}
	const FVector ToAim = Aim - Pivot;
	const double Across = FMath::Max(ToAim.Size2D(), static_cast<double>(bTargetDown ? LockOnDownLevelDistanceCm : bFromCamera ? LockOnCameraLevelDistanceCm : LockOnLevelDistanceCm));
	FRotator Want = ToAim.Rotation();
	Want.Pitch = FMath::RadiansToDegrees(FMath::Atan2(ToAim.Z, Across));
	FRotator Control = PlayerController->GetControlRotation();
	const FVector FromFeet = Aim - GetActorLocation();
	if (bTargetDown)
	{
		Want.Yaw = FromFeet.Size2D() < LockOnStillYawCm ? Control.Yaw : FromFeet.Rotation().Yaw;
	}
	// Down at one lying on the ground, but never steeper than this.
	const float WantPitch = FMath::Clamp(static_cast<float>(FRotator::NormalizeAxis(Want.Pitch)) + (bFromCamera ? 0.f : LockOnPitchLiftDegrees), bTargetDown ? LockOnDownSteepestPitch : LockOnSteepestPitch, LockOnHighestPitch);
	static const IConsoleVariable* LockLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	UE_CLOG(GFrameCounter % 10 == 0 && LockLog && LockLog->GetInt() != 0, LogAedir, Log, TEXT("[LockOn] Looking at %s%s's %s: wanted pitch %.1f, the view at %.1f, yaw wanted %.1f, the view at %.1f; the middle of the view on its %s"), *GetNameSafe(Target), bTargetDown ? TEXT(" (down)") : TEXT(""), *LockOnBone.ToString(), WantPitch,
		static_cast<float>(FRotator::NormalizeAxis(Control.Pitch)), static_cast<float>(FRotator::NormalizeAxis(Want.Yaw)), static_cast<float>(FRotator::NormalizeAxis(Control.Yaw)), *FindLockOnBone(Target).ToString());
	const FRotator Turned = AedirFrame::Ease(Control, FRotator(FMath::Clamp(WantPitch, MinViewPitch, MaxViewPitch), Want.Yaw, Control.Roll), DeltaSeconds, LockOnTurnSpeed);
	PlayerController->SetControlRotation(FRotator(Turned.Pitch, Turned.Yaw, Control.Roll));
}

void AAedirPlayerCharacter::ApplyViewPitchLimits()
{
	if (!IsLocallyControlled())
	{
		return;
	}

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController || !PlayerController->PlayerCameraManager)
	{
		return;
	}

	PlayerController->PlayerCameraManager->ViewPitchMin = MinViewPitch;
	PlayerController->PlayerCameraManager->ViewPitchMax = MaxViewPitch;
}

float AAedirPlayerCharacter::GetSteeringCameraShare() const
{
	return FistArms ? FistArms->CameraShare : 0.f;
}

void AAedirPlayerCharacter::HandleMouseX(float Value)
{
	// While a guard is held the mouse mostly moves the arm; the camera still follows a few percent of it.
	const bool bFighting = Combat && Combat->IsInFightStance();
	const FAedirGameplaySettings& Settings = UAedirSettingsSubsystem::GetValues();
	const float CameraValue = Value * Settings.MouseSensitivity;
	if (bPhotoCamera && PhotoOrbit)
	{
		PhotoOrbit->AddTurn(CameraValue, 0.f);
		return;
	}
	// Paused for anything else the mouse is let be, or what it did would all land at once when the game goes on.
	if (GetWorld()->IsPaused())
	{
		return;
	}
	if (bOrbitHeld && CameraBoom)
	{
		// The camera alone goes round; the body, its view and the arms are left as they are.
		OrbitOffset.Yaw += CameraValue * PlayerOrbitDegreesPerInput;
		OrbitTurnedDegrees += FMath::Abs(CameraValue * PlayerOrbitDegreesPerInput);
		bOrbitMoved |= OrbitTurnedDegrees > ViewTapMaxTurnDegrees;
		return;
	}
	// While a fist's button is down the mouse works the fists; the view only follows a small share of it.
	if (FistArms && FistArms->IsSteering())
	{
		PendingMouseDelta.X += Value * Settings.WeaponSensitivity;
		AddControllerYawInput(CameraValue * FistArms->CameraShare);
		return;
	}
	// Steering a weapon in both hands, or a thing held in them, the view goes as with one in a single hand: the mouse moves
	// what is held, and the view, with the body after it, follows a small share of it all the time. Turned only once the
	// weapon was at the end of its travel, the view stood still and then swung round at the mouse's whole speed, faster
	// than the body could turn after it.
	const bool bSteering = Combat && Combat->IsSteeringWeapon();
	AddControllerYawInput(bSteering ? CameraValue * GetSteeringCameraShare() : (bFighting ? CameraValue * FightCameraMouseScale : CameraValue));
	if (!FMath::IsNearlyZero(Value))
	{
		LastLookInputSeconds = 0.f;
	}

	PendingMouseDelta.X += Value * Settings.WeaponSensitivity;
}

void AAedirPlayerCharacter::HandleMouseY(float Value)
{
	const bool bFighting = Combat && Combat->IsInFightStance();
	const FAedirGameplaySettings& Settings = UAedirSettingsSubsystem::GetValues();
	const float CameraValue = (Settings.bInvertMouseY ? Value : -Value) * Settings.MouseSensitivity;
	if (bPhotoCamera && PhotoOrbit)
	{
		PhotoOrbit->AddTurn(0.f, -CameraValue);
		return;
	}
	// Paused for anything else the mouse is let be, or what it did would all land at once when the game goes on.
	if (GetWorld()->IsPaused())
	{
		return;
	}
	if (bOrbitHeld && CameraBoom)
	{
		OrbitOffset.Pitch = FMath::Clamp(OrbitOffset.Pitch - CameraValue * PlayerOrbitDegreesPerInput, -70.0, 70.0);
		OrbitTurnedDegrees += FMath::Abs(CameraValue * PlayerOrbitDegreesPerInput);
		bOrbitMoved |= OrbitTurnedDegrees > ViewTapMaxTurnDegrees;
		return;
	}
	if (FistArms && FistArms->IsSteering())
	{
		PendingMouseDelta.Y += Value * Settings.WeaponSensitivity;
		AddControllerPitchInput(CameraValue * FistArms->CameraShare);
		return;
	}
	AddControllerPitchInput(Combat && Combat->IsSteeringWeapon() ? CameraValue * GetSteeringCameraShare() : (bFighting ? CameraValue * FightCameraMouseScale : CameraValue));
	if (!FMath::IsNearlyZero(Value))
	{
		LastLookInputSeconds = 0.f;
	}

	PendingMouseDelta.Y += Value * Settings.WeaponSensitivity;
}

void AAedirPlayerCharacter::HandleMouseWheel(float Value)
{
	if (bPhotoCamera && PhotoOrbit)
	{
		PhotoOrbit->AddSpeed(Value);
		return;
	}
	// Paused for anything else the mouse is let be, or what it did would all land at once when the game goes on.
	if (GetWorld()->IsPaused())
	{
		return;
	}
	if (!Combat || Value == 0.f)
	{
		return;
	}

	// A raised fist takes the wheel to set its reach; everything else zooms the camera.
	bool bFistRaised = false;
	for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
	{
		if (Combat->IsGuardActive(Hand) && !(Interaction && Interaction->GetHeldItem(Hand)))
		{
			Combat->AddExtensionInput(Hand, Value);
			bFistRaised = true;
		}
	}

	if (!bFistRaised)
	{
		CameraZoomTargetCm = FMath::Clamp(CameraZoomTargetCm - Value * CameraZoomStepCm, CameraZoomMinCm, CameraZoomMaxCm);
	}
}

void AAedirPlayerCharacter::HandleRunPressed()
{
	SetWantsToRun(true);
}

void AAedirPlayerCharacter::HandleRunReleased()
{
	SetWantsToRun(false);
}

void AAedirPlayerCharacter::HandleCrouchPressed()
{
	if (bNoclip)
	{
		return;
	}
	// Hands up in the fight stance or with a blade raised it crouches all the same.
	bCrouchKeyHeard = true;
	bCrouchedBeforePress = GetCharacterMovement() && GetCharacterMovement()->bWantsToCrouch;
	CrouchPressTime = GetWorld()->GetTimeSeconds();
	UE_CLOG(CVarAedirKeyLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Keys] t %.3f crouch pressed"), GetWorld()->GetTimeSeconds());
	SetWantsToCrouch(true);
}

void AAedirPlayerCharacter::HandleCrouchReleased()
{
	// A press never heard (pressed flying free, or while the game was paused) has nothing to let go of.
	if (!bCrouchKeyHeard)
	{
		return;
	}
	bCrouchKeyHeard = false;
	// A tap that crouched the body leaves it crouched; a second tap, or a longer hold, stands it up as the key comes up.
	const bool bTap = GetWorld()->GetTimeSeconds() - CrouchPressTime <= CrouchTapSeconds;
	UE_CLOG(CVarAedirKeyLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Keys] t %.3f crouch let go"), GetWorld()->GetTimeSeconds());
	if (!bCrouchToggle || bCrouchedBeforePress || !bTap)
	{
		SetWantsToCrouch(false);
	}
}

void AAedirPlayerCharacter::HandleJumpPressed()
{
	if (bNoclip)
	{
		return;
	}
	// The press only starts the clock: let go soon it is a tap and jumps, held on it lies the body down and never jumps.
	DropJumpKey();
	bJumpKeyHeard = true;
	UE_CLOG(CVarAedirKeyLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Keys] t %.3f jump pressed"), GetWorld()->GetTimeSeconds());
	GetWorldTimerManager().SetTimer(JumpHoldTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		// This timer is running: it is not to be cleared from inside itself.
		JumpHoldTimer.Invalidate();
		DropJumpKey();
		// In the air there is nothing to lie down on.
		if (Balance && !bNoclip && !(GetCharacterMovement() && GetCharacterMovement()->IsFalling()))
		{
			bJumpLyingDown = true;
			Balance->SetLyingDown(true);
		}
	}), JumpTapSeconds, false);
	// Both ways the body goes down first, so the dip before a jump begins now; the jump waits in it for the key to come up.
	UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement());
	if (Movement && !bIsCrouched && !HasHandsUp())
	{
		Movement->BeginJumpWindup(true);
	}
}

void AAedirPlayerCharacter::HandleJumpReleased()
{
	// Let go while lying down: it stops there, and stands back up unless already most of the way down.
	const bool bJump = bJumpKeyHeard && !bNoclip && !HasHandsUp();
	UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement());
	const bool bAlreadyDipping = bJump && Movement && Movement->ReleaseJumpWindup();
	DropJumpKey();
	if (bJump)
	{
		UE_CLOG(CVarAedirKeyLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Keys] t %.3f jump tapped"), GetWorld()->GetTimeSeconds());
		if (!bAlreadyDipping)
		{
			StartJump();
		}
	}
}

void AAedirPlayerCharacter::DropJumpKey()
{
	bJumpKeyHeard = false;
	GetWorldTimerManager().ClearTimer(JumpHoldTimer);
	if (UAedirCharacterMovementComponent* Movement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement()))
	{
		Movement->CancelJumpWindup();
	}
	if (bJumpLyingDown && Balance)
	{
		Balance->SetLyingDown(false);
	}
	bJumpLyingDown = false;
}

void AAedirPlayerCharacter::HandleLeftGuardPressed()
{
	if (HasHandsUp())
	{
		return;
	}
	// With a weapon held in both hands the right button means two things: clicked, the hand slides up onto the blade or
	// back; held down, the left hand lets go and is raised on its own. Anything else raises the left guard at once.
	bRightButtonDown = true;
	RightButtonHeldSeconds = 0.f;
	bRightButtonFreedHand = false;
	// A blade in the right hand with the left empty: whether the button is clicked or held down is known only when it comes
	// up or has been down a moment (UpdateRightButtonHold).
	if (UsesFistArms(EAedirHand::Left) && FistArms->CanTakeBothHands())
	{
		return;
	}
	if (UsesFistArms(EAedirHand::Left) && !(Combat && Combat->IsTwoHandGrip()))
	{
		FistArms->SetHeld(EAedirHand::Left, true, static_cast<float>(FRotator::NormalizeAxis(GetControlRotation().Pitch)));
		bRightButtonFreedHand = true;
		return;
	}
	if (Combat && !Combat->IsTwoHandGrip())
	{
		Combat->SetGuard(EAedirHand::Left, true);
		bRightButtonFreedHand = true;
	}
}

void AAedirPlayerCharacter::HandleLeftGuardReleased()
{
	bRightButtonDown = false;
	if (FistArms && FistArms->IsButtonHeld(EAedirHand::Left))
	{
		// Let go, a left hand that came off the grip goes back on it.
		FistArms->SetHeld(EAedirHand::Left, false);
		FistArms->SetOffHandOut(false);
		return;
	}
	// Clicked with a blade in the right hand: it is taken in both hands, or back in one.
	if (UsesFistArms(EAedirHand::Left) && FistArms->CanTakeBothHands() && !bRightButtonFreedHand)
	{
		FistArms->SetTwoHand(!FistArms->IsTwoHand());
		return;
	}
	if (!Combat)
	{
		return;
	}
	if (!bRightButtonFreedHand)
	{
		Combat->ToggleHalfSword();
		return;
	}
	Combat->SetGuard(EAedirHand::Left, false);
	Combat->SetOffHandFree(false);
}

void AAedirPlayerCharacter::UpdateRightButtonHold(float DeltaSeconds)
{
	if (!bRightButtonDown || bRightButtonFreedHand)
	{
		return;
	}
	RightButtonHeldSeconds += DeltaSeconds;
	// Held down with a blade in the right hand, the left hand comes off its grip, or up from the side, as a fist.
	if (UsesFistArms(EAedirHand::Left) && FistArms->CanTakeBothHands())
	{
		if (RightButtonHeldSeconds >= RightButtonHoldSeconds)
		{
			bRightButtonFreedHand = true;
			FistArms->SetOffHandOut(true);
			FistArms->SetHeld(EAedirHand::Left, true, static_cast<float>(FRotator::NormalizeAxis(GetControlRotation().Pitch)));
		}
		return;
	}
	if (!Combat)
	{
		return;
	}
	if (RightButtonHeldSeconds >= RightButtonHoldSeconds)
	{
		bRightButtonFreedHand = true;
		Combat->SetOffHandFree(true);
		Combat->SetGuard(EAedirHand::Left, true);
	}
}

bool AAedirPlayerCharacter::UsesFistArms(EAedirHand Hand) const
{
	// Empty hands and hands with a knife, a sword, an axe or a polearm are moved by the fists; anything else by the older code.
	const AAedirItemActor* Item = Interaction ? Interaction->GetHeldItem(Hand) : nullptr;
	// Something that is not a weapon (a torch, a cup, a stone) is held in the fist, and the arm moves as a fist does.
	const bool bObject = Item && Item->ItemClass != EAedirItemClass::Weapon && !Item->IsShield() && !(Combat && Combat->IsTwoHandGrip());
	return FistArms && CVarAedirNewFists.GetValueOnGameThread() != 0 && (!Item || bObject || UAedirFistArms::IsFistWeapon(Item));
}

void AAedirPlayerCharacter::HandleRightGuardPressed()
{
	if (HasHandsUp())
	{
		return;
	}
	if (UsesFistArms(EAedirHand::Right))
	{
		FistArms->SetHeld(EAedirHand::Right, true, static_cast<float>(FRotator::NormalizeAxis(GetControlRotation().Pitch)));
		return;
	}
	if (Combat)
	{
		Combat->SetGuard(EAedirHand::Right, true);
	}
}

void AAedirPlayerCharacter::HandleRightGuardReleased()
{
	if (FistArms && FistArms->IsButtonHeld(EAedirHand::Right))
	{
		FistArms->SetHeld(EAedirHand::Right, false);
		return;
	}
	if (Combat)
	{
		Combat->SetGuard(EAedirHand::Right, false);
	}
	// Letting go of the guard goes back to swinging.
	EndLatchedThrust();
}

void AAedirPlayerCharacter::UpdateSwingInput(float DeltaSeconds)
{
	UpdateRightButtonHold(DeltaSeconds);
	if (CameraBoom)
	{
		// The fight stance draws the view in close and up over the shoulder; out of it the view goes back to where it was set.
		const float FightAlpha = FMath::SmoothStep(0.f, 1.f, FightCameraAlpha);
		// Into a fight, with a weapon or the fists up, the view draws back a little.
		const bool bFistsUp = FistArms && FMath::Max(FistArms->GetRaised(EAedirHand::Left), FistArms->GetRaised(EAedirHand::Right)) > 0.5f;
		const bool bInFight = (Combat && Combat->IsInFightStance()) || bFistsUp;
		FightPullBackAlpha = AedirFrame::Ease(FightPullBackAlpha, bInFight ? 1.f : 0.f, DeltaSeconds, FightCameraPullBackSpeed);
		const float PullBack = FightCameraPullBackCm * FMath::SmoothStep(0.f, 1.f, FightPullBackAlpha);
		const float WantedLength = bHeadCamera ? HeadCameraArmLengthCm : FMath::Lerp(CameraZoomTargetCm, FightArmLengthCm, FightAlpha) + PullBack;
		CameraBoom->TargetArmLength = AedirFrame::Ease(CameraBoom->TargetArmLength, WantedLength, DeltaSeconds, 10.f);
		CameraBoom->SocketOffset = bHeadCamera ? HeadCameraOffset : FMath::Lerp(ThirdPersonShoulderOffset, FightShoulderOffset, FightAlpha);

		// Let go of V, the camera comes back round behind the body.
		if (bOrbitHeld)
		{
			OrbitHeldSeconds += DeltaSeconds;
		}
		else
		{
			OrbitOffset = AedirFrame::Ease(OrbitOffset, FRotator::ZeroRotator, DeltaSeconds, OrbitReturnSpeed);
		}
		// Turned round, the arm is set by hand where the view plus the turn has it; back behind, it follows the view again.
		const bool bOrbiting = bOrbitHeld || !OrbitOffset.IsNearlyZero(0.5);
		CameraBoom->bUsePawnControlRotation = !bOrbiting;
		if (bOrbiting)
		{
			const FRotator View = GetControlRotation();
			CameraBoom->SetWorldRotation(FRotator(FMath::Clamp(FRotator::NormalizeAxis(View.Pitch + OrbitOffset.Pitch), -80.0, 80.0), View.Yaw + OrbitOffset.Yaw, 0.0));
		}
	}

	LastLookInputSeconds += DeltaSeconds;
	if (CameraBoom && Gait && GetCharacterMovement())
	{
		// The capsule changes size at once when crouching; the boom pivot is eased so the camera sinks with the pelvis.
		const float Drop = FMath::Max(GetDefaultHalfHeight() - GetCharacterMovement()->GetCrouchedHalfHeight(), 0.f);
		const float CapsuleDrop = bIsCrouched ? Drop : 0.f;
		FVector TargetRelative(0.f, 0.f, CameraBoomBaseZ + CapsuleDrop - Drop * Gait->GetCrouchAlpha());
		float FollowSpeed = CameraBodyFollowSpeed;
		bool bRideBack = false;

		if (USkeletalMeshComponent* BodyMesh = GetMesh())
		{
			const FName PelvisName = Balance ? Balance->PelvisBoneName : FName(TEXT("pelvis"));
			const FVector PelvisWorld = BodyMesh->GetBoneLocation(PelvisName, EBoneSpaces::WorldSpace);
			if (Balance && Balance->IsRagdoll())
			{
				// A fallen or dead body keeps the camera: the pivot follows the pelvis wherever the ragdoll goes.
				TargetRelative = GetActorTransform().InverseTransformPositionNoScale(PelvisWorld + FVector(0.f, 0.f, CameraRagdollRaiseCm));
				FollowSpeed = CameraRagdollFollowSpeed;
				// Down on the ground the view comes round to look along the body, unless the mouse is turning it: face down
				// from behind its feet towards its head, on its back from behind its head towards its feet, so the key
				// that gets it up, the one towards the feet, is S face down and W on the back. Getting up it stays where it is,
				// for the way of that key not to turn under the player as the body rises.
				const FVector HeadWorld = BodyMesh->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace);
				const FVector Along = (HeadWorld - PelvisWorld).GetSafeNormal2D() * (Balance->GetLyingStyle() == EAedirGetUpStyle::FromBack ? -1.f : 1.f);
				if (Balance->IsRagdoll() && !Balance->IsHoisting() && !Along.IsNearlyZero() && GetController() && LastLookInputSeconds > CameraRagdollFollowAfterSeconds)
				{
					const FRotator Current = GetControlRotation();
					const FRotator Wanted(CameraRagdollPitch, Along.Rotation().Yaw, 0.f);
					GetController()->SetControlRotation(AedirFrame::Ease(Current, Wanted, DeltaSeconds, CameraRagdollTurnSpeed));
				}
			}
			else if (bHeadCamera && BodyMesh->GetBoneIndex(TEXT("head")) != INDEX_NONE)
			{
				// As in Half Sword the camera rides with the head: every lean, duck and stagger of the body moves the view.
				TargetRelative = GetActorTransform().InverseTransformPositionNoScale(BodyMesh->GetBoneLocation(TEXT("head"), EBoneSpaces::WorldSpace));
				FollowSpeed = HeadCameraFollowSpeed;
			}
			else
			{
				// The pivot follows the pelvis height with a slight delay, so steps, jumps and landings reach the camera.
				// Horizontally too: sway, lean and step shifts of the pelvis move the pivot a little.
				const FVector PelvisLocal = GetActorTransform().InverseTransformPositionNoScale(PelvisWorld);
				CameraPelvisBaseline = bCameraStateInitialized ? AedirFrame::Ease(CameraPelvisBaseline, PelvisLocal, DeltaSeconds, 0.6f) : PelvisLocal;
				UpdateCameraMotionShare(DeltaSeconds);
				TargetRelative += (PelvisLocal - CameraPelvisBaseline) * CameraPelvisInfluence * CameraMotionShare;
				FollowSpeed = FMath::Min(FollowSpeed, CameraMotionFollow);
				bRideBack = true;
			}
		}

		UpdateCameraBack(bRideBack ? GetMesh() : nullptr, DeltaSeconds);
		// The capsule was put somewhere at once: the pivot stays where it was in the world and eases over from there.
		const FTransform ActorNow = GetActorTransform();
		const float TurnedAtOnce = FMath::RadiansToDegrees(static_cast<float>(ActorNow.GetRotation().AngularDistance(CameraActorLast.GetRotation())));
		// The body's own turn rate is the movement's (the engine's RotationRate it never uses).
		const UAedirCharacterMovementComponent* TurnMovement = Cast<UAedirCharacterMovementComponent>(GetCharacterMovement());
		const float TurnRate = TurnMovement ? FMath::Max(TurnMovement->RotationRateMoving, TurnMovement->TurnInPlaceRate) : 360.f;
		if (bCameraStateInitialized && (FVector::Dist(ActorNow.GetLocation(), CameraActorLast.GetLocation()) > GetVelocity().Size() * DeltaSeconds + CameraTeleportCm
			|| (DeltaSeconds > KINDA_SMALL_NUMBER && TurnedAtOnce / DeltaSeconds > FMath::Abs(TurnRate) * CameraTeleportTurnShare)))
		{
			CameraRelative = ActorNow.InverseTransformPositionNoScale(CameraActorLast.TransformPositionNoScale(CameraRelative));
		}
		CameraActorLast = ActorNow;
		CameraRelative = bCameraStateInitialized ? AedirFrame::Ease(CameraRelative, TargetRelative, DeltaSeconds, FollowSpeed) : TargetRelative;
		bCameraStateInitialized = true;
		CameraBoom->SetRelativeLocation(CameraRelative + CameraBackOffset);
	}

	if (FollowCamera)
	{
		FollowCamera->SetFieldOfView(UAedirSettingsSubsystem::GetValues().FieldOfView);

		// The fight camera is locked in aim but never dead still: breathing drift plus a lean into the mouse movement.
		const bool bFighting = Combat && Combat->IsInFightStance();
		FightCameraAlpha = AedirFrame::Ease(FightCameraAlpha, bFighting ? 1.f : 0.f, DeltaSeconds, 4.f);
		const float Time = GetWorld()->GetTimeSeconds();
		const FVector2D MouseLean = FVector2D(PendingMouseDelta.X, PendingMouseDelta.Y).GetClampedToMaxSize(30.f) * 0.03f;
		const FRotator Sway(
			(FMath::Sin(Time * 1.3f) * 0.12f - MouseLean.Y * 0.4f) * FightCameraAlpha,
			(FMath::Sin(Time * 0.9f + 1.f) * 0.15f + MouseLean.X * 0.2f) * FightCameraAlpha,
			(FMath::Sin(Time * 1.1f + 2.f) * 0.15f + MouseLean.X * 0.4f) * FightCameraAlpha);
		FightCameraSway = AedirFrame::Ease(FightCameraSway, Sway, DeltaSeconds, 6.f);
		// A blow taken or landed kicks the view, which sways back on its spring and settles: never so much that the fight is
		// lost from sight. In small steps, so a long frame cannot throw the spring out.
		{
			const float W = UE_TWO_PI * FMath::Max(ViewKickHz, 0.3f);
			const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaSeconds / 0.004f), 1, 16);
			const float Step = DeltaSeconds / Steps;
			for (int32 Index = 0; Index < Steps; ++Index)
			{
				ViewKickSpeed += (-ViewKick * (W * W) - ViewKickSpeed * (2.f * ViewKickDamping * W)) * Step;
				ViewKick += ViewKickSpeed * Step;
			}
		}
		// A jolt from a blow of one's own: shaking quickly, it is gone after StrikeShakeSeconds.
		StrikeJoltAge += DeltaSeconds;
		const float JoltLeft = FMath::Max(1.f - StrikeJoltAge / FMath::Max(StrikeShakeSeconds, 0.02f), 0.f);
		const FVector Jolt = StrikeJoltWay * (StrikeJoltDegrees * JoltLeft * JoltLeft * FMath::Sin(UE_TWO_PI * StrikeShakeHz * StrikeJoltAge + 0.5f * UE_PI));
		const FVector Kick = (ViewKick + Jolt) * UAedirSettingsSubsystem::GetValues().CameraShake;
		UE_CLOG(CVarAedirShakeLog.GetValueOnGameThread() != 0 && Kick.Size() > 0.005, LogAedir, Log, TEXT("[ShakeNow] t %.3f %.3f deg"), GetWorld()->GetTimeSeconds(), Kick.Size());
		const FRotator Shake(Kick.X, Kick.Y, Kick.Z);
		FollowCamera->SetRelativeRotation(FightCameraSway + Shake + CameraBackTurn);
	}

	if (FistArms && FistArms->IsSteering())
	{
		FistArms->AddMouse(PendingMouseDelta);
	}
	if (Combat)
	{
		for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
		{
			if (Combat->IsGuardActive(Hand))
			{
				Combat->AddSwingInput(Hand, PendingMouseDelta, DeltaSeconds);
			}
		}
	}

	PendingMouseDelta = FVector2D::ZeroVector;
}

void AAedirPlayerCharacter::HandleLeftHandPressed()
{
	if (HasHandsUp())
	{
		return;
	}
	HandleHandPressed(EAedirHand::Left);
}

void AAedirPlayerCharacter::HandleLeftHandReleased()
{
	HandleHandReleased(EAedirHand::Left);
}

void AAedirPlayerCharacter::HandleRightHandPressed()
{
	if (HasHandsUp())
	{
		return;
	}
	if (PressFollowerKey())
	{
		return;
	}
	HandleHandPressed(EAedirHand::Right);
}

void AAedirPlayerCharacter::HandleRightHandReleased()
{
	if (ReleaseFollowerKey())
	{
		return;
	}
	HandleHandReleased(EAedirHand::Right);
}

void AAedirPlayerCharacter::HandleLeftHolsterPressed()
{
	if (Interaction)
	{
		Interaction->HolsterToWaist(EAedirHand::Left);
	}
}

void AAedirPlayerCharacter::HandleRightHolsterPressed()
{
	if (Interaction)
	{
		Interaction->HolsterToWaist(EAedirHand::Right);
	}
}

void AAedirPlayerCharacter::SendGuestCharacter()
{
	UAedirSaveSubsystem* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAedirSaveSubsystem>() : nullptr;
	if (!Saves || !Saves->IsGuest() || HasAuthority())
	{
		return;
	}

	// Controllers arrive a moment after the body on a guest's machine.
	FTimerHandle BringTimer;
	GetWorldTimerManager().SetTimer(BringTimer, FTimerDelegate::CreateWeakLambda(this, [this, Saves]()
	{
		if (!IsLocallyControlled())
		{
			return;
		}
		FAedirCreatureSave Character;
		bool bFound = false;
		Saves->GetCharacterOfSlot(Saves->GetCurrentSlot(), Character, bFound);
		if (bFound)
		{
			ServerBringCharacter(Character);
		}
		GetWorldTimerManager().SetTimer(GuestStoreTimer, this, &AAedirPlayerCharacter::StoreGuestCharacterNow, AedirGuestStoreSeconds, true);
	}), 1.f, false);
}

void AAedirPlayerCharacter::StoreGuestCharacterNow()
{
	if (UAedirSaveSubsystem* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAedirSaveSubsystem>() : nullptr)
	{
		Saves->StoreGuestCharacter(Saves->GetCurrentSlot(), Cast<APlayerController>(GetController()));
	}
}

void AAedirPlayerCharacter::ServerBringCharacter_Implementation(const FAedirCreatureSave& Character)
{
	if (UAedirSaveSubsystem* Saves = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAedirSaveSubsystem>() : nullptr)
	{
		Saves->ApplyCharacter(this, Character);
	}
}

AAedirCreature* AAedirPlayerCharacter::FindLookTarget(float MaxDistance) const
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	UWorld* World = GetWorld();
	if (!PlayerController || !World)
	{
		return nullptr;
	}

	FVector Eye;
	FRotator View;
	PlayerController->GetPlayerViewPoint(Eye, View);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirLookTarget), false, this);
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	FHitResult Hit;
	// The camera sits behind the shoulder, so the distance counts from the body.
	const float CameraOffset = static_cast<float>(FVector::Dist(Eye, GetActorLocation()));
	if (!World->SweepSingleByObjectType(Hit, Eye, Eye + View.Vector() * (MaxDistance + CameraOffset), FQuat::Identity, Objects, FCollisionShape::MakeSphere(22.f), Params))
	{
		return nullptr;
	}

	AAedirCreature* Target = Cast<AAedirCreature>(Hit.GetActor());
	return Target && Target->Stats && !Target->Stats->IsDead() ? Target : nullptr;
}

void AAedirPlayerCharacter::HandleTalkPressed()
{
	if (IsMenuOpen() || IsCharacterCreationOpen())
	{
		return;
	}

	// A follower is waiting to be shown where to go: this press points it out.
	if (AAedirNpc* Pointing = PointingNpc.Get())
	{
		PointingNpc.Reset();
		FVector Where;
		AAedirItemActor* Item = nullptr;
		if (FindPointTarget(Where, Item))
		{
			ServerSendNpc(Pointing, Where, Item);
		}
		return;
	}

	AAedirNpc* Npc = Cast<AAedirNpc>(FindLookTarget(AedirTalkRangeCm));
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	const ULocalPlayer* Local = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	UAedirMenuSubsystem* Menus = Local ? Local->GetSubsystem<UAedirMenuSubsystem>() : nullptr;
	if (Npc && Menus && Npc->CanTalkTo(this))
	{
		Menus->OpenDialogue(Npc);
	}
}

bool AAedirPlayerCharacter::FindPointTarget(FVector& OutWhere, AAedirItemActor*& OutItem) const
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	UWorld* World = GetWorld();
	if (!PlayerController || !World)
	{
		return false;
	}

	FVector Eye;
	FRotator View;
	PlayerController->GetPlayerViewPoint(Eye, View);
	const FVector Direction = View.Vector();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirPointTarget), false, this);
	Params.AddIgnoredActor(PointingNpc.Get());
	FHitResult Hit;
	const bool bHit = World->LineTraceSingleByChannel(Hit, Eye, Eye + Direction * AedirPointRangeCm, ECC_Visibility, Params);
	const double Limit = bHit ? Hit.Distance + AedirPointBehindCm : AedirPointRangeCm;

	// The item closest to the line of sight, and not behind whatever the line ends on. Big objects are nothing to go and fetch.
	OutItem = nullptr;
	double BestOff = UE_BIG_NUMBER;
	for (TActorIterator<AAedirItemActor> It(World); It; ++It)
	{
		const FVector ToItem = It->GetBoundsCenterWorld() - Eye;
		const double Along = FVector::DotProduct(ToItem, Direction);
		const double Off = (ToItem - Direction * Along).Size();
		if (Along > 0.0 && Along <= Limit && Off < AedirPointItemWidthCm + Along * AedirPointItemWidthShare && Off < BestOff && AAedirItemActor::IsPickable(*It) && It->ItemClass != EAedirItemClass::Object)
		{
			OutItem = *It;
			BestOff = Off;
		}
	}
	if (OutItem)
	{
		OutWhere = OutItem->GetBoundsCenterWorld();
		return true;
	}

	OutWhere = Hit.ImpactPoint;
	return bHit;
}

void AAedirPlayerCharacter::ServerSendNpc_Implementation(AAedirNpc* Npc, const FVector& Where, AAedirItemActor* Item)
{
	if (!Npc)
	{
		return;
	}
	if (Item)
	{
		Npc->OrderFetch(this, Item);
	}
	else
	{
		Npc->OrderGoTo(this, Where);
	}
}

void AAedirPlayerCharacter::RequestNpcAction(AAedirNpc* Npc, EAedirNpcAction Action)
{
	// Showing the way happens on this screen, the order goes out once a place is picked.
	if (Action == EAedirNpcAction::GoThere)
	{
		PointingNpc = Npc;
		return;
	}

	if (HasAuthority())
	{
		if (Npc)
		{
			Npc->PerformAction(this, Action);
		}
	}
	else
	{
		ServerNpcAction(Npc, Action);
	}
}

void AAedirPlayerCharacter::ServerNpcAction_Implementation(AAedirNpc* Npc, EAedirNpcAction Action)
{
	if (Npc && FVector::Dist(Npc->GetActorLocation(), GetActorLocation()) < AedirTalkRangeCm * 2.f)
	{
		Npc->PerformAction(this, Action);
	}
}

void AAedirPlayerCharacter::HandleHeadbuttPressed()
{
	if (HasHandsUp())
	{
		return;
	}
	if (!Combat || IsMenuOpen() || IsCharacterCreationOpen())
	{
		return;
	}

	Combat->StartHeadbutt();
}

void AAedirPlayerCharacter::HandleThrustPressed()
{
	if (HasHandsUp())
	{
		return;
	}
	if (Combat)
	{
		bThrustWasOn = bThrustLatched;
		ThrustPressedAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		// With a weapon in the fight stance the key held keeps the guard and a tap turns the thrust on or off; with fists, the
		// thrust lasts as long as the key is down.
		UAedirFistArms* Fists = FindComponentByClass<UAedirFistArms>();
		bThrustKeyGuards = Fists && (Fists->IsArmed(EAedirHand::Left) || Fists->IsArmed(EAedirHand::Right));
		if (bThrustKeyGuards)
		{
			Fists->SetGuardHold(true, ThrustTapSeconds);
		}
		else
		{
			Combat->SetThrustMode(true);
		}
	}
}

void AAedirPlayerCharacter::HandleThrustReleased()
{
	if (!Combat)
	{
		return;
	}
	// A short tap turns the thrust on and leaves it, or off if it was on; a held key lets it go with the key, or, keeping a
	// weapon's guard, lets the guard go and leaves the thrust as it was.
	const bool bTap = GetWorld() && GetWorld()->GetTimeSeconds() - ThrustPressedAt < ThrustTapSeconds;
	if (bThrustKeyGuards)
	{
		if (UAedirFistArms* Fists = FindComponentByClass<UAedirFistArms>())
		{
			Fists->SetGuardHold(false, ThrustTapSeconds);
		}
		bThrustKeyGuards = false;
		if (!bTap)
		{
			return;
		}
	}
	bThrustLatched = bTap && !bThrustWasOn;
	Combat->SetThrustMode(bThrustLatched);
}

void AAedirPlayerCharacter::EndLatchedThrust()
{
	if (bThrustLatched && Combat)
	{
		bThrustLatched = false;
		Combat->SetThrustMode(false);
	}
}

void AAedirPlayerCharacter::HandleTurnWeaponPressed()
{
	if (!Interaction || !Combat)
	{
		return;
	}
	AAedirItemActor* Item = Interaction->GetHeldItem(EAedirHand::Right);
	if (!Item)
	{
		Item = Interaction->GetHeldItem(EAedirHand::Left);
	}
	if (Item)
	{
		const AAedirItemActor::EGripTurn Turn = Item->TurnInHand(this, Combat->IsHalfSwording());
		static const TCHAR* const Names[] = { TEXT("as made"), TEXT("turned on its haft"), TEXT("reversed"), TEXT("by the blade") };
		UE_LOG(LogAedir, Log, TEXT("[Grip] %s held %s"), *Item->GetName(), Names[static_cast<int32>(Turn)]);
	}
}

void AAedirPlayerCharacter::TurnWeapon()
{
	HandleTurnWeaponPressed();
}

void AAedirPlayerCharacter::HandleDynamicKickPressed()
{
	if (HasHandsUp())
	{
		return;
	}
	if (!Combat || IsMenuOpen() || IsCharacterCreationOpen())
	{
		return;
	}

	// The kick stays where the body stands: the leg lifts slowly, the knee comes up to the belly and the foot snaps out.
	Combat->StartKick();
}

void AAedirPlayerCharacter::HandleChangeHandsPressed()
{
	if (HasHandsUp())
	{
		return;
	}
	if (!Combat || IsMenuOpen() || IsCharacterCreationOpen())
	{
		return;
	}

	// X only ever changes hands; the kick is on C. With a weapon held in both hands the upper hand and the lower hand change
	// places, and with one weapon and a free hand it is passed over.
	if (!Interaction)
	{
		return;
	}
	const AAedirItemActor* LeftItem = Interaction->GetHeldItem(EAedirHand::Left);
	if (LeftItem && LeftItem == Interaction->GetHeldItem(EAedirHand::Right))
	{
		Interaction->SwapGripOrder();
		return;
	}
	Interaction->PassToOtherHand();
}

void AAedirPlayerCharacter::HandleHandPressed(EAedirHand Hand)
{
	if (!Interaction)
	{
		return;
	}

	// A tap takes hold of what is in reach or lets go of what is held; holding the key down puts the held thing on the
	// belt, or with the hand empty takes the next one from it. Which it was is known once the key comes up or has been
	// held long enough.
	const int32 Index = static_cast<int32>(Hand);
	const EAedirHandState State = Interaction->GetHandState(Hand);
	if (State == EAedirHandState::Idle || State == EAedirHandState::Holding)
	{
		bHandKeyTracked[Index] = true;
		bHandUseTriggered[Index] = false;
		HandKeyHeldSeconds[Index] = 0.f;
	}
}

void AAedirPlayerCharacter::HandleHandReleased(EAedirHand Hand)
{
	const int32 Index = static_cast<int32>(Hand);
	if (!bHandKeyTracked[Index])
	{
		return;
	}

	if (Interaction && Interaction->IsMouthHold(Hand))
	{
		Interaction->SetMouthHold(Hand, false);
	}

	const bool bHolstered = bHandUseTriggered[Index];

	bHandKeyTracked[Index] = false;
	bHandUseTriggered[Index] = false;
	HandKeyHeldSeconds[Index] = 0.f;

	if (!Interaction || bHolstered)
	{
		return;
	}
	// A one-handed weapon held in both hands: the hand sent out first leaves it to the other. The left one just lets go of
	// the grip; the right one gives the weapon over into the left, already on it, and then reaches.
	if (FistArms && FistArms->IsTwoHand())
	{
		FistArms->SetTwoHand(false);
		if (Hand == EAedirHand::Right && Interaction->GetHandState(Hand) == EAedirHandState::Holding)
		{
			if (Interaction->HandOverNow(EAedirHand::Right))
			{
				ReachAfterHandOver = Index;
				ReachAfterHandOverSeconds = 0.f;
				UpdateReachAfterHandOver(0.f);
			}
			return;
		}
	}
	switch (Interaction->GetHandState(Hand))
	{
	case EAedirHandState::Idle:
		Interaction->StartReach(Hand);
		break;
	case EAedirHandState::Holding:
		Interaction->DropHeld(Hand);
		break;
	default:
		break;
	}
}

void AAedirPlayerCharacter::UpdateReachAfterHandOver(float DeltaSeconds)
{
	if (ReachAfterHandOver < 0 || !Interaction)
	{
		return;
	}
	const EAedirHand Hand = static_cast<EAedirHand>(ReachAfterHandOver);
	ReachAfterHandOverSeconds += DeltaSeconds;
	if (Interaction->GetHandState(Hand) == EAedirHandState::Idle && !Interaction->GetHeldItem(Hand))
	{
		ReachAfterHandOver = -1;
		Interaction->StartReach(Hand);
	}
	else if (ReachAfterHandOverSeconds > 1.f)
	{
		ReachAfterHandOver = -1;
	}
}

void AAedirPlayerCharacter::UpdateHandUseHold(float DeltaSeconds)
{
	UpdateReachAfterHandOver(DeltaSeconds);
	if (!Interaction)
	{
		return;
	}

	for (int32 Index = 0; Index < 2; ++Index)
	{
		if (!bHandKeyTracked[Index])
		{
			continue;
		}

		HandKeyHeldSeconds[Index] += DeltaSeconds;
		if (bHandUseTriggered[Index] || HandKeyHeldSeconds[Index] < Interaction->UseHoldTime)
		{
			continue;
		}

		const EAedirHand Hand = static_cast<EAedirHand>(Index);
		// Held down on a dead body: the armour where the hand holds it comes off into the hand.
		if (Interaction->IsGrabbingBody(Hand))
		{
			Interaction->StripGrabbedArmor(Hand);
			bHandUseTriggered[Index] = true;
			continue;
		}
		const EAedirHandState State = Interaction->GetHandState(Hand);
		if (State != EAedirHandState::Holding && State != EAedirHandState::Idle)
		{
			continue;
		}
		// Held down: to the belt, or from it.
		Interaction->HolsterToWaist(Hand);
		bHandUseTriggered[Index] = true;
	}
}

void AAedirPlayerCharacter::HandleUsePressed(EAedirHand Hand)
{
	// Using what the hand holds: food and drink go to the mouth while the key is down, anything else is used at once.
	const AAedirItemActor* HeldItem = Interaction ? Interaction->GetHeldItem(Hand) : nullptr;
	if (!HeldItem || Interaction->GetHandState(Hand) != EAedirHandState::Holding)
	{
		return;
	}
	if (HeldItem->IsConsumable())
	{
		Interaction->SetMouthHold(Hand, true);
	}
	else if (HeldItem->IsUsable())
	{
		Interaction->UseHeld(Hand);
	}
}

void AAedirPlayerCharacter::HandleUseReleased(EAedirHand Hand)
{
	if (Interaction && Interaction->IsMouthHold(Hand))
	{
		Interaction->SetMouthHold(Hand, false);
	}
}

void AAedirPlayerCharacter::HandleViewTogglePressed()
{
	bOrbitHeld = true;
	bOrbitMoved = false;
	OrbitHeldSeconds = 0.f;
	OrbitTurnedDegrees = 0.f;
}

void AAedirPlayerCharacter::HandleViewToggleReleased()
{
	// Held, V takes the camera round the body; let go, it comes back. A tap the camera turned a little for is undone.
	if (bOrbitHeld && !bOrbitMoved && OrbitHeldSeconds < ViewTapSeconds)
	{
		OrbitOffset = FRotator::ZeroRotator;
	}
	bOrbitHeld = false;
}

void AAedirPlayerCharacter::HandleHeadCameraPressed()
{
	// The photo camera: the world stops on this frame and the view flies free near the body; the body's own view stays
	// under it, for the way home.
	if (!PhotoOrbit)
	{
		return;
	}
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	PhotoOrbit->Toggle();
	bPhotoCamera = PhotoOrbit->IsOrbitWanted();
	// A key let go while the game was paused was never heard as let go, and what it held (a hand, a run, a crouch) would
	// stay held: those are let go now, and the ones still down go on as they were.
	if (bPhotoCamera)
	{
		// A jump key held as the camera comes out only lifts the camera from here on: it neither jumps nor lies the body down.
		DropJumpKey();
		KeysDownAtPhoto.Reset();
		if (PlayerController && InputComponent && GetWorld()->IsPaused())
		{
			for (const FInputKeyBinding& Binding : InputComponent->KeyBindings)
			{
				if (Binding.KeyEvent == IE_Released && PlayerController->IsInputKeyDown(Binding.Chord.Key))
				{
					KeysDownAtPhoto.AddUnique(Binding.Chord.Key);
				}
			}
		}
	}
	else if (PlayerController && InputComponent)
	{
		for (FInputKeyBinding& Binding : InputComponent->KeyBindings)
		{
			if (Binding.KeyEvent == IE_Released && KeysDownAtPhoto.Contains(Binding.Chord.Key) && !PlayerController->IsInputKeyDown(Binding.Chord.Key))
			{
				Binding.KeyDelegate.Execute(Binding.Chord.Key);
			}
		}
		KeysDownAtPhoto.Reset();
		// What is still held was flying the camera: it does nothing to the body until it is pressed anew.
		FlownKeys.Reset();
		for (const FKey& Key : { EKeys::W, EKeys::A, EKeys::S, EKeys::D, EKeys::SpaceBar, EKeys::LeftControl })
		{
			if (PlayerController->IsInputKeyDown(Key))
			{
				FlownKeys.Add(Key);
			}
		}
	}
	if (UAedirTravelSubsystem* Travel = PlayerController && PlayerController->GetLocalPlayer() ? PlayerController->GetLocalPlayer()->GetSubsystem<UAedirTravelSubsystem>() : nullptr)
	{
		Travel->ShowNotification(bPhotoCamera ? NSLOCTEXT("Aedir", "PhotoCameraOn", "Free camera: mouse to look, WASD to fly, Space up, Ctrl down, Shift faster, wheel for speed, Z to go back") : NSLOCTEXT("Aedir", "PhotoCameraOff", "Photo camera off"), 2.f);
	}
}

bool AAedirPlayerCharacter::IsWalkKeyDown(const APlayerController* PlayerController, const FKey& Key)
{
	const bool bDown = PlayerController && PlayerController->IsInputKeyDown(Key);
	if (!bDown || PlayerController->WasInputKeyJustPressed(Key))
	{
		FlownKeys.Remove(Key);
	}
	return bDown && !FlownKeys.Contains(Key);
}

void AAedirPlayerCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
	Super::CalcCamera(DeltaTime, OutResult);
	if (PhotoOrbit && IsLocallyControlled())
	{
		PhotoOrbit->ApplyToView(OutResult);
	}
}

void AAedirPlayerCharacter::HandleMenuTogglePressed()
{
	if (UAedirMenuSubsystem* Menu = GetMenuSubsystem())
	{
		Menu->ToggleMenu();
	}
}

void AAedirPlayerCharacter::HandleJournalPressed()
{
	OpenMenuCategory(4);
}

void AAedirPlayerCharacter::HandleMapPressed()
{
	OpenMenuCategory(3);
}

void AAedirPlayerCharacter::HandleSkillsPressed()
{
	OpenMenuCategory(2);
}

void AAedirPlayerCharacter::HandleWaitPressed()
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	if (UAedirWaitSubsystem* Wait = LocalPlayer ? LocalPlayer->GetSubsystem<UAedirWaitSubsystem>() : nullptr)
	{
		Wait->ToggleWait();
	}
}

void AAedirPlayerCharacter::HandlePausePressed()
{
	if (PointingNpc.IsValid())
	{
		PointingNpc.Reset();
		return;
	}

	if (UAedirMenuSubsystem* Menu = GetMenuSubsystem())
	{
		Menu->TogglePauseMenu();
	}
}

void AAedirPlayerCharacter::OpenMenuCategory(int32 Category)
{
	if (UAedirMenuSubsystem* Menu = GetMenuSubsystem())
	{
		Menu->OpenMenu(Category);
	}
}

UAedirMenuSubsystem* AAedirPlayerCharacter::GetMenuSubsystem()
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	return LocalPlayer ? LocalPlayer->GetSubsystem<UAedirMenuSubsystem>() : nullptr;
}

bool AAedirPlayerCharacter::IsMenuOpen()
{
	const UAedirMenuSubsystem* Menu = GetMenuSubsystem();
	return Menu && Menu->IsMenuOpen();
}

bool AAedirPlayerCharacter::IsCharacterCreationOpen()
{
	const UAedirMenuSubsystem* Menu = GetMenuSubsystem();
	return Menu && Menu->IsCharacterCreationOpen();
}

void AAedirPlayerCharacter::MaybeOpenCharacterCreation()
{
	const AAedirGameMode* GameModeDefaults = GetDefault<AAedirGameMode>();
	if (GameModeDefaults && GameModeDefaults->bShowCharacterCreationOnStart && IsLocallyControlled())
	{
		CharacterCreation();
	}
}

void AAedirPlayerCharacter::ServerChooseRace_Implementation(FName ChosenRaceId)
{
	AAedirCreature::SetRace(ChosenRaceId);
	EnsureStarterQuest();
}

void AAedirPlayerCharacter::CharacterCreation()
{
	if (UAedirMenuSubsystem* Menu = GetMenuSubsystem())
	{
		Menu->OpenCharacterCreation();
	}
}

void AAedirPlayerCharacter::EnsureStarterQuest()
{
	UWorld* World = GetWorld();
	UAedirJournalSubsystem* Journal = World ? World->GetSubsystem<UAedirJournalSubsystem>() : nullptr;
	if (!Journal || PlayerFindQuest(Journal, PlayerTutorialQuestId()))
	{
		return;
	}

	Journal->AddQuest(PlayerBuildAwakeningQuest());
}

void AAedirPlayerCharacter::UpdateTutorialObjectives()
{
	UWorld* World = GetWorld();
	UAedirJournalSubsystem* Journal = World ? World->GetSubsystem<UAedirJournalSubsystem>() : nullptr;
	const FAedirQuest* Quest = Journal ? PlayerFindQuest(Journal, PlayerTutorialQuestId()) : nullptr;
	if (!Quest || !Quest->bActive || Quest->bCompleted)
	{
		return;
	}

	if (!bTutorialRotationCaptured)
	{
		TutorialStartRotation = GetControlRotation();
		bTutorialRotationCaptured = true;
	}

	const FRotator Turn = (GetControlRotation() - TutorialStartRotation).GetNormalized();
	const bool bLookedAround = FMath::Abs(Turn.Yaw) > PlayerTutorialTurnDegrees || FMath::Abs(Turn.Pitch) > PlayerTutorialTurnDegrees;
	const bool bHoldingItem = Interaction && (IsValid(Interaction->GetHeldItem(EAedirHand::Left)) || IsValid(Interaction->GetHeldItem(EAedirHand::Right)));
	const bool bInFightStance = Combat && Combat->IsInFightStance();
	const bool bMenuOpened = IsMenuOpen();

	// Indices match the objective order in PlayerBuildAwakeningQuest.
	const bool bObjectiveMet[] = { bLookedAround, bHoldingItem, bInFightStance, bMenuOpened };
	const FName QuestId = PlayerTutorialQuestId();
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(bObjectiveMet)); ++Index)
	{
		if (bObjectiveMet[Index] && Quest->Objectives.IsValidIndex(Index) && !Quest->Objectives[Index].bDone)
		{
			Journal->CompleteObjective(QuestId, Index);
		}
	}
}


void AAedirPlayerCharacter::SpawnItem(const FString& ItemId, const FString& Mode)
{
	RunDevCommand(TEXT("SpawnItem"), FString::Printf(TEXT("%s %s"), *ItemId, *Mode), true);
}

void AAedirPlayerCharacter::ListItems()
{
	RunDevCommand(TEXT("ListItems"), FString(), false);
}

void AAedirPlayerCharacter::SpawnEnemy(int32 Count, int32 Armed, float DistanceCm)
{
	RunDevCommand(TEXT("SpawnEnemy"), DistanceCm > 0.f ? FString::Printf(TEXT("%d %d %f"), Count, Armed, DistanceCm) : FString::Printf(TEXT("%d %d"), Count, Armed), true);
}

void AAedirPlayerCharacter::Sparks(float Strength)
{
	RunDevCommand(TEXT("Sparks"), FString::Printf(TEXT("%f"), Strength), true);
}

void AAedirPlayerCharacter::SpawnArmedEnemy(int32 Count, const FString& Weapon)
{
	RunDevCommand(TEXT("SpawnArmedEnemy"), FString::Printf(TEXT("%d %s"), FMath::Max(Count, 1), *Weapon), true);
}

void AAedirPlayerCharacter::AI(const FString& OnOff)
{
	RunDevCommand(TEXT("AI"), OnOff, true);
}

void AAedirPlayerCharacter::Freeze()
{
	RunDevCommand(TEXT("Freeze"), FString(), true);
}

void AAedirPlayerCharacter::SetHealth(float Value)
{
	RunDevCommand(TEXT("SetHealth"), FString::Printf(TEXT("%f"), Value), true);
}

void AAedirPlayerCharacter::SetBlood(float Value)
{
	RunDevCommand(TEXT("SetBlood"), FString::Printf(TEXT("%f"), Value), true);
}

void AAedirPlayerCharacter::KillAll()
{
	RunDevCommand(TEXT("KillAll"), FString(), true);
}

void AAedirPlayerCharacter::SetWeatherType(const FString& WeatherName)
{
	RunDevCommand(TEXT("SetWeatherType"), WeatherName, true);
}

void AAedirPlayerCharacter::Heal()
{
	RunDevCommand(TEXT("Heal"), FString(), true);
}

void AAedirPlayerCharacter::Hurt(float Amount)
{
	RunDevCommand(TEXT("Hurt"), FString::Printf(TEXT("%f"), Amount), true);
}

void AAedirPlayerCharacter::God()
{
	RunDevCommand(TEXT("God"), FString(), true);
}

void AAedirPlayerCharacter::GiveSkill(const FString& SkillName, float Amount)
{
	const FString Args = SkillName.IsEmpty() ? FString() : FString::Printf(TEXT("%s %f"), *SkillName, Amount);
	RunDevCommand(TEXT("GiveSkill"), Args, true);
}

void AAedirPlayerCharacter::ChooseRace(const FString& RaceName)
{
	RunDevCommand(TEXT("SetRace"), RaceName, true);
}

void AAedirPlayerCharacter::Wound(const FString& WoundType, const FString& Bone)
{
	RunDevCommand(TEXT("Wound"), FString::Printf(TEXT("%s %s"), *WoundType, *Bone), true);
}

void AAedirPlayerCharacter::BloodTest(const FString& BloodArgs)
{
	RunDevCommand(TEXT("BloodTest"), BloodArgs, false);
}

void AAedirPlayerCharacter::DebugBody()
{
	RunDevCommand(TEXT("DebugBody"), FString(), false);
}

void AAedirPlayerCharacter::DevHelp()
{
	RunDevCommand(TEXT("DevHelp"), FString(), false);
}

void AAedirPlayerCharacter::SetStat(const FString& StatName, float Value)
{
	RunDevCommand(TEXT("SetStat"), FString::Printf(TEXT("%s %f"), *StatName, Value), true);
}

void AAedirPlayerCharacter::ShowStats()
{
	RunDevCommand(TEXT("Stats"), FString(), false);
}

void AAedirPlayerCharacter::Push(const FString& Args)
{
	RunDevCommand(TEXT("Push"), Args, true);
}

void AAedirPlayerCharacter::Lean(const FString& Args)
{
	RunDevCommand(TEXT("Lean"), Args, true);
}

void AAedirPlayerCharacter::Knockdown(const FString& Args)
{
	RunDevCommand(TEXT("Knockdown"), Args, true);
}

void AAedirPlayerCharacter::NpcSurrender(const FString& Args)
{
	RunDevCommand(TEXT("NpcSurrender"), Args, true);
}

void AAedirPlayerCharacter::NpcGroup(const FString& Args)
{
	RunDevCommand(TEXT("NpcGroup"), Args, true);
}

void AAedirPlayerCharacter::NpcAggression(const FString& Args)
{
	RunDevCommand(TEXT("NpcAggression"), Args, true);
}

void AAedirPlayerCharacter::NpcBlood(const FString& Args)
{
	RunDevCommand(TEXT("NpcBlood"), Args, true);
}

void AAedirPlayerCharacter::HeadBlow(const FString& Args)
{
	RunDevCommand(TEXT("HeadBlow"), Args, true);
}

void AAedirPlayerCharacter::DieNow()
{
	RunDevCommand(TEXT("DieNow"), FString(), true);
}

void AAedirPlayerCharacter::LookInfo()
{
	RunDevCommand(TEXT("LookInfo"), FString(), true);
}

void AAedirPlayerCharacter::BoneAxes(const FString& Bones)
{
	RunDevCommand(TEXT("BoneAxes"), Bones, false);
}

void AAedirPlayerCharacter::CloudFlash()
{
	RunDevCommand(TEXT("CloudFlash"), FString(), false);
}

void AAedirPlayerCharacter::Holster(const FString& HandArgs)
{
	RunDevCommand(TEXT("Holster"), HandArgs, false);
}

void AAedirPlayerCharacter::WaistInfo()
{
	RunDevCommand(TEXT("WaistInfo"), FString(), false);
}

void AAedirPlayerCharacter::LayDecal(const FString& Args)
{
	RunDevCommand(TEXT("LayDecal"), Args, false);
}

void AAedirPlayerCharacter::Dent(const FString& Args)
{
	RunDevCommand(TEXT("Dent"), Args, false);
}

void AAedirPlayerCharacter::ArmourInfo()
{
	RunDevCommand(TEXT("ArmourInfo"), FString(), false);
}

void AAedirPlayerCharacter::ClearItems()
{
	RunDevCommand(TEXT("ClearItems"), FString(), false);
}

void AAedirPlayerCharacter::GaitInfo(float Seconds, float Interval)
{
	RunDevCommand(TEXT("GaitInfo"), Interval > 0.f ? FString::Printf(TEXT("%f %f"), Seconds, Interval) : FString::Printf(TEXT("%f"), Seconds), false);
}

void AAedirPlayerCharacter::AutoMove(float Forward, float Right, int32 Run, float TurnDegrees)
{
	RunDevCommand(TEXT("AutoMove"), FString::Printf(TEXT("%f %f %d %f"), Forward, Right, Run, TurnDegrees), false);
}

namespace
{
	// A blow on the chest from straight ahead, or on the back from straight behind, as a weapon of that mass and speed would land it.
	void StrikeCreature(AAedirCreature* Victim, float EnergyJoules, float MassKg, float SpeedCmPerSec, bool bFromBehind)
	{
		if (!Victim || !Victim->Balance || !Victim->GetMesh())
		{
			return;
		}
		const FVector Toward = Victim->GetActorForwardVector() * (bFromBehind ? -1.f : 1.f);
		FAedirImpactInfo Impact;
		Impact.Bone = TEXT("spine_03");
		Impact.Zone = EAedirBodyZone::Torso;
		Impact.EnergyJoules = EnergyJoules;
		Impact.Direction = -Toward;
		Impact.Location = Victim->GetMesh()->GetBoneLocation(TEXT("spine_03")) + Toward * 15.f;
		Impact.MassKg = MassKg;
		Impact.RelativeSpeed = SpeedCmPerSec;
		Victim->Balance->ApplyHitReaction(Impact);
		UE_LOG(LogTemp, Display, TEXT("[Dev] %s struck with %.0f J from %s, balance %.2f"), *Victim->GetName(), EnergyJoules, bFromBehind ? TEXT("behind") : TEXT("the front"), Victim->Balance->GetBalance());
	}
}

void AAedirPlayerCharacter::StrikeSelf(float EnergyJoules, float MassKg, float SpeedCmPerSec, int32 FromBehind)
{
	StrikeCreature(this, EnergyJoules, MassKg, SpeedCmPerSec, FromBehind != 0);
}

void AAedirPlayerCharacter::GrabDead(const FString& Bone, int32 Strip)
{
	if (!Interaction)
	{
		return;
	}
	if (Strip != 0)
	{
		FName HeldBone;
		const AAedirCreature* HeldBody = Interaction->GetGrabbedCreature(EAedirHand::Right, &HeldBone);
		UE_LOG(LogTemp, Display, TEXT("[Dev] GrabDead: grabbing %d, holds %s by %s"), Interaction->IsGrabbingBody(EAedirHand::Right) ? 1 : 0, *GetNameSafe(HeldBody), *HeldBone.ToString());
		const bool bTaken = Interaction->StripGrabbedArmor(EAedirHand::Right);
		const AAedirItemActor* Held = Interaction->GetHeldItem(EAedirHand::Right);
		UE_LOG(LogTemp, Display, TEXT("[Dev] GrabDead strip: %s, the right hand holds %s"), bTaken ? TEXT("taken") : TEXT("nothing taken"), *GetNameSafe(Held));
		return;
	}
	AAedirCreature* Dead = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->Stats && It->Stats->IsDead() && (!Dead || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Dead->GetActorLocation(), GetActorLocation())))
		{
			Dead = *It;
		}
	}
	if (!Dead || !Dead->GetMesh())
	{
		UE_LOG(LogTemp, Display, TEXT("[Dev] GrabDead: no dead body"));
		return;
	}
	const FVector Point = Dead->GetMesh()->GetBoneLocation(FName(*Bone));
	// Stepped up beside it, at its own height, swept so as not to land inside anything.
	const FVector Beside = Point + (GetActorLocation() - Point).GetSafeNormal2D() * 55.f;
	SetActorLocation(FVector(Beside.X, Beside.Y, GetActorLocation().Z), true);
	const bool bHeld = Interaction->TryGrabBody(EAedirHand::Right, &Point);
	UE_LOG(LogTemp, Display, TEXT("[Dev] GrabDead: %s %s's %s"), bHeld ? TEXT("holds") : TEXT("could not hold"), *Dead->GetName(), *Bone);
}

void AAedirPlayerCharacter::StrikePart(const FString& Bone, float EnergyJoules, float SideCm, int32 Nearest, float AheadCm)
{
	AAedirCreature* Victim = this;
	if (Nearest != 0)
	{
		Victim = nullptr;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			if (*It != this && (!Victim || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Victim->GetActorLocation(), GetActorLocation())))
			{
				Victim = *It;
			}
		}
	}
	if (!Victim || !Victim->Balance || !Victim->GetMesh() || Victim->GetMesh()->GetBoneIndex(FName(*Bone)) == INDEX_NONE)
	{
		UE_LOG(LogTemp, Warning, TEXT("[Dev] StrikePart: no body or no bone %s"), *Bone);
		return;
	}
	const FVector Ahead = Victim->GetActorForwardVector();
	const FVector Place = Victim->GetMesh()->GetBoneLocation(FName(*Bone)) + Victim->GetActorRightVector() * SideCm;
	FAedirImpactInfo Impact;
	Impact.Bone = FName(*Bone);
	Impact.Zone = Bone.StartsWith(TEXT("head")) || Bone.StartsWith(TEXT("neck")) ? EAedirBodyZone::Head : EAedirBodyZone::Torso;
	Impact.EnergyJoules = EnergyJoules;
	// From in front it pushes back; from behind (a negative AheadCm) it pushes forward.
	Impact.Direction = AheadCm >= 0.f ? -Ahead : Ahead;
	Impact.Location = Place + Ahead * AheadCm;
	Impact.MassKg = 3.f;
	Impact.RelativeSpeed = 900.f;
	Victim->Balance->ApplyHitReaction(Impact);
	UE_LOG(LogTemp, Display, TEXT("[Dev] %s struck on %s, %.0f cm to the right, with %.0f J"), *Victim->GetName(), *Bone, SideCm, EnergyJoules);
}

void AAedirPlayerCharacter::StrikeNearest(float EnergyJoules, int32 FromBehind)
{
	AAedirCreature* Nearest = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
		{
			Nearest = *It;
		}
	}
	StrikeCreature(Nearest, EnergyJoules, 4.f, 900.f, FromBehind != 0);
}

void AAedirPlayerCharacter::WarpTo(float XMetres, float YMetres, float Yaw)
{
	const FVector Spot(XMetres * 100.f, YMetres * 100.f, 0.f);
	// The ground itself, under whatever mist or tree stands over it.
	TArray<FHitResult> Hits;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirTeleport), false, this);
	GetWorld()->LineTraceMultiByObjectType(Hits, Spot + FVector(0.f, 0.f, 100000.f), Spot - FVector(0.f, 0.f, 100000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	const FHitResult* Ground = Hits.FindByPredicate([](const FHitResult& One) { return One.GetActor() && One.GetActor()->IsA<ALandscapeProxy>(); });
	if (Ground)
	{
		const FHitResult& Hit = *Ground;
		SetActorLocationAndRotation(Hit.ImpactPoint + FVector(0.f, 0.f, GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 5.f), FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		if (AController* Mind = GetController())
		{
			Mind->SetControlRotation(FRotator(0.f, Yaw, 0.f));
		}
	}
}

void AAedirPlayerCharacter::ShotCam(const FString& CameraArgs)
{
	RunDevCommand(TEXT("ShotCam"), CameraArgs, false);
}

void AAedirPlayerCharacter::RecordFrames(int32 On)
{
	// Below zero it goes on until set back; above zero it counts down a frame at a time.
	GIsDumpingMovie = On != 0 ? -1 : 0;
	UE_LOG(LogAedir, Display, TEXT("[Dev] RecordFrames %d at frame %llu"), GIsDumpingMovie, GFrameCounter);
}

void AAedirPlayerCharacter::LightningNow(float AheadCm)
{
	const FVector Ahead = GetActorLocation() + GetControlRotation().Vector().GetSafeNormal2D() * AheadCm;
	for (TActorIterator<AAedirWeatherManager> It(GetWorld()); It; ++It)
	{
		if (AheadCm > 0.f)
		{
			It->MulticastLightning(FVector(Ahead.X, Ahead.Y, GetActorLocation().Z - 90.f), FMath::FRand());
		}
		else
		{
			It->StrikeLightningNow();
		}
	}
}

void AAedirPlayerCharacter::ShapeInfo(const FString& Args)
{
	RunDevCommand(TEXT("ShapeInfo"), Args, false);
}

void AAedirPlayerCharacter::HolsterTest(int32 RightHand)
{
	if (Interaction)
	{
		Interaction->HolsterToWaist(RightHand != 0 ? EAedirHand::Right : EAedirHand::Left);
	}
}

void AAedirPlayerCharacter::PoseArm(const FString& PoseArgs)
{
	RunDevCommand(TEXT("PoseArm"), PoseArgs, true);
}

void AAedirPlayerCharacter::UpdateHairUnderHelmet()
{
	if (!Interaction || !Face)
	{
		return;
	}
	if (Hair && Hair->GetAttachParent() == Face && Hair->GroomAsset)
	{
		const FAedirArmorHit OnHead = Interaction->GetArmorAt(TEXT("head"), Face->GetBoneLocation(TEXT("head")), EAedirDamageType::Blunt);
		const bool bShown = !OnHead.bCovered;
		if (Hair->IsVisible() != bShown)
		{
			Hair->SetVisibility(bShown);
			UE_LOG(LogAedir, Log, TEXT("[Hair] %s's hair %s"), *GetName(), bShown ? TEXT("shows again") : TEXT("is under a helmet"));
		}
	}
	for (int32 Index = 0; Index < FaceGroomParts.Num(); ++Index)
	{
		UGroomComponent* Part = FaceGroomParts[Index];
		if (!Part)
		{
			continue;
		}
		const FName Bone = FaceGroomCoverBones.IsValidIndex(Index) ? FaceGroomCoverBones[Index] : FName(TEXT("head"));
		const FVector Spot = Face->GetBoneIndex(Bone) != INDEX_NONE ? Face->GetBoneLocation(Bone) : Face->GetBoneLocation(TEXT("head"));
		const bool bShown = !Interaction->GetArmorAt(TEXT("head"), Spot, EAedirDamageType::Blunt).bCovered;
		if (Part->IsVisible() != bShown)
		{
			Part->SetVisibility(bShown);
		}
	}
}

void AAedirPlayerCharacter::ClothOn(int32 bOn)
{
	AAedirCatalogItem::SetClothOn(GetWorld(), bOn != 0);
	UE_LOG(LogAedir, Display, TEXT("[Dev] Cloth %s"), AAedirCatalogItem::IsClothOn() ? TEXT("on") : TEXT("off"));
}

void AAedirPlayerCharacter::HairProbe()
{
	TArray<UGroomComponent*> Parts;
	if (Hair)
	{
		Parts.Add(Hair);
	}
	for (UGroomComponent* Part : FaceGroomParts)
	{
		if (Part)
		{
			Parts.Add(Part);
		}
	}
	const FVector HeadAt = Face ? Face->GetBoneLocation(TEXT("head")) : GetActorLocation();
	for (UGroomComponent* Part : Parts)
	{
		UGroomAsset* Asset = Part->GroomAsset;
		UE_LOG(LogAedir, Display, TEXT("[HairProbe] %s: groom %s, binding %s, shown %d (hidden in game %d), registered %d, cards forced %d, parent %s"),
			*Part->GetName(), *GetNameSafe(Asset), *GetNameSafe(Part->BindingAsset.Get()), Part->IsVisible() ? 1 : 0, Part->bHiddenInGame ? 1 : 0,
			Part->IsRegistered() ? 1 : 0, Part->bUseCards ? 1 : 0, *GetNameSafe(Part->GetAttachParent()));
		UE_LOG(LogAedir, Display, TEXT("[HairProbe]   bounds centre %.1f cm from the head (%s), radius %.1f cm; LODs %d, forced %d, wanted %d, groups %u"),
			FVector::Dist(Part->Bounds.Origin, HeadAt), *(Part->Bounds.Origin - HeadAt).ToCompactString(), Part->Bounds.SphereRadius,
			Part->GetNumLODs(), Part->GetForcedLOD(), Part->GetDesiredSyncLOD(), Part->GetGroupCount());
		if (!Asset)
		{
			continue;
		}
		for (int32 Group = 0; Group < Asset->GetNumHairGroups(); ++Group)
		{
			FString Lods;
			if (Asset->GetHairGroupsLOD().IsValidIndex(Group))
			{
				const TArray<FHairLODSettings>& Settings = Asset->GetHairGroupsLOD()[Group].LODs;
				for (int32 Lod = 0; Lod < Settings.Num(); ++Lod)
				{
					const EGroomGeometryType Type = Asset->GetGeometryType(Group, Lod);
					Lods += FString::Printf(TEXT(" [%d %s screen %.2f%s]"), Lod, Type == EGroomGeometryType::Strands ? TEXT("strands") : Type == EGroomGeometryType::Cards ? TEXT("cards") : TEXT("meshes"),
						Settings[Lod].ScreenSize, Settings[Lod].bVisible ? TEXT("") : TEXT(" off"));
				}
			}
			const float Width = Asset->GetHairGroupsRendering().IsValidIndex(Group) ? Asset->GetHairGroupsRendering()[Group].GeometrySettings.HairWidth : -1.f;
			UE_LOG(LogAedir, Display, TEXT("[HairProbe]   group %d: width %.4f cm,%s"), Group, Width, *Lods);
		}
		for (int32 Slot = 0; Slot < Part->GetNumMaterials(); ++Slot)
		{
			UMaterialInterface* Look = Part->GetMaterial(Slot);
			const UMaterial* Base = Look ? Look->GetMaterial() : nullptr;
			UE_LOG(LogAedir, Display, TEXT("[HairProbe]   slot %d: %s (base %s, made for strands %d)"), Slot, *GetNameSafe(Look), *GetNameSafe(Base),
				Base && Base->bUsedWithHairStrands ? 1 : 0);
		}
	}
}

void AAedirPlayerCharacter::FaceHairTry(float WidthScale, int32 ForcedLOD, const FString& OnlyNamed)
{
	for (UGroomComponent* Part : FaceGroomParts)
	{
		if (!Part || !Part->GroomAsset || Part->GroomAsset->GetHairGroupsRendering().IsEmpty() || (!OnlyNamed.IsEmpty() && !Part->GroomAsset->GetName().Contains(OnlyNamed)))
		{
			continue;
		}
		const float Width = Part->GroomAsset->GetHairGroupsRendering()[0].GeometrySettings.HairWidth * WidthScale;
		Part->SetHairWidth(Width);
		Part->SetForcedLOD(ForcedLOD);
		UE_LOG(LogAedir, Display, TEXT("[HairProbe] %s drawn %.4f cm wide at LOD %d"), *GetNameSafe(Part->GroomAsset), Width, ForcedLOD);
	}
}

void AAedirPlayerCharacter::HairTry(const FString& GroomPath, const FString& BindingPath)
{
	if (!Hair)
	{
		return;
	}
	if (GroomPath.Equals(TEXT("none"), ESearchCase::IgnoreCase))
	{
		// The groom goes too, or the helmet check (UpdateHairUnderHelmet) would show the hair again on the next tick.
		Hair->SetGroomAsset(nullptr);
		Hair->SetVisibility(false);
		UE_LOG(LogAedir, Display, TEXT("[HairTry] hair off"));
		return;
	}
	UGroomAsset* Groom = LoadObject<UGroomAsset>(nullptr, *GroomPath);
	UGroomBindingAsset* Binding = BindingPath.IsEmpty() ? nullptr : LoadObject<UGroomBindingAsset>(nullptr, *BindingPath);
	if (!Groom)
	{
		UE_LOG(LogAedir, Warning, TEXT("[HairTry] no groom at %s"), *GroomPath);
		return;
	}
	Hair->SetGroomAsset(Groom, Binding);
	Hair->SetVisibility(true);
	UMaterialInterface* HairLook = Cast<UMaterialInterface>(HairMaterial.TryLoad());
	for (int32 Slot = 0; Slot < Hair->GetNumMaterials(); ++Slot)
	{
		if (HairLook)
		{
			Hair->SetMaterial(Slot, HairLook);
		}
		if (UMaterialInstanceDynamic* Look = Hair->CreateDynamicMaterialInstance(Slot))
		{
			Look->SetScalarParameterValue(TEXT("hairMelanin"), HairMelanin);
			Look->SetScalarParameterValue(TEXT("hairRedness"), HairRedness);
		}
	}
	UE_LOG(LogAedir, Display, TEXT("[HairTry] %s on %s, binding %s"), *Groom->GetName(), *GetNameSafe(Face ? Face->GetSkeletalMeshAsset() : nullptr), *GetNameSafe(Binding));
}

void AAedirPlayerCharacter::BodyDump(const FString& File, bool bPosed)
{
	const FTransform Frame(GetActorRotation(), GetActorLocation() - FVector(0.0, 0.0, GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
	// The actor's frame with x to the right and y forward, so a breadth across the shoulders is along x.
	const auto Local = [&Frame](const FVector& World)
	{
		const FVector P = Frame.InverseTransformPosition(World);
		return FVector(P.Y, P.X, P.Z);
	};
	FString Out = TEXT("{\"bones\":[");
	TArray<FString> Bones;
	FString Verts;
	FString Tris;
	int32 Base = 0;
	bool bFirstBone = true;
	for (USkeletalMeshComponent* Part : { GetMesh(), Face.Get() })
	{
		FSkeletalMeshRenderData* Render = Part && Part->GetSkeletalMeshAsset() ? Part->GetSkeletalMeshAsset()->GetResourceForRendering() : nullptr;
		if (!Render || Render->LODRenderData.IsEmpty())
		{
			continue;
		}
		const int32 Lod = FMath::Clamp(Part->GetPredictedLODLevel(), 0, Render->LODRenderData.Num() - 1);
		FSkeletalMeshLODRenderData& Data = Render->LODRenderData[Lod];
		const FReferenceSkeleton& Skeleton = Part->GetSkeletalMeshAsset()->GetRefSkeleton();
		TArray<FMatrix44f> RefToLocals;
		Part->CacheRefToLocalMatrices(RefToLocals);
		if (!bPosed)
		{
			for (FMatrix44f& Matrix : RefToLocals)
			{
				Matrix = FMatrix44f::Identity;
			}
		}
		TArray<FVector3f> Points;
		USkeletalMeshComponent::ComputeSkinnedPositions(Part, Points, RefToLocals, Data, Data.SkinWeightVertexBuffer);
		const FTransform PartFrame = bPosed ? Part->GetComponentTransform() : FTransform::Identity;
		TArray<FTransform> RestBones;
		FAnimationRuntime::FillUpComponentSpaceTransforms(Skeleton, Skeleton.GetRefBonePose(), RestBones);
		// The skin's points carry their section's bone map: each point's strongest weight told by the skeleton's bone name.
		TArray<int32> Strongest;
		Strongest.Init(INDEX_NONE, Points.Num());
		for (const FSkelMeshRenderSection& Section : Data.RenderSections)
		{
			for (uint32 Vertex = Section.BaseVertexIndex; Vertex < Section.BaseVertexIndex + Section.NumVertices; ++Vertex)
			{
				uint16 Best = 0;
				int32 BestInfluence = 0;
				for (uint32 Influence = 0; Influence < Data.SkinWeightVertexBuffer.GetMaxBoneInfluences(); ++Influence)
				{
					const uint16 Weight = Data.SkinWeightVertexBuffer.GetBoneWeight(Vertex, Influence);
					if (Weight > Best)
					{
						Best = Weight;
						BestInfluence = Influence;
					}
				}
				const int32 Mapped = Data.SkinWeightVertexBuffer.GetBoneIndex(Vertex, BestInfluence);
				Strongest[Vertex] = Section.BoneMap.IsValidIndex(Mapped) ? Section.BoneMap[Mapped] : INDEX_NONE;
			}
		}
		TMap<int32, int32> BoneSlot;
		for (int32 Vertex = 0; Vertex < Points.Num(); ++Vertex)
		{
			const FVector P = bPosed ? Local(PartFrame.TransformPosition(FVector(Points[Vertex]))) : FVector(Points[Vertex]);
			const FName BoneName = Skeleton.IsValidIndex(Strongest[Vertex]) ? Skeleton.GetBoneName(Strongest[Vertex]) : NAME_None;
			int32 Slot = Bones.IndexOfByKey(BoneName.ToString());
			if (Slot == INDEX_NONE)
			{
				Slot = Bones.Add(BoneName.ToString());
				const int32 PartBone = Skeleton.FindBoneIndex(BoneName);
				const FVector At = PartBone == INDEX_NONE ? FVector::ZeroVector : bPosed ? Local(Part->GetBoneTransform(PartBone).GetLocation()) : RestBones[PartBone].GetLocation();
				Out += FString::Printf(TEXT("%s{\"name\":\"%s\",\"m\":[0,0,0,0,0,0,0,0,0,0,0,0,%.3f,%.3f,%.3f,1]}"), bFirstBone ? TEXT("") : TEXT(","), *BoneName.ToString(), At.X, At.Y, At.Z);
				bFirstBone = false;
			}
			Verts += FString::Printf(TEXT("%s[%.3f,%.3f,%.3f,%d,%d]"), Verts.IsEmpty() ? TEXT("") : TEXT(","), P.X, P.Y, P.Z, Slot, Part == GetMesh() ? 0 : 1);
		}
		TArray<uint32> Indices;
		Data.MultiSizeIndexContainer.GetIndexBuffer(Indices);
		for (const uint32 Index : Indices)
		{
			Tris += FString::Printf(TEXT("%s%d"), Tris.IsEmpty() ? TEXT("") : TEXT(","), Base + Index);
		}
		Base += Points.Num();
		UE_LOG(LogAedir, Display, TEXT("[BodyDump] %s: LOD %d, %d points, %d triangles"), *GetNameSafe(Part->GetSkeletalMeshAsset()), Lod, Points.Num(), Indices.Num() / 3);
	}
	// The named bones the measures go by, whether a point leans on them or not.
	for (const TCHAR* Name : { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_03"), TEXT("spine_05"), TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("upperarm_r") })
	{
		const FReferenceSkeleton& Skeleton = GetMesh()->GetSkeletalMeshAsset()->GetRefSkeleton();
		TArray<FTransform> RestBones;
		FAnimationRuntime::FillUpComponentSpaceTransforms(Skeleton, Skeleton.GetRefBonePose(), RestBones);
		const int32 Bone = Skeleton.FindBoneIndex(Name);
		const FVector At = bPosed ? Local(GetMesh()->GetBoneLocation(Name)) : Bone == INDEX_NONE ? FVector::ZeroVector : RestBones[Bone].GetLocation();
		Out += FString::Printf(TEXT(",{\"name\":\"%s\",\"m\":[0,0,0,0,0,0,0,0,0,0,0,0,%.3f,%.3f,%.3f,1]}"), Name, At.X, At.Y, At.Z);
	}
	Out += TEXT("],\"verts\":[") + Verts + TEXT("],\"tris\":[") + Tris + TEXT("]}");
	const FString Path = FPaths::ProjectSavedDir() / (File + TEXT(".json"));
	FFileHelper::SaveStringToFile(Out, *Path);
	UE_LOG(LogAedir, Display, TEXT("[BodyDump] written to %s"), *Path);
}

void AAedirPlayerCharacter::FrameProbe(float Seconds, const FString& Label)
{
	struct FProbe
	{
		double Elapsed = 0.0, Worst = 0.0, Game = 0.0, Draw = 0.0, Gpu = 0.0;
		int32 Frames = 0;
	};
	TSharedRef<FProbe> Probe = MakeShared<FProbe>();
	TSharedRef<FTimerHandle> Timer = MakeShared<FTimerHandle>();
	const FString Name = Label;
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(*Timer, FTimerDelegate::CreateWeakLambda(this, [this, Probe, Timer, Seconds, Name]()
	{
		const double Delta = FApp::GetDeltaTime();
		Probe->Elapsed += Delta;
		Probe->Worst = FMath::Max(Probe->Worst, Delta);
		Probe->Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
		Probe->Draw += FPlatformTime::ToMilliseconds(GRenderThreadTime);
		Probe->Gpu += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
		++Probe->Frames;
		if (Probe->Elapsed >= Seconds && Probe->Frames > 0)
		{
			const double N = Probe->Frames;
			UE_LOG(LogAedir, Display, TEXT("[FrameProbe] %s: %.1f fps (%.2f ms a frame, worst %.1f ms), game %.2f ms, drawing %.2f ms, graphics card %.2f ms, over %d frames"), *Name,
				N / Probe->Elapsed, Probe->Elapsed * 1000.0 / N, Probe->Worst * 1000.0, Probe->Game / N, Probe->Draw / N, Probe->Gpu / N, Probe->Frames);
			GetWorldTimerManager().ClearTimer(*Timer);
		}
	}), 0.001f, Params);
}

void AAedirPlayerCharacter::OffHandFree(const FString& FreeArgs)
{
	RunDevCommand(TEXT("OffHandFree"), FreeArgs, true);
}

void AAedirPlayerCharacter::MenuRow(const FString& RowName)
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	UAedirMenuSubsystem* Menus = PC && PC->GetLocalPlayer() ? PC->GetLocalPlayer()->GetSubsystem<UAedirMenuSubsystem>() : nullptr;
	if (!Menus)
	{
		return;
	}
	if (RowName == TEXT("pause"))
	{
		// Opens the pause menu, for stepping through its pages from the console.
		Menus->TogglePauseMenu(0);
		return;
	}
	if (RowName == TEXT("dump"))
	{
		// Every graphics and interface line, its value and whether it can be changed now.
		if (const UAedirSettingsSubsystem* Settings = GetGameInstance() ? GetGameInstance()->GetSubsystem<UAedirSettingsSubsystem>() : nullptr)
		{
			TArray<int32> Every = Settings->GetPageOptions(EAedirSettingsPage::Graphics);
			Every.Append(Settings->GetPageOptions(EAedirSettingsPage::Interface));
			for (const int32 Index : Every)
			{
				const FAedirSettingOption* Option = Settings->GetOption(Index);
				UE_LOG(LogAedir, Display, TEXT("[Settings] %s = %s%s"), *Option->Name, *Settings->GetValueText(Index), Option->Enabled && !Option->Enabled() ? TEXT(" (locked)") : TEXT(""));
			}
		}
		return;
	}
	if (RowName.IsEmpty())
	{
		Menus->OpenMainMenuSettings();
		return;
	}
	Menus->ChooseMainMenuRow(RowName);
}

void AAedirPlayerCharacter::ElbowCheck(const FString& CheckArgs)
{
	RunDevCommand(TEXT("ElbowCheck"), CheckArgs, false);
}

void AAedirPlayerCharacter::ClutchTest(const FString& TestArgs)
{
	RunDevCommand(TEXT("ClutchTest"), TestArgs, true);
}

void AAedirPlayerCharacter::Eye(const FString& EyeArgs)
{
	RunDevCommand(TEXT("Eye"), EyeArgs, true);
}

void AAedirPlayerCharacter::ScaleCheck(const FString& CheckArgs)
{
	RunDevCommand(TEXT("ScaleCheck"), CheckArgs, true);
}

void AAedirPlayerCharacter::HandFront()
{
	RunDevCommand(TEXT("HandFront"), FString(), false);
}

void AAedirPlayerCharacter::HitMe(const FString& HitArgs)
{
	RunDevCommand(TEXT("HitMe"), HitArgs, false);
}

void AAedirPlayerCharacter::NpcGuard(const FString& Args)
{
	RunDevCommand(TEXT("NpcGuard"), Args, false);
}

void AAedirPlayerCharacter::SeverMe(const FString& Bone)
{
	RunDevCommand(TEXT("SeverMe"), Bone, false);
}

void AAedirPlayerCharacter::BloodCount()
{
	RunDevCommand(TEXT("BloodCount"), FString(), false);
}

void AAedirPlayerCharacter::GripInfo()
{
	RunDevCommand(TEXT("GripInfo"), FString(), false);
}

void AAedirPlayerCharacter::HipProbe(const FString& ProbeArgs)
{
	RunDevCommand(TEXT("HipProbe"), ProbeArgs, false);
}

void AAedirPlayerCharacter::JumpNow()
{
	HandleJumpPressed();
	HandleJumpReleased();
}

void AAedirPlayerCharacter::GripProbe(const FString& ProbeArgs)
{
	RunDevCommand(TEXT("GripProbe"), ProbeArgs, false);
}

void AAedirPlayerCharacter::ClothGap(const FString& GapArgs)
{
	RunDevCommand(TEXT("ClothGap"), GapArgs, false);
}

void AAedirPlayerCharacter::GrabPiece()
{
	RunDevCommand(TEXT("GrabPiece"), FString(), false);
}

void AAedirPlayerCharacter::HoldGap()
{
	RunDevCommand(TEXT("HoldGap"), FString(), false);
}

void AAedirPlayerCharacter::ItemProbe(const FString& ProbeArgs)
{
	RunDevCommand(TEXT("ItemProbe"), ProbeArgs, false);
}

void AAedirPlayerCharacter::JitterProbe(const FString& ProbeArgs)
{
	RunDevCommand(TEXT("JitterProbe"), ProbeArgs, false);
}

void AAedirPlayerCharacter::MouseDrive(const FString& DriveArgs)
{
	RunDevCommand(TEXT("MouseDrive"), DriveArgs, true);
}

void AAedirPlayerCharacter::DropHand(int32 RightHand)
{
	if (Interaction)
	{
		Interaction->DropHeld(RightHand != 0 ? EAedirHand::Right : EAedirHand::Left);
	}
}

void AAedirPlayerCharacter::KickNow(float HoldShare)
{
	if (Combat)
	{
		Combat->DevHoldKick(HoldShare);
		Combat->StartKick();
	}
}

void AAedirPlayerCharacter::HandKey(int32 RightHand, int32 Release)
{
	if (Release != 0)
	{
		HandleHandReleased(RightHand != 0 ? EAedirHand::Right : EAedirHand::Left);
		return;
	}
	HandleHandPressed(RightHand != 0 ? EAedirHand::Right : EAedirHand::Left);
}

void AAedirPlayerCharacter::PlaceBlock(float Forward, float Right, float Up, float SizeCm)
{
	// A fixed block in front of the body, for trying what a held item does against something that does not give way.
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (AStaticMeshActor* Block = Cube ? GetWorld()->SpawnActor<AStaticMeshActor>(GetActorTransform().TransformPositionNoScale(FVector(Forward, Right, Up)), GetActorRotation()) : nullptr)
	{
		Block->SetMobility(EComponentMobility::Movable);
		Block->GetStaticMeshComponent()->SetStaticMesh(Cube);
		Block->SetActorScale3D(FVector(SizeCm / 100.f));
		Block->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
	}
}

void AAedirPlayerCharacter::HandWatch(int32 RightHand, float Seconds)
{
	// How much the hand turns against the body over a stretch of time, and how fast at the worst moment.
	const FName HandBone = RightHand != 0 ? TEXT("hand_r") : TEXT("hand_l");
	struct FWatch
	{
		FTimerHandle Timer;
		FQuat Last = FQuat::Identity;
		bool bStarted = false;
		float Elapsed = 0.f;
		float PeakAt = 0.f;
		float Total = 0.f;
		float Peak = 0.f;
	};
	TSharedRef<FWatch> Watch = MakeShared<FWatch>();
	const float Step = 1.f / 60.f;
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, HandBone, Seconds, Step]()
	{
		const FQuat Now = GetActorQuat().Inverse() * GetMesh()->GetBoneQuaternion(HandBone);
		Watch->Elapsed += Step;
		if (Watch->bStarted)
		{
			const float Degrees = FMath::RadiansToDegrees(static_cast<float>(Watch->Last.AngularDistance(Now)));
			Watch->Total += Degrees;
			if (Degrees > Watch->Peak)
			{
				Watch->Peak = Degrees;
				Watch->PeakAt = Watch->Elapsed;
			}
		}
		Watch->Last = Now;
		Watch->bStarted = true;
		if (Watch->Elapsed >= Seconds)
		{
			UE_LOG(LogTemp, Display, TEXT("HandWatch total %.0f deg, worst step %.1f deg at %.2f s, spine twist %.1f"), Watch->Total, Watch->Peak, Watch->PeakAt, Combat ? Combat->GetSwingTwistDegrees() : 0.f);
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), Step, true);
}

void AAedirPlayerCharacter::HeadCamera()
{
	HandleHeadCameraPressed();
}

void AAedirPlayerCharacter::PhotoToggle(float RealSeconds)
{
	HandleHeadCameraPressed();
	if (RealSeconds <= 0.f)
	{
		return;
	}
	TWeakObjectPtr<AAedirPlayerCharacter> Self(this);
	const double Until = FPlatformTime::Seconds() + RealSeconds;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self, Until](float)
	{
		if (!Self.IsValid())
		{
			return false;
		}
		if (FPlatformTime::Seconds() < Until)
		{
			return true;
		}
		Self->HandleHeadCameraPressed();
		UE_LOG(LogAedir, Display, TEXT("[Dev] PhotoToggle: the photo camera is put away"));
		return false;
	}));
}

void AAedirPlayerCharacter::PhotoShots(int32 Count, float RealSeconds)
{
	if (!bPhotoCamera)
	{
		HandleHeadCameraPressed();
	}
	TWeakObjectPtr<AAedirPlayerCharacter> Self(this);
	double Next = FPlatformTime::Seconds() + RealSeconds;
	int32 Left = Count;
	// Where every body part of every creature was as the camera came out, to see how far each has gone since.
	TArray<TPair<TWeakObjectPtr<USkeletalMeshComponent>, TArray<FVector>>> Start;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (USkeletalMeshComponent* Body = It->GetMesh())
		{
			TArray<FVector>& Places = Start.Emplace_GetRef(Body, TArray<FVector>()).Value;
			for (const FBodyInstance* Part : Body->Bodies)
			{
				Places.Add(Part ? Part->GetUnrealWorldTransform().GetLocation() : FVector::ZeroVector);
			}
		}
	}
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self, Next, Left, RealSeconds, Start](float) mutable
	{
		APlayerController* PlayerController = Self.IsValid() ? Cast<APlayerController>(Self->GetController()) : nullptr;
		if (!PlayerController || Left <= 0)
		{
			return false;
		}
		if (FPlatformTime::Seconds() >= Next)
		{
			PlayerController->ConsoleCommand(TEXT("HighResShot 1"));
			UE_LOG(LogAedir, Display, TEXT("[Dev] PhotoShots: picture %d"), Left);
			for (const TPair<TWeakObjectPtr<USkeletalMeshComponent>, TArray<FVector>>& Was : Start)
			{
				const USkeletalMeshComponent* Body = Was.Key.Get();
				float Furthest = 0.f;
				FName FurthestPart;
				for (int32 Index = 0; Body && Index < Body->Bodies.Num() && Index < Was.Value.Num(); ++Index)
				{
					const FBodyInstance* Part = Body->Bodies[Index];
					const float Gone = Part ? static_cast<float>(FVector::Dist(Part->GetUnrealWorldTransform().GetLocation(), Was.Value[Index])) : 0.f;
					if (Gone > Furthest)
					{
						Furthest = Gone;
						FurthestPart = Part->BodySetup.IsValid() ? Part->BodySetup->BoneName : NAME_None;
					}
				}
				UE_LOG(LogAedir, Display, TEXT("[Dev] PhotoShots: %s has moved up to %.2f cm (%s) since the camera came out"), *GetNameSafe(Body ? Body->GetOwner() : nullptr), Furthest, *FurthestPart.ToString());
			}
			Next += RealSeconds;
			--Left;
		}
		return Left > 0;
	}));
}

void AAedirPlayerCharacter::MouseInput(float ValueX, float ValueY, float Seconds)
{
	TSharedRef<FTimerHandle> Timer = MakeShared<FTimerHandle>();
	TSharedRef<float> Left = MakeShared<float>(Seconds);
	TSharedRef<uint64> LastFrame = MakeShared<uint64>(0);
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(*Timer, FTimerDelegate::CreateWeakLambda(this, [this, Timer, Left, LastFrame, ValueX, ValueY]()
	{
		if (*LastFrame == GFrameCounter)
		{
			return;
		}
		*LastFrame = GFrameCounter;
		// The values are a second's worth, as the mouse axes give them spread over the frames.
		const float Dt = GetWorld()->GetDeltaSeconds();
		HandleMouseX(ValueX * Dt);
		HandleMouseY(ValueY * Dt);
		*Left -= Dt;
		if (*Left <= 0.f)
		{
			GetWorldTimerManager().ClearTimer(*Timer);
		}
	}), 1.f / 240.f, Params);
	// The game's timers stand still while it is paused (the photo camera): the mouse goes on then by the real time.
	TWeakObjectPtr<AAedirPlayerCharacter> Self(this);
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self, Left, LastFrame, ValueX, ValueY](float RealSeconds)
	{
		if (!Self.IsValid() || *Left <= 0.f)
		{
			return false;
		}
		if (Self->GetWorld()->IsPaused() && *LastFrame != GFrameCounter)
		{
			*LastFrame = GFrameCounter;
			const float Dt = FMath::Min(RealSeconds, 0.1f);
			Self->HandleMouseX(ValueX * Dt);
			Self->HandleMouseY(ValueY * Dt);
			*Left -= Dt;
		}
		return *Left > 0.f;
	}));
}

void AAedirPlayerCharacter::PoseMeasure(const FString& Label)
{
	if (Combat)
	{
		UAedirProceduralAnimInstance* Pose = GetMesh() ? Cast<UAedirProceduralAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr;
		const FVector PoseHand = Pose ? GetActorTransform().InverseTransformPosition(Pose->GetPoseArmWorld(1, 2).GetLocation()) : FVector::ZeroVector;
		UE_LOG(LogAedir, Display, TEXT("[PoseMeasure] %s right %s | anim hand %.0f %.0f %.0f"), *Label, *Combat->DevMeasurePose(EAedirHand::Right), PoseHand.X, PoseHand.Y, PoseHand.Z);
	}
}

void AAedirPlayerCharacter::ArmBones(const FString& Label)
{
	if (!GetMesh())
	{
		return;
	}
	FString Line;
	for (const TCHAR* Bone : { TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("pelvis") })
	{
		const FVector Local = GetActorTransform().InverseTransformPositionNoScale(GetMesh()->GetBoneLocation(Bone));
		Line += FString::Printf(TEXT(" %s %.1f %.1f %.1f"), Bone, Local.X, Local.Y, Local.Z);
	}
	if (UAedirProceduralAnimInstance* Pose = Cast<UAedirProceduralAnimInstance>(GetMesh()->GetAnimInstance()))
	{
		Line += TEXT(" | ") + Pose->DevWrists();
		const FRotator Chest = GetActorTransform().InverseTransformRotation(GetMesh()->GetBoneQuaternion(TEXT("spine_05"))).Rotator();
		Line += FString::Printf(TEXT(" | lead %d grip %d chest yaw %.0f pitch %.0f roll %.0f"), Combat && Combat->IsLeadFootRight() ? 1 : 0, Combat && Combat->IsTwoHandGrip() ? 1 : 0, Chest.Yaw, Chest.Pitch, Chest.Roll);
	}
	UE_LOG(LogAedir, Display, TEXT("[ArmBones] %s%s"), *Label, *Line);
}

void AAedirPlayerCharacter::Wash()
{
	if (Wounds)
	{
		Wounds->WashBlood(1.f);
	}
	// The dirt washes out of the clothes with it, and they come out soaked.
	if (ClothSoil)
	{
		ClothSoil->Wash(1.f);
	}
	int32 Stained = 0;
	for (const AAedirItemActor* Item : Interaction ? Interaction->GetWornItemsCopy() : TArray<AAedirItemActor*>())
	{
		Stained += Item ? Item->Stains.Num() : 0;
	}
	const FString Message = FString::Printf(TEXT("Washed: the blood is off the body and out of the clothes (%d stains left)."), Stained);
	UE_LOG(LogAedir, Display, TEXT("[Dev] %s"), *Message);
	UAedirDevTools::OnReported().Broadcast(Message);
}

void AAedirPlayerCharacter::ClothInfo()
{
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (FVector::Dist(It->GetActorLocation(), GetActorLocation()) > 1500.f)
		{
			continue;
		}
		TArray<USkeletalMeshComponent*> Parts;
		It->GetComponents<USkeletalMeshComponent>(Parts, true);
		TArray<AActor*> Held;
		It->GetAttachedActors(Held, true, true);
		for (AActor* Thing : Held)
		{
			TArray<USkeletalMeshComponent*> More;
			Thing->GetComponents<USkeletalMeshComponent>(More, true);
			Parts.Append(More);
		}
		for (const USkeletalMeshComponent* Part : Parts)
		{
			const USkeletalMesh* Model = Part ? Part->GetSkeletalMeshAsset() : nullptr;
			if (!Model || Model->GetMeshClothingAssets().IsEmpty())
			{
				continue;
			}
			const TMap<int32, FClothSimulData>& Sim = Part->GetCurrentClothingData_GameThread();
			int32 Points = 0;
			float Furthest = 0.f;
			FVector Mean = FVector::ZeroVector;
			for (const TPair<int32, FClothSimulData>& Entry : Sim)
			{
				Points += Entry.Value.Positions.Num();
				for (const FVector3f& At : Entry.Value.Positions)
				{
					Mean += (FVector)At;
				}
			}
			Mean /= FMath::Max(Points, 1);
			UE_LOG(LogAedir, Display, TEXT("[Cloth] %s %s on %s: simulation %d, suspended %d, disabled %d, leader %s, visible %d, %d cloth points, their middle %s"), *It->GetName(), *Model->GetName(), *GetNameSafe(Part->GetOwner()),
				Part->GetClothingSimulation() ? 1 : 0, Part->IsClothingSimulationSuspended() ? 1 : 0, Part->bDisableClothSimulation ? 1 : 0, *GetNameSafe(Part->LeaderPoseComponent.Get()), Part->IsVisible() ? 1 : 0, Points, *Mean.ToCompactString());
		}
	}
}

void AAedirPlayerCharacter::HandSpeedWatch(float Seconds, float WindowSeconds)
{
	struct FHandWatch
	{
		FTimerHandle Timer;
		FVector Last[2];
		bool bStarted = false;
		double Start = 0.0;
		double WindowStart = 0.0;
		float Peak[2] = { 0.f, 0.f };
		// The head, the hips and the knees, each against where the hips were: how fast the body's own shape changes.
		FVector LastPart[4];
		float PartPeak[4] = { 0.f, 0.f, 0.f, 0.f };
		// The most the trunk and the head were swayed by a blow (degrees) in the window.
		FVector SwayPeak = FVector::ZeroVector;
		FVector HeadSwayPeak = FVector::ZeroVector;
		uint64 LastFrame = 0;
	};
	TSharedRef<FHandWatch> Watch = MakeShared<FHandWatch>();
	Watch->Start = GetWorld()->GetTimeSeconds();
	Watch->WindowStart = Watch->Start;
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	const float Total = FMath::Clamp(Seconds, 0.2f, 60.f);
	const float Window = FMath::Clamp(WindowSeconds, 0.f, 5.f);
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Total, Window]()
	{
		const USkeletalMeshComponent* Body = GetMesh();
		const double Now = GetWorld()->GetTimeSeconds();
		const float Delta = GetWorld()->GetDeltaSeconds();
		if (!Body || Watch->LastFrame == GFrameCounter || Delta <= 0.f)
		{
			return;
		}
		Watch->LastFrame = GFrameCounter;
		const FVector Chest = (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5;
		const FVector Hands[2] = { Body->GetBoneLocation(TEXT("hand_l")) - Chest, Body->GetBoneLocation(TEXT("hand_r")) - Chest };
		const FVector Hips = Body->GetBoneLocation(TEXT("pelvis"));
		const FVector Parts[4] = { Body->GetBoneLocation(TEXT("head")) - Hips, Hips, Body->GetBoneLocation(TEXT("calf_l")) - Hips, Body->GetBoneLocation(TEXT("calf_r")) - Hips };
		for (int32 Part = 0; Part < 4; ++Part)
		{
			if (Watch->bStarted)
			{
				Watch->PartPeak[Part] = FMath::Max(Watch->PartPeak[Part], static_cast<float>(FVector::Dist(Parts[Part], Watch->LastPart[Part])) / Delta);
			}
			Watch->LastPart[Part] = Parts[Part];
		}
		if (Balance)
		{
			const FRotator Sway = Balance->GetHitSway();
			const FRotator HeadSway = Balance->GetHeadSway();
			Watch->SwayPeak = Watch->SwayPeak.ComponentMax(FVector(FMath::Abs(Sway.Pitch), FMath::Abs(Sway.Roll), FMath::Abs(Sway.Yaw)));
			Watch->HeadSwayPeak = Watch->HeadSwayPeak.ComponentMax(FVector(FMath::Abs(HeadSway.Pitch), FMath::Abs(HeadSway.Roll), FMath::Abs(HeadSway.Yaw)));
		}
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			if (Watch->bStarted)
			{
				Watch->Peak[Slot] = FMath::Max(Watch->Peak[Slot], static_cast<float>(FVector::Dist(Hands[Slot], Watch->Last[Slot])) / Delta);
			}
			Watch->Last[Slot] = Hands[Slot];
		}
		Watch->bStarted = true;
		if (Now - Watch->WindowStart >= Window)
		{
			UE_LOG(LogAedir, Display, TEXT("[HandSpeed] t=%.2f fastest left %.0f right %.0f cm/s | lying %d hoisting %d getting up %d settling %d | head %.0f hips %.0f knees %.0f %.0f | sway p%.0f r%.0f y%.0f head p%.0f r%.0f y%.0f"), Now - Watch->Start, Watch->Peak[0], Watch->Peak[1],
				Balance && Balance->IsRagdoll() ? 1 : 0, Balance && Balance->IsHoisting() ? 1 : 0, Balance && Balance->IsGettingUp() ? 1 : 0, Balance && Balance->IsSettling() ? 1 : 0,
				Watch->PartPeak[0], Watch->PartPeak[1], Watch->PartPeak[2], Watch->PartPeak[3], Watch->SwayPeak.X, Watch->SwayPeak.Y, Watch->SwayPeak.Z, Watch->HeadSwayPeak.X, Watch->HeadSwayPeak.Y, Watch->HeadSwayPeak.Z);
			Watch->SwayPeak = FVector::ZeroVector;
			Watch->HeadSwayPeak = FVector::ZeroVector;
			Watch->WindowStart = Now;
			Watch->Peak[0] = 0.f;
			Watch->Peak[1] = 0.f;
			for (float& PartPeak : Watch->PartPeak)
			{
				PartPeak = 0.f;
			}
		}
		if (Now - Watch->Start > Total)
		{
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 0.001f, Params);
}

void AAedirPlayerCharacter::HeadSide(const FString& Label)
{
	const AAedirItemActor* Item = Interaction ? Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
	if (!Item || !GetMesh())
	{
		return;
	}
	FBox Bounds(ForceInit);
	TInlineComponentArray<UStaticMeshComponent*> Parts(Item);
	for (const UStaticMeshComponent* Part : Parts)
	{
		if (Part && Part->GetStaticMesh() && Part->IsVisible())
		{
			Bounds += Part->Bounds.GetBox();
		}
	}
	const FVector Axis = Item->GetActorForwardVector();
	const FVector Grip = Item->GetGripWorld();
	// The far half of the model only: the head, not the grip and the pommel.
	FBox Far(ForceInit);
	// The point of the far end furthest off the haft: the edge of an axe, which stands out further than its back.
	FVector Outmost = FVector::ZeroVector;
	for (const UStaticMeshComponent* Part : Parts)
	{
		const UStaticMesh* Model = Part ? Part->GetStaticMesh() : nullptr;
		const FStaticMeshLODResources* Lod = Model && Model->GetRenderData() && Model->GetRenderData()->LODResources.Num() ? &Model->GetRenderData()->LODResources[0] : nullptr;
		if (!Lod || !Part->IsVisible())
		{
			continue;
		}
		const FPositionVertexBuffer& Points = Lod->VertexBuffers.PositionVertexBuffer;
		double FarthestAlong = -1.0e9;
		for (uint32 Index = 0; Index < Points.GetNumVertices(); ++Index)
		{
			FarthestAlong = FMath::Max(FarthestAlong, FVector::DotProduct(Part->GetComponentTransform().TransformPosition(FVector(Points.VertexPosition(Index))) - Grip, Axis));
		}
		for (uint32 Index = 0; Index < Points.GetNumVertices(); ++Index)
		{
			const FVector P = Part->GetComponentTransform().TransformPosition(FVector(Points.VertexPosition(Index)));
			if (FVector::DotProduct(P - Grip, Axis) > FarthestAlong - 20.0)
			{
				Far += P;
				const FVector Off = FVector::VectorPlaneProject(P - Grip, Axis);
				Outmost = Off.SizeSquared() > Outmost.SizeSquared() ? Off : Outmost;
			}
		}
	}
	if (!Far.IsValid)
	{
		return;
	}
	const FVector FromHaft = FVector::VectorPlaneProject(Far.GetCenter() - Grip, Axis);
	const FVector Local = GetActorTransform().InverseTransformVectorNoScale(FromHaft.GetSafeNormal());
	const FVector Knuckles = FVector::VectorPlaneProject(GetMesh()->GetBoneTransform(TEXT("hand_r")).GetRotation().GetAxisX(), Axis).GetSafeNormal();
	UE_LOG(LogAedir, Display, TEXT("[HeadSide] %s %s: the head stands %.1f cm off the haft, towards %s in the body's frame; against the hand's forward axis %.2f; its outmost point %.1f cm off towards %s"), *Label, *Item->ItemName.ToString(),
		FromHaft.Size(), *Local.ToCompactString(), FVector::DotProduct(FromHaft.GetSafeNormal(), Knuckles), Outmost.Size(), *GetActorTransform().InverseTransformVectorNoScale(Outmost.GetSafeNormal()).ToCompactString());
}

void AAedirPlayerCharacter::LodInfo()
{
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (FVector::Dist(It->GetActorLocation(), GetActorLocation()) > 1500.f)
		{
			continue;
		}
		TArray<USkeletalMeshComponent*> Parts;
		It->GetComponents<USkeletalMeshComponent>(Parts, true);
		TArray<AActor*> Held;
		It->GetAttachedActors(Held, true, true);
		for (AActor* Thing : Held)
		{
			TArray<USkeletalMeshComponent*> More;
			Thing->GetComponents<USkeletalMeshComponent>(More, true);
			Parts.Append(More);
		}
		for (USkeletalMeshComponent* Part : Parts)
		{
			USkeletalMesh* Model = Part ? Part->GetSkeletalMeshAsset() : nullptr;
			FSkeletalMeshRenderData* Render = Model ? Model->GetResourceForRendering() : nullptr;
			if (!Render || Render->LODRenderData.IsEmpty() || !Part->IsVisible())
			{
				continue;
			}
			const USkinnedMeshComponent* Leader = Part->LeaderPoseComponent.Get();
			UE_LOG(LogAedir, Display, TEXT("[LodInfo] %s %s on %s: %d steps, drawn %d (forced %d), leader %s drawn %d, sync to parent %d"), *It->GetName(), *Model->GetName(), *GetNameSafe(Part->GetOwner()),
				Render->LODRenderData.Num(), Part->GetPredictedLODLevel(), Part->GetForcedLOD(), *GetNameSafe(Leader), Leader ? Leader->GetPredictedLODLevel() : -1, Part->bSyncAttachParentLOD ? 1 : 0);
			TArray<FMatrix44f> RefToLocals;
			Part->CacheRefToLocalMatrices(RefToLocals);
			TArray<FVector3f> First;
			for (int32 Lod = 0; Lod < Render->LODRenderData.Num(); ++Lod)
			{
				FSkeletalMeshLODRenderData& Data = Render->LODRenderData[Lod];
				TArray<FVector3f> Points;
				USkeletalMeshComponent::ComputeSkinnedPositions(Part, Points, RefToLocals, Data, Data.SkinWeightVertexBuffer);
				FBox Box(ForceInit);
				for (const FVector3f& Point : Points)
				{
					Box += Part->GetComponentTransform().TransformPosition(FVector(Point));
				}
				int32 Cloth = 0;
				for (const FSkelMeshRenderSection& Section : Data.RenderSections)
				{
					Cloth += Section.HasClothingData() ? 1 : 0;
				}
				// The nearest of the first step's points to a sample of this step's: how far apart the two skins lie.
				float Apart = 0.f;
				int32 Samples = 0;
				if (Lod == 0)
				{
					First = Points;
				}
				else
				{
					const int32 Stride = FMath::Max(Points.Num() / 200, 1);
					for (int32 Index = 0; Index < Points.Num(); Index += Stride)
					{
						float Nearest = TNumericLimits<float>::Max();
						for (int32 Other = 0; Other < First.Num(); Other += FMath::Max(First.Num() / 4000, 1))
						{
							Nearest = FMath::Min(Nearest, FVector3f::DistSquared(Points[Index], First[Other]));
						}
						Apart += FMath::Sqrt(Nearest);
						++Samples;
					}
				}
				UE_LOG(LogAedir, Display, TEXT("[LodInfo]   step %d: %d points, %d bones kept, %d cloth sections, middle %s size %s, %.1f cm from the first step's skin on average"),
					Lod, Points.Num(), Data.RequiredBones.Num(), Cloth, *Box.GetCenter().ToCompactString(), *Box.GetSize().ToCompactString(), Samples > 0 ? Apart / Samples : 0.f);
			}
		}
	}
}

void AAedirPlayerCharacter::CamInfoLength()
{
	UE_LOG(LogAedir, Display, TEXT("[Dev] Camera arm %.0f cm (fight pull-back %.2f)"), CameraBoom ? CameraBoom->TargetArmLength : 0.f, FightPullBackAlpha);
}

void AAedirPlayerCharacter::HoldKeys(float Forward, float Right, float Seconds)
{
	DevHeldKeys = FVector2D(Forward, Right);
	DevHeldKeysLeft = Seconds;
	UE_LOG(LogAedir, Display, TEXT("[Dev] Holding the keys forward %.1f right %.1f for %.1f s, camera yaw %.0f"), Forward, Right, Seconds, GetControlRotation().Yaw);
}

void AAedirPlayerCharacter::MouseWheel(float Notches)
{
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		PlayerController->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseWheelAxis, IE_Axis, Notches));
	}
}

void AAedirPlayerCharacter::KeyPress(const FString& Key, int32 Down)
{
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		PlayerController->InputKey(FInputKeyEventArgs::CreateSimulated(FKey(*Key), Down != 0 ? IE_Pressed : IE_Released, Down != 0 ? 1.f : 0.f));
	}
}

void AAedirPlayerCharacter::FistButton(int32 LeftButton, int32 Down)
{
	if (LeftButton != 0)
	{
		Down != 0 ? HandleRightGuardPressed() : HandleRightGuardReleased();
	}
	else
	{
		Down != 0 ? HandleLeftGuardPressed() : HandleLeftGuardReleased();
	}
}

void AAedirPlayerCharacter::CrouchKey(int32 Down)
{
	Down != 0 ? HandleCrouchPressed() : HandleCrouchReleased();
}

void AAedirPlayerCharacter::JumpKey(int32 Down)
{
	Down != 0 ? HandleJumpPressed() : HandleJumpReleased();
}

void AAedirPlayerCharacter::TwoHand(int32 On)
{
	if (FistArms)
	{
		FistArms->SetTwoHand(On != 0);
		UE_LOG(LogAedir, Display, TEXT("[TwoHand] both hands %d (could %d)"), FistArms->IsTwoHand() ? 1 : 0, FistArms->CanTakeBothHands() ? 1 : 0);
	}
}

void AAedirPlayerCharacter::Physics(int32 On)
{
	IConsoleVariable* Posed = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.DirectPose"));
	if (!Posed)
	{
		return;
	}
	const bool bPhysics = On < 0 ? Posed->GetInt() != 0 : On != 0;
	Posed->Set(bPhysics ? 0 : 1, ECVF_SetByConsole);
	// With the physics on, a held weapon is part of the hand's body and its arm is left to its muscles, so the weapon is
	// stopped by what it meets; it is solid to every body and weapon, its holder's own trunk and limbs too, and passes only
	// its holder's own hands, which close on it. Off, all three are as the game runs without physics.
	const TPair<const TCHAR*, int32> Settings[] = { { TEXT("aedir.WeldHeld"), bPhysics ? 1 : 0 }, { TEXT("aedir.PosedArms"), bPhysics ? 0 : 1 },
		{ TEXT("aedir.HeldPassesOwnBody"), bPhysics ? 0 : 1 } };
	for (const TPair<const TCHAR*, int32>& Setting : Settings)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Setting.Key))
		{
			Variable->Set(Setting.Value, ECVF_SetByConsole);
		}
	}
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		It->ApplyBodyMask();
	}
	// The clothes' cloth goes with the bodies' physics.
	AAedirCatalogItem::SetClothOn(GetWorld(), bPhysics);
	// The hands' bodies go over to the physics on the next frames; a weapon is welded to a hand only once it simulates.
	FTimerHandle Refresh;
	GetWorldTimerManager().SetTimer(Refresh, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		for (TActorIterator<AAedirItemActor> It(GetWorld()); It; ++It)
		{
			It->RefreshHeldPhysics();
		}
	}), 0.25f, false);
	const FString Message = bPhysics ? TEXT("Physics on: the bodies are held to their poses by their muscles, held weapons are solid, clothes are cloth.") : TEXT("Physics off: the bodies are posed directly, clothes only follow the bones.");
	UE_LOG(LogAedir, Display, TEXT("[Physics] %s"), *Message);
	UAedirDevTools::OnReported().Broadcast(Message);
}

void AAedirPlayerCharacter::Noclip()
{
	SetNoclip(!bNoclip);
	if (!HasAuthority())
	{
		ServerSetNoclip(bNoclip);
	}
	const FString Message = bNoclip ? TEXT("Noclip on: fly with WASD, Space up, Ctrl down, Shift faster.") : FString::Printf(TEXT("Noclip off at %s."), *GetActorLocation().ToCompactString());
	UE_LOG(LogAedir, Display, TEXT("[Noclip] %s"), *Message);
	UAedirDevTools::OnReported().Broadcast(Message);
}

void AAedirPlayerCharacter::Tcl()
{
	Noclip();
}

void AAedirPlayerCharacter::BodyHeights(const FString& Label)
{
	AAedirCreature* Nearest = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
		{
			Nearest = *It;
		}
	}
	for (const AAedirCreature* Body : { static_cast<const AAedirCreature*>(this), static_cast<const AAedirCreature*>(Nearest) })
	{
		const USkeletalMeshComponent* Skin = Body ? Body->GetMesh() : nullptr;
		if (!Skin)
		{
			continue;
		}
		const auto At = [Skin](const TCHAR* Bone) { return Skin->GetBoneLocation(FName(Bone)); };
		const float Sole = static_cast<float>(FMath::Min(At(TEXT("foot_l")).Z, At(TEXT("foot_r")).Z));
		UE_LOG(LogAedir, Display, TEXT("[BodyHeights] %s %s: head %.0f neck %.0f chest %.0f pelvis %.0f knee %.0f above the feet | pelvis to head %.0f, thigh %.0f, shin %.0f, upper arm %.0f, forearm %.0f, mesh scale %.2f"),
			*Label, *Body->GetName(), At(TEXT("head")).Z - Sole, At(TEXT("neck_01")).Z - Sole, At(TEXT("spine_03")).Z - Sole, At(TEXT("pelvis")).Z - Sole, At(TEXT("calf_l")).Z - Sole,
			FVector::Dist(At(TEXT("pelvis")), At(TEXT("head"))), FVector::Dist(At(TEXT("thigh_l")), At(TEXT("calf_l"))), FVector::Dist(At(TEXT("calf_l")), At(TEXT("foot_l"))),
			FVector::Dist(At(TEXT("upperarm_l")), At(TEXT("lowerarm_l"))), FVector::Dist(At(TEXT("lowerarm_l")), At(TEXT("hand_l"))), Skin->GetComponentScale().Z);
	}
}

void AAedirPlayerCharacter::JointCheck()
{
	const USkeletalMeshComponent* Skin = GetMesh();
	for (const FConstraintInstance* Joint : Skin->Constraints)
	{
		const FName Child = Joint->ConstraintBone1;
		const FName Parent = Joint->ConstraintBone2;
		const FTransform ChildBone = Skin->GetSocketTransform(Child);
		const FTransform ParentBone = Skin->GetSocketTransform(Parent);
		const FVector OnParent = ParentBone.TransformPosition(Joint->GetRefFrame(EConstraintFrame::Frame2).GetLocation());
		const FVector OnChild = ChildBone.TransformPosition(Joint->GetRefFrame(EConstraintFrame::Frame1).GetLocation());
		UE_LOG(LogAedir, Display, TEXT("[JointCheck] %s (%s on %s): parent's anchor %.1f cm off the child bone, child's %.1f, bone length %.1f, parent anchor along %.2f of it, scale %.2f"),
			*Joint->JointName.ToString(), *Child.ToString(), *Parent.ToString(), FVector::Dist(OnParent, ChildBone.GetLocation()), FVector::Dist(OnChild, ChildBone.GetLocation()),
			FVector::Dist(ChildBone.GetLocation(), ParentBone.GetLocation()),
			FVector::DotProduct(OnParent - ParentBone.GetLocation(), (ChildBone.GetLocation() - ParentBone.GetLocation()).GetSafeNormal()) / FMath::Max(FVector::Dist(ChildBone.GetLocation(), ParentBone.GetLocation()), 0.01),
			ParentBone.GetScale3D().X);
	}
}

void AAedirPlayerCharacter::BladeNear(float Seconds)
{
	BladeWatchLeft = Seconds;
	BladeWatchClosest = TNumericLimits<float>::Max();
	GetWorldTimerManager().SetTimer(BladeWatchTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		const float Step = GetWorld()->GetDeltaSeconds();
		BladeWatchLeft -= Step;
		const AAedirItemActor* Blade = Interaction ? Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
		const AAedirCreature* Nearest = nullptr;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			if (*It != this && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
			{
				Nearest = *It;
			}
		}
		if (Blade && Nearest && Nearest->GetMesh())
		{
			FVector Lo, Hi;
			Blade->GetActorBounds(true, Lo, Hi);
			const float Half = static_cast<float>((Hi - Lo).Size() * 0.5);
			const FVector Middle = (Lo + Hi) * 0.5;
			const FVector Along = Blade->GetActorForwardVector().GetSafeNormal();
			const FVector Chest = Nearest->GetMesh()->GetBoneLocation(TEXT("spine_03"));
			const float Distance = static_cast<float>(FMath::PointDistToSegment(Chest, Middle - Along * Half, Middle + Along * Half));
			BladeWatchClosest = FMath::Min(BladeWatchClosest, Distance);
		}
		if (BladeWatchLeft <= 0.f)
		{
			GetWorldTimerManager().ClearTimer(BladeWatchTimer);
			UE_LOG(LogAedir, Display, TEXT("[BladeWatch] the blade came within %.1f cm of the chest bone of the nearest body"), BladeWatchClosest);
		}
	}), 0.001f, true);
}

void AAedirPlayerCharacter::Wobble(float Seconds)
{
	WobbleLeft = Seconds;
	WobbleFrames = 0;
	WobbleTurns = 0;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		WobbleSum[Index] = 0.f;
		WobbleMost[Index] = 0.f;
	}
	WobbleLastOff = FVector::ZeroVector;
	WobbleLastStep = FVector::ZeroVector;
	WobbleHeadSum = FVector::ZeroVector;
	WobbleHeadSquares = FVector::ZeroVector;
	WobbleLastHead = FVector::ZeroVector;
	WobbleLastHeadStep = FVector::ZeroVector;
	WobbleHeadTurns = 0;
	GetWorldTimerManager().SetTimer(WobbleTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		WobbleLeft -= GetWorld()->GetDeltaSeconds();
		const UAedirBodyControlComponent* Muscles = FindComponentByClass<UAedirBodyControlComponent>();
		const TCHAR* const Watched[4] = { TEXT("head"), TEXT("spine_03"), TEXT("hand_l"), TEXT("hand_r") };
		// The head as the body carries it, in the frame of the capsule: a body that bobs on its hips moves it about there.
		const FVector Head = GetActorTransform().InverseTransformPositionNoScale(GetMesh()->GetBoneLocation(TEXT("head")));
		WobbleHeadSum += Head;
		WobbleHeadSquares += Head * Head;
		const FVector HeadStep = Head - WobbleLastHead;
		if (WobbleFrames > 1 && HeadStep.Size() > 0.05 && FVector::DotProduct(HeadStep, WobbleLastHeadStep) < 0.0)
		{
			++WobbleHeadTurns;
		}
		if (HeadStep.Size() > 0.05)
		{
			WobbleLastHeadStep = HeadStep;
		}
		WobbleLastHead = Head;
		if (Muscles)
		{
			++WobbleFrames;
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const FVector Off = GetMesh()->GetBoneLocation(FName(Watched[Index])) - Muscles->GetPoseLocation(FName(Watched[Index]));
				WobbleSum[Index] += static_cast<float>(Off.Size());
				WobbleMost[Index] = FMath::Max(WobbleMost[Index], static_cast<float>(Off.Size()));
				if (Index == 0)
				{
					const FVector Step = Off - WobbleLastOff;
					if (Step.Size() > 0.05 && FVector::DotProduct(Step, WobbleLastStep) < 0.0)
					{
						++WobbleTurns;
					}
					if (Step.Size() > 0.05)
					{
						WobbleLastStep = Step;
					}
					WobbleLastOff = Off;
				}
			}
		}
		if (WobbleLeft <= 0.f)
		{
			GetWorldTimerManager().ClearTimer(WobbleTimer);
			const float Frames = static_cast<float>(FMath::Max(WobbleFrames, 1));
			UE_LOG(LogAedir, Display, TEXT("[Wobble] off the pose (mean / most cm): head %.1f / %.1f, chest %.1f / %.1f, left hand %.1f / %.1f, right hand %.1f / %.1f; the head turned back %d times in %d frames"),
				WobbleSum[0] / Frames, WobbleMost[0], WobbleSum[1] / Frames, WobbleMost[1], WobbleSum[2] / Frames, WobbleMost[2], WobbleSum[3] / Frames, WobbleMost[3], WobbleTurns, WobbleFrames);
			const FVector Mean = WobbleHeadSum / Frames;
			const FVector Spread = (WobbleHeadSquares / Frames - Mean * Mean).ComponentMax(FVector::ZeroVector);
			UE_LOG(LogAedir, Display, TEXT("[Wobble] the head on the capsule moved about by %.1f cm forward, %.1f sideways, %.1f up (standard deviation), and turned back %d times"),
				FMath::Sqrt(Spread.X), FMath::Sqrt(Spread.Y), FMath::Sqrt(Spread.Z), WobbleHeadTurns);
		}
	}), 0.001f, true);
}

void AAedirPlayerCharacter::BreakLimb(int32 Limb, int32 Near, int32 Level)
{
	AAedirCreature* Target = this;
	if (Near != 0)
	{
		Target = nullptr;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			if (*It != this && (!Target || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Target->GetActorLocation(), GetActorLocation())))
			{
				Target = *It;
			}
		}
	}
	const bool bBroken = Target && Target->Wounds && Limb >= 0 && Limb < 4 && Target->Wounds->BreakLimb(static_cast<EAedirLimb>(Limb), Level);
	if (bBroken)
	{
		// Heard as a bone broken in a fight is.
		UAedirSfxSubsystem::Play(this, EAedirSfx::Bone, Target->GetActorLocation(), 1.f);
	}
	UE_LOG(LogAedir, Display, TEXT("[Dev] Limb %d of %s %s"), Limb, *GetNameSafe(Target), bBroken ? TEXT("broken") : TEXT("not broken"));
}

void AAedirPlayerCharacter::ArmourFit(const FString& Label)
{
	USkeletalMeshComponent* Skin = GetMesh();
	USkeletalMesh* SkinAsset = Skin ? Skin->GetSkeletalMeshAsset() : nullptr;
	FSkeletalMeshRenderData* Render = SkinAsset ? SkinAsset->GetResourceForRendering() : nullptr;
	if (!Render || Render->LODRenderData.IsEmpty())
	{
		return;
	}
	const FVector Head = Skin->GetBoneLocation(TEXT("head"));
	const FQuat Frame = GetActorQuat();
	const auto InFrame = [&](const FVector& World) { return Frame.UnrotateVector(World - Head); };
	// The skin of the head: what lies above the bottom of the neck bone's child, near the head bone.
	TArray<FMatrix44f> RefToLocals;
	Skin->CacheRefToLocalMatrices(RefToLocals);
	TArray<FVector3f> Points;
	USkeletalMeshComponent::ComputeSkinnedPositions(Skin, Points, RefToLocals, Render->LODRenderData[0], Render->LODRenderData[0].SkinWeightVertexBuffer);
	FBox Skull(ForceInit);
	for (const FVector3f& Point : Points)
	{
		const FVector World = Skin->GetComponentTransform().TransformPosition(FVector(Point));
		const FVector Local = InFrame(World);
		if (Local.Size() < 30.0 && Local.Z > -3.0)
		{
			Skull += Local;
		}
	}
	UE_LOG(LogAedir, Display, TEXT("[ArmourFit] %s skull from the head bone: min %s max %s centre %s"), *Label, *Skull.Min.ToCompactString(), *Skull.Max.ToCompactString(), *Skull.GetCenter().ToCompactString());
	// The head bone's own axes in the body's frame, to know which way an offset on it goes.
	{
		const FQuat Bone = Skin->GetBoneQuaternion(TEXT("head"));
		UE_LOG(LogAedir, Display, TEXT("[ArmourFit] %s head bone axes: X %s Y %s Z %s"), *Label, *Frame.UnrotateVector(Bone.GetAxisX()).ToCompactString(),
			*Frame.UnrotateVector(Bone.GetAxisY()).ToCompactString(), *Frame.UnrotateVector(Bone.GetAxisZ()).ToCompactString());
	}
	// And the head's physical body, the shape the skull is given for blows.
	if (const FBodyInstance* HeadBody = Skin->GetBodyInstance(TEXT("head")))
	{
		const FBox Bounds = HeadBody->GetBodyBounds();
		FBox Shape(ForceInit);
		for (int32 Corner = 0; Corner < 8; ++Corner)
		{
			Shape += InFrame(FVector((Corner & 1) ? Bounds.Max.X : Bounds.Min.X, (Corner & 2) ? Bounds.Max.Y : Bounds.Min.Y, (Corner & 4) ? Bounds.Max.Z : Bounds.Min.Z));
		}
		UE_LOG(LogAedir, Display, TEXT("[ArmourFit] %s head body from the head bone: min %s max %s centre %s"), *Label, *Shape.Min.ToCompactString(), *Shape.Max.ToCompactString(), *Shape.GetCenter().ToCompactString());
	}
	for (TActorIterator<AAedirItemActor> It(GetWorld()); It; ++It)
	{
		if (It->Holder != this || !It->bWorn)
		{
			continue;
		}
		UE_LOG(LogAedir, Display, TEXT("[ArmourFit] %s %s hangs on %s's %s at %s, scale %s, the bone at %s"), *Label, *It->GetName(), *GetNameSafe(It->GetAttachParentActor()), *It->GetAttachParentSocketName().ToString(),
			*It->GetRootComponent()->GetRelativeLocation().ToCompactString(), *It->GetActorScale3D().ToCompactString(), *InFrame(Skin->GetBoneLocation(It->GetAttachParentSocketName())).ToCompactString());
		TArray<UStaticMeshComponent*> Parts;
		It->GetComponents(Parts);
		// Pieces worn apart hang from the body itself.
		for (USceneComponent* Attached : Skin->GetAttachChildren())
		{
			if (UStaticMeshComponent* Part = Cast<UStaticMeshComponent>(Attached))
			{
				if (Part->GetOwner() == *It)
				{
					Parts.AddUnique(Part);
				}
			}
		}
		for (const UStaticMeshComponent* Part : Parts)
		{
			if (!Part->IsVisible() || !Part->GetStaticMesh())
			{
				continue;
			}
			const FBox Box = Part->GetStaticMesh()->GetBoundingBox();
			FBox Placed(ForceInit);
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector At((Corner & 1) ? Box.Max.X : Box.Min.X, (Corner & 2) ? Box.Max.Y : Box.Min.Y, (Corner & 4) ? Box.Max.Z : Box.Min.Z);
				Placed += InFrame(Part->GetComponentTransform().TransformPosition(At));
			}
			UE_LOG(LogAedir, Display, TEXT("[ArmourFit] %s %s %s on %s: min %s max %s centre %s"), *Label, *It->GetName(), *Part->GetStaticMesh()->GetName(),
				*Part->GetAttachSocketName().ToString(), *Placed.Min.ToCompactString(), *Placed.Max.ToCompactString(), *Placed.GetCenter().ToCompactString());
		}
	}
}

void AAedirPlayerCharacter::FeetInfo(const FString& Label)
{
	AAedirCreature* Nearest = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
		{
			Nearest = *It;
		}
	}
	for (AAedirCreature* Body : { static_cast<AAedirCreature*>(this), Nearest })
	{
		const USkeletalMeshComponent* Skin = Body ? Body->GetMesh() : nullptr;
		if (!Skin)
		{
			continue;
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirFeetInfo), false, Body);
		const auto Above = [&](const TCHAR* Bone)
		{
			const FVector At = Skin->GetBoneLocation(FName(Bone));
			FHitResult Hit;
			return GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0.f, 0.f, 50.f), At - FVector(0.f, 0.f, 150.f), ECC_Visibility, Params) ? static_cast<float>(At.Z - Hit.ImpactPoint.Z) : -999.f;
		};
		const float CapsuleBottom = static_cast<float>(Body->GetActorLocation().Z - Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
		FHitResult Under;
		const bool bGround = GetWorld()->LineTraceSingleByChannel(Under, Body->GetActorLocation(), Body->GetActorLocation() - FVector(0.f, 0.f, 300.f), ECC_Visibility, Params);
		// The soles themselves: the lowest point of the skin under each ankle, as it is drawn now.
		float Sole[2] = { -999.f, -999.f };
		USkeletalMesh* SkinAsset = Skin->GetSkeletalMeshAsset();
		FSkeletalMeshRenderData* Render = SkinAsset ? SkinAsset->GetResourceForRendering() : nullptr;
		if (Render && !Render->LODRenderData.IsEmpty())
		{
			TArray<FMatrix44f> RefToLocals;
			const_cast<USkeletalMeshComponent*>(Skin)->CacheRefToLocalMatrices(RefToLocals);
			TArray<FVector3f> Points;
			USkeletalMeshComponent::ComputeSkinnedPositions(const_cast<USkeletalMeshComponent*>(Skin), Points, RefToLocals, Render->LODRenderData[0], Render->LODRenderData[0].SkinWeightVertexBuffer);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FVector Ankle = Skin->GetBoneLocation(Side == 0 ? TEXT("foot_l") : TEXT("foot_r"));
				double Lowest = TNumericLimits<double>::Max();
				FVector LowestAt = Ankle;
				for (const FVector3f& Point : Points)
				{
					const FVector World = Skin->GetComponentTransform().TransformPosition(FVector(Point));
					if (FVector::Dist2D(World, Ankle) < 20.0 && World.Z < Ankle.Z && World.Z < Lowest)
					{
						Lowest = World.Z;
						LowestAt = World;
					}
				}
				FHitResult Ground;
				if (Lowest < TNumericLimits<double>::Max() && GetWorld()->LineTraceSingleByChannel(Ground, LowestAt + FVector(0.f, 0.f, 50.f), LowestAt - FVector(0.f, 0.f, 150.f), ECC_Visibility, Params))
				{
					Sole[Side] = static_cast<float>(Lowest - Ground.ImpactPoint.Z);
				}
			}
		}
		UE_LOG(LogAedir, Display, TEXT("[FeetInfo] %s %s: the lowest point of the left sole %.1f, of the right %.1f above the ground under it"), *Label, *Body->GetName(), Sole[0], Sole[1]);
		// The heel and the ball of each sole apart: a foot standing flat has both on the ground.
		if (Render && !Render->LODRenderData.IsEmpty())
		{
			TArray<FMatrix44f> RefToLocals;
			const_cast<USkeletalMeshComponent*>(Skin)->CacheRefToLocalMatrices(RefToLocals);
			TArray<FVector3f> Points;
			USkeletalMeshComponent::ComputeSkinnedPositions(const_cast<USkeletalMeshComponent*>(Skin), Points, RefToLocals, Render->LODRenderData[0], Render->LODRenderData[0].SkinWeightVertexBuffer);
			float Part[2][2] = { { -999.f, -999.f }, { -999.f, -999.f } };
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const FVector Ankle = Skin->GetBoneLocation(Side == 0 ? TEXT("foot_l") : TEXT("foot_r"));
				const FVector Ball = Skin->GetBoneLocation(Side == 0 ? TEXT("ball_l") : TEXT("ball_r"));
				const FVector Along = (Ball - Ankle).GetSafeNormal2D();
				for (int32 Which = 0; Which < 2; ++Which)
				{
					double Lowest = TNumericLimits<double>::Max();
					FVector LowestAt = Ankle;
					for (const FVector3f& Point : Points)
					{
						const FVector World = Skin->GetComponentTransform().TransformPosition(FVector(Point));
						const double Ahead = FVector::DotProduct(World - Ankle, Along);
						const bool bIn = Which == 0 ? (Ahead < 2.0 && FVector::Dist2D(World, Ankle) < 9.0) : (FVector::Dist2D(World, Ball) < 6.0);
						if (bIn && World.Z < Ankle.Z && World.Z < Lowest)
						{
							Lowest = World.Z;
							LowestAt = World;
						}
					}
					FHitResult Ground;
					if (Lowest < TNumericLimits<double>::Max() && GetWorld()->LineTraceSingleByChannel(Ground, LowestAt + FVector(0.f, 0.f, 50.f), LowestAt - FVector(0.f, 0.f, 150.f), ECC_Visibility, Params))
					{
						Part[Side][Which] = static_cast<float>(Lowest - Ground.ImpactPoint.Z);
					}
				}
			}
			UE_LOG(LogAedir, Display, TEXT("[FeetInfo] %s %s: left heel %.1f ball %.1f, right heel %.1f ball %.1f above the ground"), *Label, *Body->GetName(), Part[0][0], Part[0][1], Part[1][0], Part[1][1]);
		}
		UE_LOG(LogAedir, Display, TEXT("[FeetInfo] %s %s: above the ground, left ankle %.1f ball %.1f toe %.1f, right ankle %.1f ball %.1f toe %.1f; capsule bottom %.1f above the ground under it"),
			*Label, *Body->GetName(), Above(TEXT("foot_l")), Above(TEXT("ball_l")), Above(TEXT("ball_l")), Above(TEXT("foot_r")), Above(TEXT("ball_r")), Above(TEXT("ball_r")),
			bGround ? CapsuleBottom - static_cast<float>(Under.ImpactPoint.Z) : -999.f);
	}
}

void AAedirPlayerCharacter::FaceNearest()
{
	AAedirCreature* Nearest = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
		{
			Nearest = *It;
		}
	}
	const FVector Hips = Nearest && Nearest->GetMesh() ? Nearest->GetMesh()->GetBoneLocation(TEXT("pelvis")) : FVector::ZeroVector;
	if (Nearest && GetController())
	{
		const float Yaw = static_cast<float>((Hips - GetActorLocation()).GetSafeNormal2D().Rotation().Yaw);
		GetController()->SetControlRotation(FRotator(0.f, Yaw, 0.f));
		SetActorRotation(FRotator(0.f, Yaw, 0.f));
		UE_LOG(LogAedir, Display, TEXT("[Dev] Facing %s's hips, %.0f cm off"), *Nearest->GetName(), FVector::Dist2D(Hips, GetActorLocation()));
	}
}

void AAedirPlayerCharacter::FistBlows(const FString& Bone, float Speed, int32 Count, float Interval)
{
	AAedirCreature* Nearest = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->GetMesh() && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
		{
			Nearest = *It;
		}
	}
	if (!Nearest || !Combat)
	{
		return;
	}
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	TSharedRef<int32> Done = MakeShared<int32>(0);
	const TWeakObjectPtr<AAedirCreature> Victim = Nearest;
	GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(this, [this, Handle, Done, Victim, Bone, Speed, Count]()
	{
		static const TCHAR* Round[] = { TEXT("spine_04"), TEXT("upperarm_l"), TEXT("thigh_r"), TEXT("spine_02"), TEXT("upperarm_r"), TEXT("thigh_l"), TEXT("lowerarm_l"), TEXT("calf_r"), TEXT("lowerarm_r"), TEXT("pelvis") };
		if (Victim.IsValid())
		{
			Combat->DevFistBlow(Victim.Get(), FName(Bone == TEXT("any") ? Round[*Done % UE_ARRAY_COUNT(Round)] : *Bone), Speed);
		}
		if (++*Done >= Count || !Victim.IsValid())
		{
			GetWorldTimerManager().ClearTimer(*Handle);
		}
	}), FMath::Max(Interval, 0.05f), true);
}

void AAedirPlayerCharacter::UseKind(const FString& ItemId)
{
	if (AAedirCatalogItem* Item = HasAuthority() ? AAedirCatalogItem::SpawnCatalogItem(GetWorld(), FName(*ItemId), GetActorTransform()) : nullptr)
	{
		Item->Use(this);
		if (IsValid(Item) && !Item->IsActorBeingDestroyed())
		{
			Item->Destroy();
		}
	}
}

void AAedirPlayerCharacter::BloodWatch(float Interval, float Seconds)
{
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	TSharedRef<float> Left = MakeShared<float>(Seconds);
	GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(this, [this, Handle, Left, Interval]()
	{
		const AAedirCreature* Nearest = nullptr;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			if (*It != this && It->GetMesh() && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
			{
				Nearest = *It;
			}
		}
		for (const AAedirCreature* Body : { static_cast<const AAedirCreature*>(this), Nearest })
		{
			const UAedirStatsComponent* Seen = Body ? Body->Stats.Get() : nullptr;
			if (Seen)
			{
				UE_LOG(LogAedir, Display, TEXT("[BloodWatch] %s health %.1f of %.0f, blood %.1f of %.1f (making %.1f), bleeding %.2f, senses %.0f, out %d, dying %d, dead %d, wounds %d"), *Body->GetName(), Seen->GetHealth(), Seen->GetMaxHealth(), Seen->GetBlood(), Seen->BloodCapacity, Seen->GetBloodMaking(),
					Body->Wounds ? Body->Wounds->GetTotalBleedRate() : 0.f, Seen->Consciousness, Seen->IsKnockedOut() ? 1 : 0, Seen->IsDying() ? 1 : 0, Seen->IsDead() ? 1 : 0, Body->Wounds ? Body->Wounds->GetWoundCount() : 0);
			}
		}
		*Left -= Interval;
		if (*Left <= 0.f)
		{
			GetWorldTimerManager().ClearTimer(*Handle);
		}
	}), FMath::Max(Interval, 0.05f), true);
}

void AAedirPlayerCharacter::LookPart(const FString& Bone, float StepToCm)
{
	const AAedirCreature* Nearest = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && It->GetMesh() && (!Nearest || FVector::DistSquared(It->GetMesh()->GetBoneLocation(TEXT("pelvis")), GetActorLocation()) < FVector::DistSquared(Nearest->GetMesh()->GetBoneLocation(TEXT("pelvis")), GetActorLocation())))
		{
			Nearest = *It;
		}
	}
	if (Nearest && GetController())
	{
		const FVector At = Nearest->GetMesh()->GetBoneLocation(FName(*Bone));
		if (StepToCm > 0.f)
		{
			const FVector Beside = At + (GetActorLocation() - At).GetSafeNormal2D() * StepToCm;
			// Stood on the ground there, not at the height it had: on a slope it was put in the air, or into the ground, and fell.
			float Z = static_cast<float>(GetActorLocation().Z);
			FHitResult Ground;
			FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(AedirLookPartGround), false, this);
			GroundParams.AddIgnoredActor(Nearest);
			if (GetWorld()->LineTraceSingleByChannel(Ground, FVector(Beside.X, Beside.Y, Z + 150.0), FVector(Beside.X, Beside.Y, Z - 250.0), ECC_Visibility, GroundParams))
			{
				Z = static_cast<float>(Ground.ImpactPoint.Z) + GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f;
			}
			// The body's physics goes along with it (as WarpTo does): moved alone, the capsule left the body behind and it fell.
			SetActorLocation(FVector(Beside.X, Beside.Y, Z), true, nullptr, ETeleportType::TeleportPhysics);
		}
		const FRotator Look = (At - GetPawnViewLocation()).Rotation();
		GetController()->SetControlRotation(Look);
		SetActorRotation(FRotator(0.f, Look.Yaw, 0.f));
		UE_LOG(LogAedir, Display, TEXT("[Dev] Looking at %s's %s, %.0f cm off, %.0f cm from the eyes"), *Nearest->GetName(), *Bone, FVector::Dist2D(At, GetActorLocation()), FVector::Dist(At, GetPawnViewLocation()));
	}
}

void AAedirPlayerCharacter::TapTake(int32 RightHand)
{
	HandleHandPressed(RightHand != 0 ? EAedirHand::Right : EAedirHand::Left);
	HandleHandReleased(RightHand != 0 ? EAedirHand::Right : EAedirHand::Left);
}

void AAedirPlayerCharacter::TwoHandInfo(const FString& Label)
{
	const AAedirItemActor* Item = Interaction ? Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
	USkeletalMeshComponent* Body = GetMesh();
	if (!Item || !Body)
	{
		return;
	}
	const FVector Axis = Item->GetActorForwardVector();
	const FVector Grip = Item->GetGripWorld();
	const auto Along = [&](const FVector& P) { return static_cast<float>(FVector::DotProduct(P - Grip, Axis)); };
	const auto Off = [&](const FVector& P) { const FVector D = P - Grip; return static_cast<float>((D - Axis * FVector::DotProduct(D, Axis)).Size()); };
	// The middle of each fist: between the wrist and the knuckles.
	const FVector R = (Body->GetBoneLocation(TEXT("hand_r")) + Body->GetBoneLocation(TEXT("middle_01_r"))) * 0.5;
	const FVector L = (Body->GetBoneLocation(TEXT("hand_l")) + Body->GetBoneLocation(TEXT("middle_01_l"))) * 0.5;
	UAedirProceduralAnimInstance* Anim = Cast<UAedirProceduralAnimInstance>(Body->GetAnimInstance());
	const FVector PoseL = Anim ? Anim->GetPoseArmWorld(0, 2).GetLocation() : FVector::ZeroVector;
	const FVector PoseR = Anim ? Anim->GetPoseArmWorld(1, 2).GetLocation() : FVector::ZeroVector;
	UE_LOG(LogAedir, Display, TEXT("[TwoHand] %s: right fist %.1f along the grip, %.1f off it; left fist %.1f along, %.1f off; the fists %.1f cm apart (%.1f along); left wrist %.1f cm from its pose, right %.1f; both hands %d, grip gap %.1f, pommel %.1f below the grip"),
		*Label, Along(R), Off(R), Along(L), Off(L), FVector::Dist(R, L), Along(R) - Along(L),
		FVector::Dist(Body->GetBoneLocation(TEXT("hand_l")), PoseL), FVector::Dist(Body->GetBoneLocation(TEXT("hand_r")), PoseR),
		FistArms && FistArms->IsTwoHand() ? 1 : 0, FistArms ? FistArms->GetGripGapCm(Item) : 0.f, Item->GetPommelBelowGripCm());
	// How the weapon lies against the body: its pitch, where its butt and head are (ahead, to the right, up from the soles),
	// and the own head's and hips' heights to measure them by.
	FVector Butt;
	FVector Head;
	if (UAedirFistArms::GetItemEnds(Item, Butt, Head))
	{
		const float Feet = static_cast<float>(GetActorLocation().Z) - (GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f);
		const FTransform Level(FRotator(0.f, GetActorRotation().Yaw, 0.f), GetActorLocation());
		const FVector ButtAt = Level.InverseTransformPositionNoScale(Butt);
		const FVector HeadAt = Level.InverseTransformPositionNoScale(Head);
		const FVector RearHip = Level.InverseTransformPositionNoScale(Body->GetBoneLocation(TEXT("thigh_l")));
		const FVector RightAt = Level.InverseTransformPositionNoScale(R);
		const FVector LeftAt = Level.InverseTransformPositionNoScale(L);
		// The same of the pose the arms are sent to: the haft as the posed right hand would hold it.
		const FTransform PoseHandR = Anim ? Anim->GetPoseArmWorld(1, 2) : FTransform::Identity;
		const FQuat InHand = Item->GetRootComponent() ? Item->GetRootComponent()->GetRelativeTransform().GetRotation() : FQuat::Identity;
		const FVector PosedAxis = (PoseHandR.GetRotation() * InHand).GetAxisX();
		const float PosedPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(PosedAxis.Z, -1.0, 1.0)));
		const FVector PosedR = Level.InverseTransformPositionNoScale(PoseR);
		const FVector PosedL = Level.InverseTransformPositionNoScale(PoseL);
		const FVector ShoulderR = Level.InverseTransformPositionNoScale(Body->GetBoneLocation(TEXT("upperarm_r")));
		const FVector ShoulderL = Level.InverseTransformPositionNoScale(Body->GetBoneLocation(TEXT("upperarm_l")));
		UE_LOG(LogAedir, Display, TEXT("[TwoHand] %s lies: haft pitch %.1f, yaw %.1f; butt %.0f ahead %.0f right %.0f up (left hip %.0f %.0f %.0f), head %.0f ahead %.0f right %.0f up; butt %.0f cm from the left fist; right fist %.0f %.0f %.0f, left %.0f %.0f %.0f; own head %.0f up, pole guard %.2f; as posed the haft pitch %.1f, right fist %.0f %.0f %.0f, left %.0f %.0f %.0f; shoulders right %.0f %.0f %.0f, left %.0f %.0f %.0f"),
			*Label, FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Item->GetActorForwardVector().Z, -1.0, 1.0))), FMath::RadiansToDegrees(FMath::Atan2((HeadAt - ButtAt).Y, (HeadAt - ButtAt).X)),
			ButtAt.X, ButtAt.Y, Butt.Z - Feet, RearHip.X, RearHip.Y, Body->GetBoneLocation(TEXT("thigh_l")).Z - Feet, HeadAt.X, HeadAt.Y, Head.Z - Feet, FVector::Dist(Butt, L),
			RightAt.X, RightAt.Y, R.Z - Feet, LeftAt.X, LeftAt.Y, L.Z - Feet, Body->GetBoneLocation(TEXT("head")).Z - Feet, FistArms ? FistArms->GetPoleGuard() : 0.f,
			PosedPitch, PosedR.X, PosedR.Y, PoseR.Z - Feet, PosedL.X, PosedL.Y, PoseL.Z - Feet,
			ShoulderR.X, ShoulderR.Y, ShoulderR.Z + GetActorLocation().Z - Feet, ShoulderL.X, ShoulderL.Y, ShoulderL.Z + GetActorLocation().Z - Feet);
		// The nearest living body's head and hips against this one, to see what the weapon's head reaches.
		const AAedirCreature* Foe = nullptr;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			const UAedirStatsComponent* FoeStats = It->FindComponentByClass<UAedirStatsComponent>();
			if (*It != this && It->GetMesh() && (!FoeStats || !FoeStats->IsDead()) && (!Foe || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Foe->GetActorLocation(), GetActorLocation())))
			{
				Foe = *It;
			}
		}
		if (Foe)
		{
			const FVector FoeHead = Level.InverseTransformPositionNoScale(Foe->GetMesh()->GetBoneLocation(TEXT("head")));
			const FVector FoeHips = Level.InverseTransformPositionNoScale(Foe->GetMesh()->GetBoneLocation(TEXT("pelvis")));
			UE_LOG(LogAedir, Display, TEXT("[TwoHand] %s foe %s: head %.0f ahead %.0f right %.0f up, hips %.0f %.0f %.0f, the weapon's head %.0f cm from its head bone; the weapon's length passes %.0f cm from its head bone, %.0f from its neck, %.0f from its chest"),
				*Label, *Foe->GetName(), FoeHead.X, FoeHead.Y, Foe->GetMesh()->GetBoneLocation(TEXT("head")).Z - Feet, FoeHips.X, FoeHips.Y, Foe->GetMesh()->GetBoneLocation(TEXT("pelvis")).Z - Feet,
				FVector::Dist(Head, Foe->GetMesh()->GetBoneLocation(TEXT("head"))), FMath::PointDistToSegment(Foe->GetMesh()->GetBoneLocation(TEXT("head")), Butt, Head),
				FMath::PointDistToSegment(Foe->GetMesh()->GetBoneLocation(TEXT("neck_01")), Butt, Head), FMath::PointDistToSegment(Foe->GetMesh()->GetBoneLocation(TEXT("spine_05")), Butt, Head));
		}
	}
}

void AAedirPlayerCharacter::NearestBody(float Seconds)
{
	AAedirCreature* Nearest = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
		{
			Nearest = *It;
		}
	}
	if (!Nearest || !Nearest->GetMesh())
	{
		return;
	}
	struct FWatch { FVector From; FVector Last; float Top = 0.f; float Elapsed = 0.f; };
	TSharedRef<FWatch> Watch = MakeShared<FWatch>();
	Watch->From = Watch->Last = Nearest->GetMesh()->GetBoneLocation(TEXT("pelvis"));
	TWeakObjectPtr<AAedirCreature> Weak = Nearest;
	const float Total = FMath::Clamp(Seconds, 0.2f, 20.f);
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Weak, Total, Handle]()
	{
		const float Step = 1.f / 60.f;
		if (!Weak.IsValid() || !Weak->GetMesh())
		{
			GetWorldTimerManager().ClearTimer(*Handle);
			return;
		}
		const FVector Now = Weak->GetMesh()->GetBoneLocation(TEXT("pelvis"));
		Watch->Top = FMath::Max(Watch->Top, static_cast<float>(FVector::Dist(Now, Watch->Last)) / Step);
		Watch->Last = Now;
		Watch->Elapsed += Step;
		if (Watch->Elapsed >= Total)
		{
			UE_LOG(LogAedir, Display, TEXT("[NearestBody] %s's hips went %.0f cm (%.0f up), at most %.0f cm/s"), *Weak->GetName(), FVector::Dist2D(Now, Watch->From), Now.Z - Watch->From.Z, Watch->Top);
			GetWorldTimerManager().ClearTimer(*Handle);
		}
	}), 1.f / 60.f, true);
}

void AAedirPlayerCharacter::WorldJitter(const FString& Args)
{
	TArray<FString> Tokens;
	Args.ParseIntoArrayWS(Tokens);
	const float Seconds = Tokens.IsValidIndex(0) ? FMath::Clamp(FCString::Atof(*Tokens[0]), 0.2f, 30.f) : 2.f;
	const FString Label = Tokens.IsValidIndex(1) ? Tokens[1] : FString(TEXT("jitter"));
	TArray<FName> Bones;
	for (int32 Index = 2; Index < Tokens.Num(); ++Index)
	{
		Bones.Add(FName(*Tokens[Index]));
	}
	AAedirCreature* Nearest = nullptr;
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (*It != this && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())))
		{
			Nearest = *It;
		}
	}
	struct FTrack
	{
		TWeakObjectPtr<AAedirCreature> Body;
		FName Bone;
		FVector Prev = FVector::ZeroVector;
		FVector PrevSpeed = FVector::ZeroVector;
		int32 Seen = 0;
		double SumAccSq = 0.0;
		int32 Turns = 0;
		int32 StillFrames = 0;
		FQuat PrevTurn = FQuat::Identity;
		FVector PrevSpin = FVector::ZeroVector;
		double SumSpinAccSq = 0.0;
		int32 SpinFlips = 0;
	};
	TSharedRef<TArray<FTrack>> Tracks = MakeShared<TArray<FTrack>>();
	for (AAedirCreature* Body : { static_cast<AAedirCreature*>(this), Nearest })
	{
		for (const FName& Bone : Body ? Bones : TArray<FName>())
		{
			FTrack Track;
			Track.Body = Body;
			Track.Bone = Bone;
			Tracks->Add(Track);
		}
	}
	TSharedRef<float> Left = MakeShared<float>(Seconds);
	TSharedRef<uint64> LastFrame = MakeShared<uint64>(0);
	TSharedRef<FTimerHandle> Handle = MakeShared<FTimerHandle>();
	GetWorldTimerManager().SetTimer(*Handle, FTimerDelegate::CreateWeakLambda(this, [this, Tracks, Left, LastFrame, Handle, Label]()
	{
		if (*LastFrame == GFrameCounter)
		{
			return;
		}
		*LastFrame = GFrameCounter;
		const float Dt = GetWorld()->GetDeltaSeconds();
		*Left -= Dt;
		for (FTrack& Track : *Tracks)
		{
			const USkeletalMeshComponent* Skin = Track.Body.IsValid() ? Track.Body->GetMesh() : nullptr;
			if (!Skin || Dt <= KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const FVector Now = Skin->GetBoneLocation(Track.Bone);
			const FQuat Turn = Skin->GetBoneQuaternion(Track.Bone);
			if (Track.Seen > 0)
			{
				// And how it turns: its spin, and how fast that changes and turns round.
				FVector Axis;
				float Angle = 0.f;
				(Turn * Track.PrevTurn.Inverse()).GetNormalized().ToAxisAndAngle(Axis, Angle);
				Angle = Angle > UE_PI ? Angle - UE_TWO_PI : Angle;
				const FVector Spin = Axis * FMath::RadiansToDegrees(Angle) / Dt;
				if (Track.Seen > 1)
				{
					Track.SumSpinAccSq += ((Spin - Track.PrevSpin) / Dt).SizeSquared();
					Track.SpinFlips += FVector::DotProduct(Spin, Track.PrevSpin) < 0.0 && Spin.Size() > 2.0 ? 1 : 0;
				}
				Track.PrevSpin = Spin;
				const FVector Speed = (Now - Track.Prev) / Dt;
				if (Track.Seen > 1)
				{
					Track.SumAccSq += ((Speed - Track.PrevSpeed) / Dt).SizeSquared();
					// All but still, turning back on itself: shaking where it should hold.
					if (Speed.Size() < 15.0 && Track.PrevSpeed.Size() < 15.0)
					{
						++Track.StillFrames;
						if (FVector::DotProduct(Speed, Track.PrevSpeed) < 0.0 && Speed.Size() > 1.0)
						{
							++Track.Turns;
						}
					}
				}
				Track.PrevSpeed = Speed;
			}
			Track.Prev = Now;
			Track.PrevTurn = Turn;
			++Track.Seen;
		}
		if (*Left <= 0.f)
		{
			for (const FTrack& Track : *Tracks)
			{
				UE_LOG(LogAedir, Display, TEXT("[WorldJitter] %s %s %s: shake %.0f cm/s2, turned back %d of %d still frames; turning shake %.0f deg/s2, its spin turned round %d of %d frames"), *Label, *GetNameSafe(Track.Body.Get()), *Track.Bone.ToString(),
					Track.Seen > 2 ? FMath::Sqrt(Track.SumAccSq / (Track.Seen - 2)) : 0.0, Track.Turns, Track.StillFrames, Track.Seen > 2 ? FMath::Sqrt(Track.SumSpinAccSq / (Track.Seen - 2)) : 0.0, Track.SpinFlips, FMath::Max(Track.Seen - 2, 0));
			}
			// Last: clearing the timer lets go of this very lambda and all it holds.
			const TSharedRef<FTimerHandle> Done = Handle;
			GetWorldTimerManager().ClearTimer(*Done);
			return;
		}
	}), 0.001f, true);
}

void AAedirPlayerCharacter::LyingInfo(const FString& Label)
{
	if (Balance)
	{
		UE_LOG(LogAedir, Display, TEXT("[LyingInfo] %s own trunk bent by blows %s, head %s"), *Label, *Balance->GetHitSway().ToCompactString(), *Balance->GetHeadSway().ToCompactString());
	}
	// Every loose thing within three metres: how far its lowest point is above the ground under it (below zero, sunk in).
	for (TActorIterator<AAedirItemActor> It(GetWorld()); It; ++It)
	{
		const AAedirItemActor* Item = *It;
		if (Item->IsHeld() || FVector::Dist(Item->GetActorLocation(), GetActorLocation()) > 300.0)
		{
			continue;
		}
		const FBox Box = Item->GetComponentsBoundingBox(true);
		FCollisionQueryParams ItemParams(SCENE_QUERY_STAT(AedirLyingItem), false, Item);
		FHitResult Ground;
		const FVector Middle = Box.GetCenter();
		const bool bGround = GetWorld()->LineTraceSingleByChannel(Ground, Middle + FVector(0.f, 0.f, 50.f), Middle - FVector(0.f, 0.f, 300.f), ECC_WorldStatic, ItemParams);
		UE_LOG(LogAedir, Display, TEXT("[LyingInfo] %s item %s lowest %.1f cm above the ground, %.1f cm thick, awake %d, rest box %s welded %d solid %d"), *Label, *Item->ItemName.ToString(),
			bGround ? Box.Min.Z - Ground.ImpactPoint.Z : -999.0, Box.GetSize().Z, Item->GetRootComponent() && Cast<UPrimitiveComponent>(Item->GetRootComponent()) && Cast<UPrimitiveComponent>(Item->GetRootComponent())->RigidBodyIsAwake() ? 1 : 0,
			Item->RestBox ? *Item->RestBox->GetScaledBoxExtent().ToCompactString() : TEXT("none"), Item->RestBox && Item->RestBox->IsWelded() ? 1 : 0, Item->RestBox ? static_cast<int32>(Item->RestBox->GetCollisionEnabled()) : -1);
	}
	// Every other body within ten metres.
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		const AAedirCreature* Other = *It;
		// The own body too, when the label asks for it ("self" in it).
		const USkeletalMeshComponent* Skin = Other != this || Label.Contains(TEXT("self")) ? Other->GetMesh() : nullptr;
		if (!Skin || FVector::Dist(Other->GetActorLocation(), GetActorLocation()) > 1000.0)
		{
			continue;
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirLyingInfo), false, Other);
		FString Line;
		float Highest = 0.f;
		for (const TCHAR* Bone : { TEXT("hand_l"), TEXT("hand_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r"), TEXT("head"), TEXT("calf_l"), TEXT("calf_r") })
		{
			const FVector At = Skin->GetBoneLocation(FName(Bone));
			FHitResult Hit;
			const float Height = GetWorld()->LineTraceSingleByChannel(Hit, At + FVector(0.f, 0.f, 100.f), At - FVector(0.f, 0.f, 200.f), ECC_Visibility, Params) ? static_cast<float>(At.Z - Hit.ImpactPoint.Z) : -1.f;
			Highest = FMath::Max(Highest, Height);
			Line += FString::Printf(TEXT(" %s %.0f"), Bone, Height);
		}
		// What may hold it up: bodies asleep, the fastest part, the joints' own drives and the bodies' damping.
		int32 Asleep = 0;
		int32 Simulating = 0;
		float Fastest = 0.f;
		float AngularDamping = 0.f;
		for (const FBodyInstance* Body : Skin->Bodies)
		{
			if (Body && Body->IsInstanceSimulatingPhysics())
			{
				++Simulating;
				Asleep += Body->IsInstanceAwake() ? 0 : 1;
				Fastest = FMath::Max(Fastest, static_cast<float>(Body->GetUnrealWorldVelocity().Size()));
				AngularDamping = FMath::Max(AngularDamping, Body->AngularDamping);
			}
		}
		float Drive = 0.f;
		for (const FConstraintInstance* Joint : Skin->Constraints)
		{
			const FAngularDriveConstraint& Angular = Joint->ProfileInstance.AngularDrive;
			Drive = FMath::Max(Drive, FMath::Max(Angular.SlerpDrive.Stiffness * (Angular.SlerpDrive.bEnablePositionDrive ? 1.f : 0.f),
				FMath::Max(Angular.SwingDrive.Stiffness * (Angular.SwingDrive.bEnablePositionDrive ? 1.f : 0.f), Angular.TwistDrive.Stiffness * (Angular.TwistDrive.bEnablePositionDrive ? 1.f : 0.f))));
			if (Label.StartsWith(TEXT("joints")))
			{
				UE_LOG(LogAedir, Display, TEXT("[LyingInfo] joint %s: mode %d, slerp %d/%d %.0f/%.0f, swing %d/%d %.0f/%.0f, twist %d/%d %.0f/%.0f, accel %d"), *Joint->ConstraintBone1.ToString(), static_cast<int32>(Angular.AngularDriveMode.GetValue()),
					Angular.SlerpDrive.bEnablePositionDrive, Angular.SlerpDrive.bEnableVelocityDrive, Angular.SlerpDrive.Stiffness, Angular.SlerpDrive.Damping,
					Angular.SwingDrive.bEnablePositionDrive, Angular.SwingDrive.bEnableVelocityDrive, Angular.SwingDrive.Stiffness, Angular.SwingDrive.Damping,
					Angular.TwistDrive.bEnablePositionDrive, Angular.TwistDrive.bEnableVelocityDrive, Angular.TwistDrive.Stiffness, Angular.TwistDrive.Damping, Angular.bAccelerationMode ? 1 : 0);
			}
		}
		UE_LOG(LogAedir, Display, TEXT("[LyingInfo] %s %s (%s, %.0f cm away) above the ground:%s; the highest %.0f cm; %d of %d bodies asleep, fastest %.0f cm/s, joint drive %.0f, angular damping %.2f, trunk bent by blows %s"), *Label, *Other->GetName(), Other->Stats && Other->Stats->IsDead() ? TEXT("dead") : TEXT("alive"),
			FVector::Dist(Other->GetActorLocation(), GetActorLocation()), *Line, Highest, Asleep, Simulating, Fastest, Drive, AngularDamping, Other->Balance ? *Other->Balance->GetHitSway().ToCompactString() : TEXT("-"));
	}
}

void AAedirPlayerCharacter::FootprintInfo()
{
	if (const UAedirFootprintSubsystem* Footprints = GetWorld()->GetSubsystem<UAedirFootprintSubsystem>())
	{
		UE_LOG(LogAedir, Display, TEXT("[Footprints] %d in the world, the oldest at %.3f of its strength"), Footprints->GetCount(), Footprints->GetOldestShare());
	}
}

void AAedirPlayerCharacter::ServerSetNoclip_Implementation(bool bOn)
{
	SetNoclip(bOn);
}

void AAedirPlayerCharacter::SetNoclip(bool bOn)
{
	bNoclip = bOn;
	SetActorEnableCollision(!bOn);
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->MaxFlySpeed = NoclipSpeed;
		Move->BrakingDecelerationFlying = NoclipSpeed * 4.f;
		Move->SetMovementMode(bOn ? MOVE_Flying : MOVE_Falling);
	}
}

void AAedirPlayerCharacter::FistPose(const FString& Args)
{
	TArray<FString> T;
	Args.ParseIntoArrayWS(T);
	if (FistArms)
	{
		if (T.Num() >= 3)
		{
			FistArms->DevSetPose(FVector2D(FCString::Atof(*T[0]), FCString::Atof(*T[1])), FCString::Atof(*T[2]), true);
		}
		else
		{
			FistArms->DevSetPose(FistArms->GetAim(), FistArms->GetPunch(), false);
		}
	}
}

void AAedirPlayerCharacter::FistInfo(const FString& Label)
{
	if (FistArms)
	{
		FVector Fist[2], Elbow[2];
		float Alpha[2];
		FistArms->GetArm(EAedirHand::Left, Fist[0], Elbow[0], Alpha[0]);
		FistArms->GetArm(EAedirHand::Right, Fist[1], Elbow[1], Alpha[1]);
		const FTransform& Body = GetActorTransform();
		FVector2D PeakAim;
		const float Peak = FistArms->TakePeakPunch(PeakAim);
		const float StraightLeft = FistArms->TakePeakStraight(EAedirHand::Left);
		const float StraightRight = FistArms->TakePeakStraight(EAedirHand::Right);
		const float AheadLeft = FistArms->TakePeakAhead(EAedirHand::Left);
		const float AheadRight = FistArms->TakePeakAhead(EAedirHand::Right);
		UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s straightest since last: left %.3f right %.3f; furthest ahead of the chest: left %.0f cm right %.0f cm"), *Label, StraightLeft, StraightRight, AheadLeft, AheadRight);
		UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s aim %.2f %.2f punch %.2f peak %.2f at %.2f one turn %.2f | L %.2f fist %s | R %.2f fist %s"), *Label, FistArms->GetAim().X, FistArms->GetAim().Y, FistArms->GetPunch(), Peak, PeakAim.X, FistArms->GetOneTurn(),
			Alpha[0], *Body.InverseTransformPositionNoScale(Fist[0]).ToCompactString(), Alpha[1], *Body.InverseTransformPositionNoScale(Fist[1]).ToCompactString());
		UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s wrist up L %.1f R %.1f, turn L %.1f R %.1f, two hands %.2f (%d), held L %d R %d"), *Label, FistArms->GetBladeWristUp(EAedirHand::Left), FistArms->GetBladeWristUp(EAedirHand::Right),
			FistArms->GetFistTurn(EAedirHand::Left), FistArms->GetFistTurn(EAedirHand::Right), FistArms->GetGripAlpha(), FistArms->IsTwoHand() ? 1 : 0, FistArms->IsHeld(EAedirHand::Left) ? 1 : 0, FistArms->IsHeld(EAedirHand::Right) ? 1 : 0);
		if (const USkeletalMeshComponent* HandBody = GetMesh())
		{
			// How each hand and forearm is turned in the body's frame, to see one going round from one moment to the next.
			const FQuat Frame = GetActorQuat();
			const auto Turned = [&](const TCHAR* Bone) { return (Frame.Inverse() * HandBody->GetBoneQuaternion(FName(Bone))).Rotator().ToCompactString(); };
			// And how far each turned since the last call, as one angle (degrees), which Euler angles do not show.
			static FQuat LastTurn[3] = { FQuat::Identity, FQuat::Identity, FQuat::Identity };
			const TCHAR* Watched[3] = { TEXT("hand_l"), TEXT("lowerarm_l"), TEXT("hand_r") };
			float Moved[3];
			for (int32 Index = 0; Index < 3; ++Index)
			{
				const FQuat Now = Frame.Inverse() * HandBody->GetBoneQuaternion(FName(Watched[Index]));
				Moved[Index] = FMath::RadiansToDegrees(static_cast<float>(Now.AngularDistance(LastTurn[Index])));
				LastTurn[Index] = Now;
			}
			const AAedirItemActor* Blade = Interaction ? Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
			const FVector Point = Blade ? GetActorTransform().InverseTransformVectorNoScale(Blade->GetActorForwardVector()) : FVector::ZeroVector;
			// How far each wrist is bent and turned off how the hand sits on the forearm at rest (degrees).
			const auto WristOff = [&](const TCHAR* Forearm, const TCHAR* HandBone)
			{
				const FReferenceSkeleton& Ref = HandBody->GetSkeletalMeshAsset()->GetRefSkeleton();
				const int32 F = Ref.FindBoneIndex(FName(Forearm));
				const int32 H = Ref.FindBoneIndex(FName(HandBone));
				if (F == INDEX_NONE || H == INDEX_NONE)
				{
					return 0.f;
				}
				const FQuat Rest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, F).GetRotation().Inverse() * FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, H).GetRotation();
				const FQuat Now = HandBody->GetBoneQuaternion(FName(Forearm)).Inverse() * HandBody->GetBoneQuaternion(FName(HandBone));
				return FMath::RadiansToDegrees(static_cast<float>(Now.AngularDistance(Rest)));
			};
			UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s bones turned hand_l %.0f lowerarm_l %.0f hand_r %.0f since last; blade points %.2f %.2f %.2f; wrists off rest L %.0f R %.0f; hand_l %s"), *Label, Moved[0], Moved[1], Moved[2],
				Point.X, Point.Y, Point.Z, WristOff(TEXT("lowerarm_l"), TEXT("hand_l")), WristOff(TEXT("lowerarm_r"), TEXT("hand_r")), *Turned(TEXT("hand_l")));
		}
		if (const USkeletalMeshComponent* ArmBody = GetMesh())
		{
			// The left arm against the body: how high the elbow and the wrist are over the shoulder, how far out at its side.
			const FTransform Frame = GetActorTransform();
			const FVector Shoulder = Frame.InverseTransformPositionNoScale(ArmBody->GetBoneLocation(TEXT("upperarm_l")));
			const FVector ElbowAt = Frame.InverseTransformPositionNoScale(ArmBody->GetBoneLocation(TEXT("lowerarm_l")));
			const FVector WristAt = Frame.InverseTransformPositionNoScale(ArmBody->GetBoneLocation(TEXT("hand_l")));
			UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s left elbow %.0f cm over the shoulder, %.0f out, %.0f ahead; left wrist %.0f over it"), *Label,
				ElbowAt.Z - Shoulder.Z, Shoulder.Y - ElbowAt.Y, ElbowAt.X - Shoulder.X, WristAt.Z - Shoulder.Z);
				// Each elbow against the trunk (the line from the pelvis to the top of the spine): how far it stands from it, and how
				// far it stands out from the straight line between its shoulder and its wrist, away from the trunk (negative: in
				// towards the body, the way no arm bends).
				{
					const FVector Low = ArmBody->GetBoneLocation(TEXT("pelvis"));
					const FVector High = ArmBody->GetBoneLocation(TEXT("spine_05"));
					float FromTrunk[2] = { 0.f, 0.f };
					float Out[2] = { 0.f, 0.f };
					for (int32 Arm = 0; Arm < 2; ++Arm)
					{
						const FVector ShoulderBone = ArmBody->GetBoneLocation(Arm == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"));
						const FVector ElbowBone = ArmBody->GetBoneLocation(Arm == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
						const FVector WristBone = ArmBody->GetBoneLocation(Arm == 0 ? TEXT("hand_l") : TEXT("hand_r"));
						FromTrunk[Arm] = static_cast<float>(FVector::Dist(ElbowBone, FMath::ClosestPointOnSegment(ElbowBone, Low, High)));
						const FVector OnLine = FMath::ClosestPointOnSegment(ElbowBone, ShoulderBone, WristBone);
						FVector Away = OnLine - FMath::ClosestPointOnSegment(OnLine, Low, High);
						Away.Z = 0.0;
						Out[Arm] = static_cast<float>(FVector::DotProduct(ElbowBone - OnLine, Away.GetSafeNormal()));
					}
					UE_LOG(LogAedir, Display, TEXT("[ArmCheck] %s left elbow %.1f cm from the trunk, %.1f out; right elbow %.1f cm from the trunk, %.1f out; two hands %d"), *Label,
						FromTrunk[0], Out[0], FromTrunk[1], Out[1], FistArms && FistArms->IsTwoHand() ? 1 : 0);
				}
			// The right arm and its blade: the elbow's distance from the trunk's line (pelvis to the top of the spine), the
			// point against the right shoulder, and how the blade is pointed (up, and round from ahead, degrees).
			const FVector TrunkLow = ArmBody->GetBoneLocation(TEXT("pelvis"));
			const FVector TrunkHigh = ArmBody->GetBoneLocation(TEXT("spine_05"));
			const FVector RightElbow = ArmBody->GetBoneLocation(TEXT("lowerarm_r"));
			const FVector OnTrunk = FMath::ClosestPointOnSegment(RightElbow, TrunkLow, TrunkHigh);
			const FVector RightShoulder = Frame.InverseTransformPositionNoScale(ArmBody->GetBoneLocation(TEXT("upperarm_r")));
			if (const AAedirItemActor* Held = Interaction ? Interaction->GetHeldItem(EAedirHand::Right) : nullptr)
			{
				const FVector Tip = Frame.InverseTransformPositionNoScale(Held->GetGripWorld() + Held->GetActorForwardVector() * Held->GetWeaponLength());
				const FRotator Pointed = Frame.InverseTransformVectorNoScale(Held->GetActorForwardVector()).Rotation();
				UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s right elbow %.1f cm from the trunk's line, %.1f out from its middle; blade point %.1f cm behind the right shoulder, %.1f over it, %.1f to its left; blade %.0f up, %.0f round"), *Label,
					FVector::Dist(RightElbow, OnTrunk), Frame.InverseTransformPositionNoScale(RightElbow).Y - Frame.InverseTransformPositionNoScale(OnTrunk).Y, RightShoulder.X - Tip.X, Tip.Z - RightShoulder.Z, RightShoulder.Y - Tip.Y, Pointed.Pitch, Pointed.Yaw);
				// Against the head's middle: how far to its side (right positive) and over it the hands and the blade's middle are.
				const FVector Head = Frame.InverseTransformPositionNoScale(ArmBody->GetBoneLocation(TEXT("head")));
				const FVector HandR = Frame.InverseTransformPositionNoScale(ArmBody->GetBoneLocation(TEXT("hand_r")));
				const FVector HandL = Frame.InverseTransformPositionNoScale(ArmBody->GetBoneLocation(TEXT("hand_l")));
				const FVector Middle = Frame.InverseTransformPositionNoScale(Held->GetGripWorld() + Held->GetActorForwardVector() * (Held->GetWeaponLength() * 0.5f));
				UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s against the head: right hand %.1f to the side %.1f over %.1f ahead, left hand %.1f %.1f %.1f, blade middle %.1f %.1f %.1f, point %.1f %.1f %.1f"), *Label,
					HandR.Y - Head.Y, HandR.Z - Head.Z, HandR.X - Head.X, HandL.Y - Head.Y, HandL.Z - Head.Z, HandL.X - Head.X, Middle.Y - Head.Y, Middle.Z - Head.Z, Middle.X - Head.X, Tip.Y - Head.Y, Tip.Z - Head.Z, Tip.X - Head.X);
			}
		}
		// How low the knuckles come: their height above the ground under them.
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirFistInfo), false, this);
			const auto Above = [&](const TCHAR* Bone)
			{
				const FVector At = GetMesh()->GetBoneLocation(FName(Bone));
				FHitResult Hit;
				return GetWorld()->LineTraceSingleByChannel(Hit, At, At - FVector(0.f, 0.f, 300.f), ECC_Visibility, Params) ? static_cast<float>(At.Z - Hit.ImpactPoint.Z) : -1.f;
			};
			const FVector Trunk = GetActorTransform().InverseTransformVectorNoScale(GetMesh()->GetBoneLocation(TEXT("neck_01")) - GetMesh()->GetBoneLocation(TEXT("pelvis"))).GetSafeNormal();
			UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s knuckles above the ground: left %.0f cm, right %.0f cm; the trunk leans %.0f deg forward, the hips %.0f cm above the ground"), *Label, Above(TEXT("middle_01_l")), Above(TEXT("middle_01_r")),
				FMath::RadiansToDegrees(FMath::Atan2(Trunk.X, Trunk.Z)), Above(TEXT("pelvis")));
		}
		// Which way the blade in the right hand points, and the hand's knuckle row (little finger to first) and thumb, in the
		// body's frame (forward, right, up).
		if (const AAedirItemActor* Blade = Interaction ? Interaction->GetHeldItem(EAedirHand::Right) : nullptr)
		{
			const auto Way = [&](const FVector& V) { return Body.InverseTransformVectorNoScale(V.GetSafeNormal()).ToCompactString(); };
			const FVector Row = GetMesh()->GetBoneLocation(TEXT("index_01_r")) - GetMesh()->GetBoneLocation(TEXT("pinky_01_r"));
			const FVector Thumb = GetMesh()->GetBoneLocation(TEXT("thumb_02_r")) - GetMesh()->GetBoneLocation(TEXT("hand_r"));
			const FVector Forearm = GetMesh()->GetBoneLocation(TEXT("hand_r")) - GetMesh()->GetBoneLocation(TEXT("lowerarm_r"));
			const FVector UpperArm = GetMesh()->GetBoneLocation(TEXT("lowerarm_r")) - GetMesh()->GetBoneLocation(TEXT("upperarm_r"));
			const float ElbowDegrees = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(UpperArm.GetSafeNormal().Z), -1.f, 1.f)));
			const float ElbowBend = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(UpperArm.GetSafeNormal(), Forearm.GetSafeNormal())), -1.f, 1.f)));
			const FVector HandAboveHead = GetActorTransform().InverseTransformVectorNoScale(GetMesh()->GetBoneLocation(TEXT("hand_r")) - GetMesh()->GetBoneLocation(TEXT("head")));
			// How far the lowest point of the blade is above the soles, to see whether it reaches the ground.
			const float Feet = static_cast<float>(GetActorLocation().Z) - GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
			const float LowestAboveFeet = static_cast<float>(Blade->GetComponentsBoundingBox(true).Min.Z) - Feet;
			UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s blade %s row %s thumb %s forearm %s upper arm %.0f deg over level, elbow bent %.0f deg, hand from head %s, blade low point %.0f cm above the soles, wrist up %.0f aim %.2f, blade to forearm %.0f deg"), *Label, *Way(Blade->GetActorForwardVector()), *Way(Row), *Way(Thumb), *Way(Forearm), ElbowDegrees, ElbowBend, *HandAboveHead.ToCompactString(), LowestAboveFeet, FistArms->GetBladeWristUp(EAedirHand::Right), FistArms->GetBladeAim(EAedirHand::Right), FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Blade->GetActorForwardVector().GetSafeNormal(), Forearm.GetSafeNormal())), -1.f, 1.f))));
			// Where the hollow of each palm is: how far off the blade's line, and how far along it from the item's root (the
			// handle runs from the grip point on up towards the point, the pommel lies below it).
			const FVector Root = Blade->GetActorLocation();
			const FVector Along = Blade->GetActorForwardVector().GetSafeNormal();
			const auto Hollow = [&](const TCHAR* Suffix)
			{
				const auto At = [&](const TCHAR* Bone) { return GetMesh()->GetBoneLocation(FName(*FString::Printf(TEXT("%s%s"), Bone, Suffix))); };
				const FVector Hand = At(TEXT("hand"));
				FVector Normal = FVector::CrossProduct(At(TEXT("index_01")) - At(TEXT("pinky_01")), At(TEXT("middle_01")) - Hand).GetSafeNormal();
				if (FVector::DotProduct(Normal, At(TEXT("thumb_01")) - Hand) < 0.0)
				{
					Normal = -Normal;
				}
				const FVector Palm = Hand + (At(TEXT("middle_01")) - Hand) * AAedirItemActor::HandGripPalmShare + Normal * AAedirItemActor::HandGripPalmDepthCm;
				const FVector From = Palm - Root;
				// And whether the first finger is towards the point (1) or the pommel (-1), the palm's normal, and how far the wrist
				// is bent off the line of the forearm.
				const float WristBend = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct((At(TEXT("middle_01")) - Hand).GetSafeNormal(), (Hand - At(TEXT("lowerarm"))).GetSafeNormal())), -1.f, 1.f)));
				return FString::Printf(TEXT("off %.1f along %.1f first finger to point %.2f palm %s wrist bent %.0f deg"), FVector::VectorPlaneProject(From, Along).Size(), FVector::DotProduct(From, Along),
					FVector::DotProduct((At(TEXT("index_01")) - At(TEXT("pinky_01"))).GetSafeNormal(), Along), *Body.InverseTransformVectorNoScale(Normal).ToCompactString(), WristBend);
			};
			UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s palms: right %s, left %s | grip at %.1f span %.1f, both hands %d"), *Label, *Hollow(TEXT("_r")), *Hollow(TEXT("_l")), Blade->GripLocalCm + Blade->HeldGripShiftCm, Blade->GripSpanCm, FistArms->IsTwoHand() ? 1 : 0);
			// How near the blade comes to the head: the head bone's distance from the blade's line, from the grip to the point.
			{
				const FBox Box = Blade->GetComponentsBoundingBox(true);
				double Reach = 0.0;
				for (int32 Corner = 0; Corner < 8; ++Corner)
				{
					const FVector At((Corner & 1) ? Box.Max.X : Box.Min.X, (Corner & 2) ? Box.Max.Y : Box.Min.Y, (Corner & 4) ? Box.Max.Z : Box.Min.Z);
					Reach = FMath::Max(Reach, FVector::DotProduct(At - Root, Along));
				}
				const FVector Head = GetMesh()->GetBoneLocation(TEXT("head"));
				// The skull itself: the middle of the head's body, well above the bone at the top of the neck.
				const FBodyInstance* Skull = GetMesh()->GetBodyInstance(TEXT("head"));
				const FVector SkullMiddle = Skull ? Skull->GetBodyBounds().GetCenter() : Head;
				UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s blade from the head %.0f cm, from the skull %.0f cm, its point %s"), *Label, FMath::PointDistToSegment(Head, Root, Root + Along * Reach),
					FMath::PointDistToSegment(SkullMiddle, Root, Root + Along * Reach), *Body.InverseTransformPositionNoScale(Root + Along * Reach).ToCompactString());
			}
			// Where the elbows are in the body's frame (forward, right, up from the middle of the capsule).
			const FVector LeftUpper = GetMesh()->GetBoneLocation(TEXT("lowerarm_l")) - GetMesh()->GetBoneLocation(TEXT("upperarm_l"));
			const FVector LeftFore = GetMesh()->GetBoneLocation(TEXT("hand_l")) - GetMesh()->GetBoneLocation(TEXT("lowerarm_l"));
			UE_LOG(LogAedir, Display, TEXT("[FistInfo] %s elbows: left %s right %s, the left bent %.0f deg"), *Label, *Body.InverseTransformPositionNoScale(GetMesh()->GetBoneLocation(TEXT("lowerarm_l"))).ToCompactString(), *Body.InverseTransformPositionNoScale(GetMesh()->GetBoneLocation(TEXT("lowerarm_r"))).ToCompactString(),
				FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(LeftUpper.GetSafeNormal(), LeftFore.GetSafeNormal())), -1.f, 1.f))));
		}
	}
}

void AAedirPlayerCharacter::StanceCell(int32 Row, int32 Col, float Forward, float Right, float Up, float Pitch, float Yaw)
{
	UAedirCombatComponent::DevSetStanceCell(Row, Col, FVector(Forward, Right, Up), Pitch, Yaw);
}

void AAedirPlayerCharacter::PoseLog(float Seconds)
{
	GetWorldTimerManager().ClearTimer(PoseLogTimer);
	if (Seconds > 0.f)
	{
		GetWorldTimerManager().SetTimer(PoseLogTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			const FAedirArmDynamics* Arm = Combat ? &Combat->DevGetArm(EAedirHand::Right) : nullptr;
			PoseMeasure(Arm ? FString::Printf(TEXT("live raw %.0f %.0f ext %.2f punch %.2f mspeed %.0f"), Arm->AimOffsetDeg.X, Arm->AimOffsetDeg.Y, Arm->Extension, Arm->PunchBlend, Arm->MouseSpeed) : FString(TEXT("live")));
		}), Seconds, true);
	}
}

void AAedirPlayerCharacter::ArmInfo()
{
	if (Combat)
	{
		const FVector Right = GetMesh() ? GetActorTransform().InverseTransformPosition(GetMesh()->GetBoneLocation(TEXT("hand_r"))) : FVector::ZeroVector;
		const FVector Left = GetMesh() ? GetActorTransform().InverseTransformPosition(GetMesh()->GetBoneLocation(TEXT("hand_l"))) : FVector::ZeroVector;
		const FVector Head = GetMesh() ? GetActorTransform().InverseTransformPosition(GetMesh()->GetBoneLocation(TEXT("head"))) : FVector::ZeroVector;
		const FVector RightReach = Interaction ? GetActorTransform().InverseTransformPosition(Interaction->DevGetReachTarget(EAedirHand::Right)) : FVector::ZeroVector;
		UAedirProceduralAnimInstance* Pose = GetMesh() ? Cast<UAedirProceduralAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr;
		const FVector RightPose = Pose ? GetActorTransform().InverseTransformPosition(Pose->GetPoseArmWorld(1, 2).GetLocation()) : FVector::ZeroVector;
		const FBodyInstance* RightBody = GetMesh() ? GetMesh()->GetBodyInstance(TEXT("hand_r")) : nullptr;
		UE_LOG(LogAedir, Display, TEXT("[ArmInfo] right hand body %s simulating %d"), RightBody ? *GetActorTransform().InverseTransformPosition(RightBody->GetUnrealWorldTransform().GetLocation()).ToCompactString() : TEXT("-"), RightBody && RightBody->IsInstanceSimulatingPhysics() ? 1 : 0);
		UE_LOG(LogAedir, Display, TEXT("[ArmInfo] right %s, bone %s, reach %s at %.2f, pose %s"), *Combat->DevDescribeArm(EAedirHand::Right), *Right.ToCompactString(), *RightReach.ToCompactString(), Interaction ? Interaction->DevGetReachBlend(EAedirHand::Right) : 0.f, *RightPose.ToCompactString());
		UE_LOG(LogAedir, Display, TEXT("[ArmInfo] left %s, bone %s, head %s"), *Combat->DevDescribeArm(EAedirHand::Left), *Left.ToCompactString(), *Head.ToCompactString());
	}
}

void AAedirPlayerCharacter::CamInfo()
{
	const FVector Head = GetMesh() ? GetMesh()->GetBoneLocation(TEXT("head")) : GetActorLocation();
	const FVector Camera = FollowCamera ? FollowCamera->GetComponentLocation() : FVector::ZeroVector;
	UE_LOG(LogAedir, Display, TEXT("[CamInfo] view pitch %.1f, camera %.0f cm above the head and %.0f cm from it, lock on %d, fight %d"),
		FRotator::NormalizeAxis(GetControlRotation().Pitch), Camera.Z - Head.Z, FVector::Dist2D(Camera, Head), bLockOnEnabled ? 1 : 0, Combat && Combat->IsInFightStance() ? 1 : 0);
}

void AAedirPlayerCharacter::JumpWatch(float Seconds, float LimitCmPerSec)
{
	// Frame by frame: whatever of the capsule, the mesh, the head, the camera and the view jumps further in one frame than
	// a body could move in it is logged, with all the others as they were, to tell what is torn where.
	struct FWatch
	{
		FTimerHandle Timer;
		FVector Last[6];
		FRotator LastView;
		bool bStarted = false;
		double Start = 0.0;
		uint64 LastFrame = 0;
		int32 Jumps = 0;
	};
	TSharedRef<FWatch> Watch = MakeShared<FWatch>();
	Watch->Start = GetWorld()->GetTimeSeconds();
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	const float Total = FMath::Clamp(Seconds, 0.2f, 60.f);
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Total, LimitCmPerSec]()
	{
		if (Watch->LastFrame == GFrameCounter)
		{
			return;
		}
		Watch->LastFrame = GFrameCounter;
		const APlayerController* PC = Cast<APlayerController>(GetController());
		const FVector Now[6] = {
			GetActorLocation(),
			GetMesh()->GetComponentLocation(),
			GetMesh()->GetBoneLocation(TEXT("head")),
			FollowCamera ? FollowCamera->GetComponentLocation() : FVector::ZeroVector,
			PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector,
			GetMesh()->GetBoneLocation(TEXT("pelvis")) };
		const FRotator View = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraRotation() : FRotator::ZeroRotator;
		const double Elapsed = GetWorld()->GetTimeSeconds() - Watch->Start;
		if (Watch->bStarted)
		{
			const float Delta = FMath::Max(GetWorld()->GetDeltaSeconds(), 1.f / 240.f);
			// More than 12 m/s, or the view turning more than 300 deg/s.
			static const TCHAR* Names[6] = { TEXT("capsule"), TEXT("mesh"), TEXT("head"), TEXT("cameraComp"), TEXT("view"), TEXT("pelvis") };
			const float ViewTurn = static_cast<float>(FQuat(View).AngularDistance(FQuat(Watch->LastView)) * 180.0 / UE_PI);
			FString Moved;
			for (int32 Index = 0; Index < 6; ++Index)
			{
				const float Step = static_cast<float>(FVector::Dist(Now[Index], Watch->Last[Index]));
				if (Step / Delta > (LimitCmPerSec > 0.f ? LimitCmPerSec : 1200.f))
				{
					Moved += FString::Printf(TEXT(" %s %.0fcm"), Names[Index], Step);
				}
			}
			if (ViewTurn / Delta > 300.f)
			{
				Moved += FString::Printf(TEXT(" viewTurn %.1fdeg"), ViewTurn);
			}
			if (!Moved.IsEmpty())
			{
				++Watch->Jumps;
				UE_LOG(LogAedir, Display, TEXT("[JumpWatch] t=%.3f dt=%.4f JUMP%s | ragdoll %d gettingUp %d | capsule %s mesh %s head %s cam %s | was capsule %s mesh %s head %s cam %s | parent %s"), Elapsed, Delta, *Moved,
					Balance && Balance->IsRagdoll() ? 1 : 0, Balance && Balance->IsGettingUp() ? 1 : 0,
					*Now[0].ToCompactString(), *Now[1].ToCompactString(), *Now[2].ToCompactString(), *Now[4].ToCompactString(),
					*Watch->Last[0].ToCompactString(), *Watch->Last[1].ToCompactString(), *Watch->Last[2].ToCompactString(), *Watch->Last[4].ToCompactString(), *GetNameSafe(GetMesh()->GetAttachParent()));
			}
		}
		for (int32 Index = 0; Index < 6; ++Index)
		{
			Watch->Last[Index] = Now[Index];
		}
		Watch->LastView = View;
		Watch->bStarted = true;
		if (Elapsed >= Total)
		{
			UE_LOG(LogAedir, Display, TEXT("[JumpWatch] done: %d frames with a jump"), Watch->Jumps);
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 0.001f, Params);
}

void AAedirPlayerCharacter::SpinWatch(float Seconds, int32 Nearest)
{
	// Nearest: the nearest other creature's body instead of the player's own.
	AAedirCreature* Who = this;
	if (Nearest != 0)
	{
		AAedirCreature* Found = nullptr;
		for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
		{
			if (*It != this && (!Found || FVector::DistSquared(It->GetMesh()->GetBoneLocation(TEXT("pelvis")), GetActorLocation()) < FVector::DistSquared(Found->GetMesh()->GetBoneLocation(TEXT("pelvis")), GetActorLocation())))
			{
				Found = *It;
			}
		}
		Who = Found ? Found : this;
	}
	TWeakObjectPtr<AAedirCreature> Body = Who;
	// How the body turns as a whole about the vertical (the hips' yaw) and how far the head looks off the chest, over a time.
	struct FWatch { FTimerHandle Timer; float LastYaw = 0.f; float Turned = 0.f; float TopRate = 0.f; float Elapsed = 0.f; float HeadOff = 0.f; float FistMove = 0.f; FVector LastFist = FVector::ZeroVector; bool bStarted = false; };
	TSharedRef<FWatch> Watch = MakeShared<FWatch>();
	const float Total = FMath::Clamp(Seconds, 0.2f, 30.f);
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Total, Body]()
	{
		const float Step = 1.f / 60.f;
		if (!Body.IsValid())
		{
			GetWorldTimerManager().ClearTimer(Watch->Timer);
			return;
		}
		USkeletalMeshComponent* GetMeshOf = Body->GetMesh();
		const FTransform Hips = GetMeshOf->GetBoneTransform(TEXT("pelvis"));
		const FVector Across = GetMeshOf->GetBoneLocation(TEXT("thigh_r")) - GetMeshOf->GetBoneLocation(TEXT("thigh_l"));
		const float Yaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Across.Y, Across.X)));
		const FVector Fist = GetMeshOf->GetBoneLocation(TEXT("hand_r")) - Hips.GetLocation();
		if (Watch->bStarted)
		{
			const float Change = FMath::FindDeltaAngleDegrees(Watch->LastYaw, Yaw);
			Watch->Turned += Change;
			Watch->TopRate = FMath::Max(Watch->TopRate, FMath::Abs(Change) / Step);
			Watch->FistMove += static_cast<float>(FVector::Dist(Fist, Watch->LastFist));
		}
		const FVector HeadFwd = GetMeshOf->GetBoneQuaternion(TEXT("head")).GetAxisY();
		const FVector ChestFwd = GetMeshOf->GetBoneQuaternion(TEXT("spine_05")).GetAxisY();
		Watch->HeadOff = FMath::Max(Watch->HeadOff, static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(HeadFwd, ChestFwd), -1.0, 1.0)))));
		Watch->LastYaw = Yaw;
		Watch->LastFist = Fist;
		Watch->bStarted = true;
		Watch->Elapsed += Step;
		if (Watch->Elapsed >= Total)
		{
			const FAedirGaitState* GaitNow = Gait ? &Gait->GetGaitState() : nullptr;
			UE_LOG(LogAedir, Display, TEXT("[SpinWatch] %s: the hips turned %.0f deg in all, at most %.0f deg/s; the head looked up to %.0f deg off the chest; the right hand moved %.0f cm against the hips; ragdoll %d | view %s, pose head %s neck %s twist %.0f"),
				*Body->GetName(), Watch->Turned, Watch->TopRate, Watch->HeadOff, Watch->FistMove, Body->Balance && Body->Balance->IsRagdoll() ? 1 : 0, *GetControlRotation().ToCompactString(),
				GaitNow ? *GaitNow->HeadLookRotation.ToCompactString() : TEXT("-"), GaitNow ? *GaitNow->NeckLookRotation.ToCompactString() : TEXT("-"), GaitNow ? GaitNow->SpineTwistYaw : 0.f);
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 1.f / 60.f, true);
}

void AAedirPlayerCharacter::FaceInfo()
{
	// What the face can be moved with: its morph targets, its own animation, its post-process animation, its curves.
	USkeletalMesh* Model = Face ? Face->GetSkeletalMeshAsset() : nullptr;
	if (!Model)
	{
		UE_LOG(LogAedir, Display, TEXT("[FaceInfo] no face"));
		return;
	}
	FString Morphs;
	int32 Shown = 0;
	for (const UMorphTarget* Morph : Model->GetMorphTargets())
	{
		const FString Name = Morph ? Morph->GetName() : FString();
		if (Shown < 40 && (Name.Contains(TEXT("brow")) || Name.Contains(TEXT("eye")) || Name.Contains(TEXT("mouth")) || Name.Contains(TEXT("lid"))))
		{
			Morphs += Name + TEXT(" ");
			++Shown;
		}
	}
	UE_LOG(LogAedir, Display, TEXT("[FaceInfo] %s: %d morph targets (%s), %d bones, post-process anim %s, anim instance %s, leader %s, LODs %d"),
		*Model->GetName(), Model->GetMorphTargets().Num(), *Morphs, Model->GetRefSkeleton().GetNum(), *GetNameSafe(Model->GetPostProcessAnimBlueprint()),
		*GetNameSafe(Face->GetAnimInstance()), *GetNameSafe(Face->LeaderPoseComponent.Get()), Model->GetLODNum());
}

void AAedirPlayerCharacter::OrbitCamera(float YawDegrees, float PitchDegrees)
{
	// Held round there as if V were held: let go with OrbitCamera 0 0.
	OrbitOffset = FRotator(PitchDegrees, YawDegrees, 0.f);
	bOrbitHeld = YawDegrees != 0.f || PitchDegrees != 0.f;
	bOrbitMoved = bOrbitHeld;
}

void AAedirPlayerCharacter::BladeWatch(int32 RightHand, float Seconds)
{
	// How the item held in a hand turns, frame by frame: every step of more than a set angle is logged with what the arm was
	// doing then, so a blade that tumbles over in the hand shows when and why.
	const EAedirHand Hand = RightHand != 0 ? EAedirHand::Right : EAedirHand::Left;
	struct FWatch
	{
		FTimerHandle Timer;
		FQuat Last = FQuat::Identity;
		FQuat LastHand = FQuat::Identity;
		FQuat LastInHand = FQuat::Identity;
		TWeakObjectPtr<UPrimitiveComponent> Body;
		bool bStarted = false;
		float Elapsed = 0.f;
		float Total = 0.f;
		float Peak = 0.f;
		int32 Flips = 0;
		int32 Frames = 0;
		uint64 LastFrame = 0;
	};
	TSharedRef<FWatch> Watch = MakeShared<FWatch>();
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(Watch->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Watch, Hand, Seconds]()
	{
		if (Watch->LastFrame == GFrameCounter)
		{
			return;
		}
		Watch->LastFrame = GFrameCounter;
		const float Dt = GetWorld()->GetDeltaSeconds();
		Watch->Elapsed += Dt;
		AAedirItemActor* Item = Interaction ? Interaction->GetHeldItem(Hand) : nullptr;
		UPrimitiveComponent* Body = Item ? Cast<UPrimitiveComponent>(Item->GetRootComponent()) : nullptr;
		if (Body)
		{
			const FQuat Now = Body->GetComponentQuat();
			const FQuat HandNow = GetMesh() ? GetMesh()->GetBoneQuaternion(Hand == EAedirHand::Right ? TEXT("hand_r") : TEXT("hand_l"), EBoneSpaces::WorldSpace) : FQuat::Identity;
			const FQuat InHandNow = HandNow.Inverse() * Now;
			const float HandStep = Watch->bStarted ? FMath::RadiansToDegrees(static_cast<float>(HandNow.AngularDistance(Watch->LastHand))) : 0.f;
			const float InHandStep = Watch->bStarted ? FMath::RadiansToDegrees(static_cast<float>(InHandNow.AngularDistance(Watch->LastInHand))) : 0.f;
			Watch->LastHand = HandNow;
			Watch->LastInHand = InHandNow;
			if (Watch->bStarted && Watch->Body.Get() == Body)
			{
				// A weapon welded to a hand moved by the pose keeps a stale transform on its own body: the hand turns it too.
				const float Step = FMath::Max(FMath::RadiansToDegrees(static_cast<float>(Now.AngularDistance(Watch->Last))), HandStep);
				Watch->Total += Step;
				Watch->Frames++;
				if (Step > Watch->Peak)
				{
					Watch->Peak = Step;
				}
				if (Step > BladeWatchFlipDegrees)
				{
					Watch->Flips++;
					const FVector Axis = Now.GetForwardVector();
					const FAedirArmDynamics* Arm = Combat ? &Combat->DevGetArm(Hand) : nullptr;
					UE_LOG(LogAedir, Display, TEXT("[BladeWatch] %.2f s turned %.0f deg in one frame (%.3f s), the hand %.0f, in the hand %.0f; guard %d, two hands %d, aim %s, blade %s, wanted %s, held %s"),
						Watch->Elapsed, Step, Dt, HandStep, InHandStep, Combat && Combat->IsGuardActive(Hand) ? 1 : 0, Combat && Combat->IsTwoHandGrip() ? 1 : 0,
						Arm ? *Arm->PoseAimDeg.ToString() : TEXT("-"), *GetActorTransform().InverseTransformVectorNoScale(Axis).ToCompactString(),
						Arm ? *GetActorTransform().InverseTransformVectorNoScale(Arm->WeaponDir).ToCompactString() : TEXT("-"), *Item->GetName());
				}
			}
			Watch->Last = Now;
			Watch->Body = Body;
			Watch->bStarted = true;
		}
		else
		{
			Watch->bStarted = false;
		}
		if (Watch->Elapsed >= Seconds)
		{
			UE_LOG(LogAedir, Display, TEXT("[BladeWatch] done: %d frames, %d tumbles over %.0f deg, worst step %.0f deg, mean %.1f deg/frame"),
				Watch->Frames, Watch->Flips, BladeWatchFlipDegrees, Watch->Peak, Watch->Frames > 0 ? Watch->Total / Watch->Frames : 0.f);
			GetWorldTimerManager().ClearTimer(Watch->Timer);
		}
	}), 1.f / 120.f, Params);
}

void AAedirPlayerCharacter::MouseFlick(int32 RightHand, float DeltaX, float DeltaY, float Seconds)
{
	// Feeds an arm the same input a moving mouse gives it, for a look at throws and swings without one.
	const EAedirHand Hand = RightHand != 0 ? EAedirHand::Right : EAedirHand::Left;
	const float Step = 1.f / 60.f;
	TSharedRef<FTimerHandle> Timer = MakeShared<FTimerHandle>();
	TSharedRef<float> Left = MakeShared<float>(Seconds);
	GetWorldTimerManager().SetTimer(*Timer, FTimerDelegate::CreateWeakLambda(this, [this, Timer, Left, Hand, DeltaX, DeltaY, Step]()
	{
		if (Combat)
		{
			Combat->AddSwingInput(Hand, FVector2D(DeltaX, DeltaY), Step);
		}
		if (FistArms && FistArms->IsSteering())
		{
			FistArms->AddMouse(FVector2D(DeltaX, DeltaY));
		}
		*Left -= Step;
		if (*Left <= 0.f)
		{
			GetWorldTimerManager().ClearTimer(*Timer);
		}
	}), Step, true);
}

void AAedirPlayerCharacter::SwingTrace(int32 RightHand, float Seconds)
{
	// One log line per frame with where the hand, the blade and the feet really are against the body, for a look at how evenly they move.
	const EAedirHand Hand = RightHand != 0 ? EAedirHand::Right : EAedirHand::Left;
	const FName HandBone = RightHand != 0 ? TEXT("hand_r") : TEXT("hand_l");
	TSharedRef<FTimerHandle> Timer = MakeShared<FTimerHandle>();
	TSharedRef<float> Elapsed = MakeShared<float>(0.f);
	// The item in that hand at the start is followed wherever it goes, onto the belt and back.
	const TWeakObjectPtr<AAedirItemActor> Watched = Interaction ? Interaction->GetHeldItem(Hand) : nullptr;
	FTimerManagerTimerParameters Params;
	Params.bLoop = true;
	Params.bMaxOncePerFrame = true;
	GetWorldTimerManager().SetTimer(*Timer, FTimerDelegate::CreateWeakLambda(this, [this, Timer, Elapsed, Hand, HandBone, Seconds, Watched]()
	{
		const float Delta = GetWorld()->GetDeltaSeconds();
		*Elapsed += Delta;
		const FTransform& Body = GetActorTransform();
		const USkeletalMeshComponent* BodyMesh = GetMesh();
		const FVector HandLocal = Body.InverseTransformPositionNoScale(BodyMesh->GetBoneLocation(HandBone));
		const AAedirItemActor* Item = Interaction ? Interaction->GetHeldItem(Hand) : nullptr;
		const FVector Blade = Item ? Body.InverseTransformVectorNoScale(Item->GetActorForwardVector()) : FVector::ZeroVector;
		const FVector ItemLocal = Watched.IsValid() ? Body.InverseTransformPositionNoScale(Watched->GetActorLocation()) : FVector::ZeroVector;
		const FVector2D Pose = Combat ? Combat->DevGetPoseAim(Hand) : FVector2D::ZeroVector;
		const auto FootLine = [&](const TCHAR* Foot, const TCHAR* Ball) { return Body.InverseTransformVectorNoScale(BodyMesh->GetBoneLocation(Ball) - BodyMesh->GetBoneLocation(Foot)).GetSafeNormal(); };
		const FVector FootL = FootLine(TEXT("foot_l"), TEXT("ball_l"));
		const FVector FootR = FootLine(TEXT("foot_r"), TEXT("ball_r"));
		FVector Meant = FVector::ZeroVector;
		float MeantAlpha = 0.f;
		if (Combat && Combat->GetWeaponAim(Hand, Meant, MeantAlpha))
		{
			Meant = Body.InverseTransformVectorNoScale(Meant);
		}
		UE_LOG(LogTemp, Display, TEXT("[Swing] %.3f %.4f %.1f %.1f %.2f %.2f %.2f %.4f %.4f %.4f %.3f %.3f %.3f %.3f %.3f %.3f %.4f %.4f %.4f %.2f %.2f %.2f"), *Elapsed, Delta, Pose.X, Pose.Y, HandLocal.X, HandLocal.Y, HandLocal.Z, Blade.X, Blade.Y, Blade.Z, FootL.X, FootL.Y, FootL.Z, FootR.X, FootR.Y, FootR.Z, Meant.X, Meant.Y, Meant.Z, ItemLocal.X, ItemLocal.Y, ItemLocal.Z);
		if (*Elapsed >= Seconds)
		{
			GetWorldTimerManager().ClearTimer(*Timer);
		}
	}), 0.001f, Params);
}

void AAedirPlayerCharacter::PointTest(float Yaw, float Pitch)
{
	if (AController* MyController = GetController())
	{
		MyController->SetControlRotation(FRotator(Pitch, GetActorRotation().Yaw + Yaw, 0.f));
	}
	FTimerHandle PressTimer;
	GetWorldTimerManager().SetTimer(PressTimer, this, &AAedirPlayerCharacter::HandleTalkPressed, 0.3f, false);
}

void AAedirPlayerCharacter::AimForTest(TWeakObjectPtr<AActor> Target, bool bPress)
{
	// The camera swings round the body as the view turns, so the aim is taken a few times over.
	const bool bPressShot = bPressThenShot;
	TSharedRef<int32> Left = MakeShared<int32>(6);
	TSharedRef<FTimerHandle> Timer = MakeShared<FTimerHandle>();
	GetWorldTimerManager().SetTimer(*Timer, FTimerDelegate::CreateWeakLambda(this, [this, Target, bPress, bPressShot, Left, Timer]()
	{
		const APlayerController* PlayerController = Cast<APlayerController>(GetController());
		const AAedirItemActor* Item = Cast<AAedirItemActor>(Target.Get());
		if (PlayerController && Target.IsValid())
		{
			FVector Eye;
			FRotator View;
			PlayerController->GetPlayerViewPoint(Eye, View);
			GetController()->SetControlRotation(((Item ? Item->GetBoundsCenterWorld() : Target->GetActorLocation()) - Eye).Rotation());
		}
		if (--*Left <= 0)
		{
			GetWorldTimerManager().ClearTimer(*Timer);
			if (bPress)
			{
				HandleTalkPressed();
				if (bPressShot)
				{
					GetController<APlayerController>()->ConsoleCommand(TEXT("shot showui"));
				}
			}
		}
	}), 0.15f, true);
}

void AAedirPlayerCharacter::PointItemTest(const FString& Id)
{
	for (TActorIterator<AAedirCatalogItem> It(GetWorld()); It; ++It)
	{
		if (It->CatalogId == FName(*Id) && AAedirItemActor::IsPickable(*It))
		{
			AimForTest(*It, true);
			return;
		}
	}
}

void AAedirPlayerCharacter::AimOnlyItem(const FString& Id)
{
	// The nearest one of that kind, so a test aims at what lies by the player rather than one across the map.
	AAedirCatalogItem* Nearest = nullptr;
	double NearestDistance = TNumericLimits<double>::Max();
	for (TActorIterator<AAedirCatalogItem> It(GetWorld()); It; ++It)
	{
		const double Distance = FVector::DistSquared(It->GetActorLocation(), GetActorLocation());
		if (It->CatalogId == FName(*Id) && AAedirItemActor::IsPickable(*It) && Distance < NearestDistance)
		{
			Nearest = *It;
			NearestDistance = Distance;
		}
	}
	if (Nearest)
	{
		UE_LOG(LogAedir, Display, TEXT("[Dev] Aiming at %s %.0f cm off%s"), *Nearest->GetName(), FMath::Sqrt(NearestDistance), Nearest->ActorHasTag(AAedirItemActor::ArmouryTag) ? TEXT(", from the armoury") : TEXT(""));
		AimForTest(Nearest, false);
	}
}

void AAedirPlayerCharacter::LookNpcTest(const FString& Name, int32 Press)
{
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		if (It->NpcName.ToString().Contains(Name))
		{
			bPressThenShot = Press == 2;
			AimForTest(*It, Press != 0);
			return;
		}
	}
}

void AAedirPlayerCharacter::NpcDropTest(const FString& Name, const FString& Id, float Forward)
{
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		if (It->NpcName.ToString().Contains(Name))
		{
			FHitResult Hit;
			const FVector Over = It->GetActorLocation() + It->GetActorForwardVector() * Forward;
			const bool bGround = GetWorld()->LineTraceSingleByChannel(Hit, Over + FVector(0.0, 0.0, 300.0), Over - FVector(0.0, 0.0, 1000.0), ECC_Visibility);
			AAedirCatalogItem::SpawnCatalogItem(GetWorld(), FName(*Id), FTransform((bGround ? Hit.ImpactPoint : Over) + FVector(0.0, 0.0, 30.0)));
			return;
		}
	}
}

void AAedirPlayerCharacter::NpcRemoveTest(const FString& Name)
{
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		if (It->NpcName.ToString().Contains(Name))
		{
			It->Destroy();
		}
	}
}

void AAedirPlayerCharacter::NpcDisarmTest(const FString& Name)
{
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		if (It->NpcName.ToString().Contains(Name))
		{
			It->RestoreGear(TArray<FName>());
		}
	}
}

void AAedirPlayerCharacter::NpcBringTest(const FString& Name, float Forward)
{
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		if (It->NpcName.ToString().Contains(Name))
		{
			It->TeleportTo(GetActorLocation() + GetActorForwardVector() * Forward, GetActorRotation() + FRotator(0.f, 180.f, 0.f), false, false);
		}
	}
}

void AAedirPlayerCharacter::GearInfo()
{
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		if (!It->Interaction)
		{
			continue;
		}
		const auto NameOf = [](const AAedirItemActor* Item) { return Item ? Item->ItemName.ToString() : FString(TEXT("-")); };
		FString Belt;
		for (const AAedirItemActor* Item : It->Interaction->GetWaistItemsCopy())
		{
			if (Item)
			{
				Belt += Item->ItemName.ToString() + TEXT(" ");
			}
		}
		FString Worn;
		for (const TObjectPtr<AAedirItemActor>& Item : It->Interaction->WornItems)
		{
			Worn += NameOf(Item.Get()) + TEXT(" ");
		}
		for (TActorIterator<AAedirCatalogItem> Loose(GetWorld()); Loose; ++Loose)
		{
			if (AAedirItemActor::IsPickable(*Loose) && FVector::Dist(Loose->GetActorLocation(), It->GetActorLocation()) < 2000.0)
			{
				FHitResult Hit;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirGearInfo), false, *It);
				Params.AddIgnoredActor(*Loose);
				GetWorld()->LineTraceSingleByChannel(Hit, It->GetPawnViewLocation(), Loose->GetBoundsCenterWorld(), ECC_Visibility, Params);
				Belt += FString::Printf(TEXT("(near %s %.0f at %s blocked by %s) "), *Loose->CatalogId.ToString(), FVector::Dist(Loose->GetActorLocation(), It->GetActorLocation()), *Loose->GetBoundsCenterWorld().ToCompactString(), *GetNameSafe(Hit.GetActor()));
			}
		}
		UE_LOG(LogTemp, Display, TEXT("[Gear] %s order %d at %s: right %s left %s belt [%s] worn [%s] target %d"), *It->NpcName.ToString(), static_cast<int32>(It->Order), *It->GetActorLocation().ToCompactString(), *NameOf(It->Interaction->GetHeldItem(EAedirHand::Right)), *NameOf(It->Interaction->GetHeldItem(EAedirHand::Left)), *Belt, *Worn, It->Combat && It->Combat->HasAITarget() ? 1 : 0);
	}
}

void AAedirPlayerCharacter::TalkTest(const FString& Topic)
{
	// Walks up to the nearest person, opens the talk and says what was asked for, without a keyboard.
	AAedirNpc* Nearest = nullptr;
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		if (It->Role_Npc != EAedirNpcRole::Enemy && (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation())) && (!Topic.StartsWith(TEXT("Follow")) && !Topic.StartsWith(TEXT("Stay")) && !Topic.StartsWith(TEXT("part")) && !Topic.StartsWith(TEXT("Go")) || It->Role_Npc == EAedirNpcRole::Follower))
		{
			Nearest = *It;
		}
	}
	if (!Nearest)
	{
		return;
	}
	TArray<FAedirDialogueTopic> Topics;
	Nearest->BuildTopics(this, Topics);
	FString List;
	for (const FAedirDialogueTopic& One : Topics)
	{
		List += One.Label.ToString() + TEXT(" | ");
		if (!Topic.IsEmpty() && One.Label.ToString().Contains(Topic))
		{
			UE_LOG(LogTemp, Display, TEXT("[Talk] %s says: %s"), *Nearest->NpcName.ToString(), *One.Response.ToString());
			RequestNpcAction(Nearest, One.Action);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("[Talk] %s (%s), order %d, %s: %s"), *Nearest->NpcName.ToString(), *Nearest->GetStandingText(UAedirSaveSubsystem::MakePlayerKey(Cast<APlayerController>(GetController()))).ToString(), static_cast<int32>(Nearest->Order), *Nearest->GetActorLocation().ToCompactString(), *List);
}

void AAedirPlayerCharacter::AssetCheck(const FString& Paths)
{
	TArray<FString> List;
	Paths.ParseIntoArray(List, TEXT(","));
	for (const FString& Path : List)
	{
		const UObject* Object = LoadObject<UObject>(nullptr, *Path);
		const UStaticMesh* Static = Cast<UStaticMesh>(Object);
		const UMaterialInterface* Material = Static ? Static->GetMaterial(0) : Cast<UMaterialInterface>(Object);
		const UMaterial* Root = Material ? Material->GetMaterial() : nullptr;
		UE_LOG(LogTemp, Display, TEXT("[Asset] %s: %s, material %s, root %s"), *Path, Object ? *Object->GetClass()->GetName() : TEXT("MISSING"), *GetNameSafe(Material), *GetPathNameSafe(Root));
		if (const UMaterialInterface* Master = Cast<UMaterialInterface>(Object))
		{
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Ids;
			Master->GetAllTextureParameterInfo(Infos, Ids);
			FString Names;
			for (const FMaterialParameterInfo& Info : Infos)
			{
				Names += Info.Name.ToString() + TEXT(" ");
			}
			UE_LOG(LogTemp, Display, TEXT("[Asset] params: %s domain %d"), *Names, static_cast<int32>(Master->GetMaterial()->MaterialDomain));
		}
		if (const UTexture* Texture = Cast<UTexture>(Object))
		{
			UE_LOG(LogTemp, Display, TEXT("[Asset] texture virtual %d srgb %d compression %d lodgroup %d"), Texture->VirtualTextureStreaming ? 1 : 0, Texture->SRGB ? 1 : 0, static_cast<int32>(Texture->CompressionSettings), static_cast<int32>(Texture->LODGroup));
		}
	}
}

void AAedirPlayerCharacter::CutTest(const FString& Bone)
{
	AAedirNpc* Nearest = nullptr;
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		if (!Nearest || FVector::DistSquared(It->GetActorLocation(), GetActorLocation()) < FVector::DistSquared(Nearest->GetActorLocation(), GetActorLocation()))
		{
			Nearest = *It;
		}
	}
	if (Nearest && Nearest->Wounds)
	{
		const FVector Where = Nearest->GetMesh()->GetBoneLocation(FName(*Bone));
		const bool bCut = Nearest->Wounds->TrySever(FName(*Bone), Where, FVector(0.3, 0.2, 1.0).GetSafeNormal(), Nearest->GetActorRightVector() * 500.0, 500.f, 0.f, true);
		UE_LOG(LogTemp, Display, TEXT("[Cut] %s %s: %d, %s stands at %s"), *Nearest->NpcName.ToString(), *Bone, bCut ? 1 : 0, *Nearest->NpcName.ToString(), *Nearest->GetActorLocation().ToCompactString());
	}
}

void AAedirPlayerCharacter::DummyCutTest(const FString& PartName)
{
	for (TActorIterator<AAedirTrainingDummy> It(GetWorld()); It; ++It)
	{
		TArray<UPrimitiveComponent*> Parts;
		It->GetComponents<UPrimitiveComponent>(Parts);
		for (UPrimitiveComponent* Part : Parts)
		{
			if (Part->GetName() == PartName)
			{
				It->ReceiveStrike(Part, Part->Bounds.Origin, FVector(0.0, 500.0, 0.0), FVector(1.0, 0.0, 0.2).GetSafeNormal(), 200.f, true);
				UE_LOG(LogTemp, Display, TEXT("[Cut] dummy part %s at %s"), *PartName, *Part->Bounds.Origin.ToCompactString());
			}
		}
	}
}

void AAedirPlayerCharacter::SaveNow(const FString& Slot)
{
	if (UAedirSaveSubsystem* Saves = GetGameInstance()->GetSubsystem<UAedirSaveSubsystem>())
	{
		UE_LOG(LogTemp, Display, TEXT("[Save] %s: %d"), *Slot, Saves->SaveWorld(Slot) ? 1 : 0);
	}
}

void AAedirPlayerCharacter::GuestSaveNow()
{
	StoreGuestCharacterNow();
	UAedirSaveSubsystem* Saves = GetGameInstance()->GetSubsystem<UAedirSaveSubsystem>();
	UE_LOG(LogTemp, Display, TEXT("[Save] guest %d into %s, strength %.1f"), Saves && Saves->IsGuest() ? 1 : 0, Saves ? *Saves->GetCurrentSlot() : TEXT(""), Stats ? Stats->Strength : 0.f);
}

void AAedirPlayerCharacter::DecalTest()
{
	FHitResult Hit;
	const FVector From = GetActorLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirDecalTest), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, From, From - FVector(0.0, 0.0, 300.0), ECC_Visibility, Params))
	{
		UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Aedir/Materials/M_Footprint.M_Footprint"));
		UDecalComponent* Decal = UGameplayStatics::SpawnDecalAtLocation(this, Base, FVector(30.f, 50.f, 90.f), Hit.ImpactPoint + GetActorForwardVector() * 120.f, FRotationMatrix::MakeFromXZ(-Hit.ImpactNormal, GetActorForwardVector()).Rotator(), 60.f);
		UE_LOG(LogTemp, Display, TEXT("[Decal] on %s receives %d, decal %d material %s"), *GetNameSafe(Hit.GetComponent()), Hit.GetComponent() && Hit.GetComponent()->bReceivesDecals ? 1 : 0, Decal ? 1 : 0, *GetNameSafe(Base));
		if (UMaterialInstanceDynamic* Print = Decal ? Decal->CreateDynamicMaterialInstance() : nullptr)
		{
			Print->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.3f, 0.f, 0.f));
			Print->SetScalarParameterValue(TEXT("Strength"), 1.f);
		}
	}
}

void AAedirPlayerCharacter::NeedsInfo()
{
	for (TActorIterator<AAedirCreature> It(GetWorld()); It; ++It)
	{
		if (It->Stats)
		{
			const AAedirNpc* Npc = Cast<AAedirNpc>(*It);
			UE_LOG(LogTemp, Display, TEXT("[Needs] %s at %s yaw %.0f: health %.0f hunger %.1f thirst %.1f target %d"), Npc ? *Npc->NpcName.ToString() : *It->GetName(), *It->GetActorLocation().ToCompactString(), It->GetActorRotation().Yaw, It->Stats->GetHealth(), It->Stats->GetHunger(), It->Stats->GetThirst(), It->Combat && It->Combat->HasAITarget() ? 1 : 0);
		}
	}
}

void AAedirPlayerCharacter::PassHand()
{
	if (Interaction)
	{
		Interaction->PassToOtherHand();
	}
}

void AAedirPlayerCharacter::DrawSlot(int32 RightHand, int32 Slot)
{
	if (Interaction)
	{
		Interaction->DrawWaistSlot(RightHand != 0 ? EAedirHand::Right : EAedirHand::Left, Slot);
	}
}

void AAedirPlayerCharacter::PlaceItem(const FString& ItemArgs)
{
	RunDevCommand(TEXT("PlaceItem"), ItemArgs, true);
}

void AAedirPlayerCharacter::ReachTest(float DelaySeconds, int32 BothHands)
{
	RunDevCommand(TEXT("ReachTest"), FString::Printf(TEXT("%f %d"), DelaySeconds, BothHands), true);
}

void AAedirPlayerCharacter::CrouchTest()
{
	RunDevCommand(TEXT("CrouchTest"), FString(), false);
}

void AAedirPlayerCharacter::FaceSolid(int32 Number, float OffCm)
{
	TArray<FHitResult> Found;
	const FVector Eye = GetActorLocation() + FVector(0.f, 0.f, 30.f);
	FCollisionObjectQueryParams Types(ECC_WorldStatic);
	Types.AddObjectTypesToQuery(ECC_WorldDynamic);
	for (int32 Step = 0; Step < 72; ++Step)
	{
		TArray<FHitResult> Along;
		const FVector Way = FRotator(0.f, Step * 5.f, 0.f).Vector();
		GetWorld()->LineTraceMultiByObjectType(Along, Eye, Eye + Way * 4000.f, Types, FCollisionQueryParams(SCENE_QUERY_STAT(AedirFaceSolid), false, this));
		for (const FHitResult& Hit : Along)
		{
			if (Hit.GetComponent() && !Hit.GetActor()->IsA<ALandscapeProxy>() && !Cast<AAedirCreature>(Hit.GetActor()) && !Hit.GetComponent()->IsSimulatingPhysics()
				&& !Found.ContainsByPredicate([&](const FHitResult& Had) { return Had.GetComponent() == Hit.GetComponent(); }))
			{
				Found.Add(Hit);
			}
		}
	}
	Found.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });
	for (int32 Index = 0; Index < Found.Num() && Number < 0; ++Index)
	{
		const UPrimitiveComponent* Part = Found[Index].GetComponent();
		UE_LOG(LogAedir, Display, TEXT("[FaceSolid] %d: %s (%s), %.0f cm off, object type %d, collision %d, answers to bodies %d"), Index, *Found[Index].GetActor()->GetName(), *Part->GetClass()->GetName(), Found[Index].Distance, static_cast<int32>(Part->GetCollisionObjectType()), static_cast<int32>(Part->GetCollisionEnabled()), static_cast<int32>(Part->GetCollisionResponseToChannel(ECC_PhysicsBody)));
	}
	if (Found.IsValidIndex(Number))
	{
		const FVector Out = FVector(Found[Number].ImpactNormal).GetSafeNormal2D();
		const FVector Back = Out.IsNearlyZero() ? (Eye - Found[Number].ImpactPoint).GetSafeNormal2D() : Out;
		SetActorLocationAndRotation(FVector(Found[Number].ImpactPoint) + Back * OffCm - FVector(0.f, 0.f, 25.f), (-Back).Rotation(), false, nullptr, ETeleportType::TeleportPhysics);
		if (GetController())
		{
			GetController()->SetControlRotation((-Back).Rotation());
		}
		UE_LOG(LogAedir, Display, TEXT("[FaceSolid] before %s"), *Found[Number].GetActor()->GetName());
	}
}

void AAedirPlayerCharacter::PlaceWall(float AheadCm)
{
	RunDevCommand(TEXT("PlaceWall"), FString::SanitizeFloat(AheadCm), false);
}

void AAedirPlayerCharacter::FaceTree(float AwayCm, float OffDegrees)
{
	RunDevCommand(TEXT("FaceTree"), FString::Printf(TEXT("%f %f"), AwayCm, OffDegrees), false);
}

void AAedirPlayerCharacter::FallTest(float HeightCm)
{
	RunDevCommand(TEXT("FallTest"), FString::Printf(TEXT("%f"), HeightCm), true);
}

void AAedirPlayerCharacter::ToggleConsole()
{
	if (ConsoleWidget.IsValid())
	{
		CloseConsole();
		return;
	}

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController || !IsLocallyControlled() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}

	ConsoleWidget = SNew(SAedirConsole)
		.OnCommand(FAedirConsoleCommand::CreateUObject(this, &AAedirPlayerCharacter::RunConsoleLine))
		.OnPick(FAedirConsolePick::CreateUObject(this, &AAedirPlayerCharacter::HandleConsolePick))
		.OnClose(FSimpleDelegate::CreateUObject(this, &AAedirPlayerCharacter::CloseConsole));
	GEngine->GameViewport->AddViewportWidgetContent(ConsoleWidget.ToSharedRef(), 90);

	ConsoleReportHandle = UAedirDevTools::OnReported().AddLambda([this](const FString& Message)
	{
		if (ConsoleWidget.IsValid())
		{
			ConsoleWidget->AddLogLine(Message, FLinearColor(0.6f, 1.f, 0.7f, 1.f));
		}
	});

	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(ConsoleWidget);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	InputMode.SetHideCursorDuringCapture(false);
	PlayerController->SetInputMode(InputMode);
	PlayerController->SetShowMouseCursor(true);
	ConsoleWidget->FocusInput();
	RefreshConsoleSelection();

	// Alone in the world, everything waits. With others there it goes on.
	bConsolePaused = GetWorld()->GetNetMode() == NM_Standalone && PlayerController->SetPause(true);
}

void AAedirPlayerCharacter::RunConsoleLine(const FString& Line)
{
	if (AedirConsoleCommands::IsCommand(Line))
	{
		const AActor* Selected = SelectedEntity.Get();
		const FString Full = AedirConsoleCommands::TakesReference(Line) && Selected ? FString::Printf(TEXT("%s %08X"), *Line.TrimEnd(), AedirEntities::RefIdOfActor(Selected)) : Line;
		if (HasAuthority())
		{
			AedirConsoleCommands::Run(this, Full);
		}
		else
		{
			ServerConsoleLine(Full);
		}
		if (Selected && !IsValid(SelectedEntity.Get()))
		{
			SelectedEntity.Reset();
		}
		RefreshConsoleSelection();
		return;
	}

	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		const FString Output = PlayerController->ConsoleCommand(Line, false);
		if (!Output.IsEmpty() && ConsoleWidget.IsValid())
		{
			ConsoleWidget->AddLogLine(Output);
		}
	}
}

void AAedirPlayerCharacter::ServerConsoleLine_Implementation(const FString& Line)
{
	AedirConsoleCommands::Run(this, Line);
}

void AAedirPlayerCharacter::HandleConsolePick(const FVector2D& ViewportPixel)
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	FVector Origin;
	FVector Direction;
	AActor* Picked = nullptr;
	if (PlayerController && PlayerController->DeprojectScreenPositionToWorld(ViewportPixel.X, ViewportPixel.Y, Origin, Direction))
	{
		FCollisionObjectQueryParams Objects;
		Objects.AddObjectTypesToQuery(ECC_Pawn);
		Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
		Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
		Objects.AddObjectTypesToQuery(ECC_WorldStatic);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirConsolePick), true, this);
		TArray<FHitResult> Hits;
		GetWorld()->SweepMultiByObjectType(Hits, Origin, Origin + Direction * AedirConsolePickRangeCm, FQuat::Identity, Objects, FCollisionShape::MakeSphere(AedirConsolePickRadiusCm), Params);
		for (const FHitResult& Hit : Hits)
		{
			AActor* Actor = Hit.GetActor();
			if (AedirEntities::RefIdOfActor(Actor) != 0)
			{
				Picked = Actor;
				break;
			}
			// A wall in the way ends the search.
			if (Hit.bBlockingHit && Hit.Component.IsValid() && Hit.Component->GetCollisionObjectType() == ECC_WorldStatic)
			{
				break;
			}
		}
	}

	// A second click anywhere lets go of what was picked, on something else it takes that instead.
	SelectedEntity = Picked != SelectedEntity.Get() ? Picked : nullptr;
	RefreshConsoleSelection();
}

void AAedirPlayerCharacter::RefreshConsoleSelection()
{
	if (ConsoleWidget.IsValid())
	{
		const AActor* Selected = SelectedEntity.Get();
		const FName Base = AedirEntities::BaseNameOfActor(Selected);
		ConsoleWidget->SetSelection(Selected ? FString::Printf(TEXT("%s    Ref %08X    Base %08X (%s)"), *AedirEntities::DisplayNameOfActor(Selected), AedirEntities::RefIdOfActor(Selected), AedirEntities::BaseIdOfName(Base), *Base.ToString()) : FString());
	}
}

void AAedirPlayerCharacter::Con(const FString& Line)
{
	RunConsoleLine(Line);
}

void AAedirPlayerCharacter::TalkOpenTest(const FString& Name)
{
	for (TActorIterator<AAedirNpc> It(GetWorld()); It; ++It)
	{
		const APlayerController* PlayerController = Cast<APlayerController>(GetController());
		const ULocalPlayer* Local = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
		UAedirMenuSubsystem* Menus = Local ? Local->GetSubsystem<UAedirMenuSubsystem>() : nullptr;
		if (Menus && It->NpcName.ToString().Contains(Name))
		{
			Menus->OpenDialogue(*It);
			return;
		}
	}
}

void AAedirPlayerCharacter::LandInfo()
{
	// Which material each piece of the land draws with, by its class.
	int32 Shown = 0;
	for (TActorIterator<AActor> It(GetWorld()); It && Shown < 6; ++It)
	{
		if (!It->GetClass()->GetName().Contains(TEXT("Landscape")))
		{
			continue;
		}
		TArray<UPrimitiveComponent*> Parts;
		It->GetComponents<UPrimitiveComponent>(Parts);
		for (UPrimitiveComponent* Part : Parts)
		{
			UMaterialInterface* Material = Part->GetMaterial(0);
			UE_LOG(LogTemp, Display, TEXT("[Land] %s %s %s material %s parent %s"), *It->GetClass()->GetName(), *Part->GetClass()->GetName(), *Part->GetName(), *GetNameSafe(Material), *GetNameSafe(Material ? Material->GetMaterial() : nullptr));
			TArray<UMaterialInterface*> Used;
			Part->GetUsedMaterials(Used);
			for (UMaterialInterface* Each : Used)
			{
				const FMaterialResource* Resource = Each ? Each->GetMaterialResource(GMaxRHIShaderPlatform) : nullptr;
				const UMaterialInstance* Instance = Cast<UMaterialInstance>(Each);
				UE_LOG(LogTemp, Display, TEXT("[Land]   uses %s (%s) finished %d errors %d permutation %d landscape %d shadermap %d"), *GetNameSafe(Each), Each ? *Each->GetClass()->GetName() : TEXT("-"), Resource ? Resource->IsCompilationFinished() : -1, Resource ? Resource->GetCompileErrors().Num() : -1,
					Instance ? (int32)Instance->bHasStaticPermutationResource : -1, Resource ? (int32)Resource->IsUsedWithLandscape() : -1, Resource ? (int32)(Resource->GetGameThreadShaderMap() != nullptr) : -1);
				if (Resource)
				{
					for (const FString& Error : Resource->GetCompileErrors())
					{
						UE_LOG(LogTemp, Display, TEXT("[Land]     %s"), *Error.Left(300));
					}
				}
			}
			if (++Shown >= 6)
			{
				break;
			}
		}
	}
}

void AAedirPlayerCharacter::FoliageInfo()
{
	if (const UAedirFoliageSubsystem* Foliage = GetWorld()->GetSubsystem<UAedirFoliageSubsystem>())
	{
		UE_LOG(LogTemp, Display, TEXT("[Foliage] %d planted, %d crushed"), Foliage->GetInstanceCount(), Foliage->GetCrushedCount());
	}
}

void AAedirPlayerCharacter::FxTest(const FString& Path, float Scale)
{
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, *Path);
	// The fist's own dust puff, at that strength.
	if (Path == TEXT("dust"))
	{
		AAedirDustPuff::Spawn(GetWorld(), GetActorLocation() + GetActorForwardVector() * 60.f + FVector(0.f, 0.f, 50.f), -GetActorForwardVector(), Scale);
		return;
	}
	UE_LOG(LogTemp, Display, TEXT("[Fx] %s: %d"), *Path, System ? 1 : 0);
	if (System)
	{
		UNiagaraFunctionLibrary::SpawnSystemAtLocation(this, System, GetActorLocation() + GetActorForwardVector() * 120.f + FVector(0.f, 0.f, 40.f), GetActorForwardVector().Rotation(), FVector(Scale));
	}
}

void AAedirPlayerCharacter::MeshSheet(const FString& Folder)
{
	TArray<FAssetData> Assets;
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	Registry.ScanPathsSynchronous({ Folder }, true);
	Registry.GetAssetsByPath(FName(*Folder), Assets, true);
	FVector Where = GetActorLocation() + GetActorForwardVector() * 300.f;
	const FVector Step = GetActorRightVector() * 45.f;
	Where -= Step * (Assets.Num() / 2);
	for (const FAssetData& Asset : Assets)
	{
		UStaticMesh* Model = Cast<UStaticMesh>(Asset.GetAsset());
		if (!Model)
		{
			continue;
		}
		const FBox Box = Model->GetBoundingBox();
		AStaticMeshActor* Actor = GetWorld()->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Where - Box.GetCenter(), FRotator::ZeroRotator);
		Actor->SetMobility(EComponentMobility::Movable);
		Actor->GetStaticMeshComponent()->SetStaticMesh(Model);
		UE_LOG(LogTemp, Display, TEXT("[Model] %s size %s center %s tris %d material %s"), *Model->GetName(), *Box.GetSize().ToCompactString(), *Box.GetCenter().ToCompactString(), Model->GetNumTriangles(0), *GetNameSafe(Model->GetMaterial(0)));
		Where += Step;
	}
}

void AAedirPlayerCharacter::LookTo(float Yaw, float Pitch)
{
	if (AController* MyController = GetController())
	{
		MyController->SetControlRotation(FRotator(Pitch, GetActorRotation().Yaw + Yaw, 0.f));
		// As if the mouse had turned it.
		LastLookInputSeconds = 0.f;
	}
}

void AAedirPlayerCharacter::GuardKey(int32 RightHand, int32 Down)
{
	if (Combat)
	{
		Combat->SetGuard(RightHand != 0 ? EAedirHand::Right : EAedirHand::Left, Down != 0);
	}
}

void AAedirPlayerCharacter::PrecipInfo()
{
	if (const UAedirPrecipitationSubsystem* Precip = GetWorld()->GetSubsystem<UAedirPrecipitationSubsystem>())
	{
		UE_LOG(LogTemp, Display, TEXT("[Precip] rain %d snow %d"), Precip->GetActiveRain(), Precip->GetActiveSnow());
	}
}

void AAedirPlayerCharacter::ConOpen()
{
	ToggleConsole();
}

void AAedirPlayerCharacter::ConPick(float ShareX, float ShareY)
{
	int32 SizeX = 0;
	int32 SizeY = 0;
	if (const APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		PlayerController->GetViewportSize(SizeX, SizeY);
	}
	HandleConsolePick(FVector2D(SizeX * ShareX, SizeY * ShareY));
	const AActor* Selected = SelectedEntity.Get();
	UE_LOG(LogTemp, Display, TEXT("[Console] selected %s ref %08X"), *AedirEntities::DisplayNameOfActor(Selected), AedirEntities::RefIdOfActor(Selected));
}

void AAedirPlayerCharacter::MouthTest(int32 RightHand, int32 Hold)
{
	const EAedirHand Hand = RightHand != 0 ? EAedirHand::Right : EAedirHand::Left;
	if (Hold != 0)
	{
		HandleHandPressed(Hand);
	}
	else
	{
		HandleHandReleased(Hand);
	}
}

void AAedirPlayerCharacter::PackDrawTest(int32 RightHand)
{
	if (Interaction)
	{
		Interaction->DrawFromBackpack(0, RightHand != 0 ? EAedirHand::Right : EAedirHand::Left);
	}
}

void AAedirPlayerCharacter::NeedInfo()
{
	if (Stats && Interaction)
	{
		const AAedirItemActor* Right = Interaction->GetHeldItem(EAedirHand::Right);
		const AAedirItemActor* Left = Interaction->GetHeldItem(EAedirHand::Left);
		const USkeletalMeshComponent* BodyMesh = GetMesh();
		const FVector Head = BodyMesh->GetBoneLocation(FName(TEXT("head")));
		UE_LOG(LogTemp, Display, TEXT("[Need] hunger %.1f thirst %.1f stamina %.1f/%.1f regen %.2f athletics %.0f pack %d right %s left %s item to head %.1f up %.2f"), Stats->GetHunger(), Stats->GetThirst(), Stats->GetStamina(), Stats->GetMaxStamina(), Stats->GetStaminaRegenRate(), Stats->Athletism, Interaction->GetBackpackItemsCopy().Num(), Right ? *Right->ItemName.ToString() : TEXT("-"), Left ? *Left->ItemName.ToString() : TEXT("-"), Right ? FVector::Dist(Right->GetBoundsCenterWorld(), Head) : 0.f, Right ? Right->GetActorForwardVector().Z : 0.f);
	}
}

void AAedirPlayerCharacter::CloseConsole()
{
	if (!ConsoleWidget.IsValid())
	{
		return;
	}

	UAedirDevTools::OnReported().Remove(ConsoleReportHandle);
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(ConsoleWidget.ToSharedRef());
	}
	ConsoleWidget.Reset();

	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		PlayerController->SetShowMouseCursor(false);
		PlayerController->SetInputMode(FInputModeGameOnly());
		if (bConsolePaused)
		{
			PlayerController->SetPause(false);
		}
	}
	bConsolePaused = false;
	SelectedEntity.Reset();
}

void AAedirPlayerCharacter::RunDevCommand(const FString& Command, const FString& Args, bool bRunOnServer)
{
	if (bRunOnServer && !HasAuthority())
	{
		ServerDevCommand(Command, Args);
		return;
	}

	UAedirDevTools::Execute(this, Command, Args);
}

void AAedirPlayerCharacter::ServerDevCommand_Implementation(const FString& Command, const FString& Args)
{
	UAedirDevTools::Execute(this, Command, Args);
}

void AAedirPlayerCharacter::DrawDebugBody()
{
	const UWorld* World = GetWorld();
	const USkeletalMeshComponent* BodyMesh = GetMesh();
	if (!World || !BodyMesh || !Balance || !Combat || !Interaction)
	{
		return;
	}

	const FVector CenterOfMass = Balance->GetCenterOfMassWorld();
	DrawDebugSphere(World, CenterOfMass, 7.f, 12, FColor::Yellow, false, 0.f);

	const FVector HeadLocation = GetActorLocation() + FVector(0.f, 0.f, 110.f);
	DrawDebugString(World, HeadLocation, FString::Printf(TEXT("Margin %.1f cm  Balance %.2f"), Balance->GetSupportMargin(), Balance->GetBalance()), nullptr, FColor::White, 0.f, true);

	for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
	{
		const FColor HandColor = Hand == EAedirHand::Left ? FColor::Cyan : FColor::Green;
		const FName HandBone = Hand == EAedirHand::Left ? Interaction->LeftHandBone : Interaction->RightHandBone;
		const FVector HandLocation = BodyMesh->GetBoneLocation(HandBone);
		DrawDebugSphere(World, HandLocation, 4.f, 8, HandColor, false, 0.f);

		FVector SwingTarget = FVector::ZeroVector;
		float SwingAlpha = 0.f;
		if (Combat->GetSwingPose(Hand, SwingTarget, SwingAlpha))
		{
			DrawDebugSphere(World, SwingTarget, 4.f, 8, FColor::Magenta, false, 0.f);
		}

		const FVector Tip = Combat->GetTipWorld(Hand);
		DrawDebugLine(World, HandLocation, Tip, HandColor, false, 0.f, 0, 1.f);
		DrawDebugSphere(World, Tip, 3.f, 8, FColor::Red, false, 0.f);
	}
}


