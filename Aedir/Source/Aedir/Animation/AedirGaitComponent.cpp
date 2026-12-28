#include "Animation/AedirGaitComponent.h"
#include "Aedir.h"
#include "AnimationRuntime.h"
#include "HAL/IConsoleManager.h"
#include "Fists/AedirFistArms.h"

#include "Components/CapsuleComponent.h"
#include "Combat/AedirCombatComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirGestureComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "EngineUtils.h"
#include "Npc/AedirNpc.h"
#include "Animation/AedirProceduralAnimInstance.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameStateBase.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Items/AedirItemTypes.h"
#include "Movement/AedirCharacterMovementComponent.h"
#include "Algo/AnyOf.h"
#include "Misc/ScopeExit.h"
#include "Player/AedirPlayerCharacter.h"
#include "Physics/AedirBalanceComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "Physics/AedirBodyControlComponent.h"
#include "Physics/AedirPhysicsControl.h"
#include "Wounds/AedirWoundComponent.h"

namespace
{
	// Dev: a block to walk on, tagged so that aedir.ClearPlaced takes it away again. Its middle, turn and size in cm.
	void AedirPlaceBlock(UWorld* World, const FVector& Middle, const FRotator& Turn, const FVector& Size, const TCHAR* Shape)
	{
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, Shape);
		AStaticMeshActor* Block = Mesh ? World->SpawnActor<AStaticMeshActor>(Middle, Turn) : nullptr;
		if (!Block)
		{
			return;
		}
		Block->Tags.Add(TEXT("AedirPlaced"));
		Block->GetStaticMeshComponent()->SetMobility(EComponentMobility::Movable);
		Block->GetStaticMeshComponent()->SetStaticMesh(Mesh);
		Block->SetActorScale3D(Size / 100.0);
		Block->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
	}
	// The ground this far ahead of the player, and which way the player faces.
	bool AedirGroundAhead(const UWorld* World, float Ahead, FVector& OutGround, FVector& OutWay)
	{
		const APlayerController* Viewer = World ? World->GetFirstPlayerController() : nullptr;
		const ACharacter* Player = Viewer ? Viewer->GetCharacter() : nullptr;
		if (!Player)
		{
			return false;
		}
		OutWay = Player->GetActorForwardVector().GetSafeNormal2D();
		const FVector Over = Player->GetActorLocation() + OutWay * Ahead;
		const FCollisionQueryParams Params(FName(TEXT("AedirPlaceBlock")), false, Player);
		FHitResult Ground;
		if (!World->LineTraceSingleByChannel(Ground, Over + FVector(0.0, 0.0, 150.0), Over - FVector(0.0, 0.0, 400.0), ECC_Visibility, Params))
		{
			return false;
		}
		OutGround = Ground.ImpactPoint;
		return true;
	}
	FAutoConsoleCommandWithWorldAndArgs GAedirPlaceSlope(TEXT("aedir.PlaceSlope"), TEXT("A slope up ahead of the player and a flat top after it: <ahead cm> <degrees> <length cm>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FVector Ground;
			FVector Way;
			if (Args.Num() < 3 || !AedirGroundAhead(World, FCString::Atof(*Args[0]), Ground, Way))
			{
				return;
			}
			const double Degrees = FCString::Atof(*Args[1]);
			const double Length = FCString::Atof(*Args[2]);
			FRotator Turn = Way.Rotation();
			Turn.Pitch = Degrees;
			const FVector Along = Turn.RotateVector(FVector::ForwardVector);
			const FVector Up = Turn.RotateVector(FVector::UpVector);
			AedirPlaceBlock(World, Ground + Along * (Length * 0.5) - Up * 10.0, Turn, FVector(Length, 300.0, 20.0), TEXT("/Engine/BasicShapes/Cube.Cube"));
			AedirPlaceBlock(World, Ground + Along * Length + Way * 200.0 - FVector(0.0, 0.0, 10.0), Way.Rotation(), FVector(400.0, 300.0, 20.0), TEXT("/Engine/BasicShapes/Cube.Cube"));
		}));
	FAutoConsoleCommandWithWorldAndArgs GAedirPlaceStairs(TEXT("aedir.PlaceStairs"), TEXT("Stairs up ahead of the player: <ahead cm> <rise cm> <tread cm> <steps>."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FVector Ground;
			FVector Way;
			if (Args.Num() < 4 || !AedirGroundAhead(World, FCString::Atof(*Args[0]), Ground, Way))
			{
				return;
			}
			const double Rise = FCString::Atof(*Args[1]);
			const double Tread = FCString::Atof(*Args[2]);
			const int32 Steps = FMath::Clamp(FCString::Atoi(*Args[3]), 1, 30);
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				// The last one runs on as a landing.
				const double Deep = Step == Steps - 1 ? Tread + 300.0 : Tread;
				const double High = Rise * (Step + 1) + 30.0;
				AedirPlaceBlock(World, Ground + Way * (Tread * Step + Deep * 0.5) + FVector(0.0, 0.0, Rise * (Step + 1) - High * 0.5), Way.Rotation(), FVector(Deep, 300.0, High), TEXT("/Engine/BasicShapes/Cube.Cube"));
			}
		}));
	FAutoConsoleCommandWithWorldAndArgs GAedirClearPlaced(TEXT("aedir.ClearPlaced"), TEXT("Takes away the stones, slopes and stairs put down for testing."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
			{
				if (It->ActorHasTag(TEXT("AedirPlaced")))
				{
					It->Destroy();
				}
			}
		}));
	// Dev: aedir.PlaceRock <cm ahead of the player> <cm high> [round 0|1] [cm wide]: a low block or a rounded stone to walk over.
	FAutoConsoleCommandWithWorldAndArgs GAedirPlaceRock(TEXT("aedir.PlaceRock"), TEXT("Puts a low stone ahead of the player: <ahead cm> <height cm> [round 0|1] [width cm] [turned degrees] [cm to the right]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			const bool bRound = Args.IsValidIndex(2) && FCString::Atoi(*Args[2]) != 0;
			const float Ahead = Args.Num() > 0 ? FCString::Atof(*Args[0]) : 0.f;
			FVector Ground;
			FVector Way;
			if (Args.Num() < 2 || !AedirGroundAhead(World, Ahead, Ground, Way))
			{
				return;
			}
			const float High = FCString::Atof(*Args[1]);
			const float Wide = Args.IsValidIndex(3) ? FCString::Atof(*Args[3]) : 60.f;
			const float Turned = Args.IsValidIndex(4) ? FCString::Atof(*Args[4]) : 0.f;
			const float Aside = Args.IsValidIndex(5) ? FCString::Atof(*Args[5]) : 0.f;
			// Half in the ground, so its top is that high over it. It does not move when touched.
			AedirPlaceBlock(World, Ground + FVector(-Way.Y, Way.X, 0.0) * Aside, FRotator(0.0, Way.Rotation().Yaw + Turned, 0.0), FVector(Wide, Wide * 2.0, High * 2.0), bRound ? TEXT("/Engine/BasicShapes/Sphere.Sphere") : TEXT("/Engine/BasicShapes/Cube.Cube"));
			UE_LOG(LogAedir, Log, TEXT("[StepOver] a %s stone %.0f cm high, %.0f wide, %.0f cm ahead"), bRound ? TEXT("round") : TEXT("square"), High, Wide, Ahead);
		}));
	TAutoConsoleVariable<int32> CVarAedirFootOffWalls(TEXT("aedir.FootOffWalls"), 0, TEXT("A foot is set only where it can stand, never on or past a wall (1), or wherever the ground is found under its place (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirStepOver(TEXT("aedir.StepOver"), 0, TEXT("Knee-high things are walked onto and over, the body rising with the legs and not with the capsule (1), or as before (0)."));
	TAutoConsoleVariable<int32> CVarAedirStepOverLog(TEXT("aedir.StepOverLog"), 0, TEXT("Logs every step the capsule takes up or down (1 the player, 2 everybody)."));
	TAutoConsoleVariable<int32> CVarAedirFootCheck(TEXT("aedir.FootCheck"), 0, TEXT("Logs every foot set down where none can stand: in a wall, on something steep, too high, too narrow or without room (1)."));
	TAutoConsoleVariable<int32> CVarAedirPainBend(TEXT("aedir.PainBend"), 0, TEXT("The waist folds over a limb cut off or a grave wound of the trunk and eases out slowly (1), or bends a little over any bad wound (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirPainBendLog(TEXT("aedir.PainBendLog"), 0, TEXT("Log every body's pain bend each frame while there is any (1)."));
	TAutoConsoleVariable<int32> CVarAedirStandGather(TEXT("aedir.StandGather"), 1, TEXT("Standing still a while, feet left wide step back to their places (1), or stay up to 14 cm off them (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirLowHipsLog(TEXT("aedir.LowHipsLog"), 0, TEXT("Logs once a second a body standing still with its hips over 5 cm low for over 2 s, and every term that lowers them (1)."));
	// Dev measure (aedir.GaitCostLog 1): time spent on the eyes' search and on ground traces by every gait, logged each second.
	TAutoConsoleVariable<int32> CVarAedirGaitCostLog(TEXT("aedir.GaitCostLog"), 0, TEXT("Log once a second how long every gait spent looking about with its eyes and tracing the ground under its feet (1)."));
	struct FAedirGaitCost
	{
		double EyeSeconds = 0.0;
		double WorstEyeSeconds = 0.0;
		int32 EyeSearches = 0;
		double GroundSeconds = 0.0;
		int32 GroundTraces = 0;
		int32 GroundReused = 0;
		int32 Frames = 0;
		uint64 LastFrame = 0;
		double Since = -1.0;
	};
	FAedirGaitCost GAedirGaitCost;
	void AedirLogGaitCost(const UWorld* World)
	{
		FAedirGaitCost& Cost = GAedirGaitCost;
		if (CVarAedirGaitCostLog.GetValueOnGameThread() == 0 || !World)
		{
			return;
		}
		if (Cost.LastFrame != GFrameCounter)
		{
			Cost.LastFrame = GFrameCounter;
			++Cost.Frames;
		}
		const double Now = World->GetRealTimeSeconds();
		if (Cost.Since < 0.0)
		{
			Cost.Since = Now;
		}
		if (Now - Cost.Since >= 1.0 && Cost.Frames > 0)
		{
			UE_LOG(LogAedir, Log, TEXT("[GaitCost] over %d frames: eyes %d searches, %.3f ms a frame (worst search %.3f ms); ground %.1f traces a frame (%.1f reused), %.3f ms a frame."),
				Cost.Frames, Cost.EyeSearches, Cost.EyeSeconds * 1000.0 / Cost.Frames, Cost.WorstEyeSeconds * 1000.0, static_cast<double>(Cost.GroundTraces) / Cost.Frames,
				static_cast<double>(Cost.GroundReused) / Cost.Frames, Cost.GroundSeconds * 1000.0 / Cost.Frames);
			Cost = FAedirGaitCost();
			Cost.Since = Now;
			Cost.LastFrame = GFrameCounter;
		}
	}

	// Smoothing that gives the same result at any frame rate: the share of the way closed in a frame is 1 - e^(-speed * dt),
	// so ten frames of a tenth of a second close exactly as much as one second's worth (the engine's interp-to is only right
	// for small steps and snaps outright on a long frame). A speed of zero or less goes straight to the target, as there.
	float AedirDtShare(float DeltaTime, float Speed)
	{
		return Speed <= 0.f ? 1.f : 1.f - FMath::Exp(-Speed * FMath::Max(DeltaTime, 0.f));
	}

	float AedirDtInterp(float Current, float Target, float DeltaTime, float Speed)
	{
		return Current + (Target - Current) * AedirDtShare(DeltaTime, Speed);
	}

	FVector AedirDtInterpV(const FVector& Current, const FVector& Target, float DeltaTime, float Speed)
	{
		return Current + (Target - Current) * AedirDtShare(DeltaTime, Speed);
	}

	FVector2D AedirDtInterp2D(const FVector2D& Current, const FVector2D& Target, float DeltaTime, float Speed)
	{
		return Current + (Target - Current) * AedirDtShare(DeltaTime, Speed);
	}

	FRotator AedirDtInterpR(const FRotator& Current, const FRotator& Target, float DeltaTime, float Speed)
	{
		return (Current + (Target - Current).GetNormalized() * AedirDtShare(DeltaTime, Speed)).GetNormalized();
	}

	// Share of its swing left to an arm carrying a weapon.
	constexpr float AedirArmedArmSwingShare = 0.15f;
	constexpr float AedirSwingTwistInterpSpeed = 16.f;
	// A catching step driven at full urgency lands this much further out under the falling body.
	// Of the turn back that keeps the face ahead while the chest turns, the head takes this share and the neck the rest.
	constexpr float AedirHeadKeepsAheadShare = 0.55f;
	// A turn of the chest starts from the hips. A fist adds its weight forward.
	constexpr float AedirSwingPelvisShare = 0.3f;
	constexpr float AedirPunchLeanInterpSpeed = 14.f;
	// Trunk inertia: degrees of lean per cm/s2 of the body's change of speed, the spring that brings it back and how far
	// it may go. Underdamped, so a hard stop rocks the chest forward and back once before it settles.
	constexpr float AedirInertiaDegreesPerAccel = 0.012f;
	constexpr float AedirInertiaSideShare = 0.35f;
	constexpr float AedirInertiaFrequency = 7.5f;
	constexpr float AedirInertiaDamping = 0.8f;
	constexpr float AedirInertiaMaxPitch = 6.f;
	constexpr float AedirInertiaMaxRoll = 3.f;
	constexpr float AedirInertiaAccelSmoothing = 14.f;
	constexpr float AedirInertiaHeadShare = 0.5f;
	// Above this the speed jumped (a teleport, a respawn): no inertia from it.
	constexpr float AedirInertiaMaxAccel = 6000.f;
	// Leaning away from a load in one hand: degrees per kilogram of difference between the hands per point of strength.
	constexpr float AedirLoadRollPerRatio = 7.f;
	constexpr float AedirLoadRollMax = 8.f;
	constexpr float AedirLoadRollInterpSpeed = 3.f;
	// The hand eases into and out of holding an item, it does not jump when the item comes or goes.
	constexpr float AedirWeaponAimFadeSeconds = 0.2f;
	constexpr float AedirWristLooseDegrees = 28.f;
	constexpr float AedirWristFirmDegrees = 40.f;
	constexpr float AedirWristHeldOutDegrees = 12.f;
	constexpr float AedirRestPhaseMin = 0.4f;
	constexpr float AedirRestPhaseMax = 0.5f;
	constexpr float AedirRestCatchUpCyclesPerSecond = 2.f;
	constexpr float AedirMinStrideLength = 10.f;
	constexpr float AedirStepHeightClearance = 4.f;
	constexpr float AedirMinStepTriggerCm = 14.f;
	// Setting off from standing: from this speed, below this share of the walking speed, and once the feet are this far behind.
	constexpr float AedirSetOffMinSpeed = 4.f;
	constexpr float AedirSetOffMaxWalkShare = 0.6f;
	constexpr float AedirSetOffStepTriggerCm = 1.5f;
	constexpr float AedirSetOffStandSeconds = 0.25f;
	constexpr float AedirTurnStepTriggerCm = 10.f;
	constexpr float AedirRestStepTriggerCm = 14.f;
	// Moving with both feet down, the foot further from its place than the other by this much is the next to step.
	constexpr float AedirTrailingFootFirstCm = 12.f;
	constexpr float AedirOutOfTurnStepShare = 1.4f;
	constexpr float AedirMinStepSeconds = 0.14f;
	constexpr float AedirMaxStepSeconds = 0.38f;
	constexpr float AedirLandingOverlapStart = 0.75f;
	constexpr float AedirOverlapMinWalkShare = 1.f;
	constexpr float AedirLandingOverlapShare = 1.15f;
	constexpr float AedirLandingLeadSeconds = 0.03f;
	constexpr float AedirPlaceStepSeconds = 0.32f;
	constexpr float AedirPhaseCorrectionSpeed = 10.f;
	constexpr float AedirReachHipHingeShare = 0.5f;
	constexpr float AedirFootDropLiftLimit = 0.25f;
	constexpr float AedirLegComfortShare = 0.995f;
	constexpr float AedirFootDropWalkMaxCm = 16.f;
	constexpr float AedirFootDropRunMaxCm = 6.f;
	constexpr float AedirStairMinSpeedScale = 0.6f;
	constexpr float AedirFootDropDownSpeed = 7.f;
	constexpr float AedirFootDropUpSpeed = 2.5f;
	constexpr float AedirMinGaitCyclesPerSecond = 0.5f;
	constexpr float AedirSlowStrideMinScale = 0.8f;
	constexpr float JumpWindupPeakAt = 0.6f;
	constexpr float AirFootTuckCm = 14.f;
	constexpr float AirLegTuckLift = 0.35f;
	constexpr float FootLeashTriggerShare = 1.25f;
	constexpr float FootLeashMinCm = 36.f;
	// A running foot pushes off further behind the body than it landed ahead.
	constexpr float RunTrailShare = 1.14f;
	constexpr float AedirRunBlendInterpSpeed = 6.f;
	constexpr float AedirMovingBounceFrequency = 2.f;

	float WrapUnit(float Value)
	{
		return Value - FMath::Floor(Value);
	}

	void QueryReachPose(const UAedirInteractionComponent* Interaction, EAedirHand Hand, FVector& OutTargetWorld, float& OutAlpha)
	{
		FVector TargetWorld = FVector::ZeroVector;
		float Alpha = 0.f;
		const bool bReaching = Interaction && Interaction->GetReachPose(Hand, TargetWorld, Alpha);

		OutTargetWorld = bReaching ? TargetWorld : FVector::ZeroVector;
		OutAlpha = bReaching ? FMath::Clamp(Alpha, 0.f, 1.f) : 0.f;
	}

	// Accumulates arm targets from the lowest priority up. Each higher priority target blends over the result so far.
	struct FAedirArmTargetBlend
	{
		FVector Target = FVector::ZeroVector;
		float Alpha = 0.f;

		void Apply(const FVector& HigherTarget, float HigherAlpha)
		{
			if (HigherAlpha <= KINDA_SMALL_NUMBER)
			{
				return;
			}

			const float Weight = FMath::Clamp(HigherAlpha, 0.f, 1.f);
			Target = Alpha > KINDA_SMALL_NUMBER ? FMath::Lerp(Target, HigherTarget, Weight) : HigherTarget;
			Alpha = FMath::Max(Alpha, Weight);
		}
	};
}

UAedirGaitComponent::UAedirGaitComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UAedirGaitComponent::FillFistArms(const UAedirInteractionComponent* Interaction)
{
	if (const UAedirFistArms* Fists = CreatureOwner->FindComponentByClass<UAedirFistArms>())
	{
		Fists->GetArm(EAedirHand::Left, GaitState.FistArmHandWorld[0], GaitState.FistArmElbowWorld[0], GaitState.FistArmAlpha[0]);
		Fists->GetArm(EAedirHand::Right, GaitState.FistArmHandWorld[1], GaitState.FistArmElbowWorld[1], GaitState.FistArmAlpha[1]);
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			if (Interaction && Interaction->IsHoldingBody(Slot == 0 ? EAedirHand::Left : EAedirHand::Right))
			{
				GaitState.FistArmAlpha[Slot] = 0.f;
			}
		}
		// A hand that points or is held up is no fist.
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			GaitState.FistArmAlpha[Slot] *= 1.f - FMath::Clamp(GestureHold[Slot], 0.f, 1.f);
		}
		// Stopped against something, a fist's place is drawn back to just ahead of the hand, so the arm presses on what holds
		// it rather than its muscles pulling ever harder until the hand or the blade in it is forced through.
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			const FName HandBone = Slot == 0 ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
			const FBodyInstance* HandBody = BodyMesh ? BodyMesh->GetBodyInstance(HandBone) : nullptr;
			FVector Wanted = FVector::ZeroVector;
			const EAedirHand PressHand = Slot == 0 ? EAedirHand::Left : EAedirHand::Right;
			const bool bAgainst = (CreatureOwner->Balance && CreatureOwner->Balance->IsArmAgainstSomething(Slot))
				|| (CreatureOwner->Combat && CreatureOwner->Combat->HasHeldTouchedWithin(PressHand, FistPressTouchSeconds));
			if (bAgainst && HandBody && HandBody->IsValidBodyInstance() && HandBody->IsInstanceSimulatingPhysics() && GaitState.FistArmAlpha[Slot] > 0.f)
			{
				const FVector Hand = BodyMesh->GetBoneLocation(HandBone);
				const FVector Ahead = GaitState.FistArmHandWorld[Slot] - Hand;
				const float Over = static_cast<float>(Ahead.Size()) - FistPressAheadCm;
				const float Speed = static_cast<float>((HandBody->GetUnrealWorldVelocity() - CreatureOwner->GetVelocity()).Size());
				const float Still = 1.f - FMath::SmoothStep(static_cast<float>(FistPressStillCmPerSecMinMax.X), static_cast<float>(FMath::Max(FistPressStillCmPerSecMinMax.Y, FistPressStillCmPerSecMinMax.X + 1.0)), Speed);
				Wanted = Over > 0.f ? -Ahead.GetSafeNormal() * (Over * Still) : FVector::ZeroVector;
			}
			FistHeldBack[Slot] = AedirDtInterpV(FistHeldBack[Slot], Wanted, GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f, FistPressRate);
			GaitState.FistArmHandWorld[Slot] += FistHeldBack[Slot];
			GaitState.FistArmElbowWorld[Slot] += FistHeldBack[Slot] * 0.5f;
		}
		GaitState.FistArmTurn[0] = Fists->GetFistTurn(EAedirHand::Left);
		GaitState.FistArmTurn[1] = Fists->GetFistTurn(EAedirHand::Right);
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			const EAedirHand ArmHand = Slot == 0 ? EAedirHand::Left : EAedirHand::Right;
			const AAedirItemActor* Blade = Interaction ? Interaction->GetHeldItem(ArmHand) : nullptr;
			GaitState.FistArmArmed[Slot] = Fists->IsArmed(ArmHand) && Blade && Blade->GetRootComponent();
			GaitState.FistArmBladeAhead[Slot] = Fists->GetBladeAhead(ArmHand);
			GaitState.FistArmBladeAim[Slot] = Fists->GetBladeAim(ArmHand);
			GaitState.FistArmBladeWristUp[Slot] = Fists->GetBladeWristUp(ArmHand);
			GaitState.FistArmBladeLean[Slot] = Fists->GetBladeLean(ArmHand);
			GaitState.FistArmBladeAimWay[Slot] = Fists->GetBladeAimWay(ArmHand);
			GaitState.FistArmBladeFlat[Slot] = Fists->GetBladeFlat(ArmHand);
			GaitState.FistArmItemInHand[Slot] = GaitState.FistArmArmed[Slot] ? Blade->GetRootComponent()->GetRelativeTransform().GetRotation() : FQuat::Identity;
			GaitState.FistArmItemPlace[Slot] = GaitState.FistArmArmed[Slot] ? Blade->GetRootComponent()->GetRelativeTransform().GetLocation() : FVector::ZeroVector;
			{
				const USkeletalMeshComponent* HandBody = BodyMesh;
				const FName HandBone = Slot == 0 ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
				GaitState.FistArmBladeMiddleInHand[Slot] = GaitState.FistArmArmed[Slot] && HandBody && HandBody->GetBoneIndex(HandBone) != INDEX_NONE
					? HandBody->GetBoneTransform(HandBody->GetBoneIndex(HandBone)).InverseTransformPosition(Blade->GetGripWorld() + Blade->GetActorForwardVector() * (Blade->GetWeaponLength() * 0.6f))
					: FVector::ZeroVector;
			}
			// An axe or a halberd leads with its bit as a sword with an edge.
			GaitState.FistArmItemFlat[Slot] = GaitState.FistArmArmed[Slot] && (!Blade->IsHafted() || Fists->LeadsHaftedEdge()) ? Blade->GetFlatAxisLocal() : FVector::ZeroVector;
			GaitState.FistArmItemBit[Slot] = GaitState.FistArmArmed[Slot] && Fists->LeadsHaftedEdge() ? UAedirFistArms::GetBitAxisLocal(Blade) : FVector::ZeroVector;
		}
		GaitState.FistArmGripAlpha = GaitState.FistArmArmed[1] ? Fists->GetGripAlpha() : 0.f;
		GaitState.FistArmEdgeLeadMaxDegrees = Fists->BladeEdgeLeadMaxDegrees;
		GaitState.FistArmFlatRollMostDegrees = Fists->BladeFlatCutRollMostDegrees;
		GaitState.FistArmFlatRollHz = Fists->BladeFlatCutRollHz;
		GaitState.FistArmEdgeLeadSpeedMinMax = Fists->BladeEdgeLeadSpeedMinMax;
		GaitState.FistArmEdgeLeadRate = Fists->BladeEdgeLeadRate;
		GaitState.FistArmEdgeLeadMaxDegreesPerSecond = Fists->BladeEdgeLeadMaxDegreesPerSecond;
		GaitState.FistArmBitFirstMostDegrees = Fists->HaftedBitFirstMostDegrees;
		GaitState.FistArmCaught[0] = Fists->IsBladeCaught() && Fists->GetCaughtSlot() == 0;
		GaitState.FistArmCaught[1] = Fists->IsBladeCaught() && Fists->GetCaughtSlot() == 1;
		GaitState.FistArmCaughtWristHold[0] = Fists->GetCaughtWristHold(0);
		GaitState.FistArmCaughtWristHold[1] = Fists->GetCaughtWristHold(1);
		const AAedirItemActor* RightBlade = Interaction ? Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
		GaitState.FistArmGripGapCm = Fists->GetGripGapCm(RightBlade);
		GaitState.FistArmBladeUpShare = Fists->BladeGuardUpShare;
		// A haft held low and long in both hands is laid along its line by the wrists as far as they go.
		GaitState.FistArmBladeBendDegrees = FMath::Lerp(Fists->BladeWristBendDegrees, Fists->PoleGuardWristBendDegrees, Fists->GetPoleGuard());
		GaitState.FistArmBladeSideDegrees = Fists->BladeWristSideDegrees;
		GaitState.FistArmElbowFreeDegrees = Fists->ElbowHingeFreeDegrees;
		GaitState.FistAlphaLeft = FMath::Max(GaitState.FistAlphaLeft, GaitState.FistArmGripAlpha);
		GaitState.FistAlphaLeft = FMath::Max(GaitState.FistAlphaLeft, GaitState.FistArmAlpha[0]);
		GaitState.FistAlphaRight = FMath::Max(GaitState.FistAlphaRight, GaitState.FistArmAlpha[1]);
	}
}

void UAedirGaitComponent::UpdateDownAwakePose(float DeltaTime, bool bHoisted)
{
	const UAedirStatsComponent* Stats = CreatureOwner->Stats;
	const bool bAwake = !(Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut()));
	float Yaw = 0.f;
	float Pitch = 0.f;
	if (!bAwake)
	{
		DownLook = FVector2D::ZeroVector;
		return;
	}
	// With nothing to look at it looks straight on; the rest of it goes on all the same.
	DownLookAngles(Yaw, Pitch);
	// Lying awake, and getting up as well: the neck, the head and the waist turn to where it looks, as they would standing,
	// and the fists are its own to hold up and throw.
	DownLook.X = AedirDtInterp(DownLook.X, Yaw, DeltaTime, DownLookInterpSpeed);
	DownLook.Y = AedirDtInterp(DownLook.Y, Pitch, DeltaTime, DownLookInterpSpeed);
	const float LookYaw = static_cast<float>(DownLook.X);
	const float LookPitch = static_cast<float>(DownLook.Y);
	GaitState.bDownAwakePose = true;
	GaitState.HeadLookRotation = FRotator(LookPitch * HeadPitchShare, FMath::Clamp(LookYaw * HeadYawScale, -HeadYawLimitDegrees, HeadYawLimitDegrees), 0.f);
	GaitState.NeckLookRotation = FRotator(LookPitch * NeckPitchShare, FMath::Clamp(LookYaw * NeckYawScale, -NeckYawLimitDegrees, NeckYawLimitDegrees), 0.f);
	GaitState.SpineTwistYaw = FMath::Clamp(LookYaw * SpineTwistScale, -SpineTwistLimitDegrees, SpineTwistLimitDegrees) * DownSpineTwistShare;

	// The fists are held, guarded and thrown about the chest as it lies. Their places are taken from the chest as it is to
	// where they would be about a chest standing in the mesh's rest pose, which the pose is worked out for.
	const UAedirInteractionComponent* Interaction = CreatureOwner->FindComponentByClass<UAedirInteractionComponent>();
	FillFistArms(Interaction);
	const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset();
	const int32 Chest = Model ? Model->GetRefSkeleton().FindBoneIndex(TEXT("spine_05")) : INDEX_NONE;
	if (Chest == INDEX_NONE)
	{
		return;
	}
	FTransform ChestNow = BodyMesh->GetBoneTransform(TEXT("spine_05"));
	ChestNow.SetScale3D(FVector::OneVector);
	FTransform ChestStanding = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), Chest) * BodyMesh->GetComponentTransform();
	ChestStanding.SetScale3D(FVector::OneVector);
	// The fists' places are worked out from the shoulders as they lie, in the capsule's upright frame: each is carried by
	// as much as its shoulder is moved from where it lies to where it is on the standing chest.
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const FVector ShoulderLying = BodyMesh->GetBoneLocation(Slot == 1 ? TEXT("upperarm_r") : TEXT("upperarm_l"));
		const FVector Moved = ChestStanding.TransformPosition(ChestNow.InverseTransformPosition(ShoulderLying)) - ShoulderLying;
		GaitState.FistArmHandWorld[Slot] += Moved;
		GaitState.FistArmElbowWorld[Slot] += Moved;
	}
	// A hand held to a hurt place, in the chest's own frame, which the pose carries onto its own chest.
	const FTransform ChestBone = BodyMesh->GetBoneTransform(TEXT("spine_05"));
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		GaitState.ClutchDownAlpha[Slot] = ClutchAlpha[Slot];
		GaitState.ClutchChestLocal[Slot] = ChestBone.InverseTransformPosition(ClutchTarget[Slot]);
		GaitState.ClutchPalmChest[Slot] = ChestBone.InverseTransformVectorNoScale(GaitState.ClutchPalmWorld[Slot]);
		GaitState.ClutchFingersChest[Slot] = ChestBone.InverseTransformVectorNoScale(GaitState.ClutchFingersWorld[Slot]);
		const float Below = static_cast<float>(FVector::DotProduct(BodyMesh->GetBoneLocation(Slot == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r")) - ClutchPlace[Slot], ClutchUp));
		FVector HintIn = FVector::ZeroVector;
		const float Hold = ClutchAlpha[Slot] * ReadClutchElbowHint(Slot, Below, HintIn);
		(Slot == 0 ? GaitState.LeftElbowHint : GaitState.RightElbowHint) = HintIn;
		(Slot == 0 ? GaitState.LeftElbowHintAlpha : GaitState.RightElbowHintAlpha) = Hold;
	}
	ApplyGestureToState();
}

float UAedirGaitComponent::ReadClutchElbowHint(int32 Slot, float Below, FVector& OutHint) const
{
	const float Mirror = Slot == 0 ? 1.f : -1.f;
	const auto Side = [Mirror](const FVector& Left) { return FVector(Left.X, Left.Y * Mirror, Left.Z).GetSafeNormal(); };
	// Below the shoulder the elbow goes out to its own side; from about the shoulder up, down under the hand.
	const float Out = FMath::Clamp((Below + ClutchElbowHintAboveCm) / FMath::Max(ClutchElbowHintFullBelowCm, 1.f), 0.f, 1.f);
	const float High = FMath::Clamp((ClutchElbowHighFromCm - Below) / ClutchElbowHighFullCm, 0.f, 1.f);
	// Across the body (for the left hand, a place to the right of the middle) the elbow comes in before the chest.
	const float Across = FMath::Clamp(static_cast<float>(ClutchPlaceIn[Slot].Y) * Mirror / ClutchElbowAcrossCm, 0.f, 1.f);
	const FVector Down = FMath::Lerp(Side(ClutchElbowHighHint), Side(ClutchElbowAcrossHint), Across).GetSafeNormal();
	const FVector Low = FMath::Lerp(Side(ClutchElbowHint), Side(ClutchElbowFarLowHint), Across).GetSafeNormal();
	OutHint = FMath::Lerp(Low, Down, High).GetSafeNormal();
	return FMath::Lerp(ClutchElbowHintShare, 1.f, Across * (1.f - High)) * FMath::Max(FMath::Lerp(Out, 1.f, Across) * (1.f - High), High);
}

bool UAedirGaitComponent::DownLookAngles(float& OutYaw, float& OutPitch) const
{
	const USkeletalMeshComponent* Mesh = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	const USkeletalMesh* Model = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
	const int32 Chest = Model ? Model->GetRefSkeleton().FindBoneIndex(TEXT("spine_05")) : INDEX_NONE;
	if (Chest == INDEX_NONE)
	{
		return false;
	}
	FVector View = FVector::ZeroVector;
	if (CreatureOwner->IsPlayerControlled())
	{
		View = CreatureOwner->GetControlRotation().Vector();
	}
	else if (CreatureOwner->Combat && CreatureOwner->Combat->GetAITarget())
	{
		View = (CreatureOwner->Combat->GetAITarget()->GetActorLocation() - Mesh->GetBoneLocation(TEXT("head"))).GetSafeNormal();
	}
	else if (bAttentionOn)
	{
		View = (AttentionPoint - Mesh->GetBoneLocation(TEXT("head"))).GetSafeNormal();
	}
	if (View.IsNearlyZero())
	{
		return false;
	}
	// The way it looks, in the chest's own frame as it lies; then where that is for a chest standing in its rest pose, and
	// in the capsule's frame from there.
	const FQuat ChestNow = Mesh->GetBoneQuaternion(TEXT("spine_05"));
	const FQuat ChestRest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), Chest).GetRotation();
	const FVector InMesh = ChestRest.RotateVector(ChestNow.UnrotateVector(View));
	const FVector InActor = CreatureOwner->GetBaseRotationOffset().RotateVector(InMesh);
	OutYaw = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(InActor.Y), static_cast<float>(InActor.X)));
	OutPitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(InActor.Z), static_cast<float>(InActor.Size2D()))), -MaxLookPitchDegrees, MaxLookPitchDegrees);
	return true;
}

float UAedirGaitComponent::WaistWornThicknessCm() const
{
	const UAedirInteractionComponent* Worn = CreatureOwner ? CreatureOwner->Interaction.Get() : nullptr;
	if (!Worn || !Worn->HasWornArmor())
	{
		return 0.f;
	}
	static const FName WaistBones[] = { TEXT("pelvis"), TEXT("spine_01"), TEXT("thigh_l"), TEXT("thigh_r") };
	float Thickness = 0.f;
	for (const AAedirItemActor* Piece : Worn->GetWornItemsCopy())
	{
		if (Piece && Algo::AnyOf(WaistBones, [Piece](const FName& Bone) { return Piece->ArmorBones.Contains(Bone); }))
		{
			Thickness += Piece->ArmorMaterial == EAedirArmorMaterial::Soft ? RunArmSoftWornCm : RunArmHardWornCm;
		}
	}
	return Thickness;
}

void UAedirGaitComponent::LogPlant() const
{
	static IConsoleVariable* PlantLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.PlantLog"));
	const ACharacter* PlantOwner = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* Shown = PlantOwner ? PlantOwner->GetMesh() : nullptr;
	if (!PlantLog || PlantLog->GetInt() == 0 || !Shown || !PlantOwner->IsPlayerControlled() || Shown->GetBoneIndex(TEXT("ball_l")) == INDEX_NONE)
	{
		return;
	}
	const FVector C = PlantOwner->GetActorLocation();
	const auto P = [&](const TCHAR* Bone) { const FVector V = Shown->GetBoneLocation(Bone); return FString::Printf(TEXT("%.2f %.2f %.2f"), V.X, V.Y, V.Z); };
	const auto Roll = [&](const TCHAR* Bone) { return static_cast<float>(Shown->GetBoneQuaternion(Bone).GetAxisY().Z); };
	UE_LOG(LogTemp, Log, TEXT("[Plant] t %.4f cap %.2f %.2f %.2f yaw %.2f speed %.1f | pelvis %s | head %s | L %s ball %s side %.3f | R %s ball %s side %.3f"),
		GetWorld()->GetTimeSeconds(), C.X, C.Y, C.Z, PlantOwner->GetActorRotation().Yaw, PlantOwner->GetVelocity().Size2D(),
		*P(TEXT("pelvis")), *P(TEXT("head")), *P(TEXT("foot_l")), *P(TEXT("ball_l")), Roll(TEXT("foot_l")), *P(TEXT("foot_r")), *P(TEXT("ball_r")), Roll(TEXT("foot_r")));
	// Arms and trunk on a second line: hands, hips and knees for the hand-to-hip gap, the trunk's lean against the facing.
	const FVector Ahead = PlantOwner->GetActorForwardVector().GetSafeNormal2D();
	const FVector Trunk = Shown->GetBoneLocation(TEXT("spine_05")) - Shown->GetBoneLocation(TEXT("pelvis"));
	const float TrunkPitch = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(Trunk, Ahead)), static_cast<float>(Trunk.Z)));
	UE_LOG(LogTemp, Log, TEXT("[PlantArms] t %.4f | hand_l %s | hand_r %s | thigh_l %s | thigh_r %s | calf_l %s | calf_r %s | trunk %.2f lean %.2f out %.2f"),
		GetWorld()->GetTimeSeconds(), *P(TEXT("hand_l")), *P(TEXT("hand_r")), *P(TEXT("thigh_l")), *P(TEXT("thigh_r")), *P(TEXT("calf_l")), *P(TEXT("calf_r")),
		TrunkPitch, GaitState.SpineLeanPitch, FMath::Max(GaitState.RunArmTwistLeft, GaitState.RunArmTwistRight));
	// Where the gait asks the feet to be, to tell its own targets from where the physical body ends up.
	const auto V = [](const FVector& W) { return FString::Printf(TEXT("%.2f %.2f %.2f"), W.X, W.Y, W.Z); };
	UE_LOG(LogTemp, Log, TEXT("[PlantTarget] t %.4f | L %s swing %d lift %.2f | R %s swing %d lift %.2f | hip z %.2f pitch %.2f roll %.2f | preshift %.2f foot %d"),
		GetWorld()->GetTimeSeconds(), *V(GaitState.LeftFootWorld), bSwinging[0] ? 1 : 0, GaitState.LeftFootLift,
		*V(GaitState.RightFootWorld), bSwinging[1] ? 1 : 0, GaitState.RightFootLift, GaitState.HipOffsetZ,
		GaitState.PelvisRotation.Pitch, GaitState.PelvisRotation.Roll, PreShiftShare, PreShiftFoot);
}

void UAedirGaitComponent::UpdateTickOrder()
{
	// Dev switch for side-by-side tests: aedir.GaitBeforePhysics 0 or 1 overrides bGaitBeforePhysics (-1 leaves it).
	static IConsoleVariable* Override = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.GaitBeforePhysics"), -1, TEXT("Override bGaitBeforePhysics (0 or 1; -1 leaves it)."));
	const int32 Forced = Override ? Override->GetInt() : -1;
	const bool bBefore = Forced >= 0 ? Forced > 0 : bGaitBeforePhysics;
	// The muscles' component is made after the body starts: find it once it is there (only needed with the gait first).
	UActorComponent* Muscles = OrderedMuscles.Get();
	if (bBefore && !Muscles && GetOwner())
	{
		Muscles = GetOwner()->FindComponentByClass<UAedirPhysicsControl>();
	}
	if (TickOrderApplied == static_cast<int32>(bBefore) && (!bBefore || Muscles == OrderedMuscles.Get()))
	{
		return;
	}
	if (UActorComponent* Old = OrderedMuscles.Get())
	{
		if (BodyMesh)
		{
			Old->RemoveTickPrerequisiteComponent(BodyMesh);
		}
	}
	OrderedMuscles = nullptr;
	SetTickGroup(bBefore ? TG_PrePhysics : TG_PostPhysics);
	if (bBefore)
	{
		// The capsule moves first, and the balance has its say, then the gait, then the mesh pose, then the muscles read it.
		if (MovementComponent)
		{
			AddTickPrerequisiteComponent(MovementComponent);
		}
		if (BalanceComponent)
		{
			AddTickPrerequisiteComponent(BalanceComponent);
		}
		if (Muscles && BodyMesh)
		{
			Muscles->AddTickPrerequisiteComponent(BodyMesh);
			OrderedMuscles = Muscles;
		}
	}
	else
	{
		if (MovementComponent)
		{
			RemoveTickPrerequisiteComponent(MovementComponent);
		}
		if (BalanceComponent)
		{
			RemoveTickPrerequisiteComponent(BalanceComponent);
		}
	}
	TickOrderApplied = static_cast<int32>(bBefore);
}

void UAedirGaitComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FWorldDelegates::OnWorldPostActorTick.Remove(PlantLogHandle);
	PlantLogHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

void UAedirGaitComponent::BeginPlay()
{
	Super::BeginPlay();

	// Each body blinks and looks about its own way, the same way every time it starts.
	LookChance.Initialize(static_cast<int32>(GetTypeHash(GetNameSafe(GetOwner()))));
	CreatureOwner = Cast<AAedirCreature>(GetOwner());
	if (!CreatureOwner)
	{
		return;
	}

	MovementComponent = Cast<UAedirCharacterMovementComponent>(CreatureOwner->GetCharacterMovement());
	BalanceComponent = CreatureOwner->Balance;
	BodyMesh = CreatureOwner->GetMesh();

	if (BodyMesh)
	{
		// The mesh pose must be evaluated after the gait state of this frame has been computed.
		BodyMesh->AddTickPrerequisiteComponent(this);
	}
}

void UAedirGaitComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	WatchGetUpJumps(DeltaTime);
	UpdateTickOrder();
	AedirLogGaitCost(GetWorld());
	// Dev measure (aedir.PlantLog 1, the player): the shown feet, hips and head in the world every frame, to judge how the
	// feet plant and how smooth the walk is.
	{
		static IConsoleVariable* PlantLog = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.PlantLog"), 0, TEXT("Log the player's shown feet, hips and head every frame (1)."));
		// Dev: hold every frame this many milliseconds longer, to see the walk at a low frame rate where t.MaxFPS is overridden.
		static IConsoleVariable* SlowFrames = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.DevFrameMs"), 0.f, TEXT("Dev: sleep this many milliseconds every frame (0 off)."));
		if (SlowFrames && SlowFrames->GetFloat() > 0.f && Cast<APawn>(GetOwner()) && Cast<APawn>(GetOwner())->IsPlayerControlled())
		{
			FPlatformProcess::Sleep(SlowFrames->GetFloat() * 0.001f);
		}
		// Logged once the whole frame is done (physics and the pose included), whichever side of physics the gait runs on.
		if (PlantLog && PlantLog->GetInt() != 0 && !PlantLogHandle.IsValid() && Cast<APawn>(GetOwner()) && Cast<APawn>(GetOwner())->IsPlayerControlled())
		{
			PlantLogHandle = FWorldDelegates::OnWorldPostActorTick.AddWeakLambda(this, [this](UWorld* TickWorld, ELevelTick, float) { if (TickWorld == GetWorld()) { LogPlant(); } });
		}
	}
	LogMotion();

	if (!CreatureOwner || !MovementComponent || !BodyMesh || DeltaTime <= 0.f)
	{
		return;
	}

	if (BalanceComponent && BalanceComponent->IsRagdoll())
	{
		ResetForRagdoll();
		// Down, a hand round a weapon or a tool is still closed on it, awake or not; a broken arm's hand hangs open.
		if (const UAedirCombatComponent* DownCombat = CreatureOwner->Combat.Get())
		{
			const UAedirWoundComponent* DownWounds = CreatureOwner->Wounds.Get();
			EAedirHand SecondHand = EAedirHand::Left;
			FVector GripPoint;
			FVector GripBlade;
			float GripAlpha = 0.f;
			const bool bTwoHanded = DownCombat->GetSecondaryGrip(SecondHand, GripPoint, GripBlade, GripAlpha);
			for (int32 Slot = 0; Slot < 2; ++Slot)
			{
				const EAedirHand Hand = Slot == 0 ? EAedirHand::Left : EAedirHand::Right;
				const bool bHolds = (CreatureOwner->Interaction && CreatureOwner->Interaction->GetHeldItem(Hand)) || (bTwoHanded && SecondHand == Hand);
				const bool bUseless = DownWounds && DownWounds->HasUselessHand(Slot == 0);
				(Slot == 0 ? GaitState.FistAlphaLeft : GaitState.FistAlphaRight) = bHolds && !bUseless ? FMath::Clamp(DownCombat->GetFistAlpha(Hand), 0.f, 1.f) : 0.f;
			}
			static const IConsoleVariable* GripLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
			if (GripLog && GripLog->GetInt() != 0 && GFrameCounter % 30 == 0)
			{
				// How far the index finger's middle joint is turned from the hand's rest, as the body is drawn.
				const auto Curl = [this](const TCHAR* Finger, const TCHAR* Hand)
				{
					const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset();
					const int32 FingerIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(Finger) : INDEX_NONE;
					const int32 HandIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(Hand) : INDEX_NONE;
					if (FingerIndex == INDEX_NONE || HandIndex == INDEX_NONE)
					{
						return -1.f;
					}
					const FQuat Now = BodyMesh->GetBoneQuaternion(Hand).Inverse() * BodyMesh->GetBoneQuaternion(Finger);
					const FQuat Rest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), HandIndex).GetRotation().Inverse()
						* FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), FingerIndex).GetRotation();
					return FMath::RadiansToDegrees(static_cast<float>(Now.AngularDistance(Rest)));
				};
				UE_LOG(LogAedir, Log, TEXT("[Grip] %s down: hands closed %.2f and %.2f, index fingers turned %.0f and %.0f deg from open"), *GetNameSafe(CreatureOwner), GaitState.FistAlphaLeft, GaitState.FistAlphaRight,
					Curl(TEXT("index_02_l"), TEXT("hand_l")), Curl(TEXT("index_02_r"), TEXT("hand_r")));
			}
		}
		FAedirGetUpStage Stage;
		float Progress = 0.f;
		const bool bHoisted = BalanceComponent->GetHoistStage(Stage, Progress);
		GaitState.HoistPoseShare = bHoisted ? BalanceComponent->GetHoistShare() : 0.f;
		GaitState.LimpBendShare = BalanceComponent->GetLimpBendShare();
		GaitState.HoistHipBend = Stage.HipBend;
		GaitState.HoistKneeBend = Stage.KneeBend;
		GaitState.HoistBackBow = Stage.BackBow;
		GaitState.HoistArmRaise = Stage.ArmRaise;
		GaitState.HoistElbowBend = Stage.ElbowBend;
		GaitState.HoistLeadSide = BalanceComponent->GetHoistLeadSide();
		GaitState.HoistLead = Stage.Lead;
		GaitState.HoistLeadHipBend = Stage.LeadHipBend;
		GaitState.HoistLeadKneeBend = Stage.LeadKneeBend;
		UpdateAttention(DeltaTime);
		UpdateItemGlance(DeltaTime);
		UpdateClutch(DeltaTime, CreatureOwner->Combat, CreatureOwner->Interaction, ChestFrame());
		UpdateDownAwakePose(DeltaTime, bHoisted);
		UpdateFace(DeltaTime, bHoisted);
		bWasDown = true;
		return;
	}
	UpdateAttention(DeltaTime);
	UpdateItemGlance(DeltaTime);
	UpdateFace(DeltaTime, false);

	const FTransform ActorTransform = CreatureOwner->GetActorTransform();
	const float ActorScale = FMath::Max(FMath::Abs(CreatureOwner->GetActorScale3D().X), KINDA_SMALL_NUMBER);
	const FVector ActorLocation = ActorTransform.GetLocation();
	const FVector ActorUp = CreatureOwner->GetActorUpVector();
	const FVector ActorRight2D = CreatureOwner->GetActorRightVector().GetSafeNormal2D();
	const FVector ActorForward2D = CreatureOwner->GetActorForwardVector().GetSafeNormal2D();
	const float CapsuleHalfHeight = CreatureOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float BottomZ = ActorLocation.Z - CapsuleHalfHeight;

	const FVector Velocity = MovementComponent->Velocity;
	const float Speed2D = Velocity.Size2D();
	// Going sideways or back the top speeds are lower, so the legs measure walk and run against that way's own speeds.
	const float WayShare = Speed2D > MovingSpeedThreshold ? FMath::Lerp(1.f, MovementComponent->GetDirectionalSpeedShare(Velocity), FMath::Clamp(DirectionalGaitSpeedShare, 0.f, 1.f)) : 1.f;
	const float MaxGroundSpeed = MovementComponent->WalkSpeed * WayShare * MovementComponent->RunSpeedMultiplier;
	const float SpeedAlpha = MaxGroundSpeed > KINDA_SMALL_NUMBER ? FMath::Clamp(Speed2D / MaxGroundSpeed, 0.f, 1.f) : 0.f;
	// In the air the legs hang and tuck: no stepping, no target search.
	const bool bAirborne = MovementComponent->IsFalling();
	// Setting off: the body is pushed the way it wants to go and has only just begun to move. The first step is taken at once,
	// as a walker leans into it, not once the body has already been carried past its feet.
	const FVector InputAcceleration = MovementComponent->GetCurrentAcceleration();
	const bool bSettingOff = !bAirborne && Speed2D > AedirSetOffMinSpeed && Speed2D < MovementComponent->WalkSpeed * AedirSetOffMaxWalkShare
		&& FVector::DotProduct(InputAcceleration.GetSafeNormal2D(), Velocity.GetSafeNormal2D()) > 0.5f;
	const bool bMoving = !bAirborne && (Speed2D > MovingSpeedThreshold || bSettingOff);
	const bool bTurning = !bAirborne && MovementComponent->IsTurningInPlace();
	// A falling centre of mass requests a stumble step, which also starts a step from standing.
	FVector RecoveryDirection = FVector::ZeroVector;
	float RecoveryUrgency = 0.f;
	const bool bRecovering = !bAirborne && BalanceComponent && BalanceComponent->GetRecoveryStepRequest(RecoveryDirection, RecoveryUrgency);
	const bool bStepping = bMoving || bTurning || bRecovering;

	const UAedirCombatComponent* Combat = CreatureOwner->Combat.Get();
	GaitState.StanceAlpha = AedirDtInterp(GaitState.StanceAlpha, (Combat && Combat->IsInFightStance()) ? 1.f : 0.f, DeltaTime, StanceInterpSpeed);
	const float StanceAlpha = GaitState.StanceAlpha;
	const bool bRightLead = Combat && Combat->IsLeadFootRight();
	{
		const UAedirFistArms* StanceFists = CreatureOwner->FindComponentByClass<UAedirFistArms>();
		const float FistsUp = StanceFists ? FMath::Max(StanceFists->GetRaised(EAedirHand::Left), StanceFists->GetRaised(EAedirHand::Right)) : 0.f;
		FistStanceAlpha = AedirDtInterp(FistStanceAlpha, FistsUp, DeltaTime, StanceInterpSpeed);
	}
	// How far the feet are set one before the other, and the hips and knees sunk: by the fight stance, or the fists' guard.
	const float StaggerAlpha = FMath::Max(StanceAlpha, FistStanceAlpha * FistStanceFootShare);
	GaitState.SpineCurlDegrees = StanceBackCurlDegrees * FMath::Max(StanceAlpha, FistStanceAlpha);
	// Crouched, the body is already low: the stance bends it no further.
	const float SinkAlpha = FMath::Max(StanceAlpha, FistStanceAlpha * FistStanceBendShare) * (1.f - CrouchAlpha);

	// Kick: the rear leg throws the kick while the lead leg holds the body up.
	bool bKickLeftLeg = false;
	FVector KickFootTargetWorld = FVector::ZeroVector;
	float KickAlpha = 0.f;
	const bool bKicking = Combat && Combat->GetKickPose(bKickLeftLeg, KickFootTargetWorld, KickAlpha);
	const int32 KickFoot = bKickLeftLeg ? 0 : 1;

	const FVector LocalDirection = ActorTransform.InverseTransformVectorNoScale(Velocity).GetSafeNormal2D();
	const float BackAlpha = FMath::Clamp(-LocalDirection.X, 0.f, 1.f);
	const float SideAlpha = FMath::Clamp(FMath::Abs(LocalDirection.Y), 0.f, 1.f);
	const float DirectionalStrideScale = FMath::Lerp(1.f, BackStrideScale, BackAlpha) * FMath::Lerp(1.f, SideStrideScale, SideAlpha);

	const float Athletism = CreatureOwner->Stats ? CreatureOwner->Stats->Athletism : 0.f;
	const float AthleticsScale = 1.f + Athletism / FMath::Max(AthleticsStrideDivisor, KINDA_SMALL_NUMBER);
	// The stance shortens walking strides only, running keeps its full stride.
	const float StanceStrideScale = FMath::Lerp(1.f, StanceWalkStrideMultiplier, StanceAlpha * (1.f - RunBlend));
	// The stride follows the absolute speed: a walk keeps the walking stride, only speeds past it blend to the running stride,
	// and slower movement (crouching, backing up) takes shorter steps. SpeedAlpha alone is relative to the top run speed.
	const float WalkSpeedCm = FMath::Max(MovementComponent->WalkSpeed * WayShare, 1.f);
	const float RunSpeedCm = WalkSpeedCm * MovementComponent->RunSpeedMultiplier;
	const float RunMix = FMath::Clamp((Speed2D - WalkSpeedCm) / FMath::Max(RunSpeedCm - WalkSpeedCm, 1.f), 0.f, 1.f);
	// Running sideways or on the diagonal the legs do not open as far as a forward run's: shorter strides across (and the
	// feet set less wide, below), the more so the more sideways and the more of a run.
	const float SideRunAlpha = SideAlpha * RunMix;
	const float SideRunStride = FMath::Lerp(1.f, SideRunStrideScale, SideRunAlpha);
	// Running backward the steps are shorter and quicker (the speed stays the same, so the cadence rises).
	const float BackRunStride = FMath::Lerp(1.f, BackRunStrideScale, BackAlpha * RunMix);
	const float SlowStrideScale = FMath::Max(FMath::Clamp(Speed2D / WalkSpeedCm, AedirSlowStrideMinScale, 1.f), CrouchStrideShare * CrouchAlpha);
	const float StrideLength = FMath::Max(
		FMath::Lerp(StrideWalkCm * SlowStrideScale, StrideRunCm, RunMix) * ActorScale * DirectionalStrideScale * SideRunStride * BackRunStride * AthleticsScale * StairFactor * StanceStrideScale,
		AedirMinStrideLength);
	const float SwingFraction = FMath::Lerp(SwingFractionWalk, SwingFractionRun, RunMix);
	const FVector MoveDirection = bMoving ? Velocity.GetSafeNormal2D() : ActorForward2D;

	// How far ahead of the hip a foot lands. A slowing body only reaches as far as it still travels,
	// so the last step before a stop never aims at a point it cannot get to.
	const float LandingShare = FMath::Lerp(StepLandingShareWalk, StepLandingShareRun, RunMix);
	const float LandingOffsetCm = FMath::Min(StrideLength * LandingShare, Speed2D * LandingReachSeconds);
	// A foot is lifted once the body has carried it as far behind the hip as it landed ahead, so its range stays centred under the body.
	const float StepTriggerCm = FMath::Max(2.f * LandingOffsetCm * FMath::Lerp(1.f, RunTrailShare, RunMix), AedirMinStepTriggerCm * ActorScale);
	const float EffectiveStride = StepTriggerCm / FMath::Max(1.f - SwingFraction, KINDA_SMALL_NUMBER);

	AdvancePhase(DeltaTime, bMoving, bTurning, Speed2D, EffectiveStride);

	FVector LandingLocation[2];
	FVector LandingNormal[2];
	FVector AheadLocation[2];
	FVector HomeLocation[2];

	// Crouching, and bending down for something, set the feet wider apart.
	const UAedirInteractionComponent* WidenInteraction = CreatureOwner->Interaction.Get();
	const float ReachWidenAlpha = FMath::Clamp((WidenInteraction ? WidenInteraction->GetPelvisLowerZ() : 0.f) / ReachLowerMaxCm, 0.f, 1.f);
	const float PostureWidthScale = 1.f + (CrouchFootWidenShare * CrouchAlpha) + (CrouchFootWidenShare * ReachWidenAlpha);
	// Crouched, the stance sets the feet no wider than the crouch does.
	const float StanceWidenStill = FMath::Max(FMath::Lerp(1.f, StanceFootWidthMultiplier, StanceAlpha), FMath::Lerp(1.f, FistStanceWidthMultiplier, FistStanceAlpha));
	// Moving, the stance's widening gives way with the speed: at a run the feet come in under the body.
	const float WidenKept = bMoving ? FMath::Lerp(FMath::Lerp(1.f, StanceWalkWidthShare, FMath::Clamp(Speed2D / WalkSpeedCm, 0.f, 1.f)), StanceRunWidthShare, RunMix) : 1.f;
	const float StanceWiden = 1.f + (StanceWidenStill - 1.f) * WidenKept;
	const float StanceWidthScale = FMath::Lerp(StanceWiden, FMath::Lerp(1.f, StanceWiden, CrouchStanceWidthShare), CrouchAlpha) * PostureWidthScale;
	const float StanceLeadForwardCm = StanceLeadFootForwardCm * StaggerAlpha * ActorScale;
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		const float Side = Foot == 0 ? -1.f : 1.f;
		// Foot 1 is the right foot. The lead foot moves forward, the rear foot back by a share of that.
		const bool bLeadFoot = (Foot == 1) == bRightLead;
		const float StanceForwardCm = StanceLeadForwardCm * (bLeadFoot ? 1.f : -StanceRearFootBackShare);
		// Side-stepping: the foot on the far side crosses in front of the leading foot, which stays behind, so the feet never collide.
		const float StrafeSign = LocalDirection.Y < 0.f ? -1.f : 1.f;
		const float StrafeStaggerCm = bMoving ? -Side * StrafeSign * StrafeFootStaggerCm * SideAlpha * ActorScale : 0.f;
		const float StrafeWidthScale = 1.f + (bMoving ? StrafeFootWidenShare * SideAlpha * FMath::Lerp(1.f, SideRunWidenKeepShare, SideRunAlpha) : 0.f);
		const FVector HomeXY = ActorLocation + ActorRight2D * (Side * HipHalfWidthCm * StanceWidthScale * StrafeWidthScale * ActorScale) + ActorForward2D * (StanceForwardCm + StrafeStaggerCm);
		HomeLocation[Foot] = HomeXY;
		// The body keeps moving while the pose catches up, so the landing leads it by a moment to stay centred under the hip.
		const FVector LandingXY = KeepOffRisers(HomeXY + (bMoving ? MoveDirection * (LandingOffsetCm + Speed2D * AedirLandingLeadSeconds) : FVector::ZeroVector), HomeXY, ActorScale);

		SampleGroundReused(GroundLanding + Foot, LandingXY, BottomZ, LandingLocation[Foot], LandingNormal[Foot]);
		WalkLanding[Foot] = LandingLocation[Foot];

		AheadLocation[Foot] = LandingLocation[Foot];
		if (bMoving)
		{
			FVector AheadNormal;
			SampleGroundReused(GroundAhead + Foot, LandingXY + MoveDirection * (StairProbeDistanceCm * ActorScale), BottomZ, AheadLocation[Foot], AheadNormal);
		}
	}

	if (!bFeetInitialized)
	{
		for (int32 Foot = 0; Foot < 2; ++Foot)
		{
			PlantedContact[Foot] = LandingLocation[Foot];
			PlantedNormal[Foot] = LandingNormal[Foot];
			bSwinging[Foot] = false;
			// Just up off the ground (or off its knees, or as the getting-up moves hand the feet over) it stands where its
			// feet are, and steps on from there: a foot is set down where it is, never moved under the hip in a frame, unless
			// it is further than JustUpFootLeashCm from there.
			if ((bWasDown || bFeetFromAnkles) && BodyMesh->GetBoneIndex(Foot == 0 ? LeftFootBoneName : RightFootBoneName) != INDEX_NONE)
			{
				const FVector Ankle = BodyMesh->GetBoneLocation(Foot == 0 ? LeftFootBoneName : RightFootBoneName);
				FVector Off = Ankle - LandingLocation[Foot];
				Off.Z = 0.f;
				const FVector Kept = LandingLocation[Foot] + Off.GetClampedToMaxSize(JustUpFootLeashCm * ActorScale);
				FVector Under;
				FVector UnderNormal;
				if (SampleGround(FVector(Kept.X, Kept.Y, Ankle.Z), BottomZ, Under, UnderNormal))
				{
					PlantedContact[Foot] = Under;
					PlantedNormal[Foot] = UnderNormal;
				}
			}
		}
		bFeetInitialized = true;
		bFeetFromAnkles = false;
	}

	// A kick needs a planted support leg: a step that is still running lands where the leg stands.
	if (bKicking)
	{
		for (int32 Foot = 0; Foot < 2; ++Foot)
		{
			if (bSwinging[Foot])
			{
				bSwinging[Foot] = false;
				PlantedContact[Foot] = LandingLocation[Foot];
				PlantedNormal[Foot] = LandingNormal[Foot];
			}
		}
	}

	// Stepping is decided by where each foot is relative to the body, every frame, and never depends on a clock:
	// the next foot in turn lifts as soon as the body has left it behind, so a step cannot be missed.
	RecoveryCooldownRemaining = FMath::Max(RecoveryCooldownRemaining - DeltaTime, 0.f);
	SinceCatchStep += DeltaTime;
	const bool bFootInAir = bSwinging[0] || bSwinging[1];
	if (!bAirborne && !bKicking)
	{
		const float CycleSeconds = EffectiveStride / FMath::Max(Speed2D, 1.f);
		const float MovingStepSeconds = FMath::Clamp(CycleSeconds * SwingFraction, AedirMinStepSeconds, AedirMaxStepSeconds);
		const bool bFirstStep = bSettingOff && !bFootInAir && FMath::Min(PlantedSeconds[0], PlantedSeconds[1]) > AedirSetOffStandSeconds;
		StoodStillSeconds = bMoving || bTurning || bRecovering ? 0.f : StoodStillSeconds + DeltaTime;
		const bool bGather = CVarAedirStandGather.GetValueOnGameThread() != 0 && StoodStillSeconds >= StandGatherSeconds;
		const float RestTriggerCm = bGather ? FMath::Min(StandGatherCm, AedirRestStepTriggerCm) : AedirRestStepTriggerCm;
		const float Trigger = bFirstStep ? AedirSetOffStepTriggerCm * ActorScale : (bMoving ? StepTriggerCm : (bTurning ? AedirTurnStepTriggerCm : RestTriggerCm) * ActorScale);
		const float StepSeconds = bMoving ? MovingStepSeconds : AedirPlaceStepSeconds;

		// In the stance the rear foot may stand further back than its place, up on its toes, without stepping back up to it:
		// only standing still, and only behind its place, is the way back counted the less.
		const FVector Ahead2D = CreatureOwner->GetActorForwardVector().GetSafeNormal2D();
		const int32 RearFoot = bRightLead ? 0 : 1;
		const float RearSlack = bMoving ? 1.f : FMath::Lerp(1.f, FMath::Max(StanceRearToeSlack, 1.f), StaggerAlpha);
		const auto FootDistance = [&](int32 Foot)
		{
			FVector Off = PlantedContact[Foot] - LandingLocation[Foot];
			Off.Z = 0.f;
			const double Along = FVector::DotProduct(Off, Ahead2D);
			if (Foot == RearFoot && Along < 0.0)
			{
				Off -= Ahead2D * (Along * (1.0 - 1.0 / RearSlack));
			}
			return static_cast<float>(Off.Size());
		};

		// Setting off or walking on, the foot furthest from where it should be goes first: a rear foot left back in the
		// stance is not stretched after the body while the other steps.
		if (bMoving && !bFootInAir)
		{
			const float Off0 = FootDistance(0);
			const float Off1 = FootDistance(1);
			const int32 Furthest = Off0 > Off1 ? 0 : 1;
			if (Furthest != NextStepFoot && FMath::Abs(Off0 - Off1) > AedirTrailingFootFirstCm * ActorScale)
			{
				NextStepFoot = Furthest;
			}
		}

		if (bGather && !bFootInAir)
		{
			NextStepFoot = FootDistance(0) > FootDistance(1) ? 0 : 1;
		}

		// Normally one foot at a time. A foot the body is pulling away from may lift while the other is just coming down.
		const int32 LaterFoot = 1 - NextStepFoot;
		const bool bLaterLanding = bSwinging[LaterFoot] && SwingElapsed[LaterFoot] / FMath::Max(SwingDuration[LaterFoot], KINDA_SMALL_NUMBER) > AedirLandingOverlapStart;
		// Up to walking pace and on steady feet there is only ever one foot in the air, and the body settles on both for a moment between steps.
		const bool bMayOverlap = Speed2D > WalkSpeedCm * AedirOverlapMinWalkShare || bRecovering || (BalanceComponent && BalanceComponent->IsStaggering());
		// Running, the feet may both be off the ground between steps; the faster, the sooner the next one goes.
		const float OverlapShare = FMath::Lerp(AedirLandingOverlapShare, RunFlightTriggerShare, RunMix);
		const bool bDoubleSupportDone = PlantedSeconds[LaterFoot] >= CycleSeconds * FMath::Max(0.5f - SwingFraction, 0.f);
		const bool bNextMayStep = !bSwinging[NextStepFoot]
			&& (bSwinging[LaterFoot] ? (bMayOverlap && bLaterLanding && FootDistance(NextStepFoot) >= Trigger * OverlapShare) : (bMayOverlap || bDoubleSupportDone || bFirstStep));

		// A foot on the ground left far behind the hips steps through now, whatever the turn or the beat says.
		int32 TrailingFoot = INDEX_NONE;
		if (bMoving && !bRecovering && BodyMesh)
		{
			const FVector Hips = BodyMesh->GetBoneLocation(PelvisBoneName);
			float MostBehind = TrailStepBehindCm * ActorScale;
			for (int32 Foot = 0; Foot < 2; ++Foot)
			{
				const float Behind = static_cast<float>(FVector::DotProduct(Hips - PlantedContact[Foot], MoveDirection));
				// The other foot down, or on its way down: both may be off the ground for a moment, as in a run.
				const bool bOtherDown = !bSwinging[1 - Foot] || SwingElapsed[1 - Foot] / FMath::Max(SwingDuration[1 - Foot], KINDA_SMALL_NUMBER) > 0.5f;
				if (!bSwinging[Foot] && bOtherDown && Behind > MostBehind)
				{
					MostBehind = Behind;
					TrailingFoot = Foot;
				}
			}
		}
		// Stepping on the spot (not walking on, not catching the weight) the hips first go over the foot that stays, and
		// only then is the other lifted: lifted at once, the weight was left between the feet with one of them gone.
		const auto ReadyToLift = [&](int32 Foot)
		{
			if (bMoving || bRecovering || StepPreShiftSeconds <= 0.f)
			{
				return true;
			}
			if (PreShiftFoot != Foot)
			{
				// A shift under way for the other foot is finished or let go first: switching at once, the two steps
				// took the shift from each other every frame and neither foot ever lifted.
				if (PreShiftFoot != INDEX_NONE && PreShiftShare > 0.f && !bSwinging[PreShiftFoot])
				{
					return false;
				}
				PreShiftFoot = Foot;
				PreShiftShare = 0.f;
			}
			bPreShiftAsked = true;
			bPreShiftDone = false;
			PreShiftShare = FMath::Min(PreShiftShare + DeltaTime / StepPreShiftSeconds, 1.f);
			return PreShiftShare >= 1.f;
		};
		static const IConsoleVariable* CatchLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.CaptureLog"));
		if (bRecovering && (bFootInAir || RecoveryCooldownRemaining > 0.f) && CatchLog && CatchLog->GetInt() != 0 && (CatchLog->GetInt() > 1 || CreatureOwner->IsPlayerControlled()))
		{
			UE_LOG(LogAedir, Log, TEXT("[CatchWait] %s wants a catch step (urgency %.2f) but %s%s"), *GetNameSafe(GetOwner()), RecoveryUrgency,
				bFootInAir ? *FString::Printf(TEXT("a foot is in the air (left %.2f, right %.2f of its step, fixed %d %d) "), bSwinging[0] ? SwingElapsed[0] / FMath::Max(SwingDuration[0], KINDA_SMALL_NUMBER) : 0.f, bSwinging[1] ? SwingElapsed[1] / FMath::Max(SwingDuration[1], KINDA_SMALL_NUMBER) : 0.f, bSwingFixedTarget[0] ? 1 : 0, bSwingFixedTarget[1] ? 1 : 0) : TEXT(""),
				RecoveryCooldownRemaining > 0.f ? *FString::Printf(TEXT("the last catch was %.2f s too recent"), RecoveryCooldownRemaining) : TEXT(""));
		}
		// Hurried, a foot already in an ordinary swing is turned to the catch at once: waiting for it to come down first, a
		// fast sideways stop had the weight far past the feet before the catching step even began.
		static const IConsoleVariable* CatchRedirect = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.CatchRedirect"));
		int32 RedirectFoot = INDEX_NONE;
		if (bRecovering && bFootInAir && RecoveryCooldownRemaining <= 0.f && RecoveryUrgency >= CatchRedirectFromUrgency && (!CatchRedirect || CatchRedirect->GetInt() != 0))
		{
			for (int32 Foot = 0; Foot < 2; ++Foot)
			{
				const float Through = bSwinging[Foot] ? SwingElapsed[Foot] / FMath::Max(SwingDuration[Foot], KINDA_SMALL_NUMBER) : 1.f;
				if (bSwinging[Foot] && !bSwingFixedTarget[Foot] && !bSwinging[1 - Foot] && Through < CatchRedirectBeforeShare)
				{
					RedirectFoot = Foot;
				}
			}
		}
		if (RedirectFoot != INDEX_NONE)
		{
			const int32 Foot = RedirectFoot;
			const float Urgency = FMath::Clamp(RecoveryUrgency, 0.f, 1.f);
			const float Through = FMath::Clamp(SwingElapsed[Foot] / FMath::Max(SwingDuration[Foot], KINDA_SMALL_NUMBER), 0.f, 1.f);
			const float Smooth = Through * Through * (3.f - 2.f * Through);
			const float Left = FMath::Max(SwingDuration[Foot] - SwingElapsed[Foot], 0.f);
			const FVector Side = ActorTransform.GetUnitAxis(EAxis::Y) * (Foot == 0 ? -1.f : 1.f) * HipHalfWidthCm * ActorScale;
			const FVector CatchWorld = LeadCapturePoint(Foot, Left, Urgency) + RecoveryDirection * FMath::Lerp(static_cast<float>(CatchStepPastCmMinMax.X), static_cast<float>(CatchStepPastCmMinMax.Y), Urgency) * ActorScale + Side;
			const FVector Start = SwingStartContact[Foot];
			FVector Offset = CatchWorld - Start;
			Offset.Z = 0.f;
			Offset = Offset.GetClampedToMaxSize(FMath::Lerp(static_cast<float>(CatchStepMostCmMinMax.X), static_cast<float>(CatchStepMostCmMinMax.Y), Urgency) * ActorScale);
			if (SampleGround(Start + Offset, BottomZ, FixedLandingWorld[Foot], FixedLandingNormal[Foot]))
			{
				// The swing goes on from where the foot is now: its start is moved so the foot does not jump to the new line.
				const FVector Now = FMath::Lerp(SwingStartContact[Foot], LandingLocation[Foot], Smooth);
				SwingStartContact[Foot] = Smooth < 0.95f ? (Now - FixedLandingWorld[Foot] * Smooth) / (1.f - Smooth) : Now;
				bSwingFixedTarget[Foot] = true;
				RecoveryCooldownRemaining = FMath::Lerp(static_cast<float>(CatchStepPauseSecondsMinMax.X), static_cast<float>(CatchStepPauseSecondsMinMax.Y), Urgency);
				LastCatchFoot = Foot;
				SinceCatchStep = 0.f;
				BalanceComponent->OnRecoveryStepTaken();
				UE_CLOG(CatchLog && CatchLog->GetInt() != 0 && (CatchLog->GetInt() > 1 || CreatureOwner->IsPlayerControlled()), LogAedir, Log, TEXT("[CatchTurn] %s turns its swinging %s foot (%.2f through, %.2f s left) to catch the weight, urgency %.2f, %.0f cm from where it lifted."),
					*GetNameSafe(GetOwner()), Foot == 0 ? TEXT("left") : TEXT("right"), Through, Left, Urgency, Offset.Size());
			}
		}
		else if (bRecovering && !bFootInAir && RecoveryCooldownRemaining <= 0.f)
		{
			// The first catching step is taken by the foot furthest towards the fall; steps that follow it go foot after foot.
			const double ReachLeft = FVector::DotProduct(PlantedContact[0] - ActorLocation, RecoveryDirection);
			const double ReachRight = FVector::DotProduct(PlantedContact[1] - ActorLocation, RecoveryDirection);
			const int32 CatchFoot = SinceCatchStep < CatchStepChainSeconds && LastCatchFoot != INDEX_NONE ? 1 - LastCatchFoot : (ReachRight > ReachLeft ? 1 : 0);
			// The foot goes to where the weight is falling to (the capture point), a little past it, and at its own side of
			// the hips so the two feet do not land on one spot. The worse the loss, the further and the sooner.
			const float Urgency = FMath::Clamp(RecoveryUrgency, 0.f, 1.f);
			const FVector Side = ActorTransform.GetUnitAxis(EAxis::Y) * (CatchFoot == 0 ? -1.f : 1.f) * HipHalfWidthCm * ActorScale;
			const float CatchSeconds = FMath::Lerp(static_cast<float>(CatchStepSecondsMinMax.X), static_cast<float>(CatchStepSecondsMinMax.Y), Urgency);
			const FVector CatchWorld = LeadCapturePoint(CatchFoot, CatchSeconds, Urgency) + RecoveryDirection * FMath::Lerp(static_cast<float>(CatchStepPastCmMinMax.X), static_cast<float>(CatchStepPastCmMinMax.Y), Urgency) * ActorScale + Side;
			BeginRecoverySwing(CatchFoot, CatchWorld, FMath::Lerp(static_cast<float>(CatchStepMostCmMinMax.X), static_cast<float>(CatchStepMostCmMinMax.Y), Urgency) * ActorScale, Urgency, BottomZ);
			RecoveryCooldownRemaining = FMath::Lerp(static_cast<float>(CatchStepPauseSecondsMinMax.X), static_cast<float>(CatchStepPauseSecondsMinMax.Y), Urgency);
			LastCatchFoot = CatchFoot;
			SinceCatchStep = 0.f;
			BalanceComponent->OnRecoveryStepTaken();
		}
		else if (TrailingFoot != INDEX_NONE)
		{
			LogStep(TrailingFoot, LandingLocation[TrailingFoot], TrailStepBehindCm * ActorScale);
			NextStepFoot = TrailingFoot;
			BeginStep(TrailingFoot, StepSeconds);
			// The step is no rescue where the foot cannot get under the body in time: what it falls short by in that swing
			// (at the fastest a foot can swing through) is lost from the balance the way the body goes, and the balance
			// staggers it or brings it down.
			const FVector Hips = BodyMesh->GetBoneLocation(PelvisBoneName);
			const float Travel = static_cast<float>(FVector::DotProduct(LandingLocation[TrailingFoot] - PlantedContact[TrailingFoot], MoveDirection));
			const float Short = Travel - TrailStepFootSpeed * ActorScale * StepSeconds;
			if (Short > 0.f && BalanceComponent)
			{
				const float Loss = FMath::Clamp(Short / FMath::Max(TrailFallShortCm * ActorScale, 1.f), 0.f, 1.f);
				BalanceComponent->ApplyBalanceImpact(MoveDirection, Loss);
				static const IConsoleVariable* TrailLog = nullptr;
				TrailLog = TrailLog ? TrailLog : IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.TrailCheck"));
				UE_CLOG(TrailLog && TrailLog->GetInt() != 0, LogAedir, Log, TEXT("[TrailCheck] %s: the %s foot %.0f cm behind the hips cannot get under it in %.2f s (%.0f cm short): balance loss %.2f."),
					*GetNameSafe(CreatureOwner), TrailingFoot == 0 ? TEXT("left") : TEXT("right"), static_cast<float>(FVector::DotProduct(Hips - PlantedContact[TrailingFoot], MoveDirection)), StepSeconds, Short, Loss);
			}
		}
		else if (bNextMayStep && [&]()
			{
				// Running on, held to an even beat with the other foot.
				const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
				const bool bOnBeat = RunMix > 0.5f && !bRecovering && StepGapSeconds > KINDA_SMALL_NUMBER && StepStartTime[LaterFoot] >= 0.0;
				const float Since = static_cast<float>(Now - StepStartTime[LaterFoot]);
				if (bOnBeat && Since < StepGapSeconds * RunBeatEarliestShare && FootDistance(NextStepFoot) < Trigger * RunBeatHoldMostShare)
				{
					return false;
				}
				return FootDistance(NextStepFoot) >= Trigger || (bOnBeat && Since >= StepGapSeconds * RunBeatDueShare && FootDistance(NextStepFoot) >= Trigger * RunBeatDueTriggerShare);
			}() && ReadyToLift(NextStepFoot))
		{
			const int32 Foot = NextStepFoot;
			LogStep(Foot, LandingLocation[Foot], Trigger);
			BeginStep(Foot, StepSeconds);
		}
		else if (!bFootInAir && bMayOverlap && FootDistance(1 - NextStepFoot) >= Trigger * AedirOutOfTurnStepShare && FootDistance(1 - NextStepFoot) >= FootDistance(NextStepFoot) && ReadyToLift(1 - NextStepFoot))
		{
			const int32 Foot = 1 - NextStepFoot;
			LogStep(Foot, LandingLocation[Foot], Trigger * AedirOutOfTurnStepShare);
			BeginStep(Foot, StepSeconds);
		}
	}

	CheckTrailingFeet(DeltaTime, bMoving, MoveDirection);

	float RiseCm[2] = { 0.f, 0.f };
	float MaxRise = 0.f;
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		RiseCm[Foot] = FMath::Max(
			FMath::Abs(LandingLocation[Foot].Z - PlantedContact[Foot].Z),
			FMath::Abs(AheadLocation[Foot].Z - LandingLocation[Foot].Z));
		MaxRise = FMath::Max(MaxRise, RiseCm[Foot]);
	}

	const float StairTarget = FMath::Lerp(1.f, StairStrideMultiplier, FMath::Clamp(MaxRise / StairHeightForShorteningCm, 0.f, 1.f));
	StairFactor = AedirDtInterp(StairFactor, StairTarget, DeltaTime, StairFactorInterpSpeed);

	// A bigger body lifts its feet as much higher as it is bigger; crouched, higher still under the bent knees.
	const float SpeedStepHeight = (BaseStepHeightCm + StepHeightSpeedBonusCm * SpeedAlpha + RunStepHeightBonusCm * RunMix + CrouchStepHeightBonusCm * CrouchAlpha) * ActorScale;
	const float AnkleRestCm = (AnkleRefHeightCm > 0.f ? AnkleRefHeightCm : AnkleHeightCm) * ActorScale + FootGroundLiftCm;
	FVector Contact[2];
	FVector AnkleWorld[2];
	float Lift[2] = { 0.f, 0.f };
	FVector TargetNormal[2];
	// A broken leg is limped on: which one (-1 none).
	const UAedirWoundComponent* Wounds = CreatureOwner->Wounds.Get();
	const int32 BrokenLeg = !Wounds ? -1 : Wounds->IsLimbBroken(EAedirLimb::LeftLeg) ? 0 : Wounds->IsLimbBroken(EAedirLimb::RightLeg) ? 1 : -1;

	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		if (bAirborne)
		{
			// The foot hangs under its hip, a little tucked, and lands from there.
			bSwinging[Foot] = false;
			const FVector Hanging(HomeLocation[Foot].X, HomeLocation[Foot].Y, BottomZ + AirFootTuckCm * ActorScale);
			Contact[Foot] = Hanging;
			PlantedContact[Foot] = Hanging;
			PlantedNormal[Foot] = FVector::UpVector;
			TargetNormal[Foot] = FVector::UpVector;
			Lift[Foot] = AirLegTuckLift;
			AnkleWorld[Foot] = Hanging + FVector::UpVector * AnkleRestCm;
			continue;
		}

		PlantedSeconds[Foot] = bSwinging[Foot] ? 0.f : PlantedSeconds[Foot] + DeltaTime;

		FVector FootPosition;
		if (bSwinging[Foot])
		{
			SwingElapsed[Foot] += DeltaTime;
			const float T = FMath::Clamp(SwingElapsed[Foot] / FMath::Max(SwingDuration[Foot], KINDA_SMALL_NUMBER), 0.f, 1.f);
			const float Smooth = T * T * (3.f - 2.f * T);
			// The foot comes up off the ground early in the step and is let down more slowly, so the toes leaving it behind
			// clear it at once and do not slide along.
			const float Arc = FMath::Sin(UE_PI * FMath::Pow(T, FMath::Clamp(StepLiftEarlyExponent, 0.3f, 1.f)));
			const FVector& Target = bSwingFixedTarget[Foot] ? FixedLandingWorld[Foot] : LandingLocation[Foot];
			const FVector& TargetUp = bSwingFixedTarget[Foot] ? FixedLandingNormal[Foot] : LandingNormal[Foot];
			const float Rise = bSwingFixedTarget[Foot] ? static_cast<float>(FMath::Abs(Target.Z - SwingStartContact[Foot].Z)) : RiseCm[Foot];
			// A broken leg is swung through low, the knee hardly bent.
			const float LimpLift = Foot == BrokenLeg ? LimpLiftShare : 1.f;
			const float StepHeight = FMath::Clamp(FMath::Max(SpeedStepHeight * LimpLift, Rise + AedirStepHeightClearance), 0.f, MaxStepHeightCm * ActorScale);

			Contact[Foot] = FMath::Lerp(SwingStartContact[Foot], Target, Smooth);
			FootPosition = Contact[Foot] + FVector::UpVector * (StepHeight * Arc);
			Lift[Foot] = Arc * LimpLift;
			TargetNormal[Foot] = TargetUp;

			if (T >= 1.f)
			{
				bSwinging[Foot] = false;
				PlantedContact[Foot] = Target;
				PlantedNormal[Foot] = TargetUp;
				CheckFooting(Foot, BottomZ);
			}
		}
		else
		{
			// A planted foot follows the real ground under it, on a slope or while the body changes height, so it never hovers or sinks.
			FVector PlantedGround;
			FVector PlantedGroundNormal;
			if (SampleGroundReused(GroundPlanted + Foot, PlantedContact[Foot], BottomZ, PlantedGround, PlantedGroundNormal))
			{
				PlantedContact[Foot].Z = PlantedGround.Z;
				PlantedNormal[Foot] = PlantedGroundNormal;
			}
			Contact[Foot] = PlantedContact[Foot];
			FootPosition = Contact[Foot];
			TargetNormal[Foot] = PlantedNormal[Foot];
		}

		AnkleWorld[Foot] = FootPosition + FVector::UpVector * AnkleRestCm;
	}

	// Safety leash: whatever happened above, no foot may stay further from under its hip than the stride allows.
	// A foot beyond the leash is pulled back onto it, so a foot left behind is never visible.
	if (!bAirborne)
	{
		const float LeashCm = FMath::Max(StepTriggerCm * FootLeashTriggerShare, FootLeashMinCm * ActorScale);
		for (int32 Foot = 0; Foot < 2; ++Foot)
		{
			if (bKicking && Foot == KickFoot)
			{
				continue;
			}

			FVector Away = Contact[Foot] - HomeLocation[Foot];
			Away.Z = 0.f;
			const float AwayDistance = static_cast<float>(Away.Size());
			// On one leg for a kick the standing foot holds where it was put down: the body going on leaves it behind, the
			// hips sink as the leg reaches back to it, and the balance is left to tell whether the body still stands over it.
			if (bKicking)
			{
				KickStanceLagCm = AwayDistance;
				KickStanceLagWay = AwayDistance > KINDA_SMALL_NUMBER ? -Away / AwayDistance : FVector::ZeroVector;
				if (AwayDistance <= KickStanceLeashCm * ActorScale)
				{
					continue;
				}
			}
			if (AwayDistance > LeashCm)
			{
				const FVector Pull = Away / AwayDistance * (AwayDistance - LeashCm);
				LegLogLeash[Foot] += static_cast<float>(Pull.Size());
				AnkleWorld[Foot] -= Pull;
				Contact[Foot] -= Pull;
				PlantedContact[Foot] -= FVector(Pull.X, Pull.Y, 0.f);
				if (bSwinging[Foot])
				{
					SwingStartContact[Foot] -= FVector(Pull.X, Pull.Y, 0.f);
				}
			}
		}
	}

	WatchSkate(Speed2D, DeltaTime);

	// The kicking leg follows the kick arc, blended in by the kick pose alpha.
	if (bKicking)
	{
		AnkleWorld[KickFoot] = FMath::Lerp(AnkleWorld[KickFoot], KickFootTargetWorld, KickAlpha);
		Lift[KickFoot] = FMath::Lerp(Lift[KickFoot], 1.f, KickAlpha);
	}

	GaitState.LeftFootWorld = AnkleWorld[0];
	GaitState.RightFootWorld = AnkleWorld[1];
	GaitState.LeftGroundZ = bAirborne || (bKicking && KickFoot == 0) ? -UE_BIG_NUMBER : static_cast<float>(Contact[0].Z);
	GaitState.RightGroundZ = bAirborne || (bKicking && KickFoot == 1) ? -UE_BIG_NUMBER : static_cast<float>(Contact[1].Z);
	GaitState.LeftFootLift = Lift[0];
	GaitState.RightFootLift = Lift[1];
	GaitState.AirFootLoose = AedirDtInterp(GaitState.AirFootLoose, bAirborne ? 1.f : 0.f, DeltaTime, bAirborne ? AirFootLooseInterpSpeed : AirFootLandInterpSpeed);
	GaitState.bFeetInAir = bAirborne;
	GaitState.LeftFootRot = ComputeFootTilt(TargetNormal[0], ActorUp, GaitState.LeftFootRot, DeltaTime);
	GaitState.RightFootRot = ComputeFootTilt(TargetNormal[1], ActorUp, GaitState.RightFootRot, DeltaTime);

	// Stairs make the body climb more slowly.
	MovementComponent->SetStairSpeedScale(FMath::GetMappedRangeValueClamped(FVector2f(StairStrideMultiplier, 1.f), FVector2f(AedirStairMinSpeedScale, 1.f), StairFactor)
		* (bKicking ? FMath::Lerp(1.f, KickMoveSpeedShare, KickAlpha) : 1.f));

	const float RunTarget = MovementComponent->IsRunningNow() ? SpeedAlpha : 0.f;
	RunBlend = AedirDtInterp(RunBlend, RunTarget, DeltaTime, AedirRunBlendInterpSpeed);

	const float ContactAverageZ = (Contact[0].Z + Contact[1].Z) * 0.5f;
	// The pelvis follows the average foot height but sinks mostly to the lower foot, so a foot on a lower step can still reach its floor.
	const float LowestContactZ = FMath::Min(Contact[0].Z, Contact[1].Z);
	const float HipFollowZ = LowestContactZ < ContactAverageZ ? FMath::Lerp(ContactAverageZ, LowestContactZ, HipLowerFootShare) : ContactAverageZ;
	// Up or down a step the hips go with the foot that carries, not down to the lower one until the last foot is up.
	const bool bOnStep = CVarAedirStepOver.GetValueOnGameThread() != 0 && FMath::Abs(Contact[0].Z - Contact[1].Z) > HipStepFromCm * ActorScale;
	const float DynamicHipTarget = bAirborne ? 0.f : bOnStep ? FMath::Clamp(GetWeightGroundZ(Contact, ActorLocation) - BottomZ, FMath::Min(HipDynamicMinCm, -(StepOntoCm + 2.f) * ActorScale), HipDynamicMaxCm)
		: FMath::Clamp(HipFollowZ - BottomZ, HipDynamicMinCm, HipDynamicMaxCm);
	// Taken off before the ease: the hips stay at their height in the world as the capsule jumps a step, and rise from there.
	DynamicHipOffset -= TakeCapsuleStep(MovementComponent, BottomZ, bAirborne, ActorScale);
	const float HipOffsetWas = DynamicHipOffset;
	DynamicHipOffset = AedirDtInterp(DynamicHipOffset, DynamicHipTarget, DeltaTime, HipOffsetInterpSpeed);
	bHipsOnStep = !bAirborne && CVarAedirStepOver.GetValueOnGameThread() != 0 && (bOnStep || (bHipsOnStep && FMath::Abs(HipOffsetWas - DynamicHipTarget) > 1.f));
	if (bHipsOnStep)
	{
		const float Most = static_cast<float>(FMath::Lerp(StepHipSpeedMinMax.X, StepHipSpeedMinMax.Y, SpeedAlpha)) * ActorScale * DeltaTime;
		DynamicHipOffset = FMath::Clamp(DynamicHipOffset, HipOffsetWas - Most, HipOffsetWas + Most);
	}
	if (CVarAedirStepOverLog.GetValueOnGameThread() == 1 && BodyMesh && CreatureOwner->IsPlayerControlled())
	{
		// The hips over the lower foot's ground and over the capsule's, and what they are led to.
		const double HipsZ = BodyMesh->GetBoneLocation(TEXT("pelvis")).Z;
		UE_LOG(LogAedir, Log, TEXT("[StepFrame] t %.3f hips world %.1f, %.1f cm over the lower foot's ground, %.1f over the higher's, capsule foot %.1f, offset %.1f to %.1f, swinging %d %d, at %.1f %.1f feet %s %s speed %.0f"),
			CreatureOwner->GetWorld()->GetTimeSeconds(), HipsZ, HipsZ - LowestContactZ, HipsZ - FMath::Max(Contact[0].Z, Contact[1].Z), BottomZ, DynamicHipOffset, DynamicHipTarget, bSwinging[0] ? 1 : 0, bSwinging[1] ? 1 : 0,
			ActorLocation.X, ActorLocation.Y, *BodyMesh->GetBoneLocation(TEXT("ball_l")).ToCompactString(), *BodyMesh->GetBoneLocation(TEXT("ball_r")).ToCompactString(), CreatureOwner->GetVelocity().Size2D());
	}
	const float RunLowering = -HipRunLoweringCm * RunBlend;
	// A walk is already a clear pelvis motion, so the gait terms start at 70% of their size and not at zero.
	const float GaitIntensity = bMoving ? FMath::Lerp(0.7f, 1.f, SpeedAlpha) : 0.f;
	// The pelvis only ever sinks below its standing height, deepest while both feet are down, so no foot is lifted off the ground by it.
	const float Bounce = -HipBounceCm * FMath::Lerp(1.f, HipBounceRunScale, RunBlend) * (0.5f + 0.5f * FMath::Cos(2.f * UE_PI * Phase * AedirMovingBounceFrequency)) * GaitIntensity
		* FMath::Pow(FMath::Clamp(WayShare, 0.f, 1.f), FMath::Max(HipBounceWayShareExponent, 0.f));
	GaitState.HipOffsetZ = DynamicHipOffset + RunLowering + Bounce;
	// Just hauled up off the ground, the body stands where it came up, the hips still low: the pose starts from there and
	// rises to standing as the body settles, instead of straightening the legs from it in a frame or two.
	if (bWasDown)
	{
		bWasDown = false;
		StandUpDrop = 0.f;
		const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset();
		const int32 PelvisIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(TEXT("pelvis")) : INDEX_NONE;
		if (PelvisIndex != INDEX_NONE && BalanceComponent && !BalanceComponent->IsGettingUp())
		{
			const FVector Standing = BodyMesh->GetComponentTransform().TransformPosition(FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), PelvisIndex).GetLocation());
			StandUpDrop = FMath::Min(static_cast<float>(BodyMesh->GetBoneLocation(TEXT("pelvis")).Z - Standing.Z), 0.f);
			StandUpDropRate = -StandUpDrop / FMath::Max(BalanceComponent->HoistSettleSeconds, 0.2f);
			UE_LOG(LogAedir, Log, TEXT("[GetUp] %s stands up with the hips %.0f cm low, risen out of over %.1f s"), *GetNameSafe(CreatureOwner), -StandUpDrop, BalanceComponent->HoistSettleSeconds);
		}
	}
	StandUpDrop = FMath::FInterpConstantTo(StandUpDrop, 0.f, DeltaTime, StandUpDropRate);
	GaitState.HipOffsetZ += StandUpDrop;
	// Limping: while the sound foot is in the air the broken leg alone bears the weight, and gives under it.
	const float LimpBearing = BrokenLeg >= 0 && !bAirborne ? Lift[1 - BrokenLeg] : 0.f;
	const float BrokenSide = BrokenLeg == 1 ? 1.f : -1.f;
	GaitState.HipOffsetZ -= LimpDipCm * ActorScale * LimpBearing;

	// The interaction component smooths its outputs itself, so the reach values are applied directly each frame.
	const UAedirInteractionComponent* Interaction = CreatureOwner->Interaction.Get();
	// Reaching down for something, or striking down low with the fists.
	const UAedirFistArms* LowFists = CreatureOwner->FindComponentByClass<UAedirFistArms>();
	const float ReachLowerCm = (Interaction ? FMath::Max(Interaction->GetPelvisLowerZ(), 0.f) : 0.f) + (LowFists ? LowFists->GetHipDrop() * ActorScale : 0.f);
	const float ReachLowerAlpha = FMath::Clamp(ReachLowerCm / FMath::Max(ReachLowerMaxCm, KINDA_SMALL_NUMBER), 0.f, 1.f);
	GaitState.HipOffsetZ -= ReachLowerCm;
	// Lying down on purpose, the pose folds the knees and hips under the body as the hold goes (the trunk leans over them
	// below, with the rest of its lean).
	const float LieDown = BalanceComponent ? FMath::SmoothStep(0.f, 1.f, BalanceComponent->GetLieDownShare()) : 0.f;
	GaitState.HipOffsetZ -= LieDownHipDropCm * ActorScale * LieDown;
	GaitState.HipForwardOffset = Interaction ? Interaction->GetReachHipForward() * ActorScale : 0.f;
	GaitState.HipOffsetZ -= StanceHipLowerCm * SinkAlpha;
	// Kicking off the ground the hips sink on the standing leg: a little as the knee gives, and as much more as the leg has to
	// reach to stay on a foot the body has gone on from.
	if (!bKicking || bAirborne)
	{
		KickStanceLagCm = 0.f;
	}
	if (bKicking && !bAirborne)
	{
		const float Leg = FMath::Max(LegLengthCm[1 - KickFoot] * ActorScale, 1.f);
		const float Lag = FMath::Min(KickStanceLagCm, Leg * 0.9f);
		const float Reach = Leg - FMath::Sqrt(FMath::Max(Leg * Leg - Lag * Lag, 0.f));
		GaitState.HipOffsetZ -= (KickHipDropCm * ActorScale + Reach * KickHipReachShare) * KickAlpha;
	}

	// Crouching shrinks the capsule, so the pelvis drops by the same amount and the camera boom stays on the body.
	const float CrouchDropCm = FMath::Max(CreatureOwner->GetDefaultHalfHeight() - MovementComponent->GetCrouchedHalfHeight(), 0.f) * ActorScale;
	CrouchAlpha = AedirDtInterp(CrouchAlpha, CreatureOwner->bIsCrouched ? 1.f : 0.f, DeltaTime, 3.5f);
	GaitState.HipOffsetZ -= CrouchDropCm * CrouchAlpha;
	// Going over, the legs give and the hips sink.
	GaitState.HipOffsetZ -= BalanceComponent ? BalanceComponent->GetBalanceSinkCm() : 0.f;

	// Jump wind-up: the body sinks before the push-off. Landing: the pelvis absorbs the fall and springs back, less so for athletic bodies.
	// The dip deepens to its peak, then the legs extend again: the push-off is visible before the feet leave the ground.
	const float WindupAlpha = MovementComponent->GetJumpWindupAlpha();
	const float WindupDip = WindupAlpha < JumpWindupPeakAt
		? FMath::Sin(WindupAlpha / JumpWindupPeakAt * UE_HALF_PI)
		: FMath::Cos((WindupAlpha - JumpWindupPeakAt) / (1.f - JumpWindupPeakAt) * UE_HALF_PI);
	GaitState.HipOffsetZ -= JumpWindupDipCm * ActorScale * WindupDip;
	if (bAirborne)
	{
		AirFallSpeed = FMath::Max(AirFallSpeed, -static_cast<float>(Velocity.Z));
	}
	else if (AirFallSpeed > 0.f)
	{
		// The landing speed becomes a downward velocity of the pelvis, which a spring-damper then turns into a visible sink and recovery.
		const float AthleticsAbsorb = 1.f - 0.6f * FMath::Clamp(Athletism / 100.f, 0.f, 1.f);
		// A weak or worn-out body gives further under it.
		const float Weakness = 1.f - FMath::Clamp(BalanceComponent ? BalanceComponent->GetUprightStrength() : 1.f, 0.f, 1.f);
		LandingDipVelocity += FMath::Min(AirFallSpeed, 1500.f) * LandingDipKick * AthleticsAbsorb * ActorScale * FMath::Lerp(1.f, LandingWeakKickScale, Weakness);
		AirFallSpeed = 0.f;
	}
	// The spring in short even steps (semi-implicit), so a long frame does not overshoot it.
	const int32 DipSteps = FMath::Clamp(FMath::CeilToInt(DeltaTime / FMath::Max(LandingDipStepSeconds, 0.001f)), 1, 64);
	const float DipStep = DeltaTime / DipSteps;
	for (int32 Step = 0; Step < DipSteps; ++Step)
	{
		const float DipAcceleration = -LandingDipStiffness * LandingDipCm - LandingDipDamping * LandingDipVelocity;
		LandingDipVelocity += DipAcceleration * DipStep;
		LandingDipCm = FMath::Clamp(LandingDipCm + LandingDipVelocity * DipStep, 0.f, LandingDipMaxCm * ActorScale);
	}
	GaitState.HipOffsetZ -= LandingDipCm;

	// The pelvis sinks just enough for every foot on the ground to be reachable. Without this the leg runs out of length and the foot hovers.
	CacheLegGeometry();
	float NeededFootDrop = 0.f;
	if (!bAirborne && LegLengthCm[0] > 0.f)
	{
		const FTransform MeshTransform = BodyMesh->GetComponentTransform();
		for (int32 Foot = 0; Foot < 2; ++Foot)
		{
			if (Lift[Foot] > AedirFootDropLiftLimit)
			{
				continue;
			}

			const FVector Thigh = MeshTransform.TransformPosition(ThighRefLocation[Foot]) + FVector::UpVector * GaitState.HipOffsetZ;
			const FVector ToAnkle = AnkleWorld[Foot] - Thigh;
			const float MaxLength = LegLengthCm[Foot] * ActorScale * AedirLegComfortShare;
			const float Horizontal = FMath::Min(static_cast<float>(ToAnkle.Size2D()), MaxLength * 0.95f);
			const float VerticalReach = FMath::Sqrt(MaxLength * MaxLength - Horizontal * Horizontal);
			NeededFootDrop = FMath::Max(NeededFootDrop, static_cast<float>(-ToAnkle.Z) - VerticalReach);
		}
	}
	const float MaxFootDrop = FMath::Lerp(AedirFootDropWalkMaxCm, AedirFootDropRunMaxCm, RunMix) * ActorScale;
	const float FootDropTarget = FMath::Clamp(NeededFootDrop, 0.f, MaxFootDrop);
	FootReachDropCm = AedirDtInterp(FootReachDropCm, FootDropTarget, DeltaTime, FootDropTarget > FootReachDropCm ? AedirFootDropDownSpeed : AedirFootDropUpSpeed);
	GaitState.HipOffsetZ -= FootReachDropCm;
	// Dev: standing still with the hips well under where they stand, what holds them there.
	if (CVarAedirLowHipsLog.GetValueOnGameThread() != 0 && BodyMesh && BalanceComponent && !BalanceComponent->IsRagdoll() && !BalanceComponent->IsGettingUp())
	{
		const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset();
		const int32 PelvisIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(TEXT("pelvis")) : INDEX_NONE;
		const bool bStill = !bAirborne && Velocity.Size2D() < 20.0;
		if (PelvisIndex != INDEX_NONE && bStill)
		{
			const FVector Standing = BodyMesh->GetComponentTransform().TransformPosition(FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), PelvisIndex).GetLocation());
			const FBodyInstance* PelvisBody = BodyMesh->GetBodyInstance(TEXT("pelvis"));
			const float PhysicsLow = static_cast<float>(Standing.Z - (PelvisBody && PelvisBody->IsInstanceSimulatingPhysics() ? PelvisBody->GetCOMPosition().Z + (BodyMesh->GetBoneLocation(TEXT("pelvis")).Z - PelvisBody->GetCOMPosition().Z) : BodyMesh->GetBoneLocation(TEXT("pelvis")).Z));
			const float BoneLow = static_cast<float>(Standing.Z - BodyMesh->GetBoneLocation(TEXT("pelvis")).Z);
			LowHipsSeconds = BoneLow > 5.f * ActorScale ? LowHipsSeconds + DeltaTime : 0.f;
			const double Now = GetWorld()->GetTimeSeconds();
			if (LowHipsSeconds > 2.f && Now >= NextLowHipsLogTime)
			{
				NextLowHipsLogTime = Now + 1.0;
				UE_LOG(LogAedir, Log, TEXT("[LowHips] %s stands %.1f cm low (physics %.1f) for %.1f s: pose offset %.1f = ground %.1f run %.1f bounce %.1f getup %.1f limp/reach %.1f lie %.2f stance %.2f (fists %.2f) crouch %.2f (crouched %d) sink %.1f landing %.1f foot reach %.1f; feet %.0f cm apart | %s"),
					*GetNameSafe(CreatureOwner), BoneLow, PhysicsLow, LowHipsSeconds, GaitState.HipOffsetZ, DynamicHipOffset, RunLowering, Bounce, StandUpDrop, ReachLowerCm, LieDown, SinkAlpha, FistStanceAlpha, CrouchAlpha, CreatureOwner->bIsCrouched ? 1 : 0,
					BalanceComponent->GetBalanceSinkCm(), LandingDipCm, FootReachDropCm, FVector::Dist2D(Contact[0], Contact[1]), *BalanceComponent->DescribeStandHold());
			}
		}
		else
		{
			LowHipsSeconds = 0.f;
		}
	}

	FVector LeftReachTarget = FVector::ZeroVector;
	FVector RightReachTarget = FVector::ZeroVector;
	float LeftReachAlpha = 0.f;
	float RightReachAlpha = 0.f;
	// Protective reflex: both hands reach for the ground ahead of a fall, spread along the character right axis.
	FVector ProtectiveGround = FVector::ZeroVector;
	float ProtectiveAlpha = 0.f;
	if (BalanceComponent)
	{
		BalanceComponent->GetProtectiveReflex(ProtectiveAlpha, ProtectiveGround);
	}
	const FVector ProtectiveLeftTarget = ProtectiveGround - ActorRight2D * (ProtectiveArmSpreadCm * ActorScale);
	const FVector ProtectiveRightTarget = ProtectiveGround + ActorRight2D * (ProtectiveArmSpreadCm * ActorScale);

	UpdateClutch(DeltaTime, Combat, Interaction, ChestFrame());
	UpdateOwnArmHold();
	LogWrists();
	LogLegs();
	{
		// Which way each foot's toes point against the body's facing and against the hips, every frame (aedir.FootYawLog 1).
		static IConsoleVariable* FootYawLog = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.FootYawLog"), 0, TEXT("Log each foot's yaw against the body's facing and its hips every frame (1)."));
		const USkeletalMeshComponent* Skin = CreatureOwner->GetMesh();
		if (FootYawLog && FootYawLog->GetInt() != 0 && CreatureOwner->IsPlayerControlled() && Skin && Skin->GetBoneIndex(TEXT("ball_l")) != INDEX_NONE)
		{
			const auto Heading = [&ActorTransform](const FVector& Way)
			{
				const FVector Local = ActorTransform.InverseTransformVectorNoScale(Way);
				return FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X));
			};
			const auto Tip = [Skin](const TCHAR* Ball, const TCHAR* Ankle) { return (Skin->GetBoneLocation(Ball) - Skin->GetBoneLocation(Ankle)).Rotation().Pitch; };
			const float FootL = Heading(Skin->GetBoneLocation(TEXT("ball_l")) - Skin->GetBoneLocation(TEXT("foot_l")));
			const float FootR = Heading(Skin->GetBoneLocation(TEXT("ball_r")) - Skin->GetBoneLocation(TEXT("foot_r")));
			// The hips face square to the line between the thighs.
			const float Hips = Heading(Skin->GetBoneLocation(TEXT("thigh_r")) - Skin->GetBoneLocation(TEXT("thigh_l"))) - 90.f;
			// Ankle roll against the shin: the sideways tilt of the foot about its own toe line, measured from where the shin
			// would carry it at the rest pose's ankle angle. At rest both the shin's and the foot's "up" and "outward" are the
			// mesh's up and the way out from the pelvis to that thigh; now each is carried by its own bone, and, seen down the
			// toe line (heel to ball), the roll is the angle of the foot's up from the shin's up towards the shin's outward.
			// Positive: the top of the foot leans out, the sole turned in (onto its outer edge); negative: the sole turned out.
			// Pitching the ankle (toes up or down) or turning the foot about the shin leaves it near 0.
			const auto AnkleRoll = [Skin](const TCHAR* Thigh, const TCHAR* Calf, const TCHAR* FootBone, const TCHAR* BallBone)
			{
				const FReferenceSkeleton& RefSkeleton = Skin->GetSkinnedAsset()->GetRefSkeleton();
				const int32 PelvisIndex = Skin->GetBoneIndex(TEXT("pelvis"));
				const int32 ThighIndex = Skin->GetBoneIndex(Thigh);
				const int32 CalfIndex = Skin->GetBoneIndex(Calf);
				const int32 FootIndex = Skin->GetBoneIndex(FootBone);
				if (PelvisIndex == INDEX_NONE || ThighIndex == INDEX_NONE || CalfIndex == INDEX_NONE || FootIndex == INDEX_NONE)
				{
					return 0.f;
				}
				const FTransform RefCalf = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, CalfIndex);
				const FTransform RefFoot = FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, FootIndex);
				const FVector RefOut = FVector::VectorPlaneProject(FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, ThighIndex).GetLocation()
					- FAnimationRuntime::GetComponentSpaceTransformRefPose(RefSkeleton, PelvisIndex).GetLocation(), FVector::UpVector).GetSafeNormal();
				const FQuat CalfNow = Skin->GetBoneQuaternion(Calf);
				const FQuat FootNow = Skin->GetBoneQuaternion(FootBone);
				const FVector Toes = (Skin->GetBoneLocation(BallBone) - Skin->GetBoneLocation(FootBone)).GetSafeNormal();
				const FVector ShinOut = FVector::VectorPlaneProject(CalfNow.RotateVector(RefCalf.GetRotation().UnrotateVector(RefOut)), Toes).GetSafeNormal();
				FVector ShinUp = FVector::VectorPlaneProject(CalfNow.RotateVector(RefCalf.GetRotation().UnrotateVector(FVector::UpVector)), Toes);
				ShinUp = FVector::VectorPlaneProject(ShinUp, ShinOut).GetSafeNormal();
				const FVector FootUp = FVector::VectorPlaneProject(FootNow.RotateVector(RefFoot.GetRotation().UnrotateVector(FVector::UpVector)), Toes);
				return static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FootUp, ShinOut), FVector::DotProduct(FootUp, ShinUp))));
			};
			// The way the knee points: its heading off the line from the hip to the ankle (0 with the knee bent too little to tell).
			const auto KneeWay = [Skin, &Heading](const TCHAR* Thigh, const TCHAR* Calf, const TCHAR* FootBone)
			{
				const FVector Hip = Skin->GetBoneLocation(Thigh);
				const FVector Line = (Skin->GetBoneLocation(FootBone) - Hip).GetSafeNormal();
				const FVector Off = FVector::VectorPlaneProject(Skin->GetBoneLocation(Calf) - Hip, Line);
				return Off.Size() > 1.0 ? Heading(Off) : 0.f;
			};
			UE_LOG(LogAedir, Display, TEXT("[FootYaw] t %.3f air %d stance %.2f fists %.2f crouch %.2f lift L %.2f R %.2f air loose %.2f | foot yaw L %.1f R %.1f | hips %.1f | foot to hips L %.1f R %.1f | ankle up L %.1f R %.1f | toes pitch L %.1f R %.1f | ankle roll L %.1f R %.1f | knee way L %.1f R %.1f"),
				GetWorld()->GetTimeSeconds(), bAirborne ? 1 : 0, StanceAlpha, FistStanceAlpha, CreatureOwner->bIsCrouched ? 1.f : 0.f, Lift[0], Lift[1], GaitState.AirFootLoose, FootL, FootR, Hips, FMath::FindDeltaAngleDegrees(Hips, FootL), FMath::FindDeltaAngleDegrees(Hips, FootR),
				Skin->GetBoneLocation(TEXT("foot_l")).Z - BottomZ, Skin->GetBoneLocation(TEXT("foot_r")).Z - BottomZ, Tip(TEXT("ball_l"), TEXT("foot_l")), Tip(TEXT("ball_r"), TEXT("foot_r")),
				AnkleRoll(TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l")), AnkleRoll(TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r")),
				KneeWay(TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l")), KneeWay(TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r")));
		}
	}
	ResolveArmReach(EAedirHand::Left, Combat, Interaction, ActorTransform, ProtectiveLeftTarget, ProtectiveAlpha, LeftReachTarget, LeftReachAlpha);
	ResolveArmReach(EAedirHand::Right, Combat, Interaction, ActorTransform, ProtectiveRightTarget, ProtectiveAlpha, RightReachTarget, RightReachAlpha);

	UpdateTrunkInertia(DeltaTime, ActorTransform);
	{
		const auto HeldWeight = [Interaction](EAedirHand Hand)
		{
			const AAedirItemActor* Item = Interaction ? Interaction->GetHeldItem(Hand) : nullptr;
			return Item ? Item->Weight : 0.f;
		};
		const float Left = HeldWeight(EAedirHand::Left);
		const float Right = HeldWeight(EAedirHand::Right);
		// One item in both hands is carried in the middle and pulls to no side.
		const bool bShared = Interaction && Interaction->GetHeldItem(EAedirHand::Left) && Interaction->GetHeldItem(EAedirHand::Left) == Interaction->GetHeldItem(EAedirHand::Right);
		const float Strength = CreatureOwner->Stats ? FMath::Max(CreatureOwner->Stats->Strength, 1.f) : 10.f;
		const float RollTarget = bShared ? 0.f : FMath::Clamp((Left - Right) / Strength * AedirLoadRollPerRatio, -AedirLoadRollMax, AedirLoadRollMax);
		LoadRoll = AedirDtInterp(LoadRoll, RollTarget, DeltaTime, AedirLoadRollInterpSpeed);
	}
	const FRotator BalanceLean = BalanceComponent ? BalanceComponent->GetPelvisLean() : FRotator::ZeroRotator;
	// The stride turn of the hips and, against them, of the chest; held back in a fighting stance and when stepping sideways
	// or back.
	const float StrideTurnScale = ArmBlend * GaitSwagger * FMath::Lerp(1.f, StanceStrideTurnShare, FMath::Max(StanceAlpha, FistStanceAlpha))
		* FMath::Lerp(1.f, ArmSideScale, SideAlpha) * FMath::Lerp(1.f, ArmBackScale, BackAlpha);
	const float PelvisYaw = FMath::Sin(2.f * UE_PI * Phase) * FMath::Lerp(WalkPelvisTurnDegrees, RunPelvisTurnDegrees, RunBlend) * StrideTurnScale;
	const float ChestStrideYaw = -FMath::Sin(2.f * UE_PI * (Phase - ArmPhaseLag)) * FMath::Lerp(WalkChestTurnDegrees, RunChestTurnDegrees, RunBlend) * StrideTurnScale;
	// A low reach hinges at the hips as well as along the spine: half of the bend tips the pelvis forward.
	const float ReachLean = Interaction ? Interaction->GetReachLeanDegrees() : 0.f;
	// A swing turns the hips with it, as far as they go over the planted feet, and the spine twists the rest.
	const float SwingTurn = SmoothedSwingTwist * (1.f + AedirSwingPelvisShare);
	const float SwingHips = FMath::Clamp(SwingTurn * SwingHipsShare, -SwingHipsMaxDegrees, SwingHipsMaxDegrees);
	GaitState.PelvisRotation = FRotator(BalanceLean.Pitch - ReachLean * AedirReachHipHingeShare, PelvisYaw + SwingHips + BalanceLean.Yaw, BalanceLean.Roll + TrunkInertia.Y + LoadRoll);

	float LookYaw = MovementComponent->GetYawDeltaToControl();
	float LookPitch = FMath::Clamp(FRotator::NormalizeAxis(CreatureOwner->GetControlRotation().Pitch), -MaxLookPitchDegrees, MaxLookPitchDegrees);
	// One nobody plays looks where its attention is, without turning the body to it.
	if (bAttentionOn)
	{
		LookYaw = AttentionYaw;
		LookPitch = FMath::Clamp(AttentionPitch, -MaxLookPitchDegrees, MaxLookPitchDegrees);
	}
	// Lying awake on the ground, the look is taken about the chest as it lies, not about the capsule: the neck, the head and
	// the waist turn to where the eyes go as they would standing, and the muscles hold the body to that.
	// Starting to get up it goes over from that look to the body's own over DownLookHandoverSeconds.
	if (BalanceComponent && BalanceComponent->IsRagdoll() && !BalanceComponent->IsHoisting() && !BalanceComponent->IsGettingUp())
	{
		DownLookHandover = 1.f;
	}
	else
	{
		DownLookHandover = FMath::Max(DownLookHandover - DeltaTime / FMath::Max(DownLookHandoverSeconds, 0.01f), 0.f);
	}
	float DownYaw = LookYaw;
	float DownPitch = LookPitch;
	if (DownLookHandover > 0.f && DownLookAngles(DownYaw, DownPitch))
	{
		const float Kept = FMath::SmoothStep(0.f, 1.f, DownLookHandover);
		LookYaw += FMath::FindDeltaAngleDegrees(LookYaw, DownYaw) * Kept;
		LookPitch = FMath::Lerp(LookPitch, DownPitch, Kept);
	}

	// The trunk leans the way the body runs, forward going forward and back going backwards, and rocks with the strides.
	const float RunRock = FMath::Sin(4.f * UE_PI * Phase) * RunStridePitchDegrees * RunBlend * GaitSwagger;
	// Going back the lean is kept smaller (BackRunLeanShare): a runner backing away leans back far less than one going on leans in.
	const float RunLeanShare = LocalDirection.X < 0.0 ? FMath::Lerp(1.f, BackRunLeanShare, static_cast<float>(-LocalDirection.X)) : 1.f;
	GaitState.SpineLeanPitch = -MaxRunForwardLeanDegrees * SpeedAlpha * RunLeanShare * static_cast<float>(LocalDirection.X) - RunRock + BalanceLean.Pitch * BalanceLeanSpineShare + LookPitch * SpinePitchShare + TrunkInertia.X;
	GaitState.SpineLeanPitch -= ReachLean * (1.f - AedirReachHipHingeShare);
	// Crouching bends the spine forward too, the body does not just sink on its legs.
	// Giving up it sinks with the trunk up, not bent over.
	const float CrouchLean = CreatureOwner->Gesture ? FMath::Lerp(1.f, CreatureOwner->Gesture->SurrenderCrouchLeanShare, FMath::SmoothStep(0.f, 1.f, CreatureOwner->Gesture->GetSurrenderShare())) : 1.f;
	GaitState.SpineLeanPitch -= CrouchSpineLeanDegrees * CrouchAlpha * CrouchLean;
	GaitState.SpineLeanPitch -= LieDownTrunkLeanDegrees * LieDown;
	GaitState.SpineLeanPitch -= StanceSpineLeanDegrees * StanceAlpha * (1.f - CrouchAlpha);
	GaitState.SpineLeanPitch -= ProtectiveSpineLeanDegrees * ProtectiveAlpha;
	// Backward positive: the torso leans back to bring the kicking leg up.
	GaitState.SpineLeanPitch += KickSpineLeanDegrees * KickAlpha;
	SmoothedPunchLean = AedirDtInterp(SmoothedPunchLean, Combat ? Combat->GetPunchLeanDegrees() : 0.f, DeltaTime, AedirPunchLeanInterpSpeed);
	GaitState.SpineLeanPitch -= SmoothedPunchLean;
	// A headbutt draws the trunk back and throws it forward with the head, the hips going into it.
	if (const float Butt = Combat ? Combat->GetHeadbuttShare() : 0.f; Butt != 0.f)
	{
		GaitState.SpineLeanPitch -= Butt * (Butt > 0.f ? Combat->HeadbuttLeanDegrees : Combat->HeadbuttBackDegrees);
		GaitState.HipForwardOffset += FMath::Max(Butt, 0.f) * Combat->HeadbuttHipForwardCm * ActorScale;
	}
	// The spine gives with a vertical blow: it bends into one that goes down and arches under one raised overhead.
	SmoothedSwingBend = AedirDtInterp(SmoothedSwingBend, Combat ? Combat->GetSwingBendDegrees() : 0.f, DeltaTime, AedirSwingTwistInterpSpeed);
	GaitState.SpineLeanPitch -= SmoothedSwingBend;
	// A bad wound still bleeding in the chest, the belly or the hips bends the waist forward over it.
	{
		float TrunkHurt = 0.f;
		const UWorld* WoundWorld = GetWorld();
		const bool bPainBends = CVarAedirPainBend.GetValueOnGameThread() != 0;
		if (Wounds && WoundWorld && !(BalanceComponent && BalanceComponent->IsRagdoll()))
		{
			const AGameStateBase* GameState = WoundWorld->GetGameState();
			const double ServerNow = GameState ? GameState->GetServerWorldTimeSeconds() : WoundWorld->GetTimeSeconds();
			for (const FAedirWound& Wound : Wounds->ActiveWounds)
			{
				const FString Bone = Wound.Bone.ToString();
				const float Severity = Wound.GetSeverity();
				// The pain bend answers wounds and lost limbs itself (PosePain).
				if (!bPainBends && (Bone.StartsWith(TEXT("spine")) || Bone == TEXT("pelvis")) && Severity >= TrunkWoundBendFromSeverity
					&& UAedirWoundComponent::ComputeBleedRate(Wound.Type, Severity, static_cast<float>(ServerNow - Wound.StartServerTime)) > 0.f)
				{
					TrunkHurt = FMath::Max(TrunkHurt, (Severity - TrunkWoundBendFromSeverity) / FMath::Max(1.f - TrunkWoundBendFromSeverity, 0.05f));
				}
			}
			// A limb broken or cut off bends the body over the same way.
			for (int32 Limb = 0; Limb < 4; ++Limb)
			{
				const int32 Level = Wounds->GetBreakLevel(static_cast<EAedirLimb>(Limb));
				if (Level > 0)
				{
					TrunkHurt = FMath::Max(TrunkHurt, FMath::Lerp(LimbHurtBendMinMax.X, LimbHurtBendMinMax.Y, (Level - 1) / 2.f));
				}
			}
			if (!bPainBends && Wounds->HasSevered())
			{
				TrunkHurt = FMath::Max(TrunkHurt, LimbLostBend);
			}
		}
		SmoothedWoundBend = AedirDtInterp(SmoothedWoundBend, FMath::SmoothStep(0.f, 1.f, FMath::Clamp(TrunkHurt * 1.5f, 0.f, 1.f)) * (CreatureOwner->Stats && CreatureOwner->Stats->IsDead() ? 0.f : 1.f), DeltaTime, TrunkWoundBendInSpeed);
		// Leaning over to go down on its side from its knees, it comes up out of this bend too.
		const float Upright = 1.f - FMath::SmoothStep(0.f, 1.f, MortalSideLean);
		GaitState.SpineLeanPitch -= SmoothedWoundBend * TrunkWoundBendDegrees * Upright;
		GaitState.HipForwardOffset -= SmoothedWoundBend * TrunkWoundHipBackCm * ActorScale * Upright;
	}
	// Landing, the hips fold as the knees do: the trunk comes forward over the feet and the seat goes back.
	{
		const float DipCm = LandingDipCm / FMath::Max(ActorScale, 0.01f);
		GaitState.SpineLeanPitch -= DipCm * LandingLeanDegreesPerCm;
		GaitState.HipForwardOffset -= DipCm * LandingHipBackPerCm * ActorScale;
	}
	// The trunk drawn tight a moment after a blow on it.
	{
		TrunkFlinchAge += DeltaTime;
		const float In = FMath::SmoothStep(0.f, 1.f, TrunkFlinchAge / FMath::Max(TrunkFlinchInSeconds, 0.01f));
		const float Out = 1.f - FMath::SmoothStep(0.f, 1.f, (TrunkFlinchAge - TrunkFlinchInSeconds - TrunkFlinchHoldSeconds) / FMath::Max(TrunkFlinchOutSeconds, 0.01f));
		TrunkFlinchDrawn = (BalanceComponent && BalanceComponent->IsRagdoll()) || (CreatureOwner->Stats && CreatureOwner->Stats->IsDead()) ? 0.f : In * Out;
		GaitState.HitLean = FRotator(-TrunkFlinchPitch * TrunkFlinchDrawn, 0.f, 0.f);
		static const IConsoleVariable* FlinchLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		if (FlinchLog && FlinchLog->GetInt() != 0 && TrunkFlinchAge < 1.2f && GFrameCounter % 6 == 0 && CreatureOwner->GetMesh())
		{
			// Where the chest has gone over the hips, forward and to the right, in the body's frame.
			const FVector Over = CreatureOwner->GetActorTransform().InverseTransformVectorNoScale(CreatureOwner->GetMesh()->GetBoneLocation(TEXT("spine_05")) - CreatureOwner->GetMesh()->GetBoneLocation(TEXT("pelvis")));
			UE_LOG(LogAedir, Log, TEXT("[Flinch] %s %.2f s after a blow on the trunk: drawn %.2f (%.0f forward, %.0f to the right), the chest %.1f cm ahead of the hips and %.1f to the right"), *GetNameSafe(CreatureOwner), TrunkFlinchAge, TrunkFlinchDrawn, TrunkFlinchPitch, TrunkFlinchRoll, Over.X, Over.Y);
		}
	}
	const float TwistTarget = FMath::Clamp(LookYaw * SpineTwistScale, -SpineTwistLimitDegrees, SpineTwistLimitDegrees);
	SmoothedSpineTwist = AedirDtInterp(SmoothedSpineTwist, TwistTarget, DeltaTime, LookInterpSpeed);
	SmoothedSwingTwist = AedirDtInterp(SmoothedSwingTwist, Combat ? Combat->GetSwingTwistDegrees() : 0.f, DeltaTime, AedirSwingTwistInterpSpeed);
	GaitState.SpineTwistYaw = SmoothedSpineTwist + SwingTurn - SwingHips + (Interaction ? Interaction->GetReachTwistDegrees() : 0.f);
	// The spine carries the chest from the hips' turn round to its own.
	GaitState.SpineTwistYaw += ChestStrideYaw - PelvisYaw + ClutchTrunkTurnNow;

	const float CrouchLift = CrouchHeadLiftDegrees * CrouchAlpha * CrouchLean;
	// The glance at a targeted item comes on top of the view's turn, split between the head and the neck.
	const FVector2D HeadGlance = ItemGlanceTurn * (1.f - ItemGlanceNeckShare);
	const FVector2D NeckGlance = ItemGlanceTurn * ItemGlanceNeckShare;
	// V held: the head and neck alone take the camera's way, on top of the view's look.
	UpdateFreeLook(DeltaTime, LookYaw, LookPitch);
	const FRotator HeadTarget(
		LookPitch * HeadPitchShare + TrunkInertia.X * AedirInertiaHeadShare + CrouchLift * (1.f - CrouchHeadLiftNeckShare) + static_cast<float>(HeadGlance.X) + FreeLookPitch * (1.f - FreeLookNeckShare),
		FMath::Clamp(LookYaw * HeadYawScale, -HeadYawLimitDegrees, HeadYawLimitDegrees) + static_cast<float>(HeadGlance.Y) + FreeLookYaw * (1.f - FreeLookNeckShare),
		0.f);
	const FRotator NeckTarget(
		LookPitch * NeckPitchShare + CrouchLift * CrouchHeadLiftNeckShare + static_cast<float>(NeckGlance.X) + FreeLookPitch * FreeLookNeckShare,
		FMath::Clamp(LookYaw * NeckYawScale, -NeckYawLimitDegrees, NeckYawLimitDegrees) + static_cast<float>(NeckGlance.Y) + FreeLookYaw * FreeLookNeckShare,
		0.f);
	// The chest turns with a swing, a punch or a reach, and the neck and head turn back against it: the eyes stay on the
	// enemy ahead, not on the weapon.
	const UAedirFistArms* WaistFists = CreatureOwner ? CreatureOwner->FindComponentByClass<UAedirFistArms>() : nullptr;
	const float ChestTurn = SmoothedSwingTwist * (1.f + AedirSwingPelvisShare) + (Interaction ? Interaction->GetReachTwistDegrees() : 0.f) + (WaistFists ? WaistFists->GetWaistYaw() : 0.f) + ChestStrideYaw;
	// The stride's turn of the chest comes and goes every step, too quickly for the look's easing: the neck and head take it
	// back as it is, else the head was late on it and swung with the strides.
	const float SteadyTurn = ChestTurn - ChestStrideYaw;
	const FRotator HeadKept(HeadTarget.Pitch, HeadTarget.Yaw - SteadyTurn * AedirHeadKeepsAheadShare, HeadTarget.Roll);
	const FRotator NeckKept(NeckTarget.Pitch, NeckTarget.Yaw - SteadyTurn * (1.f - AedirHeadKeepsAheadShare), NeckTarget.Roll);
	// Eased on from where the look was last frame, without the stride's part it had then.
	const FRotator SteadyHead = AedirDtInterpR(GaitState.HeadLookRotation + FRotator(0.f, HeadStrideCounter, 0.f), HeadKept, DeltaTime, LookInterpSpeed);
	GaitState.NeckLookRotation.Pitch += PainNeckPitch;
	PainNeckPitch = 0.f;
	const FRotator SteadyNeck = AedirDtInterpR(GaitState.NeckLookRotation + FRotator(0.f, NeckStrideCounter, 0.f), NeckKept, DeltaTime, LookInterpSpeed);
	HeadStrideCounter = ChestStrideYaw * StrideHeadCounterShare * AedirHeadKeepsAheadShare;
	NeckStrideCounter = ChestStrideYaw * StrideHeadCounterShare * (1.f - AedirHeadKeepsAheadShare);
	GaitState.HeadLookRotation = SteadyHead - FRotator(0.f, HeadStrideCounter, 0.f);
	GaitState.NeckLookRotation = SteadyNeck - FRotator(0.f, NeckStrideCounter, 0.f);

	ArmBlend = AedirDtInterp(ArmBlend, bMoving ? 1.f : 0.f, DeltaTime, ArmBlendInterpSpeed);
	const float DirectionalArmScale = FMath::Lerp(1.f, ArmSideScale, SideAlpha) * FMath::Lerp(1.f, ArmBackScale, BackAlpha);
	const float ArmAmplitude = FMath::Lerp(MaxArmSwingWalkDegrees, MaxArmSwingRunDegrees, SpeedAlpha * SpeedAlpha) * DirectionalArmScale * ArmBlend * GaitSwagger;
	// The arms follow the legs: their swing is a little behind the stride phase.
	GaitState.ArmSwingLeft = FMath::Sin(2.f * UE_PI * (Phase + 0.5f - ArmPhaseLag)) * ArmAmplitude;
	GaitState.ArmSwingRight = FMath::Sin(2.f * UE_PI * (Phase - ArmPhaseLag)) * ArmAmplitude;
	// The swing as the stride gives it, before a held weapon or a reach calms it: where the hand is in its pendulum.
	const float StrideSwingLeft = GaitState.ArmSwingLeft;
	const float StrideSwingRight = GaitState.ArmSwingRight;
	GaitState.ArmSwingLeft *= 1.f - LeftReachAlpha;
	GaitState.ArmSwingRight *= 1.f - RightReachAlpha;
	// A hand with a weapon in it is carried steady and hardly swings; the free one swings for both.
	if (const UAedirInteractionComponent* Hands = CreatureOwner ? CreatureOwner->Interaction.Get() : nullptr)
	{
		const auto Armed = [Hands](EAedirHand Hand)
		{
			const AAedirItemActor* Item = Hands->GetHeldItem(Hand);
			return Item && Item->ItemClass == EAedirItemClass::Weapon;
		};
		GaitState.ArmSwingLeft *= Armed(EAedirHand::Left) ? AedirArmedArmSwingShare : 1.f;
		GaitState.ArmSwingRight *= Armed(EAedirHand::Right) ? AedirArmedArmSwingShare : 1.f;
	}
	// A hand held to a hurt place does not swing, nor an arm the other hand holds on to.
	if (const USkeletalMeshComponent* SwingBody = CreatureOwner ? CreatureOwner->GetMesh() : nullptr)
	{
		const float Near = ClutchHeldArmNearCm * static_cast<float>(ActorTransform.GetScale3D().X);
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			const TCHAR* Suffix = Slot == 0 ? TEXT("_l") : TEXT("_r");
			const FVector Shoulder = SwingBody->GetBoneLocation(FName(FString(TEXT("upperarm")) + Suffix));
			const FVector Elbow = SwingBody->GetBoneLocation(FName(FString(TEXT("lowerarm")) + Suffix));
			const FVector Wrist = SwingBody->GetBoneLocation(FName(FString(TEXT("hand")) + Suffix));
			const FVector& Held = ClutchPlace[1 - Slot];
			const bool bHeld = ClutchAlpha[1 - Slot] > 0.f && FMath::Min(FMath::PointDistToSegment(Held, Shoulder, Elbow), FMath::PointDistToSegment(Held, Elbow, Wrist)) < Near;
			const float Still = FMath::Max(FMath::Clamp(ClutchAlpha[Slot], 0.f, 1.f), bHeld ? FMath::Clamp(ClutchAlpha[1 - Slot], 0.f, 1.f) : 0.f);
			(Slot == 0 ? GaitState.ArmSwingLeft : GaitState.ArmSwingRight) *= 1.f - Still;
		}
	}
	const float BalanceNow = BalanceComponent ? BalanceComponent->GetBalance() : 1.f;
	GaitState.ArmBalanceSpread = AedirDtInterp(GaitState.ArmBalanceSpread, FMath::Clamp((0.85f - BalanceNow) / 0.5f, 0.f, 1.f), DeltaTime, 10.f);
	GaitState.ArmRunSpread = RunBlend * RunArmSpreadShare;
	// Running, each upper arm rolls outward about its own length as the hand passes the waist (the bottom of its swing), the
	// more so over clothes and armour worn there, and back as the arm swings up.
	// The worn clothes are only looked through while running: standing or walking there is no roll to size.
	const float TwistAtBottom = RunBlend > 0.f ? RunBlend * (RunArmTwistDegrees + (RunArmClearanceCm + WaistWornThicknessCm()) * RunArmTwistDegreesPerCm) : 0.f;
	const auto TwistFor = [&](float Swing)
	{
		const float From = static_cast<float>(RunArmTwistFadeSwingDegreesMinMax.X);
		const float To = FMath::Max(static_cast<float>(RunArmTwistFadeSwingDegreesMinMax.Y), From + 0.1f);
		return TwistAtBottom * (1.f - FMath::SmoothStep(From, To, FMath::Abs(Swing)));
	};
	GaitState.RunArmTwistLeft = TwistFor(StrideSwingLeft);
	GaitState.RunArmTwistRight = TwistFor(StrideSwingRight);
	const UAedirInteractionComponent* Hands = CreatureOwner ? CreatureOwner->Interaction.Get() : nullptr;
	// A blade the fists hold is theirs: the older weapon code does not turn its hand, neither raised nor carried.
	const UAedirFistArms* BladeFists = CreatureOwner ? CreatureOwner->FindComponentByClass<UAedirFistArms>() : nullptr;
	const auto ReadWeaponAim = [Combat, Hands, DeltaTime, BladeFists](EAedirHand Hand, FVector& OutDirection, float& OutAlpha)
	{
		FVector Direction = FVector::ForwardVector;
		float Alpha = 0.f;
		if (Combat && !(BladeFists && BladeFists->IsArmed(Hand)) && Combat->GetWeaponAim(Hand, Direction, Alpha))
		{
			// Reversed in the hand, what strikes comes out by the little finger: the hand is pointed the other way round.
			const AAedirItemActor* Held = Hands ? Hands->GetHeldItem(Hand) : nullptr;
			OutDirection = Held && Held->IsAimedReversed() ? -Direction : Direction;
			OutAlpha = FMath::FInterpConstantTo(OutAlpha, Alpha, DeltaTime, 1.f / AedirWeaponAimFadeSeconds);
		}
		else
		{
			OutAlpha = FMath::FInterpConstantTo(OutAlpha, 0.f, DeltaTime, 1.f / AedirWeaponAimFadeSeconds);
		}
	};
	ReadWeaponAim(EAedirHand::Left, GaitState.LeftWeaponDirWorld, GaitState.LeftWeaponAimAlpha);
	ReadWeaponAim(EAedirHand::Right, GaitState.RightWeaponDirWorld, GaitState.RightWeaponAimAlpha);
	GaitState.LeftWristFrontShare = FMath::FInterpConstantTo(GaitState.LeftWristFrontShare, Combat && Combat->IsHangingWeapon(EAedirHand::Left) ? 1.f : 0.f, DeltaTime, 1.f / AedirWeaponAimFadeSeconds);
	GaitState.RightWristFrontShare = FMath::FInterpConstantTo(GaitState.RightWristFrontShare, Combat && Combat->IsHangingWeapon(EAedirHand::Right) ? 1.f : 0.f, DeltaTime, 1.f / AedirWeaponAimFadeSeconds);
	if (Combat)
	{
		GaitState.LeftHangDegrees = Combat->GetHangWristDegrees(EAedirHand::Left);
		GaitState.RightHangDegrees = Combat->GetHangWristDegrees(EAedirHand::Right);
	}
	const auto ReadArmShape = [Combat, DeltaTime](EAedirHand Hand, float& OutWristDegrees, FVector& OutHint, float& OutHintAlpha)
	{
		// Held out with the arms straight, the blade runs on from the forearm almost in line (still 30).
		const float WristTarget = FMath::Lerp(FMath::Lerp(AedirWristLooseDegrees, AedirWristFirmDegrees, Combat ? Combat->GetWristFirmShare(Hand) : 0.f), AedirWristHeldOutDegrees, Combat ? Combat->GetHeldOutShare(Hand) : 0.f);
		OutWristDegrees = FMath::FInterpConstantTo(OutWristDegrees, WristTarget, DeltaTime, (AedirWristFirmDegrees - AedirWristHeldOutDegrees) / AedirWeaponAimFadeSeconds);
		FVector Hint = FVector::ZeroVector;
		float HintAlpha = 0.f;
		if (Combat && Combat->GetElbowHint(Hand, Hint, HintAlpha))
		{
			OutHint = Hint;
		}
		OutHintAlpha = FMath::FInterpConstantTo(OutHintAlpha, HintAlpha, DeltaTime, 1.f / AedirWeaponAimFadeSeconds);
	};
	ReadArmShape(EAedirHand::Left, GaitState.LeftWristMinDegrees, GaitState.LeftElbowHint, GaitState.LeftElbowHintAlpha);
	ReadArmShape(EAedirHand::Right, GaitState.RightWristMinDegrees, GaitState.RightElbowHint, GaitState.RightElbowHintAlpha);
	// A hand held to a hurt place has its elbow out to its own side, the forearm across the body; up at the neck or the face
	// it hangs under the hand.
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const USkeletalMeshComponent* HintBody = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
		const float Below = HintBody ? static_cast<float>(FVector::DotProduct(HintBody->GetBoneLocation(Slot == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r")) - ClutchPlace[Slot], ClutchUp))
			/ FMath::Max(static_cast<float>(ActorTransform.GetScale3D().X), 0.1f) : 0.f;
		FVector Want = FVector::ZeroVector;
		const float Hold = FMath::Clamp(ClutchAlpha[Slot], 0.f, 1.f) * ReadClutchElbowHint(Slot, Below, Want);
		if (Hold <= KINDA_SMALL_NUMBER)
		{
			continue;
		}
		FVector& Hint = Slot == 0 ? GaitState.LeftElbowHint : GaitState.RightElbowHint;
		float& HintAlpha = Slot == 0 ? GaitState.LeftElbowHintAlpha : GaitState.RightElbowHintAlpha;
		Hint = (HintAlpha > KINDA_SMALL_NUMBER ? FMath::Lerp(Hint.GetSafeNormal(), Want, Hold) : Want).GetSafeNormal();
		HintAlpha = FMath::Max(HintAlpha, Hold);
	}
	GaitState.LeftArmLedShare = FMath::FInterpConstantTo(GaitState.LeftArmLedShare, Combat ? Combat->GetArmLedShare(EAedirHand::Left) : 0.f, DeltaTime, 1.f / AedirWeaponAimFadeSeconds);
	GaitState.RightArmLedShare = FMath::FInterpConstantTo(GaitState.RightArmLedShare, Combat ? Combat->GetArmLedShare(EAedirHand::Right) : 0.f, DeltaTime, 1.f / AedirWeaponAimFadeSeconds);
	GaitState.KickLeftLeg = bKickLeftLeg;
	GaitState.KickDirectionWorld = Combat ? Combat->GetKickDirection() : FVector::ForwardVector;
	GaitState.KickKneeShare = bKicking ? FMath::Clamp(KickAlpha * 2.f, 0.f, 1.f) : 0.f;
	GaitState.KickToePoint = Combat ? Combat->GetKickToePoint() : 0.f;
	GaitState.ObjectAlpha = 0.f;
	if (Combat)
	{
		Combat->GetObjectCarry(GaitState.ObjectCenterWorld, GaitState.ObjectRadiusCm, GaitState.ObjectAlpha);
	}
	EAedirHand GripSecondary = EAedirHand::Left;
	GaitState.GripSecondaryHand = -1;
	if (Combat && Combat->GetSecondaryGrip(GripSecondary, GaitState.GripPointInPrimaryHand, GaitState.GripBladeInPrimaryHand, GaitState.GripAlpha))
	{
		GaitState.GripSecondaryHand = static_cast<int32>(GripSecondary);
		GaitState.GripOverhand = Combat->GetHalfSwordShare();
	}
	GaitState.LeftArmReachAlpha = LeftReachAlpha;
	GaitState.RightArmReachAlpha = RightReachAlpha;
	GaitState.HandJobAlpha[0] = HandJobNow[0];
	GaitState.HandJobAlpha[1] = HandJobNow[1];
	GaitState.LeftReachTargetWorld = LeftReachTarget;
	GaitState.RightReachTargetWorld = RightReachTarget;
	GaitState.FistAlphaLeft = Combat ? FMath::Clamp(Combat->GetFistAlpha(EAedirHand::Left), 0.f, 1.f) : 0.f;
	GaitState.FistAlphaRight = Combat ? FMath::Clamp(Combat->GetFistAlpha(EAedirHand::Right), 0.f, 1.f) : 0.f;
	FillFistArms(Interaction);
	// A broken arm's hand hangs open: it closes on nothing.
	if (const UAedirWoundComponent* HandWounds = CreatureOwner->Wounds.Get())
	{
		GaitState.FistAlphaLeft = HandWounds->HasUselessHand(true) ? 0.f : GaitState.FistAlphaLeft;
		GaitState.FistAlphaRight = HandWounds->HasUselessHand(false) ? 0.f : GaitState.FistAlphaRight;
	}
	ApplyGestureToState();
	// Loose arms hang straight while standing; the elbows start to break with the walking and running speed.
	GaitState.ElbowBend = FMath::Lerp(ElbowBendWalkDegrees, ElbowBendRunDegrees, SpeedAlpha * SpeedAlpha) * ArmBlend;
	// Creeping, out of the stance, the arms are drawn in with the elbows bent.
	GaitState.ElbowBend = FMath::Max(GaitState.ElbowBend, CrouchElbowBendDegrees * CrouchAlpha * (1.f - FMath::Max(StanceAlpha, FistStanceAlpha)));
	GaitState.KneeBend = FMath::Max(Lift[0], Lift[1]) * KneeBendMaxDegrees + ReachLowerAlpha * KneeBendMaxDegrees;
	GaitState.KneeBend += StanceKneeBendDegrees * SinkAlpha;

	// Breathing, idle sway, weight shift and inertia. Every term is zero while dead.
	const bool bDead = CreatureOwner->Stats && CreatureOwner->Stats->IsDead();
	const float Alive = bDead ? 0.f : 1.f;
	GaitState.MotionAlpha = Alive;
	GaitState.HeelPeelShare = AedirDtInterp(GaitState.HeelPeelShare, bMoving || bAirborne ? 1.f : 0.f, DeltaTime, HeelPeelInterpSpeed);
	MotionClock += DeltaTime;

	const float StaminaFraction = CreatureOwner->Stats ? FMath::Clamp(CreatureOwner->Stats->GetStaminaFraction(), 0.f, 1.f) : 1.f;
	// Exertion is the stamina deficit, plus walking and running effort on top.
	const float Exertion = FMath::Clamp((1.f - StaminaFraction) + SpeedAlpha * FMath::Lerp(0.25f, 1.f, RunBlend), 0.f, 1.f);
	GaitState.BreathExertion = Exertion;
	GaitState.BreathPhase = WrapUnit(GaitState.BreathPhase + FMath::Lerp(BreathRateMinHz, BreathRateMaxHz, Exertion) * DeltaTime);

	// Inertia: planar acceleration of the body in the actor frame, and the turn rate of the actor.
	const FVector PlanarVelocity(Velocity.X, Velocity.Y, 0.f);
	const float ActorYaw = CreatureOwner->GetActorRotation().Yaw;
	if (!bMotionInitialized)
	{
		PreviousPlanarVelocity = PlanarVelocity;
		PreviousActorYaw = ActorYaw;
		bMotionInitialized = true;
	}

	const FVector Acceleration = (PlanarVelocity - PreviousPlanarVelocity) / DeltaTime;
	PreviousPlanarVelocity = PlanarVelocity;
	SmoothedAcceleration = AedirDtInterpV(SmoothedAcceleration, Acceleration, DeltaTime, InertiaSmoothingSpeed);
	const FVector LocalAcceleration = ActorTransform.InverseTransformVectorNoScale(SmoothedAcceleration);

	const float YawRate = FRotator::NormalizeAxis(ActorYaw - PreviousActorYaw) / DeltaTime;
	PreviousActorYaw = ActorYaw;
	SmoothedYawRate = AedirDtInterp(SmoothedYawRate, YawRate, DeltaTime, InertiaSmoothingSpeed);

	const float ForwardLoad = FMath::Clamp(LocalAcceleration.X / InertiaAccelerationScaleCm, -1.f, 1.f);
	const float RightLoad = FMath::Clamp(LocalAcceleration.Y / InertiaAccelerationScaleCm, -1.f, 1.f);
	const float TurnLoad = FMath::Clamp(SmoothedYawRate / YawRateScaleDegreesPerSecond, -1.f, 1.f);
	const float InertiaPitch = FMath::Clamp(-ForwardLoad * InertiaLeanPitchDegrees, -InertiaLeanLimitDegrees, InertiaLeanLimitDegrees) * Alive;
	const float InertiaRoll = FMath::Clamp(RightLoad * InertiaLeanRollDegrees + TurnLoad * YawRateLeanDegrees, -InertiaLeanLimitDegrees, InertiaLeanLimitDegrees) * Alive;
	GaitState.SpineLeanPitch += InertiaPitch;
	// The waist bends with the fists' guard raised or lowered.
	if (const UAedirFistArms* Fists = CreatureOwner->FindComponentByClass<UAedirFistArms>())
	{
		GaitState.SpineLeanPitch += Fists->GetWaistPitch();
		// The hips take their share of the waist's turn and the spine twists the rest above them.
		GaitState.PelvisRotation.Yaw += Fists->GetWaistHipsYaw();
		GaitState.SpineTwistYaw += Fists->GetWaistYaw() - Fists->GetWaistHipsYaw();
		static const IConsoleVariable* WaistLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		if (WaistLog && WaistLog->GetInt() != 0 && GFrameCounter % 6 == 0 && CreatureOwner->IsPlayerControlled() && CreatureOwner->GetMesh())
		{
			// How far round the chest and the hips are turned from the body's facing, as the bones stand.
			const USkeletalMeshComponent* Mesh = CreatureOwner->GetMesh();
			const FTransform& Frame = CreatureOwner->GetActorTransform();
			const auto Facing = [&Frame](const FVector& Across)
			{
				const FVector Local = Frame.InverseTransformVectorNoScale(Across);
				return FMath::RadiansToDegrees(FMath::Atan2(-Local.X, Local.Y));
			};
			const float ChestYaw = Facing(Mesh->GetBoneLocation(TEXT("clavicle_r")) - Mesh->GetBoneLocation(TEXT("clavicle_l")));
			const float HipsYaw = Facing(Mesh->GetBoneLocation(TEXT("thigh_r")) - Mesh->GetBoneLocation(TEXT("thigh_l")));
			UE_LOG(LogAedir, Log, TEXT("[Waist] %s chest turned %.0f deg, hips %.0f: waist %.0f, swing %.0f, spine twist %.0f, pelvis %.0f"), *GetNameSafe(CreatureOwner), ChestYaw, HipsYaw, Fists->GetWaistYaw(), SmoothedSwingTwist, GaitState.SpineTwistYaw, GaitState.PelvisRotation.Yaw);
			const auto Spot = [&Frame, Mesh](const TCHAR* Bone) { return Frame.InverseTransformPositionNoScale(Mesh->GetBoneLocation(Bone)); };
			const auto Bend = [Mesh](const TCHAR* A, const TCHAR* B, const TCHAR* C)
			{
				const FVector Upper = (Mesh->GetBoneLocation(B) - Mesh->GetBoneLocation(A)).GetSafeNormal();
				const FVector Lower = (Mesh->GetBoneLocation(C) - Mesh->GetBoneLocation(B)).GetSafeNormal();
				return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Upper, Lower), -1.0, 1.0)));
			};
			const AAedirItemActor* Held = CreatureOwner->Interaction ? CreatureOwner->Interaction->GetHeldItem(EAedirHand::Right) : nullptr;
			const FVector Blade = Held ? Frame.InverseTransformVectorNoScale(Held->GetActorForwardVector()) : FVector::ForwardVector;
			if (const UAedirBodyControlComponent* Muscles = CreatureOwner->FindComponentByClass<UAedirBodyControlComponent>(); Muscles && Held)
			{
				const FTransform Hand = Mesh->GetBoneTransform(TEXT("hand_r"));
				const FVector BladeInHand = Hand.InverseTransformVectorNoScale(Held->GetActorForwardVector());
				const FVector PoseBlade = Frame.InverseTransformVectorNoScale(Muscles->GetPoseTransform(TEXT("hand_r")).TransformVectorNoScale(BladeInHand));
				const auto Off = [Muscles, Mesh, &Frame](const TCHAR* Bone)
				{
					const FQuat Turn = Frame.GetRotation().Inverse() * (Mesh->GetBoneQuaternion(Bone) * Muscles->GetPoseTransform(Bone).GetRotation().Inverse()) * Frame.GetRotation();
					return Turn.Rotator().ToCompactString();
				};
				UE_LOG(LogAedir, Log, TEXT("[StancePose] the pose's blade yaw %.0f pitch %.0f; the body off the pose: chest %s, upper arm %s, forearm %s, hand %s"), PoseBlade.Rotation().Yaw, PoseBlade.Rotation().Pitch, *Off(TEXT("spine_05")), *Off(TEXT("upperarm_r")), *Off(TEXT("lowerarm_r")), *Off(TEXT("hand_r")));
			}
			const FVector Fore = Spot(TEXT("hand_r")) - Spot(TEXT("lowerarm_r"));
			const FVector ForeL = Spot(TEXT("hand_l")) - Spot(TEXT("lowerarm_l"));
			UE_LOG(LogAedir, Log, TEXT("[Stance] mouse %.2f, right foot leads %d, feet ahead L %.0f R %.0f; blade yaw %.0f pitch %.0f; forearm yaw L %.0f R %.0f; elbow bent L %.0f R %.0f, over the shoulder L %.0f R %.0f cm"), Fists->GetMouseAim().X, CreatureOwner->Combat && CreatureOwner->Combat->IsLeadFootRight() ? 1 : 0,
				Spot(TEXT("foot_l")).X, Spot(TEXT("foot_r")).X, Blade.Rotation().Yaw, Blade.Rotation().Pitch, ForeL.Rotation().Yaw, Fore.Rotation().Yaw, Bend(TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l")), Bend(TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r")),
				Spot(TEXT("lowerarm_l")).Z - Spot(TEXT("upperarm_l")).Z, Spot(TEXT("lowerarm_r")).Z - Spot(TEXT("upperarm_r")).Z);
		}
	}
	GaitState.SpineLeanRoll = InertiaRoll + LocalDirection.Y * SpeedAlpha * MoveDirectionLeanRollDegrees;
	// Drawn down to the side a blow struck (set with the forward bend above).
	GaitState.HitLean.Roll = TrunkFlinchRoll * TrunkFlinchDrawn;
	GaitState.HitLeanSpineBones = HitLeanSpineBones;
	// The trunk leans off the broken leg while it bears, sparing it.
	if (BrokenLeg >= 0)
	{
		GaitState.SpineLeanRoll += BrokenSide * LimpTrunkRollDegrees * LimpBearing;
	}
	// Blows bend the trunk and it springs back.
	if (BalanceComponent)
	{
		GaitState.HeadHitSway = BalanceComponent->GetHeadSway();
		const FRotator HitSway = BalanceComponent->GetHitSway();
		GaitState.HitLean.Pitch += HitSway.Pitch;
		GaitState.HitLean.Roll += HitSway.Roll;
		GaitState.HitLean.Yaw = HitSway.Yaw;
	}

	// Idle sway and weight shift only while standing still and out of the fighting stance.
	const float IdleTarget = bStepping ? 0.f : 1.f - StanceAlpha;
	IdleBlend = AedirDtInterp(IdleBlend, IdleTarget, DeltaTime, IdleBlendInterpSpeed);
	const float IdleGate = IdleBlend * Alive;

	const float SwayA = FMath::Sin(2.f * UE_PI * IdleSwayFrequencyA * MotionClock);
	const float SwayB = FMath::Sin(2.f * UE_PI * IdleSwayFrequencyB * MotionClock + 1.7f);
	const float SwayC = FMath::Sin(2.f * UE_PI * IdleSwayFrequencyB * MotionClock);
	const float SwayD = FMath::Sin(2.f * UE_PI * IdleSwayFrequencyA * MotionClock + 2.3f);
	// Cosine eased load shift: -1 is the left leg loaded, +1 the right leg, switching every WeightShiftIntervalSeconds.
	const float LoadSide = -FMath::Cos(UE_PI * MotionClock / FMath::Max(WeightShiftIntervalSeconds, KINDA_SMALL_NUMBER));
	const float IdleLateral = (IdleSwayLateralCm * 0.5f * (SwayA + SwayB) + WeightShiftLateralCm * LoadSide) * IdleGate;
	const float IdleRoll = IdleSwayRollDegrees * 0.5f * (SwayC + SwayD) * IdleGate;

	// While walking the stance foot takes the weight and the pelvis rolls towards it. Phase is positive while the right foot is in stance.
	const float StanceSide = FMath::Sin(2.f * UE_PI * Phase);
	// The sideways hip shift is subtle in a walk (about 40%) and reaches full size only when running.
	const float LateralIntensity = bMoving ? FMath::Lerp(0.3f, 1.f, SpeedAlpha * SpeedAlpha) : 0.f;
	// Stepping without walking on (a turn on the spot, a step to the side, a step to catch the weight) the hips go over the
	// foot left standing while the other is up, with the foot as it really is in its step: on one foot the weight is over
	// that foot, not carried beside it by the hold.
	float StandingOn = FMath::Sqrt(FMath::Clamp(GaitState.LeftFootLift, 0.f, 1.f)) - FMath::Sqrt(FMath::Clamp(GaitState.RightFootLift, 0.f, 1.f));
	// Before the foot is lifted the hips are already going over the other (StepPreShiftSeconds); once it is down again that
	// lets go as fast.
	if (PreShiftFoot != INDEX_NONE)
	{
		const float Over = PreShiftFoot == 0 ? 1.f : -1.f;
		StandingOn = Over * FMath::Max(Over * StandingOn, PreShiftShare);
		if (!bSwinging[PreShiftFoot] && GaitState.LeftFootLift <= KINDA_SMALL_NUMBER && GaitState.RightFootLift <= KINDA_SMALL_NUMBER && PreShiftShare >= 1.f)
		{
			bPreShiftDone = true;
		}
		// A step given up before its foot lifted (the turn ended, the weight caught) lets the hips back too.
		const bool bAbandoned = !bPreShiftAsked && !bSwinging[PreShiftFoot];
		if (bPreShiftDone || bMoving || bAbandoned)
		{
			PreShiftShare = FMath::Max(PreShiftShare - DeltaTime / FMath::Max(StepPreShiftSeconds, 0.01f), 0.f);
			PreShiftFoot = PreShiftShare > 0.f ? PreShiftFoot : INDEX_NONE;
			bPreShiftDone = PreShiftShare > 0.f;
		}
	}
	bPreShiftAsked = false;
	const float GaitLateral = bMoving ? StanceSide * WalkWeightShiftLateralCm * LateralIntensity * Alive
		: StandingOn * StepWeightShiftLateralCm * ActorScale * Alive;
	// The pelvis drops on the side of the foot in the air, as the leg it hangs from is lifted off the ground: with the foot
	// as it really is in its step, not the phase of the stride, so the hip is lowest while the foot is up, not as it comes
	// down. The spine leans back against it (SpineCounterRollDegrees), so the trunk above stays upright.
	const float GaitRoll = (FMath::Sqrt(FMath::Clamp(GaitState.RightFootLift, 0.f, 1.f)) - FMath::Sqrt(FMath::Clamp(GaitState.LeftFootLift, 0.f, 1.f))) * WalkWeightShiftRollDegrees * GaitIntensity * Alive;

	GaitState.HipLateralOffset = IdleLateral + GaitLateral + (Interaction ? Interaction->GetReachHipSide() * ActorScale : 0.f);
	GaitState.PelvisRollDegrees = IdleRoll + GaitRoll;
	if (BrokenLeg >= 0 && !bAirborne)
	{
		// Standing, the hips are kept over the sound leg; stepping, they drop and roll onto the broken one while it bears.
		GaitState.HipLateralOffset += -BrokenSide * LimpStandSideCm * ActorScale * (1.f - LimpBearing);
		GaitState.PelvisRollDegrees += -BrokenSide * LimpRollDegrees * LimpBearing;
	}
	GaitState.SpineCounterRollDegrees = -SpineCounterRollShare * GaitState.PelvisRollDegrees;
	GaitState.HeadStabilizeRollDegrees = -HeadStabilizeRollShare * GaitState.PelvisRollDegrees;

	GaitState.Phase = Phase;
	GaitState.bStepping = bStepping;
	GaitState.bTurningInPlace = bTurning;
	GaitState.KneeUpShare = 0.f;
	if (BalanceComponent && BalanceComponent->IsGettingUp())
	{
		PoseGetUp(ActorTransform, BottomZ, ActorScale);
		// Up again, the bend comes in from upright.
		PainBend = FVector2D::ZeroVector;
		PainBendSpeed = FVector2D::ZeroVector;
	}
	else
	{
		PosePain(ActorScale, DeltaTime);
		PoseMortal(ActorTransform, BottomZ, ActorScale, DeltaTime);
	}
	GaitState.bProceduralActive = true;
	UE_CLOG(JumpStandFrames > 0, LogAedir, Display, TEXT("[GetUpWatch] %s after the step %d: right reach %.2f at %s, clutch %.2f %.2f lay %.2f %.2f, flinch %d %d, hint %.2f %.2f, object %.2f grip %.2f fists %.2f %.2f"),
		*GetNameSafe(CreatureOwner), 10 - JumpStandFrames, GaitState.RightArmReachAlpha, *ActorTransform.InverseTransformVectorNoScale(GaitState.RightReachTargetWorld - BodyMesh->GetBoneLocation(TEXT("spine_05"))).ToCompactString(),
		ClutchAlpha[0], ClutchAlpha[1], GaitState.ClutchHandAlpha[0], GaitState.ClutchHandAlpha[1], bClutchFlinch[0] ? 1 : 0, bClutchFlinch[1] ? 1 : 0,
		GaitState.LeftElbowHintAlpha, GaitState.RightElbowHintAlpha, GaitState.ObjectAlpha, GaitState.GripAlpha, GaitState.FistArmAlpha[0], GaitState.FistArmAlpha[1]);
}

namespace
{
	// One moment of getting up, in the frame of the body: forward, out to the side and up from the ground, in cm for a body
	// whose hips stand 95 cm high. Angles in degrees, forward negative.
	struct FAedirGetUpKey
	{
		float Time;
		float HipHeight;
		float HipForward;
		float PelvisPitch;
		float SpinePitch;
		float NeckPitch;
		FVector LeftFoot;
		FVector RightFoot;
		float LeftLift;
		float RightLift;
		FVector Hand;
		float HandAlpha;
		float KneeUp;
	};

	constexpr float AedirGetUpReferenceHipCm = 95.f;
	// From here on the moves hand over to the standing pose.
	constexpr float AedirGetUpHandOverFrom = 0.8f;

	// Face down: push up onto the hands and knees, bring the right foot forward, then rise off it with the hands leaving the ground.
	const FAedirGetUpKey AedirGetUpFromFront[] = {
		{ 0.f,   13.f, 0.f, -85.f, -5.f,  25.f, FVector(-82.f, 13.f, 6.f), FVector(-82.f, 13.f, 6.f), 0.3f, 0.3f, FVector(38.f, 30.f, 6.f), 1.f, 0.f },
		{ 0.32f, 50.f, 0.f, -72.f, -12.f, 35.f, FVector(-40.f, 14.f, 6.f), FVector(-40.f, 14.f, 6.f), 0.3f, 0.3f, FVector(50.f, 22.f, 6.f), 1.f, 0.f },
		{ 0.55f, 55.f, 0.f, -50.f, -18.f, 25.f, FVector(-40.f, 14.f, 6.f), FVector(32.f, 16.f, 8.f),  0.3f, 0.f,  FVector(42.f, 24.f, 6.f), 0.5f, 0.f },
		{ 0.8f,  78.f, 4.f, -22.f, -14.f, 10.f, FVector(-12.f, 12.f, 10.f), FVector(10.f, 14.f, 8.f), 0.5f, 0.f,  FVector(30.f, 24.f, 40.f), 0.f, 0.f },
	};

	// On the back: sit up propped on the hands behind while drawing the feet in to the hips with the knees up, then lean over
	// the feet and stand up on them. The knees come up from the first moment: sitting up on straight legs, the knee has no way
	// to bend that is clearly forward and turns over backwards. The body stands where the feet are drawn in to.
	const FAedirGetUpKey AedirGetUpFromBack[] = {
		{ 0.f,   12.f, -32.f, 85.f,  5.f, -15.f, FVector(56.f, 14.f, 8.f), FVector(56.f, 14.f, 8.f), 1.f, 1.f, FVector(-35.f, 30.f, 6.f), 0.6f, 0.8f },
		{ 0.28f, 13.f, -32.f, 30.f,  8.f, -10.f, FVector(28.f, 14.f, 8.f), FVector(28.f, 14.f, 8.f), 0.5f, 0.5f, FVector(-68.f, 24.f, 6.f), 1.f, 1.f },
		{ 0.52f, 14.f, -32.f, 22.f,  4.f, 0.f,   FVector(0.f, 15.f, 8.f),  FVector(0.f, 15.f, 8.f),  0.f, 0.f, FVector(-66.f, 24.f, 6.f), 1.f, 1.f },
		{ 0.8f,  45.f, -10.f, -35.f, -25.f, 15.f, FVector(0.f, 15.f, 8.f),  FVector(0.f, 15.f, 8.f),  0.f, 0.f, FVector(-30.f, 24.f, 40.f), 0.f, 0.f },
	};

	template <int32 Count>
	FAedirGetUpKey SampleGetUpKeys(const FAedirGetUpKey (&Keys)[Count], float Time)
	{
		int32 Next = 1;
		while (Next < Count - 1 && Keys[Next].Time < Time)
		{
			++Next;
		}
		const FAedirGetUpKey& A = Keys[Next - 1];
		const FAedirGetUpKey& B = Keys[Next];
		const float Alpha = FMath::SmoothStep(0.f, 1.f, FMath::Clamp((Time - A.Time) / FMath::Max(B.Time - A.Time, KINDA_SMALL_NUMBER), 0.f, 1.f));
		FAedirGetUpKey Out;
		Out.Time = Time;
		Out.HipHeight = FMath::Lerp(A.HipHeight, B.HipHeight, Alpha);
		Out.HipForward = FMath::Lerp(A.HipForward, B.HipForward, Alpha);
		Out.PelvisPitch = FMath::Lerp(A.PelvisPitch, B.PelvisPitch, Alpha);
		Out.SpinePitch = FMath::Lerp(A.SpinePitch, B.SpinePitch, Alpha);
		Out.NeckPitch = FMath::Lerp(A.NeckPitch, B.NeckPitch, Alpha);
		Out.LeftFoot = FMath::Lerp(A.LeftFoot, B.LeftFoot, Alpha);
		Out.RightFoot = FMath::Lerp(A.RightFoot, B.RightFoot, Alpha);
		Out.LeftLift = FMath::Lerp(A.LeftLift, B.LeftLift, Alpha);
		Out.RightLift = FMath::Lerp(A.RightLift, B.RightLift, Alpha);
		Out.Hand = FMath::Lerp(A.Hand, B.Hand, Alpha);
		Out.HandAlpha = FMath::Lerp(A.HandAlpha, B.HandAlpha, Alpha);
		Out.KneeUp = FMath::Lerp(A.KneeUp, B.KneeUp, Alpha);
		return Out;
	}
}

void UAedirGaitComponent::PoseGetUp(const FTransform& ActorTransform, float BottomZ, float ActorScale)
{
	const float Progress = BalanceComponent->GetGetUpProgress();
	const FAedirGetUpKey Key = BalanceComponent->GetGetUpStyle() == EAedirGetUpStyle::FromFront
		? SampleGetUpKeys(AedirGetUpFromFront, Progress)
		: SampleGetUpKeys(AedirGetUpFromBack, Progress);
	// Fully the moves until the body is nearly up, then the standing pose takes over.
	const float Weight = 1.f - FMath::SmoothStep(AedirGetUpHandOverFrom, 1.f, Progress);
	const float StandHeight = BalanceComponent->GetPelvisStandHeight();
	const float Size = StandHeight > KINDA_SMALL_NUMBER ? StandHeight / AedirGetUpReferenceHipCm : ActorScale;

	// The feet take their steps from where the moves have them once the body is up.
	if (Weight > 0.99f)
	{
		bFeetInitialized = false;
		bFeetFromAnkles = true;
	}

	// The hips, too, set out from how they lay: moved and turned from there to where the moves start.
	const float SetOut = FMath::SmoothStep(0.f, FMath::Max(BalanceComponent->GetUpSetOutShare, KINDA_SMALL_NUMBER), Progress);
	FVector HipOffset(Key.HipForward * Size, 0.f, Key.HipHeight * Size - StandHeight);
	FQuat HipTurn = FRotator(Key.PelvisPitch, 0.f, 0.f).Quaternion();
	FVector StartOffset;
	FQuat StartTurn;
	if (SetOut < 1.f && BalanceComponent->GetGetUpStartHips(StartOffset, StartTurn))
	{
		HipOffset = FMath::Lerp(StartOffset, HipOffset, SetOut);
		HipTurn = FQuat::Slerp(StartTurn, HipTurn, SetOut);
	}
	const FRotator HipRotation = HipTurn.Rotator();
	GaitState.HipOffsetZ = FMath::Lerp(GaitState.HipOffsetZ, static_cast<float>(HipOffset.Z), Weight);
	// Lifting towards the way of the keys, the hips go over that way, and the trunk leans after them.
	const FVector Lean = BalanceComponent->GetGetUpLeanLocal();
	GaitState.HipForwardOffset = FMath::Lerp(GaitState.HipForwardOffset, static_cast<float>(HipOffset.X + Lean.X), Weight);
	GaitState.HipLateralOffset = FMath::Lerp(GaitState.HipLateralOffset, static_cast<float>(HipOffset.Y + Lean.Y), Weight);
	GaitState.PelvisRotation = FMath::Lerp(GaitState.PelvisRotation, HipRotation, Weight);
	GaitState.PelvisRollDegrees *= 1.f - Weight;
	GaitState.SpineLeanPitch = FMath::Lerp(GaitState.SpineLeanPitch, Key.SpinePitch, Weight);
	GaitState.SpineLeanRoll *= 1.f - Weight;
	// Forward is a negative pitch.
	GaitState.SpineLeanRoll += static_cast<float>(Lean.Y) * GetUpLeanDegreesPerCm * Weight;
	GaitState.SpineLeanPitch -= static_cast<float>(Lean.X) * GetUpLeanDegreesPerCm * Weight;
	GaitState.SpineTwistYaw *= 1.f - Weight;
	GaitState.SpineCounterRollDegrees *= 1.f - Weight;
	GaitState.HeadStabilizeRollDegrees *= 1.f - Weight;
	GaitState.NeckLookRotation = FMath::Lerp(GaitState.NeckLookRotation, FRotator(Key.NeckPitch * 0.6f, 0.f, 0.f), Weight);
	GaitState.HeadLookRotation = FMath::Lerp(GaitState.HeadLookRotation, FRotator(Key.NeckPitch * 0.4f, 0.f, 0.f), Weight);
	GaitState.KneeUpShare = Key.KneeUp * Weight;

	// Hands and feet go on the ground under the points of the moves, wherever that ground is.
	const auto OnGround = [&](const FVector& Local, float Side)
	{
		const FVector Flat = ActorTransform.TransformPositionNoScale(FVector(Local.X * Size, Side * Local.Y * Size, 0.f));
		FVector Ground;
		FVector Normal;
		SampleGround(Flat, BottomZ, Ground, Normal);
		return Ground + FVector(0.f, 0.f, Local.Z * Size);
	};
	// The hands and feet set out from where they lay, not from where the moves would have them lie, so no limb is yanked.
	GaitState.LeftFootWorld = FMath::Lerp(GaitState.LeftFootWorld, FMath::Lerp(GetUpStartFoot[0], OnGround(Key.LeftFoot, -1.f), SetOut), Weight);
	GaitState.RightFootWorld = FMath::Lerp(GaitState.RightFootWorld, FMath::Lerp(GetUpStartFoot[1], OnGround(Key.RightFoot, 1.f), SetOut), Weight);
	GaitState.LeftFootLift = FMath::Lerp(GaitState.LeftFootLift, Key.LeftLift, Weight);
	GaitState.RightFootLift = FMath::Lerp(GaitState.RightFootLift, Key.RightLift, Weight);

	const auto PlaceHand = [&](FVector& Target, float& Alpha, float Side)
	{
		const FVector HandWorld = FMath::Lerp(GetUpStartHand[Side < 0.f ? 0 : 1], OnGround(Key.Hand, Side), SetOut);
		Target = Alpha > 0.01f ? FMath::Lerp(Target, HandWorld, Weight) : HandWorld;
		Alpha = FMath::Lerp(Alpha, Key.HandAlpha, Weight);
	};
	PlaceHand(GaitState.LeftReachTargetWorld, GaitState.LeftArmReachAlpha, -1.f);
	PlaceHand(GaitState.RightReachTargetWorld, GaitState.RightArmReachAlpha, 1.f);
	GaitState.ArmSwingLeft *= 1.f - Weight;
	GaitState.ArmSwingRight *= 1.f - Weight;
	GaitState.LeftWeaponAimAlpha *= 1.f - Weight;
	GaitState.RightWeaponAimAlpha *= 1.f - Weight;
	GaitState.LeftArmLedShare *= 1.f - Weight;
	GaitState.RightArmLedShare *= 1.f - Weight;
	GaitState.LeftElbowHintAlpha *= 1.f - Weight;
	GaitState.RightElbowHintAlpha *= 1.f - Weight;
	GaitState.ObjectAlpha *= 1.f - Weight;
	GaitState.KickToePoint *= 1.f - Weight;
	GaitState.KickKneeShare *= 1.f - Weight;
}

void UAedirGaitComponent::PosePain(float ActorScale, float DeltaTime)
{
	const UAedirWoundComponent* Wounds = CreatureOwner ? CreatureOwner->Wounds.Get() : nullptr;
	const UWorld* World = GetWorld();
	if (CVarAedirPainBend.GetValueOnGameThread() == 0 || !Wounds || !World)
	{
		PainBend = FVector2D::ZeroVector;
		PainBendSpeed = FVector2D::ZeroVector;
		return;
	}
	const double Now = World->GetTimeSeconds();
	const FVector2D Most(FMath::Max(PainMostDegrees.X, 1.0), FMath::Max(PainMostDegrees.Y, 1.0));
	// What is left of the bend's room forward, back, right and left: each pain takes its share of what the others left.
	double Room[4] = { 1.0, 1.0, 1.0, 1.0 };
	const auto Add = [&](double Forward, double Right)
	{
		Room[Forward >= 0.0 ? 0 : 1] *= 1.0 - FMath::Clamp(FMath::Abs(Forward) / Most.X, 0.0, 1.0);
		Room[Right >= 0.0 ? 2 : 3] *= 1.0 - FMath::Clamp(FMath::Abs(Right) / Most.Y, 0.0, 1.0);
	};
	// 1 in the first pain, 0 once it has eased.
	const auto Fresh = [&](double Age)
	{
		return 1.0 - FMath::SmoothStep(0.0, 1.0, FMath::Clamp((Age - PainWorstSeconds) / FMath::Max(PainEaseSeconds, 0.1f), 0.0, 1.0));
	};
	if (!(CreatureOwner->Stats && CreatureOwner->Stats->IsDead()))
	{
		// Each limb from its end in: the furthest in that came off says how much, the last to come off how fresh it is.
		static const FName Parts[4][3] = {
			{ TEXT("hand_l"), TEXT("lowerarm_l"), TEXT("upperarm_l") },
			{ TEXT("hand_r"), TEXT("lowerarm_r"), TEXT("upperarm_r") },
			{ TEXT("foot_l"), TEXT("calf_l"), TEXT("thigh_l") },
			{ TEXT("foot_r"), TEXT("calf_r"), TEXT("thigh_r") },
		};
		for (int32 Limb = 0; Limb < 4; ++Limb)
		{
			int32 Worst = INDEX_NONE;
			double Since = -1.0e6;
			for (int32 Part = 0; Part < 3; ++Part)
			{
				const int32 Slot = Limb * 3 + Part;
				const uint16 Bit = static_cast<uint16>(1 << Slot);
				if (!Wounds->IsSevered(Parts[Limb][Part]))
				{
					PainLostKnown &= ~Bit;
					continue;
				}
				if ((PainLostKnown & Bit) == 0)
				{
					PainLostKnown |= Bit;
					// Gone already when the body came into the world, the pain has long eased.
					PainLostTime[Slot] = bPainLooked ? Now : Now - PainWorstSeconds - PainEaseSeconds;
				}
				Worst = Part;
				Since = FMath::Max(Since, PainLostTime[Slot]);
			}
			if (Worst != INDEX_NONE)
			{
				const FVector2D& Range = Limb >= 2 ? (Worst == 0 ? PainLostFootDegreesMinMax : PainLostLegDegreesMinMax) : Worst == 0 ? PainLostHandDegreesMinMax : Worst == 1 ? PainLostForearmDegreesMinMax : PainLostArmDegreesMinMax;
				const double Pain = Fresh(Now - Since);
				Add(FMath::Lerp(Range.X, Range.Y, Pain), FMath::Lerp(PainLostSideDegreesMinMax.X, PainLostSideDegreesMinMax.Y, Pain) * (Limb % 2 == 0 ? -1.0 : 1.0));
			}
		}
	}
	// The grave wounds of the trunk, each from where it lies on the body standing upright: read off the bent body, the
	// bend itself would turn its direction.
	const USkeletalMesh* Model = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	const int32 HipBone = Model ? Model->GetRefSkeleton().FindBoneIndex(TEXT("pelvis")) : INDEX_NONE;
	const int32 LeftHip = Model ? Model->GetRefSkeleton().FindBoneIndex(TEXT("thigh_l")) : INDEX_NONE;
	const int32 RightHip = Model ? Model->GetRefSkeleton().FindBoneIndex(TEXT("thigh_r")) : INDEX_NONE;
	if (HipBone != INDEX_NONE && LeftHip != INDEX_NONE && RightHip != INDEX_NONE && !(CreatureOwner->Stats && CreatureOwner->Stats->IsDead()))
	{
		const FReferenceSkeleton& Skeleton = Model->GetRefSkeleton();
		const AGameStateBase* GameState = World->GetGameState();
		const double ServerNow = GameState ? GameState->GetServerWorldTimeSeconds() : Now;
		for (const FAedirWound& Wound : Wounds->ActiveWounds)
		{
			const int32 WoundBone = Skeleton.FindBoneIndex(Wound.Bone);
			if (WoundBone == INDEX_NONE || !(Wound.Bone == TEXT("pelvis") || Wound.Bone.ToString().StartsWith(TEXT("spine"))) || !Wounds->IsGraveWound(Wound))
			{
				continue;
			}
			const FVector RightWay = (FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, RightHip).GetLocation() - FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, LeftHip).GetLocation()).GetSafeNormal2D();
			const FVector AheadWay = FVector::CrossProduct(RightWay, FVector::UpVector);
			const FTransform Rest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, WoundBone);
			// Which way it lies: the way its skin faces and where it is off the body's middle, alike.
			const FVector OffMiddle = (Rest.TransformPosition(FVector(Wound.Offset)) - FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, HipBone).GetLocation()).GetSafeNormal2D();
			const FVector Way = (OffMiddle + Rest.TransformVectorNoScale(FVector(Wound.Normal)).GetSafeNormal2D()).GetSafeNormal2D();
			const double Ahead = FVector::DotProduct(Way, AheadWay);
			const double Right = FVector::DotProduct(Way, RightWay);
			const double Deep = Wound.bToBone ? 1.0 : FMath::Clamp(Wound.Type == EAedirWoundType::Puncture ? FMath::Max(Wound.GetDeepShare(), Wound.GetSeverity()) : Wound.GetDeepShare(), 0.f, 1.f);
			const double Counts = FMath::SmoothStep(PainWoundDeepMinMax.X, FMath::Max(PainWoundDeepMinMax.Y, PainWoundDeepMinMax.X + 0.01), Deep);
			const double Pain = Counts * FMath::Lerp(static_cast<double>(PainWoundRestShare), 1.0, Fresh(ServerNow - Wound.StartServerTime));
			// Forward for the front and the flanks, turning to an arch back only for one well round on the back.
			const double Fold = FMath::Lerp(-static_cast<double>(PainBackArchShare), 1.0, FMath::SmoothStep(-0.8, -0.2, Ahead));
			Add(FMath::Lerp(PainWoundDegreesMinMax.X, PainWoundDegreesMinMax.Y, Deep) * Fold * Pain, FMath::Lerp(PainWoundSideDegreesMinMax.X, PainWoundSideDegreesMinMax.Y, Deep) * Right * Pain);
		}
	}
	bPainLooked = true;
	const FVector2D Wanted((Room[1] - Room[0]) * Most.X, (Room[3] - Room[2]) * Most.Y);
	// A spring damped just enough not to overshoot, worked out exactly for the frame's length, so it is the same at any
	// frame rate: quick into the bend, slow out of it.
	{
		const bool bIn = Wanted.SizeSquared() > PainBend.SizeSquared();
		// About nine tenths of the way there in the time given.
		const double Rate = 3.9 / FMath::Max(bIn ? PainInSeconds : PainOutSeconds, 0.05f);
		const double Decay = FMath::Exp(-Rate * DeltaTime);
		const FVector2D Off = PainBend - Wanted;
		const FVector2D Drive = PainBendSpeed + Off * Rate;
		PainBend = Wanted + (Off + Drive * DeltaTime) * Decay;
		PainBendSpeed = (PainBendSpeed - Drive * (Rate * DeltaTime)) * Decay;
	}
	if (PainBend.IsNearlyZero(0.05) && Wanted.IsNearlyZero())
	{
		return;
	}
	// What a broken limb or the mortal wound's own stages already bend the waist counts towards it.
	const double Already = SmoothedWoundBend * TrunkWoundBendDegrees + MortalBendDegrees * FMath::SmoothStep(0.f, 1.f, MortalBend);
	const double Forward = PainBend.X >= 0.0 ? FMath::Max(PainBend.X - Already, 0.0) : PainBend.X;
	const float Hinge = FMath::Clamp(PainHipHingeShare, 0.f, 1.f);
	GaitState.PelvisRotation.Pitch -= Forward * Hinge;
	GaitState.SpineLeanPitch -= static_cast<float>(Forward * (1.0 - Hinge));
	GaitState.SpineLeanRoll += static_cast<float>(PainBend.Y);
	const double Share = FMath::Clamp(Forward / Most.X, 0.0, 1.0);
	PainNeckPitch = static_cast<float>(FMath::Lerp(PainNeckDegreesMinMax.X, PainNeckDegreesMinMax.Y, Share) * FMath::SmoothStep(0.0, 0.3, Share));
	GaitState.NeckLookRotation.Pitch -= PainNeckPitch;
	GaitState.HipForwardOffset -= PainHipBackCm * ActorScale * static_cast<float>(FMath::Sin(FMath::DegreesToRadians(FMath::Clamp(Forward, 0.0, 90.0))));
	GaitState.HipOffsetZ -= PainKneeGiveCm * ActorScale * static_cast<float>(Share);
	if (CVarAedirPainBendLog.GetValueOnGameThread() != 0 && BodyMesh)
	{
		const FTransform& Actor = CreatureOwner->GetActorTransform();
		const FVector Hips = BodyMesh->GetBoneLocation(TEXT("pelvis"));
		const FVector Trunk = Actor.InverseTransformVectorNoScale((BodyMesh->GetBoneLocation(TEXT("neck_01")) - Hips).GetSafeNormal());
		const FVector Face = Actor.InverseTransformVectorNoScale((BodyMesh->GetBoneLocation(TEXT("head")) - BodyMesh->GetBoneLocation(TEXT("neck_01"))).GetSafeNormal());
		const FVector Chest = Actor.InverseTransformVectorNoScale((BodyMesh->GetBoneLocation(TEXT("neck_01")) - BodyMesh->GetBoneLocation(TEXT("spine_03"))).GetSafeNormal());
		UE_LOG(LogAedir, Log, TEXT("[PainBend] %s t %.3f wanted %.1f %.1f is %.1f %.1f added %.1f | body trunk fwd %.1f right %.1f neck fwd %.1f deg, balance %.2f edge %.1f, chest fwd %.1f asked neck %.1f"), *GetNameSafe(CreatureOwner), Now, Wanted.X, Wanted.Y, PainBend.X, PainBend.Y, Forward,
			FMath::RadiansToDegrees(FMath::Atan2(Trunk.X, Trunk.Z)), FMath::RadiansToDegrees(FMath::Atan2(Trunk.Y, Trunk.Z)), FMath::RadiansToDegrees(FMath::Atan2(Face.X, Face.Z)),
			BalanceComponent ? BalanceComponent->GetBalance() : 1.f, BalanceComponent ? BalanceComponent->GetComEdgeCm() : 0.f, FMath::RadiansToDegrees(FMath::Atan2(Chest.X, Chest.Z)), PainNeckPitch);
	}
}

void UAedirGaitComponent::PoseMortal(const FTransform& ActorTransform, float BottomZ, float ActorScale, float DeltaTime)
{
	// Bleeding out from a mortal wound: weaving on its feet, bent over the wound, then down on one knee and on both.
	const int32 Stage = BalanceComponent && BalanceComponent->IsMortallyWounded() && !BalanceComponent->IsRagdoll() ? BalanceComponent->GetMortalStage() : 0;
	const int32 KneelLeg = BalanceComponent && BalanceComponent->GetMortalSide() < 0.f ? 0 : 1;
	for (int32 Leg = 0; Leg < 2; ++Leg)
	{
		const float Want = Stage >= 4 || (Stage == 3 && Leg == KneelLeg) ? 1.f : 0.f;
		MortalKneel[Leg] = FMath::FInterpConstantTo(MortalKneel[Leg], Want, DeltaTime, MortalPoseInSpeed);
	}
	// About to go down on its side, the trunk comes up out of the bend and leans away from the wound, so it goes over onto
	// that side and not onto its face over the wound.
	// Sagging instead, it stays bent and its weight takes it over.
	const bool bSags = UAedirBalanceComponent::IsMortalSagOn();
	const bool bLeansOver = Stage >= 5 && !bSags;
	MortalBend = FMath::FInterpConstantTo(MortalBend, Stage >= 2 && !bLeansOver ? 1.f : 0.f, DeltaTime, bLeansOver ? MortalSideLeanSpeed : MortalPoseInSpeed);
	MortalSideLean = FMath::FInterpConstantTo(MortalSideLean, bLeansOver ? 1.f : 0.f, DeltaTime, MortalSideLeanSpeed);
	const float Sag = Stage >= 5 && bSags ? BalanceComponent->GetMortalSag() : 0.f;
	MortalSagPhase = Sag > 0.f ? FMath::Fmod(MortalSagPhase + DeltaTime * MortalSagSwayHz, 1.f) : 0.f;
	GaitState.SpineLeanPitch -= MortalSagBendDegrees * Sag;
	GaitState.SpineLeanRoll += FMath::Sin(MortalSagPhase * UE_TWO_PI) * MortalSagSwayDegrees * Sag * (BalanceComponent ? BalanceComponent->GetMortalSide() : 1.f);
	MortalSway = FMath::FInterpConstantTo(MortalSway, Stage >= 1 ? 1.f : 0.f, DeltaTime, MortalPoseInSpeed);
	// Given up and still, a body kneels the same way, with none of the wound's bend, weave or sag: each leg as far down as the
	// further of the two has it.
	const UAedirGestureComponent* Yield = BalanceComponent && !BalanceComponent->IsRagdoll() && CreatureOwner ? CreatureOwner->Gesture.Get() : nullptr;
	const float YieldKneel[2] = { Yield ? Yield->GetKneelLegShare(0) : 0.f, Yield ? Yield->GetKneelLegShare(1) : 0.f };
	const float LegKneel[2] = { FMath::Max(MortalKneel[0], YieldKneel[0]), FMath::Max(MortalKneel[1], YieldKneel[1]) };
	const float MortalDown = FMath::SmoothStep(0.f, 1.f, FMath::Max(MortalKneel[0], MortalKneel[1]));
	const float Down = FMath::SmoothStep(0.f, 1.f, FMath::Max(LegKneel[0], LegKneel[1]));
	if (Down <= 0.f && bMortalPosed)
	{
		// Up off the knees again: the feet take their steps from where they are.
		bMortalPosed = false;
		bFeetInitialized = false;
		bFeetFromAnkles = true;
	}
	if (Down <= 0.f && MortalBend <= 0.f && MortalSway <= 0.f && MortalSideLean <= 0.f)
	{
		return;
	}
	GaitState.SpineLeanRoll -= BalanceComponent->GetMortalSide() * MortalSideLeanDegrees * FMath::SmoothStep(0.f, 1.f, MortalSideLean);
	MortalSwayPhase = FMath::Fmod(MortalSwayPhase + DeltaTime * MortalSwayHz, 1.f);
	GaitState.HipLateralOffset += FMath::Sin(MortalSwayPhase * UE_TWO_PI) * MortalSwayCm * ActorScale * MortalSway * (1.f - Down);
	const float Bend = FMath::SmoothStep(0.f, 1.f, MortalBend);
	GaitState.SpineLeanPitch -= MortalBendDegrees * Bend;
	GaitState.HipForwardOffset -= MortalBendHipBackCm * ActorScale * Bend * (1.f - Down);
	if (Down <= 0.f)
	{
		return;
	}
	bMortalPosed = true;
	const float StandHeight = BalanceComponent->GetPelvisStandHeight();
	const float Size = StandHeight > KINDA_SMALL_NUMBER ? StandHeight / AedirGetUpReferenceHipCm : ActorScale;
	const float Both = FMath::SmoothStep(0.f, 1.f, FMath::Min(LegKneel[0], LegKneel[1]));
	float HipHeight = FMath::Lerp(static_cast<float>(MortalKneelHipHeightMinMax.Y), static_cast<float>(MortalKneelHipHeightMinMax.X), Both) * Size;
	const auto OnGround = [&](const FVector& Local, float Side)
	{
		const FVector Flat = ActorTransform.TransformPositionNoScale(FVector(Local.X * Size, Side * Local.Y * Size, 0.f));
		FVector Ground;
		FVector Normal;
		SampleGround(Flat, BottomZ, Ground, Normal);
		return Ground + FVector(0.f, 0.f, Local.Z * Size);
	};
	if (Yield && MortalDown <= 0.f)
	{
		// The hips stand over the lower of the grounds under the two knees, so on a slope both come down to it.
		const FVector Knee(Yield->SurrenderKneeCm.X, Yield->SurrenderKneeCm.Y, 0.0);
		const float KneeGround = static_cast<float>(FMath::Min(OnGround(Knee, -1.f).Z, OnGround(Knee, 1.f).Z)) - BottomZ;
		HipHeight = FMath::Lerp(static_cast<float>(MortalKneelHipHeightMinMax.Y), Yield->SurrenderKneelHipCm, Both) * Size + KneeGround;
	}
	GaitState.HipOffsetZ = FMath::Lerp(GaitState.HipOffsetZ, HipHeight - StandHeight, Down);
	GaitState.HipForwardOffset *= 1.f - Down;
	GaitState.ArmSwingLeft *= 1.f - Down;
	GaitState.ArmSwingRight *= 1.f - Down;
	for (int32 Leg = 0; Leg < 2; ++Leg)
	{
		const float Side = Leg == 0 ? -1.f : 1.f;
		const float Kneel = FMath::SmoothStep(0.f, 1.f, LegKneel[Leg]);
		// Kneeling to give up, the leg that waits stays where it stands.
		const float Front = FMath::Max(MortalDown - Kneel, 0.f);
		FVector& Foot = Leg == 0 ? GaitState.LeftFootWorld : GaitState.RightFootWorld;
		float& Lift = Leg == 0 ? GaitState.LeftFootLift : GaitState.RightFootLift;
		Foot = FMath::Lerp(Foot, OnGround(MortalFrontFoot, Side), Front);
		const bool bStretched = Yield && MortalDown <= 0.f && Yield->GetStretchedLeg() == Leg;
		Foot = FMath::Lerp(Foot, OnGround(bStretched ? Yield->SurrenderHurtFootCm : MortalKneelFoot, Side), Kneel);
		// Lifted on its way there, not slid over the ground.
		Foot.Z += (FMath::Sin(Kneel * UE_PI) + FMath::Sin(Front * UE_PI)) * MortalFootArcCm * Size;
		Lift = FMath::Lerp(Lift, bStretched ? 0.f : 0.3f, Kneel);
	}
}

bool UAedirGaitComponent::GetSwingLanding(FVector& OutLandingWorld) const
{
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		if (bSwinging[Foot])
		{
			OutLandingWorld = bSwingFixedTarget[Foot] ? FixedLandingWorld[Foot] : WalkLanding[Foot];
			return true;
		}
	}
	return false;
}

FString UAedirGaitComponent::DescribePress() const
{
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	if (!Body)
	{
		return FString();
	}
	FString Out;
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		const TCHAR* const Suffix = Slot == 0 ? TEXT("_l") : TEXT("_r");
		const FVector PalmMiddle = (Body->GetBoneLocation(FName(FString(TEXT("hand")) + Suffix)) + Body->GetBoneLocation(FName(FString(TEXT("middle_01")) + Suffix))) * 0.5;
		Out += FString::Printf(TEXT("%s hand on wound %d, in %.2f, %.0f cm off its place; "), Slot == 0 ? TEXT("left") : TEXT("right"), PressWoundId[Slot], ClutchAlpha[Slot],
			PressWoundId[Slot] == INDEX_NONE ? -1.f : static_cast<float>(FVector::Dist(PalmMiddle, PressPlace[Slot])));
	}
	return Out + FString::Printf(TEXT("kneel %.2f %.2f, bend %.2f"), MortalKneel[0], MortalKneel[1], MortalBend);
}

float UAedirGaitComponent::GetWoundPressHands(int32 WoundId, const FVector2D& NearCmMinMax) const
{
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	if (!Body || WoundId == INDEX_NONE)
	{
		return 0.f;
	}
	const float Scale = static_cast<float>(Body->GetComponentScale().X);
	float Hands = 0.f;
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		if (PressWoundId[Slot] != WoundId)
		{
			continue;
		}
		const TCHAR* const Suffix = Slot == 0 ? TEXT("_l") : TEXT("_r");
		const FVector PalmMiddle = (Body->GetBoneLocation(FName(FString(TEXT("hand")) + Suffix)) + Body->GetBoneLocation(FName(FString(TEXT("middle_01")) + Suffix))) * 0.5;
		const float Off = static_cast<float>(FVector::Dist(PalmMiddle, PressPlace[Slot])) / FMath::Max(Scale, 0.01f);
		Hands += FMath::Clamp(ClutchAlpha[Slot], 0.f, 1.f) * (1.f - FMath::SmoothStep(static_cast<float>(NearCmMinMax.X), static_cast<float>(NearCmMinMax.Y), Off));
	}
	return Hands;
}

void UAedirGaitComponent::BeginGetUpPose()
{
	// Read off the physical bodies: the bone pose is still the one of the frame before the body was moved onto its capsule.
	const auto WhereLying = [this](const FName& Bone)
	{
		const FBodyInstance* Body = BodyMesh->GetBodyInstance(Bone);
		return Body ? Body->GetUnrealWorldTransform().GetLocation() : BodyMesh->GetBoneLocation(Bone);
	};
	if (BodyMesh)
	{
		GetUpStartFoot[0] = WhereLying(LeftFootBoneName);
		GetUpStartFoot[1] = WhereLying(RightFootBoneName);
		GetUpStartHand[0] = WhereLying(LeftHandBoneName);
		GetUpStartHand[1] = WhereLying(RightHandBoneName);
	}
	const UWorld* World = GetWorld();
	TickComponent(World ? FMath::Max(World->GetDeltaSeconds(), 0.001f) : 1.f / 60.f, LEVELTICK_All, nullptr);
	if (BodyMesh)
	{
		BodyMesh->TickAnimation(0.f, false);
		BodyMesh->RefreshBoneTransforms();
	}
}

const FAedirGaitState& UAedirGaitComponent::GetGaitState() const
{
	return GaitState;
}

FAedirGaitState UAedirGaitComponent::GetGaitStateBP() const
{
	return GaitState;
}

void UAedirGaitComponent::FillBoneNames(FAedirGaitBoneNames& OutNames) const
{
	OutNames.Pelvis = PelvisBoneName;
	OutNames.Spine = SpineBoneNames;
	OutNames.Neck = NeckBoneName;
	OutNames.Head = HeadBoneName;
	OutNames.LeftClavicle = LeftClavicleBoneName;
	OutNames.LeftHumerus = LeftHumerusBoneName;
	OutNames.LeftRadius = LeftRadiusBoneName;
	OutNames.LeftHand = LeftHandBoneName;
	OutNames.LeftFemur = LeftFemurBoneName;
	OutNames.LeftTibia = LeftTibiaBoneName;
	OutNames.LeftFoot = LeftFootBoneName;
	OutNames.LeftBall = LeftBallBoneName;
	OutNames.RightClavicle = RightClavicleBoneName;
	OutNames.RightHumerus = RightHumerusBoneName;
	OutNames.RightRadius = RightRadiusBoneName;
	OutNames.RightHand = RightHandBoneName;
	OutNames.RightFemur = RightFemurBoneName;
	OutNames.RightTibia = RightTibiaBoneName;
	OutNames.RightFoot = RightFootBoneName;
	OutNames.RightBall = RightBallBoneName;
}

namespace
{
	// How many people standing over one spot a ground trace looks past.
	constexpr int32 AedirGroundTraceTries = 4;
}

FVector UAedirGaitComponent::KeepOffRisers(const FVector& Landing, const FVector& Home, float ActorScale) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return Landing;
	}
	FVector Kept = Landing;
	static const FName Parts[] = { TEXT("pelvis"), TEXT("spine_03"), TEXT("spine_05"), TEXT("head"), TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r"), TEXT("hand_l"), TEXT("hand_r"), TEXT("lowerarm_l"), TEXT("lowerarm_r") };
	for (TActorIterator<AAedirCreature> It(World); It; ++It)
	{
		const AAedirCreature* Other = *It;
		const USkeletalMeshComponent* Body = Other && Other != CreatureOwner ? Other->GetMesh() : nullptr;
		if (!Body || !Other->Balance || !(Other->Balance->IsHoisting() || Other->Balance->IsGettingUp()) || FVector::DistSquared2D(Body->GetBoneLocation(TEXT("pelvis")), Landing) > FMath::Square(250.0))
		{
			continue;
		}
		// Out of every part of them it would come down on, to the side the body comes from.
		for (const FName& Part : Parts)
		{
			if (Body->GetBoneIndex(Part) == INDEX_NONE)
			{
				continue;
			}
			const FVector At = Body->GetBoneLocation(Part);
			const double Near = FVector::Dist2D(At, Kept);
			const double Room = RiserRoomCm * ActorScale;
			if (Near >= Room || At.Z > Home.Z)
			{
				continue;
			}
			const FVector Back = (Home - At).GetSafeNormal2D();
			const FVector Off = Near > 1.0 ? (Kept - At).GetSafeNormal2D() : Back;
			const FVector Way = (Off + Back).GetSafeNormal2D();
			Kept = FVector(At.X, At.Y, Kept.Z) + (Way.IsNearlyZero() ? Off : Way) * Room;
			Kept.Z = Landing.Z;
			static const IConsoleVariable* RiserLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
			UE_CLOG(RiserLog && RiserLog->GetInt() != 0 && GFrameCounter % 20 == 0, LogAedir, Log, TEXT("[Steps] %s keeps its step %.0f cm off %s's %s, getting up"), *CreatureOwner->GetName(), Near, *Other->GetName(), *Part.ToString());
		}
	}
	// Still among its parts, pushed off one onto the next: the foot stays under the hip rather than come down on them.
	if (Kept != Landing)
	{
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			const USkeletalMeshComponent* Body = *It != CreatureOwner ? It->GetMesh() : nullptr;
			if (!Body || !It->Balance || !(It->Balance->IsHoisting() || It->Balance->IsGettingUp()))
			{
				continue;
			}
			for (const FName& Part : Parts)
			{
				if (Body->GetBoneIndex(Part) != INDEX_NONE && FVector::Dist2D(Body->GetBoneLocation(Part), Kept) < RiserRoomCm * ActorScale * 0.8f)
				{
					return FVector(Home.X, Home.Y, Landing.Z);
				}
			}
		}
	}
	return Kept;
}

float UAedirGaitComponent::GetWeightGroundZ(const FVector (&Contact)[2], const FVector& Hips) const
{
	if (bSwinging[0] != bSwinging[1])
	{
		const int32 Swung = bSwinging[0] ? 0 : 1;
		const double Stands = Contact[1 - Swung].Z;
		const double Down = (bSwingFixedTarget[Swung] ? FixedLandingWorld[Swung].Z : WalkLanding[Swung].Z) - Stands;
		const double Swing = SwingElapsed[Swung] / FMath::Max(SwingDuration[Swung], KINDA_SMALL_NUMBER);
		return static_cast<float>(Down < -HipStepFromCm ? Stands + Down * StepDownHipShare * FMath::SmoothStep(0.2, 0.9, Swing) : Stands);
	}
	const int32 High = Contact[0].Z > Contact[1].Z ? 0 : 1;
	const FVector Way(Contact[High].X - Contact[1 - High].X, Contact[High].Y - Contact[1 - High].Y, 0.0);
	const double Length = Way.SizeSquared();
	const double Over = Length > 25.0 ? FMath::Clamp(((Hips.X - Contact[1 - High].X) * Way.X + (Hips.Y - Contact[1 - High].Y) * Way.Y) / Length, 0.0, 1.0) : 0.5;
	return static_cast<float>(FMath::Lerp(Contact[1 - High].Z, Contact[High].Z, FMath::SmoothStep(0.0, 1.0, Over)));
}

float UAedirGaitComponent::TakeCapsuleStep(UAedirCharacterMovementComponent* Movement, float BottomZ, bool bAirborne, float ActorScale)
{
	const bool bOn = CVarAedirStepOver.GetValueOnGameThread() != 0;
	if (CapsuleStepBefore < 0.f)
	{
		CapsuleStepBefore = Movement->MaxStepHeight;
	}
	Movement->MaxStepHeight = bOn ? FMath::Max(StepOntoCm * ActorScale, CapsuleStepBefore) : CapsuleStepBefore;
	Movement->LowThingCm = bOn ? StepOntoCm * ActorScale : 0.f;
	Movement->bLogStepRefused = CVarAedirStepOverLog.GetValueOnGameThread() == 1 && CreatureOwner->IsPlayerControlled();
	const FVector Now(CreatureOwner->GetActorLocation().X, CreatureOwner->GetActorLocation().Y, BottomZ);
	const FVector Went = Now - CapsuleWas;
	const bool bKnown = bCapsuleKnown && !bAirborne && Movement->CurrentFloor.IsWalkableFloor();
	CapsuleWas = Now;
	bCapsuleKnown = !bAirborne;
	// Further than any walk goes in a frame: it was put somewhere else.
	if (!bKnown || Went.SizeSquared2D() > FMath::Square(150.0))
	{
		return 0.f;
	}
	const FVector Up = Movement->CurrentFloor.HitResult.ImpactNormal;
	const double Slope = Up.Z > 0.3 ? -(Up.X * Went.X + Up.Y * Went.Y) / Up.Z : 0.0;
	const float Step = static_cast<float>(Went.Z - Slope);
	// Already on a step, the capsule also rolls over its edge a little each frame: that is not to carry the hips either.
	if (FMath::Abs(Step) < (bHipsOnStep ? 0.02f : StepJumpCm) || FMath::Abs(Step) > (StepOntoCm + 10.f) * ActorScale)
	{
		return 0.f;
	}
	const int32 StepLog = CVarAedirStepOverLog.GetValueOnGameThread();
	UE_CLOG(FMath::Abs(Step) >= StepJumpCm && (StepLog > 1 || (StepLog == 1 && CreatureOwner->IsPlayerControlled())), LogAedir, Log, TEXT("[StepOver] %s goes %.1f cm %s, at %.0f cm/s"), *GetNameSafe(CreatureOwner), FMath::Abs(Step), Step > 0.f ? TEXT("up") : TEXT("down"), CreatureOwner->GetVelocity().Size2D());
	return bOn ? Step : 0.f;
}

bool UAedirGaitComponent::FindWallBefore(const FVector& WorldXY, float BottomZ, FVector& OutSpot) const
{
	const UWorld* World = GetWorld();
	if (!World || !CreatureOwner)
	{
		return false;
	}
	const float Size = FMath::Max(static_cast<float>(CreatureOwner->GetActorScale3D().Z), 0.1f);
	const FVector Body = CreatureOwner->GetActorLocation();
	FVector Way(WorldXY.X - Body.X, WorldXY.Y - Body.Y, 0.0);
	const double Far = Way.Size();
	if (Far < 1.0)
	{
		return false;
	}
	Way /= Far;
	// Just over the highest thing a foot steps onto: what stands there still is a wall to it.
	const FVector From(Body.X, Body.Y, BottomZ + (FootMostRiseCm + 4.f) * Size);
	FHitResult Hit;
	const FCollisionQueryParams Params(FName(TEXT("AedirFootWall")), false, CreatureOwner);
	if (!World->LineTraceSingleByChannel(Hit, From, From + Way * (Far + FootWallRoomCm * Size), ECC_Visibility, Params) || Hit.bStartPenetrating
		|| Hit.ImpactNormal.Z > FMath::Cos(FMath::DegreesToRadians(FootMostSlopeDegrees)))
	{
		return false;
	}
	const AActor* HitActor = Hit.GetActor();
	if (Cast<AAedirCreature>(HitActor && HitActor->GetAttachParentActor() ? HitActor->GetAttachParentActor() : HitActor))
	{
		return false;
	}
	OutSpot = FVector(Body.X, Body.Y, WorldXY.Z) + Way * FMath::Max(static_cast<double>(Hit.Distance) - FootWallRoomCm * Size, 0.0);
	return true;
}

bool UAedirGaitComponent::SampleGround(const FVector& WorldXY, float BottomZ, FVector& OutLocation, FVector& OutNormal) const
{
	const TCHAR* Fault = nullptr;
	if (CVarAedirFootOffWalls.GetValueOnGameThread() == 0 || !CreatureOwner)
	{
		return LookDown(WorldXY, BottomZ, OutLocation, OutNormal, Fault);
	}
	FVector Spot = WorldXY;
	FindWallBefore(WorldXY, BottomZ, Spot);
	const bool bFound = LookDown(Spot, BottomZ, OutLocation, OutNormal, Fault);
	if (!Fault)
	{
		return bFound;
	}
	const FVector Body = CreatureOwner->GetActorLocation();
	constexpr int32 Tries = 3;
	// Said at most five times a second: why a foot is not set where the step would have it, and where it goes instead.
	const auto Refused = [&](const TCHAR* Instead)
	{
		static double NextTime = 0.0;
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
		if (CVarAedirStepOverLog.GetValueOnGameThread() != 0 && CreatureOwner->IsPlayerControlled() && (Now >= NextTime || Now < NextTime - 1.0))
		{
			NextTime = Now + 0.2;
			UE_LOG(LogAedir, Log, TEXT("[FootRefused] t %.2f no foothold %.0f cm from the body, %.0f cm up, slope %.0f deg: %s; %s"), Now, FVector::Dist2D(Spot, Body), OutLocation.Z - BottomZ,
				FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(OutNormal.Z, -1.0, 1.0))), Fault, Instead);
		}
	};
	// The steep side of a stone: on to its top, if a foot can stand there.
	const FVector Way = FVector(Spot.X - Body.X, Spot.Y - Body.Y, 0.0).GetSafeNormal();
	if (CVarAedirStepOver.GetValueOnGameThread() != 0 && bFound && OutLocation.Z > BottomZ && !Way.IsNearlyZero() && FVector::DotProduct(Way, CreatureOwner->GetVelocity()) > 0.0)
	{
		const float Size = FMath::Max(static_cast<float>(CreatureOwner->GetActorScale3D().Z), 0.1f);
		for (int32 Try = 1; Try <= Tries; ++Try)
		{
			const FVector Further = Spot + Way * (FootFurtherMostCm * Size * Try / Tries);
			FVector Location;
			FVector Normal;
			FVector Short;
			const TCHAR* FurtherFault = nullptr;
			if (LookDown(Further, BottomZ, Location, Normal, FurtherFault) && !FurtherFault && Location.Z >= OutLocation.Z && !FindWallBefore(Further, BottomZ, Short))
			{
				Refused(TEXT("set further on, on its top"));
				OutLocation = Location;
				OutNormal = Normal;
				return true;
			}
		}
	}
	// Nearer and nearer the body, down to right under it.
	for (int32 Try = 1; Try <= Tries; ++Try)
	{
		const FVector Nearer = FMath::Lerp(Spot, FVector(Body.X, Body.Y, Spot.Z), static_cast<double>(Try) / Tries);
		FVector Location;
		FVector Normal;
		const TCHAR* NearerFault = nullptr;
		if (LookDown(Nearer, BottomZ, Location, Normal, NearerFault) && !NearerFault)
		{
			Refused(TEXT("set nearer the body"));
			OutLocation = Location;
			OutNormal = Normal;
			return true;
		}
	}
	Refused(TEXT("nowhere to stand near it either"));
	// Nowhere to stand: at the height the body itself stands at.
	OutLocation = FVector(Spot.X, Spot.Y, BottomZ);
	OutNormal = FVector::UpVector;
	return false;
}

void UAedirGaitComponent::CheckFooting(int32 Foot, float BottomZ) const
{
	if (CVarAedirFootCheck.GetValueOnGameThread() == 0 || !CreatureOwner)
	{
		return;
	}
	const FVector& At = PlantedContact[Foot];
	FVector Location;
	FVector Normal;
	const TCHAR* Fault = nullptr;
	LookDown(At, BottomZ, Location, Normal, Fault);
	FVector Short;
	if (FindWallBefore(At, BottomZ, Short) && FVector::Dist2D(Short, At) > 3.0)
	{
		Fault = TEXT("against or past a wall");
	}
	// Counted as well as logged, so a run says how many steps there were for each fault.
	static int32 Steps = 0;
	static int32 Faults = 0;
	++Steps;
	Faults += Fault ? 1 : 0;
	UE_CLOG(Fault != nullptr, LogAedir, Log, TEXT("[FootCheck] %s sets its %s foot %s: %.0f cm over its ground, slope %.0f deg, %.0f cm from the body (fault %d of %d steps)"), *GetNameSafe(CreatureOwner), Foot == 0 ? TEXT("left") : TEXT("right"), Fault,
		At.Z - BottomZ, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Normal.Z, -1.0, 1.0))), FVector::Dist2D(At, CreatureOwner->GetActorLocation()), Faults, Steps);
	UE_CLOG(Steps % 200 == 0, LogAedir, Log, TEXT("[FootCheck] %d faults in %d steps so far"), Faults, Steps);
}

bool UAedirGaitComponent::LookDown(const FVector& WorldXY, float BottomZ, FVector& OutLocation, FVector& OutNormal, const TCHAR*& OutFault) const
{
	OutFault = nullptr;
	const UWorld* World = GetWorld();
	const double CostStart = FPlatformTime::Seconds();
	ON_SCOPE_EXIT { GAedirGaitCost.GroundSeconds += FPlatformTime::Seconds() - CostStart; ++GAedirGaitCost.GroundTraces; };
	const FVector Start(WorldXY.X, WorldXY.Y, BottomZ + GroundTraceUpCm);
	const FVector End(WorldXY.X, WorldXY.Y, BottomZ - GroundTraceDownCm);

	FHitResult Hit;
	FCollisionQueryParams Params(FName(TEXT("AedirGaitGround")), false, GetOwner());
	// A foot never steps onto someone still on their feet or on the way up to them: the trace looks on past them. One lying
	// down, out cold or dead is ground like any other.
	for (int32 Try = 0; World && Try < AedirGroundTraceTries && World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params); ++Try)
	{
		// Someone, or something someone holds or wears.
		AActor* HitActor = Hit.GetActor();
		const AAedirCreature* Standing = Cast<AAedirCreature>(HitActor ? HitActor->GetAttachParentActor() ? HitActor->GetAttachParentActor() : HitActor : nullptr);
		const bool bLyingDown = Standing && ((Standing->Balance && Standing->Balance->IsRagdoll()) || (Standing->Stats && (Standing->Stats->IsDead() || Standing->Stats->IsKnockedOut())));
		const bool bRising = Standing && Standing->Balance && (Standing->Balance->IsHoisting() || Standing->Balance->IsGettingUp()) && !(Standing->Stats && (Standing->Stats->IsDead() || Standing->Stats->IsKnockedOut()));
		if (Standing && (!bLyingDown || bRising))
		{
			++LegLogLookedPast;
			Params.AddIgnoredActor(HitActor);
			continue;
		}
		OutLocation = Hit.ImpactPoint;
		OutNormal = Hit.ImpactNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		// Somebody lying there is stepped on as before.
		if (Standing)
		{
			return true;
		}
		const float Size = CreatureOwner ? FMath::Max(static_cast<float>(CreatureOwner->GetActorScale3D().Z), 0.1f) : 1.f;
		const double Rise = OutLocation.Z - BottomZ;
		if (Hit.bStartPenetrating)
		{
			OutFault = TEXT("inside something");
		}
		else if (OutNormal.Z < FMath::Cos(FMath::DegreesToRadians(FootMostSlopeDegrees)))
		{
			OutFault = TEXT("on something too steep");
		}
		else if (Rise > FootMostRiseCm * Size)
		{
			OutFault = TEXT("too high");
		}
		else if (Rise > FootRoomFromRiseCm * Size && CreatureOwner)
		{
			// Raised: the top must carry the foot to one side at least, and nothing hang close over it.
			const FVector Along = CreatureOwner->GetActorForwardVector().GetSafeNormal2D() * (FootHalfLengthCm * Size);
			FHitResult Beside;
			const auto Carries = [&](const FVector& Off)
			{
				const FVector Top = OutLocation + Off + FVector(0.0, 0.0, 12.0 * Size);
				return World->LineTraceSingleByChannel(Beside, Top, Top - FVector(0.0, 0.0, 24.0 * Size), ECC_Visibility, Params) && !Beside.bStartPenetrating;
			};
			if (!Carries(Along) && !Carries(-Along))
			{
				OutFault = TEXT("on something too narrow");
			}
			else if (World->LineTraceSingleByChannel(Beside, OutLocation + FVector(0.0, 0.0, 2.0), OutLocation + FVector(0.0, 0.0, FootHeadroomCm * Size), ECC_Visibility, Params))
			{
				OutFault = TEXT("where there is no room over it");
			}
		}
		return true;
	}

	OutLocation = FVector(WorldXY.X, WorldXY.Y, BottomZ);
	OutNormal = FVector::UpVector;
	return false;
}

bool UAedirGaitComponent::SampleGroundReused(int32 Look, const FVector& WorldXY, float BottomZ, FVector& OutLocation, FVector& OutNormal) const
{
	FGroundLook& Kept = GroundLooks[FMath::Clamp(Look, 0, GroundLookCount - 1)];
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	const float Move = GroundReuseMoveCm;
	if (GroundReuseSeconds > 0.f && Kept.Time >= 0.0 && Now - Kept.Time <= GroundReuseSeconds && FMath::Abs(Kept.BottomZ - BottomZ) <= Move
		&& FVector::DistSquared2D(Kept.Spot, WorldXY) <= Move * Move)
	{
		OutLocation = Kept.Location;
		OutNormal = Kept.Normal;
		++GAedirGaitCost.GroundReused;
		return Kept.bHit;
	}
	Kept.bHit = SampleGround(WorldXY, BottomZ, Kept.Location, Kept.Normal);
	Kept.Spot = WorldXY;
	Kept.BottomZ = BottomZ;
	Kept.Time = Now;
	OutLocation = Kept.Location;
	OutNormal = Kept.Normal;
	return Kept.bHit;
}

void UAedirGaitComponent::ResetForRagdoll()
{
	GaitState = FAedirGaitState();
	GaitState.bLimpPose = true;
	bFeetInitialized = false;
	bSwinging[0] = false;
	bSwinging[1] = false;
	StairFactor = 1.f;
	RunBlend = 0.f;
	ArmBlend = 0.f;
	DynamicHipOffset = 0.f;
	SmoothedSpineTwist = 0.f;
	IdleBlend = 0.f;
	SmoothedYawRate = 0.f;
	PreviousActorYaw = 0.f;
	PreviousPlanarVelocity = FVector::ZeroVector;
	SmoothedAcceleration = FVector::ZeroVector;
	bMotionInitialized = false;
}

void UAedirGaitComponent::ResetFooting()
{
	bFeetInitialized = false;
	bSwinging[0] = false;
	bSwinging[1] = false;
	bMotionInitialized = false;
}

void UAedirGaitComponent::CacheLegGeometry()
{
	USkeletalMesh* SkeletalMesh = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	if (AnkleRefHeightCm > 0.f || !SkeletalMesh)
	{
		return;
	}

	const FName ThighNames[2] = { LeftFemurBoneName, RightFemurBoneName };
	const FName CalfNames[2] = { LeftTibiaBoneName, RightTibiaBoneName };
	const FName FootNames[2] = { LeftFootBoneName, RightFootBoneName };
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		const FVector ThighRef = SkeletalMesh->GetComposedRefPoseMatrix(ThighNames[Foot]).GetOrigin();
		const FVector CalfRef = SkeletalMesh->GetComposedRefPoseMatrix(CalfNames[Foot]).GetOrigin();
		const FVector FootRef = SkeletalMesh->GetComposedRefPoseMatrix(FootNames[Foot]).GetOrigin();
		ThighRefLocation[Foot] = ThighRef;
		LegLengthCm[Foot] = static_cast<float>((CalfRef - ThighRef).Size() + (FootRef - CalfRef).Size());
		AnkleRefHeightCm = static_cast<float>(FootRef.Z);
	}
}

void UAedirGaitComponent::WatchGetUpJumps(float DeltaTime)
{
	// For aedir.GetUpWatch: from going down until a few seconds after standing up again, any part of the body that goes much
	// further in one frame than it was going, and than anything moves.
	static IConsoleVariable* Watch = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.GetUpWatch"), 0, TEXT("Log the parts of a body that jump while it lies, gets up and has just stood up."));
	const ACharacter* Body = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* Mesh = Body ? Body->GetMesh() : nullptr;
	const UAedirBalanceComponent* Balance = Body ? Body->FindComponentByClass<UAedirBalanceComponent>() : nullptr;
	if (!Watch || Watch->GetInt() == 0 || !Mesh || !Balance)
	{
		return;
	}
	static const FName Parts[] = { TEXT("pelvis"), TEXT("spine_05"), TEXT("head"), TEXT("hand_l"), TEXT("hand_r"), TEXT("foot_l"), TEXT("foot_r"), TEXT("calf_l"), TEXT("calf_r") };
	constexpr int32 Count = UE_ARRAY_COUNT(Parts);
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bDown = Balance->IsRagdoll() || Balance->IsGettingUp();
	JumpWatchUntil = bDown ? Now + 4.0 : JumpWatchUntil;
	JumpLast.SetNum(Count);
	JumpStep.SetNum(Count);
	FString Jumped;
	for (int32 Part = 0; Part < Count; ++Part)
	{
		const FVector At = Mesh->GetBoneLocation(Parts[Part]);
		const FVector Step = At - JumpLast[Part];
		const float Beyond = static_cast<float>((Step - JumpStep[Part]).Size());
		if (bJumpWatched && Beyond > 10.f && Step.Size() > 10.f && DeltaTime < 0.1f && Beyond / FMath::Max(DeltaTime, 1.f / 240.f) > 600.f)
		{
			Jumped += FString::Printf(TEXT(" %s %.0f cm (%.0f up)"), *Parts[Part].ToString(), Step.Size(), Step.Z);
		}
		JumpLast[Part] = At;
		JumpStep[Part] = Step;
	}
	bJumpWatched = Now < JumpWatchUntil;
	// The first frames on the feet, every one: what the hands are given then.
	JumpStandFrames = bJumpWasDown && !bDown ? 10 : FMath::Max(JumpStandFrames - 1, 0);
	bJumpWasDown = bDown;
	if (JumpStandFrames > 0 || (bJumpWatched && !Jumped.IsEmpty()))
	{
		const FVector Chest = Mesh->GetBoneLocation(TEXT("spine_05"));
		const UAedirBodyControlComponent* Muscles = Body->FindComponentByClass<UAedirBodyControlComponent>();
		const FBodyInstance* HandBody = Mesh->GetBodyInstance(TEXT("hand_r"));
		const UAedirCombatComponent* Fight = Body->FindComponentByClass<UAedirCombatComponent>();
		float GuardR = 0.f;
		float SwingR = 0.f;
		FVector SwingAt = FVector::ZeroVector;
		float Protect = 0.f;
		FVector ProtectAt = FVector::ZeroVector;
		if (Fight)
		{
			Fight->GetGuardPose(EAedirHand::Right, GuardR);
			Fight->GetSwingPose(EAedirHand::Right, SwingAt, SwingR);
		}
		Balance->GetProtectiveReflex(Protect, ProtectAt);
		if (Muscles)
		{
			const auto Off = [&](const TCHAR* Bone) { return Muscles->GetPoseLocation(Bone) - Mesh->GetBoneLocation(Bone); };
			UE_LOG(LogAedir, Display, TEXT("[GetUpWatch] %s frame %d: the pose is off the body by: chest %s, head %s, hand_l %s, hand_r %s; actor yaw %.1f, mesh yaw %.1f"), *GetNameSafe(Body), 10 - JumpStandFrames,
				*Off(TEXT("spine_05")).ToCompactString(), *Off(TEXT("head")).ToCompactString(), *Off(TEXT("hand_l")).ToCompactString(), *Off(TEXT("hand_r")).ToCompactString(),
				Body->GetActorRotation().Yaw, Mesh->GetComponentRotation().Yaw);
		}
		UE_LOG(LogAedir, Display, TEXT("[GetUpWatch] %s frame %d: arm swing %.2f %.2f, elbows %.2f, spread %.2f, hoist pose %.2f arm raise %.2f, lean %.1f"), *GetNameSafe(Body), 10 - JumpStandFrames,
			GaitState.ArmSwingLeft, GaitState.ArmSwingRight, GaitState.ElbowBend, GaitState.ArmBalanceSpread, GaitState.HoistPoseShare, GaitState.HoistArmRaise, GaitState.SpineLeanPitch);
		UE_LOG(LogAedir, Display, TEXT("[GetUpWatch] %s frame %d: right reach %.2f at %s; guard %.2f, swing %.2f at %s, protective %.2f"), *GetNameSafe(Body), 10 - JumpStandFrames,
			GaitState.RightArmReachAlpha, *Body->GetActorTransform().InverseTransformVectorNoScale(GaitState.RightReachTargetWorld - Chest).ToCompactString(), GuardR, SwingR,
			*Body->GetActorTransform().InverseTransformVectorNoScale(SwingAt - Chest).ToCompactString(), Protect);
		UE_LOG(LogAedir, Display, TEXT("[GetUpWatch] %s frame %d: the pose has hand_r %s from its chest, the hand moves %s"), *GetNameSafe(Body), 10 - JumpStandFrames,
			Muscles ? *Body->GetActorTransform().InverseTransformVectorNoScale(Muscles->GetPoseLocation(TEXT("hand_r")) - Muscles->GetPoseLocation(TEXT("spine_05"))).ToCompactString() : TEXT("-"),
			HandBody ? *Body->GetActorTransform().InverseTransformVectorNoScale(HandBody->GetUnrealWorldVelocity()).ToCompactString() : TEXT("-"));
		UE_LOG(LogAedir, Display, TEXT("[GetUpWatch] %s frame %d: hand_r %s from the chest; clutch %.2f %.2f, lay %.2f %.2f, down %.2f %.2f, elbow hint %.2f %.2f, fists %.2f %.2f, gesture %.2f %.2f, flinch %.2f %.2f, settling %d"),
			*GetNameSafe(Body), 10 - JumpStandFrames, *Body->GetActorTransform().InverseTransformVectorNoScale(Mesh->GetBoneLocation(TEXT("hand_r")) - Chest).ToCompactString(),
			ClutchAlpha[0], ClutchAlpha[1], GaitState.ClutchHandAlpha[0], GaitState.ClutchHandAlpha[1], GaitState.ClutchDownAlpha[0], GaitState.ClutchDownAlpha[1],
			GaitState.LeftElbowHintAlpha, GaitState.RightElbowHintAlpha, GaitState.FistArmAlpha[0], GaitState.FistArmAlpha[1], GestureHold[0], GestureHold[1], HandFlinch[0].Left, HandFlinch[1].Left, Balance->IsSettling() ? 1 : 0);
	}
	if (bJumpWatched && !Jumped.IsEmpty())
	{
		UE_LOG(LogAedir, Display, TEXT("[GetUpWatch] %s in %.3f s:%s | lying %d hoisting %d, the watch has %.2f s left, capsule %s, speed %.0f"), *GetNameSafe(Body), DeltaTime, *Jumped, Balance->IsRagdoll() ? 1 : 0, Balance->IsHoisting() ? 1 : 0, JumpWatchUntil - Now,
			*Body->GetActorLocation().ToCompactString(), Body->GetVelocity().Size());
	}
}

void UAedirGaitComponent::WatchSkate(float Speed2D, float DeltaTime)
{
	// For aedir.SkateLog: each time a foot was down while the body moved, how far the place the steps gave it was dragged and
	// how far the ball of the foot really went over the ground meanwhile.
	static IConsoleVariable* SkateLog = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.SkateLog"), 0, TEXT("Log how far each planted foot slides while the body moves (1 the player, 2 everybody)."));
	const USkeletalMeshComponent* Mesh = CreatureOwner->GetMesh();
	if (!SkateLog || SkateLog->GetInt() == 0 || !Mesh || (SkateLog->GetInt() == 1 && !CreatureOwner->IsPlayerControlled()))
	{
		return;
	}
	const FVector Way = CreatureOwner->GetVelocity().GetSafeNormal2D();
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		const FVector Ball = Mesh->GetBoneLocation(Foot == 0 ? TEXT("ball_l") : TEXT("ball_r"));
		const FVector Ankle = Mesh->GetBoneLocation(Foot == 0 ? TEXT("foot_l") : TEXT("foot_r"));
		if (bSwinging[Foot])
		{
			if (SkateSeconds[Foot] > 0.1f && SkateSpeed[Foot] > 0.f)
			{
				const FVector Local = CreatureOwner->GetActorTransform().InverseTransformVectorNoScale(SkateWay[Foot]).GetSafeNormal2D();
				UE_LOG(LogAedir, Display, TEXT("[Skate] %s %s foot down %.2f s, going %.0f cm/s %.2f ahead %.2f right: its place dragged %.1f cm, the ball went %.1f cm (%.1f on the body's way), the ankle %.1f (%.1f), in all %.1f, the body turned %.0f deg, the foot %.0f deg, planted still %.2f s, %d changes"), *GetNameSafe(CreatureOwner), Foot == 0 ? TEXT("left") : TEXT("right"),
					SkateSeconds[Foot], SkateSpeed[Foot] / SkateSeconds[Foot], Local.X, Local.Y, SkatePlace[Foot], SkateBall[Foot], SkateAlong[Foot],
					SkateAnkle[Foot], SkateAnkleAlong[Foot], FVector::Dist2D(SkateLastAnkle[Foot], SkateFirstAnkle[Foot]), SkateTurn[Foot], SkateFootTurn[Foot], SkateHeld[Foot], SkateChanges[Foot]);
			}
			SkateSeconds[Foot] = 0.f;
			SkateSpeed[Foot] = 0.f;
			SkatePlace[Foot] = 0.f;
			SkateBall[Foot] = 0.f;
			SkateAlong[Foot] = 0.f;
			SkateAnkle[Foot] = 0.f;
			SkateAnkleAlong[Foot] = 0.f;
			SkateTurn[Foot] = 0.f;
			SkateFootTurn[Foot] = 0.f;
			SkateHeld[Foot] = 0.f;
			SkateChanges[Foot] = 0;
			SkateWay[Foot] = FVector::ZeroVector;
		}
		else
		{
			if (SkateSeconds[Foot] > 0.f)
			{
				SkatePlace[Foot] += static_cast<float>(FVector::Dist2D(PlantedContact[Foot], SkateLastPlace[Foot]));
				const FVector Went = Ball - SkateLastBall[Foot];
				SkateBall[Foot] += static_cast<float>(Went.Size2D());
				SkateAlong[Foot] += static_cast<float>(FVector::DotProduct(Went, Way));
				SkateSpeed[Foot] += Speed2D * DeltaTime;
				const FVector AnkleWent = Ankle - SkateLastAnkle[Foot];
				SkateAnkle[Foot] += static_cast<float>(AnkleWent.Size2D());
				SkateAnkleAlong[Foot] += static_cast<float>(FVector::DotProduct(AnkleWent, Way));
				SkateTurn[Foot] += FMath::Abs(FMath::FindDeltaAngleDegrees(SkateLastYaw, static_cast<float>(CreatureOwner->GetActorRotation().Yaw)));
				SkateFootTurn[Foot] += FMath::Abs(FMath::FindDeltaAngleDegrees(static_cast<float>((SkateLastBall[Foot] - SkateLastAnkle[Foot]).Rotation().Yaw), static_cast<float>((Ball - Ankle).Rotation().Yaw)));
				const FBodyInstance* Body = Mesh->GetBodyInstance(Foot == 0 ? TEXT("foot_l") : TEXT("foot_r"));
				const bool bHeldNow = Body && !Body->IsInstanceSimulatingPhysics();
				SkateHeld[Foot] += bHeldNow ? DeltaTime : 0.f;
				SkateChanges[Foot] += bHeldNow != bSkateHeld[Foot] ? 1 : 0;
				bSkateHeld[Foot] = bHeldNow;
				SkateWay[Foot] += Way * DeltaTime;
			}
			else
			{
				SkateFirstAnkle[Foot] = Ankle;
			}
			SkateSeconds[Foot] += DeltaTime;
		}
		SkateLastAnkle[Foot] = Ankle;
		SkateLastPlace[Foot] = PlantedContact[Foot];
		SkateLastBall[Foot] = Ball;
	}
	SkateLastYaw = static_cast<float>(CreatureOwner->GetActorRotation().Yaw);
}

void UAedirGaitComponent::LogStep(int32 Foot, const FVector& Landing, float Trigger) const
{
	static const IConsoleVariable* StepLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (StepLog && StepLog->GetInt() != 0 && CreatureOwner)
	{
		const FVector Off = PlantedContact[Foot] - Landing;
		const FVector Ahead = CreatureOwner->GetActorForwardVector().GetSafeNormal2D();
		UE_LOG(LogAedir, Log, TEXT("[Step] %s steps its %s foot: it stood %.1f cm from where it should (%.1f ahead of it, trigger %.1f), moving %.0f cm/s, stance %.2f, fists %.2f"), *GetNameSafe(GetOwner()), Foot == 0 ? TEXT("left") : TEXT("right"),
			Off.Size2D(), FVector::DotProduct(Off, Ahead), Trigger, GetOwner()->GetVelocity().Size2D(), GaitState.StanceAlpha, FistStanceAlpha);
	}
}

void UAedirGaitComponent::BeginStep(int32 Foot, float Seconds)
{
	// The beat: how long after the other foot this one set off, eased in over the last few steps; a pause of more than a
	// second is a new start.
	if (const UWorld* BeatWorld = GetWorld())
	{
		const double Now = BeatWorld->GetTimeSeconds();
		const double Other = StepStartTime[1 - FMath::Clamp(Foot, 0, 1)];
		const float Gap = Other >= 0.0 ? static_cast<float>(Now - Other) : 0.f;
		StepGapSeconds = Gap > 0.f && Gap < 1.f ? (StepGapSeconds > 0.f ? FMath::Lerp(StepGapSeconds, Gap, 0.35f) : Gap) : 0.f;
		StepStartTime[FMath::Clamp(Foot, 0, 1)] = Now;
	}
	static const IConsoleVariable* StepLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (StepLog && StepLog->GetInt() != 0 && bSwinging[1 - Foot])
	{
		UE_LOG(LogAedir, Log, TEXT("[Flight] %s lifts its %s foot before the other is down, at %.0f cm/s"), *GetNameSafe(GetOwner()), Foot == 0 ? TEXT("left") : TEXT("right"), GetOwner() ? GetOwner()->GetVelocity().Size2D() : 0.0);
	}
	bSwinging[Foot] = true;
	bSwingFixedTarget[Foot] = false;
	SwingStartContact[Foot] = PlantedContact[Foot];
	SwingElapsed[Foot] = 0.f;
	SwingDuration[Foot] = Seconds;
	NextStepFoot = 1 - Foot;

	// The visual cycle (arms, pelvis) follows the real steps: left lifts at phase 0, right at 0.5.
	const float PhaseTarget = Foot == 0 ? 0.f : 0.5f;
	PhaseError = PhaseTarget - Phase;
	PhaseError -= FMath::RoundToFloat(PhaseError);
}

static TAutoConsoleVariable<int32> CVarAedirCatchLead(TEXT("aedir.CatchLead"), 1, TEXT("Hurried catch steps aim where the weight will be falling to when the foot comes down (1), or where it is now (0)."));
static TAutoConsoleVariable<int32> CVarAedirCatchRedirect(TEXT("aedir.CatchRedirect"), 1, TEXT("A foot already swinging is turned to a hurried catch (1), or the catch waits for it to come down (0)."));

FVector UAedirGaitComponent::LeadCapturePoint(int32 Foot, float Seconds, float Urgency) const
{
	// Falling over the standing foot like a pendulum, the point the weight falls to runs away from that foot by e^(wt) - 1
	// of how far it is from it, w = sqrt(g / height of the centre of mass over it). Calm steps aim where it is now.
	const FVector Capture = BalanceComponent ? BalanceComponent->GetCapturePointWorld() : FVector::ZeroVector;
	if (!BalanceComponent || CVarAedirCatchLead.GetValueOnGameThread() == 0 || CatchStepLeadMostShare <= 0.f || Foot < 0 || Foot > 1)
	{
		return Capture;
	}
	const FVector Stand = PlantedContact[1 - Foot];
	const float Gravity = GetWorld() ? FMath::Abs(GetWorld()->GetGravityZ()) : 980.f;
	const float Height = FMath::Max(static_cast<float>(BalanceComponent->GetCenterOfMassWorld().Z - Stand.Z), 30.f);
	const float Grow = FMath::Min(FMath::Exp(FMath::Sqrt(Gravity / Height) * FMath::Max(Seconds, 0.f)) - 1.f, CatchStepLeadMostShare) * FMath::Clamp(Urgency, 0.f, 1.f);
	const FVector Run(Capture.X - Stand.X, Capture.Y - Stand.Y, 0.0);
	return Capture + Run * Grow;
}

void UAedirGaitComponent::BeginRecoverySwing(int32 Foot, const FVector& CatchWorld, float MaxStepCm, float Urgency, float BottomZ)
{
	const FVector Start = PlantedContact[Foot];
	FVector Offset = CatchWorld - Start;
	Offset.Z = 0.f;
	if (Offset.Size() > MaxStepCm)
	{
		Offset = Offset.GetSafeNormal() * MaxStepCm;
	}

	SampleGround(Start + Offset, BottomZ, FixedLandingWorld[Foot], FixedLandingNormal[Foot]);

	// A higher urgency shortens the swing, so the catching foot arrives sooner.
	BeginStep(Foot, FMath::Max(FMath::Lerp(static_cast<float>(CatchStepSecondsMinMax.X), static_cast<float>(CatchStepSecondsMinMax.Y), FMath::Clamp(Urgency, 0.f, 1.f)), KINDA_SMALL_NUMBER));
	bSwingFixedTarget[Foot] = true;
}

void UAedirGaitComponent::AdvancePhase(float DeltaTime, bool bMoving, bool bTurning, float Speed2D, float StrideLength)
{
	if (bMoving)
	{
		// Even a slow shuffle keeps the cycle turning, or a swing foot would hang in the air for seconds.
		Phase += FMath::Max(Speed2D / StrideLength, AedirMinGaitCyclesPerSecond) * DeltaTime;
	}
	else if (bTurning)
	{
		Phase += TurnStepCyclesPerSecond * DeltaTime;
	}
	else if (Phase < AedirRestPhaseMin || Phase >= AedirRestPhaseMax)
	{
		// Standing still: settle the cycle into the window where both feet are in stance.
		Phase += AedirRestCatchUpCyclesPerSecond * DeltaTime;
	}

	const float Correction = PhaseError * FMath::Min(AedirPhaseCorrectionSpeed * DeltaTime, 1.f);
	Phase += Correction;
	PhaseError -= Correction;

	Phase -= FMath::Floor(Phase);
}

FRotator UAedirGaitComponent::ComputeFootTilt(const FVector& GroundNormal, const FVector& ActorUp, const FRotator& CurrentTilt, float DeltaTime) const
{
	FQuat Tilt = FQuat::FindBetweenNormals(ActorUp, GroundNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));

	const float AngleDegrees = FMath::RadiansToDegrees(Tilt.GetAngle());
	if (AngleDegrees > MaxFootTiltDegrees && AngleDegrees > KINDA_SMALL_NUMBER)
	{
		Tilt = FQuat::Slerp(FQuat::Identity, Tilt, MaxFootTiltDegrees / AngleDegrees);
	}

	return AedirDtInterpR(CurrentTilt, Tilt.Rotator(), DeltaTime, FootAlignInterpSpeed);
}

void UAedirGaitComponent::LogWrists() const
{
	static IConsoleVariable* WristLog = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.WristLog"), 0, TEXT("Log how far each hand has come from the end of its forearm and how far it is bent there, while a hand is held to a hurt place (1)."));
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* Mesh = Owner ? Owner->GetMesh() : nullptr;
	if (!WristLog || WristLog->GetInt() == 0 || !Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		return;
	}
	const FReferenceSkeleton& Ref = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		if (ClutchAlpha[Slot] <= 0.02f)
		{
			continue;
		}
		const FName HandName = Slot == 0 ? TEXT("hand_l") : TEXT("hand_r");
		const FName ForeName = Slot == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r");
		const int32 HandIndex = Ref.FindBoneIndex(HandName);
		const int32 ForeIndex = Ref.FindBoneIndex(ForeName);
		if (HandIndex == INDEX_NONE || ForeIndex == INDEX_NONE)
		{
			continue;
		}
		const FTransform HandWorld = Mesh->GetBoneTransform(HandIndex);
		const FTransform ForeWorld = Mesh->GetBoneTransform(ForeIndex);
		const float Scale = static_cast<float>(Mesh->GetComponentScale().X);
		const float RefFore = static_cast<float>(Ref.GetRefBonePose()[HandIndex].GetTranslation().Size()) * Scale;
		const float Gap = static_cast<float>(FVector::Dist(HandWorld.GetLocation(), ForeWorld.GetLocation())) - RefFore;
		const FQuat Local = ForeWorld.GetRotation().Inverse() * HandWorld.GetRotation();
		const float Bend = FMath::RadiansToDegrees(static_cast<float>(Local.AngularDistance(Ref.GetRefBonePose()[HandIndex].GetRotation())));
		const FBodyInstance* HandBody = Mesh->GetBodyInstance(HandName);
		UE_LOG(LogAedir, Log, TEXT("[Wrist] %s %s: clutch %.2f%s, gap %.1f cm, bent %.0f deg from rest, hand simulating %d"), *Owner->GetName(), Slot == 0 ? TEXT("left") : TEXT("right"),
			ClutchAlpha[Slot], bClutchFlinch[Slot] ? TEXT(" (flinch)") : TEXT(""), Gap, Bend, HandBody && HandBody->IsInstanceSimulatingPhysics() ? 1 : 0);
	}
}

namespace
{
	// The ball of a foot this near the ground touches it: it stands 1.8 cm off it flat.
	constexpr float AedirLegLogTouchCm = 2.3f;
	// The very start and end of a step, when the foot is still at or already on the ground, are left out of how low it comes.
	constexpr float AedirLegLogSwingSkipSeconds = 0.06f;
}

void UAedirGaitComponent::UpdateFreeLook(float DeltaTime, float LookYaw, float LookPitch)
{
	const AAedirPlayerCharacter* Player = Cast<AAedirPlayerCharacter>(CreatureOwner);
	const FRotator Orbit = Player ? Player->GetOrbitOffset() : FRotator::ZeroRotator;
	// Held, or let go with the camera still coming back round: the head comes back with it.
	bFreeLook = Player && (Player->IsOrbitHeld() || !Orbit.IsNearlyZero(0.5));
	float WantYaw = LookYaw;
	float WantPitch = LookPitch;
	float Back = 0.f;
	float Strain = 0.f;
	const float Limit = FMath::Max(FreeLookHeadYawMaxDegrees, 1.f);
	if (bFreeLook)
	{
		// The camera's way about the body.
		const float Camera = FRotator::NormalizeAxis(LookYaw + static_cast<float>(Orbit.Yaw));
		const float CameraPitch = FMath::Clamp(LookPitch + static_cast<float>(Orbit.Pitch), -89.f, 89.f);
		FreeLookCamera = FVector2D(Camera, CameraPitch);
		if (FMath::Abs(Camera) <= Limit)
		{
			FreeLookBeyondSeconds = 0.f;
			FreeLookSide = Camera < 0.f ? -1.f : 1.f;
			WantYaw = Camera;
		}
		else
		{
			// Gone round past the back to the other side: the head goes to that side and holds there again.
			const float Side = Camera < 0.f ? -1.f : 1.f;
			if (Side != FreeLookSide)
			{
				FreeLookBeyondSeconds = 0.f;
				FreeLookSide = Side;
			}
			FreeLookBeyondSeconds += DeltaTime;
			Strain = FMath::SmoothStep(0.f, 1.f, FreeLookBeyondSeconds / FMath::Max(FreeLookHoldSeconds, 0.05f));
			Back = FMath::SmoothStep(0.f, 1.f, (FreeLookBeyondSeconds - FreeLookHoldSeconds) / FMath::Max(FreeLookEaseSeconds, 0.05f));
			WantYaw = Side * Limit * (1.f - Back);
		}
		WantPitch = FMath::Clamp(CameraPitch, -FreeLookPitchMaxDegrees, FreeLookPitchMaxDegrees) * (1.f - Back);
	}
	else
	{
		FreeLookBeyondSeconds = 0.f;
	}
	// The head and neck take what the view's look does not.
	// Eased, and never quicker than a head is turned: gone round to the other side it turns across, not in a frame.
	const float MostStep = FMath::Max(FreeLookMaxDegreesPerSecond, 1.f) * DeltaTime;
	const auto Follow = [&](float Now, float Want)
	{
		return Now + FMath::Clamp(AedirDtInterp(Now, Want, DeltaTime, FreeLookTurnSpeed) - Now, -MostStep, MostStep);
	};
	FreeLookYaw = Follow(FreeLookYaw, bFreeLook ? WantYaw - LookYaw : 0.f);
	FreeLookPitch = Follow(FreeLookPitch, bFreeLook ? WantPitch - LookPitch : 0.f);
	// The eyes go on from the head towards the camera, a little further than usual while the head strains at its limit,
	// and come back to the front with the head.
	FreeLookEyeReach = FreeLookEyeOvershootDegrees * Strain * (1.f - Back);
	const float HeadYaw = LookYaw + FreeLookYaw;
	const float HeadPitch = LookPitch + FreeLookPitch;
	const float EyeSide = FMath::Clamp(FRotator::NormalizeAxis(FreeLookCamera.X - HeadYaw), -(EyeMaxSideDegrees + FreeLookEyeReach), EyeMaxSideDegrees + FreeLookEyeReach) * (1.f - Back);
	const float EyeRise = FMath::Clamp(FreeLookCamera.Y - HeadPitch, -EyeMaxDownDegrees, EyeMaxUpDegrees) * (1.f - Back);
	FreeLookEyes = FVector2D(HeadYaw + EyeSide, HeadPitch + EyeRise);
}

void UAedirGaitComponent::LogMotion() const
{
	static IConsoleVariable* MotionLog = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.MotionLog"), 0, TEXT("Log the feet apart, the turn of the hips, chest and head, the hips' height, the lean and the hands every frame (1 the player, 2 everybody)."));
	const int32 Who = MotionLog ? MotionLog->GetInt() : 0;
	const USkeletalMesh* Model = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	if (Who == 0 || !CreatureOwner || !Model || (Who == 1 && !CreatureOwner->IsPlayerControlled()))
	{
		return;
	}
	const FTransform Body = CreatureOwner->GetActorTransform();
	const FReferenceSkeleton& Ref = Model->GetRefSkeleton();
	const FQuat MeshRest = BodyMesh->GetRelativeRotation().Quaternion();
	// How far a bone is turned about the body's up from where it stands in the rest pose.
	const auto Turn = [&](const TCHAR* Name)
	{
		const int32 Index = Ref.FindBoneIndex(Name);
		if (Index == INDEX_NONE)
		{
			return 0.f;
		}
		const FQuat Rest = MeshRest * FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, Index).GetRotation();
		const FQuat Now = Body.GetRotation().Inverse() * BodyMesh->GetBoneQuaternion(Name);
		const FVector Ahead = (Now * Rest.Inverse()).RotateVector(FVector::ForwardVector);
		return FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Ahead.Y), static_cast<float>(Ahead.X)));
	};
	const auto Local = [&](const TCHAR* Name) { return Body.InverseTransformPositionNoScale(BodyMesh->GetBoneLocation(Name)); };
	const FVector FootL = Local(TEXT("foot_l"));
	const FVector FootR = Local(TEXT("foot_r"));
	const FVector Hips = Local(TEXT("pelvis"));
	const FVector Neck = Local(TEXT("neck_01"));
	const FVector HandL = Local(TEXT("hand_l"));
	const FVector HandR = Local(TEXT("hand_r"));
	const float Lean = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Neck.X - Hips.X), static_cast<float>(Neck.Z - Hips.Z)));
	// Where the face really looks about the body (yaw, pitch), and the eyes as the face's rig turns them in it.
	FVector2D Face = FVector2D::ZeroVector;
	FVector2D EyeWay = FVector2D::ZeroVector;
	FVector FaceAhead;
	FVector FaceUp;
	FVector FaceLeft;
	if (HeadFaceAxes(FaceAhead, FaceUp, FaceLeft))
	{
		const FVector In = Body.InverseTransformVectorNoScale(FaceAhead);
		Face = FVector2D(FMath::RadiansToDegrees(FMath::Atan2(In.Z, In.Size2D())), FMath::RadiansToDegrees(FMath::Atan2(In.Y, In.X)));
		const FVector EyeLine = (GaitState.EyeTargetWorld - BodyMesh->GetBoneLocation(TEXT("head"))).GetSafeNormal();
		const float Side = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(EyeLine, FaceLeft), FVector::DotProduct(EyeLine, FaceAhead)));
		const float Rise = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(EyeLine, FaceUp), -1.0, 1.0)));
		const bool bBeyond = FMath::Abs(Side) > GaitState.EyeMaxSideDegrees * 1.5f || Rise > GaitState.EyeMaxUpDegrees * 1.5f || -Rise > GaitState.EyeMaxDownDegrees * 1.5f;
		const float Shown = bBeyond ? 0.f : GaitState.EyeTargetAlpha;
		EyeWay = FVector2D(Face.X + FMath::Clamp(Rise, -GaitState.EyeMaxDownDegrees, GaitState.EyeMaxUpDegrees) * Shown, Face.Y - FMath::Clamp(Side, -GaitState.EyeMaxSideDegrees, GaitState.EyeMaxSideDegrees) * Shown);
	}
	const UWorld* World = GetWorld();
	UE_LOG(LogAedir, Log, TEXT("[Motion] %s t %.3f speed %.0f run %.2f phase %.3f | feet along %.1f across %.1f L %.1f %.1f R %.1f %.1f | yaw hips %.1f chest %.1f head %.1f | hipsZ %.1f lean %.1f | hands ahead L %.1f R %.1f | stance %.2f fists %.2f | body yaw %.1f look off %.1f | free %d camera %.1f %.1f head faces %.1f %.1f eyes %.1f %.1f beyond %.2f | from hips L %.1f R %.1f | planned L %.1f R %.1f"),
		*GetNameSafe(CreatureOwner), World ? World->GetTimeSeconds() : 0.0, CreatureOwner->GetVelocity().Size2D(), RunBlend, Phase,
		FootL.X - FootR.X, FMath::Abs(FootL.Y - FootR.Y), FootL.X, FootL.Y, FootR.X, FootR.Y,
		Turn(TEXT("pelvis")), Turn(TEXT("spine_05")), Turn(TEXT("head")), Hips.Z, Lean, HandL.X - Hips.X, HandR.X - Hips.X, GaitState.StanceAlpha, FistStanceAlpha, Body.Rotator().Yaw, MovementComponent ? MovementComponent->GetYawDeltaToControl() : 0.f,
		bFreeLook ? 1 : 0, FreeLookCamera.X, FreeLookCamera.Y, Face.Y, Face.X, EyeWay.Y, EyeWay.X, FreeLookBeyondSeconds, FootL.X - Hips.X, FootR.X - Hips.X, Body.InverseTransformPositionNoScale(GaitState.LeftFootWorld).X, Body.InverseTransformPositionNoScale(GaitState.RightFootWorld).X);
}

void UAedirGaitComponent::CheckTrailingFeet(float DeltaTime, bool bMoving, const FVector& MoveDirection)
{
	// The feet as the body has them, against its hips: one left past TrailCheckBehindCm for longer than TrailCheckSeconds while
	// moving is a fault, counted once each time.
	static IConsoleVariable* TrailCheck = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.TrailCheck"), 0, TEXT("Log each trailing-foot fault: a foot left far behind the hips for too long while moving (1)."));
	const USkeletalMeshComponent* Skin = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	if (!Skin || Skin->GetBoneIndex(LeftFootBoneName) == INDEX_NONE || Skin->GetBoneIndex(RightFootBoneName) == INDEX_NONE)
	{
		return;
	}
	const FVector Hips = Skin->GetBoneLocation(PelvisBoneName);
	const float Limit = TrailCheckBehindCm * static_cast<float>(CreatureOwner->GetActorScale3D().X);
	for (int32 Foot = 0; Foot < 2; ++Foot)
	{
		const float Behind = static_cast<float>(FVector::DotProduct(Hips - Skin->GetBoneLocation(Foot == 0 ? LeftFootBoneName : RightFootBoneName), MoveDirection));
		const bool bCounts = bMoving && Behind > Limit && !(BalanceComponent && (BalanceComponent->IsRagdoll() || BalanceComponent->IsGettingUp()));
		const float Was = TrailSeconds[Foot];
		TrailSeconds[Foot] = bCounts ? TrailSeconds[Foot] + DeltaTime : 0.f;
		if (Was < TrailCheckSeconds && TrailSeconds[Foot] >= TrailCheckSeconds)
		{
			++TrailFaults;
			UE_CLOG(TrailCheck && TrailCheck->GetInt() != 0, LogAedir, Log, TEXT("[TrailCheck] %s: the %s foot has been %.0f cm behind the hips for %.2f s at %.0f cm/s (fault %d)."),
				*GetNameSafe(CreatureOwner), Foot == 0 ? TEXT("left") : TEXT("right"), Behind, TrailSeconds[Foot], CreatureOwner->GetVelocity().Size2D(), TrailFaults);
		}
	}
}

void UAedirGaitComponent::LogLegs()
{
	static IConsoleVariable* LegLog = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.LegLog"), 0, TEXT("Log the feet and knees against the body, each leg's length and how far each foot wandered, every this many frames."));
	const ACharacter* Owner = Cast<ACharacter>(GetOwner());
	const USkeletalMeshComponent* Mesh = Owner ? Owner->GetMesh() : nullptr;
	const int32 Every = LegLog ? LegLog->GetInt() : 0;
	if (Every <= 0 || !Mesh || !Mesh->GetSkeletalMeshAsset())
	{
		LegLogFrames = -1;
		return;
	}
	const FTransform Body = Owner->GetActorTransform();
	FVector Foot[2], Knee[2], Thigh[2];
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		Foot[Slot] = Mesh->GetBoneLocation(Slot == 0 ? TEXT("foot_l") : TEXT("foot_r"));
		Knee[Slot] = Mesh->GetBoneLocation(Slot == 0 ? TEXT("calf_l") : TEXT("calf_r"));
		Thigh[Slot] = Mesh->GetBoneLocation(Slot == 0 ? TEXT("thigh_l") : TEXT("thigh_r"));
		if (LegLogFrames < 0)
		{
			LegLogLast[Slot] = Foot[Slot];
			LegLogStart[Slot] = Foot[Slot];
			LegLogPath[Slot] = 0.f;
		}
		LegLogPath[Slot] += static_cast<float>(FVector::Dist(Foot[Slot], LegLogLast[Slot]));
		LegLogLast[Slot] = Foot[Slot];
		// The shake: how far each joint's step this frame differs from its step the frame before, in the body's own frame.
		const FVector KneeHere = Body.InverseTransformPositionNoScale(Knee[Slot]);
		const FVector FootHere = Body.InverseTransformPositionNoScale(Foot[Slot]);
		if (LegLogFrames >= 0)
		{
			LegLogShake[Slot] += static_cast<float>((KneeHere - 2.0 * LegLogKnee[Slot][0] + LegLogKnee[Slot][1]).Size());
			LegLogShake[2 + Slot] += static_cast<float>((FootHere - 2.0 * LegLogFoot[Slot][0] + LegLogFoot[Slot][1]).Size());
		}
		else
		{
			LegLogKnee[Slot][0] = KneeHere;
			LegLogFoot[Slot][0] = FootHere;
		}
		LegLogKnee[Slot][1] = LegLogKnee[Slot][0];
		LegLogKnee[Slot][0] = KneeHere;
		LegLogFoot[Slot][1] = LegLogFoot[Slot][0];
		LegLogFoot[Slot][0] = FootHere;
		// The scrape: how far the ball of the foot slides along while it touches the ground.
		const FVector Ball = Mesh->GetBoneLocation(Slot == 0 ? TEXT("ball_l") : TEXT("ball_r"));
		FVector Ground, GroundNormal;
		SampleGround(Ball, Owner->GetActorLocation().Z - Owner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight(), Ground, GroundNormal);
		const float BallHeight = static_cast<float>(Ball.Z - Ground.Z);
		LegLogBallLow[Slot] = LegLogFrames <= 0 ? BallHeight : FMath::Min(LegLogBallLow[Slot], BallHeight);
		if (LegLogFrames >= 0 && BallHeight < AedirLegLogTouchCm)
		{
			LegLogScrape[Slot] += static_cast<float>(FVector::Dist2D(Ball, LegLogBall[Slot]));
			LegLogScrapeSwinging[Slot] += bSwinging[Slot] ? static_cast<float>(FVector::Dist2D(Ball, LegLogBall[Slot])) : 0.f;
		}
		LegLogBall[Slot] = Ball;
		// While stepping: how low the ball of the foot comes, as posed and as the body really has it.
		if (bSwinging[Slot] && SwingElapsed[Slot] > AedirLegLogSwingSkipSeconds && SwingElapsed[Slot] < SwingDuration[Slot] - AedirLegLogSwingSkipSeconds)
		{
			const UAedirBodyControlComponent* Posed = Owner->FindComponentByClass<UAedirBodyControlComponent>();
			const float PosedHeight = Posed ? static_cast<float>(Posed->GetPoseLocation(Slot == 0 ? TEXT("ball_l") : TEXT("ball_r")).Z - Ground.Z) : BallHeight;
			LegLogSwingLowPose[Slot] = FMath::Min(LegLogSwingLowPose[Slot], PosedHeight);
			LegLogSwingLowBody[Slot] = FMath::Min(LegLogSwingLowBody[Slot], BallHeight);
		}
		// The jitter: how much the physical knee's lag behind the pose changes from frame to frame. The pose itself moving
		// smoothly does not count, only the bodies shaking about it.
		if (const UAedirBodyControlComponent* Physical = Owner->FindComponentByClass<UAedirBodyControlComponent>())
		{
			const FName KneeBone = Slot == 0 ? TEXT("calf_l") : TEXT("calf_r");
			const FVector Lag = Mesh->GetBoneLocation(KneeBone) - Physical->GetPoseLocation(KneeBone);
			if (LegLogFrames >= 0)
			{
				LegLogJitter[Slot] += static_cast<float>((Lag - 2.0 * LegLogLag[Slot][0] + LegLogLag[Slot][1]).Size());
			}
			else
			{
				LegLogLag[Slot][0] = Lag;
			}
			LegLogLag[Slot][1] = LegLogLag[Slot][0];
			LegLogLag[Slot][0] = Lag;
			LegLogLagSize[Slot] = static_cast<float>(Lag.Size());
		}
	}
	// How far the shoulders are turned against the body: the line across them, seen from above.
	const FVector Across = Body.InverseTransformVectorNoScale(Mesh->GetBoneLocation(TEXT("upperarm_r")) - Mesh->GetBoneLocation(TEXT("upperarm_l")));
	const float ChestTurn = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(-Across.X), static_cast<float>(Across.Y)));
	// How fast the chest turns at most, in degrees a second.
	const float ChestDt = GetWorld()->GetDeltaSeconds();
	if (LegLogFrames >= 0 && ChestDt > KINDA_SMALL_NUMBER)
	{
		LegLogChestSpeed = FMath::Max(LegLogChestSpeed, FMath::Abs(FMath::FindDeltaAngleDegrees(LegLogChestLast, ChestTurn)) / ChestDt);
	}
	LegLogChestLast = ChestTurn;
	LegLogChestMin = LegLogFrames <= 0 ? ChestTurn : FMath::Min(LegLogChestMin, ChestTurn);
	// How far the trunk leans forward (positive) from upright: the line from the hips to the neck, seen from the side.
	const FVector TrunkLine = Body.InverseTransformVectorNoScale(Mesh->GetBoneLocation(TEXT("neck_01")) - Mesh->GetBoneLocation(TEXT("pelvis")));
	const float TrunkLean = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(TrunkLine.X), static_cast<float>(TrunkLine.Z)));
	LegLogLeanMin = LegLogFrames <= 0 ? TrunkLean : FMath::Min(LegLogLeanMin, TrunkLean);
	LegLogLeanMax = LegLogFrames <= 0 ? TrunkLean : FMath::Max(LegLogLeanMax, TrunkLean);
	LegLogChestMax = LegLogFrames <= 0 ? ChestTurn : FMath::Max(LegLogChestMax, ChestTurn);
	LegLogFrames = FMath::Max(LegLogFrames, 0) + 1;
	if (LegLogFrames < Every)
	{
		return;
	}
	const auto Local = [&Body](const FVector& World) { return Body.InverseTransformPositionNoScale(World); };
	const FVector FL = Local(Foot[0]), FR = Local(Foot[1]), KL = Local(Knee[0]), KR = Local(Knee[1]);
	UE_LOG(LogAedir, Log, TEXT("[Legs] %s stance %.2f fists %.2f lead %d dt %.5f | feet L %.1f %.1f R %.1f %.1f apart %.1f ahead %.1f | knees L %.1f R %.1f apart %.1f | thigh-calf %.1f %.1f calf-foot %.1f %.1f hip-foot %.1f %.1f | path %.2f %.2f net %.2f %.2f | shake knees %.2f %.2f feet %.2f %.2f | chest turn %.0f to %.0f | ball low %.1f %.1f scrape %.1f %.1f | jitter %.3f %.3f lag %.2f %.2f | looked past %d | scrape swinging %.1f %.1f leash %.1f %.1f | stepping ball low pose %.1f %.1f body %.1f %.1f | chest speed %.0f | trunk lean %.1f to %.1f"),
		*Owner->GetName(), GaitState.StanceAlpha, FistStanceAlpha, CreatureOwner && CreatureOwner->Combat && CreatureOwner->Combat->IsLeadFootRight() ? 1 : 0, GetWorld()->GetDeltaSeconds(), FL.X, FL.Y, FR.X, FR.Y, FR.Y - FL.Y, FR.X - FL.X, KL.Y, KR.Y, KR.Y - KL.Y,
		FVector::Dist(Thigh[0], Knee[0]), FVector::Dist(Thigh[1], Knee[1]), FVector::Dist(Knee[0], Foot[0]), FVector::Dist(Knee[1], Foot[1]), FVector::Dist(Thigh[0], Foot[0]), FVector::Dist(Thigh[1], Foot[1]),
		LegLogPath[0], LegLogPath[1], FVector::Dist(Foot[0], LegLogStart[0]), FVector::Dist(Foot[1], LegLogStart[1]),
		LegLogShake[0], LegLogShake[1], LegLogShake[2], LegLogShake[3], LegLogChestMin, LegLogChestMax, LegLogBallLow[0], LegLogBallLow[1], LegLogScrape[0], LegLogScrape[1], LegLogJitter[0], LegLogJitter[1], LegLogLagSize[0], LegLogLagSize[1], LegLogLookedPast, LegLogScrapeSwinging[0], LegLogScrapeSwinging[1], LegLogLeash[0], LegLogLeash[1], LegLogSwingLowPose[0], LegLogSwingLowPose[1], LegLogSwingLowBody[0], LegLogSwingLowBody[1], LegLogChestSpeed, LegLogLeanMin, LegLogLeanMax);
	LegLogChestSpeed = 0.f;
	for (float& Shake : LegLogShake)
	{
		Shake = 0.f;
	}
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		LegLogPath[Slot] = 0.f;
		LegLogStart[Slot] = Foot[Slot];
		LegLogScrape[Slot] = 0.f;
		LegLogJitter[Slot] = 0.f;
		LegLogScrapeSwinging[Slot] = 0.f;
		LegLogLeash[Slot] = 0.f;
		LegLogSwingLowPose[Slot] = 99.f;
		LegLogSwingLowBody[Slot] = 99.f;
	}
	LegLogFrames = 0;
}

void UAedirGaitComponent::ResolveArmReach(EAedirHand Hand, const UAedirCombatComponent* Combat, const UAedirInteractionComponent* Interaction, const FTransform& ActorTransform, const FVector& ProtectiveTargetWorld, float ProtectiveAlpha, FVector& OutTargetWorld, float& OutAlpha) const
{
	FAedirArmTargetBlend Blend;

	// Guard is the lowest priority: the hand rests at the guard offset relative to the actor.
	float GuardAlpha = 0.f;
	if (Combat && Combat->GetGuardPose(Hand, GuardAlpha))
	{
		const FVector& GuardOffset = Hand == EAedirHand::Left ? GuardHandOffsetLeft : GuardHandOffsetRight;
		Blend.Apply(ActorTransform.TransformPosition(GuardOffset), GuardAlpha);
	}
	else if (Combat && Interaction && !Interaction->GetHeldItem(Hand))
	{
		// The other hand's guard brings this one up with it.
		float OtherGuardAlpha = 0.f;
		if (Combat->GetGuardPose(Hand == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left, OtherGuardAlpha))
		{
			FVector ReadyOffset = ReadyHandOffsetRight;
			if (Hand == EAedirHand::Left)
			{
				ReadyOffset.Y = -ReadyOffset.Y;
			}
			// It is held before the chest, so it turns with the chest when a swing turns it; held still in front of the hips
			// it would pull the arm out straight across the body.
			ReadyOffset = FRotator(0.f, SmoothedSwingTwist, 0.f).RotateVector(ReadyOffset);
			Blend.Apply(ActorTransform.TransformPosition(ReadyOffset), FMath::SmoothStep(0.f, 1.f, OtherGuardAlpha) * ReadyHandShare);
		}
	}
	// With a blade up in the other hand alone, an empty hand is held ready before the belly, in the frame the shoulders turn
	// to, so it goes round with the trunk as the blade swings.
	if (Interaction && !Interaction->GetHeldItem(Hand) && BodyMesh)
	{
		const UAedirFistArms* Fists = CreatureOwner->FindComponentByClass<UAedirFistArms>();
		const EAedirHand Other = Hand == EAedirHand::Left ? EAedirHand::Right : EAedirHand::Left;
		const float Up = Fists && Fists->IsArmed(Other) && !Fists->IsHeld(Hand) ? Fists->GetRaised(Other) * (1.f - Fists->GetGripAlpha()) : 0.f;
		if (Up > 0.f)
		{
			const FVector ShoulderL = BodyMesh->GetBoneLocation(TEXT("upperarm_l"));
			const FVector ShoulderR = BodyMesh->GetBoneLocation(TEXT("upperarm_r"));
			const FVector Across = FVector::VectorPlaneProject(ShoulderR - ShoulderL, FVector::UpVector).GetSafeNormal();
			if (!Across.IsNearlyZero())
			{
				const FVector Ahead = FVector::CrossProduct(Across, FVector::UpVector);
				const float Side = Hand == EAedirHand::Left ? -1.f : 1.f;
				const float Size = static_cast<float>(ActorTransform.GetScale3D().X);
				const FVector Held = (Hand == EAedirHand::Left ? ShoulderL : ShoulderR)
					+ (Ahead * FreeHandBladeOffset.X + Across * (Side * FreeHandBladeOffset.Y) - FVector::UpVector * FreeHandBladeOffset.Z) * Size;
				Blend.Apply(Held, FMath::SmoothStep(0.f, 1.f, Up) * FreeHandBladeShare);
			}
		}
	}

	// A hand held to a hurt place, over the guard; reaching for something and swinging come over it, but not over a flinch.
	// On its way there it comes round in front of the body on an arc, never through it or round behind.
	const int32 ClutchSlot = Hand == EAedirHand::Left ? 0 : 1;
	const float Way = ClutchAlpha[ClutchSlot];
	const FVector ClutchOnArc = ClutchTarget[ClutchSlot] + ActorTransform.GetUnitAxis(EAxis::X) * (4.f * Way * (1.f - Way) * ClutchArcCm * static_cast<float>(ActorTransform.GetScale3D().X));
	Blend.Apply(ClutchOnArc, Way);

	FVector ReachTarget = FVector::ZeroVector;
	float ReachAlpha = 0.f;
	QueryReachPose(Interaction, Hand, ReachTarget, ReachAlpha);
	Blend.Apply(ReachTarget, ReachAlpha);

	// The swing is the highest priority and overrides both the guard and the interaction reach, except while the hand puts a
	// weapon on the belt or draws it: then the way to the belt leads, or the hand that holds the weapon stays where it is
	// carried and never gets round to the far hip.
	FVector SwingTarget = FVector::ZeroVector;
	float SwingAlpha = 0.f;
	if (Combat && Combat->GetSwingPose(Hand, SwingTarget, SwingAlpha))
	{
		Blend.Apply(SwingTarget, SwingAlpha);
	}
	FVector HolsterDir;
	float HolsterShare = 0.f;
	if (Interaction && Interaction->GetHolsterAim(Hand, HolsterDir, HolsterShare))
	{
		Blend.Apply(ReachTarget, ReachAlpha);
	}
	// Just drawn, the hand pulls the weapon up out of the belt before it carries it on.
	FVector PullTarget;
	float PullAlpha = 0.f;
	if (Interaction && Interaction->GetDrawPull(Hand, PullTarget, PullAlpha))
	{
		Blend.Apply(PullTarget, PullAlpha);
	}

	if (bClutchFlinch[ClutchSlot])
	{
		Blend.Apply(ClutchOnArc, Way);
	}
	HandJobNow[ClutchSlot] = FMath::Clamp(FMath::Max3(FMath::Max(Way, ReachAlpha), FMath::Max(SwingAlpha, PullAlpha), ProtectiveAlpha), 0.f, 1.f);

	// Tipping over past the feet while still on them, an arm that is free swings out against the way the body goes, the
	// further over the more, to help the steps catch it; once falling the protective reflex below takes the arm instead.
	if (BalanceComponent && BodyMesh && Interaction && !Interaction->GetHeldItem(Hand) && !BalanceComponent->IsRagdoll() && BalanceComponent->IsCenterOfMassOutsideSupport())
	{
		const UAedirFistArms* ToppleFists = CreatureOwner->FindComponentByClass<UAedirFistArms>();
		const float Free = (1.f - SwingAlpha) * (ToppleFists ? 1.f - ToppleFists->GetRaised(Hand) : 1.f);
		const float Out = FMath::Max(-BalanceComponent->GetSupportMargin() - BalanceComponent->ToppleFreeCm, 0.f);
		const FVector FeetMid = (BodyMesh->GetBoneLocation(TEXT("foot_l")) + BodyMesh->GetBoneLocation(TEXT("foot_r"))) * 0.5;
		const FVector Over = FVector::VectorPlaneProject(BalanceComponent->GetCenterOfMassWorld() - FeetMid, FVector::UpVector).GetSafeNormal();
		const float Share = FMath::SmoothStep(0.f, FMath::Max(BalanceComponent->ToppleFallOutsideCm, 1.f), Out) * FMath::Clamp(ToppleArmOutShare, 0.f, 1.f) * Free;
		if (Share > 0.f && !Over.IsNearlyZero())
		{
			const FVector Shoulder = BodyMesh->GetBoneLocation(Hand == EAedirHand::Left ? TEXT("upperarm_l") : TEXT("upperarm_r"));
			const FVector Outward = ActorTransform.GetUnitAxis(EAxis::Y) * (Hand == EAedirHand::Left ? -1.f : 1.f);
			const FVector ArmWay = (-Over + Outward * ToppleArmWay.Y + ActorTransform.GetUnitAxis(EAxis::X) * ToppleArmWay.X - FVector::UpVector * ToppleArmWay.Z).GetSafeNormal();
			const FVector Wanted = Shoulder + ArmWay * (ToppleArmReachCm * static_cast<float>(ActorTransform.GetScale3D().X));
			Blend.Apply(Wanted, Share);
			static const IConsoleVariable* ToppleLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.BalanceLog"));
			if (ToppleLog && ToppleLog->GetInt() >= (CreatureOwner->IsPlayerControlled() ? 1 : 2))
			{
				const FVector WantLocal = ActorTransform.InverseTransformVectorNoScale(Wanted - Shoulder);
				const FVector HandLocal = ActorTransform.InverseTransformVectorNoScale(BodyMesh->GetBoneLocation(Hand == EAedirHand::Left ? TEXT("hand_l") : TEXT("hand_r")) - Shoulder);
				const FVector OverLocal = ActorTransform.InverseTransformVectorNoScale(Over);
				UE_LOG(LogAedir, Display, TEXT("[ToppleArm] %s t %.3f %s out %.1f share %.2f over %.2f %.2f want %.0f %.0f %.0f hand %.0f %.0f %.0f"), *CreatureOwner->GetName(), GetWorld()->GetTimeSeconds(),
					Hand == EAedirHand::Left ? TEXT("L") : TEXT("R"), Out, Share, OverLocal.X, OverLocal.Y, WantLocal.X, WantLocal.Y, WantLocal.Z, HandLocal.X, HandLocal.Y, HandLocal.Z);
			}
		}
	}

	// The protective reflex is the highest priority while falling and overrides the swing.
	Blend.Apply(ProtectiveTargetWorld, ProtectiveAlpha);

	OutTargetWorld = Blend.Target;
	OutAlpha = Blend.Alpha;
}

namespace
{
	// The parts a hand can be put to, and how the hand for each is chosen.
	enum class EAedirClutchPart : uint8
	{
		None,
		Head,
		Neck,
		Shoulder,
		Arm,
		Trunk,
		Thigh
	};

	// What part of the body this bone is, and on which side it is: -1 the left, 1 the right, 0 the middle (then the side the
	// place itself is on decides).
	EAedirClutchPart AedirClutchPartOf(FName Bone, int32& OutSide)
	{
		const FString Name = Bone.ToString();
		OutSide = Name.EndsWith(TEXT("_l")) ? -1 : Name.EndsWith(TEXT("_r")) ? 1 : 0;
		if (Name.StartsWith(TEXT("clavicle")) || Name.StartsWith(TEXT("upperarm")))
		{
			return EAedirClutchPart::Shoulder;
		}
		if (Name.StartsWith(TEXT("lowerarm")) || Name.StartsWith(TEXT("hand")))
		{
			return EAedirClutchPart::Arm;
		}
		if (Name.StartsWith(TEXT("thigh")))
		{
			return EAedirClutchPart::Thigh;
		}
		if (Name.StartsWith(TEXT("head")))
		{
			return EAedirClutchPart::Head;
		}
		if (Name.StartsWith(TEXT("neck")))
		{
			return EAedirClutchPart::Neck;
		}
		if (Name.StartsWith(TEXT("spine")) || Name == TEXT("pelvis"))
		{
			return EAedirClutchPart::Trunk;
		}
		return EAedirClutchPart::None;
	}
}

void UAedirGaitComponent::UpdateOwnArmHold()
{
	// Which arm, if any, the other hand holds on its hand or forearm now.
	int32 Held = -1;
	for (int32 Slot = 0; Slot < 2 && Held < 0; ++Slot)
	{
		const FString Bone = HandFlinch[Slot].Bone.ToString();
		const TCHAR* Other = Slot == 0 ? TEXT("_r") : TEXT("_l");
		const bool bArm = Bone.StartsWith(TEXT("hand")) || Bone.StartsWith(TEXT("lowerarm")) || Bone.StartsWith(TEXT("thumb")) || Bone.StartsWith(TEXT("index"))
			|| Bone.StartsWith(TEXT("middle")) || Bone.StartsWith(TEXT("ring")) || Bone.StartsWith(TEXT("pinky"));
		if (ClutchAlpha[Slot] > 0.05f && bArm && Bone.EndsWith(Other))
		{
			Held = 1 - Slot;
		}
	}
	if (Held == OwnArmHeldSide || !BodyMesh)
	{
		return;
	}
	// The held arm's hand and forearm and the holding hand go through each other (and through other bodies' parts) while
	// it lasts; the rest of both arms stays solid.
	const auto Let = [this](int32 Side, ECollisionResponse Response)
	{
		const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
		const TCHAR* OtherSuffix = Side == 0 ? TEXT("_r") : TEXT("_l");
		for (FBodyInstance* Body : BodyMesh->Bodies)
		{
			const FString Name = Body && Body->BodySetup.IsValid() ? Body->BodySetup->BoneName.ToString() : FString();
			const bool bHand = Name.StartsWith(TEXT("hand")) || Name.StartsWith(TEXT("thumb")) || Name.StartsWith(TEXT("index")) || Name.StartsWith(TEXT("middle"))
				|| Name.StartsWith(TEXT("ring")) || Name.StartsWith(TEXT("pinky"));
			if ((Name.EndsWith(Suffix) && (bHand || Name.StartsWith(TEXT("lowerarm")))) || (Name.EndsWith(OtherSuffix) && bHand))
			{
				Body->SetResponseToChannel(ECC_PhysicsBody, Response);
			}
		}
	};
	if (OwnArmHeldSide >= 0)
	{
		Let(OwnArmHeldSide, ECR_Block);
	}
	if (Held >= 0)
	{
		Let(Held, ECR_Ignore);
	}
	UE_LOG(LogAedir, Log, TEXT("[Clutch] %s %s"), *GetNameSafe(GetOwner()), Held >= 0 ? (Held == 0 ? TEXT("holds its left hand: the hands pass through each other") : TEXT("holds its right hand: the hands pass through each other")) : TEXT("lets go of its own hand: the hands are solid again"));
	OwnArmHeldSide = Held;
}

void UAedirGaitComponent::UpdateFace(float DeltaTime, bool bHoisted)
{
	UWorld* World = GetWorld();
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	if (!World || !Body)
	{
		return;
	}
	const UAedirStatsComponent* Stats = CreatureOwner->Stats;
	const bool bDead = Stats && (Stats->IsDead() || Stats->IsDying());
	const bool bOut = bDead || (Stats && Stats->IsKnockedOut());
	const UAedirCombatComponent* Combat = CreatureOwner->Combat;

	// Pain: a sharp look at each blow that takes health, fading, over a lasting one for the health already gone.
	const float Health = Stats ? Stats->GetHealthFraction() : 1.f;
	if (FaceLastHealth >= 0.f && Health < FaceLastHealth)
	{
		FacePainFlash = FMath::Min(1.f, FacePainFlash + (FaceLastHealth - Health) * FacePainPerHealth);
	}
	FaceLastHealth = Health;
	FacePainFlash = FMath::Max(0.f, FacePainFlash - FacePainFadePerSecond * DeltaTime);
	// A wound that still bleeds and a broken limb go on hurting; lying on the ground is never easy.
	const bool bLying = BalanceComponent && BalanceComponent->IsRagdoll();
	float Hurting = 0.f;
	if (const UAedirWoundComponent* Sores = CreatureOwner->Wounds)
	{
		const AGameStateBase* GameState = World->GetGameState();
		const double ServerNow = GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
		for (const FAedirWound& Wound : Sores->ActiveWounds)
		{
			if (UAedirWoundComponent::ComputeBleedRate(Wound.Type, Wound.GetSeverity(), static_cast<float>(ServerNow - Wound.StartServerTime)) > 0.f)
			{
				Hurting = FMath::Max(Hurting, Wound.GetSeverity());
			}
		}
		for (const EAedirLimb Limb : { EAedirLimb::LeftArm, EAedirLimb::RightArm, EAedirLimb::LeftLeg, EAedirLimb::RightLeg })
		{
			Hurting = Sores->IsLimbBroken(Limb) ? 1.f : Hurting;
		}
	}
	const float Pain = FMath::Clamp(FMath::Max(FMath::Max3(FacePainFlash, (1.f - Health) * FaceLastingPainMax, Hurting * FaceWoundPainMax), bLying ? FaceDownPain : 0.f), 0.f, 1.f);
	// Strain: out of breath, swinging, hauling up off the ground.
	if (!(BalanceComponent && BalanceComponent->IsRagdoll()))
	{
		FaceLastExertion = GaitState.BreathExertion;
	}
	float Swing = 0.f;
	FVector Unused;
	for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
	{
		float Alpha = 0.f;
		if (Combat && Combat->GetSwingPose(Hand, Unused, Alpha))
		{
			Swing = FMath::Max(Swing, Alpha);
		}
	}
	const float Effort = FMath::Clamp(FMath::Max3(FaceLastExertion * 0.6f, Swing * 0.7f, bHoisted ? 0.85f : 0.f), 0.f, 1.f);
	const UAedirFistArms* FaceFists = CreatureOwner->FindComponentByClass<UAedirFistArms>();
	const float Fight = bLying ? (FaceFists && FaceFists->IsSteering() ? 1.f : 0.f) : FMath::Max(GaitState.StanceAlpha, FistStanceAlpha);
	const float Want[4] = { bOut ? 0.f : Pain, bOut ? 0.f : Effort, bOut ? 0.f : Fight, bOut ? 1.f : 0.f };
	for (int32 Part = 0; Part < 4; ++Part)
	{
		FaceLevels[Part] = AedirDtInterp(FaceLevels[Part], Want[Part], DeltaTime, FaceInterpSpeed);
	}
	GaitState.FacePain = FaceLevels[0];
	GaitState.FaceEffort = FaceLevels[1];
	GaitState.FaceFight = FaceLevels[2];
	GaitState.FaceSlack = FaceLevels[3];

	// Blinks, at random, none while out cold.
	NextBlinkIn -= DeltaTime;
	if (NextBlinkIn <= 0.f && !bOut)
	{
		BlinkLeft = BlinkSeconds;
		NextBlinkIn = LookChance.FRandRange(BlinkIntervalMinSeconds, FMath::Max(BlinkIntervalMinSeconds, BlinkIntervalMaxSeconds));
	}
	BlinkLeft = FMath::Max(0.f, BlinkLeft - DeltaTime);
	GaitState.FaceBlink = BlinkSeconds > KINDA_SMALL_NUMBER ? FMath::Sin(UE_PI * FMath::Clamp(1.f - BlinkLeft / BlinkSeconds, 0.f, 1.f)) * (BlinkLeft > 0.f ? 1.f : 0.f) : 0.f;

	// The eyes: the creature or thing nearest the way the body looks, else straight on.
	const FVector Eyes = Body->GetBoneLocation(TEXT("head"));
	const FVector Aim = CreatureOwner->GetControlRotation().Vector();
	const auto PlaceOf = [](const AActor* Actor)
	{
		if (const AAedirCreature* Creature = Cast<AAedirCreature>(Actor))
		{
			if (Creature->GetMesh() && Creature->GetMesh()->GetBoneIndex(TEXT("head")) != INDEX_NONE)
			{
				return Creature->GetMesh()->GetBoneLocation(TEXT("head"));
			}
		}
		FVector Origin;
		FVector Extent;
		Actor->GetActorBounds(true, Origin, Extent);
		return Origin;
	};
	const float Cone = FMath::Cos(FMath::DegreesToRadians(EyeConeDegrees));
	if (bAttentionOn)
	{
		EyeActor = nullptr;
	}
	else if (World->GetTimeSeconds() >= NextEyeSearch)
	{
		// A little off the beat each time, so a crowd does not all look about on the same frame.
		NextEyeSearch = World->GetTimeSeconds() + EyeSearchSeconds * LookChance.FRandRange(0.8f, 1.2f);
		EyeActor = nullptr;
		if (!bOut)
		{
			const double CostStart = FPlatformTime::Seconds();
			ON_SCOPE_EXIT
			{
				const double Spent = FPlatformTime::Seconds() - CostStart;
				GAedirGaitCost.EyeSeconds += Spent;
				GAedirGaitCost.WorstEyeSeconds = FMath::Max(GAedirGaitCost.WorstEyeSeconds, Spent);
				++GAedirGaitCost.EyeSearches;
			};
			// Creatures and items come from their lists, not a physics overlap: an overlap went through every limb body of
			// every creature near (about 1 ms in a crowd). Other moving things are still found by an overlap of their own kind.
			float Best = Cone;
			const float RadiusSquared = FMath::Square(EyeSearchRadiusCm);
			const auto Consider = [&](const AActor* Other)
			{
				if (!Other || Other == CreatureOwner || Other->IsAttachedTo(CreatureOwner) || Other->GetOwner() == CreatureOwner
					|| FVector::DistSquared(Other->GetActorLocation(), Eyes) > RadiusSquared)
				{
					return;
				}
				const float Dot = static_cast<float>(FVector::DotProduct((PlaceOf(Other) - Eyes).GetSafeNormal(), Aim));
				if (Dot > Best)
				{
					Best = Dot;
					EyeActor = const_cast<AActor*>(Other);
				}
			};
			// Dev A/B (aedir.EyesByOverlap 1): the old search, one overlap over creatures' bodies and items as well.
			static const IConsoleVariable* ByOverlap = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.EyesByOverlap"), 0, TEXT("Dev: the eyes find what to look at with one physics overlap of everything near, as before (1)."));
			const bool bOldSearch = ByOverlap && ByOverlap->GetInt() != 0;
			if (!bOldSearch)
			{
				for (TActorIterator<AAedirCreature> It(World); It; ++It)
				{
					Consider(*It);
				}
				for (TActorIterator<AAedirItemActor> It(World); It; ++It)
				{
					Consider(*It);
				}
			}
			TArray<FOverlapResult> Hits;
			FCollisionObjectQueryParams Types;
			Types.AddObjectTypesToQuery(ECC_WorldDynamic);
			if (bOldSearch)
			{
				Types.AddObjectTypesToQuery(ECC_Pawn);
				Types.AddObjectTypesToQuery(ECC_PhysicsBody);
			}
			FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirEyes), false, CreatureOwner);
			World->OverlapMultiByObjectType(Hits, Eyes, FQuat::Identity, Types, FCollisionShape::MakeSphere(EyeSearchRadiusCm), Params);
			for (const FOverlapResult& Hit : Hits)
			{
				const AActor* Other = Hit.GetActor();
				if (Other && (bOldSearch || (!Other->IsA<AAedirCreature>() && !Other->IsA<AAedirItemActor>())))
				{
					Consider(Other);
				}
			}
		}
	}
	const AActor* Seen = EyeActor.Get();
	// The player's eyes settle on the item they target or reach for.
	const bool bOnItem = bItemGlanceOn && ItemGlanceAlpha > 0.05f;
	// Looking about freely, the eyes go the way the free look has them.
	const FVector FreeAim = FRotator(FreeLookEyes.Y, CreatureOwner->GetActorRotation().Yaw + FreeLookEyes.X, 0.f).Vector();
	const FVector Point = bFreeLook ? Eyes + FreeAim * 1000.f : bAttentionOn ? AttentionPoint : bOnItem ? ItemGlancePoint : Seen ? PlaceOf(Seen) : Eyes + Aim * 1000.f;
	EyePoint = EyeAlphaNow <= KINDA_SMALL_NUMBER ? Point : AedirDtInterpV(EyePoint, Point, DeltaTime, 18.f);
	EyeAlphaNow = AedirDtInterp(EyeAlphaNow, bOut ? 0.f : 1.f, DeltaTime, 8.f);
	GaitState.EyeTargetWorld = EyePoint;
	GaitState.EyeDirInHead = Body->GetBoneQuaternion(TEXT("head")).UnrotateVector((EyePoint - Eyes).GetSafeNormal());
	GaitState.EyeTargetAlpha = EyeAlphaNow;
	GaitState.EyeMaxSideDegrees = EyeMaxSideDegrees + FreeLookEyeReach;
	GaitState.EyeMaxUpDegrees = EyeMaxUpDegrees;
	GaitState.EyeMaxDownDegrees = EyeMaxDownDegrees;
	GaitState.EyeFullDegrees = FMath::Max(EyeFullDegrees, EyeMaxSideDegrees + FreeLookEyeReach);
}

FTransform UAedirGaitComponent::ChestFrame() const
{
	const FVector Scale(CreatureOwner ? FMath::Max(FMath::Abs(CreatureOwner->GetActorScale3D().X), KINDA_SMALL_NUMBER) : 1.0);
	const USkeletalMeshComponent* Mesh = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	const USkeletalMesh* Model = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
	const int32 Chest = Model ? Model->GetRefSkeleton().FindBoneIndex(TEXT("spine_05")) : INDEX_NONE;
	if (Chest == INDEX_NONE)
	{
		FTransform Whole = CreatureOwner ? CreatureOwner->GetActorTransform() : FTransform::Identity;
		Whole.SetScale3D(Scale);
		return Whole;
	}
	const FQuat ChestRest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), Chest).GetRotation();
	const FQuat Turn = Mesh->GetBoneQuaternion(TEXT("spine_05")) * ChestRest.Inverse() * CreatureOwner->GetBaseRotationOffset().Inverse();
	return FTransform(Turn.GetNormalized(), Mesh->GetBoneLocation(TEXT("spine_05")), Scale);
}

FVector UAedirGaitComponent::ClutchLineFrom(const FVector& Shoulder, const FVector& PointWorld, const FVector& OutwardWorld, const FVector& Up) const
{
	FVector Line = PointWorld - Shoulder;
	const double Rise = FVector::DotProduct(Line, Up);
	if (Rise < 0.0)
	{
		Line -= Up * (Rise * (1.0 - ClutchFingersDropShare));
	}
	return FVector::VectorPlaneProject(Line, OutwardWorld).GetSafeNormal();
}

float UAedirGaitComponent::ClutchFarShareOf(int32 Slot, const FVector& OutwardWorld, const FTransform& ActorTransform) const
{
	const FVector Level = FVector::VectorPlaneProject(OutwardWorld, ActorTransform.GetUnitAxis(EAxis::Z)).GetSafeNormal();
	return FMath::Clamp(static_cast<float>(FVector::DotProduct(Level, ActorTransform.GetUnitAxis(EAxis::Y))) * (Slot == 0 ? 1.f : -1.f), 0.f, 1.f);
}

bool UAedirGaitComponent::TakesBothHands(FName Bone, float HipCm, const TArray<FName>& Bones, float GroinCm)
{
	return Bones.Contains(Bone) && (Bone.ToString().StartsWith(TEXT("neck")) || HipCm > GroinCm);
}

void UAedirGaitComponent::UpdateClutch(float DeltaTime, const UAedirCombatComponent* Combat, const UAedirInteractionComponent* Interaction, const FTransform& ActorTransform)
{
	// Everything here is in the chest's frame, whether the body stands, bends or lies.
	const FVector Up = ActorTransform.GetUnitAxis(EAxis::Z);
	ClutchUp = Up;
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	const UAedirWoundComponent* WoundComponent = CreatureOwner ? CreatureOwner->Wounds.Get() : nullptr;
	const UWorld* World = GetWorld();
	float Wanted[2] = { 0.f, 0.f };
	FVector Goal[2] = { ClutchTarget[0], ClutchTarget[1] };
	FVector PlaceNow[2] = { ClutchPlace[0], ClutchPlace[1] };
	FVector OutNow[2] = { ClutchOutward[0], ClutchOutward[1] };
	bool bFlinchHand[2] = { false, false };
	// The hands pressed to a mortal wound: a surrender does not raise them off it.
	bool bMortalHand[2] = { false, false };
	// Holding a mortal wound lying, a hand goes in between the body and the ground to it further round.
	bool bMortalHold = false;
	PressWoundId[0] = PressWoundId[1] = INDEX_NONE;
	const UAedirStatsComponent* SenseStats = CreatureOwner ? CreatureOwner->Stats.Get() : nullptr;
	const bool bDown = !Body || !World || (SenseStats && (SenseStats->IsDead() || SenseStats->IsDying() || SenseStats->IsKnockedOut()));
	const bool bLying = BalanceComponent && BalanceComponent->IsRagdoll();
	// Only a grave wound is held: the same ones the body bends over.
	const auto Grave = [&](const FAedirWound& Wound)
	{
		return WoundComponent && WoundComponent->IsGraveWound(Wound);
	};
	// And only once the shock of it has passed.
	const auto Felt = [&](const FAedirWound& Wound)
	{
		const double* At = WoundFeltAt.Find(Wound.Id);
		return !World || (At && World->GetTimeSeconds() >= *At);
	};
	if (WoundComponent && World)
	{
		for (const FAedirWound& Wound : WoundComponent->ActiveWounds)
		{
			if (!WoundFeltAt.Contains(Wound.Id))
			{
				WoundFeltAt.Add(Wound.Id, World->GetTimeSeconds() + FMath::FRandRange(FMath::Min(ClutchAfterSecondsMinMax.X, ClutchAfterSecondsMinMax.Y), ClutchAfterSecondsMinMax.Y));
			}
		}
		for (auto It = WoundFeltAt.CreateIterator(); It; ++It)
		{
			if (!WoundComponent->ActiveWounds.ContainsByPredicate([Id = It.Key()](const FAedirWound& Wound) { return Wound.Id == Id; }))
			{
				It.RemoveCurrent();
			}
		}
	}

	const auto Free = [&](int32 Slot)
	{
		const EAedirHand Hand = Slot == 0 ? EAedirHand::Left : EAedirHand::Right;
		return !(Interaction && Interaction->GetHeldItem(Hand)) && !(WoundComponent && WoundComponent->HasUselessHand(Slot == 0)) && !(BalanceComponent && BalanceComponent->IsHandGoingDown(Slot));
	};
	// The wrist a little off the skin and back towards the hand's own shoulder, so the palm and fingers lie over the place.
	const auto WristAt = [&](int32 Slot, const FVector& PointWorld, const FVector& OutwardWorld)
	{
		const FVector Shoulder = Body->GetBoneLocation(Slot == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"));
		const FVector Back = -ClutchLineFrom(Shoulder, PointWorld, OutwardWorld, Up);
		const float Scale = static_cast<float>(ActorTransform.GetScale3D().X);
		return PointWorld + (OutwardWorld * ClutchSkinCm + Back * ClutchPalmCm) * Scale;
	};
	// Whether a wrist can go there at all: in reach of its arm, not behind the shoulders, not far past the other one. One
	// just out of reach is brought in to what the arm can do.
	const auto Reach = [&](int32 Slot, FVector& InOutWrist, float FarShare)
	{
		const float Scale = static_cast<float>(ActorTransform.GetScale3D().X);
		const TCHAR* Suffix = Slot == 0 ? TEXT("_l") : TEXT("_r");
		// Reaching across, the shoulder comes forward with the shoulder blade drawn round and the chest turned: as far as it
		// has still to come.
		const FVector ShoulderNow = Body->GetBoneLocation(FName(FString(TEXT("upperarm")) + Suffix));
		const FVector OtherShoulder = Body->GetBoneLocation(Slot == 0 ? TEXT("upperarm_r") : TEXT("upperarm_l"));
		const double CollarCm = FVector::Dist(Body->GetBoneLocation(FName(FString(TEXT("clavicle")) + Suffix)), ShoulderNow);
		const double ShoulderForwardCm = CollarCm * FMath::Sin(FMath::DegreesToRadians(ClutchShoulderForwardDegrees))
			+ FVector::Dist(ShoulderNow, OtherShoulder) * 0.5 * FMath::Sin(FMath::DegreesToRadians(ClutchTrunkTurnDegrees));
		const FVector Shoulder = ShoulderNow + ActorTransform.GetUnitAxis(EAxis::X) * (ShoulderForwardCm * FMath::Max(FarShare - ClutchFarShare[Slot], 0.f));
		const FVector Elbow = Body->GetBoneLocation(FName(FString(TEXT("lowerarm")) + Suffix));
		const float Arm = static_cast<float>(FVector::Dist(Shoulder, Elbow) + FVector::Dist(Elbow, Body->GetBoneLocation(FName(FString(TEXT("hand")) + Suffix)))) * ClutchReachShare;
		const FVector To = InOutWrist - Shoulder;
		if (To.Size() > Arm + ClutchReachSlackCm * Scale)
		{
			return false;
		}
		InOutWrist = Shoulder + To.GetClampedToMaxSize(Arm);
		FVector FromMiddle = ActorTransform.InverseTransformVectorNoScale(InOutWrist - (Shoulder + OtherShoulder) * 0.5);
		// Coming across the chest the wrist stays out in front of it: a hand sent into the chest is stopped on it and the arm
		// strains and shakes against it.
		const double Half = FMath::Max(FMath::Abs(ActorTransform.InverseTransformVectorNoScale(OtherShoulder - Shoulder).Y) * 0.5, 1.0);
		const double Inside = 1.0 - FMath::SmoothStep(Half * 0.9, Half * 1.25, FMath::Abs(FromMiddle.Y));
		if (FromMiddle.Z < ClutchChestTopCm * Scale && FromMiddle.Z > -ClutchChestBottomCm * Scale && FromMiddle.X < ClutchChestAheadCm * Scale * Inside)
		{
			FromMiddle.X = ClutchChestAheadCm * Scale * Inside;
			InOutWrist = (Shoulder + OtherShoulder) * 0.5 + ActorTransform.TransformVectorNoScale(FromMiddle);
			InOutWrist = Shoulder + (InOutWrist - Shoulder).GetClampedToMaxSize(Arm);
		}
		const double OtherSide = ActorTransform.InverseTransformVectorNoScale(OtherShoulder - Shoulder).Y;
		const double Across = ActorTransform.InverseTransformVectorNoScale(InOutWrist - OtherShoulder).Y * FMath::Sign(OtherSide);
		return FromMiddle.X > -ClutchWristBehindMaxCm * Scale && Across < ClutchWristAcrossMaxCm * Scale;
	};
	// Where that hand holds a place on a bone, and the way out of the body there: brought round to where a hand comes to from
	// the front. False for one it cannot get to.
	const auto HoldOf = [&](int32 Slot, FName Bone, const FVector& At, FVector& OutPlace, FVector& OutOutward, FVector& OutWrist)
	{
		int32 PartSide = 0;
		const EAedirClutchPart Part = AedirClutchPartOf(Bone, PartSide);
		const FVector BoneAt = Body->GetBoneLocation(Bone);
		const float Scale = static_cast<float>(ActorTransform.GetScale3D().X);
		const FVector Ahead = ActorTransform.GetUnitAxis(EAxis::X);
		if (Part == EAedirClutchPart::Head)
		{
			// By the ear or behind it, a blow is held from the side of the face: a hand reached round to behind the ear twists
			// the arm up over itself and it thrashes about. The place is taken forward to the temple, and held from outside.
			FVector Round = ActorTransform.InverseTransformVectorNoScale(At - BoneAt);
			Round.X = FMath::Max(Round.X, static_cast<double>(ClutchHeadFrontCm * Scale));
			OutPlace = BoneAt + ActorTransform.TransformVectorNoScale(Round);
			const FVector SideOut = ActorTransform.TransformVectorNoScale(FVector(0.f, Slot == 0 ? -1.f : 1.f, 0.f));
			OutOutward = ((At - BoneAt).GetSafeNormal() + SideOut).GetSafeNormal();
			OutWrist = WristAt(Slot, OutPlace, OutOutward);
			return Reach(Slot, OutWrist, 0.f);
		}
		// The line the part runs along, and the place's way out from it.
		FVector From = Body->GetBoneLocation(TEXT("pelvis"));
		FVector To = Body->GetBoneLocation(TEXT("neck_01"));
		const FString Suffix = PartSide < 0 ? TEXT("_l") : TEXT("_r");
		const bool bArm = (Part == EAedirClutchPart::Shoulder || Part == EAedirClutchPart::Arm) && !Bone.ToString().StartsWith(TEXT("clavicle"));
		if (bArm)
		{
			const bool bUpper = Bone.ToString().StartsWith(TEXT("upperarm"));
			From = Body->GetBoneLocation(FName((bUpper ? TEXT("upperarm") : TEXT("lowerarm")) + Suffix));
			To = Body->GetBoneLocation(FName((bUpper ? TEXT("lowerarm") : TEXT("hand")) + Suffix));
		}
		else if (Part == EAedirClutchPart::Thigh)
		{
			From = Body->GetBoneLocation(FName(TEXT("thigh") + Suffix));
			To = Body->GetBoneLocation(FName(TEXT("calf") + Suffix));
		}
		else if (Part == EAedirClutchPart::Neck)
		{
			From = Body->GetBoneLocation(TEXT("neck_01"));
			To = Body->GetBoneLocation(TEXT("head"));
		}
		const FVector Axis = (To - From).GetSafeNormal();
		const FVector On = From + Axis * FVector::DotProduct(At - From, Axis);
		const FVector OwnShoulder = Body->GetBoneLocation(Slot == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"));
		const FVector Front = FVector::VectorPlaneProject(bArm ? Ahead * 2.0 + (OwnShoulder - On).GetSafeNormal() : Ahead, Axis).GetSafeNormal();
		const FVector Radial = At - On;
		if (Axis.IsNearlyZero() || Front.IsNearlyZero())
		{
			return false;
		}
		const FVector Beside = FVector::CrossProduct(Axis, Front);
		float Angle = Radial.Size() < 0.5 ? 0.f : FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(Radial, Beside)), static_cast<float>(FVector::DotProduct(Radial, Front))));
		if (!bArm && FMath::Abs(Angle) > ClutchRoundGiveUpDegrees)
		{
			return false;
		}
		Angle = FMath::Clamp(Angle, -ClutchRoundHoldDegrees, ClutchRoundHoldDegrees);
		// Round the other side of the trunk from this hand (the right side is that of a positive angle).
		if (!bArm && Part == EAedirClutchPart::Trunk && Angle * (Slot == 0 ? 1.f : -1.f) > ClutchFarRoundHoldDegrees)
		{
			Angle = ClutchFarRoundHoldDegrees * (Slot == 0 ? 1.f : -1.f);
		}
		OutOutward = (Front * FMath::Cos(FMath::DegreesToRadians(Angle)) + Beside * FMath::Sin(FMath::DegreesToRadians(Angle))).GetSafeNormal();
		// Lying on the place, no hand gets in under the body to it.
		if (bLying && OutOutward.Z < -(bMortalHold ? MortalUnderShare : ClutchUnderShare))
		{
			static const IConsoleVariable* UnderLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
			UE_CLOG(UnderLog && UnderLog->GetInt() > 1, LogAedir, Log, TEXT("[ClutchPick] %s lies on the place on %s: no hand gets under it"), *GetNameSafe(CreatureOwner), *Bone.ToString());
			return false;
		}
		OutPlace = On + OutOutward * Radial.Size();
		OutWrist = WristAt(Slot, OutPlace, OutOutward);
		const FVector Meant = OutWrist;
		if (!Reach(Slot, OutWrist, ClutchFarShareOf(Slot, OutOutward, ActorTransform)))
		{
			static const IConsoleVariable* ReachLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
			UE_CLOG(ReachLog && ReachLog->GetInt() > 1, LogAedir, Log, TEXT("[ClutchPick] %s the %s hand cannot reach %s: the wrist would be %s from the shoulders' middle in the chest's frame"), *GetNameSafe(CreatureOwner), Slot == 0 ? TEXT("left") : TEXT("right"), *Bone.ToString(),
				*ActorTransform.InverseTransformVectorNoScale(Meant - (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5).ToCompactString());
			return false;
		}
		if (Part != EAedirClutchPart::Trunk && Part != EAedirClutchPart::Thigh)
		{
			return true;
		}
		// The trunk and the thighs: only where the hand lands on the place, and without folding the elbow up tight to get
		// there (as a hand on its own side does far up the flank, its elbow thrown back and out).
		const TCHAR* ArmSide = Slot == 0 ? TEXT("_l") : TEXT("_r");
		const FVector Shoulder = Body->GetBoneLocation(FName(FString(TEXT("upperarm")) + ArmSide));
		const FVector ElbowNow = Body->GetBoneLocation(FName(FString(TEXT("lowerarm")) + ArmSide));
		const double UpperCm = FVector::Dist(Shoulder, ElbowNow);
		const double ForeCm = FVector::Dist(ElbowNow, Body->GetBoneLocation(FName(FString(TEXT("hand")) + ArmSide)));
		const double ToWrist = FVector::Dist(Shoulder, OutWrist);
		const double Inner = FMath::Acos(FMath::Clamp((UpperCm * UpperCm + ForeCm * ForeCm - ToWrist * ToWrist) / FMath::Max(2.0 * UpperCm * ForeCm, 1.0), -1.0, 1.0));
		const float Fold = 180.f - FMath::RadiansToDegrees(static_cast<float>(Inner));
		const float Moved = static_cast<float>(FVector::Dist(Meant, OutWrist)) / Scale;
		const FVector Level = FVector::VectorPlaneProject(OutOutward, Up).GetSafeNormal();
		const float Facing = static_cast<float>(FVector::DotProduct(Level, ActorTransform.GetUnitAxis(EAxis::Y))) * (Slot == 0 ? 1.f : -1.f);
		const float OffCut = static_cast<float>(FVector::Dist(OutPlace, At)) / Scale;
		const bool bStraightAcross = Facing >= 0.5f && Fold < ClutchFarElbowFoldMinDegrees;
		const bool bComfortable = Moved <= ClutchLandMaxCm && Fold <= ClutchElbowFoldMaxDegrees && Facing <= ClutchFarSideMost && OffCut <= ClutchHeldOffCutMaxCm && !bStraightAcross;
		static const IConsoleVariable* PickLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		UE_CLOG(PickLog && PickLog->GetInt() > 1, LogAedir, Log, TEXT("[ClutchPick] %s the %s hand to %s: the wrist brought in %.0f cm, the elbow folded %.0f deg, the place turned to the far side %.2f, held %.0f cm off the cut: %s"), *GetNameSafe(CreatureOwner), Slot == 0 ? TEXT("left") : TEXT("right"),
			*Bone.ToString(), Moved, Fold, Facing, OffCut, bComfortable ? TEXT("it can") : TEXT("it cannot"));
		return bComfortable;
	};
	// The hand for a place on a bone: the head by its own side, the neck, a shoulder and the middle of the trunk by the other
	// side, a side of the trunk and a thigh by their own side. When that one is busy the other one may go, except to a
	// shoulder, which the hand on its own side cannot reach.
	// A hand never holds its own arm: the shoulder, the upper arm and the armpit, the forearm and the hand are that arm's own,
	// and so is any place within ClutchOwnShoulderCm of its shoulder. Sent there it could not get onto the place, and the arm
	// fought the pose to and fro without end.
	const auto OwnLimbOf = [&](int32 Slot, FName Bone, const FVector& PointWorld)
	{
		int32 LimbSide = 0;
		const EAedirClutchPart LimbPart = AedirClutchPartOf(Bone, LimbSide);
		const int32 HandSide = Slot == 0 ? -1 : 1;
		if ((LimbPart == EAedirClutchPart::Shoulder || LimbPart == EAedirClutchPart::Arm) && LimbSide == HandSide)
		{
			return true;
		}
		const float Scale = static_cast<float>(ActorTransform.GetScale3D().X);
		return FVector::Dist(Body->GetBoneLocation(Slot == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r")), PointWorld) < ClutchOwnShoulderCm * Scale;
	};
	const auto PickHand = [&](FName Bone, const FVector& PointWorld, TFunctionRef<bool(int32)> Idle, TFunctionRef<bool(int32)> Takeable) -> int32
	{
		int32 PartSide = 0;
		const EAedirClutchPart Part = AedirClutchPartOf(Bone, PartSide);
		if (Part == EAedirClutchPart::None)
		{
			return INDEX_NONE;
		}
		const FVector BoneWorld = Body->GetBoneLocation(Bone);
		const FVector Round = ActorTransform.InverseTransformVectorNoScale(PointWorld - BoneWorld);
		// Nobody reaches round to hold the back, the back of the neck or of the head.
		if ((Part == EAedirClutchPart::Head || Part == EAedirClutchPart::Neck || Part == EAedirClutchPart::Trunk) && Round.X < -ClutchBackCm)
		{
			return INDEX_NONE;
		}
		int32 Side = PartSide != 0 ? PartSide : (Round.Y < 0.0 ? -1 : 1);
		bool bOwnSide = Part == EAedirClutchPart::Head || Part == EAedirClutchPart::Thigh;
		// Only the low trunk has sides a hand on its own side holds; high up by the shoulder the other hand comes across.
		const FString Name = Bone.ToString();
		const double ArmpitUp = FMath::Min(FVector::DotProduct(Body->GetBoneLocation(TEXT("upperarm_l")), Up), FVector::DotProduct(Body->GetBoneLocation(TEXT("upperarm_r")), Up)) - ClutchArmpitBelowCm;
		if (Part == EAedirClutchPart::Trunk && !Name.StartsWith(TEXT("spine_04")) && !Name.StartsWith(TEXT("spine_05")) && FVector::DotProduct(PointWorld, Up) < ArmpitUp)
		{
			bOwnSide = FMath::RadiansToDegrees(FMath::Atan2(FMath::Abs(Round.Y), Round.X)) > ClutchFlankDegrees;
		}
		const int32 First = bOwnSide ? (Side < 0 ? 0 : 1) : (Side < 0 ? 1 : 0);
		// A shoulder or an arm is never held by its own hand, nor a place by the hand's own shoulder.
		const auto Can = [&](int32 Slot)
		{
			FVector Place, Way, Wrist;
			return !OwnLimbOf(Slot, Bone, PointWorld) && Free(Slot) && HoldOf(Slot, Bone, PointWorld, Place, Way, Wrist);
		};
		const bool bFirstMay = Can(First);
		const bool bOtherMay = Can(1 - First);
		// A hand with nothing to do first, the right one before the other; only then one taken from a place less bad.
		if (bFirstMay && Idle(First))
		{
			return First;
		}
		if (bOtherMay && Idle(1 - First))
		{
			return 1 - First;
		}
		if (bFirstMay && Takeable(First))
		{
			return First;
		}
		return bOtherMay && Takeable(1 - First) ? 1 - First : INDEX_NONE;
	};
	const auto Always = [](int32) { return true; };
	// How far a place is from the nearer hip joint, and which leg it is on (-1 the left, 1 the right, 0 neither): the thigh, or
	// the groin above it. One hand holds a leg, however many places on it hurt.
	const auto HipCmOf = [&](const FVector& PointWorld)
	{
		return static_cast<float>(FMath::Min(FVector::Dist(PointWorld, Body->GetBoneLocation(TEXT("thigh_l"))), FVector::Dist(PointWorld, Body->GetBoneLocation(TEXT("thigh_r"))))
			/ FMath::Max(ActorTransform.GetScale3D().X, 0.01));
	};
	const auto LegOf = [&](FName Bone, const FVector& PointWorld)
	{
		int32 PartSide = 0;
		const EAedirClutchPart Part = AedirClutchPartOf(Bone, PartSide);
		if (Part == EAedirClutchPart::Thigh)
		{
			return PartSide;
		}
		const bool bGroin = Part == EAedirClutchPart::Trunk && BothHandsBones.Contains(Bone) && !TakesBothHands(Bone, HipCmOf(PointWorld), BothHandsBones, BothHandsGroinCm);
		return !bGroin ? 0 : FVector::DistSquared(PointWorld, Body->GetBoneLocation(TEXT("thigh_l"))) < FVector::DistSquared(PointWorld, Body->GetBoneLocation(TEXT("thigh_r"))) ? -1 : 1;
	};
	// A hand's flinch set, or ended (0), in the fight and the fists alike: the hand is out of them exactly while it holds.
	const auto SetFlinch = [&](int32 Slot, float Seconds)
	{
		const EAedirHand FlinchHand = Slot == 0 ? EAedirHand::Left : EAedirHand::Right;
		if (AAedirCreature* Owner = CreatureOwner.Get())
		{
			if (Owner->Combat)
			{
				Owner->Combat->Flinch(FlinchHand, Seconds);
			}
			if (UAedirFistArms* Fists = Owner->FindComponentByClass<UAedirFistArms>())
			{
				Fists->Flinch(FlinchHand, Seconds);
			}
		}
	};
	if (bDown)
	{
		HandFlinch[0].Left = HandFlinch[1].Left = 0.f;
	}
	else
	{
		// Everything new that hurts: a blow, and the wounds opened just now.
		struct FNewHurt
		{
			FName Bone;
			FVector Local;
			float Severity;
		};
		TArray<FNewHurt, TInlineAllocator<4>> NewHurts;
		// Every blow since the last frame: two landing at once on two places are two hurts. A shoulder's push sent on into
		// the trunk with it is still one blow, held at the shoulder.
		const double Seen = FlinchBlowSeen;
		if (BalanceComponent)
		{
			for (const UAedirBalanceComponent::FAedirBlowLanded& Blow : BalanceComponent->GetRecentBlows())
			{
				if (Blow.Time <= Seen)
				{
					continue;
				}
				FlinchBlowSeen = FMath::Max(FlinchBlowSeen, Blow.Time);
				static const IConsoleVariable* HitLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
				if (HitLog && HitLog->GetInt() != 0)
				{
					UE_LOG(LogAedir, Log, TEXT("[Clutch] %s takes a blow of %.0f on %s"), *GetNameSafe(CreatureOwner), Blow.Push, *Blow.Bone.ToString());
				}
				int32 PartSide = 0;
				const EAedirClutchPart Struck = AedirClutchPartOf(Blow.Bone, PartSide);
				// A blow on the trunk or a shoulder draws the muscles there tight instead of a hand to it; one on an arm, as one
				// that is blocked, does nothing. Only a cut or a break there is held.
				const double ShoulderUp = FMath::Min(FVector::DotProduct(Body->GetBoneLocation(TEXT("upperarm_l")), Up), FVector::DotProduct(Body->GetBoneLocation(TEXT("upperarm_r")), Up));
				const double BlowUp = FVector::DotProduct(Blow.World, Up) - ShoulderUp;
				const bool bTight = Blow.Push >= ClutchBlowMinPush && (Struck == EAedirClutchPart::Trunk || Struck == EAedirClutchPart::Shoulder) && Body->GetBoneIndex(Blow.Bone) != INDEX_NONE;
				// Only the trunk below the shoulders bends toward the hurt; a shoulder, or the trunk up by it, only shows on the face.
				if (bTight && (Struck != EAedirClutchPart::Trunk || BlowUp >= -TrunkFlinchShoulderBelowCm))
				{
					const float Hard = FMath::Clamp((Blow.Push - ClutchBlowMinPush) / FMath::Max(ClutchBlowFullPush - ClutchBlowMinPush, 1.f), 0.f, 1.f);
					FacePainFlash = FMath::Max(FacePainFlash, FMath::Lerp(FacePainHurtMin, 1.f, Hard));
				}
				else if (bTight)
				{
					const float Hard = FMath::Clamp((Blow.Push - ClutchBlowMinPush) / FMath::Max(ClutchBlowFullPush - ClutchBlowMinPush, 1.f), 0.f, 1.f);
					const float Degrees = FMath::Lerp(static_cast<float>(TrunkFlinchDegreesMinMax.X), static_cast<float>(TrunkFlinchDegreesMinMax.Y), Hard);
					// Where on the trunk round its middle it was struck: in front or behind it bends forward, on a side to it.
					const FVector Round = ActorTransform.InverseTransformVectorNoScale(Blow.World - Body->GetBoneLocation(TEXT("spine_03"))).GetSafeNormal2D();
					const float SideShare = FMath::Abs(static_cast<float>(Round.Y));
					const float Fresh = FMath::Max(1.f - TrunkFlinchAge / FMath::Max(TrunkFlinchInSeconds + TrunkFlinchHoldSeconds + TrunkFlinchOutSeconds, 0.01f), 0.f);
					// A new blow while still drawn in from the last one draws it in no less than it was.
					TrunkFlinchPitch = FMath::Max(Degrees * (1.f - SideShare), TrunkFlinchPitch * Fresh);
					TrunkFlinchRoll = Degrees * SideShare * FMath::Sign(static_cast<float>(Round.Y));
					TrunkFlinchAge = 0.f;
					FacePainFlash = FMath::Max(FacePainFlash, FMath::Lerp(FacePainHurtMin, 1.f, Hard));
				}
				else if (Blow.Push >= ClutchBlowMinPush && Struck != EAedirClutchPart::None && Struck != EAedirClutchPart::Arm && Body->GetBoneIndex(Blow.Bone) != INDEX_NONE)
				{
					// It shows on the face; no hand goes to it unless it opened a wound that bleeds (below).
					const float Hard = FMath::Clamp((Blow.Push - ClutchBlowMinPush) / FMath::Max(ClutchBlowFullPush - ClutchBlowMinPush, 1.f), 0.f, 1.f);
					FacePainFlash = FMath::Max(FacePainFlash, FMath::Lerp(FacePainHurtMin, 1.f, Hard));
				}
				static const IConsoleVariable* PainLeanLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.PainLeanLog"));
				if (PainLeanLog && PainLeanLog->GetInt() != 0)
				{
					const bool bLeaned = TrunkFlinchAge == 0.f;
					UE_LOG(LogAedir, Log, TEXT("[PainLean] %s struck on %s (push %.0f), %.1f cm from the shoulders' height: bend %.1f forward, %.1f to the right%s"), *GetNameSafe(CreatureOwner), *Blow.Bone.ToString(), Blow.Push,
						BlowUp, bLeaned ? TrunkFlinchPitch : 0.f, bLeaned ? TrunkFlinchRoll : 0.f, bLeaned ? TEXT("") : TEXT(" (none)"));
				}
			}
		}
		if (WoundComponent)
		{
			for (const FAedirWound& Wound : WoundComponent->ActiveWounds)
			{
				// A new grave one is taken up once it is felt.
				if (bFlinchWoundsKnown && Grave(Wound) && !Felt(Wound))
				{
					continue;
				}
				bool bAlreadySeen = false;
				FlinchWoundsSeen.Add(Wound.Id, &bAlreadySeen);
				int32 PartSide = 0;
				if (bAlreadySeen || !bFlinchWoundsKnown || !Grave(Wound) || Wound.GetSeverity() < ClutchFlinchWoundSeverity
					|| AedirClutchPartOf(Wound.Bone, PartSide) == EAedirClutchPart::None || Body->GetBoneIndex(Wound.Bone) == INDEX_NONE)
				{
					continue;
				}
				NewHurts.Add({ Wound.Bone, Wound.Offset, Wound.GetSeverity() });
				FacePainFlash = FMath::Max(FacePainFlash, FMath::Lerp(FacePainHurtMin, 1.f, FMath::Clamp(Wound.GetSeverity(), 0.f, 1.f)));
			}
			// A healed wound's number may come again for a new one.
			for (auto It = FlinchWoundsSeen.CreateIterator(); It; ++It)
			{
				if (!WoundComponent->ActiveWounds.ContainsByPredicate([Id = *It](const FAedirWound& Wound) { return Wound.Id == Id; }))
				{
					It.RemoveCurrent();
				}
			}
			bFlinchWoundsKnown = true;
		}
		// The worst first. A blow and the wound it opened are one hurt, the worse of the two.
		NewHurts.Sort([](const FNewHurt& A, const FNewHurt& B) { return A.Severity > B.Severity; });
		const float SamePlace = ClutchSamePlaceCm * static_cast<float>(ActorTransform.GetScale3D().X);
		TArray<FNewHurt, TInlineAllocator<4>> Hurts;
		for (const FNewHurt& Hurt : NewHurts)
		{
			if (!Hurts.ContainsByPredicate([&](const FNewHurt& Kept) { return Kept.Bone == Hurt.Bone && FVector::Dist(Kept.Local, Hurt.Local) < SamePlace; }))
			{
				Hurts.Add(Hurt);
			}
		}
		// An arm in use is fought or worked on with, not held: in the fight both arms, elsewhere one whose button is held down
		// or that holds something.
		const bool bArmsInUse = !bClutchArmsInFight && Combat && Combat->IsInFightStance();
		const UAedirFistArms* UsedFists = CreatureOwner->FindComponentByClass<UAedirFistArms>();
		const auto IsUsedArmPart = [&](FName Bone)
		{
			int32 PartSide = 0;
			const EAedirClutchPart Part = AedirClutchPartOf(Bone, PartSide);
			if (Part != EAedirClutchPart::Arm && Part != EAedirClutchPart::Shoulder)
			{
				return false;
			}
			const EAedirHand Hand = PartSide < 0 ? EAedirHand::Left : EAedirHand::Right;
			return bArmsInUse || (PartSide != 0 && ((UsedFists && UsedFists->IsButtonHeld(Hand)) || (Interaction && Interaction->GetHeldItem(Hand))));
		};
		for (const FNewHurt& Hurt : Hurts)
		{
			if (IsUsedArmPart(Hurt.Bone))
			{
				continue;
			}
			const float NewSeconds = FMath::Lerp(ClutchFlinchMinSeconds, ClutchFlinchMaxSeconds, Hurt.Severity);
			const FVector At = Body->GetBoneTransform(Hurt.Bone).TransformPosition(Hurt.Local);
			// A place a hand holds already stays that hand's, the longer and the worse of the two.
			int32 Slot = INDEX_NONE;
			for (int32 Hand = 0; Hand < 2; ++Hand)
			{
				if (HandFlinch[Hand].Left > 0.f && HandFlinch[Hand].Bone == Hurt.Bone && FVector::Dist(HandFlinch[Hand].Local, Hurt.Local) < SamePlace)
				{
					Slot = Hand;
				}
			}
			if (Slot != INDEX_NONE)
			{
				FAedirHandFlinch& Held = HandFlinch[Slot];
				Held.Severity = FMath::Max(Held.Severity, Hurt.Severity);
				Held.Left = FMath::Max(Held.Left, NewSeconds);
				Held.Seconds = FMath::Max(Held.Seconds, Held.Left);
				SetFlinch(Slot, Held.Left);
				continue;
			}
			// A leg one hand holds already stays that hand's: it goes over to the new place if that is the worse one.
			const int32 HurtLeg = LegOf(Hurt.Bone, At);
			int32 LegHand = INDEX_NONE;
			for (int32 Hand = 0; Hand < 2 && HurtLeg != 0; ++Hand)
			{
				if (HandFlinch[Hand].Left > 0.f && Body->GetBoneIndex(HandFlinch[Hand].Bone) != INDEX_NONE
					&& LegOf(HandFlinch[Hand].Bone, Body->GetBoneTransform(HandFlinch[Hand].Bone).TransformPosition(HandFlinch[Hand].Local)) == HurtLeg)
				{
					LegHand = Hand;
				}
			}
			if (LegHand != INDEX_NONE && Hurt.Severity < HandFlinch[LegHand].Severity)
			{
				continue;
			}
			// Otherwise a hand with nothing to hold goes there; failing one, it takes over from a place less bad, or half over.
			const auto Idle = [&](int32 Hand) { return HandFlinch[Hand].Left <= 0.f; };
			const auto Takeable = [&](int32 Hand) { return HandFlinch[Hand].Left <= 0.f || Hurt.Severity >= HandFlinch[Hand].Severity || HandFlinch[Hand].Left < NewSeconds * 0.5f; };
			Slot = LegHand != INDEX_NONE ? LegHand : PickHand(Hurt.Bone, At, Idle, Takeable);
			if (Slot == INDEX_NONE)
			{
				continue;
			}
			FAedirHandFlinch& Flinch = HandFlinch[Slot];
			Flinch.Bone = Hurt.Bone;
			Flinch.Local = Hurt.Local;
			Flinch.Severity = Hurt.Severity;
			Flinch.Left = NewSeconds;
			Flinch.Seconds = NewSeconds;
			Flinch.ElbowJump = 0.f;
			Flinch.ElbowLast.Reset();
			UE_LOG(LogAedir, Log, TEXT("[Clutch] %s flinches for %.1f s, the %s hand to %s (the %s hand %s)"), *GetNameSafe(CreatureOwner), NewSeconds, Slot == 0 ? TEXT("left") : TEXT("right"), *Hurt.Bone.ToString(),
				Slot == 0 ? TEXT("right") : TEXT("left"), HandFlinch[1 - Slot].Left > 0.f ? *FString::Printf(TEXT("holds %s"), *HandFlinch[1 - Slot].Bone.ToString()) : TEXT("free"));
			// That hand comes out of the fight while it is there; the other one goes on.
			SetFlinch(Slot, NewSeconds);
		}
		for (int32 FlinchSlot = 0; FlinchSlot < 2; ++FlinchSlot)
		{
			FAedirHandFlinch& Flinch = HandFlinch[FlinchSlot];
			if (Flinch.Left <= 0.f)
			{
				continue;
			}
			if (Body->GetBoneIndex(Flinch.Bone) == INDEX_NONE || IsUsedArmPart(Flinch.Bone))
			{
				// The place is gone (cut off), or is an arm the fight needs: the hand is back in the fight at once.
				Flinch.Left = 0.f;
				SetFlinch(FlinchSlot, 0.f);
				continue;
			}
			const float Before = Flinch.Left;
			Flinch.Left = FMath::Max(Flinch.Left - DeltaTime, 0.f);
			const FName FlinchBone = Flinch.Bone;
			const FTransform Frame = Body->GetBoneTransform(FlinchBone);
			const FVector At = Frame.TransformPosition(Flinch.Local);
			// Once, well into it: how near the hand came to the place.
			const float Into = Flinch.Seconds - 0.6f;
			if (Before > Into && Flinch.Left <= Into)
			{
				const FVector Palm = Body->GetBoneLocation(FlinchSlot == 0 ? TEXT("hand_l") : TEXT("hand_r"));
				const FVector OtherPalm = Body->GetBoneLocation(FlinchSlot == 0 ? TEXT("hand_r") : TEXT("hand_l"));
				UE_LOG(LogAedir, Log, TEXT("[Clutch] %s: the %s hand is %.0f cm from the place on %s, the other %.0f cm; the elbow jumped at most %.1f cm in a frame"), *GetNameSafe(CreatureOwner), FlinchSlot == 0 ? TEXT("left") : TEXT("right"), FVector::Dist(Palm, At), *FlinchBone.ToString(), FVector::Dist(OtherPalm, At), Flinch.ElbowJump);
			}
			FVector HoldAt, Outward, Wrist;
			if (!Free(FlinchSlot) || !HoldOf(FlinchSlot, FlinchBone, At, HoldAt, Outward, Wrist))
			{
				// Nowhere that hand gets to as the body is now: it lets go.
				continue;
			}
			Wanted[FlinchSlot] = ClutchBlowShare;
			Goal[FlinchSlot] = Wrist;
			PlaceNow[FlinchSlot] = HoldAt;
			OutNow[FlinchSlot] = Outward;
			bFlinchHand[FlinchSlot] = true;
			// Dev: the biggest jump the elbow makes from one frame to the next while the hand goes there.
			const FVector Elbow = Body->GetBoneLocation(FlinchSlot == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
			if (Flinch.ElbowLast.IsSet())
			{
				Flinch.ElbowJump = FMath::Max(Flinch.ElbowJump, static_cast<float>(FVector::Dist(Elbow, Flinch.ElbowLast.GetValue())));
			}
			Flinch.ElbowLast = Elbow;
		}

		// Out of the fight and not reaching for anything, the worst of what still hurts is held while it lasts: a stump, a
		// broken limb, or a wound still bleeding.
		const UAedirFistArms* Fists = CreatureOwner->FindComponentByClass<UAedirFistArms>();
		const bool bBusy = (Combat && Combat->IsInFightStance()) || (Interaction && Interaction->GetReachLeanDegrees() > 1.f);
		// A hand whose button is held is in use; the other one goes on holding what hurts.
		const bool bHandBusy[2] = { Fists && Fists->IsButtonHeld(EAedirHand::Left), Fists && Fists->IsButtonHeld(EAedirHand::Right) };
		// Just up and still finding its feet the hands wait to go to a wound: an arm thrown up to the head then shook the
		// whole chest, and the other arm, hanging loose, was flung out and back.
		const bool bFindingFeet = bClutchWaitsForFeet && BalanceComponent && (BalanceComponent->IsSettling() || (BalanceComponent->IsGettingUp() && !BalanceComponent->IsHoisting())) && BalanceComponent->GetHoistPressHand() < 0;
		if (WoundComponent && !bBusy && !bFindingFeet)
		{
			float Worst = 0.f;
			int32 Slot = INDEX_NONE;
			int32 WoundId = INDEX_NONE;
			bool bKeptByFlinch = false;
			FVector Point = FVector::ZeroVector;
			FVector WoundAt = FVector::ZeroVector;
			FVector Outward = FVector::ZeroVector;
			FVector Wrist = FVector::ZeroVector;
			// A wound on the skin is held where the hand can lie on it (Bone); a stump or a break from in front.
			const auto Consider = [&](float Score, int32 Hand, const FVector& At, const FVector& Out, int32 Id = INDEX_NONE, FName Bone = NAME_None)
			{
				if (Hand == INDEX_NONE || HandFlinch[Hand].Left > 0.f || Score <= Worst || bHandBusy[Hand])
				{
					return;
				}
				FVector HoldPlace = At;
				FVector HoldOut = Out;
				FVector HoldWrist = Bone.IsNone() ? WristAt(Hand, At, Out) : FVector::ZeroVector;
				if (Bone.IsNone() ? !Reach(Hand, HoldWrist, 0.f) : !HoldOf(Hand, Bone, At, HoldPlace, HoldOut, HoldWrist))
				{
					return;
				}
				Worst = Score;
				Slot = Hand;
				Point = HoldPlace;
				WoundAt = At;
				Outward = HoldOut;
				Wrist = HoldWrist;
				WoundId = Id;
			};
			for (const FAedirWound& Wound : WoundComponent->ActiveWounds)
			{
				int32 PartSide = 0;
				const float Severity = Wound.GetSeverity();
				// A small cut on a hand or a forearm is not taken in the other hand: that is how a crippled hand is held.
				const FString WoundBone = Wound.Bone.ToString();
				const bool bOnHand = WoundBone.StartsWith(TEXT("hand")) || WoundBone.StartsWith(TEXT("lowerarm")) || WoundBone.StartsWith(TEXT("thumb")) || WoundBone.StartsWith(TEXT("index"))
					|| WoundBone.StartsWith(TEXT("middle")) || WoundBone.StartsWith(TEXT("ring")) || WoundBone.StartsWith(TEXT("pinky"));
				// Nor one on an arm whose hand is in use.
				if (Severity < ClutchWoundMinSeverity || (bOnHand && Severity < ClutchCradleLeastSeverity) || AedirClutchPartOf(Wound.Bone, PartSide) == EAedirClutchPart::None || Body->GetBoneIndex(Wound.Bone) == INDEX_NONE
					|| IsUsedArmPart(Wound.Bone)
					|| !Grave(Wound) || !Felt(Wound))
				{
					continue;
				}
				const FTransform Frame = Body->GetBoneTransform(Wound.Bone);
				const FVector At = Frame.TransformPosition(Wound.Offset);
				// A hand that went to it when it was struck keeps it afterwards: the other one does not come over meanwhile.
				int32 Flinching = INDEX_NONE;
				for (int32 Hand = 0; Hand < 2; ++Hand)
				{
					if (HandFlinch[Hand].Left > 0.f && HandFlinch[Hand].Bone == Wound.Bone && FVector::Dist(HandFlinch[Hand].Local, Wound.Offset) < SamePlace)
					{
						Flinching = Hand;
					}
				}
				if (Flinching != INDEX_NONE)
				{
					if (Severity * ClutchKeepBonus > Worst)
					{
						Worst = Severity * ClutchKeepBonus;
						Slot = INDEX_NONE;
						WoundId = INDEX_NONE;
					}
					HeldWoundId = Wound.Id;
					HeldWoundSlot = Flinching;
					bKeptByFlinch = true;
					continue;
				}
				// Nor does it come to another place on a leg the first hand holds.
				const int32 WoundLeg = LegOf(Wound.Bone, At);
				bool bLegHeld = false;
				for (int32 Hand = 0; Hand < 2 && WoundLeg != 0; ++Hand)
				{
					bLegHeld |= HandFlinch[Hand].Left > 0.f && Body->GetBoneIndex(HandFlinch[Hand].Bone) != INDEX_NONE
						&& LegOf(HandFlinch[Hand].Bone, Body->GetBoneTransform(HandFlinch[Hand].Bone).TransformPosition(HandFlinch[Hand].Local)) == WoundLeg;
				}
				if (bLegHeld)
				{
					continue;
				}
				// The wound held already is held on by the same hand: in the middle of the belly or the chest the side it is on
				// changes with every sway of a step, and the hands would take turns at it, letting go and holding again.
				const bool bHeldOn = Wound.Id == HeldWoundId && HeldWoundSlot != INDEX_NONE && Free(HeldWoundSlot) && ClutchAlpha[HeldWoundSlot] > KINDA_SMALL_NUMBER;
				Consider(Severity * (bHeldOn ? ClutchKeepBonus : 1.f), bHeldOn ? HeldWoundSlot : PickHand(Wound.Bone, At, Always, Always), At, Frame.TransformVectorNoScale(Wound.Normal).GetSafeNormal(), Wound.Id, Wound.Bone);
			}
			// A lost arm is held at the stump by the other hand, a lost thigh by the hand on its side; a broken arm at the
			// middle of the upper arm by the other hand, a broken leg above the knee by the hand on its side.
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const bool bLeft = Side == 0;
				const int32 Other = Free(1 - Side) ? 1 - Side : INDEX_NONE;
				const int32 Own = Free(Side) ? Side : Other;
				const FVector Ahead = ActorTransform.GetUnitAxis(EAxis::X);
				for (const TCHAR* Stump : { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand") })
				{
					const FName Part(FString::Printf(TEXT("%s%s"), Stump, bLeft ? TEXT("_l") : TEXT("_r")));
					if (WoundComponent->IsSevered(Part) && Body->GetBoneIndex(Part) != INDEX_NONE)
					{
						FVector StumpAt, StumpWay;
						if (WoundComponent->GetStumpEnd(Part, StumpAt, StumpWay))
						{
							Consider(1.2f, Other, StumpAt, Ahead);
						}
					}
				}
				const FName Thigh = bLeft ? TEXT("thigh_l") : TEXT("thigh_r");
				const FName Calf = bLeft ? TEXT("calf_l") : TEXT("calf_r");
				if (WoundComponent->IsSevered(Calf) || WoundComponent->IsSevered(Thigh))
				{
					FVector StumpAt, StumpWay;
					if (WoundComponent->GetStumpEnd(WoundComponent->IsSevered(Thigh) ? Thigh : Calf, StumpAt, StumpWay))
					{
						Consider(1.2f, Own, StumpAt, Ahead);
					}
				}
				// A broken bone is held where it broke: the middle of the upper arm, of the forearm, or the wrist; of the thigh, of the
				// shin, or the ankle. Only one with the skin open over it: a closed break does not bleed.
				const auto OpenOn = [&](const TCHAR* const (&Parts)[3])
				{
					return WoundComponent->ActiveWounds.ContainsByPredicate([&](const FAedirWound& Wound)
					{
						const FString On = Wound.Bone.ToString();
						return On.EndsWith(bLeft ? TEXT("_l") : TEXT("_r")) && (On.StartsWith(Parts[0]) || On.StartsWith(Parts[1]) || On.StartsWith(Parts[2])) && Grave(Wound) && Felt(Wound);
					});
				};
				const int32 ArmBreak = WoundComponent->GetBreakLevel(bLeft ? EAedirLimb::LeftArm : EAedirLimb::RightArm);
				if (ArmBreak > 0 && OpenOn({ TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand") }) && !WoundComponent->HasLostArm(bLeft) && !IsUsedArmPart(bLeft ? FName(TEXT("lowerarm_l")) : FName(TEXT("lowerarm_r"))))
				{
					const FName From = ArmBreak == 3 ? FName(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r")) : ArmBreak == 2 ? FName(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r")) : FName(bLeft ? TEXT("hand_l") : TEXT("hand_r"));
					const FName To = ArmBreak == 3 ? FName(bLeft ? TEXT("lowerarm_l") : TEXT("lowerarm_r")) : ArmBreak == 2 ? FName(bLeft ? TEXT("hand_l") : TEXT("hand_r")) : FName(bLeft ? TEXT("middle_01_l") : TEXT("middle_01_r"));
					Consider(1.f, Other, FMath::Lerp(Body->GetBoneLocation(From), Body->GetBoneLocation(To), ArmBreak == 1 ? 0.3f : 0.5f), Ahead);
				}
				const int32 LegBreak = WoundComponent->GetBreakLevel(bLeft ? EAedirLimb::LeftLeg : EAedirLimb::RightLeg);
				if (LegBreak >= 2 && OpenOn({ TEXT("thigh"), TEXT("calf"), TEXT("foot") }))
				{
					Consider(1.f, Own, LegBreak == 3 ? FMath::Lerp(Body->GetBoneLocation(Thigh), Body->GetBoneLocation(Calf), 0.55f)
						: FMath::Lerp(Body->GetBoneLocation(Calf), Body->GetBoneLocation(bLeft ? TEXT("foot_l") : TEXT("foot_r")), 0.4f), Ahead);
				}
			}
			if (Slot != INDEX_NONE)
			{
				Wanted[Slot] = ClutchWoundShare;
				Goal[Slot] = Wrist;
				PlaceNow[Slot] = Point;
				OutNow[Slot] = Outward;
				// A hurt arm is brought in before the belly to meet the other hand that holds it: a hurt forearm or hand all the way,
				// one hurt at the upper arm part of the way. Hanging at its own side it is out of reach. An arm broken from the
				// forearm in hangs and cannot come.
				const int32 Hurt = 1 - Slot;
				const int32 HurtIndex = WoundId == INDEX_NONE ? INDEX_NONE : WoundComponent->ActiveWounds.IndexOfByPredicate([&](const FAedirWound& Wound) { return Wound.Id == WoundId; });
				const FString HurtBone = HurtIndex != INDEX_NONE ? WoundComponent->ActiveWounds[HurtIndex].Bone.ToString() : FString();
				const FString HurtSide = Hurt == 0 ? TEXT("_l") : TEXT("_r");
				const int32 HurtBreak = WoundComponent->GetBreakLevel(Hurt == 0 ? EAedirLimb::LeftArm : EAedirLimb::RightArm);
				const bool bBadWound = HurtIndex != INDEX_NONE && (WoundComponent->ActiveWounds[HurtIndex].GetSeverity() >= ClutchCradleLeastSeverity || HurtBreak > 0);
				const bool bHurtArm = bBadWound && HurtBone.EndsWith(HurtSide) && (HurtBone.StartsWith(TEXT("lowerarm")) || HurtBone.StartsWith(TEXT("upperarm")) || HurtBone.StartsWith(TEXT("hand")));
				const bool bHurtHandBroken = HurtIndex == INDEX_NONE && HurtBreak == 1;
				const bool bHurtComes = !(Interaction && Interaction->GetHeldItem(Hurt == 0 ? EAedirHand::Left : EAedirHand::Right)) && !WoundComponent->HasLostArm(Hurt == 0)
					&& HurtBreak < 2 && !(BalanceComponent && BalanceComponent->IsHandGoingDown(Hurt)) && !bHandBusy[Hurt];
				if ((bHurtArm || bHurtHandBroken) && bHurtComes && HandFlinch[Hurt].Left <= 0.f)
				{
					const FVector Middle = (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5;
					const FVector Cradle(ClutchCradle.X, Hurt == 0 ? -ClutchCradle.Y : ClutchCradle.Y, ClutchCradle.Z);
					Wanted[Hurt] = ClutchWoundShare * (HurtBone.StartsWith(TEXT("upperarm")) ? ClutchCradleUpperShare : 1.f);
					Goal[Hurt] = Middle + ActorTransform.TransformVectorNoScale(Cradle * ActorTransform.GetScale3D().X);
					PlaceNow[Hurt] = Goal[Hurt] + ActorTransform.GetUnitAxis(EAxis::X) * -10.0;
					OutNow[Hurt] = ActorTransform.GetUnitAxis(EAxis::X);
				}
				static const IConsoleVariable* ClutchLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
				if (ClutchLog && ClutchLog->GetInt() != 0 && World->GetTimeSeconds() >= NextClutchLogTime)
				{
					NextClutchLogTime = World->GetTimeSeconds() + 0.5;
					const FVector Palm = Body->GetBoneLocation(Slot == 0 ? TEXT("hand_l") : TEXT("hand_r"));
					const FVector Hips = Body->GetBoneLocation(TEXT("pelvis"));
					// How the hand lies: its fingers against the way they should run, and its palm against the skin's outward.
					const TCHAR* const HandSide = Slot == 0 ? TEXT("_l") : TEXT("_r");
					const FVector FingersNow = (Body->GetBoneLocation(FName(FString(TEXT("middle_01")) + HandSide)) - Palm).GetSafeNormal();
					const FVector AcrossNow = (Body->GetBoneLocation(FName(FString(TEXT("index_01")) + HandSide)) - Body->GetBoneLocation(FName(FString(TEXT("pinky_01")) + HandSide))).GetSafeNormal();
					const FVector WantLine = ClutchLineFrom(Body->GetBoneLocation(Slot == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r")), Point, Outward, Up);
					const float FingersOff = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(FingersNow, WantLine), -1.f, 1.f)));
					const float PalmFacing = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Abs(FVector::DotProduct(FVector::CrossProduct(FingersNow, AcrossNow), Outward)), 0.f, 1.f)));
					UE_LOG(LogAedir, Log, TEXT("[Clutch] %s holds a wound with the %s hand: the wrist %.0f cm from where it should be, the wound %.0f cm from the wrist (the cut itself %.0f cm, %.0f cm from the palm's middle), alpha %.2f, the fingers %.0f deg off their way, the palm %.0f deg off the skin, the fingers' up %.2f | from the hips in the capsule's frame: wound %s, goal %s, wrist %s, pose target %s, posed wrist %s, elbow %s, posed elbow %s"),
						*GetNameSafe(CreatureOwner), Slot == 0 ? TEXT("left") : TEXT("right"), FVector::Dist(Palm, Goal[Slot]), FVector::Dist(Palm, Point), FVector::Dist(Palm, WoundAt), FVector::Dist((Palm + Body->GetBoneLocation(FName(FString(TEXT("middle_01")) + HandSide))) * 0.5, WoundAt), ClutchAlpha[Slot], FingersOff, PalmFacing, FingersNow.Z,
						*ActorTransform.InverseTransformVectorNoScale(Point - Hips).ToCompactString(), *ActorTransform.InverseTransformVectorNoScale(Goal[Slot] - Hips).ToCompactString(),
						*ActorTransform.InverseTransformVectorNoScale(Palm - Hips).ToCompactString(), *ActorTransform.InverseTransformVectorNoScale(ClutchTarget[Slot] - Hips).ToCompactString(),
						*ActorTransform.InverseTransformVectorNoScale((CreatureOwner->FindComponentByClass<UAedirBodyControlComponent>() ? CreatureOwner->FindComponentByClass<UAedirBodyControlComponent>()->GetPoseLocation(Slot == 0 ? TEXT("hand_l") : TEXT("hand_r")) : Palm) - Hips).ToCompactString(),
						*ActorTransform.InverseTransformVectorNoScale(Body->GetBoneLocation(Slot == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r")) - Hips).ToCompactString(),
						*ActorTransform.InverseTransformVectorNoScale((CreatureOwner->FindComponentByClass<UAedirBodyControlComponent>() ? CreatureOwner->FindComponentByClass<UAedirBodyControlComponent>()->GetPoseLocation(Slot == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r")) : Palm) - Hips).ToCompactString());
				}
			}
			if (!bKeptByFlinch || Slot != INDEX_NONE)
			{
				HeldWoundId = Slot != INDEX_NONE ? WoundId : INDEX_NONE;
				HeldWoundSlot = Slot != INDEX_NONE && WoundId != INDEX_NONE ? Slot : INDEX_NONE;
			}
			// The hand on a wound presses it.
			if (HeldWoundSlot != INDEX_NONE && HeldWoundId != INDEX_NONE && Wanted[HeldWoundSlot] > 0.f)
			{
				PressWoundId[HeldWoundSlot] = HeldWoundId;
				PressPlace[HeldWoundSlot] = PlaceNow[HeldWoundSlot];
			}
		}
	}
	// A deep cut in the throat, or any mortal wound the balance knows of: whatever is held is let go and both hands are
	// pressed to it, fighting or not. In the groin one hand presses it, an empty one before one holding something, and the
	// other one keeps what it holds (see BothHandsBones).
	if (WoundComponent && !bDown)
	{
		const AGameStateBase* GameState = World->GetGameState();
		const double Now = GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
		const FAedirWound* Throat = nullptr;
		if (BalanceComponent && BalanceComponent->IsMortallyWounded())
		{
			const int32 MortalId = BalanceComponent->GetMortalWoundId();
			Throat = WoundComponent->ActiveWounds.FindByPredicate([MortalId](const FAedirWound& Wound) { return Wound.Id == MortalId; });
		}
		for (const FAedirWound& Wound : WoundComponent->ActiveWounds)
		{
			if (Throat && BalanceComponent && BalanceComponent->IsMortallyWounded())
			{
				break;
			}
			int32 PartSide = 0;
			const float Severity = Wound.GetSeverity();
			if (Grave(Wound) && Severity >= ThroatBothHandsSeverity && AedirClutchPartOf(Wound.Bone, PartSide) == EAedirClutchPart::Neck
				&& Body->GetBoneIndex(Wound.Bone) != INDEX_NONE && UAedirWoundComponent::ComputeBleedRate(Wound.Type, Severity, static_cast<float>(Now - Wound.StartServerTime)) > 0.f
				&& (!Throat || Severity > Throat->GetSeverity()))
			{
				Throat = &Wound;
			}
		}
		if (Throat && Felt(*Throat))
		{
			AAedirCreature* Owner = CreatureOwner.Get();
			const FTransform Frame = Body->GetBoneTransform(Throat->Bone);
			const FVector At = Frame.TransformPosition(Throat->Offset);
			const FVector Out = Frame.TransformVectorNoScale(Throat->Normal).GetSafeNormal();
			int32 PartSide = 0;
			const bool bNeck = AedirClutchPartOf(Throat->Bone, PartSide) == EAedirClutchPart::Neck;
			bMortalHold = BalanceComponent && BalanceComponent->IsMortallyWounded();
			const float HipCm = HipCmOf(At);
			const bool bBothHands = TakesBothHands(Throat->Bone, HipCm, BothHandsBones, BothHandsGroinCm);
			int32 First = INDEX_NONE;
			// The one hand on it already stays; both, and the second one would come over it.
			for (int32 Hand = 0; Hand < 2 && !bBothHands; ++Hand)
			{
				if (PressWoundId[Hand] == Throat->Id || (HandFlinch[Hand].Left > 0.f && Body->GetBoneIndex(HandFlinch[Hand].Bone) != INDEX_NONE
					&& LegOf(HandFlinch[Hand].Bone, Body->GetBoneTransform(HandFlinch[Hand].Bone).TransformPosition(HandFlinch[Hand].Local)) == LegOf(Throat->Bone, At) && LegOf(Throat->Bone, At) != 0))
				{
					First = Hand;
				}
			}
			if (First == INDEX_NONE)
			{
				const auto Empty = [&](int32 Hand) { return bBothHands || !Interaction || !Interaction->GetHeldItem(Hand == 0 ? EAedirHand::Left : EAedirHand::Right); };
				First = PickHand(Throat->Bone, At, Empty, Always);
			}
			if (ThroatDroppedFor != Throat->Id && Owner && Owner->HasAuthority() && Owner->Interaction && (bBothHands || First != INDEX_NONE))
			{
				ThroatDroppedFor = Throat->Id;
				UE_LOG(LogAedir, Log, TEXT("[Clutch] %s is cut deep (%.2f on %s, %.0f cm from the hip joint): it presses %s to it and lets go of what that holds"), *GetNameSafe(Owner), Throat->GetSeverity(), *Throat->Bone.ToString(), HipCm,
					bBothHands ? TEXT("both hands") : First == 0 ? TEXT("the left hand alone") : TEXT("the right hand alone"));
				for (int32 Hand = 1; Hand >= 0; --Hand)
				{
					if (bBothHands || Hand == First)
					{
						Owner->Interaction->DropHeld(Hand == 0 ? EAedirHand::Left : EAedirHand::Right);
					}
				}
			}
			const float Scale = static_cast<float>(ActorTransform.GetScale3D().X);
			FVector FirstWrist = FVector::ZeroVector;
			FVector FirstPlace = FVector::ZeroVector;
			bool bFirstOn = false;
			for (int32 Order = 0; Order < (bBothHands ? 2 : 1) && First != INDEX_NONE; ++Order)
			{
				const int32 Hand = Order == 0 ? First : 1 - First;
				const FVector Side = ActorTransform.TransformVectorNoScale(FVector(0.f, Hand == 0 ? -1.f : 1.f, 0.f));
				const FVector Place = Order == 0 ? At : bNeck ? At + (Out + Side * 0.5f).GetSafeNormal() * (ThroatSecondHandCm * Scale)
					: At + FVector::VectorPlaneProject(Side, Out).GetSafeNormal() * (MortalSecondHandCm * Scale);
				FVector HoldAt, Outward, Wrist;
				if (!Free(Hand) || OwnLimbOf(Hand, Throat->Bone, At))
				{
					continue;
				}
				if (!HoldOf(Hand, Throat->Bone, Place, HoldAt, Outward, Wrist))
				{
					// The second hand that cannot lie beside the first lies over it.
					if (Order == 0 || !bFirstOn)
					{
						continue;
					}
					Outward = Out;
					HoldAt = FirstPlace + Out * (MortalHandStackCm * Scale);
					Wrist = FirstWrist + Out * (MortalHandStackCm * Scale);
					if (!Reach(Hand, Wrist, ClutchFarShareOf(Hand, Out, ActorTransform)))
					{
						continue;
					}
				}
				if (Order == 0)
				{
					FirstWrist = Wrist;
					FirstPlace = HoldAt;
					bFirstOn = true;
				}
				Wanted[Hand] = 1.f;
				Goal[Hand] = Wrist;
				PlaceNow[Hand] = HoldAt;
				OutNow[Hand] = Outward;
				bFlinchHand[Hand] = true;
				bMortalHand[Hand] = true;
				PressWoundId[Hand] = Throat->Id;
				PressPlace[Hand] = HoldAt;
				// The hand is out of the fight while it presses there.
				SetFlinch(Hand, 0.25f);
			}
			static const IConsoleVariable* ThroatLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
			if (ThroatLog && ThroatLog->GetInt() != 0 && World->GetTimeSeconds() >= NextClutchLogTime)
			{
				NextClutchLogTime = World->GetTimeSeconds() + 0.5;
				UE_LOG(LogAedir, Log, TEXT("[Clutch] %s presses the wound with its hands: the left hand %.0f cm from the wound (alpha %.2f), the right %.0f cm (alpha %.2f); holding %s and %s"), *GetNameSafe(CreatureOwner),
					FVector::Dist(Body->GetBoneLocation(TEXT("hand_l")), At), ClutchAlpha[0], FVector::Dist(Body->GetBoneLocation(TEXT("hand_r")), At), ClutchAlpha[1],
					Interaction && Interaction->GetHeldItem(EAedirHand::Left) ? *GetNameSafe(Interaction->GetHeldItem(EAedirHand::Left)) : TEXT("nothing"),
					Interaction && Interaction->GetHeldItem(EAedirHand::Right) ? *GetNameSafe(Interaction->GetHeldItem(EAedirHand::Right)) : TEXT("nothing"));
			}
		}
	}
	// A hand cut off at the wrist: the stump is drawn in and kept close before the body, between the belly and the chest, on
	// its own side, as one guards a wound that cannot be held out in front.
	if (!bDown && !bLying && Body && WoundComponent && Body->GetBoneIndex(TEXT("spine_03")) != INDEX_NONE && Body->GetBoneIndex(TEXT("spine_05")) != INDEX_NONE)
	{
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const TCHAR* const Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
			const bool bHandOnly = WoundComponent->IsSevered(FName(FString(TEXT("hand")) + Suffix)) && !WoundComponent->IsSevered(FName(FString(TEXT("lowerarm")) + Suffix))
				&& !WoundComponent->IsSevered(FName(FString(TEXT("upperarm")) + Suffix));
			if (!bHandOnly || Wanted[Side] > 0.f || (BalanceComponent && BalanceComponent->IsHandGoingDown(Side))
				|| WoundComponent->GetBreakLevel(Side == 0 ? EAedirLimb::LeftArm : EAedirLimb::RightArm) >= 2)
			{
				continue;
			}
			const float Scale = static_cast<float>(ActorTransform.GetScale3D().X);
			const FVector Between = FMath::Lerp(Body->GetBoneLocation(TEXT("spine_03")), Body->GetBoneLocation(TEXT("spine_05")), SeveredWristHoldUpShare);
			// Before the chest as it is bent now: bent over, its front looks down. As it stands it leans a little of its own, which
			// does not count.
			const FVector Trunk = (Body->GetBoneLocation(TEXT("spine_05")) - Body->GetBoneLocation(TEXT("spine_03"))).GetSafeNormal();
			const float BentDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Trunk, Up)), -1.f, 1.f)));
			const FQuat Bent = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(Up, Trunk), FMath::SmoothStep(15.f, 40.f, BentDegrees));
			const FVector Ahead = Bent.RotateVector(ActorTransform.GetUnitAxis(EAxis::X));
			const FVector Out = Bent.RotateVector(ActorTransform.GetUnitAxis(EAxis::Y)) * (Side == 0 ? -1.f : 1.f);
			const FVector Held = Between + (Ahead * SeveredWristHold.X + Out * SeveredWristHold.Y + Bent.RotateVector(FVector::UpVector) * SeveredWristHold.Z) * Scale;
			Wanted[Side] = ClutchWoundShare;
			Goal[Side] = Held;
			PlaceNow[Side] = Held;
			OutNow[Side] = Ahead;
		}
	}
	// A hand holding the other arm's forearm or hand has that arm brought to it: the hurt arm is drawn in across the belly,
	// its hand before the belly on its own side, so the two meet in front of the body instead of the holding hand reaching
	// after an arm still held out in its guard.
	if (!bDown && Body)
	{
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			const FString Bone = HandFlinch[Slot].Bone.ToString();
			const bool bArm = Bone.StartsWith(TEXT("hand")) || Bone.StartsWith(TEXT("lowerarm")) || Bone.StartsWith(TEXT("thumb")) || Bone.StartsWith(TEXT("index"))
				|| Bone.StartsWith(TEXT("middle")) || Bone.StartsWith(TEXT("ring")) || Bone.StartsWith(TEXT("pinky"));
			const int32 Held = 1 - Slot;
			if (Wanted[Slot] <= 0.f || !bArm || !Bone.EndsWith(Slot == 0 ? TEXT("_r") : TEXT("_l")) || !Free(Held) || Body->GetBoneIndex(TEXT("spine_03")) == INDEX_NONE)
			{
				continue;
			}
			const float Scale = static_cast<float>(ActorTransform.GetScale3D().X);
			const FVector Belly = Body->GetBoneLocation(TEXT("spine_03"));
			const FVector Ahead = ActorTransform.GetUnitAxis(EAxis::X);
			const FVector Side = ActorTransform.GetUnitAxis(EAxis::Y) * (Held == 0 ? -1.f : 1.f);
			const FVector Cradle = Belly + (Ahead * OwnArmCradle.X + Side * OwnArmCradle.Y + FVector::UpVector * OwnArmCradle.Z) * Scale;
			Wanted[Held] = FMath::Max(Wanted[Held], Wanted[Slot]);
			Goal[Held] = Cradle;
			PlaceNow[Held] = Cradle;
			OutNow[Held] = Ahead;
			bFlinchHand[Held] = true;
			SetFlinch(Held, 0.25f);
		}
	}
	UpdateGesture(DeltaTime, ActorTransform, bLying, Interaction);
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		if (bDown)
		{
			bGestureHand[Slot] = false;
		}
		// A hand held up in surrender stays there, hurt or not; a pointing one goes to where it hurts.
		bGestureHand[Slot] = bGestureHand[Slot] && (!bGestureFollows[Slot] || !bFlinchHand[Slot]) && !bMortalHand[Slot];
		if (bGestureHand[Slot])
		{
			Wanted[Slot] = GestureWanted[Slot];
			Goal[Slot] = GestureGoal[Slot];
			PlaceNow[Slot] = GestureGoal[Slot];
			OutNow[Slot] = -GesturePalm[Slot];
			bFlinchHand[Slot] = true;
			if (bGestureFollows[Slot] && ClutchAlpha[Slot] > KINDA_SMALL_NUMBER && !ClutchOutwardIn[Slot].IsNearlyZero())
			{
				// It follows where it points at once, not at the pace of a hand going over from one place to another.
				const float Speed = CreatureOwner->Gesture->PointFollowSpeed;
				ClutchTargetIn[Slot] = AedirDtInterpV(ClutchTargetIn[Slot], ActorTransform.InverseTransformPositionNoScale(Goal[Slot]), DeltaTime, Speed);
				ClutchOutwardIn[Slot] = AedirDtInterpV(ClutchOutwardIn[Slot], ActorTransform.InverseTransformVectorNoScale(OutNow[Slot]), DeltaTime, Speed).GetSafeNormal();
			}
		}
		GestureHold[Slot] = bGestureHand[Slot] ? FMath::Max(ClutchAlpha[Slot], GestureHold[Slot] - DeltaTime * ClutchOutSpeed) : FMath::Max(GestureHold[Slot] - DeltaTime * ClutchOutSpeed, 0.f);
	}
	// The two hands never hold places across from each other at once, the left on the right side and the right on the left:
	// the arms would cross and fight each other. The one holding on less, or later come, lets go.
	if (Body && Wanted[0] > 0.f && Wanted[1] > 0.f && !bGestureHand[0] && !bGestureHand[1])
	{
		const FVector ShoulderL = Body->GetBoneLocation(TEXT("upperarm_l"));
		const FVector ShoulderR = Body->GetBoneLocation(TEXT("upperarm_r"));
		const FVector Across = (ShoulderR - ShoulderL).GetSafeNormal();
		const FVector Middle = (ShoulderL + ShoulderR) * 0.5;
		const float Margin = ClutchCrossMarginCm * static_cast<float>(ActorTransform.GetScale3D().X);
		const float LeftOver = static_cast<float>(FVector::DotProduct(PlaceNow[0] - Middle, Across));
		const float RightOver = static_cast<float>(-FVector::DotProduct(PlaceNow[1] - Middle, Across));
		if (LeftOver > Margin && RightOver > Margin)
		{
			const int32 Drop = Wanted[0] != Wanted[1] ? (Wanted[0] < Wanted[1] ? 0 : 1) : (ClutchAlpha[0] < ClutchAlpha[1] ? 0 : 1);
			Wanted[Drop] = 0.f;
			UE_CLOG(GFrameCounter % 30 == 0, LogAedir, Log, TEXT("[Clutch] %s: the hands would cross (the left %.0f cm over to the right, the right %.0f cm over to the left); the %s lets go"),
				*GetNameSafe(CreatureOwner), LeftOver, RightOver, Drop == 0 ? TEXT("left") : TEXT("right"));
		}
	}
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		// All of the hold goes with the chest: kept in the world, a hand letting go as the body walked on or turned was left
		// reaching after a place behind it, and the arm was drawn round to the back.
		if (Wanted[Slot] > 0.f)
		{
			// Moving, the place is followed slowly, so the hand rests over a swinging limb rather than swinging with it.
			const float Moving = CreatureOwner ? FMath::Clamp(static_cast<float>(CreatureOwner->GetVelocity().Size2D()) / FMath::Max(ClutchMovingFullSpeedCm, 1.f), 0.f, 1.f) : 0.f;
			const FVector RawGoalIn = ActorTransform.InverseTransformPositionNoScale(Goal[Slot]);
			ClutchGoalEasedIn[Slot] = ClutchAlpha[Slot] <= KINDA_SMALL_NUMBER ? RawGoalIn : AedirDtInterpV(ClutchGoalEasedIn[Slot], RawGoalIn, DeltaTime, FMath::Lerp(ClutchStillFollowHz, ClutchMovingFollowHz, Moving));
			const FVector GoalIn = ClutchGoalEasedIn[Slot];
			const FVector PlaceIn = ActorTransform.InverseTransformPositionNoScale(PlaceNow[Slot]);
			const FVector OutIn = ActorTransform.InverseTransformVectorNoScale(OutNow[Slot]).GetSafeNormal();
			if (ClutchAlpha[Slot] <= KINDA_SMALL_NUMBER || ClutchOutwardIn[Slot].IsNearlyZero())
			{
				ClutchTargetIn[Slot] = GoalIn;
				ClutchPlaceIn[Slot] = PlaceIn;
				ClutchOutwardIn[Slot] = OutIn;
			}
			else
			{
				ClutchTargetIn[Slot] = FMath::VInterpConstantTo(ClutchTargetIn[Slot], GoalIn, DeltaTime, ClutchMoveSpeedCm);
				ClutchPlaceIn[Slot] = FMath::VInterpConstantTo(ClutchPlaceIn[Slot], PlaceIn, DeltaTime, ClutchMoveSpeedCm);
				ClutchOutwardIn[Slot] = FMath::VInterpNormalRotationTo(ClutchOutwardIn[Slot], OutIn, DeltaTime, ClutchTurnSpeed);
			}
			// Going over from one place to another it comes off the body a little on the way, in front of it.
			const float ToGo = static_cast<float>(FVector::Dist(ClutchTargetIn[Slot], GoalIn));
			ClutchTarget[Slot] = ActorTransform.TransformPositionNoScale(ClutchTargetIn[Slot] + FVector(FMath::Min(ToGo * 0.5f, ClutchArcCm * static_cast<float>(ActorTransform.GetScale3D().X)), 0.f, 0.f));
		}
		else
		{
			ClutchTarget[Slot] = ActorTransform.TransformPositionNoScale(ClutchTargetIn[Slot]);
		}
		// Lying, an arm jammed under the body or against the ground on its way there folds off its elbow: it is let go of then.
		ClutchJamRest[Slot] = FMath::Max(ClutchJamRest[Slot] - DeltaTime, 0.f);
		// Standing, one forced far off the place it holds, or round behind the chest, lets go too and takes hold afresh.
		bool bForcedOff = false;
		if (Body && !bLying && !bGestureHand[Slot] && Wanted[Slot] > 0.f && ClutchAlpha[Slot] >= Wanted[Slot] - KINDA_SMALL_NUMBER)
		{
			const FVector HandAt = Body->GetBoneLocation(Slot == 0 ? TEXT("hand_l") : TEXT("hand_r"));
			const FVector Middle = (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5;
			bForcedOff = FVector::Dist(HandAt, ClutchTarget[Slot]) > ClutchForcedOffCm * ActorTransform.GetScale3D().X || ActorTransform.InverseTransformVectorNoScale(HandAt - Middle).X < -ClutchBehindCm;
		}
		const bool bJammed = bForcedOff || (bLying && !bGestureHand[Slot] && ClutchAlpha[Slot] > 0.5f && IsElbowOffHinge(Slot));
		ClutchJamSeconds[Slot] = bJammed ? ClutchJamSeconds[Slot] + DeltaTime : 0.f;
		if (ClutchJamSeconds[Slot] > ClutchJamLetGoSeconds)
		{
			ClutchJamSeconds[Slot] = 0.f;
			ClutchJamRest[Slot] = ClutchJamRestSeconds;
			UE_LOG(LogAedir, Log, TEXT("[Clutch] %s lets its %s hand go, jammed on the way"), *GetNameSafe(CreatureOwner), Slot == 0 ? TEXT("left") : TEXT("right"));
		}
		if (ClutchJamRest[Slot] > 0.f && !bGestureHand[Slot])
		{
			Wanted[Slot] = 0.f;
		}
		ClutchPlace[Slot] = ActorTransform.TransformPositionNoScale(ClutchPlaceIn[Slot]);
		ClutchOutward[Slot] = ActorTransform.TransformVectorNoScale(ClutchOutwardIn[Slot]);
		if (bGestureHand[Slot])
		{
			// The gesture says how far up the hand is; one already up from a hurt place does not go down first.
			ClutchAlpha[Slot] = FMath::FInterpConstantTo(ClutchAlpha[Slot], FMath::Max(Wanted[Slot], bGestureFollows[Slot] || !CreatureOwner->Gesture->IsSurrendering() ? 0.f : FMath::Min(ClutchAlpha[Slot], 1.f)), DeltaTime, ClutchOutSpeed * 2.f);
		}
		else
		{
			const float ClutchWas = ClutchAlpha[Slot];
			ClutchAlpha[Slot] = FMath::FInterpConstantTo(ClutchAlpha[Slot], Wanted[Slot], DeltaTime, Wanted[Slot] <= ClutchAlpha[Slot] ? ClutchOutSpeed
				: bFlinchHand[Slot] && !bLying ? ClutchInSpeed : ClutchWoundInSpeed);
			// Getting up, a hand on a wound comes off it as slowly as the balance has it leave, not at once.
			if (BalanceComponent && BalanceComponent->IsHoisting())
			{
				ClutchAlpha[Slot] = FMath::Max(ClutchAlpha[Slot], FMath::Min(ClutchWas, BalanceComponent->GetHoistHandStay(Slot)));
			}
		}
		// Still over the rest while it lets go, so the arm does not snap back to the guard.
		bClutchFlinch[Slot] = bFlinchHand[Slot] || (bClutchFlinch[Slot] && Wanted[Slot] <= 0.f && ClutchAlpha[Slot] > KINDA_SMALL_NUMBER);
		// The hand lies flat on the place: the palm onto it, the fingers on along the way the arm comes, over the skin.
		const FVector Shoulder = Body ? Body->GetBoneLocation(Slot == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r")) : FVector::ZeroVector;
		const FVector Out = ClutchOutward[Slot].GetSafeNormal();
		const FVector Along = ClutchLineFrom(Shoulder, ClutchPlace[Slot], Out, Up);
		GaitState.ClutchHandAlpha[Slot] = Out.IsNearlyZero() || Along.IsNearlyZero() ? 0.f : ClutchAlpha[Slot] * ClutchHandLieShare;
		GaitState.ClutchPalmWorld[Slot] = -Out;
		GaitState.ClutchFingersWorld[Slot] = Along;
		if (bGestureHand[Slot])
		{
			GaitState.ClutchHandAlpha[Slot] = ClutchAlpha[Slot];
			GaitState.ClutchPalmWorld[Slot] = -Out;
			GaitState.ClutchFingersWorld[Slot] = GestureFingers[Slot];
		}
		// Reaching across, the shoulder blade drawn forward and the chest turned its shoulder forward; not lying, nor in a gesture.
		const float FarWanted = bLying || bGestureHand[Slot] || bDown ? 0.f : ClutchFarShareOf(Slot, Out, ActorTransform) * FMath::Clamp(ClutchAlpha[Slot], 0.f, 1.f);
		ClutchFarShare[Slot] = FMath::FInterpConstantTo(ClutchFarShare[Slot], FarWanted, DeltaTime, ClutchFarReachSpeed);
		GaitState.ClavicleForwardDegrees[Slot] = ClutchShoulderForwardDegrees * ClutchFarShare[Slot];
		GaitState.ClutchWristSideShare = ClutchWristSideShare;
		GaitState.ClutchWristBendDegrees = ClutchWristBendDegrees;
		GaitState.ClutchWristTwistDegrees = ClutchWristTwistDegrees;
		GaitState.ClutchWristTwistSpeed = ClutchWristTwistSpeed;
		GaitState.ElbowPoleTurnSpeed = ElbowPoleTurnSpeed;
	}
	// The left hand across turns the chest's left shoulder forward (a positive turn), the right one its right shoulder.
	ClutchTrunkTurnNow = ClutchTrunkTurnDegrees * (ClutchFarShare[0] - ClutchFarShare[1]);
	if (CreatureOwner)
	{
		const bool bHolding = (ClutchAlpha[0] > ClutchArmPassAlpha && !bGestureHand[0]) || (ClutchAlpha[1] > ClutchArmPassAlpha && !bGestureHand[1]);
		CreatureOwner->SetArmsPassEachOther(bHolding);
	}
	WatchClutch(DeltaTime, ActorTransform);
}

void UAedirGaitComponent::UpdateGesture(float DeltaTime, const FTransform& ChestNow, bool bLying, const UAedirInteractionComponent* Interaction)
{
	const UAedirGestureComponent* Gesture = CreatureOwner ? CreatureOwner->Gesture.Get() : nullptr;
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		bGestureHand[Slot] = false;
		bGestureFollows[Slot] = false;
		GestureWanted[Slot] = 0.f;
		GestureElbowShare[Slot] = 0.f;
	}
	float Sad = 0.f;
	if (!Gesture || !Body)
	{
		return;
	}
	const UAedirWoundComponent* Sores = CreatureOwner->Wounds;
	const auto Usable = [&](int32 Slot)
	{
		return !(Sores && Sores->HasUselessArm(Slot == 0)) && !(BalanceComponent && BalanceComponent->IsHandOnGround(Slot));
	};
	const float Scale = static_cast<float>(ChestNow.GetScale3D().X);
	// Standing the hands are before the body as it faces, whatever way the chest bends; lying they go with the chest.
	FAedirGetUpStage RiseStage;
	float RiseProgress = 0.f;
	const bool bRisingNow = BalanceComponent && (BalanceComponent->GetHoistStage(RiseStage, RiseProgress) || BalanceComponent->IsSettling());
	GestureRising = FMath::FInterpConstantTo(GestureRising, bRisingNow ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(bRisingNow ? 0.3f : Gesture->SurrenderRisenSeconds, 0.05f));
	// On the way up and just up they go with the chest, bent over as it is, and are held the lower the less upright it is.
	const FQuat Yawed = FRotator(0.f, CreatureOwner->GetActorRotation().Yaw, 0.f).Quaternion();
	const FQuat Facing = bLying ? ChestNow.GetRotation() : FQuat::Slerp(Yawed, ChestNow.GetRotation(), FMath::SmoothStep(0.f, 1.f, GestureRising)).GetNormalized();
	const FVector Ahead = Facing.GetAxisX();
	const FVector Right = Facing.GetAxisY();
	const FVector Up = Facing.GetAxisZ();
	const FVector Shoulders[2] = { Body->GetBoneLocation(TEXT("upperarm_l")), Body->GetBoneLocation(TEXT("upperarm_r")) };
	const float Share = Gesture->GetSurrenderShare();
	// Being hauled up the hands are needed on the ground.
	FAedirGetUpStage Stage;
	float Progress = 0.f;
	const bool bHauled = BalanceComponent && BalanceComponent->GetHoistStage(Stage, Progress);
	if (Share > 0.f)
	{
		Sad = Share;
		const FVector Middle = (Shoulders[0] + Shoulders[1]) * 0.5;
		// With the chest down the hands lie beside the head, not under it.
		const float ChestDown = bLying ? FMath::SmoothStep(0.2f, 0.7f, static_cast<float>(-Ahead.Z)) : 0.f;
		const float Upright = FMath::SmoothStep(Gesture->SurrenderRisingUprightMin, Gesture->SurrenderRisingUprightMax, static_cast<float>(ChestNow.GetUnitAxis(EAxis::Z).Z));
		const FVector HandCm = FMath::Lerp(Gesture->SurrenderHandCm, FMath::Lerp(Gesture->SurrenderRisingHandCm, Gesture->SurrenderHandCm, Upright), FMath::SmoothStep(0.f, 1.f, GestureRising));
		const float AheadCm = FMath::Lerp(static_cast<float>(HandCm.X), Gesture->SurrenderFaceDownAheadCm, ChestDown * (1.f - GestureRising));
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			if (!Usable(Slot))
			{
				continue;
			}
			const float Out = Slot == 0 ? -1.f : 1.f;
			bGestureHand[Slot] = true;
			GestureWanted[Slot] = FMath::SmoothStep(0.f, 1.f, Share);
			GestureGoal[Slot] = Middle + (Ahead * AheadCm + Right * (Out * HandCm.Y) + Up * HandCm.Z) * Scale;
			GesturePalm[Slot] = Ahead;
			GestureFingers[Slot] = (Up + Right * (Out * 0.12f) + Ahead * 0.1f).GetSafeNormal();
			GestureElbow[Slot] = FVector(Gesture->SurrenderElbow.X, Out * Gesture->SurrenderElbow.Y, Gesture->SurrenderElbow.Z).GetSafeNormal();
			GestureElbowShare[Slot] = GestureWanted[Slot];
		}
		PointSlot = INDEX_NONE;
	}
	else if (Gesture->IsPointing() && !bHauled)
	{
		const FVector Place = Gesture->GetPointedPlace();
		const auto Free = [&](int32 Slot)
		{
			return Usable(Slot) && !(Interaction && (Interaction->GetHeldItem(Slot == 0 ? EAedirHand::Left : EAedirHand::Right) || Interaction->IsHoldingBody(Slot == 0 ? EAedirHand::Left : EAedirHand::Right)));
		};
		// How far out to its own side a hand would have to point.
		const auto OutOf = [&](int32 Slot)
		{
			const FVector In = Facing.UnrotateVector(Place - Shoulders[Slot]);
			return FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(In.Y), static_cast<float>(In.X))) * (Slot == 0 ? -1.f : 1.f);
		};
		if (PointSlot == INDEX_NONE || !Free(PointSlot))
		{
			PointSlot = Free(1) ? 1 : Free(0) ? 0 : INDEX_NONE;
		}
		// Too far across the body for this hand, the other one does it.
		if (PointSlot != INDEX_NONE && Free(1 - PointSlot) && OutOf(PointSlot) < -Gesture->PointAcrossDegrees)
		{
			PointSlot = 1 - PointSlot;
		}
		if (PointSlot != INDEX_NONE)
		{
			const TCHAR* Suffix = PointSlot == 0 ? TEXT("_l") : TEXT("_r");
			const float Side = PointSlot == 0 ? -1.f : 1.f;
			const FVector In = Facing.UnrotateVector(Place - Shoulders[PointSlot]).GetSafeNormal();
			const float Yaw = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(In.Y), static_cast<float>(In.X))) * Side, -Gesture->PointAcrossDegrees, Gesture->PointOutDegrees) * Side;
			const float Pitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(In.Z), -1.f, 1.f))), -Gesture->PointPitchDegrees, Gesture->PointPitchDegrees);
			const FVector Way = Facing.RotateVector(FRotator(Pitch, Yaw, 0.f).Vector());
			const FVector Elbow = Body->GetBoneLocation(FName(FString(TEXT("lowerarm")) + Suffix));
			const float Arm = static_cast<float>(FVector::Dist(Shoulders[PointSlot], Elbow) + FVector::Dist(Elbow, Body->GetBoneLocation(FName(FString(TEXT("hand")) + Suffix))));
			const FVector Across = FVector::CrossProduct(Up, Way).GetSafeNormal();
			bGestureHand[PointSlot] = true;
			bGestureFollows[PointSlot] = true;
			GestureWanted[PointSlot] = 1.f;
			GestureGoal[PointSlot] = Shoulders[PointSlot] + Way * (Arm * Gesture->PointReachShare);
			GestureFingers[PointSlot] = Way;
			// The palm down and turned a little in.
			GesturePalm[PointSlot] = (FVector::CrossProduct(Across, Way).GetSafeNormal() - Across * (Side * 0.5f)).GetSafeNormal();
			GestureElbow[PointSlot] = FVector(0.f, Side * 0.5f, -0.85f).GetSafeNormal();
			GestureElbowShare[PointSlot] = 1.f;
		}
	}
	else
	{
		PointSlot = INDEX_NONE;
	}
	// Looked up until found, then kept: the console variable lives as long as the program once it is made.
	static IConsoleVariable* Watch = nullptr;
	if (!Watch)
	{
		Watch = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.ClutchWatch"));
	}
	if (Share > 0.f && Watch && Watch->GetInt() >= 1 && GFrameCounter % 20 == 0)
	{
		const FVector Middle = (Shoulders[0] + Shoulders[1]) * 0.5;
		const FVector ChestUp = ChestNow.GetUnitAxis(EAxis::Z);
		const auto Above = [&](const TCHAR* Bone) { return FVector::DotProduct(Body->GetBoneLocation(FName(Bone)) - Middle, ChestUp); };
		UE_LOG(LogAedir, Log, TEXT("[Gesture] %s holds up its hands, share %.2f: alphas %.2f %.2f, wanted %.2f %.2f, hauled up %d, lying %d, usable %d %d, getting up %d, settling %d, rising %.2f; the hands %.0f and %.0f cm over the shoulders along the chest, the head %.0f, the chest up %.2f"), *CreatureOwner->GetName(), Share, ClutchAlpha[0], ClutchAlpha[1], GestureWanted[0], GestureWanted[1], bHauled ? 1 : 0, bLying ? 1 : 0, Usable(0) ? 1 : 0, Usable(1) ? 1 : 0,
			BalanceComponent && BalanceComponent->IsGettingUp() ? 1 : 0, BalanceComponent && BalanceComponent->IsSettling() ? 1 : 0, GestureRising, Above(TEXT("hand_l")), Above(TEXT("hand_r")), Above(TEXT("head")), ChestUp.Z);
	}
	if (PointSlot != INDEX_NONE && Watch && Watch->GetInt() >= 1 && GFrameCounter % 20 == 0)
	{
		const TCHAR* Suffix = PointSlot == 0 ? TEXT("_l") : TEXT("_r");
		const FVector Knuckle = Body->GetBoneLocation(FName(FString(TEXT("index_01")) + Suffix));
		const FVector Finger = (Body->GetBoneLocation(FName(FString(TEXT("index_03")) + Suffix)) - Knuckle).GetSafeNormal();
		const FVector Way = (Gesture->GetPointedPlace() - Knuckle).GetSafeNormal();
		const FVector In = Facing.UnrotateVector(Way);
		const auto OffBy = [&Way](const FVector& Line) { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Line.GetSafeNormal(), Way), -1.0, 1.0))); };
		UAedirProceduralAnimInstance* Posed = Cast<UAedirProceduralAnimInstance>(Body->GetAnimInstance());
		UE_LOG(LogAedir, Log, TEXT("[Gesture] %s points with the %s hand, alpha %.2f: the finger is %.0f deg off (the palm %.0f, the forearm %.0f, the pose's forearm %.0f and hand %.0f); the place is %.0f deg to the right of the body and %.0f up, aim yaw %.0f body %.0f"), *CreatureOwner->GetName(), PointSlot == 0 ? TEXT("left") : TEXT("right"), ClutchAlpha[PointSlot],
			OffBy(Finger), OffBy(Body->GetBoneLocation(FName(FString(TEXT("middle_01")) + Suffix)) - Body->GetBoneLocation(FName(FString(TEXT("hand")) + Suffix))), OffBy(Body->GetBoneLocation(FName(FString(TEXT("hand")) + Suffix)) - Body->GetBoneLocation(FName(FString(TEXT("lowerarm")) + Suffix))),
			Posed ? OffBy(Posed->GetPoseArmWorld(PointSlot, 2).GetLocation() - Posed->GetPoseArmWorld(PointSlot, 1).GetLocation()) : 0.0,
			Posed ? FMath::RadiansToDegrees(Posed->GetPoseArmWorld(PointSlot, 2).GetRotation().AngularDistance(Body->GetBoneQuaternion(FName(FString(TEXT("hand")) + Suffix)))) : 0.0,
			FMath::RadiansToDegrees(FMath::Atan2(In.Y, In.X)), FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(In.Z, -1.0, 1.0))), CreatureOwner->GetBaseAimRotation().Yaw, CreatureOwner->GetActorRotation().Yaw);
	}
	GestureSad = AedirDtInterp(GestureSad, Sad, DeltaTime, 8.f);
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		GesturePoint[Slot] = FMath::FInterpConstantTo(GesturePoint[Slot], bGestureFollows[Slot] ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(Gesture->PointRaiseSeconds, 0.05f));
	}
}

void UAedirGaitComponent::ApplyGestureToState()
{
	GaitState.FaceSad = GestureSad;
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		float& Fist = Slot == 0 ? GaitState.FistAlphaLeft : GaitState.FistAlphaRight;
		// Held up the hand is open; pointing all but the first finger are closed.
		Fist = FMath::Lerp(Fist, 0.f, FMath::Clamp(GestureHold[Slot], 0.f, 1.f));
		Fist = FMath::Max(Fist, GesturePoint[Slot]);
		GaitState.PointAlpha[Slot] = GesturePoint[Slot];
		const float Share = FMath::Clamp(GestureElbowShare[Slot] * ClutchAlpha[Slot], 0.f, 1.f);
		if (bGestureHand[Slot] && Share > 0.f)
		{
			FVector& Hint = Slot == 0 ? GaitState.LeftElbowHint : GaitState.RightElbowHint;
			float& HintAlpha = Slot == 0 ? GaitState.LeftElbowHintAlpha : GaitState.RightElbowHintAlpha;
			Hint = HintAlpha > KINDA_SMALL_NUMBER ? FMath::Lerp(Hint.GetSafeNormal(), GestureElbow[Slot], Share).GetSafeNormal() : GestureElbow[Slot];
			HintAlpha = FMath::Max(HintAlpha, Share);
		}
	}
}

bool UAedirGaitComponent::IsElbowOffHinge(int32 Slot) const
{
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	if (!Body)
	{
		return false;
	}
	const TCHAR* Side = Slot == 0 ? TEXT("_l") : TEXT("_r");
	const FTransform Upper = Body->GetBoneTransform(FName(FString(TEXT("upperarm")) + Side));
	const FVector Elbow = Body->GetBoneLocation(FName(FString(TEXT("lowerarm")) + Side));
	const FVector Along = Upper.InverseTransformVectorNoScale(Elbow - Upper.GetLocation()).GetSafeNormal();
	const FVector Fore = Upper.InverseTransformVectorNoScale(Body->GetBoneLocation(FName(FString(TEXT("hand")) + Side)) - Elbow).GetSafeNormal();
	const FVector Off = Fore - Along * FVector::DotProduct(Fore, Along);
	const float Towards = FMath::Abs(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Off.Z), static_cast<float>(Off.Y) * (Slot == 0 ? 1.f : -1.f))));
	return Off.Size() > 0.3 && Towards > ClutchJamDegrees;
}

void UAedirGaitComponent::WatchClutch(float DeltaTime, const FTransform& BodyFrame)
{
	static IConsoleVariable* Watch = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.ClutchWatch"), 0, TEXT("Log the worst a hand held to a hurt place does: behind the body, thrown about, spun, bent at the wrist (1)."));
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	const UWorld* World = GetWorld();
	if (!Watch || Watch->GetInt() == 0 || !Body || !World || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	if (Watch->GetInt() >= 2 && World->GetTimeSeconds() >= NextElbowLog)
	{
		// Each arm: how far the elbow is bent, which way it bends in the upper arm's own frame, and how the body and the pose
		// differ: a bend to another side than an elbow's is an arm turned the wrong way.
		NextElbowLog = World->GetTimeSeconds() + 0.1;
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			const TCHAR* Side = Slot == 0 ? TEXT("_l") : TEXT("_r");
			const FTransform Upper = Body->GetBoneTransform(FName(FString(TEXT("upperarm")) + Side));
			const FVector ElbowAt = Body->GetBoneLocation(FName(FString(TEXT("lowerarm")) + Side));
			const FVector HandAt = Body->GetBoneLocation(FName(FString(TEXT("hand")) + Side));
			const FVector Along = Upper.InverseTransformVectorNoScale(ElbowAt - Upper.GetLocation()).GetSafeNormal();
			const FVector Fore = Upper.InverseTransformVectorNoScale(HandAt - ElbowAt).GetSafeNormal();
			const FVector Off = Fore - Along * FVector::DotProduct(Fore, Along);
			const FVector PoleWorld = FVector::VectorPlaneProject(ElbowAt - (Upper.GetLocation() + HandAt) * 0.5, (HandAt - Upper.GetLocation()).GetSafeNormal());
			const FVector PoleBody = BodyFrame.InverseTransformVectorNoScale(PoleWorld).GetSafeNormal();
			const auto BendOf = [](const FTransform& Arm, const FVector& Elbow, const FVector& Wrist, float& Bent, float& Towards)
			{
				const FVector A = Arm.InverseTransformVectorNoScale(Elbow - Arm.GetLocation()).GetSafeNormal();
				const FVector F = Arm.InverseTransformVectorNoScale(Wrist - Elbow).GetSafeNormal();
				const FVector O = F - A * FVector::DotProduct(F, A);
				Bent = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(A, F)), -1.f, 1.f)));
				Towards = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(O.Z), static_cast<float>(O.Y)));
			};
			float PoseBent = 0.f;
			float PoseTowards = 0.f;
			if (UAedirProceduralAnimInstance* Pose = Cast<UAedirProceduralAnimInstance>(Body->GetAnimInstance()))
			{
				BendOf(Pose->GetPoseArmWorld(Slot, 0), Pose->GetPoseArmWorld(Slot, 1).GetLocation(), Pose->GetPoseArmWorld(Slot, 2).GetLocation(), PoseBent, PoseTowards);
			}
			FString Joints;
			for (const TCHAR* Part : { TEXT("upperarm"), TEXT("lowerarm") })
			{
				if (const FConstraintInstance* Joint = const_cast<USkeletalMeshComponent*>(Body)->FindConstraintInstance(FName(FString(Part) + Side)))
				{
					Joints += FString::Printf(TEXT(" %s twist %.0f/%.0f swing %.0f/%.0f %.0f/%.0f"), Part, FMath::RadiansToDegrees(Joint->GetCurrentTwist()), Joint->GetAngularTwistLimit(),
						FMath::RadiansToDegrees(Joint->GetCurrentSwing1()), Joint->GetAngularSwing1Limit(), FMath::RadiansToDegrees(Joint->GetCurrentSwing2()), Joint->GetAngularSwing2Limit());
				}
			}
			UE_LOG(LogAedir, Log, TEXT("[ElbowJoint]%s"), *Joints);
			UE_LOG(LogAedir, Log, TEXT("[ElbowWatch] %s %s alpha %.2f at %s: bent %.0f deg towards %.0f in the upper arm (posed %.0f towards %.0f), elbow pole %.2f %.2f %.2f, %.0f cm over the shoulder, hand %s"), *CreatureOwner->GetName(), Slot == 0 ? TEXT("left") : TEXT("right"), ClutchAlpha[Slot], *HandFlinch[Slot].Bone.ToString(),
				FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Along, Fore)), -1.f, 1.f))), FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Off.Z), static_cast<float>(Off.Y))), PoseBent, PoseTowards,
				PoleBody.X, PoleBody.Y, PoleBody.Z, ElbowAt.Z - Upper.GetLocation().Z, *BodyFrame.InverseTransformPositionNoScale(HandAt).ToCompactString());
		}
	}
	const FReferenceSkeleton& Ref = Body->GetSkeletalMeshAsset()->GetRefSkeleton();
	for (int32 Slot = 0; Slot < 2; ++Slot)
	{
		FAedirClutchWatch& W = ClutchWatch[Slot];
		if (ClutchAlpha[Slot] <= 0.05f)
		{
			W.bValid = false;
			continue;
		}
		const TCHAR* Suffix = Slot == 0 ? TEXT("_l") : TEXT("_r");
		const FName HandName(FString(TEXT("hand")) + Suffix);
		const FName ForeName(FString(TEXT("lowerarm")) + Suffix);
		const FVector Middle = (Body->GetBoneLocation(TEXT("upperarm_l")) + Body->GetBoneLocation(TEXT("upperarm_r"))) * 0.5;
		const FVector Hand = BodyFrame.InverseTransformVectorNoScale(Body->GetBoneLocation(HandName) - Middle);
		const FVector Elbow = BodyFrame.InverseTransformVectorNoScale(Body->GetBoneLocation(ForeName) - Middle);
		const FQuat Local = Body->GetBoneQuaternion(ForeName).Inverse() * Body->GetBoneQuaternion(HandName);
		const FQuat Turn = BodyFrame.GetRotation().Inverse() * Body->GetBoneQuaternion(HandName);
		const float Bent = FMath::RadiansToDegrees(static_cast<float>(Local.AngularDistance(Ref.GetRefBonePose()[Ref.FindBoneIndex(HandName)].GetRotation())));
		const float Behind = static_cast<float>(-Hand.X);
		++W.Frames;
		W.MostBehind = FMath::Max(W.MostBehind, Behind);
		W.Behind += Behind > 12.f ? 1 : 0;
		W.MostBent = FMath::Max(W.MostBent, Bent);
		W.Bent += Bent > 100.f ? 1 : 0;
		W.OffSum += FVector::Dist(Body->GetBoneLocation(HandName), ClutchTarget[Slot]);
		// Elbow reversal: an elbow flexes the forearm to the front of the upper arm. That way is fixed in the upper arm's own
		// frame and is read off the rest pose, where it is the body's forward; the forearm's way off the upper arm's line is
		// compared to it: 0 deg a natural bend, 180 one bent fully backward. A nearly straight arm has no way to bend and is left out.
		{
			const FName UpperName(FString(TEXT("upperarm")) + Suffix);
			const int32 UpperIndex = Ref.FindBoneIndex(UpperName);
			const int32 ForeIndex = Ref.FindBoneIndex(ForeName);
			const int32 HandIndex = Ref.FindBoneIndex(HandName);
			if (UpperIndex != INDEX_NONE && ForeIndex != INDEX_NONE && HandIndex != INDEX_NONE)
			{
				const FTransform RefUpper = FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, UpperIndex);
				const FVector RefAlong = RefUpper.GetRotation().UnrotateVector(FAnimationRuntime::GetComponentSpaceTransformRefPose(Ref, ForeIndex).GetLocation() - RefUpper.GetLocation()).GetSafeNormal();
				const FVector MeshForward = CreatureOwner->GetBaseRotationOffset().UnrotateVector(FVector::ForwardVector);
				const FVector Flex = FVector::VectorPlaneProject(RefUpper.GetRotation().UnrotateVector(MeshForward), RefAlong).GetSafeNormal();
				const auto Reversal = [&Flex](const FQuat& UpperRotation, const FVector& Shoulder, const FVector& ElbowAt, const FVector& WristAt, float& OutBent)
				{
					const FVector Along = UpperRotation.UnrotateVector(ElbowAt - Shoulder).GetSafeNormal();
					const FVector Fore = UpperRotation.UnrotateVector(WristAt - ElbowAt).GetSafeNormal();
					OutBent = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Along, Fore)), -1.f, 1.f)));
					const FVector Off = FVector::VectorPlaneProject(Fore, Along).GetSafeNormal();
					return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Off, FVector::VectorPlaneProject(Flex, Along).GetSafeNormal())), -1.f, 1.f)));
				};
				float ElbowBent = 0.f;
				const float Reversed = Reversal(Body->GetBoneQuaternion(UpperName), Body->GetBoneLocation(UpperName), Body->GetBoneLocation(ForeName), Body->GetBoneLocation(HandName), ElbowBent);
				if (ElbowBent > 20.f)
				{
					++W.ReversedFrames;
					W.ReversedSum += Reversed;
					W.Reversed += Reversed > 90.f ? 1 : 0;
					if (Reversed > W.MostReversed)
					{
						W.MostReversed = Reversed;
						W.MostReversedBent = ElbowBent;
						W.MostReversedHint = Slot == 0 ? GaitState.LeftElbowHint : GaitState.RightElbowHint;
						W.MostReversedHintAlpha = Slot == 0 ? GaitState.LeftElbowHintAlpha : GaitState.RightElbowHintAlpha;
						W.MostReversedHand = Hand;
					}
				}
				const FVector HintNow = Slot == 0 ? GaitState.LeftElbowHint : GaitState.RightElbowHint;
				const FVector Shoulder = Body->GetBoneLocation(UpperName);
				const FVector ArmLine = (Body->GetBoneLocation(HandName) - Shoulder).GetSafeNormal();
				const FVector PoleNow = FVector::VectorPlaneProject(Body->GetBoneLocation(ForeName) - Shoulder, ArmLine).GetSafeNormal();
				const FVector HintWay = FVector::VectorPlaneProject(CreatureOwner->GetActorTransform().TransformVectorNoScale(HintNow), ArmLine).GetSafeNormal();
				if (ElbowBent > 20.f && !PoleNow.IsNearlyZero() && !HintWay.IsNearlyZero())
				{
					const float OffHint = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(PoleNow, HintWay)), -1.f, 1.f)));
					W.PoleAgainstHint += OffHint > 90.f ? 1 : 0;
					if (OffHint > W.MostPoleOffHint)
					{
						W.MostPoleOffHint = OffHint;
						W.MostPoleOffHintPole = BodyFrame.InverseTransformVectorNoScale(PoleNow);
					}
				}
				if (UAedirProceduralAnimInstance* Posed = Cast<UAedirProceduralAnimInstance>(Body->GetAnimInstance()))
				{
					const FTransform PoseUpper = Posed->GetPoseArmWorld(Slot, 0);
					float PoseBent = 0.f;
					const float PoseReversed = Reversal(PoseUpper.GetRotation(), PoseUpper.GetLocation(), Posed->GetPoseArmWorld(Slot, 1).GetLocation(), Posed->GetPoseArmWorld(Slot, 2).GetLocation(), PoseBent);
					if (PoseBent > 20.f)
					{
						W.PoseReversed += PoseReversed > 90.f ? 1 : 0;
						W.MostPoseReversed = FMath::Max(W.MostPoseReversed, PoseReversed);
					}
				}
			}
		}
		// Inside the trunk: the hand's and the forearm's middles against the trunk's own bodies, how deep under the skin.
		{
			float Deepest = 0.f;
			const FVector Probes[2] = { Body->GetBoneLocation(HandName), (Body->GetBoneLocation(HandName) + Body->GetBoneLocation(ForeName)) * 0.5 };
			for (const TCHAR* TrunkBone : { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") })
			{
				const FBodyInstance* Trunk = Body->GetBodyInstance(TrunkBone);
				if (!Trunk || !Trunk->IsValidBodyInstance())
				{
					continue;
				}
				const FVector Centre = Trunk->GetCOMPosition();
				for (const FVector& Probe : Probes)
				{
					float DistanceSquared = 0.f;
					FVector Closest;
					if (Trunk->GetSquaredDistanceToBody(Probe, DistanceSquared, Closest) && DistanceSquared <= 0.f)
					{
						// Inside: how far in from the skin, along the way out from the body's middle.
						const FVector Out = (Probe - Centre).GetSafeNormal();
						float Skin = 0.f;
						for (float Step = 1.f; Step < 40.f; Step += 1.f)
						{
							float Gap = 0.f;
							FVector Unused;
							if (Trunk->GetSquaredDistanceToBody(Probe + Out * Step, Gap, Unused) && Gap > 0.f)
							{
								Skin = Step;
								break;
							}
						}
						Deepest = FMath::Max(Deepest, Skin);
					}
				}
			}
			W.Inside += Deepest > 2.f ? 1 : 0;
			W.MostInside = FMath::Max(W.MostInside, Deepest);
		}
		if (UAedirProceduralAnimInstance* Posed = Cast<UAedirProceduralAnimInstance>(Body->GetAnimInstance()))
		{
			W.PoseOffSum += BalanceComponent && BalanceComponent->IsRagdoll()
				? FVector::Dist(Posed->GetPoseHandOnChest(Slot), Body->GetBoneTransform(TEXT("spine_05")).InverseTransformPosition(ClutchTarget[Slot]))
				: FVector::Dist(Posed->GetPoseArmWorld(Slot, 2).GetLocation(), ClutchTarget[Slot]);
		}
		if (W.bValid)
		{
			const float Speed = static_cast<float>(FMath::Max(FVector::Dist(Hand, W.LastHand), FVector::Dist(Elbow, W.LastElbow))) / DeltaTime;
			const float Spin = FMath::RadiansToDegrees(static_cast<float>(Turn.AngularDistance(W.LastTurn))) / DeltaTime;
			W.Fastest = FMath::Max(W.Fastest, Speed);
			W.Fast += Speed > 700.f ? 1 : 0;
			W.MostSpin = FMath::Max(W.MostSpin, Spin);
			W.Spin += Spin > 1200.f ? 1 : 0;
		}
		W.LastHand = Hand;
		W.LastElbow = Elbow;
		W.LastTurn = Turn;
		W.bValid = true;
	}
	if (World->GetTimeSeconds() >= NextClutchWatchLog)
	{
		NextClutchWatchLog = World->GetTimeSeconds() + 2.0;
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			FAedirClutchWatch& W = ClutchWatch[Slot];
			if (W.Frames > 0)
			{
				UE_LOG(LogAedir, Log, TEXT("[ClutchWatch] %s %s: %d frames, inside the trunk %d (deepest %.0f cm), behind %d (most %.0f cm), thrown %d (most %.0f cm/s), spun %d (most %.0f deg/s), bent past %d (most %.0f deg), off its place %.1f cm on average (the pose %.1f), at %s | elbow reversal avg %.0f deg, past 90 %d of %d bent frames, most %.0f (bent %.0f, hint %s alpha %.2f, hand %s), posed past 90 %d most %.0f | elbow off its hint past 90 %d, most %.0f (pole %s)"), *CreatureOwner->GetName(), Slot == 0 ? TEXT("left") : TEXT("right"),
					W.Frames, W.Inside, W.MostInside, W.Behind, W.MostBehind, W.Fast, W.Fastest, W.Spin, W.MostSpin, W.Bent, W.MostBent, W.OffSum / W.Frames, W.PoseOffSum / W.Frames, *ClutchTargetIn[Slot].ToCompactString(),
					W.ReversedFrames > 0 ? W.ReversedSum / W.ReversedFrames : 0.f, W.Reversed, W.ReversedFrames, W.MostReversed, W.MostReversedBent, *W.MostReversedHint.ToCompactString(), W.MostReversedHintAlpha, *W.MostReversedHand.ToCompactString(), W.PoseReversed, W.MostPoseReversed, W.PoleAgainstHint, W.MostPoleOffHint, *W.MostPoleOffHintPole.ToCompactString());
			}
			W = FAedirClutchWatch();
		}
	}
}

void UAedirGaitComponent::UpdateAttention(float DeltaTime)
{
	UWorld* World = GetWorld();
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	const UAedirStatsComponent* Stats = CreatureOwner ? CreatureOwner->Stats.Get() : nullptr;
	const AAedirNpc* Npc = Cast<AAedirNpc>(CreatureOwner);
	// Not for a player, who looks for themself, nor in talk, which has the eyes already.
	bAttentionOn = World && Body && !CreatureOwner->IsPlayerControlled() && !(Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut())) && !(Npc && Npc->IsInConversation());
	if (!bAttentionOn)
	{
		AttentionActor = nullptr;
		NextAttentionAt = 0.0;
		AttentionYaw = AedirDtInterp(AttentionYaw, 0.f, DeltaTime, AttentionTurnInterpSpeed);
		AttentionPitch = AedirDtInterp(AttentionPitch, 0.f, DeltaTime, AttentionTurnInterpSpeed);
		return;
	}
	const double Now = World->GetTimeSeconds();
	const FVector Eyes = Body->GetBoneLocation(TEXT("head"));
	const bool bLying = BalanceComponent && BalanceComponent->IsRagdoll();
	const FVector Facing = bLying ? ChestFrame().GetUnitAxis(EAxis::X) : CreatureOwner->GetActorForwardVector();
	const float Field = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(AttentionFieldDegrees, 10.f, 180.f)));
	const auto PlaceOf = [](const AActor* Actor)
	{
		const AAedirCreature* Creature = Cast<AAedirCreature>(Actor);
		if (Creature && Creature->GetMesh() && Creature->GetMesh()->GetBoneIndex(TEXT("head")) != INDEX_NONE)
		{
			return Creature->GetMesh()->GetBoneLocation(TEXT("head"));
		}
		FVector Origin;
		FVector Extent;
		Actor->GetActorBounds(true, Origin, Extent);
		return Origin;
	};
	const auto InField = [&](const FVector& Point)
	{
		const FVector Way = bLying ? (Point - Eyes).GetSafeNormal() : (Point - Eyes).GetSafeNormal2D();
		return FVector::DotProduct(Way, bLying ? Facing : Facing.GetSafeNormal2D()) >= Field;
	};
	const auto Seen = [&](const AActor* Actor, const FVector& Point)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirAttention), false, CreatureOwner);
		Params.AddIgnoredActor(Actor);
		return !World->LineTraceTestByObjectType(Eyes, Point, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
	};
	const auto Attend = [&](AActor* Actor, const FVector& Point, float Seconds, const TCHAR* Why)
	{
		AttentionActor = Actor;
		AttentionPoint = Point;
		NextAttentionAt = Now + Seconds;
		static const IConsoleVariable* HitLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		UE_CLOG(HitLog && HitLog->GetInt() != 0, LogAedir, Log, TEXT("[Attention] %s looks at %s (%s) for %.1f s, head and waist turned %.0f deg, body yaw %.0f"), *CreatureOwner->GetName(), Actor ? *Actor->GetName() : TEXT("the land"), Why, Seconds, AttentionYaw, CreatureOwner->GetActorRotation().Yaw);
	};
	AAedirCreature* Foe = CreatureOwner->Combat ? CreatureOwner->Combat->GetAITarget() : nullptr;
	// A fight watched holds the eyes as a foe does.
	Foe = !Foe && Npc ? Npc->GetWatchedFighter() : Foe;
	if (Foe)
	{
		AttentionActor = Foe;
		AttentionPoint = PlaceOf(Foe);
		NextAttentionAt = 0.0;
	}
	else
	{
		// Someone going by draws the eyes at once.
		if (Now >= NextAttentionMoverLook)
		{
			NextAttentionMoverLook = Now + 0.25;
			AAedirCreature* Mover = nullptr;
			float Nearest = AttentionMoverRadiusCm;
			for (TActorIterator<AAedirCreature> It(World); It && Now - LastAttentionMover > AttentionMoverAgainSeconds; ++It)
			{
				const float Off = static_cast<float>(FVector::Dist(It->GetActorLocation(), Eyes));
				if (*It != CreatureOwner && Off < Nearest && It->GetVelocity().Size() > AttentionMoverSpeedCm && AttentionActor.Get() != *It && InField(PlaceOf(*It)) && Seen(*It, PlaceOf(*It)))
				{
					Mover = *It;
					Nearest = Off;
				}
			}
			if (Mover)
			{
				LastAttentionMover = Now;
				Attend(Mover, PlaceOf(Mover), LookChance.FRandRange(AttentionMinSeconds, AttentionMaxSeconds), TEXT("going by"));
			}
		}
		const AActor* Kept = AttentionActor.Get();
		if (Now >= NextAttentionAt || (Kept && !InField(PlaceOf(Kept))) || (!Kept && !InField(AttentionPoint)))
		{
			struct FAedirSight
			{
				AActor* Actor = nullptr;
				FVector Point = FVector::ZeroVector;
				float Weight = 0.f;
			};
			TArray<FAedirSight, TInlineAllocator<24>> Sights;
			for (TActorIterator<AAedirCreature> It(World); It; ++It)
			{
				AAedirCreature* Other = *It;
				const FVector At = PlaceOf(Other);
				const float Off = static_cast<float>(FVector::Dist(At, Eyes));
				if (Other == CreatureOwner || Off > AttentionRadiusCm || !InField(At) || !Seen(Other, At))
				{
					continue;
				}
				Sights.Add({ Other, At, AttentionCreatureWeight * (1.f - 0.6f * Off / FMath::Max(AttentionRadiusCm, 1.f)) * (1.f + FMath::Min(static_cast<float>(Other->GetVelocity().Size()) / 200.f, 1.f)) * (Other == Kept ? 0.3f : 1.f) * (Other->Stats && (Other->Stats->IsDead() || Other->Stats->IsKnockedOut()) ? AttentionStillShare : 1.f) });
			}
			TArray<FOverlapResult> Near;
			FCollisionObjectQueryParams Types;
			Types.AddObjectTypesToQuery(ECC_PhysicsBody);
			Types.AddObjectTypesToQuery(ECC_WorldDynamic);
			World->OverlapMultiByObjectType(Near, Eyes, FQuat::Identity, Types, FCollisionShape::MakeSphere(AttentionRadiusCm * 0.6f), FCollisionQueryParams(SCENE_QUERY_STAT(AedirAttentionThings), false, CreatureOwner));
			TSet<const AActor*> Counted;
			for (const FOverlapResult& Result : Near)
			{
				AActor* Thing = Result.GetActor();
				bool bHad = false;
				Counted.Add(Thing, &bHad);
				if (!Thing || bHad || Sights.Num() >= 20 || Cast<AAedirCreature>(Thing) || Cast<AAedirCreature>(Thing->GetOwner()) || Cast<AAedirCreature>(Thing->GetAttachParentActor()))
				{
					continue;
				}
				FVector At;
				FVector Extent;
				Thing->GetActorBounds(true, At, Extent);
				// Something as wide as the land itself is not a thing to look at.
				if (Extent.IsNearlyZero() || Extent.Size() > 400.f || !InField(At) || !Seen(Thing, At))
				{
					continue;
				}
				Sights.Add({ Thing, At, AttentionThingWeight * (1.f - 0.6f * static_cast<float>(FVector::Dist(At, Eyes)) / FMath::Max(AttentionRadiusCm * 0.6f, 1.f)) * (Thing == Kept ? 0.3f : 1.f) });
			}
			for (int32 Try = 0; Try < 3; ++Try)
			{
				const FRotator Way(LookChance.FRandRange(-14.f, 8.f), Facing.Rotation().Yaw + LookChance.FRandRange(-65.f, 65.f), 0.f);
				const FVector End = Eyes + Way.Vector() * 2500.f;
				FHitResult Land;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirAttentionLand), false, CreatureOwner);
				Sights.Add({ nullptr, World->LineTraceSingleByObjectType(Land, Eyes, End, FCollisionObjectQueryParams(ECC_WorldStatic), Params) && Land.Distance > 120.f ? FVector(Land.ImpactPoint) : End, AttentionLandWeight / 3.f });
			}
			float Total = 0.f;
			for (const FAedirSight& Sight : Sights)
			{
				Total += Sight.Weight;
			}
			float Draw = LookChance.FRand() * Total;
			for (const FAedirSight& Sight : Sights)
			{
				Draw -= Sight.Weight;
				if (Draw <= 0.f || &Sight == &Sights.Last())
				{
					Attend(Sight.Actor, Sight.Point, LookChance.FRandRange(AttentionMinSeconds, FMath::Max(AttentionMinSeconds, AttentionMaxSeconds)), TEXT("looking about"));
					break;
				}
			}
		}
		if (const AActor* On = AttentionActor.Get())
		{
			AttentionPoint = PlaceOf(On);
		}
	}
	// Where that is about the body, as far as head and waist turn.
	const FVector Way = CreatureOwner->GetActorTransform().InverseTransformVectorNoScale(AttentionPoint - Eyes);
	const float WantYaw = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Way.Y), static_cast<float>(Way.X))), -AttentionTurnMaxDegrees, AttentionTurnMaxDegrees);
	const float WantPitch = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(Way.Z), static_cast<float>(Way.Size2D())));
	AttentionYaw = AedirDtInterp(AttentionYaw, WantYaw, DeltaTime, AttentionTurnInterpSpeed);
	AttentionPitch = AedirDtInterp(AttentionPitch, WantPitch, DeltaTime, AttentionTurnInterpSpeed);
}

void UAedirGaitComponent::UpdateItemGlance(float DeltaTime)
{
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	const UAedirInteractionComponent* Interaction = CreatureOwner ? CreatureOwner->Interaction.Get() : nullptr;
	const UAedirStatsComponent* Stats = CreatureOwner ? CreatureOwner->Stats.Get() : nullptr;
	// Only the player glances, standing and awake; one nobody plays has its attention instead.
	const bool bCan = bItemGlance && Body && Interaction && CreatureOwner->IsPlayerControlled() && !(BalanceComponent && BalanceComponent->IsRagdoll())
		&& !(Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut())) && Body->GetBoneIndex(TEXT("head")) != INDEX_NONE;
	bool bHas = false;
	float ReachAlpha = 0.f;
	FVector2D Want = FVector2D::ZeroVector;
	if (bCan)
	{
		// A hand reaching for an item draws the glance to where it reaches, the more the further the reach has come; else the item
		// targeted.
		FVector Point = FVector::ZeroVector;
		for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
		{
			FVector Target;
			float Alpha = 0.f;
			if (!Interaction->IsGrabbingBody(Hand) && !Interaction->IsHoldingBody(Hand) && !Interaction->GetHeldItem(Hand) && Interaction->GetReachPose(Hand, Target, Alpha) && Alpha > ReachAlpha)
			{
				ReachAlpha = Alpha;
				Point = Target;
				bHas = true;
			}
		}
		if (!bHas)
		{
			if (const AAedirItemActor* Item = Interaction->GetHighlightedItem())
			{
				FVector Extent;
				Item->GetActorBounds(true, Point, Extent);
				bHas = true;
			}
		}
		// How far the item lies off the view from the eyes, and off the way the face looks with the view's turn alone (the face
		// as posed, less the glance already on it), each about the view: a reach's bend can take the face well off the view.
		const FRotator View = CreatureOwner->GetControlRotation();
		const auto Angles = [&View](const FVector& Dir)
		{
			const FVector In = View.UnrotateVector(Dir);
			return FVector2D(FMath::RadiansToDegrees(FMath::Atan2(In.Z, In.Size2D())), FMath::RadiansToDegrees(FMath::Atan2(In.Y, In.X)));
		};
		const FVector Way = View.UnrotateVector(Point - Body->GetBoneLocation(TEXT("head")));
		const float Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(Way.GetSafeNormal().X), -1.f, 1.f)));
		bHas = bHas && !Way.IsNearlyZero() && Off <= ItemGlanceGiveUpDegrees;
		FVector Face;
		FVector FaceUp;
		FVector FaceLeft;
		const FVector2D FaceLed = HeadFaceAxes(Face, FaceUp, FaceLeft) ? Angles(Face) - ItemGlanceTurn : FVector2D::ZeroVector;
		const FVector2D ItemOff = Angles(Point - Body->GetBoneLocation(TEXT("head")));
		const float OffPitch = static_cast<float>(ItemOff.X - FaceLed.X);
		const float OffYaw = FMath::FindDeltaAngleDegrees(static_cast<float>(FaceLed.Y), static_cast<float>(ItemOff.Y));
		if (bHas)
		{
			ItemGlancePoint = Point;
			const auto Between = [ReachAlpha](const FVector2D& Pair) { return FMath::Lerp(static_cast<float>(Pair.X), static_cast<float>(Pair.Y), ReachAlpha); };
			const float Share = Between(ItemGlanceShareMinMax);
			const float YawMax = Between(ItemGlanceYawDegreesMinMax);
			Want = FVector2D(
				FMath::Clamp(OffPitch * Share, -Between(ItemGlanceDownDegreesMinMax), Between(ItemGlanceUpDegreesMinMax)),
				FMath::Clamp(OffYaw * Share, -YawMax, YawMax));
		}
	}
	ItemGlanceTurn = AedirDtInterp2D(ItemGlanceTurn, Want, DeltaTime, ItemGlanceInterpSpeed);
	ItemGlanceAlpha = AedirDtInterp(ItemGlanceAlpha, bHas ? 1.f : 0.f, DeltaTime, ItemGlanceInterpSpeed);
	bItemGlanceOn = bCan && ItemGlanceAlpha > 0.05f;
	LogItemGlance(DeltaTime);
}

bool UAedirGaitComponent::HeadFaceAxes(FVector& OutForward, FVector& OutUp, FVector& OutLeft) const
{
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	const int32 HeadIndex = Body && Body->GetSkeletalMeshAsset() ? Body->GetBoneIndex(TEXT("head")) : INDEX_NONE;
	if (HeadIndex == INDEX_NONE)
	{
		return false;
	}
	// The head's turn from its rest, applied to the body's forward, up and left.
	const FQuat Comp = Body->GetComponentQuat();
	const FQuat Rest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Body->GetSkeletalMeshAsset()->GetRefSkeleton(), HeadIndex).GetRotation();
	const FQuat Turn = Comp * Body->GetBoneQuaternion(TEXT("head"), EBoneSpaces::ComponentSpace) * Rest.Inverse() * Comp.Inverse();
	OutForward = Turn.RotateVector(CreatureOwner->GetActorForwardVector());
	OutUp = Turn.RotateVector(CreatureOwner->GetActorUpVector());
	OutLeft = Turn.RotateVector(-CreatureOwner->GetActorRightVector());
	return true;
}

void UAedirGaitComponent::LogItemGlance(float DeltaTime)
{
	static IConsoleVariable* GlanceLog = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.ItemGlanceLog"), 0, TEXT("Log the player's glance at the targeted item: the turn added to the head, the head's facing and the eyes about the view (1)."));
	ItemGlanceLogLeft -= DeltaTime;
	const USkeletalMeshComponent* Body = CreatureOwner ? CreatureOwner->GetMesh() : nullptr;
	if (!GlanceLog || GlanceLog->GetInt() == 0 || ItemGlanceLogLeft > 0.f || !Body || !CreatureOwner->IsPlayerControlled() || !Body->GetSkeletalMeshAsset())
	{
		return;
	}
	ItemGlanceLogLeft = 0.25f;
	FVector Forward;
	FVector Up;
	FVector Left;
	if (!HeadFaceAxes(Forward, Up, Left))
	{
		return;
	}
	const FRotator View = CreatureOwner->GetControlRotation();
	const auto Angles = [&View](const FVector& Dir)
	{
		const FVector In = View.UnrotateVector(Dir);
		return FVector2D(FMath::RadiansToDegrees(FMath::Atan2(In.Z, In.Size2D())), FMath::RadiansToDegrees(FMath::Atan2(In.Y, In.X)));
	};
	const FVector2D Face = Angles(Forward);
	const FVector Eyes = Body->GetBoneLocation(TEXT("head"));
	const FVector EyeLine = (GaitState.EyeTargetWorld - Eyes).GetSafeNormal();
	const float Side = FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(EyeLine, Left), FVector::DotProduct(EyeLine, Forward)));
	const float Rise = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(EyeLine, Up), -1.0, 1.0)));
	const bool bBeyond = FMath::Abs(Side) > EyeMaxSideDegrees * 1.5f || Rise > EyeMaxUpDegrees * 1.5f || -Rise > EyeMaxDownDegrees * 1.5f;
	const UAedirInteractionComponent* Interaction = CreatureOwner->Interaction.Get();
	const AAedirItemActor* Item = Interaction ? Interaction->GetHighlightedItem() : nullptr;
	FVector ItemAt = FVector::ZeroVector;
	FVector Extent;
	if (Item)
	{
		Item->GetActorBounds(true, ItemAt, Extent);
	}
	const FVector2D ItemOff = Item ? Angles(ItemAt - Eyes) : FVector2D::ZeroVector;
	const float EyeToItem = Item ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(EyeLine, (ItemAt - Eyes).GetSafeNormal()), -1.0, 1.0))) : -1.f;
	const float FaceToItem = Item ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Forward, (ItemAt - Eyes).GetSafeNormal()), -1.0, 1.0))) : -1.f;
	float ReachAlpha = 0.f;
	for (const EAedirHand Hand : { EAedirHand::Left, EAedirHand::Right })
	{
		FVector Target;
		float Alpha = 0.f;
		if (Interaction && Interaction->GetReachPose(Hand, Target, Alpha))
		{
			ReachAlpha = FMath::Max(ReachAlpha, Alpha);
		}
	}
	UE_LOG(LogAedir, Log, TEXT("[Glance] item %s off the view pitch %.1f yaw %.1f, reach %.2f, glance on %d alpha %.2f turn pitch %.1f yaw %.1f; head faces pitch %.1f yaw %.1f about the view, %.1f deg off the item; eyes side %.1f rise %.1f in the head%s, %.1f deg off the item; view pitch %.1f, speed %.0f"),
		Item ? *Item->GetName() : TEXT("none"), ItemOff.X, ItemOff.Y, ReachAlpha, bItemGlanceOn ? 1 : 0, ItemGlanceAlpha, ItemGlanceTurn.X, ItemGlanceTurn.Y, Face.X, Face.Y, FaceToItem,
		Side, Rise, bBeyond ? TEXT(" (beyond, straight on)") : TEXT(""), EyeToItem, FRotator::NormalizeAxis(View.Pitch), CreatureOwner->GetVelocity().Size2D());
}

void UAedirGaitComponent::UpdateTrunkInertia(float DeltaTime, const FTransform& ActorTransform)
{
	if (DeltaTime <= KINDA_SMALL_NUMBER || !CreatureOwner)
	{
		return;
	}
	const FVector Velocity = CreatureOwner->GetVelocity();
	FVector2D Accel = FVector2D::ZeroVector;
	if (bHasPreviousVelocity)
	{
		const FVector Change = ActorTransform.InverseTransformVectorNoScale((Velocity - PreviousVelocity) / DeltaTime);
		Accel = FVector2D(Change.X, Change.Y);
		if (Accel.Size() > AedirInertiaMaxAccel)
		{
			Accel = FVector2D::ZeroVector;
		}
	}
	PreviousVelocity = Velocity;
	bHasPreviousVelocity = true;
	SmoothedAccel = AedirDtInterp2D(SmoothedAccel, Accel, DeltaTime, AedirInertiaAccelSmoothing);

	// Speeding up leaves the chest behind (a lean back, positive), slowing down carries it on (forward, negative); a turn
	// throws it to the outside. The spring then pulls it back over the hips.
	const FVector2D Target(
		FMath::Clamp(SmoothedAccel.X * AedirInertiaDegreesPerAccel, -AedirInertiaMaxPitch, AedirInertiaMaxPitch),
		FMath::Clamp(-SmoothedAccel.Y * AedirInertiaDegreesPerAccel * AedirInertiaSideShare, -AedirInertiaMaxRoll, AedirInertiaMaxRoll));
	const float Omega = AedirInertiaFrequency;
	// Small steps so a long frame cannot blow the spring up.
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaTime / 0.008f), 1, 16);
	const float Step = DeltaTime / Steps;
	for (int32 Index = 0; Index < Steps; ++Index)
	{
		const FVector2D Spring = (Target - TrunkInertia) * (Omega * Omega) - TrunkInertiaRate * (2.f * AedirInertiaDamping * Omega);
		TrunkInertiaRate += Spring * Step;
		TrunkInertia += TrunkInertiaRate * Step;
	}
	TrunkInertia.X = FMath::Clamp(TrunkInertia.X, -AedirInertiaMaxPitch * 1.3f, AedirInertiaMaxPitch * 1.3f);
	TrunkInertia.Y = FMath::Clamp(TrunkInertia.Y, -AedirInertiaMaxRoll * 1.3f, AedirInertiaMaxRoll * 1.3f);
}
