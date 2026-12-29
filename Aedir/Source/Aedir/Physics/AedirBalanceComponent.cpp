#include "AedirBalanceComponent.h"

#include "Physics/AedirFrameMath.h"
#include "AnimationRuntime.h"
#include "Animation/AedirGaitComponent.h"
#include "Animation/AedirProceduralAnimInstance.h"
#include "Fists/AedirFistArms.h"
#include "Engine/SkeletalMesh.h"

#include "GameFramework/PlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/IConsoleManager.h"

#include "Combat/AedirCombatComponent.h"
#include "Combat/AedirDustPuff.h"
#include "Items/AedirInteractionComponent.h"
#include "Items/AedirItemActor.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "Creature/AedirGestureComponent.h"
#include "Creature/AedirCreature.h"
#include "Creature/AedirStatsComponent.h"
#include "Wounds/AedirWoundComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Movement/AedirCharacterMovementComponent.h"
#include "Aedir.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Net/UnrealNetwork.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "Engine/OverlapResult.h"
#include "PhysicsEngine/PhysicalAnimationComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "Physics/AedirBodyControlComponent.h"
#include "Player/AedirPlayerCharacter.h"
#include "Audio/AedirSfxSubsystem.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "TimerManager.h"
#include "GroomComponent.h"

namespace
{
	// A spring of natural frequency W (rad/s), critically damped, pushed by force over a frame of Dt: its pull is taken as
	// the frame will carry it (implicitly), so however stiff it never overshoots in one frame and shakes.
	float AedirStableSpring(float W, float Dt)
	{
		return 1.f / (1.f + 2.f * W * Dt + W * W * Dt * Dt);
	}

	TAutoConsoleVariable<int32> CVarAedirStableSprings(TEXT("aedir.StableSprings"), 1, TEXT("The getting-up, fainting and looking-while-down pulls are taken as a frame's step carries them, steady at any frame rate (1), or as plain pulls that a long frame throws past their mark (0, for comparing)."));

	// A critically damped pull of natural frequency W (1/s) taken over a step of Dt: the share of it that the step keeps
	// steady (1 at a short step, less the longer it is).
	float StableShare(float W, float Dt)
	{
		return CVarAedirStableSprings.GetValueOnGameThread() != 0 ? AedirStableSpring(W, Dt) : 1.f;
	}

	// How long after going down the fall is watched for the dev log.
	constexpr float AedirFallWatchSeconds = 1.5f;
	// How fast the hips go over towards the way of the keys, and back.
	constexpr float AedirGetUpLeanInterpSpeed = 4.f;
	// How many loose things or bodies the ground a body stands up on is looked for past.
	constexpr int32 AedirStandGroundTries = 6;
	constexpr float AedirFallFlyingSpeed = 1000.f;
	// A leg is looked for in the ground this far above and below its shapes; a body is lifted out of it by no more than this.
	constexpr float AedirLegGroundProbeCm = 20.f;
	constexpr float AedirLegGroundLiftMaxCm = 15.f;
	TAutoConsoleVariable<int32> CVarAedirDirectPose(TEXT("aedir.DirectPose"), 0, TEXT("The body is shown and moved as the pose has it, kinematic, with no physics (1), or held to it by its muscles (0)."));
	constexpr float AedirPhysicsRescaleStep = 0.005f;
	constexpr float AedirLegInjuryRecoveryPenalty = 0.5f;
	constexpr float AedirLeanInterpSpeed = 8.f;
	constexpr float AedirSafeLandingSpeed = 900.f;
	constexpr float AedirUntrainedSafeLandingSpeed = 520.f;
	constexpr float AedirCrashLandingShare = 1.2f;
	constexpr float AedirAthletismRecoveryScale = 100.f;
	constexpr float AedirAthletismDamageScale = 200.f;
	constexpr float AedirWalkableNormalZ = 0.5f;
	constexpr float AedirWallImpactMaxLoss = 0.8f;
	// How far from a part of the body the thing it ran into is looked for, to tell which part met it.
	constexpr float AedirWallPartReachCm = 60.f;
	constexpr float AedirObjectImpactBalanceMultiplier = 0.14f;
	constexpr float AedirObjectImpactMinSpeed = 120.f;
	constexpr float ObjectImpactMinHeightCm = 50.f;
	constexpr float AedirObjectImpactDamagePerScore = 0.002f;
	constexpr float AedirWallImpactDamagePerSpeed = 0.01f;
	// One shove from running into another body lasts this long.
	constexpr double BumpRepeatSeconds = 0.6;
	constexpr float AedirKnockWatchSeconds = 0.35f;
	// Hips further than this from where they belong were not knocked there: the body was moved.
	constexpr float HipsTeleportCm = 250.f;
	// The same for a fully physical body, whose hips the pose sets exactly: no stride or blow carries them this far
	// from it while it stands.
	constexpr float BodyTeleportCm = 90.f;
	// A get-up key counts this long after it was last held.
	constexpr double AedirGetUpRequestHoldSeconds = 0.3;
	// A foot lifted less than this share of its step counts as standing on the ground.
	constexpr float AedirPlantedFootLift = 0.12f;
	// A frame longer than the physics steps through (six substeps of a sixtieth of a second).
	constexpr float AedirBodyHitchSeconds = 0.1f;
	// A loose part that loses this much speed in a frame has run into something.
	constexpr float AedirPartStopCm = 150.f;
	// The mass an arm moves by itself, and the strength at which a held load weighs what it weighs.
	constexpr float AedirArmKilos = 4.f;
	constexpr float AedirArmLoadStrengthRef = 10.f;
	// How much further the hips may stray from the pose while getting up before it costs balance.
	constexpr float AedirGetUpDriftFreeScale = 2.f;
	// How long a body that was just carried over is left to arrive.
	constexpr float AedirBodyTeleportGraceSeconds = 0.15f;
	// Balance lost each second a player getting up lets go of the key: the body sinks back down within half a second.
	// How much harder a blow throws a body that is getting up than one standing.
	constexpr float AedirGetUpBlowScale = 2.f;
	// A living joint's room against the limp body's limits in the physics asset: scaled, then widened, never past the cap.
	constexpr float AedirLivingJointScale = 1.5f;
	constexpr float AedirLivingJointExtraDegrees = 30.f;
	constexpr float AedirLivingLockedExtraDegrees = 15.f;
	constexpr float AedirLivingJointMaxDegrees = 150.f;
	// How much of its strength a body coming round gets back before its arms' joints are laid out anew.
	constexpr float AedirJointWakeStep = 0.08f;
	constexpr float AedirLivingWristDegrees = 140.f;
	constexpr float AedirLivingForearmSwingDegrees = 85.f;
	constexpr float AedirLivingForearmTwistDegrees = 150.f;
	// Toppled over, parts of the body below this share of its height are pushed back against the blow.
	constexpr float AedirToppleFootHoldShare = 0.3f;
	// Seconds a body that starts to get up takes to tense its limbs.
	constexpr float AedirGetUpTenseSeconds = 0.12f;

	constexpr float HitReactionAthleticsCap = 100.f;
	constexpr float HitReactionAthleticsLossScale = 0.5f;
	constexpr float HitReactionStaminaLossScale = 0.5f;
	constexpr float HitReactionDefaultAthletism = 10.f;
	constexpr float HitReactionStaggerThreshold = 0.15f;
	constexpr float HitReactionStaggerMinSeconds = 0.5f;
	constexpr float HitReactionStaggerMaxSeconds = 1.4f;
	constexpr float HitReactionStaggerSpeedPerJoule = 2.f;
	constexpr float HitReactionStaggerSpeedMax = 300.f;
	// A blow slackens the whole body for a moment, by how hard it pushed the part it landed on: struck, a body gives to the
	// blow instead of springing straight back into its stance.
	constexpr float HitFlinchFullImpulse = 1600.f;
	constexpr float HitFlinchMaxSlack = 0.35f;
	constexpr float HitFlinchSeconds = 0.45f;
	constexpr float HitFlinchMotorInterval = 0.05f;
	constexpr float HitReactionStaggerRecoveryScale = 0.7f;
	constexpr float HitReactionDazeEnergyRef = 60.f;
	constexpr float HitReactionDazeMaxSeconds = 2.5f;
	constexpr float HitReactionDazeRecoveryScale = 0.5f;
	constexpr float AedirGroggyBelow = 0.65f;
	// A head turned this far from where it sits on the neck, for this long, has gone round the wrong way.
	constexpr float AedirHeadTwistedDegrees = 100.f;
	constexpr float AedirHeadTwistedSeconds = 0.4f;
	// Put back on the capsule, the mesh keeps its place relative to it but its size in the world: let go, its relative
	// scale is its world one, and taken as relative it would be scaled by the capsule's once more for a moment, which
	// resizes every moving part of the body twice and breaks the physics on them.
	const FAttachmentTransformRules AedirMeshOnCapsuleRules(EAttachmentRule::KeepRelative, EAttachmentRule::KeepRelative, EAttachmentRule::KeepWorld, false);
	// What is left of the muscles of a broken arm.
	constexpr float AedirBrokenArmShare = 0.05f;
	constexpr float AedirGroggyMaxDaze = 0.85f;
	constexpr float HitReactionKnockdownExtraSeconds = 0.8f;
	// The blow moves the part it lands on, not the whole body through the air.
	TAutoConsoleVariable<float> CVarAedirGrippedArmShare(TEXT("aedir.GrippedArmShare"), 0.3f, TEXT("How much of its own will the arm of a hand held onto a weapon's grip keeps."));
	TAutoConsoleVariable<int32> CVarAedirLagLog(TEXT("aedir.LagLog"), 0, TEXT("Logs every frame how far the trunk, the head, the collarbones and the upper arms are turned off the pose, in degrees round the body's own forward, right and up (1: the player, 2: everyone)."));
	TAutoConsoleVariable<int32> CVarAedirHoldLog(TEXT("aedir.HoldLog"), 0, TEXT("Logs every frame the weight past the feet, the hold left on the hips, how far they give off the pose, their height over the ground and the trunk's tip (1: the player, 2: everyone)."));
	TAutoConsoleVariable<int32> CVarAedirHoldMomentStopping(TEXT("aedir.HoldMomentStopping"), 1, TEXT("Coming to a stop on its own, the hips' hold to the capsule counts as walking does (1), or in full (0)."));
	TAutoConsoleVariable<int32> CVarAedirCaptureLog(TEXT("aedir.CaptureLog"), 0, TEXT("Logs every frame how far the capture point (where the weight is falling to) lies past the feet, against the hold on the hips, the hips' tip and turn and how far the trunk has really tipped (1: the player, 2: everyone)."));
	TAutoConsoleVariable<int32> CVarAedirKneesFromAsset(TEXT("aedir.KneesFromAsset"), 1, TEXT("The wider bend of the knees is always set from the physics asset's joint (1), or on top of what the joint has (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirGetUpLog(TEXT("aedir.GetUpLog"), 0, TEXT("Logs every frame of getting up how high the hips are and how far the hips and the chest still are from over the feet (1)."));
	TAutoConsoleVariable<int32> CVarAedirHoldMomentOut(TEXT("aedir.HoldMomentOut"), 1, TEXT("The holds' turn carries the weight off no further than it is really past the feet (1), or in full wherever it is (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirGetUpSteady(TEXT("aedir.GetUpSteady"), 0, TEXT("Getting up: 1 the body is rolled about its spine to where the step has its belly, 2 it gets up where its hips are, 4 it rests between tries and each is more careful; added up (7 all, 0 as before, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirCaptureOwnGate(TEXT("aedir.CaptureOwnGate"), 1, TEXT("Standing on its own and unstruck, a body's own swings with its weight over its feet ask for no catch step and take no hold (1), or do (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirBlowGive(TEXT("aedir.BlowGive"), 1, TEXT("A blow drains the hold over a moment, the hips sink and rise again, and a felled body gives way part after part (1), or the hold goes in one frame (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirNeckFirm(TEXT("aedir.NeckFirm"), 0, TEXT("The neck resists a blow: the head goes with it less, and comes back without swinging (1), or whips as before (0)."));
	TAutoConsoleVariable<int32> CVarAedirBlowCarry(TEXT("aedir.BlowCarry"), 0, TEXT("The part a blow lands on is carried a little along with it, by its speed (1), or only pushed as before (0)."));
	TAutoConsoleVariable<int32> CVarAedirBlowCarryLog(TEXT("aedir.BlowCarryLog"), 0, TEXT("Logs how far each struck part went along with the blow (1)."));
	TAutoConsoleVariable<float> CVarAedirHitSoftness(TEXT("aedir.HitSoftness"), 1.f, TEXT("How softly the whole body gives under a blow, and how slowly it comes back: 0 as before, 1 as set, up to 2."));
	float AedirHitSoftness() { return FMath::Clamp(CVarAedirHitSoftness.GetValueOnGameThread(), 0.f, 2.f); }
	// How much of the older, springy answer to a blow is left beside it.
	float AedirOldGiveShare() { return 1.f - FMath::Min(AedirHitSoftness(), 1.f); }
	TAutoConsoleVariable<int32> CVarAedirBlowGiveLog(TEXT("aedir.BlowGiveLog"), 0, TEXT("Logs every frame for three seconds after a blow the hold, the hips' height, the trunk's angle and the muscles left (1: the player, 2: everyone)."));
	TAutoConsoleVariable<int32> CVarAedirMortalSag(TEXT("aedir.MortalSag"), 1, TEXT("Mortally wounded and on both knees, the hold eases out and the body tips over by its own weight (1), or it is let go at once with a shove (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirStaggerTilt(TEXT("aedir.StaggerTilt"), 1, TEXT("Staggering or falling, the hips tip after the weight off the middle of the feet (1), or not (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirPressGetUp(TEXT("aedir.PressGetUp"), 0, TEXT("Getting up, a hand on a wound stays on it and the other one alone pushes (1), or both go to the ground (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirSoftTilt(TEXT("aedir.SoftTilt"), 0, TEXT("The hips' leans share one most, come and go softly and follow the feet left behind the hips (1), or stack up after the weight (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirBlowWobble(TEXT("aedir.BlowWobble"), 1, TEXT("Blows take the hold by how worn and dazed the body is, it comes back slowly after them, hard body blows double it over (1), or as before (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirGetUpOverFeet(TEXT("aedir.GetUpOverFeet"), 1, TEXT("Getting up, the hips rise only as the weight comes over the feet and the trunk leans over them (1), or as the steps have them (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirGetUpGather(TEXT("aedir.GetUpGather"), 1, TEXT("Getting up, the body gathers itself and a hand comes off its wound slowly (1), or at once (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirFallArmSprings(TEXT("aedir.FallArmSprings"), 1, TEXT("Falling and staggering, the arms keep their springs and the elbows are damped (1), or not (0, for comparing)."));
	TAutoConsoleVariable<float> CVarAedirPelvisJitterLog(TEXT("aedir.PelvisJitterLog"), 0.f, TEXT("Logs every this many seconds how much a standing body's hips shook: their motion above aedir.ShakeLogHz, RMS in cm/s and deg/s (0 off)."));
	TAutoConsoleVariable<int32> CVarAedirShakeLog(TEXT("aedir.ShakeLog"), 0, TEXT("Logs at the end of every stagger or fall how much each hand and foot shook: their motion above ShakeLogHz, RMS in cm/s and deg/s, and the jerk (1; 2 every frame too)."));
	TAutoConsoleVariable<float> CVarAedirShakeLogHz(TEXT("aedir.ShakeLogHz"), 6.f, TEXT("What the shake log counts as shaking: motion faster than this (Hz)."));
	TAutoConsoleVariable<int32> CVarAedirElbowStop(TEXT("aedir.ElbowStop"), 1, TEXT("Each elbow is kept inside a person's range of bend, never bent backwards (1), or left to the body's own joints (0, for comparing)."));
	TAutoConsoleVariable<int32> CVarAedirArmAngleLog(TEXT("aedir.ArmAngleLog"), 0, TEXT("Logs every frame an elbow, a shoulder or a wrist stands turned past a person's range, with what the body is doing (1), and every frame's angles as well (2)."));
	TAutoConsoleVariable<int32> CVarAedirHeadLog(TEXT("aedir.HeadLog"), 0, TEXT("Logs every frame the neck and the head against the chest, the face's head against the body's, and the head's turn against the chest's (1: while shaken, 2: always)."));
	TAutoConsoleVariable<int32> CVarAedirFaceAfterPhysics(TEXT("aedir.FaceAfterPhysics"), -1, TEXT("The face takes the body's bones after physics (1) or before it (0, as it was, for comparing); -1 as the creature has it."));
	TAutoConsoleVariable<int32> CVarAedirElbowLog(TEXT("aedir.ElbowLog"), 0, TEXT("Logs every frame a body staggers or falls how fast each elbow turns against its upper arm and how far a hand holding a hurt place is off it (1)."));
	TAutoConsoleVariable<int32> CVarAedirTiltLog(TEXT("aedir.TiltLog"), 0, TEXT("Logs every frame a body staggers or falls: where the weight is off the middle of its feet and how far its hips tip after it (1: everyone but the player, 2: everyone)."));
	TAutoConsoleVariable<int32> CVarAedirBalanceLog(TEXT("aedir.BalanceLog"), 0, TEXT("Logs every frame where the weight is over the ground against the support of the feet, how far outside it, what holds the hips and trunk, the catching steps and the fall (1: the player, 2: everyone)."));
	// How long after a blow the log follows the trunk and the head.
	constexpr float AedirPainLeanWatchSeconds = 0.5f;
	TAutoConsoleVariable<int32> CVarAedirPainLeanLog(TEXT("aedir.PainLeanLog"), 0, TEXT("Logs every blow that may bend the trunk toward the hurt side: the bone struck, how high it landed against the shoulders, the bend given, and how far the chest and the head went along the blow over the half second after it (1)."));
	TAutoConsoleVariable<int32> CVarAedirDownRest(TEXT("aedir.DownRest"), 0, TEXT("Lying awake and still, arms with nothing to do and the legs rest on the ground (1), or are held in the pose (0)."));
	TAutoConsoleVariable<int32> CVarAedirDownRestLog(TEXT("aedir.DownRestLog"), 0, TEXT("Logs, four times a second while the player is down, how high its elbows, hands, knees and feet are over the ground (1)."));
	TAutoConsoleVariable<int32> CVarAedirDownLegLog(TEXT("aedir.DownLegLog"), 0, TEXT("Logs, ten times a second while down, how fast the hips go up and how bent and how strong each leg is (1)."));
	TAutoConsoleVariable<int32> CVarAedirJointGuard(TEXT("aedir.JointGuard"), 1, TEXT("Elbows and knees bent the wrong way or far off to the side are turned back and their muscles pulled harder (1), logged too (2), or left (0)."));
	TAutoConsoleVariable<int32> CVarAedirArmTrapRelease(TEXT("aedir.ArmTrapRelease"), 1, TEXT("An arm caught far off its pose against its joint limits is put back on it (1) or left (0)."));
	// How fast a forearm and a hand can turn, in degrees a second: a hard swing turns the hand at about this much.
	constexpr float AedirForearmMaxSpinDegrees = 1100.f;
	constexpr float AedirHandMaxSpinDegrees = 1400.f;
	TAutoConsoleVariable<int32> CVarAedirArmSpinLimit(TEXT("aedir.ArmSpinLimit"), 1, TEXT("The forearms and hands turn no faster than a strong swing (1), or as fast as the physics flings them (0)."));
	// Held this far off its pose for this long, an arm is caught; after being put back it is left alone this long.
	constexpr float AedirArmTrapDegrees = 45.f;
	constexpr float AedirArmTrapCm = 25.f;
	constexpr float AedirArmTrapFarCm = 35.f;
	constexpr float AedirArmTrapStillCmPerSecond = 30.f;
	constexpr float AedirArmTrapSeconds = 0.35f;
	// Only a hand that has come to rest off its pose is caught; one still swinging round to it is left to get there.
	constexpr float AedirArmTrapStillRadPerSecond = 1.5f;
	constexpr float AedirArmTrapCooldownSeconds = 0.5f;
	TAutoConsoleVariable<float> CVarAedirArmHold(TEXT("aedir.ArmHold"), 0.5f, TEXT("How firmly the arms hold their pose, against the trunk's 1."));
	constexpr float BalanceTrunkMuscleShare = 1.f;
	// A standing body is never quite still: it drifts about its balance, more when tired or hurt.
	constexpr float BalanceSwayDegrees = 1.1f;
	constexpr float BalanceSwayTiredDegrees = 2.2f;
	constexpr float BalanceSwayHurtDegrees = 2.5f;
	constexpr float BalanceSwayRate = 0.32f;
	TAutoConsoleVariable<int32> CVarAedirActivePelvis(TEXT("aedir.ActivePelvis"), 1, TEXT("Hold the physical hips up by force (1) or move them with the pose (0)."));
	TAutoConsoleVariable<float> CVarAedirArmDamping(TEXT("aedir.ArmDamping"), 1.f, TEXT("Scale of the arm muscles' damping."));
	TAutoConsoleVariable<int32> CVarAedirBodyControl(TEXT("aedir.BodyControl"), -1, TEXT("The whole body on the engine's physics control: 1 on, 0 off (older motors), -1 as each body is set. Read when a body is made."));
	TAutoConsoleVariable<int32> CVarAedirPhysicalHips(TEXT("aedir.PhysicalHips"), -1, TEXT("Hips tied to the capsule by a motorised joint, limbs held by their joints: 1 on, 0 off, -1 as each body is set. Read when a body is made."));
	TAutoConsoleVariable<int32> CVarAedirHipVelocityTarget(TEXT("aedir.HipVelocityTarget"), 1, TEXT("The hip joint damps towards the capsule's own speed (1) or towards standing still against it (0)."));
	constexpr float HitReactionBoneImpulseScale = 0.1f;
	constexpr float HitReactionBoneImpulseMax = 2500.f;
	// Part of a blow goes on into the trunk, which turns away from it; the one who takes it feels it in the eyes as well.
	constexpr float HitReactionTrunkShare = 0.45f;
	constexpr float HitReactionHeadChestShare = 1.2f;
	constexpr float HitReactionHeadShare = 2.5f;
	constexpr float HitReactionViewDegreesPerJoule = 0.04f;
	constexpr float HitReactionViewMaxDegrees = 2.5f;
	// How much of its usual recovery a stumbling body manages while it tries to get its feet back under it.
	constexpr float StumbleCatchShare = 0.75f;
	constexpr float StumbleCatchTiredShare = 0.35f;
	constexpr float StumbleStaggerSeconds = 0.35f;
	// Below this balance a body steps to catch itself; every step that lands wins back this much of it, less when tired.
	constexpr float AedirStepCatchBelowBalance = 0.7f;
	// How much of its strength a living body keeps while it is down.
	constexpr float AedirLivingFallMotorShare = 0.15f;
	constexpr float AedirStepCatchGain = 0.16f;
	// After a teleport or the body put back in its pose, the weight is not judged for this long (counted in
	// frames of at most AedirToppleLongestFrameSeconds) and this many samples; a frame counts for no more than that.
	constexpr float AedirComDistrustSeconds = 1.f;
	// Going over is not judged for this long after a body is let into its physics.
	constexpr float AedirToppleSpawnSettleSeconds = 1.f;
	constexpr int32 AedirComDistrustSamples = 3;
	constexpr float AedirToppleLongestFrameSeconds = 1.f / 30.f;
	// Longer than this a frame is a hitch, and the hold counts it as no longer.
	constexpr float AedirHoldLongestFrameSeconds = 0.1f;
	// Further than this beyond its own speed in one frame, the body was moved there, not walked.
	constexpr float AedirComTeleportCm = 100.f;
	constexpr float AedirStepCatchTiredShare = 0.4f;
	constexpr float ComBalanceSampleIntervalSeconds = 0.1f;
	constexpr float ComBalanceGroundToleranceCm = 12.f;
	// A part of a weapon this far or further out from the hand holding it is the weapon, not the hand.
	constexpr float AedirHeldContactFromHandCm = 9.f;
	constexpr float ComBalanceTraceUpCm = 20.f;
	constexpr float ComBalanceTraceDownCm = 40.f;
	constexpr float ComBalanceHeelOffsetCm = 6.f;
	constexpr float ComBalanceToeOffsetCm = 6.f;
	constexpr float ComBalanceFootHalfWidthCm = 4.5f;
	// The weight past the edge of the feet is a fall begun: the balance goes the faster the further, all of it within a
	// third of a second at ComBalanceFullLossMarginCm past; from ComBalanceRecoveryMarginCm past the feet hurry after it.
	constexpr float ComBalanceFullLossMarginCm = 10.f;
	constexpr float ComBalanceMaxLossPerSecond = 3.f;
	constexpr float ComBalanceRecoveryMarginCm = -1.f;
	constexpr float ComBalanceSteadyBalance = 0.9f;
	constexpr float ComBalanceStaticAllowanceCm = 2.f;
	constexpr float ComBalanceBendingLowerCm = 5.f;
	constexpr float ComBalanceMovingSpeedRef = 300.f;
	constexpr float ComBalanceMovingAllowanceCm = 30.f;
	constexpr float ComBalanceReflexRangeCm = 220.f;
	constexpr float ComBalanceReflexFallSpeed = 350.f;
	constexpr float ComBalanceReflexRagdollSeconds = 0.4f;
	constexpr float ComBalanceReflexForwardCm = 25.f;
	constexpr float ComBalanceReflexInterpSpeed = 10.f;
	constexpr float ComBalanceReflexFallDamageReduction = 0.25f;

	// Cross product of (A - Origin) and (B - Origin). Positive when B is counter-clockwise from A around Origin.
	double ComBalanceCross(const FVector2D& Origin, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D OriginToA = A - Origin;
		const FVector2D OriginToB = B - Origin;
		return OriginToA.X * OriginToB.Y - OriginToA.Y * OriginToB.X;
	}

	double ComBalanceDistanceToSegment(const FVector2D& Point, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D Edge = B - A;
		const double LengthSquared = Edge.SizeSquared();
		if (LengthSquared <= UE_SMALL_NUMBER)
		{
			return (Point - A).Size();
		}

		const double T = FMath::Clamp(FVector2D::DotProduct(Point - A, Edge) / LengthSquared, 0.0, 1.0);
		return (Point - (A + Edge * T)).Size();
	}

	float HitReactionZoneEnergyRef(EAedirBodyZone Zone)
	{
		switch (Zone)
		{
		case EAedirBodyZone::Head: return 90.f;
		case EAedirBodyZone::Torso: return 230.f;
		case EAedirBodyZone::Arm: return 400.f;
		case EAedirBodyZone::Leg: return 300.f;
		default: checkNoEntry(); return 60.f;
		}
	}
}

UAedirBalanceComponent::UAedirBalanceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
	SetIsReplicatedByDefault(true);

	// Hip height, back, trunk, hip bend, knee bend, back bow, arm raise, elbow bend, hands, legs, seconds.
	const auto Step = [](float HipHeight, float HipBack, float Trunk, float HipBend, float KneeBend, float BackBow, float ArmRaise, float ElbowBend, float Hands, float Legs, float Seconds)
	{
		FAedirGetUpStage Stage;
		Stage.HipHeightCm = HipHeight;
		Stage.HipBackCm = HipBack;
		Stage.TrunkDegrees = Trunk;
		Stage.HipBend = HipBend;
		Stage.KneeBend = KneeBend;
		Stage.BackBow = BackBow;
		Stage.ArmRaise = ArmRaise;
		Stage.ElbowBend = ElbowBend;
		Stage.Hands = Hands;
		Stage.Legs = Legs;
		Stage.Seconds = Seconds;
		return Stage;
	};
	// Face down: lying; on the hands and knees, the back flat; sat back on the heels with the trunk upright; crouched up
	// off the knees onto the feet, the trunk leant forward to keep the weight over them; up over the feet. The hips are
	// where the legs can have them: the knees held 22 cm back, a thigh 45 cm long. Sat on the heels 33 cm up they are 36 cm
	// behind the knees (asked for over the knees, as they were, the hips stayed 25 cm forward of it and the trunk leant
	// forward on them), and the feet are then under them: from there the body stands up where its feet are, the hips never
	// carried on over ground the feet are not under (put down a thigh ahead from one knee, the forward foot could not be
	// brought out from under the seat, and the body was hauled up over feet left 40 cm behind it).
	FrontGetUpStages = {
		Step(13.f, 0.f, 0.f, 10.f, 10.f, 0.f, 20.f, 40.f, 1.f, 0.f, 0.f),
		Step(50.f, 0.f, 0.f, 90.f, 90.f, 0.f, 80.f, 5.f, 1.f, 1.f, 1.1f),
		Step(33.f, 58.f, 95.f, 85.f, 150.f, -5.f, 10.f, 30.f, 0.f, 1.f, 1.2f),
		Step(46.f, 62.f, 60.f, 110.f, 125.f, 10.f, 10.f, 30.f, 0.f, 0.f, 1.f),
		Step(88.f, 60.f, 90.f, 10.f, 10.f, 0.f, 0.f, 10.f, 0.f, 0.f, 1.3f),
	};
	// On the back: lying; the belly tightened, back and head a little up on the hands, the feet drawn in; sat up on the
	// ground, the hips still down, the feet in; leant forward over the feet, the hips only now off the ground and right over
	// the feet (held 34 cm back: 4 cm short of them the step waited on the hips, crouched, for up to 0.6 s); up.
	BackGetUpStages = {
		Step(12.f, 0.f, 0.f, 10.f, 10.f, 0.f, -10.f, 10.f, 1.f, 0.f, 0.f),
		Step(14.f, 0.f, 30.f, 75.f, 115.f, 25.f, -30.f, 10.f, 1.f, 1.f, 1.f),
		Step(15.f, 8.f, 80.f, 100.f, 130.f, 20.f, -10.f, 10.f, 0.7f, 1.f, 1.f),
		Step(40.f, 36.f, 108.f, 115.f, 135.f, 15.f, 30.f, 30.f, 0.f, 1.f, 1.f),
		Step(88.f, 36.f, 90.f, 10.f, 10.f, 0.f, 0.f, 10.f, 0.f, 0.f, 1.1f),
	};
}

void UAedirBalanceComponent::WidenKnees()
{
	const UPhysicsAsset* Asset = BodyMesh ? BodyMesh->GetPhysicsAsset() : nullptr;
	if (!Asset || KneeExtraBendDegrees <= 0.f)
	{
		return;
	}
	const bool bFromAsset = CVarAedirKneesFromAsset.GetValueOnGameThread() != 0;
	for (int32 Index = 0; Index < BodyMesh->Constraints.Num() && Index < Asset->ConstraintSetup.Num(); ++Index)
	{
		FConstraintInstance* Joint = BodyMesh->Constraints[Index];
		const UPhysicsConstraintTemplate* Made = Asset->ConstraintSetup[Index];
		if (!Joint || !Made || !Joint->JointName.ToString().StartsWith(TEXT("calf")))
		{
			continue;
		}
		// The knee bends about the joint's twist, within a range set off towards the bend. The range is widened by half the
		// extra and its middle turned that much further into the bend: the straight end stays where it was, so the knee bends
		// no further backwards, and the bent end goes the whole extra further.
		const float Shift = KneeExtraBendDegrees * 0.5f;
		const FQuat AssetTurn = Made->DefaultInstance.GetRefFrame(EConstraintFrame::Frame1).GetRotation();
		FTransform Frame = Joint->GetRefFrame(EConstraintFrame::Frame1);
		const float TurnedBefore = FMath::RadiansToDegrees(static_cast<float>(AssetTurn.AngularDistance(Frame.GetRotation())));
		const float HalfBefore = Joint->GetAngularTwistLimit();
		const FQuat Turn(FVector::XAxisVector, FMath::DegreesToRadians(Shift * KneeBendTwistSign));
		if (bFromAsset)
		{
			// Always from the asset's own frame and range: the limits are given back to the joints when the body goes down but
			// the turn of the frame is not, so turned on from where it was at every fall the knees could straighten less and less.
			const float Half = Made->DefaultInstance.GetAngularTwistLimit() + Shift;
			Frame.SetRotation(AssetTurn * Turn);
			Joint->SetRefFrame(EConstraintFrame::Frame1, Frame);
			Joint->SetAngularTwistLimit(Joint->GetAngularTwistMotion(), Half);
			if (LooseJointLimits.IsValidIndex(Index))
			{
				LooseJointLimits[Index].TwistLimit.TwistLimitDegrees = Half;
			}
		}
		else
		{
			if (KneeAssetTwistHalf > 0.f && HalfBefore > KneeAssetTwistHalf + 0.5f)
			{
				continue;
			}
			KneeAssetTwistHalf = HalfBefore;
			Frame.SetRotation(Frame.GetRotation() * Turn);
			Joint->SetRefFrame(EConstraintFrame::Frame1, Frame);
			Joint->SetAngularTwistLimit(Joint->GetAngularTwistMotion(), HalfBefore + Shift);
		}
		UE_LOG(LogAedir, Log, TEXT("[Knee] %s's %s: twist range %.0f either way, now %.0f; its frame was turned %.0f deg from the asset's, now %.0f"), *GetNameSafe(GetOwner()), *Joint->JointName.ToString(), HalfBefore, Joint->GetAngularTwistLimit(), TurnedBefore,
			FMath::RadiansToDegrees(static_cast<float>(AssetTurn.AngularDistance(Joint->GetRefFrame(EConstraintFrame::Frame1).GetRotation()))));
	}
}

void UAedirBalanceComponent::BeginPlay()
{
	Super::BeginPlay();

	// Each body sways its own way, but the same body the same way every time, so a blow on it falls out alike run after run.
	SwaySeed = static_cast<float>(GetTypeHash(GetNameSafe(GetOwner())) % 10000u) * 0.01f;
	CharacterOwner = Cast<ACharacter>(GetOwner());
	if (!CharacterOwner)
	{
		return;
	}

	BodyMesh = CharacterOwner->GetMesh();
	BodyCapsule = CharacterOwner->GetCapsuleComponent();
	if (!BodyMesh || !BodyCapsule)
	{
		return;
	}

	BodyMesh->SetAllBodiesBelowSimulatePhysics(PelvisBoneName, true, true);
	BodyMesh->SetAllBodiesPhysicsBlendWeight(1.f);
	WidenKnees();
	// Which way the face looks from the head bone: the body faces along the mesh's +Y in its rest pose.
	if (const USkeletalMesh* FaceModel = BodyMesh->GetSkeletalMeshAsset())
	{
		const int32 HeadIndex = FaceModel->GetRefSkeleton().FindBoneIndex(HeadBoneName);
		if (HeadIndex != INDEX_NONE)
		{
			HoistFaceLocal = FAnimationRuntime::GetComponentSpaceTransformRefPose(FaceModel->GetRefSkeleton(), HeadIndex).GetRotation().UnrotateVector(FVector(0.f, 1.f, 0.f)).GetSafeNormal();
		}
	}
	MeshRestRelative = BodyMesh->GetRelativeTransform();
	MeshRelativeAtFall = MeshRestRelative;
	SpawnPosedLeft = SpawnPosedSeconds;
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	BodyMesh->SetNotifyRigidBodyCollision(true);
	ApplyBodyContacts(false);
	FitJointsToSkeleton();
	ApplyJointLimits(false);
	ApplyLegPhysics(false);
	BodyMesh->OnComponentHit.AddDynamic(this, &UAedirBalanceComponent::OnMeshHit);

	BodyCapsule->SetNotifyRigidBodyCollision(true);
	BodyCapsule->OnComponentHit.AddDynamic(this, &UAedirBalanceComponent::OnCapsuleHit);

	PelvisRestHeight = static_cast<float>(BodyMesh->GetBoneLocation(PelvisBoneName, EBoneSpaces::ComponentSpace).Z);
	ChestAboveHips = BodyMesh->GetBoneIndex(TEXT("spine_05")) != INDEX_NONE ? static_cast<float>(BodyMesh->GetBoneLocation(TEXT("spine_05"), EBoneSpaces::ComponentSpace).Z) - PelvisRestHeight : 40.f;

	if (FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName))
	{
		Pelvis->SetInstanceSimulatePhysics(false);
	}

	FTimerHandle DiagnosticsTimer;
	GetWorld()->GetTimerManager().SetTimer(DiagnosticsTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		if (!BodyMesh)
		{
			return;
		}
		int32 SimulatingBodies = 0;
		for (const FBodyInstance* Body : BodyMesh->Bodies)
		{
			if (Body && Body->IsInstanceSimulatingPhysics())
			{
				++SimulatingBodies;
			}
		}
		UE_LOG(LogAedir, Log, TEXT("Balance diagnostics: physics asset %s, %d bodies, %d simulating, pelvis body %s."),
			BodyMesh->GetPhysicsAsset() ? *BodyMesh->GetPhysicsAsset()->GetName() : TEXT("none"), BodyMesh->Bodies.Num(), SimulatingBodies,
			BodyMesh->GetBodyInstance(PelvisBoneName) ? TEXT("found") : TEXT("missing"));
	}), 1.5f, false);
}

void UAedirBalanceComponent::KeepHeadOnNeck(float DeltaTime)
{
	// A blow or a fall can throw the head past where a neck turns, and from there its muscles pull it on round the short way,
	// backwards, where the joint holds it: a head standing that far from its neck for a moment is set back on it, as it
	// sits in the pose, at rest.
	FBodyInstance* Head = BodyMesh->GetBodyInstance(TEXT("head"));
	const FName NeckName = BodyMesh->GetParentBone(TEXT("head"));
	if (bIsRagdoll || IsGettingUp() || !Head || !Head->IsInstanceSimulatingPhysics() || NeckName.IsNone())
	{
		HeadTwistedSeconds = 0.f;
		return;
	}
	const FQuat NeckWorld = BodyMesh->GetBoneQuaternion(NeckName);
	const FQuat HeadWorld = Head->GetUnrealWorldTransform().GetRotation();
	const int32 HeadIndex = BodyMesh->GetBoneIndex(TEXT("head"));
	const FReferenceSkeleton& Skeleton = BodyMesh->GetSkeletalMeshAsset()->GetRefSkeleton();
	const FQuat RestInNeck = Skeleton.GetRefBonePose()[HeadIndex].GetRotation();
	const float Off = FMath::RadiansToDegrees(static_cast<float>((NeckWorld.Inverse() * HeadWorld).AngularDistance(RestInNeck)));
	HeadTwistedSeconds = Off > AedirHeadTwistedDegrees ? HeadTwistedSeconds + DeltaTime : 0.f;
	if (HeadTwistedSeconds >= AedirHeadTwistedSeconds)
	{
		HeadTwistedSeconds = 0.f;
		FTransform Placed = Head->GetUnrealWorldTransform();
		Placed.SetRotation(NeckWorld * RestInNeck);
		Placed.SetScale3D(FVector::OneVector);
		Head->SetBodyTransform(Placed, ETeleportType::TeleportPhysics);
		Head->SetAngularVelocityInRadians(FVector::ZeroVector, false);
		UE_LOG(LogAedir, Log, TEXT("[Head] %s's head stood %.0f degrees off its neck and is set back on it."), *GetNameSafe(GetOwner()), Off);
	}
}

void UAedirBalanceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!CharacterOwner || !BodyMesh || !BodyCapsule)
	{
		return;
	}
	// The free camera holds the physics still: a push given now would only be kept, with every other until it goes on, and all
	// of them thrown into the body at once then.
	if (GetWorld() && !GetWorld()->bShouldSimulatePhysics)
	{
		// When it goes on the bodies are put back where they were and their first readings are not where the weight is
		// going: the capture point waits a moment.
		CaptureSettleLeft = CaptureAfterPauseSeconds;
		CaptureHoldShift = FVector::ZeroVector;
		return;
	}
	CaptureSettleLeft = FMath::Max(CaptureSettleLeft - DeltaTime, 0.f);
	// Looked up until found, then kept: the console variables live as long as the program once they are made.
	static IConsoleVariable* FreeJointVar = nullptr;
	static IConsoleVariable* WideArmJointsVar = nullptr;
	if (!FreeJointVar)
	{
		FreeJointVar = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.DevFreeJoint"));
	}
	if (!WideArmJointsVar)
	{
		WideArmJointsVar = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.WideArmJoints"));
	}
	if (IConsoleVariable* FreeJoint = FreeJointVar)
	{
		const FString JointSetting = FreeJoint->GetString() + (WideArmJointsVar ? WideArmJointsVar->GetString() : FString());
		if (JointSetting != AppliedFreeJoint)
		{
			AppliedFreeJoint = JointSetting;
			ApplyJointLimits(false);
		}
	}

	// The engine lets a mesh go from what it is attached to whenever its root part starts simulating, as the hips of a fully
	// physical body do: up on its feet the mesh is put straight back on the capsule where it sat, the bodies staying put.
	if (BodyControl && !bIsRagdoll && BodyMesh->GetAttachParent() != BodyCapsule)
	{
		PutMeshOnCapsule();
	}

	// Joints are laid out at the scale the physics was made at, and a race or growing strength changes that: the limbs would stay their old length.
	const float MeshScale = static_cast<float>(BodyMesh->GetComponentScale().X);
	if (!bIsRagdoll && !FMath::IsNearlyEqual(MeshScale, PhysicsShapeScale, AedirPhysicsRescaleStep))
	{
		UE_LOG(LogAedir, Verbose, TEXT("[Body] %s reshaped: scale %.3f, was %.3f, relative %s, actor %s, capsule %s, mode %d, parent %s."), *GetNameSafe(GetOwner()), MeshScale, PhysicsShapeScale, *BodyMesh->GetRelativeTransform().ToString(), *CharacterOwner->GetActorScale3D().ToCompactString(),
			*BodyCapsule->GetComponentScale().ToCompactString(), static_cast<int32>(BodyMesh->PhysicsTransformUpdateMode), *GetNameSafe(BodyMesh->GetAttachParent()));
		PhysicsShapeScale = MeshScale;
		ReshapeBodyPhysics();
	}

	KeepHeadOnNeck(DeltaTime);
	UpdateMortalWound(DeltaTime);
	WatchFall(DeltaTime);
	WatchRisingFeet(DeltaTime);
	SettleRagdollEntry(DeltaTime);
	ForgetThingsSteppedOff();

	// The muscles pull towards the pose, so they start once a body spawned in mid-game has one.
	if (!MotorComponent && !BodyControl && !BodyMesh->GetEditableComponentSpaceTransforms().IsEmpty())
	{
		SetupMotors();
	}

	// Moved further in a frame than it could go, by a teleport or a respawn, the weight read off the body until it has
	// caught up is not where it stands.
	const FVector ActorNow = CharacterOwner->GetActorLocation();
	if (bComActorSeen && FVector::DistSquared(ActorNow, ComActorLast) > FMath::Square(AedirComTeleportCm + static_cast<float>(CharacterOwner->GetVelocity().Size()) * DeltaTime))
	{
		DistrustCenterOfMass();
		// The feet planted where it was are no feet to fall off: they are set down anew under the body, and it stands.
		JumpArriveLeft = JumpArriveSeconds;
		if (UAedirGaitComponent* Gait = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirGaitComponent>() : nullptr; Gait && !bIsRagdoll && !IsGettingUp())
		{
			Gait->ResetFooting();
		}
	}
	else
	{
		JumpArriveLeft = FMath::Max(JumpArriveLeft - DeltaTime, 0.f);
	}
	ComActorLast = ActorNow;
	bComActorSeen = true;
	ComDistrustSeconds = FMath::Max(ComDistrustSeconds - FMath::Min(DeltaTime, AedirToppleLongestFrameSeconds), 0.f);

	ComSampleTimer -= DeltaTime;
	const bool bComCadence = ComSampleTimer <= 0.f;
	if (bComCadence)
	{
		ComSampleTimer = ComBalanceSampleIntervalSeconds;
	}
	SampleCenterOfMass(DeltaTime, bComCadence);
	if (bComCadence)
	{
		SampleProtectiveReflex();
	}
	SmoothProtectiveReflex(DeltaTime);

	StepBalance(DeltaTime);
	if (IsAuthoritative())
	{
		UpdateUnderWorld(DeltaTime);
		UpdateBodyPush(DeltaTime);
	}

	PendingToppleLeft -= DeltaTime;
	if (!PendingTopple.IsZero() && --PendingToppleFrames < 0 && PendingToppleLeft <= 0.f)
	{
		if (bIsRagdoll || bFelled)
		{
			ApplyTopple(PendingTopple);
		}
		PendingTopple = FVector::ZeroVector;
	}
	// For the hit log: a lying body thrown up into the air, and how long the frame was.
	static const IConsoleVariable* LeapLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (bIsRagdoll && LeapLog && LeapLog->GetInt() != 0)
	{
		for (const FBodyInstance* Body : BodyMesh->Bodies)
		{
			if (Body && Body->IsInstanceSimulatingPhysics() && Body->GetUnrealWorldVelocity().Z > 300.f)
			{
				UE_LOG(LogAedir, Log, TEXT("[Leap] %s %s goes up at %.0f cm/s, frame %.4f s, dilation %.4f"), *GetNameSafe(GetOwner()), *Body->BodySetup->BoneName.ToString(), Body->GetUnrealWorldVelocity().Z, DeltaTime, GetWorld()->GetWorldSettings()->TimeDilation);
				break;
			}
		}
	}
	WatchPartImpacts();
	WatchKnock(DeltaTime);
	UpdateHoist(DeltaTime);
	UpdateFaint(DeltaTime);
	LookWhileDown();
	UpdateKickLegContacts();
	HoistSettleLeft = FMath::Max(HoistSettleLeft - DeltaTime, 0.f);
	UpdateSettle(DeltaTime);
	UpdateGetUp(DeltaTime);
	UpdatePelvisLean(DeltaTime);
	UpdateStumbleWalk(DeltaTime);
	UpdateCapsuleFollow(DeltaTime);
	// Just laid down on purpose, the muscles still let the body down the last of the way: every part is slowed against
	// where it goes, less and less over LieSettleSeconds, so it settles rather than drops flat.
	if (LieSettleLeft > 0.f && bIsRagdoll && BodyMesh && DeltaTime > 0.f)
	{
		const float Share = LieSettleLeft / FMath::Max(LieSettleSeconds, 0.05f);
		const float Keep = FMath::Exp(-LieSettleSlowPerSecond * Share * DeltaTime);
		for (FBodyInstance* Piece : BodyMesh->Bodies)
		{
			if (Piece && Piece->IsInstanceSimulatingPhysics())
			{
				Piece->SetLinearVelocity(Piece->GetUnrealWorldVelocity() * Keep, false);
				Piece->SetAngularVelocityInRadians(Piece->GetUnrealWorldAngularVelocityInRadians() * Keep, false);
			}
		}
	}
	const bool bWasSettling = LieSettleLeft > 0.f;
	LieSettleLeft = bIsRagdoll ? FMath::Max(LieSettleLeft - DeltaTime, 0.f) : 0.f;
	// Settling, the joints narrow to a lying body's room step by step.
	if (bWasSettling && LieSettleLeft > 0.f && bIsRagdoll && (LieLimitStepLeft -= DeltaTime) <= 0.f)
	{
		LieLimitStepLeft = LieLimitStepSeconds;
		ApplyJointLimits(true);
	}
	// Settled, the legs meet the ground and the body as any lying body's do.
	if (bWasSettling && LieSettleLeft <= 0.f && bIsRagdoll)
	{
		ApplyBodyContacts(true);
		ApplyJointLimits(true);
	}
	LogBalanceFrame(DeltaTime);
	LogHold();
	LogLag();
	LogBlowGive();
	KeepNeckInRange(DeltaTime);
	WatchBlowCarry();
	UpdatePendingPushes(DeltaTime);
	StepSoftBlow(DeltaTime);
	UpdateHitSway(DeltaTime);
	DampElbows(DeltaTime);
	StopElbows(DeltaTime);
	LogShake(DeltaTime);
	UpdateBlowTiltWatches(DeltaTime);
	UpdateMotors(DeltaTime, false);
	SpawnAge += DeltaTime;
	if (SpawnPosedLeft > 0.f)
	{
		SpawnPosedLeft = FMath::Max(SpawnPosedLeft - DeltaTime, 0.f);
		UE_CLOG(SpawnPosedLeft <= 0.f, LogAedir, Log, TEXT("[Spawn] %s is let into its physics, standing in its pose."), *GetNameSafe(GetOwner()));
	}
	UpdatePosedArms();
	UpdateArmTraps(DeltaTime);
	UpdateJointGuard(DeltaTime);
	if (CVarAedirDownLegLog.GetValueOnGameThread() != 0 && bIsRagdoll && BodyMesh && GFrameCounter % 6 == 0)
	{
		const FBodyInstance* Hips = BodyMesh->GetBodyInstance(TEXT("pelvis"));
		const auto Knee = [this](const TCHAR* Thigh, const TCHAR* Calf, const TCHAR* Foot)
		{
			const FVector A = BodyMesh->GetBoneLocation(Thigh);
			const FVector B = BodyMesh->GetBoneLocation(Calf);
			const FVector C = BodyMesh->GetBoneLocation(Foot);
			return 180.f - FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct((A - B).GetSafeNormal(), (C - B).GetSafeNormal())), -1.f, 1.f)));
		};
		UE_LOG(LogAedir, Log, TEXT("[DownLeg] %s hips up %.0f cm/s at %.0f cm; knees bent %.0f / %.0f deg; leg motors %.2f / %.2f, body %.2f"), *GetNameSafe(GetOwner()), Hips ? Hips->GetUnrealWorldVelocity().Z : 0.0,
			Hips ? Hips->GetUnrealWorldTransform().GetLocation().Z : 0.0, Knee(TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l")), Knee(TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r")), AppliedMotorStrength[3], AppliedMotorStrength[4], AppliedMotorStrength[0]);
	}
	LimitArmSpin();
	UpdateLegBlend(DeltaTime);

	if (!bIsRagdoll && BodyControl)
	{
		UpdateBodyControl(DeltaTime);
	}
	else if (BodyControl && BodyControl->IsReady())
	{
		// Down, the muscles still follow what the body is: killed or knocked senseless on the ground it goes slack there.
		UpdateDownMuscles(DeltaTime);
	}
	else if (!bIsRagdoll)
	{
		if (bActivePelvis && CVarAedirActivePelvis.GetValueOnGameThread() != 0)
		{
			HoldPelvis(DeltaTime);
		}
		else
		{
			DrivePelvis();
		}
	}
	LastVelocity = CharacterOwner->GetVelocity();
}

float UAedirBalanceComponent::GetUprightStrength() const
{
	const UAedirStatsComponent* Stats = FindStats();
	if (bIsRagdoll || (Stats && (Stats->IsDead() || Stats->IsDying())))
	{
		return 0.f;
	}
	const float Stamina = Stats ? FMath::Clamp(Stats->GetStaminaFraction(), 0.f, 1.f) : 1.f;
	const float Health = Stats ? FMath::Clamp(Stats->GetHealth() / FMath::Max(Stats->GetMaxHealth(), 1.f), 0.f, 1.f) : 1.f;
	const float Strong = Stats ? FMath::Clamp(Stats->Strength / FMath::Max(UprightStrengthRef, 1.f), static_cast<float>(UprightStrengthShareMinMax.X), static_cast<float>(UprightStrengthShareMinMax.Y)) : 1.f;
	// The less breath it has left, all the way from full to none, the weaker it stands and holds its trunk.
	return Strong * FMath::Lerp(UprightExhaustedShare, 1.f, Stamina) * FMath::Lerp(UprightDyingShare, 1.f, Health) * GetBloodStrength()
		* (1.f - 0.5f * GetDazeFactor()) * FMath::Lerp(1.f, GetUpMuscleShare, GetGetUpShare())
		* (IsGettingUp() ? FMath::Lerp(GetUpWeakMuscleShare, 1.f, GetUpLift) : 1.f) * MortalHoldShare;
}

namespace
{
	// How far a body that has given up is down on its knees, 0 to 1.
	float AedirKneelShare(const ACharacter* Character)
	{
		const AAedirCreature* Creature = Cast<AAedirCreature>(Character);
		return Creature && Creature->Gesture ? Creature->Gesture->GetKneelShare() : 0.f;
	}
}

bool UAedirBalanceComponent::IsMortalSagOn()
{
	return CVarAedirMortalSag.GetValueOnGameThread() != 0;
}

void UAedirBalanceComponent::UpdateMortalWound(float DeltaTime)
{
	static IConsoleVariable* MortalLog = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.MortalLog"), 0, TEXT("Log a mortally wounded body's stage, blood, hold and the hands on the wound twice a second (1), or every frame with the trunk's turning speed (2)."));
	AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const UAedirStatsComponent* Stats = FindStats();
	const UAedirWoundComponent* Wounds = Creature ? Creature->Wounds.Get() : nullptr;
	const UWorld* World = GetWorld();
	const FAedirWound* Found = nullptr;
	if (bMortalWounds && Creature && Wounds && Stats && World && !Stats->IsDead())
	{
		const AGameStateBase* GameState = World->GetGameState();
		const double Now = GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
		for (const FAedirWound& Wound : Wounds->ActiveWounds)
		{
			// A cut or a stab through the skin into the muscle, on a place where the great vessels or the bowels lie, still
			// bleeding: the throat and the belly (MortalWoundBones). A limb listed in MortalRootBones counts only up by the trunk.
			if ((Wound.Type != EAedirWoundType::Cut && Wound.Type != EAedirWoundType::Puncture) || Wound.GetSeverity() < MortalCutLeastSeverity
				|| (!Wound.bToBone && Wound.GetDeepShare() < MortalCutDeepShareMin) || !MortalWoundBones.Contains(Wound.Bone)
				|| (MortalRootBones.Contains(Wound.Bone) && FMath::Abs(Wound.Offset.X) > MortalRootReachCm)
				|| UAedirWoundComponent::ComputeBleedRate(Wound.Type, Wound.GetSeverity(), static_cast<float>(Now - Wound.StartServerTime)) <= 0.f)
			{
				continue;
			}
			if (Wound.Id == MortalWoundId)
			{
				Found = &Wound;
				break;
			}
			if (!Found || Wound.GetSeverity() > Found->GetSeverity())
			{
				Found = &Wound;
			}
		}
	}
	if (!Found)
	{
		if (MortalWoundId != INDEX_NONE)
		{
			UE_LOG(LogAedir, Log, TEXT("[Mortal] %s's mortal wound has stopped bleeding%s."), *GetNameSafe(GetOwner()), Stats && Stats->IsDead() ? TEXT(": it is dead") : TEXT(""));
		}
		MortalWoundId = INDEX_NONE;
		MortalStage = 0;
		MortalStageFor = 0.f;
		MortalSag = 0.f;
		MortalSagFullFor = 0.f;
		bMortalLetGo = false;
		MortalHoldShare = FMath::FInterpConstantTo(MortalHoldShare, 1.f, DeltaTime, MortalHoldEaseRate);
		SetMortalInputOff(false);
		SetMortalCrouchOff(false);
		return;
	}
	if (Found->Id != MortalWoundId)
	{
		const bool bFirst = MortalWoundId == INDEX_NONE;
		MortalWoundId = Found->Id;
		if (BodyMesh && BodyMesh->GetBoneIndex(Found->Bone) != INDEX_NONE && CharacterOwner)
		{
			const FVector At = BodyMesh->GetBoneTransform(BodyMesh->GetBoneIndex(Found->Bone)).TransformPosition(Found->Offset);
			const double Across = FVector::DotProduct(At - BodyMesh->GetBoneLocation(PelvisBoneName), CharacterOwner->GetActorRightVector());
			MortalSide = Across < 0.0 ? -1.f : 1.f;
		}
		if (bFirst)
		{
			MortalStage = 1;
			MortalStageFor = 0.f;
		}
		UE_LOG(LogAedir, Log, TEXT("[Mortal] %s is cut mortally on %s (severity %.2f, %.0f%% deep%s, on its %s side), its blood at %.0f%%: it lets go of what it holds and presses both hands to the wound."),
			*GetNameSafe(GetOwner()), *Found->Bone.ToString(), Found->GetSeverity(), Found->GetDeepShare() * 100.f, Found->bToBone ? TEXT(", to the bone") : TEXT(""), MortalSide < 0.f ? TEXT("left") : TEXT("right"), Stats->GetBloodFraction() * 100.f);
	}
	// What it holds falls from its hands.
	if (!bMortalLetGo && IsAuthoritative())
	{
		bMortalLetGo = true;
		if (Creature->Interaction)
		{
			Creature->Interaction->DropHeld(EAedirHand::Right);
			Creature->Interaction->DropHeld(EAedirHand::Left);
		}
	}
	// An NPC gives up the fight once it is that far gone: at once by default.
	if (bMortalNpcGivesUp && MortalStage >= MortalNpcGivesUpStage && IsAuthoritative() && !Creature->IsPlayerControlled() && Creature->Gesture && Creature->Gesture->WillGiveUp() && !Creature->Gesture->IsSurrendering())
	{
		Creature->Gesture->SetSurrendering(true);
	}
	// The stage the blood left has it at, one stage at a time, each held a while.
	const float Blood = Stats->GetBloodFraction();
	const int32 Wanted = Blood <= MortalSideBloodShare ? 5 : Blood <= MortalBothKneesBloodShare ? 4 : Blood <= MortalOneKneeBloodShare ? 3 : Blood <= MortalBendBloodShare ? 2 : 1;
	MortalStageFor += DeltaTime;
	if (Wanted > MortalStage && MortalStageFor >= MortalStageLeastSeconds && !bIsRagdoll)
	{
		static const TCHAR* const StageNames[] = { TEXT("none"), TEXT("staggers"), TEXT("bends over the wound"), TEXT("sinks onto one knee"), TEXT("sinks onto both knees"), TEXT("goes down on its side") };
		++MortalStage;
		MortalStageFor = 0.f;
		UE_LOG(LogAedir, Log, TEXT("[Mortal] %s %s, its blood at %.0f%%, the wound pressed %.2f."), *GetNameSafe(GetOwner()), StageNames[MortalStage], Blood * 100.f, GetWoundPressShare(static_cast<uint8>(MortalWoundId)));
		if (MortalStage == 3 && CharacterOwner && CharacterOwner->GetCharacterMovement())
		{
			CharacterOwner->GetCharacterMovement()->StopMovementImmediately();
		}
	}
	// Its strength goes with its blood: most of it kept staggering, the least on its knees.
	const float Weak = FMath::Clamp((static_cast<float>(MortalStage) - 1.f) / 3.f, 0.f, 1.f);
	MortalHoldShare = FMath::FInterpConstantTo(MortalHoldShare, FMath::Lerp(static_cast<float>(MortalHoldShareMinMax.Y), static_cast<float>(MortalHoldShareMinMax.X), Weak), DeltaTime, MortalHoldEaseRate);
	// Going down from its knees, the hold of the hips and the waist's muscle ease out together.
	if (IsMortalSagOn() && MortalStage >= 5 && !bIsRagdoll && !IsGettingUp())
	{
		const float Left = FMath::Clamp(Blood / FMath::Max(MortalSideBloodShare, 0.01f), 0.f, 1.f);
		const float Seconds = FMath::Max(FMath::Lerp(static_cast<float>(MortalSagSecondsMinMax.X), static_cast<float>(MortalSagSecondsMinMax.Y), Left), 0.1f);
		MortalSag = FMath::Min(MortalSag + DeltaTime / Seconds, 1.f);
		MortalSagFullFor = MortalSag >= 1.f ? MortalSagFullFor + DeltaTime : 0.f;
	}
	else
	{
		MortalSag = 0.f;
		MortalSagFullFor = 0.f;
	}
	SetMortalInputOff(MortalStage >= 3);
	SetMortalCrouchOff(true);
	// On its feet it only staggers: no running off (or at anyone) with the wound held.
	if (UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr; Movement && !bIsRagdoll && Movement->IsMovingOnGround())
	{
		const double Speed = Movement->Velocity.Size2D();
		if (Speed > MortalMostWalkSpeed)
		{
			const double Keep = MortalMostWalkSpeed / Speed;
			Movement->Velocity.X *= Keep;
			Movement->Velocity.Y *= Keep;
		}
	}
	if (MortalLog && MortalLog->GetInt() != 0 && World->GetTimeSeconds() >= NextMortalLogTime && BodyMesh && BodyCapsule)
	{
		NextMortalLogTime = World->GetTimeSeconds() + (MortalLog->GetInt() >= 2 ? 0.0 : 0.5);
		if (MortalLog->GetInt() >= 2)
		{
			const FBodyInstance* Trunk = BodyMesh->GetBodyInstance(ChestBoneName);
			const FVector HipsAt = BodyMesh->GetBoneLocation(PelvisBoneName);
			const FVector Up = (BodyMesh->GetBoneLocation(ChestBoneName) - HipsAt).GetSafeNormal();
			const FVector Lean = CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(Up);
			UE_LOG(LogAedir, Log, TEXT("[MortalFrame] %s t %.3f stage %d sag %.3f hold %.3f upright %.3f waist %.3f | trunk %.1f deg (fwd %.2f right %.2f) turning %.0f deg/s, hips %.1f cm up falling %.0f cm/s, down %d"), *GetNameSafe(GetOwner()), World->GetTimeSeconds(), MortalStage, MortalSag, StandHold,
				GetUprightStrength(), BodyControl ? BodyControl->GetWaistHold() : 1.f, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Up.Z, -1.0, 1.0))), Lean.X, Lean.Y, Trunk ? FMath::RadiansToDegrees(Trunk->GetUnrealWorldAngularVelocityInRadians().Size()) : 0.0,
				HipsAt.Z - (CharacterOwner->GetActorLocation().Z - BodyCapsule->GetScaledCapsuleHalfHeight()), BodyMesh->GetBodyInstance(PelvisBoneName) ? -BodyMesh->GetBodyInstance(PelvisBoneName)->GetUnrealWorldVelocity().Z : 0.0, bIsRagdoll ? 1 : 0);
		}
		const UAedirGaitComponent* Gait = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirGaitComponent>() : nullptr;
		const double Floor = CharacterOwner->GetActorLocation().Z - BodyCapsule->GetScaledCapsuleHalfHeight();
		const FVector Chest = (BodyMesh->GetBoneLocation(ChestBoneName) - BodyMesh->GetBoneLocation(PelvisBoneName)).GetSafeNormal();
		const float WoundUp = BodyMesh->GetBoneIndex(Found->Bone) != INDEX_NONE ? static_cast<float>(BodyMesh->GetBoneTransform(BodyMesh->GetBoneIndex(Found->Bone)).TransformVectorNoScale(FVector(Found->Normal)).GetSafeNormal().Z) : 0.f;
		UE_LOG(LogAedir, Log, TEXT("[Mortal] %s stage %d (%.1f s), blood %.0f%%, hold share %.2f, the wound pressed %.2f and facing %.2f up, hips %.0f cm up, the trunk %.0f deg off upright, ragdoll %d, at %.0f %.0f moving %.0f cm/s | %s"), *GetNameSafe(GetOwner()), MortalStage, MortalStageFor,
			Blood * 100.f, MortalHoldShare, GetWoundPressShare(static_cast<uint8>(MortalWoundId)), WoundUp, BodyMesh->GetBoneLocation(PelvisBoneName).Z - Floor, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Chest.Z, -1.0, 1.0))), bIsRagdoll ? 1 : 0,
			CharacterOwner->GetActorLocation().X, CharacterOwner->GetActorLocation().Y, CharacterOwner->GetVelocity().Size2D(), Gait ? *Gait->DescribePress() : TEXT(""));
	}
}

void UAedirBalanceComponent::SetMortalCrouchOff(bool bOff)
{
	// Crouched (an NPC that gives up crouches) the capsule sinks under the bend and kneel, built on its standing height,
	// and pitches the body onto its face: so no crouching while the mortal wound holds it, given back when it stops.
	UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr;
	if (!Movement || bOff == bMortalCrouchOff)
	{
		return;
	}
	bMortalCrouchOff = bOff;
	if (bOff)
	{
		bMortalCouldCrouch = Movement->GetNavAgentPropertiesRef().bCanCrouch;
		Movement->GetNavAgentPropertiesRef().bCanCrouch = false;
		if (CharacterOwner->bIsCrouched)
		{
			CharacterOwner->UnCrouch();
		}
	}
	else
	{
		Movement->GetNavAgentPropertiesRef().bCanCrouch = bMortalCouldCrouch;
	}
}

void UAedirBalanceComponent::SetMortalInputOff(bool bOff)
{
	if (bOff == bMortalInputOff)
	{
		return;
	}
	bMortalInputOff = bOff;
	// The player's keys and an NPC's own steering alike: on its knees it goes nowhere.
	if (bOff)
	{
		AController* Controller = CharacterOwner ? CharacterOwner->GetController() : nullptr;
		MortalInputController = Controller;
		if (Controller)
		{
			Controller->SetIgnoreMoveInput(true);
		}
	}
	else
	{
		if (AController* Controller = MortalInputController.Get())
		{
			Controller->SetIgnoreMoveInput(false);
		}
		MortalInputController.Reset();
	}
}

void UAedirBalanceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Leaving play on its knees, the controller that was locked gets its move input back.
	SetMortalInputOff(false);
	Super::EndPlay(EndPlayReason);
}

float UAedirBalanceComponent::GetWoundPressShare(uint8 WoundId) const
{
	const UAedirGaitComponent* Gait = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirGaitComponent>() : nullptr;
	const float Hands = Gait ? FMath::Clamp(Gait->GetWoundPressHands(WoundId, PressNearCmMinMax), 0.f, 2.f) : 0.f;
	// One hand on it slows it as a wound held in passing; both, pressing hard, the most.
	return Hands <= 1.f ? ClutchPressBleedCut * Hands : FMath::Lerp(ClutchPressBleedCut, MortalPressBleedCut, Hands - 1.f);
}

float UAedirBalanceComponent::GetBloodStrength() const
{
	const UAedirStatsComponent* Stats = FindStats();
	const float Blood = Stats ? Stats->GetBloodFraction() : 1.f;
	return FMath::Lerp(BloodSlackStrengthShare, 1.f, FMath::SmoothStep(0.f, FMath::Max(BloodSlackFromShare, 0.05f), Blood));
}

void UAedirBalanceComponent::HoldPelvis(float DeltaTime)
{
	FBodyInstance* Pelvis = BodyMesh ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr;
	const USkeletalMesh* Model = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	const int32 PelvisIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(PelvisBoneName) : INDEX_NONE;
	if (!Pelvis || PelvisIndex == INDEX_NONE || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	// Where the hips belong: on the legs under the capsule, as the pose of the steps moves them, and lower while getting up.
	const FTransform Actor = CharacterOwner->GetActorTransform();
	const FTransform RestFrame = MeshRestRelative * BodyCapsule->GetComponentTransform();
	const FTransform RefPelvis = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), PelvisIndex);
	FAedirGaitState Pose;
	if (const UAedirGaitComponent* Gait = CharacterOwner->FindComponentByClass<UAedirGaitComponent>())
	{
		Pose = Gait->GetGaitState();
	}
	const float Strength = GetUprightStrength();
	// A weak body cannot hold itself all the way up: the knees give and the hips sink.
	const bool bGettingUp = IsGettingUp();
	// Just off the ground the pose has not caught up with getting up yet, and would pull the hips up to standing: they stay
	// where they lay until it has.
	if (bGettingUp && !Pose.bProceduralActive)
	{
		bHipsInitialized = false;
		return;
	}
	const FVector TargetLocation = RestFrame.TransformPosition(RefPelvis.GetLocation())
		+ Actor.TransformVectorNoScale(FVector(Pose.HipForwardOffset, Pose.HipLateralOffset, Pose.HipOffsetZ - (bGettingUp ? 0.f : (1.f - Strength) * PelvisWeakSagCm)));
	FRotator PoseTurn = Pose.PelvisRotation;
	PoseTurn.Roll += Pose.PelvisRollDegrees;
	const FQuat ActorQuat = Actor.GetRotation();
	const FQuat TargetRotation = ActorQuat * PoseTurn.Quaternion() * ActorQuat.Inverse() * RestFrame.GetRotation() * RefPelvis.GetRotation();

	// The hips are a mass carried on the legs: a spring pulls them to where they belong, as stiff as the body is strong and
	// never harder than the legs can push, and blows knock them off it. They move with their own speed, so they lag into a
	// start, carry on over a stop and swing back after a shove.
	// A body moved at once, by a teleport or a respawn, takes its hips along instead of being torn from them.
	if (!bHipsInitialized || FVector::DistSquared(HipsLocation, TargetLocation) > FMath::Square(HipsTeleportCm))
	{
		HipsLocation = TargetLocation;
		HipsVelocity = CharacterOwner->GetVelocity();
		BodyMassKg = FMath::Max(BodyMesh->GetMass(), 1.f);
		bHipsInitialized = true;
	}
	// Getting up off the ground the hips are carried through the moves; the joint takes them over once the body is up.
	if (bHipJointActive && bGettingUp && Pelvis->IsInstanceSimulatingPhysics())
	{
		Pelvis->SetInstanceSimulatePhysics(false);
	}
	// Physical hips: the joint pulls them there as hard as the body is strong, and everything else hangs on them.
	if (bHipJointActive && !bGettingUp)
	{
		if (!Pelvis->IsInstanceSimulatingPhysics())
		{
			Pelvis->SetInstanceSimulatePhysics(true);
			Pelvis->SetLinearVelocity(CharacterOwner->GetVelocity(), false);
			// A body that changes between moved and simulated has to be tied to the joint again.
			if (HipJoint)
			{
				HipJoint->BreakConstraint();
				HipJoint->SetConstrainedComponents(BodyCapsule, NAME_None, BodyMesh, PelvisBoneName);
			}
		}
		const FVector Now = Pelvis->GetUnrealWorldTransform().GetLocation();
		// Moved at once, by a teleport or a respawn, the whole body goes along.
		if (FVector::DistSquared(Now, TargetLocation) > FMath::Square(HipsTeleportCm))
		{
			const FVector Shift = TargetLocation - Now;
			for (FBodyInstance* Body : BodyMesh->Bodies)
			{
				if (Body)
				{
					// A body's transform carries the body's size as its scale; the physics takes poses without one.
					FTransform Moved = Body->GetUnrealWorldTransform();
					Moved.SetScale3D(FVector::OneVector);
					Moved.AddToTranslation(Shift);
					Body->SetBodyTransform(Moved, ETeleportType::TeleportPhysics);
					Body->SetLinearVelocity(CharacterOwner->GetVelocity(), false);
				}
			}
		}
		DriveHipJoint(TargetLocation, TargetRotation, FMath::Max(Strength, PelvisMinHoldShare), DeltaTime);
		const FVector Drift(Now.X - TargetLocation.X, Now.Y - TargetLocation.Y, 0.f);
		if (IsAuthoritative() && !bGettingUp)
		{
			const float Beyond = static_cast<float>(Drift.Size()) - PelvisDriftFreeCm;
			if (Beyond > 0.f)
			{
				ApplyBalanceImpact(Drift.GetSafeNormal(), Beyond / PelvisDriftLossCm * DeltaTime * (1.5f - Strength));
			}
		}
		return;
	}

	// Getting up, the hands, knees and feet on the ground carry the hips along the way up: they are where the body puts them.
	if (bGettingUp)
	{
		HipsVelocity = (TargetLocation - HipsLocation) / DeltaTime;
		HipsLocation = TargetLocation;
		Pelvis->SetBodyTransform(FTransform(TargetRotation, HipsLocation), ETeleportType::None);
		return;
	}
	const float Hold = FMath::Max(Strength, PelvisMinHoldShare);
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaTime / 0.008f), 1, 16);
	const float Step = DeltaTime / Steps;
	for (int32 Index = 0; Index < Steps; ++Index)
	{
		const FVector Accel = ((TargetLocation - HipsLocation) * FMath::Square(PelvisHoldFrequency * Hold)
			- (HipsVelocity - CharacterOwner->GetVelocity()) * (2.f * PelvisHoldDamping * PelvisHoldFrequency * Hold)).GetClampedToMaxSize(PelvisMaxAccel * Hold);
		HipsVelocity += Accel * Step;
		HipsLocation += HipsVelocity * Step;
	}
	const FVector Offset = HipsLocation - TargetLocation;

	// Hips pushed off their legs tip the body over them, and cost balance the more the weaker the body: a blow a fresh man
	// takes in his stride puts a spent one on the ground.
	const FVector Drift(Offset.X, Offset.Y, 0.f);
	const FVector Tip = FVector::CrossProduct(FVector::UpVector, Drift.GetSafeNormal());
	const float TipRadians = FMath::Atan2(static_cast<float>(Drift.Size()), PelvisTipLeverCm);
	const FQuat Rotation = FQuat(Tip.IsNearlyZero() ? FVector::UpVector : Tip, TipRadians) * TargetRotation;
	Pelvis->SetBodyTransform(FTransform(Rotation, HipsLocation), ETeleportType::None);
	if (IsAuthoritative())
	{
		const float Beyond = static_cast<float>(Drift.Size()) - PelvisDriftFreeCm;
		if (Beyond > 0.f)
		{
			ApplyBalanceImpact(Drift.GetSafeNormal(), Beyond / PelvisDriftLossCm * DeltaTime * (1.5f - Strength));
		}
	}
}

void UAedirBalanceComponent::UpdateFaint(float DeltaTime)
{
	if (FaintLeft <= 0.f)
	{
		return;
	}
	FBodyInstance* Pelvis = BodyMesh ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr;
	FBodyInstance* Chest = nullptr;
	for (const TCHAR* Name : { TEXT("spine_05"), TEXT("spine_04"), TEXT("spine_03"), TEXT("spine_02") })
	{
		Chest = Chest || !BodyMesh ? Chest : BodyMesh->GetBodyInstance(Name);
	}
	if (!bIsRagdoll || !IsAuthoritative() || !Pelvis || !Chest || bHoisting)
	{
		FaintLeft = 0.f;
		return;
	}
	// The bodies are let go into their physics a frame or two after the body goes down.
	if (!Pelvis->IsInstanceSimulatingPhysics() || !Chest->IsInstanceSimulatingPhysics() || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	FaintFor += DeltaTime;
	FaintLeft = FMath::Max(FaintLeft - DeltaTime, 0.f);
	UE_CLOG(FaintLeft <= 0.f && !bFaintSeated, LogAedir, Log, TEXT("[Fall] %s did not come down onto its seat within %.1f s of fainting: the trunk is let go."), *GetNameSafe(GetOwner()), FaintSeconds);
	const float Size = FMath::Max(GetPelvisStandHeight(), 10.f) / 95.f;
	const FVector Hips = Pelvis->GetUnrealWorldTransform().GetLocation();
	const FVector HipsSpeed = Pelvis->GetUnrealWorldVelocity();
	const float Height = static_cast<float>(Hips.Z) - FaintGroundZ;
	if (!bFaintSeated && Height <= FaintSeatCm * Size)
	{
		bFaintSeated = true;
		FaintLeft = FMath::Min(FaintLeft, FaintLetGoSeconds);
		UE_LOG(LogAedir, Log, TEXT("[Fall] %s sinks onto its seat %.2f s after fainting, the hips %.0f cm off the ground, the chest %.0f cm; the trunk is let go."), *GetNameSafe(GetOwner()), FaintFor, Height,
			Chest->GetUnrealWorldTransform().GetLocation().Z - FaintGroundZ);
	}
	// Held fully until seated, then let go over a moment.
	const float Hold = bFaintSeated ? FMath::SmoothStep(0.f, 1.f, FaintLeft / FMath::Max(FaintLetGoSeconds, 0.05f)) : FMath::Min(1.f, FaintLeft / FMath::Max(FaintLetGoSeconds, 0.05f));
	float UpperMass = 0.f;
	float Mass = 0.f;
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->IsInstanceSimulatingPhysics())
		{
			Mass += Body->GetBodyMass();
			const FName Bone = Body->BodySetup.IsValid() ? Body->BodySetup->BoneName : NAME_None;
			if (Bone != NAME_None && BodyMesh->BoneIsChildOf(Bone, TEXT("spine_02")))
			{
				UpperMass += Body->GetBodyMass();
			}
		}
	}
	// The chest kept over the hips, so the weight comes straight down through them.
	const FVector ChestAt = Chest->GetUnrealWorldTransform().GetLocation();
	const float K = FMath::Square(UE_TWO_PI * FaintTrunkHz);
	const FVector Off = FVector(Hips.X - ChestAt.X, Hips.Y - ChestAt.Y, 0.f);
	const FVector Slip = FVector(Chest->GetUnrealWorldVelocity().X - HipsSpeed.X, Chest->GetUnrealWorldVelocity().Y - HipsSpeed.Y, 0.f);
	if (!bFaintSeated)
	{
		Chest->AddForce((Off * K - Slip * (2.f * FMath::Sqrt(K))) * (UpperMass * Hold * StableShare(FMath::Sqrt(K), DeltaTime)), true, false);
	}
	else
	{
		// Seated, the trunk slumps over rather than slamming down: its fall and the head's are slowed while the hold lasts.
		Chest->AddForce(-Chest->GetUnrealWorldVelocity() * (FaintSlumpDragPerSecond * UpperMass * Hold), true, false);
		if (FBodyInstance* Head = BodyMesh->GetBodyInstance(HeadBoneName); Head && Head->IsInstanceSimulatingPhysics())
		{
			Head->AddForce(-Head->GetUnrealWorldVelocity() * (FaintSlumpDragPerSecond * Head->GetBodyMass() * Hold), true, false);
		}
	}
	// The hips go down, not off to the side.
	Pelvis->AddForce(-FVector(HipsSpeed.X, HipsSpeed.Y, 0.f) * (FaintHipsDragPerSecond * Mass * Hold), true, false);
	// The knees go first: pushed forward the way the body faces, they fold and the body sinks on them.
	if (FaintFor <= FaintKneeSeconds && CharacterOwner)
	{
		const FVector Ahead = CharacterOwner->GetActorForwardVector().GetSafeNormal2D();
		for (const TCHAR* Knee : { TEXT("calf_l"), TEXT("calf_r") })
		{
			if (FBodyInstance* Shin = BodyMesh->GetBodyInstance(Knee); Shin && Shin->IsInstanceSimulatingPhysics())
			{
				Shin->AddForce(Ahead * (FaintKneeAccel * Shin->GetBodyMass()), true, false);
			}
		}
	}
}

bool UAedirBalanceComponent::UsesBodyControl() const
{
	const int32 Forced = CVarAedirBodyControl.GetValueOnGameThread();
	return Forced < 0 ? bUseBodyControl : Forced != 0;
}

bool UAedirBalanceComponent::IsArmFree(int32 Side) const
{
	const AAedirCreature* Creature = Cast<AAedirCreature>(CharacterOwner);
	if (!Creature)
	{
		return false;
	}
	const UAedirCombatComponent* Combat = Creature->Combat.Get();
	const UAedirInteractionComponent* Interaction = Creature->Interaction.Get();
	const UAedirFistArms* FistArms = Creature->FindComponentByClass<UAedirFistArms>();
	const UAedirGaitComponent* ArmGait = Creature->FindComponentByClass<UAedirGaitComponent>();
	const bool bFighting = !FistArms || FistArms->IsSteering() || FistArms->GetGripAlpha() > 0.f || FistArms->IsPunchDriving() || (Combat && Combat->IsInFightStance());
	if (bFighting || !ArmGait || !Interaction || Interaction->GetHeldItem(Side == 0 ? EAedirHand::Left : EAedirHand::Right))
	{
		return false;
	}
	const FAedirGaitState& Posed = ArmGait->GetGaitState();
	const float Asked = FMath::Max3(Posed.FistArmAlpha[Side], Posed.ClutchHandAlpha[Side], FMath::Max(Side == 0 ? Posed.LeftArmReachAlpha : Posed.RightArmReachAlpha, Side == 0 ? Posed.LeftWeaponAimAlpha : Posed.RightWeaponAimAlpha));
	return Asked <= 0.01f;
}

void UAedirBalanceComponent::SetLegsSlide(bool bSlide)
{
	if (bLegsSlide == bSlide || !BodyMesh)
	{
		return;
	}
	bLegsSlide = bSlide;
	for (const TCHAR* Bone : { TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r"), TEXT("ball_l"), TEXT("ball_r") })
	{
		FBodyInstance* Body = BodyMesh->GetBodyInstance(Bone);
		if (!Body)
		{
			continue;
		}
		if (bSlide && !SlidingLegMaterial)
		{
			// The leg's own material but for its friction, so what it sounds like and how it is struck stay the same.
			const UPhysicalMaterial* Own = Body->GetSimplePhysicalMaterial();
			SlidingLegMaterial = Own ? DuplicateObject<UPhysicalMaterial>(Own, this) : NewObject<UPhysicalMaterial>(this);
			SlidingLegMaterial->Friction = DownStretchLegFriction;
			SlidingLegMaterial->StaticFriction = DownStretchLegFriction;
			SlidingLegMaterial->bOverrideFrictionCombineMode = true;
			SlidingLegMaterial->FrictionCombineMode = EFrictionCombineMode::Min;
		}
		Body->SetPhysMaterialOverride(bSlide ? SlidingLegMaterial.Get() : nullptr);
	}
}

void UAedirBalanceComponent::UpdateDownMuscles(float DeltaTime)
{
	const UAedirStatsComponent* Stats = FindStats();
	// Come round, the strength comes back little by little, the more slowly the worse off the body is.
	if (Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut()))
	{
		WakeShare = 0.f;
	}
	else if (!bIsRagdoll)
	{
		WakeShare = 1.f;
	}
	else
	{
		const float Well = Stats ? FMath::Min(Stats->GetStaminaFraction(), Stats->GetHealth() / FMath::Max(Stats->GetMaxHealth(), 1.f)) : 1.f;
		const float Before = WakeShare;
		WakeShare = FMath::Min(WakeShare + DeltaTime / FMath::Max(FMath::Lerp(WakeSecondsMax, WakeSecondsMin, FMath::Clamp(Well, 0.f, 1.f)), 0.1f), 1.f);
		UE_CLOG(Before <= 0.f, LogAedir, Log, TEXT("[Senses] %s comes round; its strength comes back over %.1f s."), *GetNameSafe(GetOwner()), FMath::Lerp(WakeSecondsMax, WakeSecondsMin, FMath::Clamp(Well, 0.f, 1.f)));
	}
	if (!BodyControl)
	{
		return;
	}
	const AAedirCreature* Creature = Cast<AAedirCreature>(CharacterOwner);
	BodyControl->SetDead(Creature && Creature->Stats && (Creature->Stats->IsDead() || Creature->Stats->IsDying()));
	// Down but awake the body keeps a share of the muscle it has on its feet, less with breath gone or the senses dazed;
	// the senseless and the dead are slack.
	const bool bSenseless = Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut());
	const float Breath = FMath::Lerp(TiredStrengthShare, 1.f, Stats ? FMath::Clamp(Stats->GetStaminaFraction(), 0.f, 1.f) : 1.f);
	// Hauling itself up it puts all it has into it, tightening into it over HoistTenseSeconds rather than at once.
	HoistTense = FMath::FInterpConstantTo(HoistTense, bHoisting ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(HoistTenseSeconds, 0.05f));
	const float Tense = FMath::SmoothStep(0.f, 1.f, HoistTense);
	// Falling and landing it is looser still, the arms less so.
	const float Loose = GetFallLoose();
	const float ArmLoose = FMath::Lerp(Loose, 1.f, FallLooseArmKeep);
	const float Share = FMath::Lerp(DownAwakeMotorShare * Loose, 1.f, Tense);
	const float Senses = Breath * (1.f - 0.6f * GetDazeFactor()) * GetWakeStrength() * GetBloodStrength();
	KnockLegSlackLeft = FMath::Max(KnockLegSlackLeft - DeltaTime, 0.f);
	BodyControl->SetLegSlack(bIsRagdoll ? FMath::SmoothStep(0.f, 1.f, KnockLegSlackLeft / FMath::Max(KnockLegSlackSeconds, 0.05f)) : 0.f);
	// Just laid down on purpose the pose is the lying one at once, but the muscles only come up to it as the body settles:
	// taken at full lying strength, the folded spine straightened all at once and threw the body up off the ground.
	const float Settling = bIsRagdoll && LieSettleLeft > 0.f ? 1.f - FMath::SmoothStep(0.f, 1.f, LieSettleLeft / FMath::Max(LieSettleSeconds, 0.05f)) : 1.f;
	// Falling, the arms' springs are kept, weakened by the balance lost, never dropped.
	const float FallArms = FMath::Clamp(FallArmSpringShare, 0.f, 1.f) * FMath::Lerp(FMath::Clamp(FallArmSpringLeastShare, 0.f, 1.f), 1.f, FMath::Clamp(Balance, 0.f, 1.f));
	const bool bKeepArms = CVarAedirFallArmSprings.GetValueOnGameThread() != 0;
	const float ArmsDown = FMath::Lerp(Loose < 1.f ? FMath::Max(DownAwakeArmShare * ArmLoose, bKeepArms ? FallArms : 0.f) : DownAwakeArmShare, 1.f, Tense);
	BodyControl->SetDownAwake(bSenseless ? 0.f : Share * Senses * Settling, bSenseless ? 0.f : ArmsDown * Senses * Settling);
	BodyControl->SetHoistFreeArm(bHoisting ? HoistFreeHand : -1);
	// Lying still with nothing asked of them, the arms and the legs are let down onto the ground. A body that fell, or is
	// hurt, lies as it did.
	{
		bLaidItselfDown = bLaidItselfDown && bIsRagdoll;
		const UAedirWoundComponent* Hurts = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirWoundComponent>() : nullptr;
		const bool bHurt = IsMortallyWounded() || (Hurts && (Hurts->IsBleeding() || Hurts->IsLimbBroken(EAedirLimb::LeftArm) || Hurts->IsLimbBroken(EAedirLimb::RightArm)
			|| Hurts->IsLimbBroken(EAedirLimb::LeftLeg) || Hurts->IsLimbBroken(EAedirLimb::RightLeg)));
		const bool bLies = CVarAedirDownRest.GetValueOnGameThread() != 0 && bLaidItselfDown && !bHurt && bIsRagdoll && !bSenseless && !bHoisting && Loose >= 1.f && LieSettleLeft <= 0.f
			&& BodyMesh && BodyMesh->GetPhysicsLinearVelocity(PelvisBoneName).Size() < DownRestHipsSpeedCm;
		DownStretchNow = FMath::FInterpConstantTo(DownStretchNow, bLies ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(bLies ? DownStretchSeconds : DownRestOutSeconds, 0.01f));
		SetLegsSlide(bLies && DownRestNow[2] < 1.f);
		for (int32 Part = 0; Part < 3; ++Part)
		{
			const bool bRests = bLies && DownStretchNow >= 1.f && (Part == 2 || IsArmFree(Part));
			DownRestNow[Part] = FMath::FInterpConstantTo(DownRestNow[Part], bRests ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(bRests ? DownRestInSeconds : DownRestOutSeconds, 0.01f));
		}
		BodyControl->SetDownRest(DownRestNow[0], DownRestNow[1], DownRestNow[2]);
		if (CVarAedirDownRestLog.GetValueOnGameThread() != 0 && bIsRagdoll && BodyMesh && CharacterOwner && CharacterOwner->IsPlayerControlled() && GetWorld()->GetTimeSeconds() >= NextDownRestLogTime)
		{
			NextDownRestLogTime = GetWorld()->GetTimeSeconds() + 0.25;
			const auto High = [this](const TCHAR* Bone)
			{
				const FVector At = BodyMesh->GetBoneLocation(Bone);
				FVector Under;
				return TraceGround(At + FVector::UpVector * 30.0, At - FVector::UpVector * 200.0, Under) ? At.Z - Under.Z : -1.0;
			};
			// Which way the front of the trunk faces: up on its back, down on its face.
			const FVector Front = FVector::CrossProduct(BodyMesh->GetBoneLocation(TEXT("upperarm_r")) - BodyMesh->GetBoneLocation(TEXT("upperarm_l")), BodyMesh->GetBoneLocation(TEXT("spine_05")) - BodyMesh->GetBoneLocation(TEXT("pelvis"))).GetSafeNormal();
			UE_LOG(LogAedir, Log, TEXT("[DownRest] front %.2f laid %d hurt %d stretch %.2f t %.2f rest %.2f %.2f %.2f free %.2f %.2f hoist %d hips %.0f cm/s | over the ground: pelvis %.1f chest %.1f shoulders %.1f %.1f elbows %.1f %.1f hands %.1f %.1f knees %.1f %.1f feet %.1f %.1f"),
				Front.Z, bLaidItselfDown ? 1 : 0, bHurt ? 1 : 0, DownStretchNow, GetWorld()->GetTimeSeconds(), DownRestNow[0], DownRestNow[1], DownRestNow[2], IsArmFree(0) ? 1.f : 0.f, IsArmFree(1) ? 1.f : 0.f, bHoisting ? 1 : 0, BodyMesh->GetPhysicsLinearVelocity(PelvisBoneName).Size(),
				High(TEXT("pelvis")), High(TEXT("spine_05")), High(TEXT("upperarm_l")), High(TEXT("upperarm_r")), High(TEXT("lowerarm_l")), High(TEXT("lowerarm_r")), High(TEXT("hand_l")), High(TEXT("hand_r")),
				High(TEXT("calf_l")), High(TEXT("calf_r")), High(TEXT("foot_l")), High(TEXT("foot_r")));
		}
	}
	// Just gone out on its feet the muscles let go over a moment, the way the faint has them.
	if (FaintToneFor >= 0.f)
	{
		FaintToneFor += DeltaTime;
		const float Body = 1.f - FMath::SmoothStep(0.f, 1.f, FaintToneFor / FMath::Max(bFaintBloodless ? BloodFaintBodySeconds : FaintSlackSecondsNow, 0.05f));
		const float Legs = 1.f - FMath::SmoothStep(0.f, 1.f, FaintToneFor / FMath::Max(bFaintBloodless ? BloodFaintLegSeconds : FaintSlackSecondsNow, 0.05f));
		BodyControl->SetFaint(Body, Legs, FaintToneNow);
		if (Body <= 0.f && Legs <= 0.f)
		{
			FaintToneFor = -1.f;
		}
	}
	else
	{
		BodyControl->SetFaint(0.f, 0.f, 0.f);
	}
	const bool bAwakeNow = bIsRagdoll && !bSenseless;
	const float Wake = GetWakeStrength();
	if (bAwakeNow != bDownArmsAwake || (bAwakeNow && (FMath::Abs(Wake - JointsWake) > AedirJointWakeStep || (Wake >= 1.f && JointsWake < 1.f))))
	{
		bDownArmsAwake = bAwakeNow;
		JointsWake = Wake;
		if (bIsRagdoll)
		{
			ApplyJointLimits(true, true);
		}
	}
}

void UAedirBalanceComponent::UpdateBodyControl(float DeltaTime)
{
	if (!BodyControl || !BodyControl->IsReady())
	{
		return;
	}
	// Strength from stamina, health, a daze and getting up; each arm loses what its wounds take.
	const AAedirCreature* Creature = Cast<AAedirCreature>(CharacterOwner);
	const UAedirCombatComponent* Combat = Creature ? Creature->Combat.Get() : nullptr;
	// A broken arm hangs limp.
	const auto ArmShare = [Creature, Combat](EAedirLimb Limb)
	{
		// Broken from the upper arm the whole of it; further out the arm still lifts and swings, and only what hangs is limp.
		if (Creature && Creature->Wounds && Creature->Wounds->GetBreakLevel(Limb) >= 3)
		{
			return AedirBrokenArmShare;
		}
		return 1.f - 0.75f * (Combat ? Combat->GetLimbInjury(Limb) : 0.f);
	};
	const float LeftArm = ArmShare(EAedirLimb::LeftArm);
	const float RightArm = ArmShare(EAedirLimb::RightArm);
	// What a hand holds slows its arm as a muscle of fixed force would be slowed by the extra mass: an arm of a few kilos
	// swings a light blade almost as fast as nothing, a heavy one much more slowly; strength makes the load lighter, and one
	// thing held in both hands is shared between them.
	const UAedirInteractionComponent* Interaction = Creature ? Creature->Interaction.Get() : nullptr;
	const float StrengthScale = Creature && Creature->Stats ? AedirArmLoadStrengthRef / FMath::Max(Creature->Stats->Strength, 1.f) : 1.f;
	const auto LoadShare = [Interaction, StrengthScale](EAedirHand Hand)
	{
		const AAedirItemActor* Item = Interaction ? Interaction->GetHeldItem(Hand) : nullptr;
		if (!Item)
		{
			return 1.f;
		}
		const bool bShared = Interaction->GetHeldItem(EAedirHand::Left) == Interaction->GetHeldItem(EAedirHand::Right);
		const float Kilos = FMath::Max(Item->Weight, 0.f) * (bShared ? 0.5f : 1.f) * StrengthScale;
		return FMath::Sqrt(AedirArmKilos / (AedirArmKilos + Kilos));
	};
	BodyControl->SetArmLoads(LoadShare(EAedirHand::Left), LoadShare(EAedirHand::Right));
	const UAedirFistArms* FistArms = CharacterOwner->FindComponentByClass<UAedirFistArms>();
	BodyControl->SetTwoHandGrip(FistArms ? FistArms->GetGripAlpha() : 0.f);
	BodyControl->SetHandsArmed(FistArms && FistArms->IsArmed(EAedirHand::Left), FistArms && FistArms->IsArmed(EAedirHand::Right));
	BodyControl->SetPunchArm(FistArms && FistArms->IsPunchDriving() ? FistArms->GetPunchSlot() : -1);
	// A weapon swung hard is driven by its arm's muscles, as a punch is: read off how fast the pose throws the hand that
	// holds it about the chest, and both arms of a two-handed grip together.
	{
		float Drive[2] = { 0.f, 0.f };
		const FVector Chest = BodyControl->GetPoseLocation(TEXT("spine_05"));
		const UAedirInteractionComponent* Hands = Creature ? Creature->Interaction.Get() : nullptr;
		// A thing put in or taken from a hand, the grip taken or let go, or the body put back in its pose: the posed hands
		// go to their new places for a while, which is no swing. Nor is a hand's move over a hitch.
		const float Grip = FistArms ? FistArms->GetGripAlpha() : 0.f;
		bool bHandsChanged = !FMath::IsNearlyEqual(Grip, SwingGripLast, 0.01f) || BodyTeleportGrace > 0.f;
		SwingGripLast = Grip;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			bHandsChanged |= SwingHeldLast[Side].Get() != (Hands ? Hands->GetHeldItem(Side == 0 ? EAedirHand::Left : EAedirHand::Right) : nullptr);
		}
		SwingReadGraceLeft = bHandsChanged ? SwingHeldChangeGraceSeconds : FMath::Max(SwingReadGraceLeft - DeltaTime, 0.f);
		const bool bReadSwing = bSwingHandKnown && SwingReadGraceLeft <= 0.f && DeltaTime > KINDA_SMALL_NUMBER && DeltaTime <= SwingReadLongestFrameSeconds;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FVector Hand = BodyControl->GetPoseLocation(Side == 0 ? TEXT("hand_l") : TEXT("hand_r")) - Chest;
			const AAedirItemActor* Held = Hands ? Hands->GetHeldItem(Side == 0 ? EAedirHand::Left : EAedirHand::Right) : nullptr;
			SwingHeldLast[Side] = Held;
			const float Speed = bReadSwing ? static_cast<float>(FVector::Dist(Hand, SwingHandLast[Side])) / DeltaTime : 0.f;
			SwingHandLast[Side] = Hand;
			const float Want = Held ? FMath::SmoothStep(static_cast<float>(SwingArmHandCmPerSecMinMax.X), FMath::Max(static_cast<float>(SwingArmHandCmPerSecMinMax.Y), static_cast<float>(SwingArmHandCmPerSecMinMax.X) + 1.f), Speed) : 0.f;
			const float Was = SwingArmDrive[Side];
			SwingArmDrive[Side] = Want >= Was ? Want : FMath::Max(Want, Was - DeltaTime / FMath::Max(SwingArmDriveFadeSeconds, 0.01f));
			UE_CLOG(Was < 0.5f && SwingArmDrive[Side] >= 0.5f, LogAedir, Log, TEXT("[Swing] %s drives its %s arm hard into the swing, the hand going %.0f cm/s."), *GetNameSafe(GetOwner()), Side == 1 ? TEXT("right") : TEXT("left"), Speed);
			Drive[Side] = SwingArmDrive[Side];
		}
		bSwingHandKnown = true;
		// One thing in both hands: both arms swing it.
		if (Hands && Hands->GetHeldItem(EAedirHand::Left) && Hands->GetHeldItem(EAedirHand::Left) == Hands->GetHeldItem(EAedirHand::Right))
		{
			Drive[0] = Drive[1] = FMath::Max(Drive[0], Drive[1]);
		}
		BodyControl->SetSwingArms(Drive[0], Drive[1]);
	}
	// Which arms hang loose: a mouse button held counts from its first frame.
	{
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const bool bFree = IsArmFree(Side);
			ArmFreeNow[Side] = FMath::FInterpConstantTo(ArmFreeNow[Side], bFree ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(bFree ? ArmFreeInSeconds : ArmFreeOutSeconds, 0.01f));
		}
		BodyControl->SetArmsFree(ArmFreeNow[0], ArmFreeNow[1]);
	}
	static const IConsoleVariable* TrunkLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (TrunkLog && TrunkLog->GetInt() != 0 && GetWorld() && GetWorld()->GetTimeSeconds() >= NextHipsLogTime && GetWorld()->GetTimeSeconds() - StumbleBlowTime < 1.5)
	{
		NextHipsLogTime = GetWorld()->GetTimeSeconds() + 0.05;
		const FTransform& Frame = CharacterOwner->GetActorTransform();
		const FVector PoseHips = BodyControl->GetPoseLocation(TEXT("pelvis"));
		const FVector PoseFeet = (BodyControl->GetPoseLocation(TEXT("foot_l")) + BodyControl->GetPoseLocation(TEXT("foot_r"))) * 0.5;
		const FVector Local = Frame.InverseTransformVectorNoScale(PoseHips - PoseFeet);
		const FVector ChestOver = Frame.InverseTransformVectorNoScale(BodyControl->GetPoseLocation(TEXT("spine_05")) - PoseHips);
		const FVector CapsuleLocal = Frame.InverseTransformVectorNoScale(Frame.GetLocation() - PoseFeet);
		UE_LOG(LogAedir, Log, TEXT("[Trunk] %s %.2f s: pose hips over the feet fwd %.1f side %.1f, chest over the hips fwd %.1f side %.1f, capsule over the feet fwd %.1f side %.1f; capsule at %.0f cm/s; soft %.2f; swayed %s"), *GetNameSafe(GetOwner()), GetWorld()->GetTimeSeconds() - StumbleBlowTime,
			Local.X, Local.Y, ChestOver.X, ChestOver.Y, CapsuleLocal.X, CapsuleLocal.Y, CharacterOwner->GetVelocity().Size2D(), BlowSoftness, *HitSway.ToCompactString());
	}
	// Held slack as long as the blow lasts, then the muscles take hold again quickly.
	if (!GetWorld() || GetWorld()->GetTimeSeconds() >= BlowSoftUntil)
	{
		BlowSoftness = FMath::Max(BlowSoftness - DeltaTime / FMath::Max(BlowSlackReturnSeconds, 0.01f), 0.f);
	}
	BodyControl->SetBlowSoftness(FMath::Max(BlowSoftness, SoftSlack[6]));
	BodyControl->SetNeckBlowShare(AedirOldGiveShare());
	BodyControl->SetRestSoftness(AedirHitSoftness());
	// Walking on under its own keys on the ground, with no blow, stumble or catch going on, the hips keep firmly to the capsule.
	{
		const UCharacterMovementComponent* WalkMovement = CharacterOwner->GetCharacterMovement();
		const bool bSelfWalking = WalkMovement && WalkMovement->IsMovingOnGround() && !WalkMovement->GetCurrentAcceleration().IsNearlyZero()
			&& StaggerSeconds <= 0.f && !bStumbling && BlowSoftness <= 0.f && !IsRagdoll() && !IsGettingUp();
		HipWalkShare = FMath::FInterpConstantTo(HipWalkShare, bSelfWalking ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(HipWalkEaseSeconds, 0.01f));
		BodyControl->SetWalkShare(HipWalkShare);
	}
	for (int32 Part = 0; Part < 4; ++Part)
	{
		if (!GetWorld() || GetWorld()->GetTimeSeconds() >= PartSoftUntil[Part])
		{
			PartSoftness[Part] = FMath::Max(PartSoftness[Part] - DeltaTime / FMath::Max(BlowPartReturnSeconds, 0.01f), 0.f);
		}
	}
	const float NeckSoftness = (CVarAedirNeckFirm.GetValueOnGameThread() != 0 ? FMath::Min(PartSoftness[1], 1.f - NeckFirmLeast) : PartSoftness[1]) * AedirOldGiveShare();
	const float PartsSoft[6] = { FMath::Max(PartSoftness[0], SoftSlack[0]), FMath::Max(NeckSoftness, SoftSlack[1]), FMath::Max(PartSoftness[2], SoftSlack[2]), FMath::Max(PartSoftness[3], SoftSlack[3]), SoftSlack[4], SoftSlack[5] };
	BodyControl->SetPartBlowSoftness(PartsSoft);
	{
		bool bKickLeft = false;
		FVector KickFoot = FVector::ZeroVector;
		float KickAlpha = 0.f;
		const bool bKicking = Combat && Combat->IsKicking() && Combat->GetKickPose(bKickLeft, KickFoot, KickAlpha);
		BodyControl->SetKickLeg(bKicking ? (bKickLeft ? 0 : 1) : -1);
	}
	const float Upright = GetUprightStrength();
	// A crouch remakes the capsule's physical body at its new size: the hips are tied to the new one.
	const float CapsuleHalfHeight = BodyCapsule ? BodyCapsule->GetUnscaledCapsuleHalfHeight() : 0.f;
	if (!FMath::IsNearlyEqual(CapsuleHalfHeight, BoundCapsuleHalfHeight))
	{
		BoundCapsuleHalfHeight = CapsuleHalfHeight;
		BodyControl->RebindHips(BodyCapsule);
	}
	// The less breath left, from full to none, the less firmly the arms hold their pose.
	const UAedirStatsComponent* BreathStats = FindStats();
	const float Breath = FMath::Lerp(TiredStrengthShare, 1.f, BreathStats ? FMath::Clamp(BreathStats->GetStaminaFraction(), 0.f, 1.f) : 1.f);
	// Bled out the arms go slack with the rest.
	const float BloodArms = GetBloodStrength();
	// What is left of the hold that carries the hips: the legs and the trunk give with it, and the hips and the trunk's
	// upright hold all the way.
	BodyControl->SetStrengths(Upright * FMath::Lerp(StandHoldLegsKeepShare, 1.f, StandHold), LeftArm * Breath * BloodArms, RightArm * Breath * BloodArms);
	BodyControl->SetStandHold(StandHold);
	// The waist and the neck give after a blow, and the waist as a mortally wounded body sags: the weaker of the two.
	BodyControl->SetWaistHold(FMath::Min(GiveTrunk, FMath::Lerp(1.f, FMath::Clamp(MortalSagWaistLeast, 0.f, 1.f), GetMortalSag())));
	BodyControl->SetNeckHold(GiveNeck);
	// Dying, the body goes down as the dead do: what muscle it has left only holds its shape a while longer.
	BodyControl->SetDead(Creature && Creature->Stats && (Creature->Stats->IsDead() || Creature->Stats->IsDying()));
	const UAedirWoundComponent* Wounds = Creature ? Creature->Wounds.Get() : nullptr;
	// A broken arm turns as far as a limp body's does: its joints go back to the limits of the physics asset.
	const uint8 BrokenArmsNow = static_cast<uint8>((Wounds ? Wounds->GetBreakLevel(EAedirLimb::LeftArm) : 0) | ((Wounds ? Wounds->GetBreakLevel(EAedirLimb::RightArm) : 0) << 2));
	if (BrokenArmsNow != BrokenArmJoints)
	{
		BrokenArmJoints = BrokenArmsNow;
		ApplyJointLimits(IsRagdoll());
	}
	BodyControl->SetBrokenLimbs(Wounds ? Wounds->GetBreakLevel(EAedirLimb::LeftArm) : 0, Wounds ? Wounds->GetBreakLevel(EAedirLimb::RightArm) : 0,
		Wounds ? Wounds->GetBreakLevel(EAedirLimb::LeftLeg) : 0, Wounds ? Wounds->GetBreakLevel(EAedirLimb::RightLeg) : 0);
	const bool bGettingUp = IsGettingUp();
	BodyControl->SetRising(bGettingUp);
	BodyControl->EaseRising(DeltaTime);
	UpdateDownMuscles(DeltaTime);

	// A foot the steps have put down stays there; one in the air, or both while jumping or falling, swings free.
	FAedirGaitState Pose;
	if (const UAedirGaitComponent* Gait = CharacterOwner->FindComponentByClass<UAedirGaitComponent>())
	{
		Pose = Gait->GetGaitState();
	}
	const UCharacterMovementComponent* Movement = CharacterOwner->GetCharacterMovement();
	const bool bOnGround = Pose.bProceduralActive && Movement && !Movement->IsFalling();
	BodyControl->SetAirborne(Movement && Movement->IsFalling());
	// Moving, a foot rolls off the ground on its muscles; held by the pose it would skate behind the stride.
	const float GroundSpeed = Movement ? Movement->Velocity.Size2D() : 0.f;
	bStandingForPlant = GroundSpeed < (bStandingForPlant ? PlantedFootSpeedMaxCm : PlantedFootSpeedMinCm);
	const bool bPlantable = bOnGround && bStandingForPlant;
	// A foot still on its way to where the pose has it is brought there by its muscles first: held at once it would jump.
	const auto Plant = [&](int32 Side, float Lift)
	{
		const FName Bone = Side == 0 ? FootLeftBone : FootRightBone;
		const FBodyInstance* Foot = BodyMesh->GetBodyInstance(Bone);
		// Just come into the world it has no pose yet to be measured against.
		const bool bThere = bFootPlanted[Side] || !Foot || SpawnAge < SpawnPosedSeconds + 0.5f || FVector::DistSquared(Foot->GetUnrealWorldTransform().GetLocation(), BodyControl->GetPoseLocation(Bone)) < FMath::Square(PlantedFootCatchCm);
		bFootPlanted[Side] = bPlantable && Lift < AedirPlantedFootLift && bThere && !bSettleHolding && HoistSettleLeft <= HoistSettleSeconds * (1.f - HoistSettleMoveShare);
		return bFootPlanted[Side];
	};
	const bool bPlantLeft = Plant(0, Pose.LeftFootLift);
	BodyControl->SetFeetPlanted(bPlantLeft, Plant(1, Pose.RightFootLift));

	// Hips pushed off where the legs would carry them tip the body over them and cost balance, the more the weaker it is.
	const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset();
	const int32 PelvisIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(PelvisBoneName) : INDEX_NONE;
	const FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	if (!Pelvis || PelvisIndex == INDEX_NONE || !IsAuthoritative())
	{
		return;
	}
	const FTransform Actor = CharacterOwner->GetActorTransform();
	// Where the pose has the hips this frame, crouched, reaching, leaning or on the way up as it is.
	const FVector Target = BodyControl->GetPoseLocation(PelvisBoneName);
	const FVector Now = Pelvis->GetUnrealWorldTransform().GetLocation();
	// Moved at once, by a teleport or a respawn, the whole body goes along instead of being torn after the capsule. So it
	// does after a frame longer than the physics can step through: the capsule went the whole way, the body could not.
	// A body on its way up lifts itself from where it lay and is never put anywhere.
	// The physics reports a move only a step later, so right after one the body is left to arrive before it is judged.
	BodyTeleportGrace = FMath::Max(BodyTeleportGrace - DeltaTime, 0.f);
	if (BodyTeleportGrace > 0.f)
	{
		return;
	}
	// A body on its way up is not carried over after a long frame, but neither is the frame held against it: the physics
	// could not keep up with the moves, the body did not lose its balance.
	if (bGettingUp && DeltaTime > AedirBodyHitchSeconds)
	{
		BodyTeleportGrace = AedirBodyTeleportGraceSeconds * 3.f;
		return;
	}
	if (!bGettingUp && (FVector::DistSquared(Now, Target) > FMath::Square(BodyTeleportCm) || DeltaTime > AedirBodyHitchSeconds))
	{
		BodyTeleportGrace = AedirBodyTeleportGraceSeconds;
		DistrustCenterOfMass();
		UE_LOG(LogAedir, Verbose, TEXT("[Fall] %s's body put back in its pose: hips %.0f cm off, frame %.3f s."), *GetNameSafe(GetOwner()), FVector::Dist(Now, Target), DeltaTime);
		BodyControl->Teleported(Target - Now);
		PartImpactQuietUntil = GetWorld() ? GetWorld()->GetTimeSeconds() + ImpactAfterTeleportSeconds : 0.0;
		bSwingHandKnown = false;
		return;
	}
	// Getting up, the hips go over the knees and hands and may wander more before they tip the body back over.
	// Getting up, hips left low count too: a body that cannot lift itself as fast as the moves go sinks back.
	const FVector Drift(Now.X - Target.X, Now.Y - Target.Y, bGettingUp ? FMath::Min(Now.Z - Target.Z, 0.0) : 0.0);
	const float Beyond = static_cast<float>(Drift.Size()) - PelvisDriftFreeCm * (bGettingUp ? AedirGetUpDriftFreeScale : 1.f);
	if (Beyond > 0.f)
	{
		UE_LOG(LogAedir, Verbose, TEXT("[Fall] %s hips drift %s cm, balance %.2f, at %s speed %.0f, hips Z %.1f over target."), *GetNameSafe(GetOwner()), *(Actor.InverseTransformVectorNoScale(Drift)).ToCompactString(), Balance,
			*CharacterOwner->GetActorLocation().ToCompactString(), CharacterOwner->GetVelocity().Size(), Now.Z - Target.Z);
		ApplyBalanceImpact(Drift.GetSafeNormal(), Beyond / PelvisDriftLossCm * DeltaTime * (1.5f - Upright) * GetFoundFeetShare());
	}
}

bool UAedirBalanceComponent::UsesPhysicalHips() const
{
	const int32 Forced = CVarAedirPhysicalHips.GetValueOnGameThread();
	return bActivePelvis && (Forced < 0 ? bPhysicalHips : Forced != 0);
}

void UAedirBalanceComponent::SetupHipJoint()
{
	const USkeletalMesh* Model = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	const int32 PelvisIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(PelvisBoneName) : INDEX_NONE;
	FBodyInstance* Pelvis = BodyMesh ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr;
	if (PelvisIndex == INDEX_NONE || !Pelvis || !BodyCapsule)
	{
		return;
	}

	// Where the hips stand on the legs, in the frame of the capsule: the joint's rest, which every pull is measured from.
	const FTransform RefPelvis = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), PelvisIndex);
	const FTransform Capsule = BodyCapsule->GetComponentTransform();
	const FTransform RestWorld = RefPelvis * MeshRestRelative * Capsule;
	HipJointFrame = FTransform(Capsule.GetRotation().Inverse() * RestWorld.GetRotation(), Capsule.InverseTransformPositionNoScale(RestWorld.GetLocation()));

	if (!HipJoint)
	{
		HipJoint = NewObject<UPhysicsConstraintComponent>(CharacterOwner, TEXT("AedirHipJoint"));
		HipJoint->SetupAttachment(BodyCapsule);
		HipJoint->RegisterComponent();
	}
	else
	{
		HipJoint->BreakConstraint();
	}

	// Free in every direction: only its motors hold the hips, so a blow, a weight or a stumble moves them.
	FConstraintInstance& Joint = HipJoint->ConstraintInstance;
	Joint.SetLinearXLimit(LCM_Free, 0.f);
	Joint.SetLinearYLimit(LCM_Free, 0.f);
	Joint.SetLinearZLimit(LCM_Free, 0.f);
	Joint.SetAngularSwing1Limit(ACM_Free, 0.f);
	Joint.SetAngularSwing2Limit(ACM_Free, 0.f);
	Joint.SetAngularTwistLimit(ACM_Free, 0.f);
	Joint.SetDisableCollision(true);
	Joint.SetRefFrame(EConstraintFrame::Frame1, HipJointFrame);
	Joint.SetRefFrame(EConstraintFrame::Frame2, FTransform::Identity);
	Joint.SetLinearPositionDrive(true, true, true);
	Joint.SetLinearVelocityDrive(true, true, true);
	Joint.SetAngularDriveMode(EAngularDriveMode::SLERP);
	Joint.SetOrientationDriveSLERP(true);
	Joint.SetAngularVelocityDriveSLERP(true);
	Joint.SetLinearDriveParams(0.f, 0.f, 0.f);
	Joint.SetAngularDriveParams(0.f, 0.f, 0.f);

	Pelvis->SetInstanceSimulatePhysics(true);
	HipJoint->SetConstrainedComponents(BodyCapsule, NAME_None, BodyMesh, PelvisBoneName);
	bHipJointActive = true;
	UE_LOG(LogAedir, Log, TEXT("%s: hips tied to the capsule %s below its middle."), *GetNameSafe(GetOwner()), *HipJointFrame.GetLocation().ToCompactString());
}

void UAedirBalanceComponent::DriveHipJoint(const FVector& TargetLocation, const FQuat& TargetRotation, float Strength, float DeltaTime)
{
	if (!HipJoint || !BodyCapsule)
	{
		return;
	}
	FConstraintInstance& Joint = HipJoint->ConstraintInstance;
	// The legs push as hard as the body is strong; the damping goes with the square root, so a weak body is as steady.
	const float Hold = FMath::Max(Strength, 0.f);
	Joint.SetLinearDriveParams(HipJointLinearStiffness * Hold, HipJointLinearDamping * FMath::Sqrt(Hold), 0.f);
	Joint.SetAngularDriveParams(HipJointAngularStiffness * Hold, HipJointAngularDamping * FMath::Sqrt(Hold), 0.f);

	const FTransform Capsule = BodyCapsule->GetComponentTransform();
	const FVector FrameLocation = Capsule.TransformPositionNoScale(HipJointFrame.GetLocation());
	const FQuat FrameRotation = Capsule.GetRotation() * HipJointFrame.GetRotation();
	Joint.SetLinearPositionTarget(FrameRotation.UnrotateVector(TargetLocation - FrameLocation));
	Joint.SetLinearVelocityTarget(CVarAedirHipVelocityTarget.GetValueOnGameThread() != 0 ? FrameRotation.UnrotateVector(CharacterOwner->GetVelocity()) : FVector::ZeroVector);
	Joint.SetAngularOrientationTarget(FrameRotation.Inverse() * TargetRotation);
}

void UAedirBalanceComponent::PushHips(const FVector& Impulse)
{
	// A blow on the body moves the hips by what it carries over the body's own weight.
	if (bHipsInitialized && !bIsRagdoll)
	{
		HipsVelocity += FVector(Impulse.X, Impulse.Y, 0.f) / FMath::Max(BodyMassKg, 1.f);
	}
}

void UAedirBalanceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(UAedirBalanceComponent, Balance);
	DOREPLIFETIME(UAedirBalanceComponent, LeanDirection);
	DOREPLIFETIME(UAedirBalanceComponent, bIsRagdoll);
	DOREPLIFETIME(UAedirBalanceComponent, StaggerSeconds);
	DOREPLIFETIME(UAedirBalanceComponent, DazeSeconds);
	DOREPLIFETIME(UAedirBalanceComponent, GetUpStyle);
	DOREPLIFETIME(UAedirBalanceComponent, LyingStyle);
	DOREPLIFETIME(UAedirBalanceComponent, bReadyToGetUp);
}

FVector UAedirBalanceComponent::ReadBellyWay() const
{
	const USkeletalMesh* Model = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	const int32 ChestIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(ChestBoneName) : INDEX_NONE;
	if (ChestIndex == INDEX_NONE)
	{
		return FVector::UpVector;
	}
	// Which way the chest faces, from how the chest bone is turned now against how it is turned in a body standing upright.
	const FTransform RefChest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), ChestIndex);
	const FQuat StandingChest = MeshRestRelative.GetRotation() * RefChest.GetRotation();
	const FVector BellyInChest = StandingChest.UnrotateVector(FVector::ForwardVector);
	return BodyMesh->GetBoneQuaternion(ChestBoneName, EBoneSpaces::WorldSpace).RotateVector(BellyInChest);
}

EAedirGetUpStyle UAedirBalanceComponent::ReadLyingStyle() const
{
	return ReadBellyWay().Z < 0.0 ? EAedirGetUpStyle::FromFront : EAedirGetUpStyle::FromBack;
}

bool UAedirBalanceComponent::UpdateSurrenderRoll(float DeltaTime)
{
	const AAedirCreature* Self = Cast<AAedirCreature>(CharacterOwner);
	const UAedirStatsComponent* Stats = Self ? Self->Stats.Get() : nullptr;
	// Down from a mortal wound, it rolls over until the wound is up, where its hands can get to it.
	FVector MortalOut = FVector::ZeroVector;
	// Once it has come to rest where it fell: rolling while still going over only adds to the fall.
	if (IsMortallyWounded() && MortalStage >= 5 && Self && Self->Wounds && BodyMesh && GetWorld() && GetWorld()->GetTimeSeconds() - RagdollStartTime >= MortalRollAfterSeconds)
	{
		const int32 MortalId = MortalWoundId;
		if (const FAedirWound* Mortal = Self->Wounds->ActiveWounds.FindByPredicate([MortalId](const FAedirWound& Wound) { return Wound.Id == MortalId; }); Mortal && BodyMesh->GetBoneIndex(Mortal->Bone) != INDEX_NONE)
		{
			MortalOut = BodyMesh->GetBoneTransform(BodyMesh->GetBoneIndex(Mortal->Bone)).TransformVectorNoScale(FVector(Mortal->Normal)).GetSafeNormal();
		}
	}
	const bool bMortalRoll = !MortalOut.IsNearlyZero();
	// Down from a mortal wound it does not roll onto its back for giving up: only the wound is rolled up.
	const bool bMortalDown = IsMortallyWounded() && MortalStage >= 5;
	const bool bGivesUp = Self && (bMortalRoll || (!bMortalDown && Self->Gesture && Self->Gesture->IsSurrendering())) && BodyMesh && !bHoisting && !bHoistFinished && !IsGettingUp()
		&& !(Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut())) && GetWorld() && GetWorld()->GetTimeSeconds() >= HeldUpUntil;
	if (!bGivesUp)
	{
		SurrenderRollSeconds = 0.f;
		return false;
	}
	const FVector Belly = bMortalRoll ? MortalOut : ReadBellyWay();
	const float WantUp = bMortalRoll ? MortalRollWoundUp : SurrenderRollBellyUp;
	if (Belly.Z >= WantUp || SurrenderRollSeconds >= SurrenderRollMostSeconds)
	{
		// Said once: a roll that did not get over stays given up on (its seconds kept past the most).
		UE_CLOG(SurrenderRollSeconds > 0.f && SurrenderRollSeconds <= SurrenderRollMostSeconds + DeltaTime, LogAedir, Log, TEXT("[Gesture] %s %s in %.1f s, %s %.2f up."), *GetNameSafe(GetOwner()),
			Belly.Z >= WantUp ? (bMortalRoll ? TEXT("has rolled the wound up") : TEXT("has rolled onto its back")) : TEXT("stops rolling, not over"), SurrenderRollSeconds, bMortalRoll ? TEXT("the wound") : TEXT("belly"), Belly.Z);
		SurrenderRollSeconds = Belly.Z >= WantUp ? 0.f : SurrenderRollMostSeconds + 1.f;
		return false;
	}
	UE_CLOG(SurrenderRollSeconds <= 0.f, LogAedir, Log, TEXT("[Gesture] %s rolls over %s, %s %.2f up."), *GetNameSafe(GetOwner()), bMortalRoll ? TEXT("to bring the wound up") : TEXT("onto its back, giving up"),
		bMortalRoll ? TEXT("the wound") : TEXT("belly"), Belly.Z);
	SurrenderRollSeconds += DeltaTime;
	// Turned about the length of the body, the way that brings the belly up soonest.
	const FVector Long = (BodyMesh->GetBoneLocation(HeadBoneName) - BodyMesh->GetBoneLocation(PelvisBoneName)).GetSafeNormal();
	if (Long.IsNearlyZero())
	{
		return true;
	}
	const double Way = FVector::DotProduct(FVector::CrossProduct(Belly, FVector::UpVector), Long);
	const FVector Spin = Long * (Way < 0.0 ? -1.0 : 1.0) * FMath::DegreesToRadians(SurrenderRollDegrees);
	const float Grip = AedirFrame::Share(SurrenderRollGrip, DeltaTime);
	// The whole body turns over together like a log, about the line of its trunk: each part is brought towards going round
	// that line and turning with it; what it does along the line, or falling, is left as it is.
	const FVector Axis = BodyMesh->GetBoneLocation(TEXT("spine_03"));
	for (FBodyInstance* Piece : BodyMesh->Bodies)
	{
		if (!Piece || !Piece->IsInstanceSimulatingPhysics())
		{
			continue;
		}
		const FVector Turning = Piece->GetUnrealWorldAngularVelocityInRadians();
		Piece->SetAngularVelocityInRadians(Turning + Long * ((FVector::DotProduct(Spin, Long) - FVector::DotProduct(Turning, Long)) * Grip), false);
		const FVector Off = Piece->GetCOMPosition() - Axis;
		const FVector Round = FVector::CrossProduct(Spin, Off - Long * FVector::DotProduct(Off, Long));
		const FVector Going = Piece->GetUnrealWorldVelocity();
		const FVector Across = Going - Long * FVector::DotProduct(Going, Long);
		const FVector Change = (Round - Across) * Grip;
		// Not pressed down into the ground by it: only the round way, and upward, is helped.
		Piece->SetLinearVelocity(Going + FVector(Change.X, Change.Y, FMath::Max(Change.Z, 0.0)), false);
	}
	return true;
}

FVector UAedirBalanceComponent::GetGetUpLeanLocal() const
{
	return IsGettingUp() ? FVector(GetUpLean.X, GetUpLean.Y, 0.f) * GetUpLeanCm : FVector::ZeroVector;
}

void UAedirBalanceComponent::RequestGetUp(const FVector& KeyWay)
{
	if (!bIsRagdoll && !IsGettingUp())
	{
		return;
	}
	if (IsAuthoritative())
	{
		ServerRequestGetUp_Implementation(KeyWay);
		return;
	}
	// Held down, the keys would be sent every frame; a few times a second is enough to keep them alive.
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (Now - LastGetUpRequestSent >= 0.1)
	{
		LastGetUpRequestSent = Now;
		ServerRequestGetUp(KeyWay);
	}
}

void UAedirBalanceComponent::ServerRequestGetUp_Implementation(FVector KeyWay)
{
	const UWorld* World = GetWorld();
	GetUpRequestTime = World ? World->GetTimeSeconds() : 0.0;
	GetUpKeyWay = FVector(KeyWay.X, KeyWay.Y, 0.f).GetClampedToMaxSize(1.0);
}

bool UAedirBalanceComponent::GetGetUpStartHips(FVector& OutOffset, FQuat& OutTurn) const
{
	const USkeletalMesh* Model = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	const int32 PelvisIndex = Model ? Model->GetRefSkeleton().FindBoneIndex(PelvisBoneName) : INDEX_NONE;
	if (!IsGettingUp() || !CharacterOwner || !BodyCapsule || PelvisIndex == INDEX_NONE)
	{
		return false;
	}
	// The inverse of how the held hips are placed from the pose.
	const FTransform Actor = CharacterOwner->GetActorTransform();
	const FTransform RestFrame = MeshRestRelative * BodyCapsule->GetComponentTransform();
	const FTransform RefPelvis = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), PelvisIndex);
	OutOffset = Actor.InverseTransformVectorNoScale(GetUpStartPelvis.GetLocation() - RestFrame.TransformPosition(RefPelvis.GetLocation()));
	const FQuat ActorQuat = Actor.GetRotation();
	OutTurn = (ActorQuat.Inverse() * GetUpStartPelvis.GetRotation() * (RestFrame.GetRotation() * RefPelvis.GetRotation()).Inverse() * ActorQuat).GetNormalized();
	return true;
}

float UAedirBalanceComponent::GetPelvisStandHeight() const
{
	return PelvisRestHeight * (BodyMesh ? static_cast<float>(BodyMesh->GetComponentScale().Z) : 1.f);
}

void UAedirBalanceComponent::ApplyBalanceImpact(FVector WorldDirection, float Magnitude)
{
	if (!IsAuthoritative() || Magnitude <= 0.f)
	{
		return;
	}
	// Whatever threw it off its feet, the hurried walk after it starts from now.
	if (const UWorld* ImpactWorld = GetWorld())
	{
		StumbleBlowTime = ImpactWorld->GetTimeSeconds();
		LastBlowTime = StumbleBlowTime;
	}

	// Half up off the ground, on hands and knees or one foot, the body has no footing to take a blow on.
	if (IsGettingUp())
	{
		Magnitude *= AedirGetUpBlowScale;
	}
	AddLeanDirection(WorldDirection, Magnitude);

	StumbleDebt += FMath::Max(Magnitude - Balance, 0.f);
	SetBalance(Balance - Magnitude);
}

void UAedirBalanceComponent::OnRecoveryStepTaken()
{
	if (!IsAuthoritative() || bIsRagdoll)
	{
		return;
	}
	UE_LOG(LogAedir, Log, TEXT("[Balance] %s steps to catch its weight, %.1f cm past the edge of its feet, balance %.2f (capture point %.1f cm out, weight %.1f cm out, finding its feet %d, held off %.1f cm, lean %.2f)."), *GetNameSafe(GetOwner()), -SupportMargin, Balance,
		CaptureOutCm, ToppleOutCm, bSettleHolding ? 1 : 0, CaptureHoldShift.Size2D(), LeanDirection.Size());
	// The foot came down under the body: some of the balance is back, and the lean it was driven into eases.
	const UAedirStatsComponent* StatsComponent = FindStats();
	const float Stamina = StatsComponent ? StatsComponent->GetStaminaFraction() : 1.f;
	const float Gain = AedirStepCatchGain * FMath::Lerp(AedirStepCatchTiredShare, 1.f, Stamina);
	StumbleDebt = FMath::Max(StumbleDebt - Gain, 0.f);
	SetBalance(Balance + Gain);
	LeanDirection *= 0.6f;
	TimeBelowThreshold = FMath::Max(TimeBelowThreshold - 0.35f, 0.f);
}

void UAedirBalanceComponent::ApplyImpulseImpact(FVector WorldImpulse)
{
	ApplyBalanceImpact(WorldImpulse.GetSafeNormal(), static_cast<float>(WorldImpulse.Size()) * ImpactBalanceScale);
}

void UAedirBalanceComponent::HandleLanded(float LandingSpeed)
{
	if (!IsAuthoritative())
	{
		return;
	}

	// The protective reflex softens the landing. The alpha is read once and cleared for the next fall.
	const float ReflexAlpha = FMath::Clamp(LastProtectiveReflexAlpha, 0.f, 1.f);
	LastProtectiveReflexAlpha = 0.f;

	if (LandingSpeed > FallSpeedBalanceThreshold)
	{
		const float Loss = FMath::Clamp((LandingSpeed - FallSpeedBalanceThreshold) / FallSpeedBalanceThreshold, 0.f, 1.f);
		ApplyBalanceImpact(GetOwner()->GetActorForwardVector(), Loss);
	}

	if (UAedirStatsComponent* StatsComponent = FindStats())
	{
		// A trained body absorbs more of a fall: the safe speed rises with athletism, an untrained one crumples at about 1.4 m.
		const float Athletism = StatsComponent->Athletism;
		const float SafeSpeed = FMath::Lerp(AedirUntrainedSafeLandingSpeed, AedirSafeLandingSpeed, FMath::Clamp(Athletism / AedirAthletismRecoveryScale, 0.f, 1.f));
		if (LandingSpeed > SafeSpeed)
		{
			const float ReflexScale = 1.f - ComBalanceReflexFallDamageReduction * ReflexAlpha;
			StatsComponent->ApplyDamage((LandingSpeed - SafeSpeed) * FallDamagePerSpeed * (1.f - Athletism / AedirAthletismDamageScale) * ReflexScale);
			// Past the safe speed the legs give way and the body slams into the ground.
			const float CrumpleLoss = FMath::Clamp((LandingSpeed - SafeSpeed) / (SafeSpeed * 0.3f), 0.5f, 1.f);
			ApplyBalanceImpact(GetOwner()->GetActorForwardVector(), CrumpleLoss);
			if (LandingSpeed > SafeSpeed * AedirCrashLandingShare && !bIsRagdoll)
			{
				EnterRagdoll(MinRagdollSeconds);
			}
		}
	}
}

void UAedirBalanceComponent::TakeHold(float Amount, float Force)
{
	const float Least = FMath::Clamp(StandHoldMin, 0.f, 1.f);
	if (CVarAedirBlowGive.GetValueOnGameThread() == 0)
	{
		StandHold = FMath::Clamp(StandHold - Amount, Least, 1.f);
		return;
	}
	const float Seconds = FMath::Lerp(static_cast<float>(BlowDrainSecondsMinMax.Y), static_cast<float>(BlowDrainSecondsMinMax.X), FMath::Clamp(Force, 0.f, 1.f));
	// Blow on blow the sooner of the two; and never more owed than there is hold to lose.
	HoldDrainSeconds = FMath::Max(HoldOwed > 0.01f ? FMath::Min(HoldDrainSeconds, Seconds) : Seconds, 0.02f);
	HoldOwed = FMath::Min(HoldOwed + FMath::Max(Amount, 0.f), FMath::Max(StandHold - Least, 0.f));
}

void UAedirBalanceComponent::StepBlowGive(float DeltaTime)
{
	// Springs damped just enough not to overshoot, worked out exactly for the step.
	const auto Spring = [DeltaTime](float& Value, float& Speed, float Wanted, float Seconds)
	{
		const float Rate = 3.9f / FMath::Max(Seconds, 0.02f);
		const float Decay = FMath::Exp(-Rate * DeltaTime);
		const float Off = Value - Wanted;
		const float Drive = Speed + Off * Rate;
		Value = Wanted + (Off + Drive * DeltaTime) * Decay;
		Speed = (Speed - Drive * Rate * DeltaTime) * Decay;
	};
	if (HoldOwed > 0.f)
	{
		const float Before = HoldOwed;
		Spring(HoldOwed, HoldOwedSpeed, 0.f, HoldDrainSeconds);
		HoldOwed = FMath::Max(HoldOwed, 0.f);
		StandHold = FMath::Clamp(StandHold - FMath::Max(Before - HoldOwed, 0.f), FMath::Clamp(StandHoldMin, 0.f, 1.f), 1.f);
		if (HoldOwed < 0.002f)
		{
			HoldOwed = 0.f;
			HoldOwedSpeed = 0.f;
		}
	}
	BlowSinkWanted = BlowSinkWanted > 0.05f ? BlowSinkWanted * FMath::Pow(0.5f, DeltaTime / FMath::Max(BlowSinkHalfSeconds, 0.05f)) : 0.f;
	Spring(BlowSink, BlowSinkSpeed, BlowSinkWanted, BlowSinkInSeconds);
	BlowSink = FMath::Max(BlowSink, 0.f);
	// The trunk after the hold, the neck after the trunk.
	const bool bOn = CVarAedirBlowGive.GetValueOnGameThread() != 0;
	const float TrunkGone = bOn ? 1.f - FMath::SmoothStep(0.f, FMath::Max(GiveTrunkBelowHold, 0.01f), StandHold - StandHoldMin) : 0.f;
	GiveTrunk = FMath::FInterpConstantTo(GiveTrunk, FMath::Lerp(1.f, GiveTrunkLeast, TrunkGone), DeltaTime, (1.f - GiveTrunkLeast) / FMath::Max(GiveTrunkSeconds, 0.01f));
	const float NeckGone = FMath::Clamp((1.f - GiveTrunk) / FMath::Max(1.f - GiveTrunkLeast, 0.05f), 0.f, 1.f);
	GiveNeck = FMath::FInterpConstantTo(GiveNeck, FMath::Lerp(1.f, GiveNeckLeast, FMath::SmoothStep(0.5f, 1.f, NeckGone)), DeltaTime, (1.f - GiveNeckLeast) / FMath::Max(GiveNeckSeconds, 0.01f));
}

void UAedirBalanceComponent::MulticastBlowCarry_Implementation(FName Bone, FVector Velocity)
{
	const UWorld* World = GetWorld();
	if (!World || !BodyMesh || !BodyControl || BodyMesh->GetBoneIndex(Bone) == INDEX_NONE)
	{
		return;
	}
	const FString Name = Bone.ToString();
	const bool bTrunk = Name.StartsWith(TEXT("spine")) || Name == TEXT("pelvis");
	CarryBone = Bone;
	CarryWay = Velocity.GetSafeNormal();
	CarryOff = BodyMesh->GetBoneLocation(Bone) - BodyControl->GetPoseLocation(Bone);
	CarrySince = World->GetTimeSeconds();
	CarryMost = 0.f;
	CarryMostAt = 0.f;
	CarrySpeed = static_cast<float>(Velocity.Size());
	if (CVarAedirBlowCarry.GetValueOnGameThread() == 0)
	{
		return;
	}
	const bool bLeft = Name.EndsWith(TEXT("_l"));
	const int32 Part = bTrunk ? 0 : Name.StartsWith(TEXT("head")) || Name.StartsWith(TEXT("neck")) ? 1
		: Name.StartsWith(TEXT("clavicle")) || Name.StartsWith(TEXT("upperarm")) || Name.StartsWith(TEXT("lowerarm")) || Name.StartsWith(TEXT("hand")) ? (bLeft ? 2 : 3) : INDEX_NONE;
	if (Part != INDEX_NONE)
	{
		PartSoftness[Part] = FMath::Max(PartSoftness[Part], BlowCarrySlack);
		PartSoftUntil[Part] = FMath::Max(PartSoftUntil[Part], World->GetTimeSeconds() + BlowCarrySlackSeconds);
		MotorUpdateTimer = 0.f;
	}
	if (bTrunk)
	{
		// Only the piece of the trunk struck: all that hangs from it is most of the body.
		if (FBodyInstance* Body = BodyMesh->GetBodyInstance(Bone); Body && Body->IsInstanceSimulatingPhysics())
		{
			Body->AddImpulse(Velocity, true);
		}
	}
	else
	{
		BodyMesh->AddImpulseToAllBodiesBelow(Velocity, Bone, true, true);
	}
}

void UAedirBalanceComponent::MulticastSoftBlow_Implementation(FName Bone, FVector Way, FVector Location, float Joules, float Recover)
{
	const UWorld* World = GetWorld();
	const float Soft = AedirHitSoftness();
	if (!World || !BodyMesh || !CharacterOwner || bIsRagdoll || Soft <= 0.f)
	{
		return;
	}
	// How far along the ranges, and for one lighter than the lightest what share of the least.
	const float Least = FMath::Max(static_cast<float>(SoftBlowJoulesMinMax.X), 0.1f);
	const float Along = FMath::Clamp((Joules - Least) / FMath::Max(static_cast<float>(SoftBlowJoulesMinMax.Y) - Least, 0.1f), 0.f, SoftBlowMostOver);
	const float Under = FMath::Clamp(Joules / Least, 0.f, 1.f);
	const auto Of = [&](const FVector2D& Range) { return FMath::Lerp(static_cast<float>(Range.X), static_cast<float>(Range.Y), Along) * Under; };
	const FString Name = Bone.ToString();
	const auto Is = [&Name](const TCHAR* Part) { return Name.StartsWith(Part); };
	const bool bLeft = Name.EndsWith(TEXT("_l"));
	const bool bHead = Is(TEXT("head")) || Is(TEXT("neck"));
	const bool bShoulder = Is(TEXT("clavicle")) || Is(TEXT("upperarm"));
	const bool bArm = bShoulder || Is(TEXT("lowerarm")) || Is(TEXT("hand"));
	const bool bLeg = Is(TEXT("thigh")) || Is(TEXT("calf")) || Is(TEXT("foot")) || Is(TEXT("ball"));
	const bool bChest = Is(TEXT("spine_04")) || Is(TEXT("spine_05"));
	const FTransform& Frame = CharacterOwner->GetActorTransform();
	const FVector Going = Frame.InverseTransformVectorNoScale(Way).GetSafeNormal2D();
	const FVector Off = Frame.InverseTransformPositionNoScale(Location);
	// Off its middle a blow turns the trunk the way it pushes that side.
	const float Round = FMath::Clamp(static_cast<float>(Off.X * Going.Y - Off.Y * Going.X) / 18.f, -1.f, 1.f);
	const float Degrees = Of(SoftTrunkDegreesMinMax) * Soft;
	// Away with the blow; over it, folding, for the belly and the flank; mostly round for a shoulder.
	const float Away = bChest ? 1.f : bShoulder ? 0.45f : bArm ? 0.25f : bHead ? 0.3f : bLeg ? 0.f : -0.9f;
	const float Turned = bShoulder ? 0.9f : bChest ? 0.5f : bArm || bHead ? 0.25f : 0.35f;
	FVector Bend(-Going.X * Degrees * Away, Going.Y * Degrees * Away, Round * Degrees * Turned);
	if (bLeg)
	{
		// The struck side goes down, the trunk a little over it.
		Bend.X -= Degrees * 0.35f;
		Bend.Y += Degrees * 0.5f * (bLeft ? -1.f : 1.f);
	}
	SoftSwayWanted = (SoftSwayWanted + Bend).GetClampedToMaxSize(SoftTrunkMostDegrees * Soft);
	const float Size = FMath::Max(static_cast<float>(CharacterOwner->GetActorScale3D().Z), 0.1f);
	const float SinkShare = bLeg ? 1.2f : bHead || bArm ? 0.5f : 1.f;
	SoftSinkWanted = FMath::Min(SoftSinkWanted + Of(SoftHipSinkCmMinMax) * SinkShare * Soft * Size, SoftHipSinkMostCm * Size);
	if (bHipsInitialized && !bArm)
	{
		HipsVelocity += FVector(Way.X, Way.Y, 0.0).GetSafeNormal() * (Of(SoftHipSpeedMinMax) * FMath::Min(Soft, 1.5f) * (bHead ? 0.4f : 1.f));
	}
	const auto Slacken = [&](int32 Part, float Share)
	{
		SoftSlack[Part] = FMath::Max(SoftSlack[Part], FMath::Clamp(Share, 0.f, 0.92f));
		SoftSlackSpeed[Part] = 0.f;
	};
	Slacken(6, Of(SoftBodySlackMinMax) * Soft);
	Slacken(1, Of(SoftNeckSlackMinMax) * Soft);
	if (bArm || bLeg)
	{
		Slacken((bArm ? 2 : 4) + (bLeft ? 0 : 1), Of(SoftLimbSlackMinMax) * Soft);
		// The limb struck goes along with the blow: the arm from there down, the thigh and the shin over the foot that stands.
		const FVector Speed = Way.GetSafeNormal() * (Of(SoftLimbSpeedMinMax) * Soft);
		if (bArm)
		{
			BodyMesh->AddImpulseToAllBodiesBelow(Speed, Is(TEXT("clavicle")) ? FName(bLeft ? TEXT("upperarm_l") : TEXT("upperarm_r")) : Bone, true, true);
		}
		else
		{
			for (const TCHAR* Part : { bLeft ? TEXT("thigh_l") : TEXT("thigh_r"), bLeft ? TEXT("calf_l") : TEXT("calf_r") })
			{
				if (FBodyInstance* Body = BodyMesh->GetBodyInstance(Part); Body && Body->IsInstanceSimulatingPhysics())
				{
					Body->AddImpulse(Speed, true);
				}
			}
		}
	}
	else if (!bHead)
	{
		Slacken(0, Of(SoftBodySlackMinMax) * Soft);
	}
	const double Now = World->GetTimeSeconds();
	const float Whole = Recover * FMath::Lerp(1.f, Soft, 0.5f);
	const float In = FMath::Min(SoftInSeconds, Whole * 0.35f);
	const float Held = In + Whole * FMath::Clamp(SoftHoldShare, 0.f, 0.8f);
	SoftBlowTime = Now;
	SoftHeldUntil = FMath::Max(SoftHeldUntil, Now + Held);
	SoftReturnSeconds = FMath::Max(Whole - Held, 0.15f);
	MotorUpdateTimer = 0.f;
	UE_CLOG(CVarAedirBlowGiveLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[SoftBlow] %s struck on %s with %.1f J: bends %s deg, sinks %.1f cm, back in %.2f s"), *GetNameSafe(GetOwner()), *Name, Joules, *SoftSwayWanted.ToCompactString(), SoftSinkWanted, Whole);
}

void UAedirBalanceComponent::StepSoftBlow(float DeltaTime)
{
	const UWorld* World = GetWorld();
	if (!World || bIsRagdoll || IsGettingUp())
	{
		SoftSway = SoftSwaySpeed = SoftSwayWanted = FVector::ZeroVector;
		SoftSink = SoftSinkSpeed = SoftSinkWanted = 0.f;
		for (int32 Part = 0; Part < 7; ++Part)
		{
			SoftSlack[Part] = SoftSlackSpeed[Part] = 0.f;
		}
		return;
	}
	const double Now = World->GetTimeSeconds();
	const bool bHeld = Now < SoftHeldUntil;
	if (!bHeld)
	{
		SoftSwayWanted = FVector::ZeroVector;
		SoftSinkWanted = 0.f;
	}
	// Springs damped just enough not to overshoot, worked out exactly for the step: nine tenths of the way in Seconds.
	const auto Spring = [DeltaTime](auto& Value, auto& Speed, auto Wanted, double Seconds)
	{
		const double Rate = 3.9 / FMath::Max(Seconds, 0.02);
		const double Decay = FMath::Exp(-Rate * DeltaTime);
		const auto OffBy = Value - Wanted;
		const auto Drive = Speed + OffBy * Rate;
		Value = Wanted + (OffBy + Drive * DeltaTime) * Decay;
		Speed = (Speed - Drive * (Rate * DeltaTime)) * Decay;
	};
	const double Back = SoftReturnSeconds;
	Spring(SoftSway.X, SoftSwaySpeed.X, SoftSwayWanted.X, bHeld ? SoftInSeconds : Back * SoftReturnPaces.X);
	Spring(SoftSway.Y, SoftSwaySpeed.Y, SoftSwayWanted.Y, bHeld ? SoftInSeconds : Back * SoftReturnPaces.X * 1.1);
	Spring(SoftSway.Z, SoftSwaySpeed.Z, SoftSwayWanted.Z, bHeld ? SoftInSeconds : Back * SoftReturnPaces.X * 0.85);
	Spring(SoftSink, SoftSinkSpeed, SoftSinkWanted, bHeld ? SoftInSeconds * 1.2 : Back * SoftReturnPaces.Y);
	for (int32 Part = 0; Part < 7 && !bHeld; ++Part)
	{
		if (SoftSlack[Part] > 0.f)
		{
			Spring(SoftSlack[Part], SoftSlackSpeed[Part], 0.f, Back * SoftReturnPaces.Z);
			SoftSlack[Part] = SoftSlack[Part] < 0.01f ? 0.f : SoftSlack[Part];
		}
	}
}

void UAedirBalanceComponent::KeepNeckInRange(float DeltaTime)
{
	const UWorld* World = GetWorld();
	if (AedirHitSoftness() <= 0.f || !World || World->GetTimeSeconds() - SoftBlowTime > SoftNeckWatchSeconds || bIsRagdoll || IsGettingUp() || !BodyControl || !BodyMesh || DeltaTime <= 0.f)
	{
		return;
	}
	FBodyInstance* Head = BodyMesh->GetBodyInstance(HeadBoneName);
	const FBodyInstance* Chest = BodyMesh->GetBodyInstance(TEXT("spine_05"));
	if (!Head || !Chest || !Head->IsInstanceSimulatingPhysics() || !Chest->IsInstanceSimulatingPhysics())
	{
		return;
	}
	// How far the head is off its place on the chest, as the pose has the two.
	const FQuat ChestNow = Chest->GetUnrealWorldTransform().GetRotation();
	const FQuat Place = ChestNow * BodyControl->GetPoseTransform(TEXT("spine_05")).GetRotation().Inverse() * BodyControl->GetPoseTransform(HeadBoneName).GetRotation();
	FQuat Turn = Head->GetUnrealWorldTransform().GetRotation() * Place.Inverse();
	Turn.EnforceShortestArcWith(FQuat::Identity);
	const FVector OffBy = Turn.ToRotationVector();
	const FVector Up = (Head->GetUnrealWorldTransform().GetLocation() - Chest->GetUnrealWorldTransform().GetLocation()).GetSafeNormal();
	const FVector Round = Up * FVector::DotProduct(OffBy, Up);
	FVector Spin = Head->GetUnrealWorldAngularVelocityInRadians();
	const FVector Carried = Chest->GetUnrealWorldAngularVelocityInRadians();
	bool bPast = false;
	const auto Stop = [&](const FVector& Part, double MostDegrees)
	{
		const double Past = Part.Size() - FMath::DegreesToRadians(MostDegrees);
		const FVector Out = Part.GetSafeNormal();
		// At its end the neck lets the head go no further, and brings it back what it is past.
		const double Allowed = -FMath::Min(Past * 8.0, 6.0);
		const double Goes = FVector::DotProduct(Spin - Carried, Out);
		if (Past > 0.0 && Goes > Allowed)
		{
			Spin += Out * (Allowed - Goes);
			bPast = true;
		}
	};
	Stop(Round, SoftNeckMostDegrees.X);
	Stop(OffBy - Round, SoftNeckMostDegrees.Y);
	if (bPast)
	{
		Head->SetAngularVelocityInRadians(Spin, false);
	}
}

void UAedirBalanceComponent::WatchBlowCarry()
{
	const UWorld* World = GetWorld();
	if (CarrySince < 0.0 || !World || !BodyMesh || !BodyControl)
	{
		return;
	}
	const float Since = static_cast<float>(World->GetTimeSeconds() - CarrySince);
	const float Along = static_cast<float>(FVector::DotProduct(BodyMesh->GetBoneLocation(CarryBone) - BodyControl->GetPoseLocation(CarryBone) - CarryOff, CarryWay));
	if (Along > CarryMost)
	{
		CarryMost = Along;
		CarryMostAt = Since;
	}
	if (Since >= 0.4f)
	{
		UE_CLOG(CVarAedirBlowCarryLog.GetValueOnGameThread() != 0, LogAedir, Log, TEXT("[Carry] %s's %s went %.1f cm along with the blow at %.2f s (given %.0f cm/s), %.1f cm off after %.2f s"), *GetNameSafe(GetOwner()), *CarryBone.ToString(), CarryMost, CarryMostAt, CarrySpeed, Along, Since);
		CarrySince = -1.0;
	}
}

void UAedirBalanceComponent::LogBlowGive() const
{
	const int32 Who = CVarAedirBlowGiveLog.GetValueOnGameThread();
	const UWorld* World = GetWorld();
	if (Who == 0 || !World || !CharacterOwner || !BodyMesh || !BodyCapsule || World->GetTimeSeconds() - LastBlowTime > 3.0 || (Who == 1 && !CharacterOwner->IsPlayerControlled()))
	{
		return;
	}
	const FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	const FVector Hips = Pelvis ? Pelvis->GetUnrealWorldTransform().GetLocation() : BodyMesh->GetBoneLocation(PelvisBoneName);
	const FVector Trunk = (BodyMesh->GetBoneLocation(TEXT("neck_01")) - BodyMesh->GetBoneLocation(PelvisBoneName)).GetSafeNormal();
	UE_LOG(LogAedir, Log, TEXT("[Give] %s t %.3f since %.3f hold %.3f owed %.3f sink %.1f hips %.1f cm falling %.0f cm/s trunk %.1f deg trunk muscle %.2f neck %.2f balance %.2f stagger %.2f felled %d down %d soft bend %s sink %.1f slack %.2f %.2f %.2f %.2f %.2f %.2f %.2f"), *GetNameSafe(GetOwner()), World->GetTimeSeconds(), World->GetTimeSeconds() - LastBlowTime,
		StandHold, HoldOwed, BlowSink, Hips.Z - (CharacterOwner->GetActorLocation().Z - BodyCapsule->GetScaledCapsuleHalfHeight()), Pelvis ? -Pelvis->GetUnrealWorldVelocity().Z : 0.0,
		FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Trunk.Z, -1.0, 1.0))), GiveTrunk, GiveNeck, Balance, StaggerSeconds, bFelled ? 1 : 0, bIsRagdoll ? 1 : 0, *SoftSway.ToCompactString(), SoftSink, SoftSlack[0], SoftSlack[1], SoftSlack[2], SoftSlack[3], SoftSlack[4], SoftSlack[5], SoftSlack[6]);
}

void UAedirBalanceComponent::ApplyHitReaction(const FAedirImpactInfo& Impact)
{
	if (!IsAuthoritative() || !CharacterOwner)
	{
		return;
	}

	if (const UWorld* BlowWorld = GetWorld())
	{
		const bool bSameRow = BlowWorld->GetTimeSeconds() - LastBlowTime < 10.0;
		FallBlowCount = bSameRow ? FallBlowCount + 1 : 1;
		FallBlowSumJoules = (bSameRow ? FallBlowSumJoules : 0.f) + Impact.EnergyJoules;
		FallBlowBone = Impact.Bone;
		FallBlowJoules = Impact.EnergyJoules;
		FallBlowHoldBefore = StandHold;
		LastBlowTime = BlowWorld->GetTimeSeconds();
	}
	const UAedirStatsComponent* StatsComponent = FindStats();
	const float Athletism = StatsComponent ? StatsComponent->Athletism : HitReactionDefaultAthletism;
	const float StaminaFraction = StatsComponent ? StatsComponent->GetStaminaFraction() : 1.f;

	// Worn down, the same blow throws the body further and costs it more of its balance.
	const float Weak = FMath::Lerp(HealthyHitShare, 1.f + LowHealthHitGain, GetHurtShare()) + TiredHitGain * GetTiredShare();
	const bool bHead = Impact.Zone == EAedirBodyZone::Head;
	float Loss = FMath::Min(ComputeBalanceLoss(Impact.Zone, Impact.EnergyJoules, Athletism, StaminaFraction) * Weak * (bHead ? HeadBalanceLossShare : 1.f) * HitBalanceLossShare, 1.f);
	if (Impact.bCannotFell)
	{
		Loss = FMath::Min(Loss, FMath::Max(Balance - UnfelledLeastBalance, 0.f));
		if (const UWorld* HitWorld = GetWorld())
		{
			UnfelledUntil = HitWorld->GetTimeSeconds() + UnfelledSeconds;
		}
	}
	ApplyBalanceImpact(Impact.Direction, Loss);
	// The blow loosens the hold on the hips for a moment: the body gives under it and sways back as the hold returns.
	if (!bIsRagdoll && !IsGettingUp())
	{
		const float Senses = StatsComponent ? FMath::Clamp(StatsComponent->GetConsciousnessFraction(), 0.f, 1.f) : 1.f;
		const float Frail = CVarAedirBlowWobble.GetValueOnGameThread() == 0 ? 1.f : 1.f + HitHoldWornGain * GetWornShare() + HitHoldDazedGain * (1.f - Senses);
		const float Force = FMath::Clamp((Impact.EnergyJoules - static_cast<float>(BlowGiveJoulesMinMax.X)) / FMath::Max(static_cast<float>(BlowGiveJoulesMinMax.Y - BlowGiveJoulesMinMax.X), 1.f), 0.f, 1.f);
		TakeHold(Loss * StandHoldBlowShare * Frail, Force);
		if (CVarAedirBlowGive.GetValueOnGameThread() != 0 && Loss > 0.f)
		{
			const float Where = bHead ? BlowSinkHeadShare : Impact.Zone == EAedirBodyZone::Torso ? 1.f : Impact.Zone == EAedirBodyZone::Leg ? BlowSinkLegShare : 0.f;
			const float Size = FMath::Max(static_cast<float>(CharacterOwner->GetActorScale3D().Z), 0.1f);
			BlowSinkWanted = FMath::Min(BlowSinkWanted + FMath::Lerp(static_cast<float>(BlowSinkCmMinMax.X), static_cast<float>(BlowSinkCmMinMax.Y), Force) * Where * Size * AedirOldGiveShare(), BlowSinkMostCm * Size);
		}
		// A hard blow to the body doubles it over and drives it back: the hold gives, and the trunk folds over toward where
		// the blow came from while the hips are pushed back.
		if (CVarAedirBlowWobble.GetValueOnGameThread() != 0 && Impact.Zone == EAedirBodyZone::Torso && Impact.EnergyJoules >= BodyBlowJoulesMinMax.X)
		{
			const float Hard = FMath::Clamp((Impact.EnergyJoules - static_cast<float>(BodyBlowJoulesMinMax.X)) / FMath::Max(static_cast<float>(BodyBlowJoulesMinMax.Y - BodyBlowJoulesMinMax.X), 1.f), 0.f, 1.f);
			TakeHold(FMath::Lerp(static_cast<float>(BodyBlowHoldDropMinMax.X), static_cast<float>(BodyBlowHoldDropMinMax.Y), Hard) * Frail, Force);
			const FVector Came = CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(-Impact.Direction).GetSafeNormal2D();
			// The sway's pitch bends the trunk back for positive, its roll to the right: folded toward where the blow came from.
			HitSwayVelocity.X -= AedirOldGiveShare() * static_cast<float>(Came.X) * BodyBlowFoldDegreesPerSecond * FMath::Lerp(0.5f, 1.f, Hard);
			HitSwayVelocity.Y += AedirOldGiveShare() * static_cast<float>(Came.Y) * BodyBlowFoldDegreesPerSecond * FMath::Lerp(0.5f, 1.f, Hard);
			StaggerSeconds = FMath::Max(StaggerSeconds, FMath::Lerp(static_cast<float>(BodyBlowStaggerSecondsMinMax.X), static_cast<float>(BodyBlowStaggerSecondsMinMax.Y), Hard));
			UE_LOG(LogAedir, Log, TEXT("[Stagger] %s doubles over from a %.0f J body blow: the hold at %.2f, staggering %.2f s."), *GetNameSafe(GetOwner()), Impact.EnergyJoules, StandHold, StaggerSeconds);
		}
	}
	if (const UWorld* WatchWorld = GetWorld())
	{
		RecoveryWatchSince = WatchWorld->GetTimeSeconds();
		RecoveryWatchLowest = Balance;
		RecoveryWatchFrom = CharacterOwner->GetActorLocation();
	}
	// The harder it was, and on the head, the slower the balance comes back for a moment.
	HitRecoveryScale = FMath::Min(HitRecoveryScale, FMath::Lerp(1.f, HardHitRecoveryShare, Loss) * (bHead ? HeadHitRecoveryShare : 1.f));

	if (Impact.Bone != NAME_None && BodyMesh)
	{
		const float ImpulseSize = FMath::Min(Impact.MassKg * Impact.RelativeSpeed * HitReactionBoneImpulseScale, HitReactionBoneImpulseMax) * Weak
			* (bIsRagdoll && !bHoisting ? DownBlowPushShare : 1.f) * (Impact.bCannotFell && !bIsRagdoll ? UnfelledBoneImpulseShare : 1.f);
		// A shoulder or an upper arm struck: the trunk takes most of it, so the arm is not flung up beside the head.
		const FString StruckName = Impact.Bone.ToString();
		const bool bShoulder = StruckName.StartsWith(TEXT("clavicle")) || StruckName.StartsWith(TEXT("upperarm"));
		MulticastBoneImpulse(Impact.Bone, Impact.Direction * (ImpulseSize * (bHead ? (CVarAedirNeckFirm.GetValueOnGameThread() != 0 ? NeckFirmHeadShare : FMath::Lerp(1.f, HitReactionHeadShare, AedirOldGiveShare())) : 1.f) * (bShoulder ? ShoulderBlowArmShare : 1.f)), Impact.Location);
		if (!bIsRagdoll && !IsGettingUp() && Impact.EnergyJoules > 0.f && AedirHitSoftness() > 0.f)
		{
			// Back in as long as it was hard; longer tired, worn or struck again while still bent.
			const float Along = FMath::Clamp((Impact.EnergyJoules - static_cast<float>(SoftBlowJoulesMinMax.X)) / FMath::Max(static_cast<float>(SoftBlowJoulesMinMax.Y - SoftBlowJoulesMinMax.X), 0.1f), 0.f, SoftBlowMostOver);
			const float Still = FMath::Clamp(static_cast<float>(SoftSway.Size()) / FMath::Max(static_cast<float>(SoftTrunkDegreesMinMax.Y), 1.f), 0.f, 1.f);
			const float Longer = 1.f + SoftTiredGain * GetTiredShare() + SoftWornGain * GetWornShare() + SoftAgainGain * Still;
			const float Recover = FMath::Min(FMath::Lerp(static_cast<float>(SoftRecoverSecondsMinMax.X), static_cast<float>(SoftRecoverSecondsMinMax.Y), Along) * Longer, SoftRecoverMostSeconds);
			MulticastSoftBlow(Impact.Bone, Impact.Direction, Impact.Location, Impact.EnergyJoules, Recover);
		}
		if (!bIsRagdoll && !IsGettingUp() && Impact.RelativeSpeed > 0.f)
		{
			const float Carry = FMath::Clamp(Impact.RelativeSpeed * BlowCarrySpeedShare, static_cast<float>(BlowCarrySpeedMinMax.X), static_cast<float>(BlowCarrySpeedMinMax.Y))
				* (Impact.Zone == EAedirBodyZone::Torso ? BlowCarryTrunkShare : 1.f);
			MulticastBlowCarry(Impact.Bone, Impact.Direction * Carry);
		}
		if (bShoulder)
		{
			// The highest part of the trunk that has a body of its own.
			for (const TCHAR* Upper : { TEXT("spine_05"), TEXT("spine_04"), TEXT("spine_03") })
			{
				if (BodyMesh->GetBodyInstance(Upper))
				{
					MulticastBoneImpulse(Upper, Impact.Direction * (ImpulseSize * (1.f - ShoulderBlowArmShare)), Impact.Location);
					break;
				}
			}
		}
		// A blow to the head snaps it aside and takes the neck and the top of the chest along: the head is light and held
		// by little, so the same blow moves it much further than it would a limb.
		if (Impact.Zone == EAedirBodyZone::Head && BodyMesh->GetBodyInstance(TEXT("spine_05")))
		{
			MulticastBoneImpulse(TEXT("spine_05"), Impact.Direction * (ImpulseSize * HitReactionHeadChestShare * FMath::Lerp(SoftHeadOnChestShare, 1.f, AedirOldGiveShare())), Impact.Location);
		}
		if (BodyMesh->GetBodyInstance(TEXT("spine_03")) && Impact.Bone != TEXT("spine_03"))
		{
			MulticastBoneImpulse(TEXT("spine_03"), Impact.Direction * (ImpulseSize * HitReactionTrunkShare * (bHead ? FMath::Lerp(SoftHeadOnChestShare, 1.f, AedirOldGiveShare()) : 1.f)), Impact.Location);
		}
	}

	// The head is knocked the way the blow went.
	if (APlayerController* Viewer = Cast<APlayerController>(CharacterOwner->GetController()))
	{
		const float Kick = FMath::Min(Impact.EnergyJoules * HitReactionViewDegreesPerJoule, HitReactionViewMaxDegrees);
		const FVector Local = CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(Impact.Direction);
		Viewer->SetControlRotation(Viewer->GetControlRotation() + FRotator(static_cast<float>(Local.Z - Local.X * 0.5) * Kick, static_cast<float>(Local.Y) * Kick, 0.f));
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const bool bKnockedDown = !Impact.bCannotFell && Impact.EnergyJoules >= GetKnockdownEnergy(Impact.Zone) * FMath::Lerp(HealthyKnockdownShare, LowHealthKnockdownShare, GetHurtShare()) * FMath::Lerp(1.f, TiredKnockdownShare, GetTiredShare());
	bool bStaggered = false;

	// Struck while being hauled up by the hips, the pull weakens and the body sinks under its weight; a blow that would fell
	// it lets go of it altogether.
	if (bIsRagdoll && bHoisting)
	{
		if (bKnockedDown || Loss >= GetUpKnockLoss)
		{
			GetUpLift = 0.f;
			StopHoist(TEXT("knocked down"));
			// It lets go at once, the legs first: tightening down over HoistTenseSeconds, they pushed the broken crouch straight.
			HoistTense = 0.f;
			KnockLegSlackLeft = KnockLegSlackSeconds;
		}
		else
		{
			GetUpLift = FMath::Max(GetUpLift - Loss * GetUpBlowLiftLoss, 0.f);
			// And it is set back through the steps it had come.
			HoistProgress = FMath::Max(HoistProgress - Loss * GetUpBlowStepLoss, 0.f);
			UE_LOG(LogAedir, Log, TEXT("[GetUp] %s is struck being hauled up, losing %.2f of its balance: lift %.2f, back to step %.2f"), *GetNameSafe(GetOwner()), Loss, GetUpLift, HoistProgress);
			OnHitReaction.Broadcast(Impact.Zone, Impact.EnergyJoules, false, false);
			return;
		}
	}
	// Struck while getting up, the body is not felled outright: it lifts itself the less, and may sink back under it.
	if (!bKnockedDown && !bIsRagdoll && IsGettingUp())
	{
		GetUpLift = FMath::Max(GetUpLift - Loss * GetUpBlowLiftLoss, 0.f);
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s is struck getting up, losing %.2f of its balance: lift %.2f"), *GetNameSafe(GetOwner()), Loss, GetUpLift);
		OnHitReaction.Broadcast(Impact.Zone, Impact.EnergyJoules, false, false);
		return;
	}

	if (bKnockedDown)
	{
		// Only a crushing blow on the head drops it at once.
		const bool bGivesWay = CVarAedirBlowGive.GetValueOnGameThread() != 0 && !IsGettingUp() && !(bHead && Impact.EnergyJoules >= GetKnockdownEnergy(Impact.Zone) * FellAtOnceHeadTimes);
		if (!bIsRagdoll)
		{
			// Standing, the hold goes at once and the body is thrown, folding and going over under its own weight; getting up,
			// it is laid out where it is.
			if (IsGettingUp())
			{
				EnterRagdoll(MinRagdollSeconds + HitReactionKnockdownExtraSeconds);
			}
			else
			{
				bFelled = true;
				FelledLeft = FelledMostSeconds;
				FelledDownSeconds = MinRagdollSeconds + HitReactionKnockdownExtraSeconds;
				if (bGivesWay)
				{
					FelledFor = 0.f;
					FelledFromHold = StandHold;
					FellSeconds = FMath::Lerp(static_cast<float>(FellSecondsMinMax.Y), static_cast<float>(FellSecondsMinMax.X), FMath::Clamp(Impact.EnergyJoules / FMath::Max(GetKnockdownEnergy(Impact.Zone), 1.f) - 1.f, 0.f, 1.f));
					FelledLeft = FellSeconds + FelledMostSeconds;
					HoldOwed = 0.f;
					HoldOwedSpeed = 0.f;
				}
				else
				{
					FellSeconds = 0.f;
					StandHold = FMath::Clamp(StandHoldMin, 0.f, 1.f);
				}
				UE_LOG(LogAedir, Log, TEXT("[Fall] %s is felled by a %.0f J blow: the hold goes and the body is thrown over."), *GetNameSafe(GetOwner()), Impact.EnergyJoules);
			}
			// The legs give and the body goes over the way the blow drove it: back from a blow in front, face down from one behind.
			const FVector PlanarDirection = FVector(Impact.Direction.X, Impact.Direction.Y, 0.f).GetSafeNormal();
			if (!PlanarDirection.IsNearlyZero())
			{
				MulticastTopple(PlanarDirection * (ComputeStaggerSpeed(Impact.EnergyJoules) * KnockdownToppleShare * Impact.ThrowShare * (bGivesWay ? FellShoveShare : 1.f)));
			}
		}
		else
		{
			const float ElapsedRagdoll = static_cast<float>(Now - RagdollStartTime);
			CurrentRagdollMinSeconds = FMath::Max(CurrentRagdollMinSeconds, ElapsedRagdoll + HitReactionKnockdownExtraSeconds);
		}
	}
	else if (!bIsRagdoll && ShouldStagger(Loss))
	{
		bStaggered = true;
		StaggerSeconds = FMath::Lerp(HitReactionStaggerMinSeconds, HitReactionStaggerMaxSeconds, Loss);

		const FVector PlanarDirection = FVector(Impact.Direction.X, Impact.Direction.Y, 0.f).GetSafeNormal();
		// The feet stay on the ground and are driven back a step; the hips are knocked further and swing back over them.
		UCharacterMovementComponent* Movement = CharacterOwner->GetCharacterMovement();
		if (!PlanarDirection.IsNearlyZero() && Movement)
		{
			float Speed = ComputeStaggerSpeed(Impact.EnergyJoules) * Weak * Impact.ThrowShare;
			if (Impact.bCannotFell)
			{
				const float BodyKg = FMath::Max(BodyMesh ? BodyMesh->CalculateMass() : 0.f, 40.f);
				Speed = FMath::Min(Speed, Impact.MassKg * Impact.RelativeSpeed / BodyKg * UnfelledPushShare);
			}
			Movement->AddImpulse(PlanarDirection * (Speed * StaggerFeetShare), true);
			if (bHipsInitialized)
			{
				HipsVelocity += PlanarDirection * (Speed * StaggerHipsShare);
			}
			if (FBodyInstance* PhysicalHips = bHipJointActive ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr)
			{
				PhysicalHips->AddImpulse(PlanarDirection * (Speed * StaggerHipsShare), true);
			}
		}
	}

	DazeSeconds = FMath::Max(DazeSeconds, ComputeDazeSeconds(Impact.Zone, Impact.EnergyJoules));

	OnHitReaction.Broadcast(Impact.Zone, Impact.EnergyJoules, bStaggered, bKnockedDown);
}

FString UAedirBalanceComponent::DescribeStandHold() const
{
	// The parts furthest off their pose, against the hips' own: a limb caught on something strains against the hold.
	FString Astray;
	if (BodyMesh && BodyControl)
	{
		const FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
		const FVector HipsOff = Pelvis ? Pelvis->GetUnrealWorldTransform().GetLocation() - BodyControl->GetPoseLocation(PelvisBoneName) : FVector::ZeroVector;
		TArray<TPair<float, FString>> Parts;
		for (const FBodyInstance* Body : BodyMesh->Bodies)
		{
			const FName Bone = Body && Body->BodySetup.IsValid() ? Body->BodySetup->BoneName : NAME_None;
			if (Bone == NAME_None || !Body->IsValidBodyInstance())
			{
				continue;
			}
			const FTransform Pose = BodyControl->GetPoseTransform(Bone);
			const FTransform Real = Body->GetUnrealWorldTransform();
			const FVector Off = Real.GetLocation() - Pose.GetLocation();
			const float Turn = FMath::RadiansToDegrees(static_cast<float>(Pose.GetRotation().AngularDistance(Real.GetRotation())));
			Parts.Emplace(static_cast<float>((Off - HipsOff).Size()) + Turn * 0.3f, FString::Printf(TEXT("%s %.0f cm %.0f deg%s"), *Bone.ToString(), Off.Size(), Turn, Body->IsInstanceSimulatingPhysics() ? TEXT("") : TEXT(" held")));
		}
		Parts.Sort([](const TPair<float, FString>& A, const TPair<float, FString>& B) { return A.Key > B.Key; });
		Astray = FString::Printf(TEXT("hips off %s;"), *HipsOff.ToCompactString());
		for (int32 Index = 0; Index < FMath::Min(Parts.Num(), 8); ++Index)
		{
			Astray += TEXT(" ") + Parts[Index].Value + TEXT(",");
		}
	}
	return Astray + TEXT(" | ") + DescribeHold();
}

FString UAedirBalanceComponent::DescribeHold() const
{
	return FString::Printf(TEXT("hold %.2f (capture lets %.2f), balance %.2f, capture %.1f cm out, weight %.1f cm out, held off %.1f cm (raw turn %s, hips %s), settling %d sink %.1f, grounded %d"),
		StandHold, CaptureHoldTarget, Balance, CaptureOutCm, ToppleOutCm, CaptureHoldShift.Size2D(), *RawHold.ToCompactString(), *RawHipPull.ToCompactString(), bSettleHolding ? 1 : 0, SettleSinkNow, bSupportGrounded ? 1 : 0);
}

int32 UAedirBalanceComponent::PickHoistPressHand() const
{
	const AAedirCreature* Self = Cast<AAedirCreature>(CharacterOwner);
	const UAedirGaitComponent* Gait = Self ? Self->FindComponentByClass<UAedirGaitComponent>() : nullptr;
	if (CVarAedirPressGetUp.GetValueOnGameThread() == 0 || !Gait || !BodyMesh)
	{
		return -1;
	}
	// The other hand has to be there to push with.
	const auto Can = [&](int32 Side) { return Gait->IsPressingWound(Side) && !(Self->Wounds && Self->Wounds->HasUselessArm(Side == 1)); };
	const bool bLeft = Can(0);
	const bool bRight = Can(1);
	if (bLeft && bRight)
	{
		// Both on it: the one nearer the ground goes down to it.
		return BodyMesh->GetBoneLocation(TEXT("hand_l")).Z <= BodyMesh->GetBoneLocation(TEXT("hand_r")).Z ? 1 : 0;
	}
	return bLeft ? 0 : bRight ? 1 : -1;
}

float UAedirBalanceComponent::GetHoistHandReach(int32 Side) const
{
	if (!bHoisting || HoistHand < 0 || Side == HoistFreeHand || HoistFreeHand == AedirBothHands)
	{
		return 0.f;
	}
	const float Late = Side == HoistHand || HoistFreeHand >= 0 ? 0.f : HoistSecondHandLateSeconds;
	return FMath::Clamp((HoistHeldSeconds * HoistPace - HoistHandDelaySeconds - Late) / FMath::Max(CVarAedirGetUpGather.GetValueOnGameThread() != 0 ? FMath::Max(HoistHandReachSeconds, HoistHandLeaveSeconds) : HoistHandReachSeconds, 0.01f), 0.f, 1.f);
}

float UAedirBalanceComponent::GetHoistHandStay(int32 Side) const
{
	return bHoisting && CVarAedirGetUpGather.GetValueOnGameThread() != 0 ? 1.f - FMath::SmoothStep(0.f, 1.f, GetHoistHandReach(Side)) : (bHoisting ? 0.f : 1.f);
}

float UAedirBalanceComponent::GetTiredShare() const
{
	const UAedirStatsComponent* StatsComponent = FindStats();
	if (!StatsComponent || TiredFrom <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	return FMath::Clamp((TiredFrom - StatsComponent->GetStaminaFraction()) / TiredFrom, 0.f, 1.f);
}

float UAedirBalanceComponent::GetWornShare() const
{
	const UAedirStatsComponent* StatsComponent = FindStats();
	if (!StatsComponent)
	{
		return 0.f;
	}
	const float Health = FMath::Clamp(StatsComponent->GetHealth() / FMath::Max(StatsComponent->GetMaxHealth(), 1.f), 0.f, 1.f);
	return FMath::Clamp(0.5f * (1.f - Health) + 0.5f * (1.f - StatsComponent->GetStaminaFraction()), 0.f, 1.f);
}

float UAedirBalanceComponent::GetHurtShare() const
{
	const UAedirStatsComponent* StatsComponent = FindStats();
	if (!StatsComponent || LowHealthFrom <= KINDA_SMALL_NUMBER)
	{
		return 0.f;
	}
	return FMath::Clamp((LowHealthFrom - StatsComponent->GetHealthFraction()) / LowHealthFrom, 0.f, 1.f);
}

float UAedirBalanceComponent::ComputeBalanceLoss(EAedirBodyZone Zone, float EnergyJoules, float Athletism, float StaminaFraction)
{
	const float EnergyShare = FMath::Clamp(EnergyJoules / HitReactionZoneEnergyRef(Zone), 0.f, 1.f);
	const float AthleticsFactor = 1.f - HitReactionAthleticsLossScale * FMath::Clamp(Athletism / HitReactionAthleticsCap, 0.f, 1.f);
	const float StaminaFactor = 1.f + HitReactionStaminaLossScale * (1.f - FMath::Clamp(StaminaFraction, 0.f, 1.f));

	return FMath::Clamp(EnergyShare * AthleticsFactor * StaminaFactor, 0.f, 1.f);
}

bool UAedirBalanceComponent::ShouldStagger(float BalanceLoss)
{
	return BalanceLoss >= HitReactionStaggerThreshold;
}

float UAedirBalanceComponent::GetKnockdownEnergy(EAedirBodyZone Zone)
{
	switch (Zone)
	{
	// A blow that lays a man out at once: a club full on the head, a charge into the chest. Lesser blows unbalance him and he
	// goes down only if he cannot catch himself.
	case EAedirBodyZone::Head: return 480.f;
	case EAedirBodyZone::Torso: return 650.f;
	case EAedirBodyZone::Arm: return 1400.f;
	case EAedirBodyZone::Leg: return 300.f;
	default: checkNoEntry(); return 220.f;
	}
}

float UAedirBalanceComponent::ComputeDazeSeconds(EAedirBodyZone Zone, float EnergyJoules)
{
	if (Zone != EAedirBodyZone::Head)
	{
		return 0.f;
	}

	return FMath::Clamp(EnergyJoules / HitReactionDazeEnergyRef, 0.f, 1.f) * HitReactionDazeMaxSeconds;
}

float UAedirBalanceComponent::ComputeStaggerSpeed(float EnergyJoules)
{
	return FMath::Clamp(EnergyJoules * HitReactionStaggerSpeedPerJoule, 0.f, HitReactionStaggerSpeedMax);
}

float UAedirBalanceComponent::GetBalance() const
{
	return Balance;
}

bool UAedirBalanceComponent::IsRagdoll() const
{
	return bIsRagdoll;
}

bool UAedirBalanceComponent::IsStaggering() const
{
	return StaggerSeconds > 0.f;
}

bool UAedirBalanceComponent::IsDazed() const
{
	return DazeSeconds > 0.f;
}

float UAedirBalanceComponent::GetDazeSeconds() const
{
	return DazeSeconds;
}

float UAedirBalanceComponent::GetDazeFactor() const
{
	// Dazed by the last blow, or groggy from senses that have not all come back yet: below two thirds of them the body moves,
	// swings and stands ever worse.
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	const float Senses = Creature && Creature->Stats ? Creature->Stats->GetConsciousnessFraction() : 1.f;
	const float Groggy = FMath::Clamp((AedirGroggyBelow - Senses) / AedirGroggyBelow, 0.f, 1.f) * AedirGroggyMaxDaze;
	return FMath::Max(FMath::Clamp(DazeSeconds / HitReactionDazeMaxSeconds, 0.f, 1.f), Groggy);
}

FRotator UAedirBalanceComponent::GetPelvisLean() const
{
	// The stagger's tip after the weight comes on top of the lean, up to both their most.
	const double Most = MaxLeanDegrees + StaggerTiltMaxDegrees;
	return FRotator(FMath::Clamp(CurrentLean.Pitch + StaggerTilt.Pitch, -Most, Most), CurrentLean.Yaw, FMath::Clamp(CurrentLean.Roll + StaggerTilt.Roll, -Most, Most));
}

FVector UAedirBalanceComponent::GetCenterOfMassWorld() const
{
	return CenterOfMassWorld;
}

float UAedirBalanceComponent::GetSupportMargin() const
{
	return SupportMargin;
}

bool UAedirBalanceComponent::IsCenterOfMassOutsideSupport() const
{
	return bSupportGrounded && SupportMargin < 0.f;
}

bool UAedirBalanceComponent::GetRecoveryStepRequest(FVector& OutDirectionWorld, float& OutUrgency) const
{
	if (bIsRagdoll || IsGettingUp())
	{
		return false;
	}
	// Lying down on purpose, the body does not step after its weight: it is let down.
	// On its knees it has no foot to step with: its weight past them, it goes over.
	if (LieDownShare > 0.f || AedirKneelShare(CharacterOwner) > 0.f)
	{
		return false;
	}
	// The weight falling past the feet is caught with a step out to where it falls to: from one calm step a little past
	// them to quick hurried ones far past.
	// Just put somewhere else at once, the weight read off a body still arriving is not past any feet: stepping after it
	// was what threw the body off its balance. A blow is still stepped after.
	const bool bArrived = JumpArriveLeft <= 0.f;
	if (bArrived && CaptureOutCm >= CaptureStepOutCmMinMax.X && !CaptureWay.IsNearlyZero())
	{
		OutDirectionWorld = CaptureWay;
		OutUrgency = FMath::Clamp((CaptureOutCm - static_cast<float>(CaptureStepOutCmMinMax.X)) / FMath::Max(static_cast<float>(CaptureStepOutCmMinMax.Y - CaptureStepOutCmMinMax.X), 0.1f), 0.f, 1.f);
		return true;
	}
	// The weight gone past the feet is caught with a step out under it, the further past the more hurried.
	if (bArrived && ToppleOutCm >= ToppleStepFromCm && !ToppleWay.IsNearlyZero())
	{
		OutDirectionWorld = ToppleWay;
		OutUrgency = FMath::Clamp(0.3f + ToppleOutCm / FMath::Max(ToppleFallOutsideCm, 1.f), 0.3f, 1.f);
		return true;
	}
	// Knocked off balance by a blow, the body steps the way it was driven to get its feet back under it, whether or not
	// its centre of mass has yet left the feet: that is what keeps it standing.
	if (Balance < AedirStepCatchBelowBalance && !LeanDirection.IsNearlyZero())
	{
		const FVector Local(LeanDirection.X, LeanDirection.Y, 0.f);
		OutDirectionWorld = GetOwner()->GetActorTransform().TransformVectorNoScale(Local).GetSafeNormal2D();
		OutUrgency = FMath::Clamp((AedirStepCatchBelowBalance - Balance) / AedirStepCatchBelowBalance + 0.3f, 0.3f, 1.f);
		return !OutDirectionWorld.IsNearlyZero();
	}
	if (!bArrived || !bSupportGrounded || SupportMargin >= ComBalanceRecoveryMarginCm || ComOffsetDirection.IsNearlyZero())
	{
		return false;
	}

	// Finding its feet after getting up, the weight off them is caught with a step however steady the body feels.
	if (bSettleHolding)
	{
		if (SupportMargin >= -SettleStepMarginCm)
		{
			return false;
		}
		OutDirectionWorld = ComOffsetDirection;
		OutUrgency = FMath::Clamp(-SupportMargin / ComBalanceFullLossMarginCm + 0.3f, 0.3f, 1.f);
		return true;
	}
	// A body that is steady and unhurt does not reach with a foot for a weight still over its feet; once past them it is
	// falling, steady or not, and a foot goes out to catch it.
	if (Balance > ComBalanceSteadyBalance && StaggerSeconds <= 0.f && SupportMargin >= 0.f)
	{
		return false;
	}

	OutDirectionWorld = ComOffsetDirection;
	OutUrgency = FMath::Clamp(-SupportMargin / ComBalanceFullLossMarginCm, 0.f, 1.f);
	return true;
}

bool UAedirBalanceComponent::GetProtectiveReflex(float& OutAlpha, FVector& OutGroundTargetWorld) const
{
	// Mortally wounded the hands stay pressed to the wound: they do not go out to break the fall (nor the trunk with them).
	const bool bActive = ProtectiveAlpha > KINDA_SMALL_NUMBER && !IsMortallyWounded();
	OutAlpha = bActive ? ProtectiveAlpha : 0.f;
	OutGroundTargetWorld = bActive ? ProtectiveGroundWorld : FVector::ZeroVector;
	return bActive;
}

void UAedirBalanceComponent::ComputeConvexHull2D(const TArray<FVector2D>& Points, TArray<FVector2D>& OutHull)
{
	OutHull.Reset();

	TArray<FVector2D, TInlineAllocator<32>> Sorted(Points);
	Sorted.Sort([](const FVector2D& A, const FVector2D& B)
	{
		return A.X < B.X || (A.X == B.X && A.Y < B.Y);
	});

	int32 UniqueCount = 0;
	for (int32 Index = 0; Index < Sorted.Num(); ++Index)
	{
		if (UniqueCount == 0 || !Sorted[Index].Equals(Sorted[UniqueCount - 1]))
		{
			Sorted[UniqueCount++] = Sorted[Index];
		}
	}
	Sorted.SetNum(UniqueCount);

	if (Sorted.Num() < 3)
	{
		OutHull.Append(Sorted);
		return;
	}

	// Andrew's monotone chain: lower hull left to right, then upper hull right to left.
	TArray<FVector2D, TInlineAllocator<64>> Chain;
	Chain.Reserve(Sorted.Num() * 2);
	for (const FVector2D& Point : Sorted)
	{
		while (Chain.Num() >= 2 && ComBalanceCross(Chain[Chain.Num() - 2], Chain.Last(), Point) <= 0.0)
		{
			Chain.Pop();
		}
		Chain.Add(Point);
	}

	const int32 LowerCount = Chain.Num() + 1;
	for (int32 Index = Sorted.Num() - 2; Index >= 0; --Index)
	{
		const FVector2D& Point = Sorted[Index];
		while (Chain.Num() >= LowerCount && ComBalanceCross(Chain[Chain.Num() - 2], Chain.Last(), Point) <= 0.0)
		{
			Chain.Pop();
		}
		Chain.Add(Point);
	}

	// The last point repeats the first one.
	Chain.Pop();
	OutHull.Append(Chain);
}

float UAedirBalanceComponent::ComputeSupportMargin(const TArray<FVector2D>& Hull, const FVector2D& Point)
{
	const int32 Count = Hull.Num();
	if (Count == 0)
	{
		return -TNumericLimits<float>::Max();
	}

	if (Count == 1)
	{
		return -static_cast<float>((Point - Hull[0]).Size());
	}

	if (Count == 2)
	{
		return -static_cast<float>(ComBalanceDistanceToSegment(Point, Hull[0], Hull[1]));
	}

	// The hull is counter-clockwise, so a point is inside when it lies left of every edge.
	bool bInside = true;
	double MinEdgeDistance = TNumericLimits<double>::Max();
	double NearestBoundary = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FVector2D& A = Hull[Index];
		const FVector2D& B = Hull[(Index + 1) % Count];
		const double EdgeLength = (B - A).Size();
		if (EdgeLength <= UE_SMALL_NUMBER)
		{
			continue;
		}

		const double Side = ComBalanceCross(A, B, Point) / EdgeLength;
		if (Side < 0.0)
		{
			bInside = false;
		}
		MinEdgeDistance = FMath::Min(MinEdgeDistance, Side);
		NearestBoundary = FMath::Min(NearestBoundary, ComBalanceDistanceToSegment(Point, A, B));
	}

	return bInside ? static_cast<float>(MinEdgeDistance) : -static_cast<float>(NearestBoundary);
}

float UAedirBalanceComponent::ComputeComBalanceLoss(float MarginCm, float DeltaSeconds)
{
	if (MarginCm >= 0.f)
	{
		return 0.f;
	}

	return FMath::Clamp(-MarginCm / ComBalanceFullLossMarginCm, 0.f, 1.f) * ComBalanceMaxLossPerSecond * DeltaSeconds;
}

void UAedirBalanceComponent::AddLeanDirection(const FVector& WorldDirection, float Magnitude)
{
	const FVector LocalDirection = GetOwner()->GetActorTransform().InverseTransformVectorNoScale(WorldDirection);
	const FVector2D PlanarDirection = FVector2D(LocalDirection.X, LocalDirection.Y).GetSafeNormal();
	LeanDirection = (LeanDirection + PlanarDirection * Magnitude).GetClampedToMaxSize(1.f);
}

void UAedirBalanceComponent::DistrustCenterOfMass()
{
	ComDistrustSeconds = FMath::Max(ComDistrustSeconds, AedirComDistrustSeconds);
	ComDistrustSamples = AedirComDistrustSamples;
	ComSampleTimer = 0.f;
}

bool UAedirBalanceComponent::IsCenterOfMassTrusted() const
{
	return ComDistrustSeconds <= 0.f && ComDistrustSamples <= 0;
}

void UAedirBalanceComponent::FindOwnComponents()
{
	if (bOwnComponentsFound || !CharacterOwner)
	{
		return;
	}
	bOwnComponentsFound = true;
	OwnCombat = CharacterOwner->FindComponentByClass<UAedirCombatComponent>();
	OwnInteraction = CharacterOwner->FindComponentByClass<UAedirInteractionComponent>();
	OwnGait = CharacterOwner->FindComponentByClass<UAedirGaitComponent>();
	OwnFistArms = CharacterOwner->FindComponentByClass<UAedirFistArms>();
}

// Sampled every frame, not at the 10 a second it once was: the capture point it reads decides when a catch step goes out
// and how fast the hold gives, and a tenth of a second late a fast fall (a sideways stop) was past the feet before the
// step began. The ground under the feet is traced each time too: a foot just come down counts at once as support.
void UAedirBalanceComponent::SampleCenterOfMass(float SinceLast, bool bCadence)
{
	ComDistrustSamples = bCadence && ComDistrustSeconds <= 0.f ? FMath::Max(ComDistrustSamples - 1, 0) : ComDistrustSamples;
	bSupportGrounded = false;
	SupportMargin = 0.f;
	ComOffsetDirection = FVector::ZeroVector;
	ComFromFeetLocal = FVector2D::ZeroVector;
	ComDriftLocal = FVector2D::ZeroVector;
	ComEdgeCm = 100.f;
	bComEdgeCounts = false;

	if (bIsRagdoll || !BodyMesh || !CharacterOwner)
	{
		ToppleOutCm = 0.f;
		CaptureOutCm = 0.f;
		return;
	}

	// Mass-weighted mean over every body, the pelvis included.
	FVector WeightedSum = FVector::ZeroVector;
	// And where the bodies really are and how fast they go, for the capture point.
	FVector RealSum = FVector::ZeroVector;
	FVector RealVelocitySum = FVector::ZeroVector;
	double TotalMass = 0.0;
	// What each body is, read once for the bodies as made (not looked up by name every frame for every body).
	const UObject* BodiesAsset = BodyMesh->GetPhysicsAsset();
	if (SampleBoneIndex.Num() != BodyMesh->Bodies.Num() || SampleBodiesAsset.Get() != BodiesAsset)
	{
		SampleBodiesAsset = BodiesAsset;
		SampleBoneIndex.SetNum(BodyMesh->Bodies.Num());
		SampleOwnArm.SetNum(BodyMesh->Bodies.Num());
		for (int32 Index = 0; Index < BodyMesh->Bodies.Num(); ++Index)
		{
			const FBodyInstance* Body = BodyMesh->Bodies[Index];
			const FName BoneName = Body && Body->BodySetup.IsValid() ? Body->BodySetup->BoneName : NAME_None;
			SampleBoneIndex[Index] = BoneName != NAME_None ? BodyMesh->GetBoneIndex(BoneName) : INDEX_NONE;
			SampleOwnArm[Index] = BoneName != NAME_None && (BodyMesh->BoneIsChildOf(BoneName, TEXT("clavicle_l")) || BodyMesh->BoneIsChildOf(BoneName, TEXT("clavicle_r"))
				|| BoneName == TEXT("clavicle_l") || BoneName == TEXT("clavicle_r"));
		}
	}
	const FTransform& MeshToWorld = BodyMesh->GetComponentTransform();
	for (int32 BodyIndex = 0; BodyIndex < BodyMesh->Bodies.Num(); ++BodyIndex)
	{
		const FBodyInstance* Body = BodyMesh->Bodies[BodyIndex];
		const float Mass = Body ? Body->GetBodyMass() : 0.f;
		if (Mass <= 0.f)
		{
			continue;
		}

		// The animated bone location is used, not the simulated body: legs and spine follow the pose while balanced,
		// and crouching or reaching would otherwise move the simulated centre of mass away from the pose-driven feet.
		const int32 BoneIndex = SampleBoneIndex[BodyIndex];
		const FVector PoseLocation = BoneIndex != INDEX_NONE && BodyMesh->GetComponentSpaceTransforms().IsValidIndex(BoneIndex)
			? MeshToWorld.TransformPosition(BodyMesh->GetComponentSpaceTransforms()[BoneIndex].GetLocation())
			: Body->GetCOMPosition();
		// Pushed about by blows, the bodies are where the weight really is.
		// Finding its feet, the body is not yet where the pose has it: its weight is where its bodies are.
		const FVector BodyLocation = Body->IsInstanceSimulatingPhysics() ? FMath::Lerp(PoseLocation, Body->GetCOMPosition(), bSettleHolding ? 1.f : ComPhysicalShare) : PoseLocation;
		WeightedSum += BodyLocation * Mass;
		const bool bReal = Body->IsInstanceSimulatingPhysics();
		RealSum += (bReal ? Body->GetCOMPosition() : PoseLocation) * Mass;
		// The body's own arms (and what they swing) it moves knowing it, and stands against as it does: their speed does not
		// carry its weight off, only where they are.
		const bool bOwnArm = SampleOwnArm[BodyIndex];
		RealVelocitySum += (bReal && !bOwnArm ? Body->GetUnrealWorldVelocity() : CharacterOwner->GetVelocity()) * Mass;
		TotalMass += Mass;
	}

	// With nothing to judge by, nothing is past the feet. (Both are otherwise kept through a frame with a foot in the air on
	// purpose, judged as they were on both feet; left over here, a body in the air went on reading the last of them.)
	if (TotalMass <= UE_SMALL_NUMBER)
	{
		ToppleOutCm = 0.f;
		CaptureOutCm = 0.f;
		return;
	}
	CenterOfMassWorld = WeightedSum / TotalMass;
	CapturePointWorld = CenterOfMassWorld;
	// A trunk thrown off the feet carries the weight on the way it goes.
	if (const FBodyInstance* Trunk = BodyMesh->GetBodyInstance(TEXT("spine_03")); Trunk && Trunk->IsInstanceSimulatingPhysics())
	{
		const FVector Thrown = Trunk->GetUnrealWorldVelocity() - CharacterOwner->GetVelocity();
		CenterOfMassWorld += FVector(Thrown.X, Thrown.Y, 0.0) * ComCarrySeconds;
	}

	TArray<FVector2D>& SupportPoints = SampleSupportPoints;
	SupportPoints.Reset();
	AddFootSupportPoints(FootLeftBone, BallLeftBone, SupportPoints);
	AddFootSupportPoints(FootRightBone, BallRightBone, SupportPoints);
	const float KneelShare = AedirKneelShare(CharacterOwner);
	if (KneelShare > 0.f)
	{
		AddKneeSupportPoints(SupportPoints);
	}
	if (SupportPoints.Num() == 0)
	{
		ToppleOutCm = 0.f;
		CaptureOutCm = 0.f;
		return;
	}

	TArray<FVector2D>& Hull = SampleHull;
	ComputeConvexHull2D(SupportPoints, Hull);
	SupportAreaCm2 = 0.f;
	for (int32 Index = 0; Index < Hull.Num(); ++Index)
	{
		SupportAreaCm2 += 0.5f * static_cast<float>(FVector2D::CrossProduct(Hull[Index], Hull[(Index + 1) % Hull.Num()]));
	}

	const FVector2D ComXY(CenterOfMassWorld.X, CenterOfMassWorld.Y);
	// Every distance of the weight from the feet is measured for a body of the usual size: a bigger one's weight is as much
	// further off for the same lean.
	const UAedirStatsComponent* GrowthStats = FindStats();
	const float Growth = GrowthStats ? FMath::Max(GrowthStats->GetStrengthGrowth(), 0.1f) : 1.f;
	ComEdgeCm = ComputeSupportMargin(Hull, ComXY) / Growth;
	SupportMargin = ComEdgeCm + ComBalanceStaticAllowanceCm;
	// Walking is a controlled fall: the swing foot leaves the polygon every step, so moving bodies get a margin allowance.
	const float MoveSpeed = CharacterOwner->GetVelocity().Size2D();
	SupportMargin += FMath::Clamp(MoveSpeed / ComBalanceMovingSpeedRef, 0.f, 1.f) * ComBalanceMovingAllowanceCm;
	// Any ordinary locomotion cannot topple a balanced body, the recovery step is for pushes and stumbles only.
	// A kick is a controlled one-leg stance, so it neither loses balance nor asks for a catching step.
	FindOwnComponents();
	const UAedirCombatComponent* KickCombat = OwnCombat.Get();
	const bool bKicking = KickCombat && KickCombat->IsKicking();
	// Bending down for an item shifts the weight over the feet on purpose and is just as controlled.
	const UAedirInteractionComponent* ReachInteraction = OwnInteraction.Get();
	// So is going down on the knees and coming up off them, unless a blow catches it there.
	const bool bKneeMoving = KneelShare > 0.f && KneelShare < 1.f && StaggerSeconds <= 0.f && !(GetWorld() && GetWorld()->GetTimeSeconds() - LastBlowTime < CaptureAfterBlowSeconds);
	const bool bBending = bKneeMoving || (ReachInteraction && ReachInteraction->GetPelvisLowerZ() > ComBalanceBendingLowerCm);
	const UAedirGaitComponent* StepGait = bOwnStepKeepsBalance ? OwnGait.Get() : nullptr;
	const bool bOwnStep = StepGait && StepGait->IsPlacingFoot() && !bStumbling && BlowSoftness <= 0.f;
	if ((MoveSpeed > 20.f || bKicking || bBending || bOwnStep) && StaggerSeconds <= 0.f)
	{
		SupportMargin = FMath::Max(SupportMargin, 0.f);
	}
	bComEdgeCounts = !bKicking && !bBending && !(bOwnStep && StaggerSeconds <= 0.f) && (MoveSpeed <= 20.f || StaggerSeconds > 0.f);
	bSupportGrounded = true;

	// Going over is judged on both feet: a foot on its way down is where the body is caught, so while one is in the air
	// the weight is held to be where it was against both, and a stride over one foot is not the weight gone past the feet.
	// On one leg for a kick the one foot is judged, and only when struck there; bending down for something, coming up off
	// the ground and in the air the body does not go over.
	const UCharacterMovementComponent* ToppleMovement = CharacterOwner->GetCharacterMovement();
	const bool bToppleCounts = (!bKicking || StaggerSeconds > 0.f) && !bBending && !bSettleHolding && !IsGettingUp() && !(ToppleMovement && ToppleMovement->IsFalling());
	const bool bBothFeetDown = SupportPoints.Num() >= 8;
	// Walking or running on its own legs the weight is ahead of the feet every stride (and a value taken at the last
	// double support would linger through the flight): the capture point judges going over there.
	const bool bSelfMoving = MoveSpeed > ToppleSelfMovingSpeed && StaggerSeconds <= 0.f && !bStumbling && BlowSoftness <= 0.f;
	if (!bToppleCounts || bSelfMoving)
	{
		ToppleOutCm = 0.f;
	}
	else if (bBothFeetDown || bKicking)
	{
		ToppleOutCm = FMath::Max(-ComEdgeCm - ToppleFreeCm, 0.f);
		FVector2D Middle = FVector2D::ZeroVector;
		for (const FVector2D& Vertex : Hull)
		{
			Middle += Vertex;
		}
		Middle /= static_cast<double>(FMath::Max(Hull.Num(), 1));
		if (ToppleOutCm > 0.f)
		{
			const FVector2D Way = (ComXY - Middle).GetSafeNormal();
			ToppleWay = FVector(Way.X, Way.Y, 0.0);
		}
	}

	// The capture point: the real weight carried on by its real speed, for as long as a body of its height takes to go over.
	// Walking is a fall caught every step: as much of that speed along the way the body goes as the body's own going has is
	// left for the next step to catch, never more (a body behind its going is not falling back). Judged as the topple is: on
	// both feet, or as it was while one is in the air.
	{
		const FVector RealCom = RealSum / TotalMass;
		// Staggering or stumbling from a blow, the capsule is carried along by the shove rather than walked: that speed is
		// the loss.
		const FVector Going = (StaggerSeconds > 0.f || bStumbling) && bCaptureStaggerCounts ? FVector::ZeroVector : FVector(CharacterOwner->GetVelocity().X, CharacterOwner->GetVelocity().Y, 0.0);
		// Only the going the body made itself is its own: while it walks on, all of it; let go of the keys, what it had,
		// slowing as fast as it brakes. A shove that drags the capsule along with no walking in it is not its own going.
		const UCharacterMovementComponent* SelfMovement = CharacterOwner->GetCharacterMovement();
		const bool bWalkingOn = SelfMovement && !SelfMovement->GetCurrentAcceleration().IsNearlyZero();
		const float Brake = SelfMovement ? FMath::Max(SelfMovement->GetMaxBrakingDeceleration(), CaptureSelfBrakeLeast) : CaptureSelfBrakeLeast;
		SelfGoingSpeed = !bCaptureSelfGoingOnly ? static_cast<float>(Going.Size()) : bWalkingOn ? static_cast<float>(Going.Size()) : FMath::Min(FMath::Max(SelfGoingSpeed - Brake * SinceLast, 0.f), static_cast<float>(Going.Size()));
		const FVector GoingWay = Going.GetSafeNormal();
		FVector Against = RealVelocitySum / TotalMass * CaptureVelocityShare;
		Against.Z = 0.0;
		const double Along = FVector::DotProduct(Against, GoingWay);
		Against -= GoingWay * FMath::Clamp(Along, 0.0, static_cast<double>(SelfGoingSpeed));
		const UCapsuleComponent* Capsule = CharacterOwner->GetCapsuleComponent();
		const double FeetZ = CharacterOwner->GetActorLocation().Z - (Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 90.0);
		const double Height = FMath::Max(RealCom.Z - FeetZ, 30.0);
		const UWorld* World = GetWorld();
		const double Gravity = FMath::Max(FMath::Abs(World ? static_cast<double>(World->GetGravityZ()) : -980.0), 100.0);
		const double FallSeconds = FMath::Sqrt(Height / Gravity);
		CapturePointWorld = FVector(RealCom.X + Against.X * FallSeconds, RealCom.Y + Against.Y * FallSeconds, FeetZ);
		// No hold may carry the weight where the feet could not: what the holds no ground gives (the hips to the capsule,
		// the trunk upright in the world) are turning the body with, the ground would have to give back from under the
		// feet, so the weight is judged that far off where it is (a lean pressed on past the feet, a load hung off to one
		// side, a run started without leaning into it).
		FVector HoldShiftNow = FVector::ZeroVector;
		FVector HoldMoment;
		if (BodyControl)
		{
			FVector FootForce;
			BodyControl->GetFootHoldTorque(RawFootTorque, FootForce);
		}
		if (bCaptureHoldMoment && BodyControl && BodyControl->GetUngroundedHoldMoment(FVector(RealCom.X, RealCom.Y, FeetZ), HoldMoment, &RawHipPull))
		{
			RawHold = HoldMoment;
			// The physics gives the holds' forces in its own units, kg cm/s^2 (and the turns about the ground point in kg cm^2/s^2),
			// so the weight is taken in the same: the turn over it is the distance the ground point must move, in cm. (Divided by a
			// weight in newtons it read 100 times too far: a standing body judged 6-8 cm off its feet that was not.)
			const double Weight = FMath::Max(TotalMass * Gravity, 1.0);
			HoldShiftNow = FVector(-HoldMoment.Y / Weight, HoldMoment.X / Weight, 0.0) * CaptureHoldMomentShare;
			HoldShiftNow = HoldShiftNow.GetClampedToMaxSize(CaptureHoldMomentMostCm * Growth);
			const bool bStopping = !bWalkingOn && SelfGoingSpeed > CaptureHoldMomentStoppingSpeed && CVarAedirHoldMomentStopping.GetValueOnGameThread() != 0;
			if ((bWalkingOn || bStopping) && StaggerSeconds <= 0.f && !bStumbling)
			{
				HoldShiftNow *= CaptureHoldMomentWalkingShare;
			}
			else if (StaggerSeconds <= 0.f && !bStumbling && BlowSoftness <= 0.f)
			{
				// In the fight stance with fists or a weapon alike: a full two-handed stroke wrenched the trunk so hard, counted
				// in full, that the player stepped, toppled and fell from its own swing on flat ground.
				const UAedirFistArms* StanceArms = OwnFistArms.Get();
				const UAedirCombatComponent* StanceCombat = OwnCombat.Get();
				if ((StanceArms && StanceArms->IsSteering()) || (StanceCombat && (StanceCombat->IsInFightStance() || StanceCombat->IsSteeringWeapon())))
				{
					HoldShiftNow *= CaptureHoldMomentStanceShare;
				}
			}
		}
		const float ShiftFollow = 1.f - FMath::Exp(-SinceLast / FMath::Max(CaptureHoldMomentSeconds, 0.005f));
		CaptureHoldShift = FMath::Lerp(CaptureHoldShift, HoldShiftNow, ShiftFollow);
		if (CVarAedirHoldMomentOut.GetValueOnGameThread() != 0 && DevLeanSeconds <= 0.f)
		{
			const double ReallyOut = FMath::Max(-static_cast<double>(ComputeSupportMargin(Hull, FVector2D(CapturePointWorld.X, CapturePointWorld.Y))), 0.0);
			CapturePointWorld += CaptureHoldShift.GetClampedToMaxSize(ReallyOut * CaptureHoldMomentPerOut);
		}
		else
		{
			CapturePointWorld += CaptureHoldShift;
		}
		// Written out only for the capture log that reads it.
		if (CVarAedirCaptureLog.GetValueOnGameThread() != 0)
		{
			CaptureGates = FString::Printf(TEXT("counts %d feet %d stagger %.2f bend %d settle %d up %d air %d"), bToppleCounts ? 1 : 0, bBothFeetDown ? 1 : 0, StaggerSeconds,
				bBending ? 1 : 0, bSettleHolding ? 1 : 0, IsGettingUp() ? 1 : 0, ToppleMovement && ToppleMovement->IsFalling() ? 1 : 0);
		}
		if (!bCapturePointBalance || !bToppleCounts || CaptureSettleLeft > 0.f || (IsMortallyWounded() && MortalStage >= 3))
		{
			CaptureOutCm = 0.f;
		}
		else if (bBothFeetDown || bKicking)
		{
			const FVector2D CaptureXY(CapturePointWorld.X, CapturePointWorld.Y);
			const float Free = CaptureFreeCm + CaptureMovingFreeCm * FMath::Clamp(static_cast<float>(MoveSpeed) / FMath::Max(CaptureMovingSpeed, 1.f), 0.f, 1.f);
			// A foot in the air counts where it is going to land: a walker's or runner's weight is always ahead of the foot it
			// stands on and caught by the next, and a step out to catch it is the catch. Only weight falling past where the
			// feet are and are about to be is lost (a small loss stays a calm step).
			const TArray<FVector2D>* Judged = &Hull;
			TArray<FVector2D>& WithCatch = SampleCatchHull;
			FVector Landing;
			const UAedirGaitComponent* CatchGait = OwnGait.Get();
			if (CatchGait && CatchGait->GetSwingLanding(Landing))
			{
				TArray<FVector2D>& Points = SampleCatchPoints;
				Points = Hull;
				const double Half = CatchFootHalfCm * Growth;
				for (const FVector2D Corner : { FVector2D(Half, Half), FVector2D(-Half, Half), FVector2D(Half, -Half), FVector2D(-Half, -Half) })
				{
					Points.Add(FVector2D(Landing.X, Landing.Y) + Corner);
				}
				ComputeConvexHull2D(Points, WithCatch);
				Judged = &WithCatch;
			}
			CaptureOutCm = FMath::Max(-ComputeSupportMargin(*Judged, CaptureXY) / Growth - Free, 0.f);
			// Standing on its own with nothing having struck it, the body's own swings carry the capture point about while the
			// real weight stays over the feet: that is no fall, and no step nor give of the hold comes of it.
			const UWorld* OwnWorld = GetWorld();
			const bool bStruckLately = OwnWorld && OwnWorld->GetTimeSeconds() - LastBlowTime < CaptureAfterBlowSeconds;
			const bool bOwnDoing = !bWalkingOn && MoveSpeed < ToppleSelfMovingSpeed && StaggerSeconds <= 0.f && !bStumbling && !bStruckLately && DevLeanSeconds <= 0.f && !bFelled;
			if (bOwnDoing && CVarAedirCaptureOwnGate.GetValueOnGameThread() != 0 && ComputeSupportMargin(Hull, FVector2D(RealCom.X, RealCom.Y)) / Growth >= CaptureOwnInsideCm)
			{
				CaptureOutCm = 0.f;
			}
			FVector2D Middle = FVector2D::ZeroVector;
			for (const FVector2D& Vertex : Hull)
			{
				Middle += Vertex;
			}
			Middle /= static_cast<double>(FMath::Max(Hull.Num(), 1));
			if (CaptureOutCm > 0.f)
			{
				const FVector2D Way = (CaptureXY - Middle).GetSafeNormal();
				CaptureWay = FVector(Way.X, Way.Y, 0.0);
			}
		}
	}

	FVector2D Centroid = FVector2D::ZeroVector;
	for (const FVector2D& Vertex : Hull)
	{
		Centroid += Vertex;
	}
	Centroid /= static_cast<double>(FMath::Max(Hull.Num(), 1));

	const FVector2D Offset = (ComXY - Centroid).GetSafeNormal();
	ComOffsetDirection = FVector(Offset.X, Offset.Y, 0.0);
	const FVector OffLocal = CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(FVector(ComXY - Centroid, 0.0));
	ComFromFeetLocal = FVector2D(OffLocal.X, OffLocal.Y) / Growth;
	// Steady on its feet, the body teaches where its weight belongs. Moving, or just set its feet somewhere new, it takes
	// that afresh: a stance a step leaves it in is where it now stands.
	const bool bSteady = Balance >= 0.95f && StaggerSeconds <= 0.f && !bStumbling && !bKicking && !bBending;
	const double ComNow = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	if (MoveSpeed > 20.f || FVector2D::Distance(Centroid, LastFeetCentre) / Growth > ComFeetShiftCm)
	{
		ComResettleUntil = ComNow + ComResettleSeconds;
	}
	LastFeetCentre = Centroid;
	if (!bComSettledKnown || ComNow < ComResettleUntil)
	{
		ComSettledLocal = ComFromFeetLocal;
		bComSettledKnown = true;
	}
	else if (bSteady)
	{
		ComSettledLocal += (ComFromFeetLocal - ComSettledLocal) * FMath::Min(FMath::Max(SinceLast, 0.f) / FMath::Max(ComSettleSeconds, 0.1f), 1.f);
	}
	ComDriftLocal = ComFromFeetLocal - ComSettledLocal;

	static const IConsoleVariable* ComLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (ComLog && ComLog->GetInt() != 0 && GetWorld() && GetWorld()->GetTimeSeconds() >= NextComLogTime)
	{
		NextComLogTime = GetWorld()->GetTimeSeconds() + 0.5;
		UE_LOG(LogAedir, Log, TEXT("[Com] %s weight %.1f forward %.1f right of the feet, off where it settles by %.1f %.1f, %.1f cm from their edge%s, balance %.2f, hips %s"), *GetNameSafe(GetOwner()), ComFromFeetLocal.X, ComFromFeetLocal.Y,
			ComDriftLocal.X, ComDriftLocal.Y, ComEdgeCm, bComEdgeCounts ? TEXT("") : TEXT(" (walking)"), Balance, *CurrentLean.ToCompactString());
	}
}

void UAedirBalanceComponent::UpdateSettle(float DeltaTime)
{
	// Just hauled up, the capsule stays under the body while it finds its feet; walked or pushed off, it would leave the
	// body behind, and the body would then be put back after it in one jump.
	UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr;
	if (!bSettleHolding || bIsRagdoll || !BodyMesh || !BodyControl || !Movement)
	{
		bSettleHolding = false;
		SettleSinkNow = 0.f;
		return;
	}
	SettleElapsed += DeltaTime;
	const FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	const FVector Hips = Pelvis ? Pelvis->GetUnrealWorldTransform().GetLocation() : BodyMesh->GetBoneLocation(PelvisBoneName);
	const FVector Posed = BodyControl->GetPoseLocation(PelvisBoneName);
	// How far below the standing pose's hips the real ones are, without what the pose is sunk by now.
	const float Below = static_cast<float>(Posed.Z + SettleSinkNow - Hips.Z);
	if (SettleSinkStart < 0.f)
	{
		// The pose is put on the capsule a frame or two after the body is handed over to it.
		if (FVector::Dist2D(Hips, Posed) > SettlePoseCatchCm)
		{
			Movement->StopMovementImmediately();
			return;
		}
		SettleSinkStart = FMath::Max(Below, 0.f);
		SettleSinkNow = SettleSinkStart;
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s finds its feet from %.0f cm below the standing pose, %.0f cm aside of it."), *GetNameSafe(GetOwner()), SettleSinkStart, FVector::Dist2D(Hips, Posed));
	}
	// The pose's hips come up at the pace of a body standing up, and never more than a little ahead of the real ones: the
	// muscles lift them, they do not fling them up to where the pose is.
	SettleSinkNow = FMath::Clamp(FMath::Max(SettleSinkNow - SettleRiseCmPerSecond * DeltaTime, Below - SettleLeadCm), 0.f, SettleSinkMaxCm);
	// The capsule slides in under the hips; the pose and the feet left behind go after it.
	const FVector Aside = FVector(Hips.X - Posed.X, Hips.Y - Posed.Y, 0.f);
	if (IsAuthoritative() && Aside.SizeSquared() > 0.25f)
	{
		CharacterOwner->AddActorWorldOffset(Aside * AedirFrame::Share(SettleFollowPerSecond, DeltaTime), true, nullptr, ETeleportType::None);
	}
	Movement->StopMovementImmediately();
	const FVector Spine = (BodyMesh->GetBoneLocation(TEXT("neck_01")) - BodyMesh->GetBoneLocation(TEXT("spine_01"))).GetSafeNormal();
	// Standing: the muscles come well in, the hips up where the pose has them, the trunk up and the weight over the feet.
	const bool bStrong = HoistSettleLeft <= HoistSettleSeconds * (1.f - HoistSettleMoveShare);
	const bool bStood = bStrong && SettleSinkNow <= 0.f && Below <= SettleStoodCm && Spine.Z >= SettleStoodUpright && Aside.Size() <= SettleStoodCm * 2.f && bSupportGrounded && SupportMargin >= 0.f;
	if (bStood || SettleElapsed >= SettleHoldMaxSeconds)
	{
		bSettleHolding = false;
		SettleSinkNow = 0.f;
		if (Movement->MovementMode == MOVE_None && !IsGettingUp())
		{
			Movement->SetMovementMode(MOVE_Walking);
		}
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s %s after %.2f s: the hips %.0f cm below the standing pose, %.0f cm aside, the chest up %.2f, the weight %.0f cm inside the feet."), *GetNameSafe(GetOwner()),
			bStood ? TEXT("stands") : TEXT("is let walk without having stood"), SettleElapsed, Below, Aside.Size(), Spine.Z, SupportMargin);
	}
}

FString UAedirBalanceComponent::DescribeRise() const
{
	if (!BodyMesh || !CharacterOwner)
	{
		return TEXT("no body");
	}
	const FVector Spine = (BodyMesh->GetBoneLocation(TEXT("neck_01")) - BodyMesh->GetBoneLocation(TEXT("spine_01"))).GetSafeNormal();
	const FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	const FVector Hips = Pelvis ? Pelvis->GetUnrealWorldTransform().GetLocation() : BodyMesh->GetBoneLocation(PelvisBoneName);
	const FVector Posed = BodyControl ? BodyControl->GetPoseLocation(PelvisBoneName) : Hips;
	// Where the weight really is, from the bodies alone, against the feet on the ground.
	FVector Sum = FVector::ZeroVector;
	double Mass = 0.0;
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->GetBodyMass() > 0.f)
		{
			Sum += Body->GetCOMPosition() * Body->GetBodyMass();
			Mass += Body->GetBodyMass();
		}
	}
	TArray<FVector2D> Points;
	AddFootSupportPoints(FootLeftBone, BallLeftBone, Points);
	AddFootSupportPoints(FootRightBone, BallRightBone, Points);
	TArray<FVector2D> Hull;
	ComputeConvexHull2D(Points, Hull);
	const FVector Com = Mass > 0.0 ? Sum / Mass : Hips;
	const float Edge = Hull.Num() > 0 ? ComputeSupportMargin(Hull, FVector2D(Com.X, Com.Y)) : 0.f;
	const UCharacterMovementComponent* Movement = CharacterOwner->GetCharacterMovement();
	FVector StepWay;
	float Urgency = 0.f;
	const bool bStep = GetRecoveryStepRequest(StepWay, Urgency);
	const float FloorZ = static_cast<float>(CharacterOwner->GetActorLocation().Z - (BodyCapsule ? BodyCapsule->GetScaledCapsuleHalfHeight() : 0.f));
	return FString::Printf(TEXT("%s mode %d, chest up %.2f, hips %.0f cm up, %.1f cm from the pose aside and %.1f below it, the weight %.1f cm inside the feet (sampled %.1f), balance %.2f, step %d, speed %.0f, settle %.2f, ankles %.0f %.0f up, hands %.0f %.0f up"),
		bIsRagdoll ? (bHoisting ? TEXT("hauling") : TEXT("down")) : HoistSettleLeft > 0.f ? TEXT("settling") : IsGettingUp() ? TEXT("rising") : TEXT("standing"),
		Movement ? static_cast<int32>(Movement->MovementMode.GetValue()) : -1, Spine.Z, Hips.Z - FloorZ, FVector::Dist2D(Hips, Posed), Posed.Z - Hips.Z, Edge, ComEdgeCm, Balance, bStep ? 1 : 0,
		CharacterOwner->GetVelocity().Size2D(), HoistSettleLeft, BodyMesh->GetBoneLocation(FootLeftBone).Z - FloorZ, BodyMesh->GetBoneLocation(FootRightBone).Z - FloorZ, BodyMesh->GetBoneLocation(TEXT("hand_l")).Z - FloorZ, BodyMesh->GetBoneLocation(TEXT("hand_r")).Z - FloorZ);
}

float UAedirBalanceComponent::GetFoundFeetShare() const
{
	return HoistSettleLeft > 0.f ? FMath::Square(1.f - FMath::Clamp(HoistSettleLeft / FMath::Max(HoistSettleSeconds, 0.05f), 0.f, 1.f)) : 1.f;
}

void UAedirBalanceComponent::AddKneeSupportPoints(TArray<FVector2D>& OutPoints) const
{
	const UAedirStatsComponent* KneeStats = FindStats();
	const float Growth = KneeStats ? KneeStats->GetStrengthGrowth() : 1.f;
	for (const TPair<FName, FName>& Leg : { TPair<FName, FName>(TEXT("calf_l"), FootLeftBone), TPair<FName, FName>(TEXT("calf_r"), FootRightBone) })
	{
		if (BodyMesh->GetBoneIndex(Leg.Key) == INDEX_NONE)
		{
			continue;
		}
		const FVector Knee = BodyMesh->GetBoneLocation(Leg.Key);
		FVector Under;
		if (!TraceGround(Knee + FVector::UpVector * ComBalanceTraceUpCm, Knee - FVector::UpVector * ComBalanceTraceDownCm, Under) || Knee.Z - Under.Z > KneeSupportReachCm * Growth)
		{
			continue;
		}
		// A knee on the ground carries the body on its own width, out to its front.
		const FVector Shin = Knee - BodyMesh->GetBoneLocation(Leg.Value);
		FVector2D Ahead = FVector2D(Shin.X, Shin.Y).GetSafeNormal();
		if (Ahead.IsNearlyZero())
		{
			Ahead = FVector2D(GetOwner()->GetActorForwardVector()).GetSafeNormal();
		}
		const FVector2D Middle(Knee.X, Knee.Y);
		const FVector2D Side = FVector2D(-Ahead.Y, Ahead.X) * (KneeSupportHalfWidthCm * Growth);
		const FVector2D Front = Ahead * (KneeSupportAheadCm * Growth);
		OutPoints.Add(Middle + Side);
		OutPoints.Add(Middle - Side);
		OutPoints.Add(Middle + Front + Side);
		OutPoints.Add(Middle + Front - Side);
	}
}

void UAedirBalanceComponent::AddFootSupportPoints(FName FootBone, FName BallBone, TArray<FVector2D>& OutPoints) const
{
	if (BodyMesh->GetBoneIndex(FootBone) == INDEX_NONE || BodyMesh->GetBoneIndex(BallBone) == INDEX_NONE)
	{
		return;
	}

	const FVector Foot = BodyMesh->GetBoneLocation(FootBone, EBoneSpaces::WorldSpace);
	const FVector Ball = BodyMesh->GetBoneLocation(BallBone, EBoneSpaces::WorldSpace);

	FVector GroundPoint;
	if (!TraceGround(Foot + FVector::UpVector * ComBalanceTraceUpCm, Foot - FVector::UpVector * ComBalanceTraceDownCm, GroundPoint))
	{
		return;
	}

	// A foot up on its toes (the rear foot of a fight stance) still stands on them: its ball carries the body, its heel not.
	bool bOnToes = false;
	if (FMath::Abs(Foot.Z - GroundPoint.Z) > ComBalanceGroundToleranceCm)
	{
		FVector UnderBall;
		if (!TraceGround(Ball + FVector::UpVector * ComBalanceTraceUpCm, Ball - FVector::UpVector * ComBalanceTraceDownCm, UnderBall) || FMath::Abs(Ball.Z - UnderBall.Z) > ComBalanceGroundToleranceCm)
		{
			return;
		}
		bOnToes = true;
	}

	// Forward runs from the heel to the ball, flattened onto the ground plane.
	FVector Forward = FVector(Ball.X - Foot.X, Ball.Y - Foot.Y, 0.0).GetSafeNormal();
	if (Forward.IsNearlyZero())
	{
		Forward = GetOwner()->GetActorForwardVector().GetSafeNormal2D();
	}

	const FVector2D Forward2D(Forward.X, Forward.Y);
	const FVector2D Side2D(-Forward.Y, Forward.X);
	const FVector2D FootXY(Foot.X, Foot.Y);
	const FVector2D BallXY(Ball.X, Ball.Y);
	// A bigger, stronger body stands on bigger feet.
	const UAedirStatsComponent* FootStats = FindStats();
	const float FootGrowth = FootStats ? FootStats->GetStrengthGrowth() : 1.f;
	const FVector2D Heel = FootXY - Forward2D * (ComBalanceHeelOffsetCm * FootGrowth);
	const FVector2D Toe = BallXY + Forward2D * (ComBalanceToeOffsetCm * FootGrowth);
	const FVector2D HalfWidth = Side2D * (ComBalanceFootHalfWidthCm * FootGrowth);

	OutPoints.Add((bOnToes ? BallXY : Heel) + HalfWidth);
	OutPoints.Add((bOnToes ? BallXY : Heel) - HalfWidth);
	OutPoints.Add(Toe + HalfWidth);
	OutPoints.Add(Toe - HalfWidth);
}

void UAedirBalanceComponent::ApplyCenterOfMassLoss(float DeltaTime)
{
	// Getting up, the hands, knees and seat carry the body, not the feet alone.
	LastComLoss = 0.f;
	if (!bSupportGrounded || bIsRagdoll || IsGettingUp() || !IsCenterOfMassTrusted())
	{
		return;
	}

	// Not walking, the weight gone off from where it settles over the feet takes the balance with it, before it is past them.
	const float Drift = static_cast<float>(ComDriftLocal.Size());
	const float DriftLoss = bComEdgeCounts ? FMath::Clamp((Drift - ComDriftLossFromCm) / FMath::Max(ComDriftLossFullCm - ComDriftLossFromCm, 1.f), 0.f, 1.f) * ComDriftLossPerSecond * DeltaTime : 0.f;
	// Just hauled up, the feet are only coming under the weight: it is not a balance lost until they are.
	const float Loss = FMath::Max(ComputeComBalanceLoss(SupportMargin, DeltaTime), DriftLoss) * GetFoundFeetShare();
	LastComLoss = DeltaTime > 0.f ? Loss / DeltaTime : 0.f;
	if (Loss <= 0.f)
	{
		return;
	}

	// The body falls towards the side the centre of mass has left the support polygon on, or has gone off to.
	const FVector DriftWorld = CharacterOwner ? CharacterOwner->GetActorTransform().TransformVectorNoScale(FVector(ComDriftLocal, 0.0)) : FVector::ZeroVector;
	AddLeanDirection(SupportMargin < 0.f || DriftWorld.IsNearlyZero() ? ComOffsetDirection : DriftWorld.GetSafeNormal2D(), Loss);
	// Driven back by a blow that cannot fell, the body staggers after its weight and catches it: for a moment the weight
	// thrown off the feet takes no more of the balance than the blow leaves it.
	const bool bUnfelled = GetWorld() && GetWorld()->GetTimeSeconds() < UnfelledUntil;
	SetBalance(bUnfelled ? FMath::Max(Balance - Loss, FMath::Min(Balance, UnfelledLeastBalance)) : Balance - Loss);
	// Going over, the feet hurry after it.
	if (const UWorld* LossWorld = GetWorld())
	{
		StumbleBlowTime = LossWorld->GetTimeSeconds();
	}
}

void UAedirBalanceComponent::SetLyingDown(bool bWant)
{
	if (bWant != bWantsLieDown)
	{
		UE_LOG(LogAedir, Log, TEXT("[LieDown] %s %s lying down, %.2f of the way, the hold at %.2f."), *GetNameSafe(GetOwner()), bWant ? TEXT("starts") : TEXT("stops"), LieDownShare, StandHold);
	}
	bWantsLieDown = bWant && !bIsRagdoll && MortalStage < 3;
}

void UAedirBalanceComponent::SampleProtectiveReflex()
{
	TargetProtectiveAlpha = 0.f;

	if (!CharacterOwner || !BodyMesh || IsGettingUp())
	{
		return;
	}

	const UCharacterMovementComponent* Movement = CharacterOwner->GetCharacterMovement();
	const FVector Velocity = GetFallVelocity();
	const bool bFastFall = -Velocity.Z > ComBalanceReflexFallSpeed;
	const bool bFallingNow = Movement && Movement->MovementMode == MOVE_Falling && bFastFall;

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const bool bRagdollImpact = bIsRagdoll && bFastFall && (Now - RagdollStartTime) < ComBalanceReflexRagdollSeconds;
	// Just laid down, the hand stays on the ground where it was put while the body settles, and lets go slowly: dropped
	// at once, the arm swung off and the planted one pushed the body back up.
	// One gone down from a mortal wound put no hand out on the way: its fall is met as any other.
	if (bIsRagdoll && LieSettleLeft > 0.f && !(IsMortallyWounded() && MortalStage >= 5))
	{
		TargetProtectiveAlpha = FMath::SmoothStep(0.f, 1.f, LieSettleLeft / FMath::Max(LieSettleSeconds, 0.05f));
		return;
	}
	// Lying down on purpose, a hand goes out to the ground beside the hips and a little ahead, to let the body down on.
	if (!bIsRagdoll && LieDownShare > LieDownHandFromShare)
	{
		const FVector Hips = BodyMesh->GetBoneLocation(PelvisBoneName, EBoneSpaces::WorldSpace);
		FVector UnderHips;
		if (TraceGround(Hips, Hips - FVector::UpVector * 200.f, UnderHips))
		{
			const float Size = FMath::Max(static_cast<float>(CharacterOwner->GetActorScale3D().Z), 0.1f);
			TargetProtectiveAlpha = FMath::SmoothStep(LieDownHandFromShare, FMath::Min(LieDownHandFromShare + 0.3f, 1.f), LieDownShare);
			ProtectiveGroundWorld = UnderHips + (CharacterOwner->GetActorRightVector() * LieDownHandSideCm + CharacterOwner->GetActorForwardVector() * LieDownHandForwardCm) * Size;
		}
		return;
	}
	if (!bFallingNow && !bRagdollImpact)
	{
		return;
	}

	const FVector Pelvis = BodyMesh->GetBoneLocation(PelvisBoneName, EBoneSpaces::WorldSpace);
	FVector GroundPoint;
	if (!TraceGround(Pelvis, Pelvis - FVector::UpVector * ComBalanceReflexRangeCm, GroundPoint))
	{
		return;
	}

	FVector Heading = Velocity.GetSafeNormal2D();
	if (Heading.IsNearlyZero())
	{
		Heading = CharacterOwner->GetActorForwardVector().GetSafeNormal2D();
	}

	const float Distance = static_cast<float>(Pelvis.Z - GroundPoint.Z);
	TargetProtectiveAlpha = FMath::Clamp(1.f - Distance / ComBalanceReflexRangeCm, 0.f, 1.f);
	ProtectiveGroundWorld = GroundPoint + Heading * ComBalanceReflexForwardCm;
}

void UAedirBalanceComponent::SmoothProtectiveReflex(float DeltaTime)
{
	ProtectiveAlpha = AedirFrame::Ease(ProtectiveAlpha, TargetProtectiveAlpha, DeltaTime, ComBalanceReflexInterpSpeed);
	if (TargetProtectiveAlpha > KINDA_SMALL_NUMBER)
	{
		LastProtectiveReflexAlpha = ProtectiveAlpha;
	}
}

FVector UAedirBalanceComponent::GetFallVelocity()
{
	if (bIsRagdoll && BodyMesh)
	{
		if (FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName))
		{
			return Pelvis->GetUnrealWorldVelocity();
		}
	}

	const UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr;
	return Movement ? Movement->Velocity : FVector::ZeroVector;
}

bool UAedirBalanceComponent::TraceGround(const FVector& Start, const FVector& End, FVector& OutHitPoint) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	FHitResult Hit;
	const FCollisionQueryParams Params(FName(TEXT("AedirBalanceGround")), false, GetOwner());
	if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		return false;
	}

	OutHitPoint = Hit.ImpactPoint;
	return true;
}

void UAedirBalanceComponent::IgnoreLooseThingsAtFeet()
{
	UWorld* World = GetWorld();
	if (!World || !BodyCapsule)
	{
		return;
	}
	// Whatever loose thing the body stood up in the middle of, a sword it lay on, is passed through until the body has
	// stepped off it: the capsule would otherwise be pushed up out of it and stand on it, the feet hanging in the air.
	TArray<FOverlapResult> Overlaps;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirGetUpLoose), false, GetOwner());
	World->OverlapMultiByChannel(Overlaps, BodyCapsule->GetComponentLocation(), BodyCapsule->GetComponentQuat(), ECC_Pawn,
		FCollisionShape::MakeCapsule(BodyCapsule->GetScaledCapsuleRadius(), BodyCapsule->GetScaledCapsuleHalfHeight()), Params);
	for (const FOverlapResult& Overlap : Overlaps)
	{
		UPrimitiveComponent* Part = Overlap.GetComponent();
		AActor* Thing = Overlap.GetActor();
		if (Part && Thing && Part->IsSimulatingPhysics() && !Cast<ACharacter>(Thing))
		{
			BodyCapsule->IgnoreActorWhenMoving(Thing, true);
			Part->IgnoreActorWhenMoving(GetOwner(), true);
			SteppedOffThings.AddUnique(Thing);
			UE_LOG(LogAedir, Log, TEXT("[GetUp] %s gets up in %s and passes through it until it is off it."), *GetOwner()->GetName(), *Thing->GetName());
		}
	}
}

void UAedirBalanceComponent::ForgetThingsSteppedOff()
{
	if (SteppedOffThings.IsEmpty() || !BodyCapsule)
	{
		return;
	}
	for (int32 Index = SteppedOffThings.Num() - 1; Index >= 0; --Index)
	{
		AActor* Thing = SteppedOffThings[Index].Get();
		const UPrimitiveComponent* Part = Thing ? Cast<UPrimitiveComponent>(Thing->GetRootComponent()) : nullptr;
		if (!Thing || !Part || !BodyCapsule->OverlapComponent(Part->GetComponentLocation(), Part->GetComponentQuat(), Part->GetCollisionShape()))
		{
			if (Thing)
			{
				BodyCapsule->IgnoreActorWhenMoving(Thing, false);
				if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Thing->GetRootComponent()))
				{
					Root->IgnoreActorWhenMoving(GetOwner(), false);
				}
			}
			SteppedOffThings.RemoveAt(Index);
		}
	}
}

bool UAedirBalanceComponent::TraceStandingGround(const FVector& Start, const FVector& End, FVector& OutHitPoint, bool bLog) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	// What a body stands up on is the ground itself: not a sword or a shield lying under it, nor a body, nor anything a body
	// holds or wears. Standing on those it was lifted off the ground onto them and left hanging over it once they moved.
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirStandingGround), false, GetOwner());
	FHitResult Hit;
	for (int32 Try = 0; Try < AedirStandGroundTries && World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params); ++Try)
	{
		AActor* Thing = Hit.GetActor();
		const AActor* Holder = Thing && Thing->GetAttachParentActor() ? Thing->GetAttachParentActor() : Thing;
		const UPrimitiveComponent* Part = Hit.GetComponent();
		if ((Part && Part->IsSimulatingPhysics()) || Cast<ACharacter>(Holder))
		{
			UE_CLOG(bLog, LogAedir, Log, TEXT("[GetUp] %s stands up past %s lying under it."), *GetOwner()->GetName(), *GetNameSafe(Thing));
			Params.AddIgnoredActor(Thing);
			continue;
		}
		OutHitPoint = Hit.ImpactPoint;
		UE_CLOG(bLog, LogAedir, Log, TEXT("[GetUp] %s stands up on %s (%s) at %.1f."), *GetOwner()->GetName(), *GetNameSafe(Thing), *GetNameSafe(Part), Hit.ImpactPoint.Z);
		return true;
	}
	return false;
}

bool UAedirBalanceComponent::IsAuthoritative() const
{
	return GetOwner() != nullptr && GetOwner()->HasAuthority();
}

UAedirStatsComponent* UAedirBalanceComponent::FindStats() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UAedirStatsComponent>() : nullptr;
}

void UAedirBalanceComponent::SetBalance(float NewBalance)
{
	const bool bWasBalanced = Balance >= FallBalanceThreshold;
	Balance = FMath::Clamp(NewBalance, 0.f, 1.f);

	if (bWasBalanced && Balance < FallBalanceThreshold)
	{
		OnBalanceLost.Broadcast();
	}
}

void UAedirBalanceComponent::DecayLeanDirection(float Amount)
{
	const double Length = LeanDirection.Size();
	LeanDirection = Length <= Amount ? FVector2D::ZeroVector : LeanDirection * ((Length - Amount) / Length);
}

void UAedirBalanceComponent::UpdateFallState()
{
	const UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr;
	if (!Movement)
	{
		return;
	}

	const bool bFalling = Movement->IsFalling();
	if (bFalling)
	{
		LastFallSpeed = static_cast<float>(FMath::Abs(Movement->Velocity.Z));
	}
	else if (bWasFalling && Movement->IsMovingOnGround())
	{
		HandleLanded(LastFallSpeed);
	}

	bWasFalling = bFalling;
}

void UAedirBalanceComponent::UpdateServerState(float DeltaTime)
{
	UAedirStatsComponent* StatsComponent = FindStats();
	const float Athletism = StatsComponent ? StatsComponent->Athletism : 0.f;
	// A dying body is down for good: it does not get up again.
	const bool bDead = StatsComponent && (StatsComponent->IsDead() || StatsComponent->IsDying());
	// Knocked senseless, the body drops where it stands and lies limp until it comes round.
	const bool bSenseless = StatsComponent && StatsComponent->IsKnockedOut();

	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	// A dying hand lets go of what it held: the weapon falls where the body falls.
	if (bDead && !bDroppedOnDeath && Creature && Creature->Interaction)
	{
		bDroppedOnDeath = true;
		Creature->Interaction->DropHeld(EAedirHand::Right);
		Creature->Interaction->DropHeld(EAedirHand::Left);
	}
	// So does a senseless one, whether it was standing or already down when it went out.
	if (bSenseless && !bDroppedSenseless && Creature && Creature->Interaction)
	{
		UE_LOG(LogAedir, Log, TEXT("[Senses] %s's hands go slack and let go of what they held."), *GetNameSafe(GetOwner()));
		Creature->Interaction->DropHeld(EAedirHand::Right);
		Creature->Interaction->DropHeld(EAedirHand::Left);
	}
	bDroppedSenseless = bSenseless;
	const float MaxLegInjury = Creature && Creature->Combat
		? FMath::Max(Creature->Combat->GetLimbInjury(EAedirLimb::LeftLeg), Creature->Combat->GetLimbInjury(EAedirLimb::RightLeg))
		: 0.f;

	const float DazeRecoveryScale = IsDazed() ? HitReactionDazeRecoveryScale : 1.f;
	const float StaggerRecoveryScale = IsStaggering() ? HitReactionStaggerRecoveryScale : 1.f;
	const float Recovery = RecoveryPerSecond * (1.f + Athletism / AedirAthletismRecoveryScale) * (1.f - AedirLegInjuryRecoveryPenalty * MaxLegInjury) * DazeRecoveryScale * StaggerRecoveryScale * FMath::Lerp(HealthyRecoveryShare, LowHealthRecoveryShare, GetHurtShare()) * FMath::Lerp(1.f, TiredRecoveryShare, GetTiredShare()) * HitRecoveryScale * DeltaTime;
	LastRecovery = DeltaTime > 0.f ? Recovery / DeltaTime : 0.f;
	HitRecoveryScale = FMath::Min(HitRecoveryScale + (1.f - HitRecoveryScale) * AedirFrame::Share(HitRecoveryReturnPerSecond, DeltaTime) + 0.02f * DeltaTime, 1.f);
	// Once the legs have given way there is no catching it any more, only getting up again afterwards.
	if (bIsRagdoll || bDead || Balance >= FallBalanceThreshold)
	{
		StumbleDebt = 0.f;
		SetBalance(Balance + Recovery);
		DecayLeanDirection(Recovery);
	}
	else
	{
		// Stumbling: the feet step to catch the body. A fresh, trained body wins it back from a light blow; a hard blow or a
		// tired one leaves too much to make up before the legs give way.
		const float StaminaShare = StatsComponent ? StatsComponent->GetStaminaFraction() : 1.f;
		float Catch = Recovery * StumbleCatchShare * FMath::Lerp(StumbleCatchTiredShare, 1.f, StaminaShare);
		const float Paid = FMath::Min(Catch, StumbleDebt);
		StumbleDebt -= Paid;
		Catch -= Paid;
		SetBalance(Balance + Catch);
		StaggerSeconds = FMath::Max(StaggerSeconds, StumbleStaggerSeconds);
	}
	ApplyCenterOfMassLoss(DeltaTime);
	// For the hit log: how long the balance took to come back after the last blow, from how low.
	if (RecoveryWatchSince >= 0.0)
	{
		RecoveryWatchLowest = FMath::Min(RecoveryWatchLowest, Balance);
		static const IConsoleVariable* WatchLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		if (bIsRagdoll)
		{
			if (WatchLog && WatchLog->GetInt() != 0 && GetWorld())
			{
				UE_LOG(LogAedir, Log, TEXT("[Balance] %s went down %.2f s after the blow, from %.2f, %.0f cm from where it was struck"), *GetNameSafe(GetOwner()), GetWorld()->GetTimeSeconds() - RecoveryWatchSince, RecoveryWatchLowest,
					FVector::Dist2D(RecoveryWatchFrom, CharacterOwner->GetActorLocation()));
			}
			FallStruckFrom = RecoveryWatchFrom;
			bFallStruck = true;
			RecoveryWatchSince = -1.0;
		}
		else if (Balance >= 0.95f && GetWorld())
		{
			if (WatchLog && WatchLog->GetInt() != 0)
			{
				UE_LOG(LogAedir, Log, TEXT("[Balance] %s has its balance back %.2f s after the blow, from %.2f, %.0f cm from where it was struck"), *GetNameSafe(GetOwner()), GetWorld()->GetTimeSeconds() - RecoveryWatchSince, RecoveryWatchLowest,
					FVector::Dist2D(RecoveryWatchFrom, CharacterOwner->GetActorLocation()));
			}
			RecoveryWatchSince = -1.0;
		}
	}

	StaggerSeconds = FMath::Max(0.f, StaggerSeconds - DeltaTime);
	DazeSeconds = FMath::Max(0.f, DazeSeconds - DeltaTime);

	UpdateFallState();

	if (Balance < FallBalanceThreshold)
	{
		TimeBelowThreshold += DeltaTime;
	}
	else
	{
		TimeBelowThreshold = 0.f;
	}

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;

	// One leg short, a body only ever gets as far as its knees before it goes down again.
	const bool bLegGivesWay = bLegLost && (!IsGettingUp() || GetGetUpProgress() >= LegLostGetUpGivesWayAt);
	// Unable to catch itself, the body may go over at any moment: the further its weight is beyond the feet, or the less
	// balance it has left, the likelier; worn down, likelier still.
	// Its hold given way, the body has gone over far enough under its own weight: it lets go into the fall.
	// Felled, it lets go once it has gone over, or after FelledMostSeconds however far it got.
	// All the way down lying down and held there too long, it goes on down: nothing else lets a body on its knees go.
	const bool bLieDownDone = LieDownShare >= 1.f && LieDownFullSeconds >= LieDownMostSeconds;
	const bool bToppled = !bIsRagdoll && !IsGettingUp() && (HasToppledOver() || (bFelled && FelledLeft <= 0.f) || bLieDownDone);
	const bool bTipsOver = bToppled;
	// Bled weak from a mortal wound, it goes down on its side from its knees.
	// Sagging, its own weight takes it over (HasToppledOver); only one that stays balanced on its knees with no hold left is
	// let go by the clock.
	const bool bMortalSags = IsMortalSagOn() && MortalStage >= 5 && !IsGettingUp();
	const bool bMortalDown = bMortalSags ? MortalSagFullFor >= MortalSagMostSeconds : MortalStage >= 5 && MortalStageFor >= MortalSideLeanSeconds && !IsGettingUp();
	// Lying down on purpose, going over at the bottom of it is the last of being let down, not a fall: no shove goes with it.
	const bool bLaidDown = bTipsOver && LieDownShare >= LieDownCommitShare && !bFelled;
	if (!bIsRagdoll && (bDead || bSenseless || bLegGivesWay || bTipsOver || bMortalDown))
	{
		UE_CLOG(bLaidDown, LogAedir, Log, TEXT("[LieDown] %s is down, %.2f of the way, the hold at %.2f."), *GetNameSafe(GetOwner()), LieDownShare, StandHold);
		float SunkCm = 0.f;
		float TippedDegrees = 0.f;
		ReadToppledBody(SunkCm, TippedDegrees);
		UE_LOG(LogAedir, Log, TEXT("[Fall] %s goes down: dead %d, senseless %d, leg %d, tipped over %d, balance %.2f, weight %.0f cm beyond the feet; %.1f cm past them for %.2f s, the hold at %.2f, the hips sunk %.0f cm and the trunk tipped %.0f degrees off the pose."), *GetNameSafe(GetOwner()), bDead ? 1 : 0, bSenseless ? 1 : 0, bLegGivesWay ? 1 : 0, bTipsOver ? 1 : 0, Balance, -SupportMargin,
			ToppleOutCm + (ToppleOutCm > 0.f ? ToppleFreeCm : 0.f), ToppleOutSeconds, StandHold, SunkCm, TippedDegrees);
		UE_CLOG(GetWorld() && GetWorld()->GetTimeSeconds() - LastBlowTime < 10.0, LogAedir, Log, TEXT("[FallBlow] %s: %.2f s after a %.0f J blow on %s, the hold at %.2f before it, blow %d of %.0f J together; felled %d, mortal stage %d."), *GetNameSafe(GetOwner()),
			GetWorld()->GetTimeSeconds() - LastBlowTime, FallBlowJoules, *FallBlowBone.ToString(), FallBlowHoldBefore, FallBlowCount, FallBlowSumJoules, bFelled ? 1 : 0, MortalStage);
		const FVector ToppleOver = bToppled ? ToppleWay : FVector::ZeroVector;
		// Felled, it was thrown already and stays down as long as the blow had it.
		const bool bWasFelled = bFelled;
		// Laid down, the legs folded under the body go on meeting nothing while it settles: given their contacts at once, the
		// ground and the body they lie through pushed them out of it in one go and threw the hips up.
		// Sagged down from its knees, the legs are folded under it the same way.
		bLaidItselfDown = bLaidDown;
		LieSettleLeft = bLaidDown || (bMortalSags && !bDead && !bSenseless) ? LieSettleSeconds : 0.f;
		EnterRagdoll(bWasFelled && !bDead && !bSenseless ? FelledDownSeconds : MinRagdollSeconds);
		// Fainting where it stands, it sinks down onto its seat before it goes over.
		if (bFaintOntoSeat && (bSenseless || (StatsComponent && StatsComponent->IsDying() && !StatsComponent->IsDead())) && !bLegGivesWay && !bTipsOver && CharacterOwner && BodyCapsule)
		{
			bFaintBloodless = StatsComponent && ((StatsComponent->IsDying() && !StatsComponent->IsDead()) || StatsComponent->GetBloodFraction() < BloodFaintBelowShare);
			FaintToneFor = 0.f;
			// From a folded pose (kneeling or crouched in surrender, or crouching) the muscles go slack from where they are,
			// soon: kept at the faint's tone the folded legs were driven open to the lying pose and threw the body up.
			const AAedirCreature* Folded = Cast<AAedirCreature>(CharacterOwner);
			const bool bFolded = CharacterOwner->bIsCrouched || (Folded && Folded->Gesture && Folded->Gesture->IsSurrendering());
			FaintToneNow = bFolded ? FMath::Min(FaintTone, FoldedKnockoutTone) : FaintTone;
			FaintSlackSecondsNow = bFolded ? FoldedKnockoutSlackSeconds : KnockoutSlackSeconds;
			// Bled out the knees give and it sinks onto its seat; knocked out on its feet it slumps the same way as its
			// muscles let go; folded, it is low already and only goes slack.
			FaintLeft = bFaintBloodless || (bKnockoutSlumps && !bFolded) ? FaintSeconds : 0.f;
			FaintFor = 0.f;
			bFaintSeated = false;
			FaintGroundZ = static_cast<float>(CharacterOwner->GetActorLocation().Z - BodyCapsule->GetScaledCapsuleHalfHeight());
			UE_LOG(LogAedir, Log, TEXT("[Fall] %s %s"), *GetNameSafe(GetOwner()), bFaintBloodless ? TEXT("faints from loss of blood: the knees give first and it sinks onto its seat.")
				: FaintLeft > 0.f ? TEXT("is knocked out on its feet: the knees go and it slumps as its muscles let go.") : TEXT("is knocked out folded down: its muscles go slack from where they are."));
		}
		// Sunk down, it goes over the way it was going.
		// Gone past the feet, it goes over the way the weight went; else the way the balance was lost.
		const FVector Over = !ToppleOver.IsNearlyZero() ? ToppleOver : CharacterOwner ? CharacterOwner->GetActorTransform().TransformVectorNoScale(FVector(LeanDirection.X, LeanDirection.Y, 0.f)).GetSafeNormal2D() : FVector::ZeroVector;
		if (bTipsOver && !bWasFelled && !bLaidDown && !bMortalSags && !(Over.IsNearlyZero() && ComOffsetDirection.IsNearlyZero()))
		{
			MulticastTopple((Over.IsNearlyZero() ? ComOffsetDirection : Over) * (ComputeStaggerSpeed(200.f) * KnockdownToppleShare));
		}
		else if (bMortalDown && !bMortalSags && !bTipsOver && !bDead && !bSenseless && CharacterOwner)
		{
			UE_LOG(LogAedir, Log, TEXT("[Mortal] %s sinks down onto its %s side from its knees, the wound up, still pressing it."), *GetNameSafe(GetOwner()), MortalSide < 0.f ? TEXT("right") : TEXT("left"));
			MulticastTopple((CharacterOwner->GetActorRightVector() * -MortalSide - CharacterOwner->GetActorForwardVector() * MortalSideToppleBackShare) * MortalSideToppleSpeed);
		}
	}
	else if (bIsRagdoll)
	{
		const EAedirGetUpStyle LayBefore = LyingStyle;
		LyingStyle = ReadLyingStyle();
		// Turned over lying (not on the way up, where the chest coming over the feet looks down anyway).
		UE_CLOG(LyingStyle != LayBefore && (!bHoisting || HoistProgress < 2.f) && Now - RagdollStartTime > 0.3, LogAedir, Log, TEXT("[GetUp] %s lying %s turns %s (belly up %.2f%s, %.1f s down)"), *GetNameSafe(GetOwner()),
			LayBefore == EAedirGetUpStyle::FromFront ? TEXT("face down") : TEXT("on its back"), LyingStyle == EAedirGetUpStyle::FromFront ? TEXT("face down") : TEXT("onto its back"), ReadBellyWay().Z, bHoisting ? TEXT(", getting up") : TEXT(""), Now - RagdollStartTime);
		const bool bWasReady = bReadyToGetUp;
		// Giving up face down, it rolls over onto its back before it gets up.
		const bool bRollingOver = UpdateSurrenderRoll(DeltaTime);
		bReadyToGetUp = !bRollingOver && !bDead && !bSenseless && !(IsMortallyWounded() && MortalStage >= 3) && WakeShare >= WakeGetUpShare && Balance >= GetUpBalanceThreshold && Now - RagdollStartTime >= CurrentRagdollMinSeconds;
		if (bReadyToGetUp && !bWasReady && BodyMesh)
		{
			UE_LOG(LogAedir, Verbose, TEXT("[GetUp] %s can get up, lies %s, head %s from the pelvis."), *GetNameSafe(GetOwner()),
				LyingStyle == EAedirGetUpStyle::FromFront ? TEXT("face down") : TEXT("on its back"),
				*(BodyMesh->GetBoneLocation(HeadBoneName) - BodyMesh->GetBoneLocation(PelvisBoneName)).ToCompactString());
		}
		// A player gets up when told to, and only the way the body lies allows; anyone else as soon as it can.
		const bool bChooses = bPlayerChoosesGetUp && CharacterOwner && CharacterOwner->IsPlayerControlled();
		// Told: the keys held towards the feet.
		const bool bTold = IsGetUpKeyHeld();
		if (bHoistGetUp && bHoistFinished)
		{
			// Hauled up onto its feet: it stands where it is, facing the way its hips do.
			GetUpStyle = EAedirGetUpStyle::None;
			bReadyToGetUp = false;
			bIsRagdoll = false;
			SetBalance(GetUpBalanceThreshold);
			SetRagdollPresentation(false);
			bHoistFinished = false;
		}
		else if (bHoistGetUp)
		{
			const bool bHeldUp = Now < HeldUpUntil;
			if (bHoisting && (bDead || bSenseless || bHeldUp))
			{
				StopHoist(bDead ? TEXT("dead") : bSenseless ? TEXT("senseless") : TEXT("lifted"));
			}
			else if (!bHoisting && !bHeldUp && bReadyToGetUp && (!bChooses || bTold) && ((CVarAedirGetUpSteady.GetValueOnGameThread() & 4) == 0 || HoistFailsFall != RagdollStartTime || Now >= HoistRetryAt))
			{
				StartHoist();
			}
		}
		else if (bReadyToGetUp && (!bChooses || bTold))
		{
			GetUpStyle = LyingStyle;
			UE_LOG(LogAedir, Log, TEXT("[GetUp] %s gets up %s%s."), *GetNameSafe(GetOwner()),
				GetUpStyle == EAedirGetUpStyle::FromFront ? TEXT("from face down") : TEXT("off its back"), bChooses ? TEXT(" when told") : TEXT(""));
			bReadyToGetUp = false;
			bIsRagdoll = false;
			SetBalance(GetUpBalanceThreshold);
			SetRagdollPresentation(false);
		}
	}
}

void UAedirBalanceComponent::EnterRagdoll(float MinimumSeconds)
{
	const UWorld* World = GetWorld();
	bIsRagdoll = true;
	bFelled = false;
	FelledLeft = 0.f;
	// However it went over, the legs let go first and only then take up their lying strength.
	KnockLegSlackLeft = KnockLegSlackSeconds;
	RagdollStartTime = World ? World->GetTimeSeconds() : 0.0;
	CurrentRagdollMinSeconds = MinimumSeconds;
	SetRagdollPresentation(true);
}

void UAedirBalanceComponent::SetHeldUp(float Seconds)
{
	if (const UWorld* World = GetWorld())
	{
		HeldUpUntil = FMath::Max(HeldUpUntil, World->GetTimeSeconds() + Seconds);
	}
}

void UAedirBalanceComponent::LiftOffFeet()
{
	if (IsAuthoritative() && !bIsRagdoll)
	{
		UE_LOG(LogAedir, Log, TEXT("[Fall] %s is lifted off its feet."), *GetNameSafe(GetOwner()));
		EnterRagdoll(MinRagdollSeconds);
	}
}

void UAedirBalanceComponent::UpdateBodyPush(float DeltaTime)
{
	// Walking into somebody on their feet shoves them along: they are given part of the speed it comes into them with, the
	// more the heavier it is against them, and their balance is pushed at the while.
	UWorld* World = GetWorld();
	const UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr;
	if (!World || !Movement || bIsRagdoll || IsGettingUp() || !Movement->IsMovingOnGround() || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	// Pressing into somebody the capsules stop it short: it goes as hard as it is trying to, not as fast as it gets.
	const FVector Moving = FVector(Movement->Velocity.X, Movement->Velocity.Y, 0.0);
	const FVector Trying = Movement->GetCurrentAcceleration().GetSafeNormal2D() * (Movement->GetMaxSpeed() * Movement->GetAnalogInputModifier());
	const FVector Going = Trying.SizeSquared() > Moving.SizeSquared() ? Trying : Moving;
	if (Going.Size() < BodyPushLeastSpeed)
	{
		return;
	}
	const UCapsuleComponent* Own = CharacterOwner->GetCapsuleComponent();
	const float OwnKilos = FMath::Max(GetBodyKilos(), 1.f);
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		ACharacter* Other = *It;
		if (!Other || Other == CharacterOwner || !Own || !Other->GetCapsuleComponent())
		{
			continue;
		}
		// Where they stand first: nearly everybody is out of reach, and only of those in it is the rest looked up.
		const FVector Off = (Other->GetActorLocation() - CharacterOwner->GetActorLocation()) * FVector(1.0, 1.0, 0.0);
		const double Touch = Own->GetScaledCapsuleRadius() + Other->GetCapsuleComponent()->GetScaledCapsuleRadius() + BodyPushReachCm;
		if (Off.Size() > Touch || Off.IsNearlyZero())
		{
			continue;
		}
		UAedirBalanceComponent* Theirs = Other->FindComponentByClass<UAedirBalanceComponent>();
		UCharacterMovementComponent* TheirMoves = Other->GetCharacterMovement();
		if (!Theirs || !TheirMoves || Theirs->IsRagdoll())
		{
			continue;
		}
		const FVector Way = Off.GetSafeNormal();
		const double Into = FVector::DotProduct(Going, Way) - FVector::DotProduct(TheirMoves->Velocity, Way);
		if (Into <= BodyPushLeastSpeed)
		{
			continue;
		}
		const float TheirKilos = FMath::Max(Theirs->GetBodyKilos(), 1.f);
		const float Share = BodyPushShare * FMath::Clamp(2.f * OwnKilos / (OwnKilos + TheirKilos), 0.3f, 1.5f);
		// Brought up to that speed each frame, against the braking of feet that are not walking.
		const double Along = FVector::DotProduct(TheirMoves->Velocity, Way);
		const double Wanted = FVector::DotProduct(Going, Way) * Share;
		if (Wanted > Along)
		{
			TheirMoves->AddImpulse(Way * (Wanted - Along), true);
		}
		static const IConsoleVariable* PushLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		UE_CLOG(PushLog && PushLog->GetInt() != 0 && GFrameCounter % 20 == 0, LogAedir, Log, TEXT("[Push] %s walks into %s at %.0f cm/s and shoves it along, it going %.0f cm/s that way"),
			*GetNameSafe(CharacterOwner), *GetNameSafe(Other), Into, FVector::DotProduct(TheirMoves->Velocity, Way));
		Theirs->ApplyBalanceImpact(Way, BodyPushBalancePerSecond * DeltaTime);
	}
}

void UAedirBalanceComponent::UpdateUnderWorld(float DeltaTime)
{
	UnderWorldCheckIn -= DeltaTime;
	UWorld* World = GetWorld();
	if (UnderWorldCheckIn > 0.f || !World || !CharacterOwner || !BodyMesh)
	{
		return;
	}
	UnderWorldCheckIn = UnderWorldCheckSeconds;
	// Gone through the ground: nothing under the body however far down it looks, and the ground above it. Lifted back on
	// top where it went through, still and whole.
	const FVector At = bIsRagdoll ? BodyMesh->GetBoneLocation(PelvisBoneName) : CharacterOwner->GetActorLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirUnderWorld), false, CharacterOwner);
	FHitResult Below;
	if (World->LineTraceSingleByObjectType(Below, At, At - FVector(0.f, 0.f, UnderWorldLookCm), FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return;
	}
	FHitResult Above;
	if (!World->LineTraceSingleByObjectType(Above, At + FVector(0.f, 0.f, UnderWorldLookCm), At, FCollisionObjectQueryParams(ECC_WorldStatic), Params))
	{
		return;
	}
	const FVector Offset(0.f, 0.f, Above.ImpactPoint.Z + UnderWorldLiftCm - At.Z);
	PartImpactQuietUntil = GetWorld() ? GetWorld()->GetTimeSeconds() + ImpactAfterTeleportSeconds : 0.0;
	UE_LOG(LogAedir, Warning, TEXT("[Fall] %s went %.0f cm through the ground and is put back on it."), *GetNameSafe(GetOwner()), Offset.Z - UnderWorldLiftCm);
	CharacterOwner->SetActorLocation(CharacterOwner->GetActorLocation() + Offset, false, nullptr, ETeleportType::TeleportPhysics);
	if (UCharacterMovementComponent* Movement = CharacterOwner->GetCharacterMovement())
	{
		Movement->Velocity = FVector::ZeroVector;
	}
	for (FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->IsInstanceSimulatingPhysics())
		{
			FTransform Placed = Body->GetUnrealWorldTransform();
			Placed.AddToTranslation(Offset);
			Body->SetBodyTransform(Placed, ETeleportType::TeleportPhysics);
			Body->SetLinearVelocity(FVector::ZeroVector, false);
			Body->SetAngularVelocityInRadians(FVector::ZeroVector, false);
		}
	}
}

float UAedirBalanceComponent::GetBodyKilos() const
{
	float Kilos = 0.f;
	if (BodyMesh)
	{
		for (const FBodyInstance* Body : BodyMesh->Bodies)
		{
			Kilos += Body ? Body->GetBodyMass() : 0.f;
		}
	}
	return Kilos;
}

void UAedirBalanceComponent::MulticastTopple_Implementation(FVector TopVelocity)
{
	// The bodies only just let go this frame and would not take a push yet: it is given on the next one.
	PendingTopple = TopVelocity;
	PendingToppleFrames = 1;
	PendingToppleLeft = ToppleDelaySeconds;
}

void UAedirBalanceComponent::SetDevLean(const FVector& AccelWorld, float Seconds)
{
	DevLeanAccel = AccelWorld;
	DevLeanSeconds = FMath::Max(Seconds, 0.f);
	UE_LOG(LogAedir, Log, TEXT("[Lean] %s is drawn over at %.0f cm/s2 for %.1f s"), *GetNameSafe(GetOwner()), AccelWorld.Size(), DevLeanSeconds);
}

void UAedirBalanceComponent::StepBalance(float DeltaTime)
{
	// Worked out in even steps: the frame's time is cut into them and what is left over waits for the next frame. The body
	// reads the hold and the balance each frame from the last step, never more than a step old, so nothing needs blending.
	const float Step = 1.f / FMath::Clamp(BalanceStepHz, 30.f, 480.f);
	// A hitch longer than this is not caught up on.
	constexpr float LongestCatchUpSeconds = 0.25f;
	BalanceStepCarry = FMath::Min(BalanceStepCarry + FMath::Max(DeltaTime, 0.f), LongestCatchUpSeconds);
	// A slow lean forced on the trunk from the dev tools: no blow, only the weight drawn steadily over.
	// Its time runs down on the ground too, so it is not still pulling when the body is up again.
	const bool bDevLeaning = DevLeanSeconds > 0.f;
	DevLeanSeconds = FMath::Max(DevLeanSeconds - DeltaTime, 0.f);
	if (bDevLeaning && BodyMesh && !bIsRagdoll)
	{
		for (const TCHAR* Bone : { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05"), TEXT("neck_01"), TEXT("head") })
		{
			if (FBodyInstance* Body = BodyMesh->GetBodyInstance(FName(Bone)); Body && Body->IsInstanceSimulatingPhysics())
			{
				Body->AddForce(DevLeanAccel, true, true);
			}
		}
	}
	while (BalanceStepCarry >= Step)
	{
		BalanceStepCarry -= Step;
		UpdateTopple(Step);
		UpdateStandHold(Step);
		if (IsAuthoritative())
		{
			UpdateServerState(Step);
		}
	}
}

void UAedirBalanceComponent::ApplyTopple(const FVector& TopVelocity)
{
	if (!BodyMesh || !CharacterOwner)
	{
		return;
	}
	// Tipped over at the feet: the higher a part of the body, the faster it goes, and the feet are kept where they stand, held a
	// little against the push, so the body turns over them instead of sliding off on them.
	const float FeetZ = static_cast<float>(BodyCapsule ? BodyCapsule->GetComponentLocation().Z - BodyCapsule->GetScaledCapsuleHalfHeight() : CharacterOwner->GetActorLocation().Z);
	const float Height = FMath::Max(static_cast<float>(BodyMesh->GetBoneLocation(HeadBoneName).Z) - FeetZ, 1.f);
	for (FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->IsInstanceSimulatingPhysics())
		{
			const float Up = FMath::Clamp((static_cast<float>(Body->GetUnrealWorldTransform().GetLocation().Z) - FeetZ) / Height, 0.f, 1.f);
			const float Share = (Up - AedirToppleFootHoldShare) / (1.f - AedirToppleFootHoldShare);
			Body->AddImpulse(TopVelocity * Share, true);
		}
	}
}

void UAedirBalanceComponent::MulticastBoneImpulse_Implementation(FName Bone, FVector Impulse, FVector Location)
{
	// Part of the push lands at once, the rest keeps pushing over a moment after it.
	const FVector Push = Impulse * HitPushScale;
	// The blow itself comes first; the pushes on the chest and the trunk sent with it at the same moment are not new blows.
	if (const UWorld* World = GetWorld(); World && BodyMesh && Bone != NAME_None && BodyMesh->GetBoneIndex(Bone) != INDEX_NONE)
	{
		const double Now = World->GetTimeSeconds();
		// Sent from where the blow landed at the moment it did, the pushes on the chest and the trunk are that blow; one from
		// anywhere else, even at the same moment, is another blow.
		FAedirBlowLanded* Same = RecentBlows.Num() && Now - RecentBlows.Last().Time <= 0.05 && FVector::Dist(Location, RecentBlows.Last().World) < 1.f ? &RecentBlows.Last() : nullptr;
		if (!Same)
		{
			if (RecentBlows.Num() >= 4)
			{
				RecentBlows.RemoveAt(0);
			}
			RecentBlows.Add({ Bone, BodyMesh->GetBoneTransform(Bone).InverseTransformPosition(Location), Location, Now, static_cast<float>(Push.Size()) });
			// Watched for the log: where the chest, the upper chest and the head stood against the hips as it landed.
			if (CVarAedirPainLeanLog.GetValueOnGameThread() != 0 && !Push.IsNearlyZero())
			{
				FBlowTiltWatch& Watch = BlowTiltWatches.AddDefaulted_GetRef();
				Watch.Bone = Bone;
				Watch.Push = static_cast<float>(Push.Size());
				Watch.Way = Push.GetSafeNormal2D();
				Watch.Side = FVector::CrossProduct(FVector::UpVector, Watch.Way);
				const FVector Hips = BodyMesh->GetBoneLocation(TEXT("pelvis"));
				const FName Watched[3] = { TEXT("spine_03"), TEXT("spine_05"), TEXT("head") };
				for (int32 Index = 0; Index < 3; ++Index)
				{
					Watch.Start[Index] = BodyMesh->GetBoneLocation(Watched[Index]) - Hips;
				}
			}
		}
		// The share of a blow on a shoulder sent on into the trunk is still that blow.
		else if (Bone.ToString().StartsWith(TEXT("spine")) && (Same->Bone.ToString().StartsWith(TEXT("clavicle")) || Same->Bone.ToString().StartsWith(TEXT("upperarm"))))
		{
			Same->Push += static_cast<float>(Push.Size());
		}
		// The more worn the body, the more and the longer a blow slackens it.
		const float Worn = GetWornShare();
		const float Size = FMath::Clamp(static_cast<float>(Push.Size()) / FMath::Max(BlowSoftFullPush, 1.f), 0.f, 1.f);
		const float Slack = FMath::Lerp(BlowSlackFitShare, BlowSlackWornShare, Worn) * Size;
		if (Slack > BlowSoftness || Now >= BlowSoftUntil)
		{
			BlowSoftness = FMath::Max(BlowSoftness, Slack);
		}
		// As long as the blow was hard: in proportion to its push, longer still for one past the full push.
		const float Hard = FMath::Clamp(static_cast<float>(Push.Size()) / FMath::Max(BlowSoftFullPush, 1.f), 0.f, FMath::Max(BlowSlackMaxScale, 1.f));
		BlowSoftUntil = FMath::Max(BlowSoftUntil, Now + FMath::Lerp(BlowSlackFitSeconds, BlowSlackWornSeconds, Worn) * Hard);
		// And the part it landed on most of all.
		const FString Struck = Bone.ToString();
		const int32 Part = Struck.StartsWith(TEXT("head")) || Struck.StartsWith(TEXT("neck")) ? 1
			: Struck.EndsWith(TEXT("_l")) && (Struck.StartsWith(TEXT("clavicle")) || Struck.StartsWith(TEXT("upperarm")) || Struck.StartsWith(TEXT("lowerarm")) || Struck.StartsWith(TEXT("hand"))) ? 2
			: Struck.EndsWith(TEXT("_r")) && (Struck.StartsWith(TEXT("clavicle")) || Struck.StartsWith(TEXT("upperarm")) || Struck.StartsWith(TEXT("lowerarm")) || Struck.StartsWith(TEXT("hand"))) ? 3
			: Struck.StartsWith(TEXT("spine")) || Struck == TEXT("pelvis") ? 0 : INDEX_NONE;
		if (Part != INDEX_NONE)
		{
			PartSoftness[Part] = FMath::Max(PartSoftness[Part], BlowPartSlackShare * Size);
			PartSoftUntil[Part] = FMath::Max(PartSoftUntil[Part], Now + BlowPartSlackSeconds * Hard);
		}
		static const IConsoleVariable* SlackLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		if (SlackLog && SlackLog->GetInt() != 0 && Slack > 0.02f && Now >= NextSlackLogTime)
		{
			NextSlackLogTime = Now + 0.05;
			UE_LOG(LogAedir, Log, TEXT("[Slack] %s, worn %.2f, push %.0f: muscles %.0f%% softer for %.2f s"), *GetNameSafe(GetOwner()), Worn, Push.Size(), BlowSoftness * 100.f, BlowSoftUntil - Now);
		}
	}
	// A blow to the head, and the pushes on the chest that go with it, sway the trunk less.
	const FString Name = Bone.ToString();
	const auto IsHeadBone = [](const FString& Part) { return Part.StartsWith(TEXT("head")) || Part.StartsWith(TEXT("neck")); };
	const FAedirBlowLanded* Landed = RecentBlows.Num() && GetWorld() && GetWorld()->GetTimeSeconds() - RecentBlows.Last().Time <= 0.05 && FVector::Dist(Location, RecentBlows.Last().World) < 1.f ? &RecentBlows.Last() : nullptr;
	const bool bFromHead = IsHeadBone(Name) || (Landed && IsHeadBone(Landed->Bone.ToString()));
	const float SwayShare = bFromHead ? FMath::Clamp(HeadBlowTrunkSwayShare, 0.f, 1.f) : 1.f;
	const float Now = HitPushSpreadSeconds > KINDA_SMALL_NUMBER ? FMath::Clamp(HitPushNowShare, 0.f, 1.f) : 1.f;
	LandPush(Bone, Push * Now, Location, SwayShare);
	if (Now < 1.f)
	{
		FPendingPush& Pending = PendingPushes.AddDefaulted_GetRef();
		Pending.Bone = Bone;
		Pending.Impulse = Push * (1.f - Now);
		Pending.Location = Location;
		Pending.Left = HitPushSpreadSeconds;
		Pending.SwayShare = SwayShare;
	}
	// The head is light and held by little: struck, it is knocked back on its neck the way the blow went, all of the push.
	if (CharacterOwner && !bIsRagdoll && BodyMesh && AedirOldGiveShare() > 0.f && (Name.StartsWith(TEXT("head")) || Name.StartsWith(TEXT("neck"))))
	{
		const FTransform& Frame = CharacterOwner->GetActorTransform();
		const FVector Local = Frame.InverseTransformVectorNoScale(Push);
		const FVector Off = Frame.InverseTransformVectorNoScale(Location - BodyMesh->GetBoneLocation(TEXT("head")));
		HeadSwayVelocity.X -= AedirOldGiveShare() * static_cast<float>(Local.X) * HeadSwayDegreesPerSecondPerPush;
		HeadSwayVelocity.Y += AedirOldGiveShare() * static_cast<float>(Local.Y) * HeadSwayDegreesPerSecondPerPush;
		HeadSwayVelocity.Z += AedirOldGiveShare() * static_cast<float>(Off.X * Local.Y - Off.Y * Local.X) * HitSwayTwistPerPushCm * 4.f;
	}
	Flinch = FMath::Max(Flinch, FMath::Clamp(static_cast<float>(Push.Size()) / HitFlinchFullImpulse, 0.f, 1.f));
	MotorUpdateTimer = 0.f;
}

void UAedirBalanceComponent::LandPush(FName Bone, const FVector& Impulse, const FVector& Location, float SwayShare)
{
	// A part held by its pose, a foot planted on the ground, takes no push of its own.
	if (FBodyInstance* Part = BodyMesh ? BodyMesh->GetBodyInstance(Bone) : nullptr; Part && Part->IsInstanceSimulatingPhysics())
	{
		// Soft, the head takes a blow nearly through its middle: off it, the push turned it round on the neck.
		const float OffMiddle = Bone == HeadBoneName ? FMath::Lerp(FMath::Clamp(SoftHeadOffMiddleShare, 0.f, 1.f), 1.f, AedirOldGiveShare()) : 1.f;
		Part->AddImpulseAtPosition(Impulse, OffMiddle < 1.f ? FMath::Lerp(Part->GetCOMPosition(), Location, OffMiddle) : Location);
	}
	SwayShare *= AedirOldGiveShare();
	// The trunk is bent the way the blow drove, and turned by one that struck off its middle, physics or not.
	if (CharacterOwner && !bIsRagdoll)
	{
		const FTransform& Frame = CharacterOwner->GetActorTransform();
		const FVector Push = Frame.InverseTransformVectorNoScale(Impulse);
		const FVector Off = Frame.InverseTransformPositionNoScale(Location);
		HitSwayVelocity.X -= static_cast<float>(Push.X) * HitSwayDegreesPerSecondPerPush * SwayShare;
		HitSwayVelocity.Y += static_cast<float>(Push.Y) * HitSwayDegreesPerSecondPerPush * SwayShare;
		HitSwayVelocity.Z += static_cast<float>(Off.X * Push.Y - Off.Y * Push.X) * HitSwayTwistPerPushCm * SwayShare;
	}
	PushHips(Impulse);
}

void UAedirBalanceComponent::UpdatePendingPushes(float DeltaTime)
{
	// Each blow still pushing gives what is left of it, more at first and less as it runs out.
	for (int32 Index = PendingPushes.Num() - 1; Index >= 0; --Index)
	{
		FPendingPush& Pending = PendingPushes[Index];
		const float Total = FMath::Max(HitPushSpreadSeconds, KINDA_SMALL_NUMBER);
		const float Before = Pending.Left / Total;
		Pending.Left = FMath::Max(Pending.Left - DeltaTime, 0.f);
		const float After = Pending.Left / Total;
		// Falling off: the share given so far is 1 - (left share) squared.
		const float Share = Before * Before - After * After;
		LandPush(Pending.Bone, Pending.Impulse * Share, Pending.Location, Pending.SwayShare);
		if (Pending.Left <= 0.f)
		{
			PendingPushes.RemoveAtSwap(Index);
		}
	}
}

void UAedirBalanceComponent::DampElbows(float DeltaTime)
{
	// Only staggering, with the hold given, or in the fall itself (awake and not yet lying still, nor getting up).
	const bool bFalling = bIsRagdoll && !bHoisting && GetFallLoose() < 1.f;
	const bool bStaggering = !bIsRagdoll && (StaggerSeconds > 0.f || bStumbling || bFelled || StandHold < StaggerTiltBelowHold);
	// How shaken the body is, for the head's hold in the world: at once when struck, staggering or falling, easing off after.
	const bool bShaken = bFalling || bStaggering || BlowSoftness > 0.f;
	ShakenShare = bShaken ? 1.f : FMath::Max(ShakenShare - DeltaTime / FMath::Max(ShakenEaseOutSeconds, 0.05f), 0.f);
	if (BodyControl)
	{
		BodyControl->SetShaken(CVarAedirFallArmSprings.GetValueOnGameThread() != 0 ? ShakenShare : 0.f);
	}
	// The face taken after the body's physics or before it, as asked for comparing.
	if (const AAedirCreature* FaceOwner = Cast<AAedirCreature>(GetOwner()))
	{
		const int32 FaceAfter = CVarAedirFaceAfterPhysics.GetValueOnGameThread();
		if (FaceOwner->Face && FaceAfter >= 0)
		{
			const ETickingGroup FaceGroup = FaceAfter != 0 ? TG_PostPhysics : TG_PrePhysics;
			if (FaceOwner->Face->PrimaryComponentTick.TickGroup != FaceGroup)
			{
				FaceOwner->Face->SetTickGroup(FaceGroup);
			}
		}
	}
	LogHeadOnNeck();
	// The log: each elbow's turn against its upper arm and each holding hand's distance from the place it holds.
	if (CVarAedirElbowLog.GetValueOnGameThread() != 0 && BodyMesh && CharacterOwner && (bFalling || bStaggering))
	{
		const UAedirGaitComponent* HoldGait = CharacterOwner->FindComponentByClass<UAedirGaitComponent>();
		FString Line;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FBodyInstance* Fore = BodyMesh->GetBodyInstance(Side == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"));
			const FBodyInstance* UpperArm = BodyMesh->GetBodyInstance(Side == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"));
			const float ElbowDegPerSec = Fore && UpperArm ? FMath::RadiansToDegrees(static_cast<float>((Fore->GetUnrealWorldAngularVelocityInRadians() - UpperArm->GetUnrealWorldAngularVelocityInRadians()).Size())) : 0.f;
			FVector Place = FVector::ZeroVector;
			const float Holds = HoldGait ? HoldGait->GetClutchHold(Side, Place) : 0.f;
			const float HandOff = Holds > 0.f ? static_cast<float>(FVector::Dist(BodyMesh->GetBoneLocation(Side == 0 ? TEXT("hand_l") : TEXT("hand_r")), Place)) : -1.f;
			Line += FString::Printf(TEXT(" %s elbow %.0f deg/s hold %.2f hand %.1f cm off;"), Side == 0 ? TEXT("left") : TEXT("right"), ElbowDegPerSec, Holds, HandOff);
		}
		const UWorld* ElbowWorld = GetWorld();
		UE_LOG(LogAedir, Log, TEXT("[Elbow] %s t %.3f %s%s"), *GetNameSafe(GetOwner()), ElbowWorld ? ElbowWorld->GetTimeSeconds() : 0.0, bFalling ? TEXT("falling") : TEXT("staggering"), *Line);
	}
	if (!BodyMesh || DeltaTime <= 0.f || !(bShaken || ShakenShare > 0.f) || CVarAedirFallArmSprings.GetValueOnGameThread() == 0)
	{
		return;
	}
	// The neck and the head against the nearest part under them with a body: the head goes with the trunk as one chain.
	if (NeckFallDampingPerSecond > 0.f)
	{
		const float NeckTake = AedirFrame::Share(NeckFallDampingPerSecond * ShakenShare, DeltaTime) / DeltaTime;
		static const FName NeckBones[3] = { TEXT("neck_01"), TEXT("neck_02"), TEXT("head") };
		for (const FName& Bone : NeckBones)
		{
			FBodyInstance* Part = BodyMesh->GetBodyInstance(Bone);
			FName Under = BodyMesh->GetParentBone(Bone);
			while (!Under.IsNone() && !BodyMesh->GetBodyInstance(Under))
			{
				Under = BodyMesh->GetParentBone(Under);
			}
			const FBodyInstance* Below = Under.IsNone() ? nullptr : BodyMesh->GetBodyInstance(Under);
			if (Part && Below && Part->IsInstanceSimulatingPhysics())
			{
				Part->AddTorqueInRadians(-(Part->GetUnrealWorldAngularVelocityInRadians() - Below->GetUnrealWorldAngularVelocityInRadians()) * NeckTake, true, true);
			}
		}
	}
	if (ElbowFallDampingPerSecond <= 0.f)
	{
		return;
	}
	// Taken off over the frame no more than all of it, however long the frame; on and off with how shaken it is, eased.
	const float Take = AedirFrame::Share(ElbowFallDampingPerSecond * ShakenShare, DeltaTime) / FMath::Max(DeltaTime, KINDA_SMALL_NUMBER);
	static const FName Pairs[4][2] = { { TEXT("lowerarm_l"), TEXT("upperarm_l") }, { TEXT("lowerarm_r"), TEXT("upperarm_r") }, { TEXT("hand_l"), TEXT("lowerarm_l") }, { TEXT("hand_r"), TEXT("lowerarm_r") } };
	for (const auto& Pair : Pairs)
	{
		FBodyInstance* Lower = BodyMesh->GetBodyInstance(Pair[0]);
		const FBodyInstance* Upper = BodyMesh->GetBodyInstance(Pair[1]);
		if (!Lower || !Upper || !Lower->IsInstanceSimulatingPhysics())
		{
			continue;
		}
		const FVector Turning = Lower->GetUnrealWorldAngularVelocityInRadians() - Upper->GetUnrealWorldAngularVelocityInRadians();
		Lower->AddTorqueInRadians(-Turning * Take, true, true);
	}
}

void UAedirBalanceComponent::LogShake(float DeltaTime)
{
	const int32 Level = CVarAedirShakeLog.GetValueOnGameThread();
	if (!BodyMesh || DeltaTime <= 0.f)
	{
		return;
	}
	static const FName Ends[4] = { TEXT("hand_l"), TEXT("hand_r"), TEXT("foot_l"), TEXT("foot_r") };
	// Standing, the hips' own shake, window by window.
	if (const float Window = CVarAedirPelvisJitterLog.GetValueOnGameThread(); Window > 0.f)
	{
		const FBodyInstance* Hips = BodyMesh->GetBodyInstance(PelvisBoneName);
		if (Hips && !bIsRagdoll && !IsGettingUp() && ShakenShare <= 0.f)
		{
			const float JitterCut = AedirFrame::Share(UE_TWO_PI * FMath::Max(CVarAedirShakeLogHz.GetValueOnGameThread(), 0.1f), DeltaTime);
			const FVector Velocity = Hips->GetUnrealWorldVelocity();
			const FVector Spin = FMath::RadiansToDegrees(Hips->GetUnrealWorldAngularVelocityInRadians());
			if (JitterFrames == 0)
			{
				JitterSlow = Velocity;
				JitterSpinSlow = Spin;
			}
			JitterSlow += (Velocity - JitterSlow) * JitterCut;
			JitterSpinSlow += (Spin - JitterSpinSlow) * JitterCut;
			JitterSum[0] += (Velocity - JitterSlow).SizeSquared();
			JitterSum[1] += (Spin - JitterSpinSlow).SizeSquared();
			++JitterFrames;
			JitterSeconds += DeltaTime;
			if (JitterSeconds >= Window)
			{
				UE_LOG(LogAedir, Log, TEXT("[PelvisJitter] %s over %.1f s (%.0f fps), speed %.0f cm/s: %.2f cm/s %.1f deg/s"), *GetNameSafe(GetOwner()), JitterSeconds, JitterFrames / JitterSeconds,
					CharacterOwner ? CharacterOwner->GetVelocity().Size2D() : 0.0, FMath::Sqrt(JitterSum[0] / JitterFrames), FMath::Sqrt(JitterSum[1] / JitterFrames));
				JitterSum[0] = JitterSum[1] = 0.0;
				JitterFrames = 0;
				JitterSeconds = 0.f;
			}
		}
		else
		{
			JitterSum[0] = JitterSum[1] = 0.0;
			JitterFrames = 0;
			JitterSeconds = 0.f;
		}
	}
	if (Level == 0)
	{
		return;
	}
	const bool bOn = ShakenShare > 0.f && !(bIsRagdoll && GetFallLoose() >= 1.f);
	if (!bOn)
	{
		// The end of a stagger or a fall: what each part shook, then all is cleared for the next.
		if (ShakeFrames > 0)
		{
			FString Line;
			for (int32 Part = 0; Part < 4; ++Part)
			{
				Line += FString::Printf(TEXT(" %s %.1f cm/s %.0f deg/s jerk %.0f cm/s3;"), *Ends[Part].ToString(), FMath::Sqrt(ShakeSum[Part][0] / ShakeFrames), FMath::Sqrt(ShakeSum[Part][1] / ShakeFrames), FMath::Sqrt(ShakeSum[Part][2] / ShakeFrames));
			}
			UE_LOG(LogAedir, Log, TEXT("[Shake] %s over %.2f s (%d frames, %.0f fps), above %.0f Hz:%s"), *GetNameSafe(GetOwner()), ShakeEpisodeSeconds, ShakeFrames, ShakeFrames / FMath::Max(ShakeEpisodeSeconds, 0.001f), CVarAedirShakeLogHz.GetValueOnGameThread(), *Line);
		}
		ShakeFrames = 0;
		ShakeEpisodeSeconds = 0.f;
		return;
	}
	const float Share = AedirFrame::Share(UE_TWO_PI * FMath::Max(CVarAedirShakeLogHz.GetValueOnGameThread(), 0.1f), DeltaTime);
	FString Frame;
	for (int32 Part = 0; Part < 4; ++Part)
	{
		const FBodyInstance* Body = BodyMesh->GetBodyInstance(Ends[Part]);
		if (!Body)
		{
			continue;
		}
		const FVector Velocity = Body->GetUnrealWorldVelocity();
		const FVector Spin = FMath::RadiansToDegrees(Body->GetUnrealWorldAngularVelocityInRadians());
		if (ShakeFrames == 0)
		{
			ShakeSlow[Part] = Velocity;
			ShakeSpinSlow[Part] = Spin;
			ShakeLastVelocity[Part] = Velocity;
			ShakeLastAccel[Part] = FVector::ZeroVector;
			ShakeSum[Part][0] = ShakeSum[Part][1] = ShakeSum[Part][2] = 0.0;
		}
		// The slow part follows the motion below the cut; what is left over is the shake.
		ShakeSlow[Part] += (Velocity - ShakeSlow[Part]) * Share;
		ShakeSpinSlow[Part] += (Spin - ShakeSpinSlow[Part]) * Share;
		const FVector Accel = (Velocity - ShakeLastVelocity[Part]) / DeltaTime;
		const FVector Jerk = ShakeFrames == 0 ? FVector::ZeroVector : (Accel - ShakeLastAccel[Part]) / DeltaTime;
		ShakeLastVelocity[Part] = Velocity;
		ShakeLastAccel[Part] = Accel;
		const double Fast = (Velocity - ShakeSlow[Part]).Size();
		const double FastSpin = (Spin - ShakeSpinSlow[Part]).Size();
		ShakeSum[Part][0] += Fast * Fast;
		ShakeSum[Part][1] += FastSpin * FastSpin;
		ShakeSum[Part][2] += Jerk.SizeSquared();
		Frame += FString::Printf(TEXT(" %s %.1f cm/s %.0f deg/s;"), *Ends[Part].ToString(), Fast, FastSpin);
	}
	++ShakeFrames;
	ShakeEpisodeSeconds += DeltaTime;
	if (Level >= 2)
	{
		const FBodyInstance* ShakeHips = BodyMesh->GetBodyInstance(PelvisBoneName);
		UE_LOG(LogAedir, Log, TEXT("[ShakeFrame] %s %s tilt weight %.2f hold %.2f, hips at %.1f going up %.0f cm/s:%s"), *GetNameSafe(GetOwner()), bIsRagdoll ? TEXT("falling") : TEXT("staggering"), StaggerTiltWeight, StandHold,
			ShakeHips ? ShakeHips->GetUnrealWorldTransform().GetLocation().Z : 0.0, ShakeHips ? ShakeHips->GetUnrealWorldVelocity().Z : 0.0, *Frame);
	}
}

bool UAedirBalanceComponent::ReadArmFrames()
{
	if (bArmFramesRead)
	{
		return true;
	}
	const USkeletalMesh* Model = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	// The body's front in the mesh's own frame, read while the mesh still hangs under the capsule.
	if (!Model || bIsRagdoll || !CharacterOwner || BodyMesh->GetAttachParent() == nullptr)
	{
		return false;
	}
	const FReferenceSkeleton& Skeleton = Model->GetRefSkeleton();
	const FVector Front = BodyMesh->GetComponentTransform().InverseTransformVectorNoScale(CharacterOwner->GetActorForwardVector()).GetSafeNormal();
	const auto Rest = [&](const TCHAR* Bone) { const int32 Index = Skeleton.FindBoneIndex(Bone); return Index == INDEX_NONE ? FTransform::Identity : FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, Index); };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const TCHAR* Names[3] = { Side == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"), Side == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"), Side == 0 ? TEXT("hand_l") : TEXT("hand_r") };
		if (Skeleton.FindBoneIndex(Names[0]) == INDEX_NONE || Skeleton.FindBoneIndex(Names[1]) == INDEX_NONE || Skeleton.FindBoneIndex(Names[2]) == INDEX_NONE)
		{
			return false;
		}
		// Folding, the forearm comes forward off the line of the hanging arm: the fold is about the forearm crossed with the front.
		const FVector Forearm = (Rest(Names[2]).GetLocation() - Rest(Names[1]).GetLocation()).GetSafeNormal();
		const FVector Fold = FVector::CrossProduct(Forearm, Front).GetSafeNormal();
		ElbowFoldInUpperArm[Side] = Rest(Names[0]).GetRotation().Inverse().RotateVector(Fold);
	}
	ChestFrontInChest = Rest(TEXT("spine_05")).GetRotation().Inverse().RotateVector(Front);
	bArmFramesRead = !ElbowFoldInUpperArm[0].IsNearlyZero() && !ElbowFoldInUpperArm[1].IsNearlyZero();
	return bArmFramesRead;
}

void UAedirBalanceComponent::StopElbows(float DeltaTime)
{
	const int32 Logging = CVarAedirArmAngleLog.GetValueOnGameThread();
	// Only where an arm is thrown about by the body's physics (down, getting up, shaken by a blow or a stagger): standing
	// steady its arms go as the pose has them, inside a person's range, and the check is left out to save the frame.
	const bool bArmsThrown = bIsRagdoll || IsGettingUp() || ShakenShare > 0.f;
	const bool bStopping = bElbowStop && CVarAedirElbowStop.GetValueOnGameThread() != 0 && bArmsThrown;
	if (!BodyMesh || DeltaTime <= 0.f || (!bStopping && Logging == 0) || !ReadArmFrames())
	{
		return;
	}
	FString Bad;
	FString All;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const TCHAR* Names[3] = { Side == 0 ? TEXT("upperarm_l") : TEXT("upperarm_r"), Side == 0 ? TEXT("lowerarm_l") : TEXT("lowerarm_r"), Side == 0 ? TEXT("hand_l") : TEXT("hand_r") };
		FBodyInstance* Upper = BodyMesh->GetBodyInstance(Names[0]);
		FBodyInstance* Fore = BodyMesh->GetBodyInstance(Names[1]);
		const FVector Shoulder = BodyMesh->GetBoneLocation(Names[0]);
		const FVector Elbow = BodyMesh->GetBoneLocation(Names[1]);
		const FVector Wrist = BodyMesh->GetBoneLocation(Names[2]);
		const FVector UpperWay = (Elbow - Shoulder).GetSafeNormal();
		const FVector ForeWay = (Wrist - Elbow).GetSafeNormal();
		const FVector Fold = BodyMesh->GetBoneQuaternion(Names[0]).RotateVector(ElbowFoldInUpperArm[Side]).GetSafeNormal();
		// The fold along the elbow's own axis (0 straight, more folded) and how far the forearm stands off that plane.
		const FVector InPlane = FVector::VectorPlaneProject(ForeWay, Fold).GetSafeNormal();
		const float Bend = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(FVector::CrossProduct(UpperWay, InPlane), Fold)), static_cast<float>(FVector::DotProduct(UpperWay, InPlane))));
		const float SideBend = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(FVector::DotProduct(ForeWay, Fold)), -1.f, 1.f)));
		// Kept inside: past an end, the turn further on is taken off and the forearm is brought back in.
		if (bStopping && Upper && Fore && Fore->IsInstanceSimulatingPhysics())
		{
			const float Low = static_cast<float>(ElbowStopDegreesMinMax.X);
			const float High = FMath::Max(static_cast<float>(ElbowStopDegreesMinMax.Y), Low + 1.f);
			const float Past = Bend < Low ? Bend - Low : Bend > High ? Bend - High : 0.f;
			if (Past != 0.f)
			{
				const FVector Relative = Fore->GetUnrealWorldAngularVelocityInRadians() - Upper->GetUnrealWorldAngularVelocityInRadians();
				const float Along = static_cast<float>(FVector::DotProduct(Relative, Fold));
				const float Wanted = -FMath::DegreesToRadians(Past) * AedirFrame::Share(ElbowStopReturnPerSecond, DeltaTime) / DeltaTime;
				// Only what goes on past the end, or comes back too slowly, is changed.
				const float Change = (Past < 0.f ? FMath::Max(Wanted - Along, 0.f) : FMath::Min(Wanted - Along, 0.f)) * FMath::SmoothStep(0.f, FMath::Max(ElbowStopSoftDegrees, 0.1f), FMath::Abs(Past));
				if (Change != 0.f)
				{
					Fore->SetAngularVelocityInRadians(Fore->GetUnrealWorldAngularVelocityInRadians() + Fold * Change, false);
				}
			}
		}
		if (Logging == 0)
		{
			continue;
		}
		// The upper arm against the chest's front: how far behind straight down the side it reaches.
		const FVector ChestFront = BodyMesh->GetBoneQuaternion(TEXT("spine_05")).RotateVector(ChestFrontInChest).GetSafeNormal();
		const float Back = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(-FVector::DotProduct(UpperWay, ChestFront)), -1.f, 1.f)));
		// The hand off the forearm, by its middle finger's root.
		const FVector Knuckle = BodyMesh->GetBoneIndex(Side == 0 ? TEXT("middle_01_l") : TEXT("middle_01_r")) != INDEX_NONE ? BodyMesh->GetBoneLocation(Side == 0 ? TEXT("middle_01_l") : TEXT("middle_01_r")) : Wrist + ForeWay;
		const float WristTurn = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(ForeWay, (Knuckle - Wrist).GetSafeNormal())), -1.f, 1.f)));
		const TCHAR* SideName = Side == 0 ? TEXT("left") : TEXT("right");
		All += FString::Printf(TEXT(" %s elbow %.0f side %.0f shoulder back %.0f wrist %.0f;"), SideName, Bend, SideBend, Back, WristTurn);
		if (Bend < ElbowHumanDegreesMinMax.X || Bend > ElbowHumanDegreesMinMax.Y)
		{
			Bad += FString::Printf(TEXT(" %s elbow %s %.0f deg;"), SideName, Bend < 0.f ? TEXT("bent BACK") : TEXT("folded"), Bend);
		}
		if (FMath::Abs(SideBend) > ElbowSideMostDegrees)
		{
			Bad += FString::Printf(TEXT(" %s elbow bent sideways %.0f deg;"), SideName, SideBend);
		}
		if (Back > ShoulderBackMostDegrees)
		{
			Bad += FString::Printf(TEXT(" %s shoulder reaching back %.0f deg;"), SideName, Back);
		}
		if (WristTurn > WristMostDegrees)
		{
			Bad += FString::Printf(TEXT(" %s wrist bent %.0f deg;"), SideName, WristTurn);
		}
	}
	if (Logging == 0)
	{
		return;
	}
	++ArmCheckedFrames;
	ArmBadFrames += Bad.IsEmpty() ? 0 : 1;
	if (!Bad.IsEmpty() || Logging >= 2)
	{
		// What the body is doing, and what the hands hold to.
		const UAedirGaitComponent* HoldGait = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirGaitComponent>() : nullptr;
		FVector Place;
		const float HoldL = HoldGait ? HoldGait->GetClutchHold(0, Place) : 0.f;
		const float HoldR = HoldGait ? HoldGait->GetClutchHold(1, Place) : 0.f;
		const TCHAR* Doing = bHoisting ? TEXT("getting up") : IsGettingUp() ? TEXT("finding its feet") : bIsRagdoll ? (GetFallLoose() < 1.f ? TEXT("falling") : TEXT("lying")) : (StaggerSeconds > 0.f || bStumbling) ? TEXT("staggering") : CharacterOwner && CharacterOwner->bIsCrouched ? TEXT("crouched") : TEXT("standing");
		const UWorld* World = GetWorld();
		UE_LOG(LogAedir, Log, TEXT("[ArmAngle] %s t %.3f %s%s (bad frames %d of %d) | %s, hoist %.2f hand reach %.2f %.2f, holding a hurt place %.2f %.2f |%s"), *GetNameSafe(GetOwner()), World ? World->GetTimeSeconds() : 0.0,
			Bad.IsEmpty() ? TEXT("ok") : TEXT("PAST A PERSON'S RANGE:"), *Bad, ArmBadFrames, ArmCheckedFrames, Doing, HoistProgress, GetHoistHandReach(0), GetHoistHandReach(1), HoldL, HoldR, *All);
	}
}

void UAedirBalanceComponent::LogHeadOnNeck() const
{
	const int32 Level = CVarAedirHeadLog.GetValueOnGameThread();
	if (Level == 0 || !BodyMesh || (Level == 1 && ShakenShare <= 0.f) || BodyMesh->GetBoneIndex(TEXT("spine_05")) == INDEX_NONE)
	{
		return;
	}
	const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset();
	if (!Model)
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Model->GetRefSkeleton();
	const FTransform Chest = BodyMesh->GetBoneTransform(TEXT("spine_05"));
	const int32 ChestIndex = Skeleton.FindBoneIndex(TEXT("spine_05"));
	const FTransform ChestRest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, ChestIndex);
	// Each of the neck's and the head's bones as it stands on the chest, against how it stands there at rest: degrees and cm.
	FString Line;
	static const FName Bones[3] = { TEXT("neck_01"), TEXT("neck_02"), TEXT("head") };
	for (const FName& Bone : Bones)
	{
		const int32 Index = Skeleton.FindBoneIndex(Bone);
		if (Index == INDEX_NONE)
		{
			continue;
		}
		const FTransform OnChest = BodyMesh->GetBoneTransform(Bone).GetRelativeTransform(Chest);
		const FTransform RestOnChest = FAnimationRuntime::GetComponentSpaceTransformRefPose(Skeleton, Index).GetRelativeTransform(ChestRest);
		const float Deg = FMath::RadiansToDegrees(static_cast<float>(OnChest.GetRotation().AngularDistance(RestOnChest.GetRotation())));
		const FVector Moved = (OnChest.GetLocation() - RestOnChest.GetLocation()) * Chest.GetScale3D().X;
		Line += FString::Printf(TEXT(" %s %.0f deg %.1f cm (%.1f %.1f %.1f);"), *Bone.ToString(), Deg, Moved.Size(), Moved.X, Moved.Y, Moved.Z);
	}
	const FVector HeadAt = BodyMesh->GetBoneLocation(TEXT("head"));
	const float HeadToChest = static_cast<float>(FVector::Dist(HeadAt, Chest.GetLocation()));
	// The face's own head bone against the body's: where the head is drawn against where the body has it.
	float FaceOffCm = -1.f;
	float FaceOffDeg = -1.f;
	const AAedirCreature* Owner = Cast<AAedirCreature>(GetOwner());
	if (Owner && Owner->Face && Owner->Face->GetBoneIndex(TEXT("head")) != INDEX_NONE)
	{
		FaceOffCm = static_cast<float>(FVector::Dist(Owner->Face->GetBoneLocation(TEXT("head")), HeadAt));
		FaceOffDeg = FMath::RadiansToDegrees(static_cast<float>(Owner->Face->GetBoneQuaternion(TEXT("head")).AngularDistance(BodyMesh->GetBoneQuaternion(TEXT("head")))));
	}
	// The head's turn against the chest's.
	const FBodyInstance* HeadBody = BodyMesh->GetBodyInstance(TEXT("head"));
	const FBodyInstance* ChestBody = BodyMesh->GetBodyInstance(TEXT("spine_05"));
	if (!ChestBody)
	{
		ChestBody = BodyMesh->GetBodyInstance(TEXT("spine_04"));
	}
	const float HeadTurn = HeadBody && ChestBody ? FMath::RadiansToDegrees(static_cast<float>((HeadBody->GetUnrealWorldAngularVelocityInRadians() - ChestBody->GetUnrealWorldAngularVelocityInRadians()).Size())) : -1.f;
	const float ChestTurn = ChestBody ? FMath::RadiansToDegrees(static_cast<float>(ChestBody->GetUnrealWorldAngularVelocityInRadians().Size())) : -1.f;
	const UWorld* World = GetWorld();
	UE_LOG(LogAedir, Log, TEXT("[HeadLog] %s t %.3f %s shaken %.2f:%s head to chest %.1f cm; face head off the body's %.1f cm %.0f deg; head turns %.0f deg/s against the chest (chest %.0f)"),
		*GetNameSafe(GetOwner()), World ? World->GetTimeSeconds() : 0.0, bIsRagdoll ? TEXT("down") : TEXT("up"), ShakenShare, *Line, HeadToChest, FaceOffCm, FaceOffDeg, HeadTurn, ChestTurn);
}

void UAedirBalanceComponent::UpdateHitSway(float DeltaTime)
{
	if (bIsRagdoll || DeltaTime <= 0.f)
	{
		HitSway = HitSwayVelocity = FVector::ZeroVector;
		HeadSway = HeadSwayVelocity = FVector::ZeroVector;
		return;
	}
	// A damped spring back to straight, stepped in small steps so a long frame does not throw it.
	const float Omega = 2.f * UE_PI * FMath::Max(HitSwayHz, 0.1f);
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(DeltaTime / 0.008f), 1, 16);
	const float Step = DeltaTime / Steps;
	for (int32 Index = 0; Index < Steps; ++Index)
	{
		HitSwayVelocity += (-HitSway * (Omega * Omega) - HitSwayVelocity * (2.f * HitSwayDampingRatio * Omega)) * Step;
		HitSway += HitSwayVelocity * Step;
	}
	HitSway = HitSway.BoundToCube(HitSwayMaxDegrees);
	const float HeadOmega = 2.f * UE_PI * FMath::Max(HeadSwayHz, 0.1f);
	const bool bNeckFirm = CVarAedirNeckFirm.GetValueOnGameThread() != 0;
	const float HeadDamping = bNeckFirm ? NeckFirmDampingRatio : HeadSwayDampingRatio;
	for (int32 Index = 0; Index < Steps; ++Index)
	{
		HeadSwayVelocity += (-HeadSway * (HeadOmega * HeadOmega) - HeadSwayVelocity * (2.f * HeadDamping * HeadOmega)) * Step;
		HeadSway += HeadSwayVelocity * Step;
	}
	HeadSway = HeadSway.BoundToCube(bNeckFirm ? FMath::Min(NeckFirmMostDegrees, HeadSwayMaxDegrees) : HeadSwayMaxDegrees);
}

void UAedirBalanceComponent::UpdateBlowTiltWatches(float DeltaTime)
{
	// How far each watched part has gone along the blow's way and across it, against the hips; told once the watch is over.
	const FName Watched[3] = { TEXT("spine_03"), TEXT("spine_05"), TEXT("head") };
	for (int32 Index = BlowTiltWatches.Num() - 1; Index >= 0; --Index)
	{
		FBlowTiltWatch& Watch = BlowTiltWatches[Index];
		Watch.Age += DeltaTime;
		if (BodyMesh)
		{
			const FVector Hips = BodyMesh->GetBoneLocation(TEXT("pelvis"));
			for (int32 Part = 0; Part < 3; ++Part)
			{
				const FVector Moved = BodyMesh->GetBoneLocation(Watched[Part]) - Hips - Watch.Start[Part];
				const float Along = static_cast<float>(FVector::DotProduct(Moved, Watch.Way));
				const float Across = static_cast<float>(FVector::DotProduct(Moved, Watch.Side));
				Watch.Most[Part] = FMath::Max(Watch.Most[Part], Along);
				Watch.Least[Part] = FMath::Min(Watch.Least[Part], Along);
				Watch.MostSide[Part] = FMath::Abs(Across) > FMath::Abs(Watch.MostSide[Part]) ? Across : Watch.MostSide[Part];
			}
		}
		if (Watch.Age >= AedirPainLeanWatchSeconds)
		{
			UE_LOG(LogAedir, Log, TEXT("[PainTilt] %s struck on %s (push %.0f), over %.1f s against the hips, along the blow (+ away from the striker) most/least, then across most: chest %.1f/%.1f %.1f, upper chest %.1f/%.1f %.1f, head %.1f/%.1f %.1f cm"),
				*GetNameSafe(GetOwner()), *Watch.Bone.ToString(), Watch.Push, Watch.Age, Watch.Most[0], Watch.Least[0], Watch.MostSide[0], Watch.Most[1], Watch.Least[1], Watch.MostSide[1], Watch.Most[2], Watch.Least[2], Watch.MostSide[2]);
			BlowTiltWatches.RemoveAt(Index);
		}
	}
}

void UAedirBalanceComponent::UpdatePelvisLean(float DeltaTime)
{
	// Even a little lost balance shows in the hips: the lean grows quickly at first.
	const float Disturbance = FMath::Sqrt(FMath::Clamp(1.f - Balance, 0.f, 1.f));

	// Positive pitch raises the nose, moving the top of the pelvis toward -X; positive roll moves it toward +Y.
	// The lean therefore points opposite to the disturbance on both axes.
	const UAedirStatsComponent* Stats = FindStats();
	const float Tired = Stats ? Stats->GetFatigue() : 0.f;
	const float Hurt = Stats ? 1.f - FMath::Clamp(Stats->GetHealth() / FMath::Max(Stats->GetMaxHealth(), 1.f), 0.f, 1.f) : 0.f;
	const float Sway = bIsRagdoll ? 0.f : BalanceSwayDegrees + Tired * BalanceSwayTiredDegrees + Hurt * BalanceSwayHurtDegrees;
	SwayClock += DeltaTime * BalanceSwayRate;
	// The hips tip the way the balance is lost, so the body is seen going over that way as the feet hurry to catch it.
	const FVector2D Way = LeanDirection.GetSafeNormal();
	const double Pitch = -Way.X * Disturbance * MaxLeanDegrees + Sway * FMath::PerlinNoise1D(SwayClock + SwaySeed);
	const double Roll = Way.Y * Disturbance * MaxLeanDegrees + Sway * FMath::PerlinNoise1D(SwayClock * 1.3f + SwaySeed + 17.f);

	// And they turn towards the side it goes over to.
	double Yaw = Way.Y * Disturbance * LeanTwistDegrees;

	// The weight off the middle of the feet tips and turns them that way too, however it got there.
	double ComPitch = 0.0;
	double ComRoll = 0.0;
	if (bSupportGrounded && !bIsRagdoll && !IsGettingUp())
	{
		const float Off = static_cast<float>(ComDriftLocal.Size());
		const float Speed = CharacterOwner ? static_cast<float>(CharacterOwner->GetVelocity().Size2D()) : 0.f;
		const float Walking = FMath::Lerp(1.f, ComLeanWalkingShare, FMath::Clamp(Speed / FMath::Max(ComLeanWalkSpeed, 1.f), 0.f, 1.f));
		const float Degrees = FMath::Min(FMath::Max(Off - ComLeanFromCm, 0.f) * ComLeanDegreesPerCm, ComLeanMaxDegrees) * Walking;
		if (Degrees > 0.f)
		{
			const FVector2D ComWay = ComDriftLocal / Off;
			ComPitch = -ComWay.X * Degrees;
			ComRoll = ComWay.Y * Degrees;
			Yaw += ComWay.Y * Degrees * LeanTwistDegrees / FMath::Max(MaxLeanDegrees, 1.f);
		}
	}
	// Falling past the feet, the hips tip and turn toward where the weight falls to, as far as the hold has gone: the tip
	// shows the body going over, it never throws a body that still holds itself (that drove the weight further out, which
	// tipped the hips further, until a stop from a walk or a sword swung up brought the body down).
	const float HoldGone = FMath::Clamp((1.f - StandHold) / FMath::Max(1.f - CaptureHoldLeast, 0.05f), 0.f, 1.f);
	if (CaptureOutCm > CaptureLeanOutCmMinMax.X && CharacterOwner && !CaptureWay.IsNearlyZero() && HoldGone > 0.f)
	{
		const float Going = FMath::SmoothStep(static_cast<float>(CaptureLeanOutCmMinMax.X), FMath::Max(static_cast<float>(CaptureLeanOutCmMinMax.Y), static_cast<float>(CaptureLeanOutCmMinMax.X) + 0.1f), CaptureOutCm);
		const FVector Local = CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(CaptureWay).GetSafeNormal2D();
		const float Degrees = FMath::Lerp(static_cast<float>(CaptureLeanDegreesMinMax.X), static_cast<float>(CaptureLeanDegreesMinMax.Y), Going) * HoldGone;
		ComPitch -= Local.X * Degrees;
		ComRoll += Local.Y * Degrees;
		Yaw += Local.Y * FMath::Lerp(static_cast<float>(CaptureTurnDegreesMinMax.X), static_cast<float>(CaptureTurnDegreesMinMax.Y), Going) * HoldGone;
	}
	// Staggering or going over, the hips tip toward where the weight is off the middle of the feet, by how far: the feet are
	// left behind under the body as it goes. Standing steady or in a stance there is none.
	bStaggerTilting = CVarAedirStaggerTilt.GetValueOnGameThread() != 0 && bSupportGrounded && !bIsRagdoll && !IsGettingUp() && !bSettleHolding
		&& (StaggerSeconds > 0.f || bStumbling || bFelled || StandHold < StaggerTiltBelowHold || Balance < StaggerTiltBelowBalance);
	FRotator TiltWanted = FRotator::ZeroRotator;
	// In and out eased, so a stagger flickering over its thresholds does not switch the tilt on and off.
	StaggerTiltWeight = FMath::FInterpConstantTo(StaggerTiltWeight, bStaggerTilting ? 1.f : 0.f, DeltaTime, 1.f / FMath::Max(StaggerTiltBlendSeconds, 0.05f));
	if (StaggerTiltWeight > 0.f && CVarAedirStaggerTilt.GetValueOnGameThread() != 0 && bSupportGrounded && !bIsRagdoll && !IsGettingUp())
	{
		const bool bSoft = CVarAedirSoftTilt.GetValueOnGameThread() != 0;
		FVector2D OffFeet = ComFromFeetLocal;
		if (bSoft && BodyMesh && CharacterOwner)
		{
			// The hips' own place over the feet: the weight moves with the lean itself and would feed it.
			const FVector Feet = (BodyMesh->GetBoneLocation(TEXT("foot_l")) + BodyMesh->GetBoneLocation(TEXT("foot_r"))) * 0.5;
			const FVector Lag = CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(BodyMesh->GetBoneLocation(PelvisBoneName) - Feet);
			OffFeet = FVector2D(Lag.X, Lag.Y);
		}
		const float Off = static_cast<float>(OffFeet.Size());
		const float Degrees = bSoft ? FMath::Min(FMath::Max(Off - SoftLeanLagFromCm, 0.f) * SoftLeanDegreesPerLagCm, StaggerTiltMaxDegrees)
			: FMath::Min(FMath::Max(Off - StaggerTiltDeadZoneCm, 0.f) * StaggerTiltDegreesPerCm, StaggerTiltMaxDegrees);
		if (Degrees > 0.f)
		{
			const FVector2D TiltWay = OffFeet / Off;
			TiltWanted = FRotator(-TiltWay.X * Degrees, 0.0, TiltWay.Y * Degrees) * FMath::SmoothStep(0.f, 1.f, StaggerTiltWeight);
		}
	}
	if (CVarAedirSoftTilt.GetValueOnGameThread() != 0)
	{
		FVector2D Wanted(-(Pitch + ComPitch + TiltWanted.Pitch), Roll + ComRoll + TiltWanted.Roll);
		Wanted = Wanted.GetClampedToMaxSize(SoftLeanMostDegrees);
		// A spring that does not overshoot, worked out exactly for the frame's length.
		const double Rate = 3.9 / FMath::Max(SoftLeanSeconds, 0.05f);
		const double Decay = FMath::Exp(-Rate * DeltaTime);
		const FVector2D Before = SoftLean;
		const FVector2D OffWanted = SoftLean - Wanted;
		const FVector2D Drive = SoftLeanSpeed + OffWanted * Rate;
		SoftLean = Wanted + (OffWanted + Drive * DeltaTime) * Decay;
		SoftLeanSpeed = (SoftLeanSpeed - Drive * (Rate * DeltaTime)) * Decay;
		SoftLean = Before + (SoftLean - Before).GetClampedToMaxSize(SoftLeanMostSpeed * DeltaTime);
		SoftLeanSpeed = SoftLeanSpeed.GetClampedToMaxSize(SoftLeanMostSpeed);
		StaggerTilt = FRotator::ZeroRotator;
		CurrentLean = FRotator(-SoftLean.X, AedirFrame::Ease(CurrentLean, FRotator(0.0, Yaw, 0.0), DeltaTime, AedirLeanInterpSpeed).Yaw, SoftLean.Y);
		if (CVarAedirTiltLog.GetValueOnGameThread() == 2 && CharacterOwner && !Wanted.IsNearlyZero(1.0))
		{
			UE_LOG(LogAedir, Log, TEXT("[Tilt] %s t %.3f soft wanted %.2f %.2f is %.2f %.2f deg forward and right, going %.0f deg/s, hold %.2f balance %.2f stagger %.2f"),
				*GetNameSafe(GetOwner()), GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0, Wanted.X, Wanted.Y, SoftLean.X, SoftLean.Y, SoftLeanSpeed.Size(), StandHold, Balance, StaggerSeconds);
		}
		return;
	}
	SoftLean = FVector2D(-CurrentLean.Pitch - StaggerTilt.Pitch, CurrentLean.Roll + StaggerTilt.Roll);
	SoftLeanSpeed = FVector2D::ZeroVector;
	StaggerTilt = AedirFrame::Ease(StaggerTilt, TiltWanted, DeltaTime, StaggerTiltSmoothingSpeed);
	CurrentLean = AedirFrame::Ease(CurrentLean, FRotator(FMath::Clamp(Pitch + ComPitch, -MaxLeanDegrees, MaxLeanDegrees), Yaw, FMath::Clamp(Roll + ComRoll, -MaxLeanDegrees, MaxLeanDegrees)), DeltaTime, AedirLeanInterpSpeed);
	if (CVarAedirTiltLog.GetValueOnGameThread() != 0 && CharacterOwner && (CVarAedirTiltLog.GetValueOnGameThread() == 2 || !CharacterOwner->IsPlayerControlled()) && (bStaggerTilting || !StaggerTilt.IsNearlyZero(0.05)))
	{
		const UWorld* TiltWorld = GetWorld();
		UE_LOG(LogAedir, Log, TEXT("[Tilt] %s t %.3f staggering %d weight off the feet's middle fwd %.1f right %.1f cm, tilt pitch %.2f roll %.2f deg (wanted %.2f %.2f), hold %.2f balance %.2f stagger %.2f"),
			*GetNameSafe(GetOwner()), TiltWorld ? TiltWorld->GetTimeSeconds() : 0.0, bStaggerTilting ? 1 : 0, ComFromFeetLocal.X, ComFromFeetLocal.Y, StaggerTilt.Pitch, StaggerTilt.Roll, TiltWanted.Pitch, TiltWanted.Roll, StandHold, Balance, StaggerSeconds);
	}
}

void UAedirBalanceComponent::UpdateTopple(float DeltaTime)
{
	// Down, getting up or not yet let into its physics, there is nothing to go over; nor in the first moments after, the
	// weight read off a body still coming out of the pose it was made in, nor while it is read off a body that has not
	// caught up with a teleport or a frame longer than the physics could step through.
	if (SpawnPosedLeft > 0.f)
	{
		ToppleSpawnSettleLeft = AedirToppleSpawnSettleSeconds;
	}
	ToppleSpawnSettleLeft = FMath::Max(ToppleSpawnSettleLeft - FMath::Min(DeltaTime, AedirToppleLongestFrameSeconds), 0.f);
	if (bIsRagdoll || IsGettingUp() || SpawnPosedLeft > 0.f || ToppleSpawnSettleLeft > 0.f || !IsCenterOfMassTrusted() || DeltaTime <= 0.f)
	{
		ToppleOutCm = 0.f;
		ToppleOutSeconds = 0.f;
		CaptureOutCm = 0.f;
		return;
	}
	// How long the weight has been past the feet, for the logs.
	ToppleOutSeconds = ToppleOutCm > 0.f ? ToppleOutSeconds + FMath::Min(DeltaTime, AedirToppleLongestFrameSeconds) * GetFoundFeetShare() : 0.f;
}

void UAedirBalanceComponent::UpdateStandHold(float DeltaTime)
{
	// Down, getting up (which has its own strength), not yet let into its physics or with the weight not to be trusted,
	// the hold is whole.
	if (bIsRagdoll || IsGettingUp() || SpawnPosedLeft > 0.f || ToppleSpawnSettleLeft > 0.f || DeltaTime <= 0.f)
	{
		StandHold = 1.f;
		bFelled = false;
		HoldOwed = 0.f;
		HoldOwedSpeed = 0.f;
		BlowSink = 0.f;
		BlowSinkSpeed = 0.f;
		BlowSinkWanted = 0.f;
		GiveTrunk = 1.f;
		GiveNeck = 1.f;
		// Down, lying down is done; getting up starts afresh.
		LieDownShare = bIsRagdoll || IsGettingUp() ? 0.f : LieDownShare;
		bWantsLieDown = bIsRagdoll || IsGettingUp() ? false : bWantsLieDown;
		return;
	}
	// Felled, the hold does not come back: the body is going over, and lets go by the clock however slow the frames.
	if (bFelled)
	{
		FelledLeft -= DeltaTime;
		FelledFor += DeltaTime;
		StandHold = FellSeconds > 0.f ? FMath::Lerp(FelledFromHold, FMath::Clamp(StandHoldMin, 0.f, 1.f), FMath::SmoothStep(0.f, 1.f, FelledFor / FellSeconds)) : FMath::Clamp(StandHoldMin, 0.f, 1.f);
		StepBlowGive(DeltaTime);
		return;
	}
	// Only a frame the game hitched on is not that long gone over: slow frames count in full, so the hold gives way as fast
	// in time at 25 frames a second as at 60.
	DeltaTime = FMath::Min(DeltaTime, AedirHoldLongestFrameSeconds);
	StepBlowGive(DeltaTime);
	// Past the feet: the further, the faster the hold gives. Just hauled up, the feet are only coming under the weight.
	// Walking and running are a fall caught every step: there, only a stagger counts the weight past the feet.
	const float Reach = FMath::Clamp(ToppleOutCm / FMath::Max(ToppleFallOutsideCm, 1.f), 0.f, 1.f);
	const float OutLoss = !bComEdgeCounts ? 0.f : ToppleOutCm * FMath::Lerp(static_cast<float>(StandHoldWeakenPerSecondPerCmMinMax.X), static_cast<float>(StandHoldWeakenPerSecondPerCmMinMax.Y), Reach) * GetFoundFeetShare();
	// A balance going gives the legs way too.
	const float Lost = FMath::Clamp((SinkFromBalance - Balance) / FMath::Max(SinkFromBalance, 0.01f), 0.f, 1.f);
	const float BalanceLoss = StandHoldBalanceWeakenPerSecond * FMath::Pow(Lost, SinkLossPower);
	const float Was = StandHold;
	// Just struck, the hold comes back slowly, so blow after blow the wobble builds.
	const UWorld* RecoverWorld = GetWorld();
	const float SinceBlow = RecoverWorld ? static_cast<float>(RecoverWorld->GetTimeSeconds() - LastBlowTime) : 100.f;
	const float RecoverPace = CVarAedirBlowWobble.GetValueOnGameThread() == 0 ? 1.f : FMath::Lerp(BlowHoldRecoverShare, 1.f, FMath::Clamp(SinceBlow / FMath::Max(BlowHoldRecoverSeconds, 0.01f), 0.f, 1.f));
	// While a blow is still taking the hold none of it comes back: the blow costs as much as one that took it at once.
	StandHold = OutLoss + BalanceLoss > 0.f ? StandHold - (OutLoss + BalanceLoss) * DeltaTime : StandHold + (HoldOwed > 0.f ? 0.f : StandHoldRecoverPerSecond * RecoverPace * DeltaTime);
	// Dazed, it comes back no further than its senses let it.
	if (const UAedirStatsComponent* SenseStats = CVarAedirBlowWobble.GetValueOnGameThread() != 0 ? FindStats() : nullptr)
	{
		const float Senses = FMath::Clamp(SenseStats->GetConsciousnessFraction() / FMath::Max(ConsciousHoldFrom, 0.01f), 0.f, 1.f);
		StandHold = FMath::Min(StandHold, FMath::Max(FMath::Lerp(ConsciousHoldLeast, 1.f, Senses), Was));
	}
	// No hold carries a body whose weight is falling past its feet: it goes with how far past (and comes back no further
	// than that lets it), so the body really tips that way until a step gets the feet back under it.
	// Just after a blow or a shove the body is caught unready, and the hold goes sooner (CaptureBlowHoldOutCmMinMax).
	const UWorld* BlowWorld = GetWorld();
	const bool bAfterBlow = BlowWorld && BlowWorld->GetTimeSeconds() - LastBlowTime < CaptureAfterBlowSeconds;
	const FVector2D HoldOut = bAfterBlow ? CaptureBlowHoldOutCmMinMax : CaptureHoldOutCmMinMax;
	CaptureHoldTarget = FMath::Lerp(1.f, FMath::Clamp(CaptureHoldLeast, 0.f, 1.f), FMath::SmoothStep(static_cast<float>(HoldOut.X), FMath::Max(static_cast<float>(HoldOut.Y), static_cast<float>(HoldOut.X) + 0.1f), CaptureOutCm));
	StandHold = FMath::Min(StandHold, FMath::Max(CaptureHoldTarget, Was - CaptureHoldDropPerSecond * DeltaTime));
	// Lying down on purpose the hold is let go of over a moment, and it comes back if the body stops early enough.
	// On its knees from a mortal wound, lying down not yet begun for good is given up.
	bWantsLieDown = bWantsLieDown && (MortalStage < 3 || LieDownShare >= LieDownCommitShare);
	LieDownFullSeconds = LieDownShare >= 1.f ? LieDownFullSeconds + DeltaTime : 0.f;
	if (bWantsLieDown || LieDownShare >= LieDownCommitShare)
	{
		const UAedirStatsComponent* LieStats = FindStats();
		const float Worn = LieStats ? FMath::Max(LieStats->GetFatigue(), 1.f - FMath::Clamp(LieStats->GetHealth() / FMath::Max(LieStats->GetMaxHealth(), 1.f), 0.f, 1.f)) : 0.f;
		LieDownShare = FMath::Min(LieDownShare + DeltaTime / FMath::Max(FMath::Lerp(static_cast<float>(LieDownSecondsMinMax.X), static_cast<float>(LieDownSecondsMinMax.Y), Worn), 0.1f), 1.f);
	}
	else
	{
		LieDownShare = FMath::Max(LieDownShare - DeltaTime * LieDownReturnPerSecond, 0.f);
	}
	if (LieDownShare > 0.f)
	{
		StandHold = FMath::Min(StandHold, FMath::Lerp(1.f, FMath::Clamp(LieDownHoldLeast, 0.f, 1.f), FMath::SmoothStep(0.f, 1.f, LieDownShare)));
	}
	if (MortalSag > 0.f)
	{
		StandHold = FMath::Min(StandHold, FMath::Lerp(1.f, FMath::Clamp(MortalSagHoldLeast, 0.f, 1.f), GetMortalSag()));
	}
	StandHold = FMath::Clamp(StandHold, FMath::Clamp(StandHoldMin, 0.f, 1.f), 1.f);
	UE_CLOG(Was >= 0.5f && StandHold < 0.5f, LogAedir, Log, TEXT("[Fall] %s's hold on its hips gives way: the weight %.1f cm past the feet, balance %.2f."), *GetNameSafe(GetOwner()), ToppleOutCm, Balance);
}

void UAedirBalanceComponent::ReadToppledBody(float& OutSunkCm, float& OutTippedDegrees) const
{
	OutSunkCm = 0.f;
	OutTippedDegrees = 0.f;
	const FBodyInstance* Pelvis = BodyMesh ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr;
	const FBodyInstance* Neck = BodyMesh ? BodyMesh->GetBodyInstance(TEXT("neck_01")) : nullptr;
	if (!Pelvis || !BodyControl || !BodyControl->IsReady())
	{
		return;
	}
	// The hips against where the pose has them, and the trunk against the pose's: what the weight has done to the body.
	const FVector Hips = Pelvis->GetUnrealWorldTransform().GetLocation();
	const FVector PoseHips = BodyControl->GetPoseLocation(PelvisBoneName);
	const float Scale = CharacterOwner ? FMath::Max(static_cast<float>(CharacterOwner->GetActorScale3D().Z), 0.1f) : 1.f;
	OutSunkCm = static_cast<float>(PoseHips.Z - Hips.Z) / Scale;
	const FVector Trunk = ((Neck ? Neck->GetUnrealWorldTransform().GetLocation() : BodyMesh->GetBoneLocation(TEXT("neck_01"))) - Hips).GetSafeNormal();
	const FVector PoseTrunk = (BodyControl->GetPoseLocation(TEXT("neck_01")) - PoseHips).GetSafeNormal();
	OutTippedDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Trunk, PoseTrunk)), -1.f, 1.f)));
}

bool UAedirBalanceComponent::HasToppledOver() const
{
	// Only a body whose hold has given goes over by its own weight; a strong one struck about is only swayed. Just made
	// physical, its bodies are not yet where the pose has them.
	// On its knees from a mortal wound it goes down when the wound has it go down, not by the weight past the feet.
	if (StandHold >= 1.f || SpawnPosedLeft > 0.f || ToppleSpawnSettleLeft > 0.f || BodyTeleportGrace > 0.f || MortalStage == 3 || MortalStage == 4)
	{
		return false;
	}
	float SunkCm = 0.f;
	float TippedDegrees = 0.f;
	ReadToppledBody(SunkCm, TippedDegrees);
	return SunkCm >= FallSinkCm || TippedDegrees >= FallTipDegrees;
}

void UAedirBalanceComponent::LogBalanceFrame(float DeltaTime)
{
	// The check: a body held up with the weight falling well past its feet is held by no force a body has.
	{
		// The gait makes this console variable on its first use: looked for before that, it is looked for again until found.
		static const IConsoleVariable* TrailCheck = nullptr;
		TrailCheck = TrailCheck ? TrailCheck : IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.TrailCheck"));
		const bool bHeldUp = !bIsRagdoll && CaptureOutCm > CaptureCheckOutCm && StandHold > CaptureCheckHold;
		if (bHeldUp && CaptureHeldSeconds <= 0.f)
		{
			++CaptureFaults;
			UE_CLOG(TrailCheck && TrailCheck->GetInt() != 0, LogAedir, Log, TEXT("[CaptureCheck] %s is held up with the weight falling %.1f cm past its feet, the hold at %.2f (fault %d)."),
				*GetNameSafe(GetOwner()), CaptureOutCm, StandHold, CaptureFaults);
		}
		CaptureHeldSeconds = bHeldUp ? CaptureHeldSeconds + DeltaTime : 0.f;
		// And no body stays getting up for long held still: neither on through the moves (or back down them) nor its hips
		// moving up or down.
		const bool bRisingNow = bHoisting || (!bIsRagdoll && IsGettingUp());
		const float RiseProgress = bHoisting ? HoistProgress : GetGetUpProgress();
		const float HipsZ = BodyMesh ? static_cast<float>(BodyMesh->GetBoneLocation(PelvisBoneName).Z) : 0.f;
		if (!bRisingNow || FMath::Abs(RiseProgress - GetUpWatchProgress) > 0.05f || FMath::Abs(HipsZ - GetUpWatchHipsZ) > 5.f)
		{
			GetUpWatchProgress = RiseProgress;
			GetUpWatchHipsZ = HipsZ;
			GetUpWatchSeconds = 0.f;
		}
		else if ((GetUpWatchSeconds += DeltaTime) >= GetUpCheckSeconds && GetUpWatchSeconds - DeltaTime < GetUpCheckSeconds)
		{
			++GetUpFaults;
			UE_CLOG(TrailCheck && TrailCheck->GetInt() != 0, LogAedir, Log, TEXT("[GetUpCheck] %s has been held still getting up for %.1f s (step %.2f, hips %.0f cm up) (fault %d)."),
				*GetNameSafe(GetOwner()), GetUpWatchSeconds, RiseProgress, HipsZ - (CharacterOwner ? CharacterOwner->GetActorLocation().Z - (BodyCapsule ? BodyCapsule->GetScaledCapsuleHalfHeight() : 0.f) : 0.f), GetUpFaults);
		}
		const int32 CaptureWho = CVarAedirCaptureLog.GetValueOnGameThread();
		if (CaptureWho != 0 && CharacterOwner && (CaptureWho == 2 || CharacterOwner->IsPlayerControlled()))
		{
			float SunkCm = 0.f;
			float TippedDegrees = 0.f;
			ReadToppledBody(SunkCm, TippedDegrees);
			const FVector Way = CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(CaptureWay);
			const UWorld* World = GetWorld();
			UE_LOG(LogAedir, Log, TEXT("[Capture] %s t=%.3f: past the feet %.1f cm toward fwd %.2f right %.2f, hold %.2f (to %.2f), hips tip %.1f roll %.1f turn %.1f deg, trunk tipped %.1f deg sunk %.1f cm, balance %.2f, %.0f cm/s%s; %s"),
				*GetNameSafe(GetOwner()), World ? World->GetTimeSeconds() : 0.0, CaptureOutCm, Way.X, Way.Y, StandHold, CaptureHoldTarget, CurrentLean.Pitch, CurrentLean.Roll, CurrentLean.Yaw,
				TippedDegrees, SunkCm, Balance, CharacterOwner->GetVelocity().Size2D(), bIsRagdoll ? TEXT(" (down)") : TEXT(""), *FString::Printf(TEXT("%s; held off fwd %.1f right %.1f cm; raw hold %s foot turn %s of it the hips pulled %s"), *CaptureGates,
					CharacterOwner->GetActorForwardVector().Dot(CaptureHoldShift), CharacterOwner->GetActorRightVector().Dot(CaptureHoldShift), *RawHold.ToCompactString(), *RawFootTorque.ToCompactString(), *RawHipPull.ToCompactString()));
		}
	}
	// How long the weight has been past the edge of the feet, standing so that it counts.
	OutsideSeconds = bSupportGrounded && !bIsRagdoll && ComEdgeCm < 0.f ? OutsideSeconds + DeltaTime : 0.f;
	const int32 Who = CVarAedirBalanceLog.GetValueOnGameThread();
	if (Who == 0 || !CharacterOwner || !BodyMesh || (Who == 1 && !CharacterOwner->IsPlayerControlled()))
	{
		return;
	}
	const UWorld* World = GetWorld();
	// Where the bodies themselves put the weight, beside the sampled one (pose and bodies mixed).
	FVector Sum = FVector::ZeroVector;
	double Mass = 0.0;
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->GetBodyMass() > 0.f)
		{
			Sum += Body->GetCOMPosition() * Body->GetBodyMass();
			Mass += Body->GetBodyMass();
		}
	}
	const FVector BodiesCom = Mass > 0.0 ? Sum / Mass : CenterOfMassWorld;
	float BodiesEdge = 0.f;
	if (!bIsRagdoll)
	{
		TArray<FVector2D> Points;
		AddFootSupportPoints(FootLeftBone, BallLeftBone, Points);
		AddFootSupportPoints(FootRightBone, BallRightBone, Points);
		TArray<FVector2D> Hull;
		ComputeConvexHull2D(Points, Hull);
		BodiesEdge = Hull.Num() > 0 ? ComputeSupportMargin(Hull, FVector2D(BodiesCom.X, BodiesCom.Y)) : 0.f;
	}
	// What holds the body up: the hips' control to the capsule and the trunk's upright hold, in Hz, and how far each is off.
	const float Upright = GetUprightStrength();
	const FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	const FVector Hips = Pelvis ? Pelvis->GetUnrealWorldTransform().GetLocation() : BodyMesh->GetBoneLocation(PelvisBoneName);
	const FVector PoseHips = BodyControl ? BodyControl->GetPoseLocation(PelvisBoneName) : Hips;
	const FVector Trunk = (BodyMesh->GetBoneLocation(TEXT("neck_01")) - BodyMesh->GetBoneLocation(PelvisBoneName)).GetSafeNormal();
	const FVector PoseTrunk = BodyControl ? (BodyControl->GetPoseLocation(TEXT("neck_01")) - PoseHips).GetSafeNormal() : Trunk;
	const float TrunkTilt = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(Trunk.Z), -1.f, 1.f)));
	const float PoseTilt = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(PoseTrunk.Z), -1.f, 1.f)));
	const UAedirBodyControlComponent* Control = BodyControl;
	FVector StepWay = FVector::ZeroVector;
	float Urgency = 0.f;
	const bool bStep = GetRecoveryStepRequest(StepWay, Urgency);
	const FVector Velocity = CharacterOwner->GetVelocity();
	const UCharacterMovementComponent* Movement = CharacterOwner->GetCharacterMovement();
	const float Slope = Movement && Movement->CurrentFloor.bBlockingHit ? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(Movement->CurrentFloor.HitResult.ImpactNormal.Z), -1.f, 1.f))) : 0.f;
	float LogSunkCm = 0.f;
	float LogTippedDegrees = 0.f;
	ReadToppledBody(LogSunkCm, LogTippedDegrees);
	UE_LOG(LogAedir, Log, TEXT("[BalanceLog] %s t %.3f com %.1f %.1f bodies %.1f %.1f area %.0f edge %.1f bodiesedge %.1f margin %.1f counts %d out %.2f s | bal %.3f loss %.2f/s rec %.2f/s lean %.1f %.1f sunk %.1f tipped %.0f | hips %.0f Hz off %.1f cm trunk %.0f Hz tilt %.1f pose %.1f | step %d urg %.2f way %.2f %.2f stumble %d stagger %.2f | speed %.0f slope %.0f down %d | topple %.1f for %.2f hold %.2f sunk %.1f | distrust %.2f s %d frame %.3f"),
		*GetNameSafe(GetOwner()), World ? World->GetTimeSeconds() : 0.0, CenterOfMassWorld.X, CenterOfMassWorld.Y, BodiesCom.X, BodiesCom.Y, SupportAreaCm2, ComEdgeCm, BodiesEdge, SupportMargin, bComEdgeCounts ? 1 : 0, OutsideSeconds,
		Balance, LastComLoss, LastRecovery, CurrentLean.Pitch, CurrentLean.Roll, LogSunkCm, LogTippedDegrees,
		Control ? Control->HipLinearStrength * FMath::Lerp(0.35f, 1.f, Upright) * StandHold : 0.f, FVector::Dist(Hips, PoseHips), Control ? Control->PostureStrength * FMath::Lerp(0.35f, 1.f, Upright) * StandHold : 0.f, TrunkTilt, PoseTilt,
		bStep ? 1 : 0, Urgency, StepWay.X, StepWay.Y, bStumbling ? 1 : 0, StaggerSeconds, Velocity.Size2D(), Slope, bIsRagdoll ? 1 : 0, ToppleOutCm, ToppleOutSeconds, StandHold, LogSunkCm, ComDistrustSeconds, ComDistrustSamples, DeltaTime);
}

void UAedirBalanceComponent::LogLag() const
{
	const int32 Who = CVarAedirLagLog.GetValueOnGameThread();
	if (Who == 0 || !CharacterOwner || !BodyMesh || !BodyControl || !BodyControl->IsReady() || bIsRagdoll || IsGettingUp() || (Who == 1 && !CharacterOwner->IsPlayerControlled()))
	{
		return;
	}
	const FQuat Actor = CharacterOwner->GetActorQuat();
	FString Line;
	for (const TCHAR* Name : { TEXT("pelvis"), TEXT("spine_03"), TEXT("spine_05"), TEXT("neck_01"), TEXT("head"), TEXT("clavicle_l"), TEXT("clavicle_r"), TEXT("upperarm_l"), TEXT("upperarm_r") })
	{
		const FBodyInstance* Body = BodyMesh->GetBodyInstance(FName(Name));
		if (!Body)
		{
			continue;
		}
		FQuat Off = Body->GetUnrealWorldTransform().GetRotation() * BodyControl->GetPoseTransform(FName(Name)).GetRotation().Inverse();
		Off.EnforceShortestArcWith(FQuat::Identity);
		const FVector Turned = Actor.UnrotateVector(Off.ToRotationVector()) * (180.0 / UE_DOUBLE_PI);
		Line += FString::Printf(TEXT(" %s %.1f %.1f %.1f;"), Name, Turned.X, Turned.Y, Turned.Z);
	}
	const UWorld* World = GetWorld();
	const FVector Velocity = Actor.UnrotateVector(CharacterOwner->GetVelocity());
	UE_LOG(LogAedir, Log, TEXT("[Lag] %s t %.3f speed %.0f %.0f yaw %.1f stagger %.2f balance %.2f hold %.2f |%s"), *GetNameSafe(GetOwner()), World ? World->GetTimeSeconds() : 0.0, Velocity.X, Velocity.Y, CharacterOwner->GetActorRotation().Yaw, StaggerSeconds, Balance, StandHold, *Line);
}

void UAedirBalanceComponent::LogHold() const
{
	const int32 Who = CVarAedirHoldLog.GetValueOnGameThread();
	if (Who == 0 || !CharacterOwner || !BodyMesh || !BodyCapsule || (Who == 1 && !CharacterOwner->IsPlayerControlled()))
	{
		return;
	}
	const FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	const FVector Hips = Pelvis ? Pelvis->GetUnrealWorldTransform().GetLocation() : BodyMesh->GetBoneLocation(PelvisBoneName);
	const FVector PoseHips = BodyControl ? BodyControl->GetPoseLocation(PelvisBoneName) : Hips;
	const FVector Give = CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(Hips - PoseHips);
	const FVector Trunk = BodyMesh->GetBoneLocation(TEXT("neck_01")) - BodyMesh->GetBoneLocation(PelvisBoneName);
	const float Tip = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(Trunk.GetSafeNormal().Z), -1.f, 1.f)));
	// The ground under the hips, found straight down from them.
	FHitResult Ground;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(AedirHoldLog), false, CharacterOwner);
	const bool bGround = GetWorld() && GetWorld()->LineTraceSingleByChannel(Ground, Hips, Hips - FVector(0.0, 0.0, 300.0), ECC_Visibility, Query);
	const UWorld* World = GetWorld();
	// The hands over the same ground and how fast they go, and the fastest part of the body: what a hand meets the ground with.
	const FBodyInstance* HandL = BodyMesh->GetBodyInstance(TEXT("hand_l"));
	const FBodyInstance* HandR = BodyMesh->GetBodyInstance(TEXT("hand_r"));
	const double GroundZ = bGround ? Ground.ImpactPoint.Z : Hips.Z;
	float Fastest = 0.f;
	for (const FBodyInstance* Piece : BodyMesh->Bodies)
	{
		Fastest = Piece && Piece->IsInstanceSimulatingPhysics() ? FMath::Max(Fastest, static_cast<float>(Piece->GetUnrealWorldVelocity().Size())) : Fastest;
	}
	UE_LOG(LogAedir, Log, TEXT("[Hold] %s t %.3f down %d bal %.3f out %.1f edge %.1f hold %.3f | give %.1f fwd %.1f side %.1f up %.1f | hips over ground %.1f at %.1f %.1f | trunk tip %.1f way %.1f %.1f | lie %.2f hands over ground L %.1f R %.1f at %.0f %.0f cm/s, fastest part %.0f cm/s"),
		*GetNameSafe(GetOwner()), World ? World->GetTimeSeconds() : 0.0, bIsRagdoll ? 1 : 0, Balance, ToppleOutCm, ComEdgeCm, StandHold,
		Give.Size(), Give.X, Give.Y, Give.Z, bGround ? Hips.Z - Ground.ImpactPoint.Z : -1.0, Hips.X, Hips.Y, Tip, Trunk.X, Trunk.Y, LieDownShare,
		HandL ? HandL->GetUnrealWorldTransform().GetLocation().Z - GroundZ : -1.0, HandR ? HandR->GetUnrealWorldTransform().GetLocation().Z - GroundZ : -1.0,
		HandL ? HandL->GetUnrealWorldVelocity().Size() : 0.0, HandR ? HandR->GetUnrealWorldVelocity().Size() : 0.0, Fastest);
}

void UAedirBalanceComponent::UpdateStumbleWalk(float DeltaTime)
{
	UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr;
	const UWorld* StumbleWorld = GetWorld();
	// Dying away after the blow that started it.
	const float Fade = StumbleWorld ? 1.f - FMath::Square(FMath::Clamp(static_cast<float>(StumbleWorld->GetTimeSeconds() - StumbleBlowTime) / FMath::Max(StumbleWalkSeconds, 0.05f), 0.f, 1.f)) : 0.f;
	// On one leg for a kick there is no hurried walk: the body goes over its standing foot as it is, not dragged on the way it went.
	// Just hauled up, the body settles where it stood up: walked off, the capsule would leave it behind.
	const UAedirCombatComponent* StumbleCombat = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirCombatComponent>() : nullptr;
	const bool bOneLeg = StumbleCombat && StumbleCombat->IsKicking();
	// Sunk onto its knees from a mortal wound it has no feet under it to stumble on: it stays where it knelt.
	const bool bKneeling = (IsMortallyWounded() && MortalStage >= 3) || AedirKneelShare(CharacterOwner) > 0.f;
	bStumbling = Movement && !bIsRagdoll && !IsGettingUp() && HoistSettleLeft <= 0.f && !bOneLeg && !bKneeling && Movement->IsMovingOnGround() && (Balance < StumbleWalkBelowBalance || StaggerSeconds > 0.f) && !LeanDirection.IsNearlyZero() && Fade > 0.f;
	if (!bStumbling || !bShoveWalksCapsule)
	{
		return;
	}
	// Steered where the steering is: the player's own machine, or the server for anyone else.
	if (!CharacterOwner->IsLocallyControlled() && !(CharacterOwner->HasAuthority() && !CharacterOwner->IsPlayerControlled()))
	{
		return;
	}
	const float Share = FMath::Clamp((StumbleWalkBelowBalance - Balance) / FMath::Max(StumbleWalkBelowBalance, KINDA_SMALL_NUMBER), 0.f, 1.f);
	const FVector Way = CharacterOwner->GetActorTransform().TransformVectorNoScale(FVector(LeanDirection.X, LeanDirection.Y, 0.f)).GetSafeNormal2D();
	// At least this fast the way it goes over, whatever else the legs were doing; quicker than that it may go.
	const bool bUnfelled = StumbleWorld && StumbleWorld->GetTimeSeconds() < UnfelledUntil;
	const float Wanted = StumbleWalkSpeed * FMath::Lerp(StumbleWalkMinShare, 1.f, Share) * Fade * (bUnfelled ? UnfelledStumbleShare : 1.f)
		* (StumbleWorld && StumbleWorld->GetTimeSeconds() - SoftBlowTime < StumbleWalkSeconds ? FMath::Lerp(SoftStumbleShare, 1.f, AedirOldGiveShare()) : 1.f);
	const float Along = static_cast<float>(FVector::DotProduct(Movement->Velocity, Way));
	// The legs walk it, so they are not braking against it, and are hurried on where they lag behind.
	CharacterOwner->AddMovementInput(Way, FMath::Clamp(Wanted / FMath::Max(Movement->GetMaxSpeed(), 1.f), 0.f, 1.f));
	if (Along < Wanted)
	{
		Movement->Velocity += Way * ((Wanted - Along) * AedirFrame::Share(12.f, DeltaTime));
	}
	static const IConsoleVariable* HitLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	const UWorld* World = GetWorld();
	if (HitLog && HitLog->GetInt() != 0 && World && World->GetTimeSeconds() >= NextStumbleLogTime)
	{
		NextStumbleLogTime = World->GetTimeSeconds() + 0.1;
		UE_LOG(LogAedir, Log, TEXT("[Stumble] %s balance %.2f, walked %s at %.0f cm/s, hips %s"), *GetNameSafe(GetOwner()), Balance, *Way.ToCompactString(), CharacterOwner->GetVelocity().Size2D(), *CurrentLean.ToCompactString());
	}
}

void UAedirBalanceComponent::UpdateCapsuleFollow(float DeltaTime)
{
	UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr;
	if (!bCapsuleFollowsBody || !Movement || !BodyMesh || bIsRagdoll || IsGettingUp() || HoistSettleLeft > 0.f || !Movement->IsMovingOnGround() || DeltaTime <= 0.f)
	{
		return;
	}
	// Steered where the steering is: the player's own machine, or the server for anyone else.
	if (!CharacterOwner->IsLocallyControlled() && !(CharacterOwner->HasAuthority() && !CharacterOwner->IsPlayerControlled()))
	{
		return;
	}
	// The trunk's own going: the hips and the spine, weighed by their mass.
	FVector Sum = FVector::ZeroVector;
	float Mass = 0.f;
	for (const TCHAR* Bone : { TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05") })
	{
		if (const FBodyInstance* Body = BodyMesh->GetBodyInstance(FName(Bone)); Body && Body->IsInstanceSimulatingPhysics())
		{
			Sum += Body->GetUnrealWorldVelocity() * Body->GetBodyMass();
			Mass += Body->GetBodyMass();
		}
	}
	if (Mass <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	FVector Ahead = Sum / Mass - Movement->Velocity;
	Ahead.Z = 0.0;
	const float Size = static_cast<float>(Ahead.Size());
	if (Size <= CapsuleFollowFromSpeed)
	{
		return;
	}
	// Only what is past the threshold, so a body swaying over its feet does not walk the capsule about.
	Movement->Velocity += Ahead * ((Size - CapsuleFollowFromSpeed) / Size * AedirFrame::Share(CapsuleFollowPerSecond, DeltaTime));
}

void UAedirBalanceComponent::LiftLegsOutOfGround()
{
	UWorld* World = GetWorld();
	if (!World || !BodyMesh)
	{
		return;
	}
	// Standing, the feet are set on the ground by the pose and the legs pass through it, so their shapes sit a little in it.
	// The whole body is lifted by as much as any leg is in the ground the moment it meets the ground, or that leg is shot out.
	float Deepest = 0.f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirLegsOutOfGround), false, GetOwner());
	for (FBodyInstance* Body : BodyMesh->Bodies)
	{
		const FString Bone = Body && Body->GetBodySetup() ? Body->GetBodySetup()->BoneName.ToString() : FString();
		if (!(Bone.Contains(TEXT("thigh")) || Bone.Contains(TEXT("calf")) || Bone.Contains(TEXT("foot")) || Bone.Contains(TEXT("ball"))))
		{
			continue;
		}
		const FBox Bounds = Body->GetBodyBounds();
		const FVector Middle = Bounds.GetCenter();
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, FVector(Middle.X, Middle.Y, Bounds.Max.Z + AedirLegGroundProbeCm), FVector(Middle.X, Middle.Y, Bounds.Min.Z - AedirLegGroundProbeCm), ECC_WorldStatic, Params))
		{
			Deepest = FMath::Max(Deepest, static_cast<float>(Hit.ImpactPoint.Z - Bounds.Min.Z));
		}
	}
	Deepest = FMath::Min(Deepest, AedirLegGroundLiftMaxCm);
	if (Deepest <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	for (FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->IsValidBodyInstance())
		{
			FTransform Moved = Body->GetUnrealWorldTransform();
			Moved.AddToTranslation(FVector(0.f, 0.f, Deepest));
			Body->SetBodyTransform(Moved, ETeleportType::TeleportPhysics);
		}
	}
	PartImpactQuietUntil = World->GetTimeSeconds() + ImpactAfterTeleportSeconds;
	UE_LOG(LogAedir, Log, TEXT("[Fall] %s's legs were %.1f cm in the ground going down and the body is lifted out of it."), *GetOwner()->GetName(), Deepest);
}

void UAedirBalanceComponent::SettleRagdollEntry(float DeltaTime)
{
	if (RagdollSettleLeft <= 0.f || !BodyMesh)
	{
		return;
	}
	RagdollSettleLeft = bIsRagdoll ? RagdollSettleLeft - DeltaTime : 0.f;
	CapRagdollEntrySpeeds();
}

void UAedirBalanceComponent::CapRagdollEntrySpeeds()
{
	// Going down, and for a moment after, nothing in the body rises faster than it did then, and no part of a leg moves or
	// spins faster against the body than a loose leg could: what the joints and the ground push back as they take hold of a
	// body caught mid-step does not throw it up or fling its legs.
	for (FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (!Body || !Body->IsInstanceSimulatingPhysics())
		{
			continue;
		}
		FVector Velocity = Body->GetUnrealWorldVelocity();
		const FVector Was = Velocity;
		Velocity.Z = FMath::Min(Velocity.Z, static_cast<double>(RagdollRiseLimit));
		const FString Bone = Body->GetBodySetup() ? Body->GetBodySetup()->BoneName.ToString() : FString();
		const bool bLeg = Bone.Contains(TEXT("thigh")) || Bone.Contains(TEXT("calf")) || Bone.Contains(TEXT("foot")) || Bone.Contains(TEXT("ball"));
		const FVector Own = Velocity - RagdollCarried;
		if (bLeg && Own.Size() > RagdollEntryLegSpeed)
		{
			Velocity = RagdollCarried + Own.GetSafeNormal() * RagdollEntryLegSpeed;
		}
		if (!Velocity.Equals(Was, 0.1))
		{
			Body->SetLinearVelocity(Velocity, false);
		}
		const FVector Spin = Body->GetUnrealWorldAngularVelocityInRadians();
		const float MaxSpin = FMath::DegreesToRadians(RagdollEntryLegSpinDegrees);
		if (bLeg && Spin.Size() > MaxSpin)
		{
			Body->SetAngularVelocityInRadians(Spin.GetSafeNormal() * MaxSpin, false);
		}
	}
}

void UAedirBalanceComponent::WatchFall(float DeltaTime)
{
	if (FallWatchLeft <= 0.f || !BodyMesh)
	{
		return;
	}
	FallWatchLeft -= DeltaTime;
	// How high the hips go above where they were when the body went down, and the fastest any part rises and moves.
	if (const FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName))
	{
		FallMaxRise = FMath::Max(FallMaxRise, static_cast<float>(Pelvis->GetUnrealWorldTransform().GetLocation().Z) - FallStartZ);
		if (Pelvis->GetUnrealWorldVelocity().Z > AedirFallFlyingSpeed)
		{
			const UAedirStatsComponent* FlyingStats = FindStats();
			// What the body is in or against just then.
			FString Touching;
			if (UWorld* FlyWorld = GetWorld())
			{
				TArray<FOverlapResult> Overlaps;
				FCollisionQueryParams FlyParams(SCENE_QUERY_STAT(AedirFlying), false, GetOwner());
				FlyWorld->OverlapMultiByObjectType(Overlaps, Pelvis->GetUnrealWorldTransform().GetLocation(), FQuat::Identity, FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects), FCollisionShape::MakeSphere(60.f), FlyParams);
				for (const FOverlapResult& Overlap : Overlaps)
				{
					Touching += FString::Printf(TEXT(" %s/%s"), *GetNameSafe(Overlap.GetActor()), *GetNameSafe(Overlap.GetComponent()));
				}
			}
			UE_LOG(LogAedir, Log, TEXT("[Fall] %s's hips fly up at %.0f cm/s, %.2f s in: down %d, getting up %d (%.2f), dead %d, simulating %d, kinematic %d, mesh on capsule %d, near:%s"), *GetOwner()->GetName(), Pelvis->GetUnrealWorldVelocity().Z, AedirFallWatchSeconds - FallWatchLeft,
				bIsRagdoll ? 1 : 0, IsGettingUp() ? 1 : 0, GetGetUpProgress(), FlyingStats && FlyingStats->IsDead() ? 1 : 0, Pelvis->IsInstanceSimulatingPhysics() ? 1 : 0, Pelvis->IsInstanceSimulatingPhysics() ? 0 : 1, BodyMesh->GetAttachParent() == BodyCapsule ? 1 : 0, *Touching);
		}
	}
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->IsInstanceSimulatingPhysics())
		{
			const FVector Velocity = Body->GetUnrealWorldVelocity();
			FallMaxUpSpeed = FMath::Max(FallMaxUpSpeed, static_cast<float>(Velocity.Z));
			if (Velocity.Size() > FallMaxSpeed)
			{
				FallMaxSpeed = static_cast<float>(Velocity.Size());
				FallFastestBone = Body->GetBodySetup() ? Body->GetBodySetup()->BoneName : NAME_None;
				FallFastestAt = AedirFallWatchSeconds - FallWatchLeft;
			}
		}
	}
	if (FallWatchLeft <= 0.f)
	{
		UE_LOG(LogAedir, Log, TEXT("[Fall] %s went down at %.0f cm/s: the hips rose %.1f cm, fastest rise %.0f cm/s, fastest part %.0f cm/s (%s, %.2f s in)%s"), *GetOwner()->GetName(), FallEntrySpeed, FallMaxRise, FallMaxUpSpeed, FallMaxSpeed, *FallFastestBone.ToString(), FallFastestAt,
			bFallStruck && BodyMesh ? *FString::Printf(TEXT(", the hips %.0f cm from where it was struck"), FVector::Dist2D(FallStruckFrom, BodyMesh->GetBoneLocation(PelvisBoneName))) : TEXT(""));
		bFallStruck = false;
	}
}

void UAedirBalanceComponent::WatchRisingFeet(float DeltaTime)
{
	static const IConsoleVariable* Watch = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.GetUpWatch"));
	if (!Watch)
	{
		Watch = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.GetUpWatch"));
	}
	if (!Watch || Watch->GetInt() == 0 || !BodyMesh)
	{
		return;
	}
	const bool bRising = bHoisting && HoistProgress >= static_cast<float>(HoistStages().Num() - 1) - 1.f;
	const bool bSettled = HoistSettleLeft > 0.f;
	if (bRising || bSettled)
	{
		FeetWatchLeft = 0.8f;
	}
	else if (FeetWatchLeft <= 0.f)
	{
		return;
	}
	FeetWatchLeft -= DeltaTime;
	if (FeetWatchLeft <= 0.f || (bIsRagdoll && !bHoisting && !bHoistFinished))
	{
		UE_LOG(LogAedir, Log, TEXT("[RiseFeet] %s: coming up %.2f s, both feet off the ground %.2f s of it (at most %.1f cm); stood up %.2f s, off the ground %.2f s (at most %.1f cm)%s"), *GetNameSafe(GetOwner()), FeetWatchSeconds[0], FeetWatchAir[0], FeetWatchMost[0], FeetWatchSeconds[1], FeetWatchAir[1], FeetWatchMost[1], bIsRagdoll ? TEXT(", and down again") : TEXT(""));
		FeetWatchLeft = 0.f;
		for (int32 Part = 0; Part < 2; ++Part)
		{
			FeetWatchSeconds[Part] = FeetWatchAir[Part] = FeetWatchMost[Part] = 0.f;
		}
		return;
	}
	const int32 Part = bHoisting ? 0 : 1;
	float Lowest = UE_BIG_NUMBER;
	for (const TCHAR* Name : { TEXT("foot_l"), TEXT("ball_l"), TEXT("foot_r"), TEXT("ball_r") })
	{
		if (const FBodyInstance* Foot = BodyMesh->GetBodyInstance(FName(Name)))
		{
			const FBox Bounds = Foot->GetBodyBounds();
			FVector Under;
			if (TraceStandingGround(Bounds.GetCenter() + FVector(0.f, 0.f, 30.f), Bounds.GetCenter() - FVector(0.f, 0.f, 200.f), Under, false))
			{
				Lowest = FMath::Min(Lowest, static_cast<float>(Bounds.Min.Z - Under.Z));
			}
		}
	}
	FeetWatchSeconds[Part] += DeltaTime;
	if (Lowest < UE_BIG_NUMBER && Lowest > 3.f)
	{
		FeetWatchAir[Part] += DeltaTime;
		FeetWatchMost[Part] = FMath::Max(FeetWatchMost[Part], Lowest);
	}
}

void UAedirBalanceComponent::DrivePelvis()
{
	FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	if (!Pelvis)
	{
		return;
	}

	// Everything hangs from the pelvis, which goes exactly where the pose has it.
	FTransform PelvisPose = BodyMesh->GetSocketTransform(PelvisBoneName, RTS_World);
	PelvisPose.SetScale3D(FVector::OneVector);
	Pelvis->SetBodyTransform(PelvisPose, ETeleportType::None);
}

void UAedirBalanceComponent::SetRagdollPresentation(bool bRagdoll)
{
	ApplyRagdollPhysics(bRagdoll);

	if (bRagdoll)
	{
		OnFell.Broadcast();
	}
	else
	{
		OnGotUp.Broadcast();
	}
}

void UAedirBalanceComponent::ApplyRagdollPhysics(bool bRagdoll)
{
	if (!CharacterOwner || !BodyMesh || !BodyCapsule)
	{
		return;
	}
	// Every part tells when it strikes something, so a hard landing hurts the part that took it.
	for (FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body)
		{
			Body->SetInstanceNotifyRBCollision(true);
		}
	}

	UpdateMotors(0.f, true);
	ApplyBodyContacts(bRagdoll);
	ApplyJointLimits(bRagdoll);
	ApplyLegPhysics(bRagdoll);

	UCharacterMovementComponent* Movement = CharacterOwner->GetCharacterMovement();
	FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);

	if (bRagdoll)
	{
		MeshRelativeAtFall = BodyMesh->GetAttachParent() == BodyCapsule ? BodyMesh->GetRelativeTransform() : MeshRestRelative;
		GetUpLeft = 0.f;
		bHipsInitialized = false;
		bHoisting = false;
		bHoistFinished = false;
		HoistDrive = 0.f;
		HoistSettleLeft = 0.f;
		bSettleHolding = false;
		SettleSinkNow = 0.f;
		if (BodyControl)
		{
			BodyControl->SetHoist(0.f);
			BodyControl->SetHipsCarried(false);
			BodyControl->SetRising(false);
			BodyControl->SetLimp(true);
			BodyControl->SetFeetPlanted(false, false);
			bFootPlanted[0] = false;
			bFootPlanted[1] = false;
		}
		// Down, nothing holds the hips up any more.
		if (bHipJointActive && HipJoint)
		{
			HipJoint->ConstraintInstance.SetLinearDriveParams(0.f, 0.f, 0.f);
			HipJoint->ConstraintInstance.SetAngularDriveParams(0.f, 0.f, 0.f);
		}
		// The body goes down with the way it was moving, not up: a blow or a slip never throws it into the air.
		const FVector Carried = CharacterOwner->GetVelocity();
		if (Pelvis)
		{
			Pelvis->SetInstanceSimulatePhysics(true);
		}
		// Standing, the legs went through the ground and through each other untouched; now they meet it, and a leg found in it
		// is let out slowly instead of shot out of it.
		for (FBodyInstance* Body : BodyMesh->Bodies)
		{
			if (Body)
			{
				Body->SetMaxDepenetrationVelocity(RagdollEntryOutOfGroundSpeed);
			}
		}
		LiftLegsOutOfGround();
		RagdollSettleLeft = RagdollEntrySettleSeconds;
		RagdollRiseLimit = static_cast<float>(FMath::Max(Carried.Z, 0.0)) + RagdollEntryMaxRiseSpeed;
		RagdollCarried = Carried;
		CapRagdollEntrySpeeds();

		if (Movement)
		{
			Movement->DisableMovement();
		}

		BodyCapsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FallWatchLeft = AedirFallWatchSeconds;
		FallStartZ = Pelvis ? static_cast<float>(Pelvis->GetUnrealWorldTransform().GetLocation().Z) : 0.f;
		FallMaxRise = 0.f;
		FallMaxUpSpeed = 0.f;
		FallMaxSpeed = 0.f;
		FallEntrySpeed = static_cast<float>(Carried.Size());
		return;
	}

	if (Pelvis)
	{
		GetUpStartPelvis = Pelvis->GetUnrealWorldTransform();
		GetUpStartPelvis.SetScale3D(FVector::OneVector);
		const FVector PelvisLocation = GetUpStartPelvis.GetLocation();
		FVector Along = (BodyMesh->GetBoneLocation(HeadBoneName) - PelvisLocation).GetSafeNormal2D();
		if (Along.IsNearlyZero())
		{
			Along = CharacterOwner->GetActorForwardVector().GetSafeNormal2D();
		}
		// The hips are carried through getting up, and only then held by the joint again; a fully physical body lifts its own.
		if (!BodyControl)
		{
			Pelvis->SetInstanceSimulatePhysics(false);
		}
		// Moving the capsule and the mesh back onto it drags the limbs along with them; they are put back where they lay after.
		TArray<FTransform> Lying;
		Lying.Reserve(BodyMesh->Bodies.Num());
		for (const FBodyInstance* Body : BodyMesh->Bodies)
		{
			FTransform Lay = Body ? Body->GetUnrealWorldTransform() : FTransform::Identity;
			Lay.SetScale3D(FVector::OneVector);
			Lying.Add(Lay);
		}

		if (IsAuthoritative())
		{
			// Face down the body comes up facing the way its head lay, over its hips. On its back it sits up facing its feet and
			// stands up over them, a little past where the hips lay.
			const bool bFromBack = GetUpStyle == EAedirGetUpStyle::FromBack;
			// Hauled up by the hips, it already stands: it faces the way its hips do, over where they are.
			FVector HipsFacing = FVector::CrossProduct(BodyMesh->GetBoneLocation(TEXT("thigh_r")) - BodyMesh->GetBoneLocation(TEXT("thigh_l")), FVector::UpVector).GetSafeNormal2D();
			if (HipsFacing.IsNearlyZero())
			{
				HipsFacing = CharacterOwner->GetActorForwardVector().GetSafeNormal2D();
			}
			const FVector Facing = bHoistFinished ? HipsFacing : bFromBack ? -Along : Along;
			const FVector StandXY = PelvisLocation + Facing * (bFromBack && !bHoistFinished ? GetUpFromBackStandCm * static_cast<float>(BodyMesh->GetComponentScale().Z) : 0.f);
			FVector Ground;
			if (!TraceStandingGround(StandXY + FVector(0.f, 0.f, 80.f), StandXY - FVector(0.f, 0.f, 200.f), Ground))
			{
				Ground = StandXY - FVector(0.f, 0.f, 10.f);
			}
			const FVector CapsuleLocation = Ground + FVector(0.f, 0.f, BodyCapsule->GetScaledCapsuleHalfHeight() + 1.f);
			CharacterOwner->SetActorLocationAndRotation(CapsuleLocation, FRotator(0.f, Facing.Rotation().Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
			IgnoreLooseThingsAtFeet();
		}

		// A loose pelvis took the mesh along with it. Back on its feet the mesh goes back to the capsule, and the limbs to the pose.
		if (BodyControl)
		{
			PutMeshOnCapsule();
		}
		else
		{
			if (BodyMesh->GetAttachParent() != BodyCapsule)
			{
				BodyMesh->AttachToComponent(BodyCapsule, AedirMeshOnCapsuleRules);
			}
			// Physical hips stay where they lay and are pulled up from there; pose-driven ones are put back on the legs at once.
			BodyMesh->SetRelativeTransform(MeshRelativeAtFall, false, nullptr, bActivePelvis ? ETeleportType::None : ETeleportType::ResetPhysics);
			BodyMesh->UpdateComponentToWorld(EUpdateTransformFlags::None, ETeleportType::None);
		}
		if (bActivePelvis || BodyControl)
		{
			for (int32 Index = 0; Index < BodyMesh->Bodies.Num() && Index < Lying.Num(); ++Index)
			{
				if (FBodyInstance* Body = BodyMesh->Bodies[Index])
				{
					// The hips were held still a moment to put the mesh back on the capsule, and moving it left them a target
					// where the pose has them on it; the next step took them there, simulating or not, at 50 to 80 m/s, 20 to 30
					// cm at once. The target is set to where they lie.
					if (Body == Pelvis && Body->IsInstanceSimulatingPhysics())
					{
						Body->SetInstanceSimulatePhysics(false, false, true);
						Body->SetBodyTransform(Lying[Index], ETeleportType::None);
						Body->SetInstanceSimulatePhysics(true, false, true);
					}
					Body->SetBodyTransform(Lying[Index], ETeleportType::TeleportPhysics);
					if (Body->IsInstanceSimulatingPhysics())
					{
						Body->SetLinearVelocity(FVector::ZeroVector, false);
						Body->SetAngularVelocityInRadians(FVector::ZeroVector, false);
					}
				}
			}
		}

		// The pose takes the body up from the ground the way it lies, slower for a tired or hurt body.
		const UAedirStatsComponent* StatsComponent = FindStats();
		const float Tired = StatsComponent ? 1.f - FMath::Clamp(StatsComponent->GetStaminaFraction(), 0.f, 1.f) : 0.f;
		const float Hurt = StatsComponent ? 1.f - FMath::Clamp(StatsComponent->GetHealth() / FMath::Max(StatsComponent->GetMaxHealth(), 1.f), 0.f, 1.f) : 0.f;
		GetUpTotal = bHoistFinished ? 0.f : FMath::Lerp(GetUpSecondsMin, GetUpSecondsMax, FMath::Clamp(Tired * GetUpTiredShare + Hurt * GetUpHurtShare, 0.f, 1.f));
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s gets up in %.2f s (stamina gone %.2f, health gone %.2f), its feet at %.1f"), *GetOwner()->GetName(), GetUpTotal, Tired, Hurt, CharacterOwner->GetActorLocation().Z - BodyCapsule->GetScaledCapsuleHalfHeight());
		GetUpLeft = GetUpTotal;
		bHipsInitialized = false;
		// It sets out lifting itself with all it has.
		GetUpLift = 1.f;
		GetUpHipTrailMost = 0.f;
		GetUpWaitedSeconds = 0.f;
		GetUpHipTrailSum = 0.f;
		GetUpRiseSeconds = 0.f;
		GetUpLean = FVector2D::ZeroVector;
		if (UAedirGaitComponent* Gait = CharacterOwner->FindComponentByClass<UAedirGaitComponent>(); Gait && !bHoistFinished)
		{
			Gait->BeginGetUpPose();
		}
		// Hauled up already, the muscles take the body from how it stands into the standing pose, physical for a moment.
		if (BodyControl && bHoistFinished)
		{
			BodyControl->SetHoist(0.f);
			BodyControl->SetLimp(false);
			BodyControl->SetRising(false);
			HoistSettleLeft = HoistSettleSeconds;
			bSettleHolding = true;
			SettleSinkStart = -1.f;
			SettleSinkNow = 0.f;
			SettleElapsed = 0.f;
			// The hips' and feet's hold comes in from nothing from this very step on, before the hips are tied to the capsule.
			BodyControl->SetHoldEase(0.f);
			BodyControl->HoldArmsThroughHandover(HandoverArmHoldSeconds);
			BodyTeleportGrace = AedirBodyTeleportGraceSeconds * 2.f;
		}
		// The muscles come back and lift the body through the moves, the hips with them; a blow can still put it back down.
		else if (BodyControl)
		{
			BodyControl->SetLimp(false);
			BodyControl->SetRising(true);
			// The pose takes a moment to start from where the body lies; until then it is not measured against it.
			BodyTeleportGrace = AedirBodyTeleportGraceSeconds * 2.f;
		}
	}

	BodyCapsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	// The capsule's own physical body is made anew with its collision, and the hips are tied to that one.
	if (bHipJointActive && HipJoint)
	{
		HipJoint->BreakConstraint();
		HipJoint->SetConstrainedComponents(BodyCapsule, NAME_None, BodyMesh, PelvisBoneName);
	}
	if (BodyControl)
	{
		BodyControl->RebindHips(BodyCapsule);
	}
	if (Movement)
	{
		if (GetUpLeft > 0.f || HoistSettleLeft > 0.f)
		{
			Movement->DisableMovement();
		}
		else
		{
			Movement->SetMovementMode(MOVE_Walking);
		}
	}
}

void UAedirBalanceComponent::PutMeshOnCapsule()
{
	// Lying, the mesh was let go and carried by the hips, taking their scale on top of its own. It goes back on the capsule
	// exactly as it sat when the body went down, at the size its race and build give it. The engine attaches nothing whose
	// root part simulates, so the hips are held still for the moment it takes, and set loose again without letting go.
	FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	const bool bSimulating = Pelvis && Pelvis->IsInstanceSimulatingPhysics();
	if (bSimulating)
	{
		Pelvis->SetInstanceSimulatePhysics(false, false, true);
	}
	const FTransform MeshWas = BodyMesh->GetComponentTransform();
	BodyMesh->AttachToComponent(BodyCapsule, AedirMeshOnCapsuleRules);
	// Moved as a teleport: moved as a move, the held hips were left a target to go to where the pose had them on the capsule,
	// which the next step still took them to although they simulate again (see where they are put back as they lay).
	BodyMesh->SetRelativeTransform(MeshRelativeAtFall, false, nullptr, ETeleportType::TeleportPhysics);
	// The same relative transform is not applied again, while the world one was the hips': it is worked out anew.
	BodyMesh->UpdateComponentToWorld(EUpdateTransformFlags::None, ETeleportType::TeleportPhysics);
	if (bSimulating)
	{
		Pelvis->SetInstanceSimulatePhysics(true, false, true);
	}
	// The mesh was left where the body fell, its bones going on with the body: put back on the capsule it moves at once,
	// though the head does not. Hair simulated against the mesh would take that move as a fling: it starts afresh instead.
	const FTransform MeshNow = BodyMesh->GetComponentTransform();
	if (FVector::Dist(MeshNow.GetLocation(), MeshWas.GetLocation()) > HairResetMeshMoveCm || MeshNow.GetRotation().AngularDistance(MeshWas.GetRotation()) > FMath::DegreesToRadians(20.f))
	{
		TArray<USceneComponent*> Children;
		BodyMesh->GetChildrenComponents(true, Children);
		for (USceneComponent* Child : Children)
		{
			if (UGroomComponent* Hair = Cast<UGroomComponent>(Child))
			{
				Hair->ResetSimulation();
			}
		}
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s: the mesh went %.0f cm back onto the capsule, the hair starts afresh."), *GetNameSafe(GetOwner()), FVector::Dist(MeshNow.GetLocation(), MeshWas.GetLocation()));
	}
}

float UAedirBalanceComponent::GetGetUpShare() const
{
	return GetUpLeft > 0.f && GetUpTotal > 0.f ? 1.f - FMath::SmoothStep(0.f, 1.f, 1.f - GetUpLeft / GetUpTotal) : 0.f;
}

void UAedirBalanceComponent::StartHoist()
{
	const FBodyInstance* Pelvis = BodyMesh ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr;
	if (!Pelvis || !CharacterOwner)
	{
		return;
	}
	bHoisting = true;
	bHoistFinished = false;
	HoistDrive = 0.f;
	WidenKnees();
	HoistDoneFor = 0.f;
	HoistRestFor = 0.f;
	HoistSeconds = 0.f;
	HoistHighest = 0.f;
	GetUpLift = 1.f;
	HoistAnchor = Pelvis->GetUnrealWorldTransform().GetLocation();
	HoistHeldSeconds = 0.f;
	HoistHand = -1;
	HoistPressHand = PickHoistPressHand();
	HoistPressLostFor = 0.f;
	HoistFreeHand = HoistPressHand;
	HoistOneHandBest = 0.f;
	HoistOneHandStallFor = 0.f;
	bHoistBothHandsDown = false;
	HoistNeutralKey = GetUpKeyWay;
	HoistLeanLogged = 0.f;
	HoistLastStepFor = 0.f;
	HoistStallFrom = 0.f;
	HoistStallFor = 0.f;
	HoistSelfLean = FVector::ZeroVector;
	HoistLeanSmoothed = FVector::ZeroVector;
	HoistLeadSide = FMath::RandBool() ? 1 : 0;
	HoistProgress = 0.f;
	bHoistFeetSet = false;
	bHoistStandKnown = false;
	HoistStyle = LyingStyle;
	if (HoistFailsFall != RagdollStartTime)
	{
		HoistFailsFall = RagdollStartTime;
		HoistFails = 0;
		HoistAbleSince = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	}
	HoistYawMost = 0.f;
	HoistYawTurned = 0.f;
	HoistHeadMost = 0.f;
	HoistRollOff = 0.f;
	HoistHeadward = (BodyMesh->GetBoneLocation(ChestBoneName) - HoistAnchor).GetSafeNormal2D();
	if (HoistHeadward.IsNearlyZero())
	{
		HoistHeadward = CharacterOwner->GetActorForwardVector().GetSafeNormal2D();
	}
	FVector Floor;
	HoistGroundZ = TraceStandingGround(HoistAnchor + FVector(0.f, 0.f, 20.f), HoistAnchor - FVector(0.f, 0.f, 300.f), Floor, false) ? static_cast<float>(Floor.Z) : static_cast<float>(HoistAnchor.Z) - 13.f;
	// Which way each palm faces from its hand bone: in the rest pose the palms face in towards the thighs, the normal of the
	// plane of the knuckles.
	if (const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset())
	{
		const FReferenceSkeleton& Bones = Model->GetRefSkeleton();
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
			const int32 Hand = Bones.FindBoneIndex(FName(FString(TEXT("hand")) + Suffix));
			const int32 Middle = Bones.FindBoneIndex(FName(FString(TEXT("middle_metacarpal")) + Suffix));
			const int32 Index = Bones.FindBoneIndex(FName(FString(TEXT("index_metacarpal")) + Suffix));
			const int32 Pinky = Bones.FindBoneIndex(FName(FString(TEXT("pinky_metacarpal")) + Suffix));
			if (Hand == INDEX_NONE || Middle == INDEX_NONE || Index == INDEX_NONE || Pinky == INDEX_NONE)
			{
				continue;
			}
			const FTransform HandRef = FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, Hand);
			const FVector Along = FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, Middle).GetLocation() - HandRef.GetLocation();
			const FVector Across = FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, Index).GetLocation() - FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, Pinky).GetLocation();
			FVector Normal = FVector::CrossProduct(Along, Across).GetSafeNormal();
			// In towards the middle of the body (the left hand lies on +X).
			if (Normal.X * (Side == 0 ? 1.f : -1.f) > 0.f)
			{
				Normal = -Normal;
			}
			HoistPalmLocal[Side] = HandRef.GetRotation().UnrotateVector(Normal);
		}
	}
	// Which way the face looks from the head bone: the body faces along the mesh's +Y in its rest pose.
	if (const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset())
	{
		const FName Rolled[3] = { PelvisBoneName, FName(TEXT("spine_03")), FName(TEXT("spine_05")) };
		for (int32 Index = 0; Index < 3; ++Index)
		{
			const int32 Bone = Model->GetRefSkeleton().FindBoneIndex(Rolled[Index]);
			HoistBellyLocal[Index] = Bone != INDEX_NONE ? FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), Bone).GetRotation().UnrotateVector(FVector(0.f, 1.f, 0.f)).GetSafeNormal() : FVector::ZeroVector;
		}
		const int32 Head = Model->GetRefSkeleton().FindBoneIndex(HeadBoneName);
		if (Head != INDEX_NONE)
		{
			HoistFaceLocal = FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), Head).GetRotation().UnrotateVector(FVector(0.f, 1.f, 0.f)).GetSafeNormal();
		}
	}
	// How the feet stand flat, and how high their ankles are over the ground then.
	if (const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset())
	{
		const FReferenceSkeleton& Bones = Model->GetRefSkeleton();
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const int32 Foot = Bones.FindBoneIndex(Side == 0 ? FootLeftBone : FootRightBone);
			if (Foot != INDEX_NONE)
			{
				const FTransform FootRef = FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, Foot);
				HoistFootRest[Side] = FootRef.GetRotation();
				HoistAnkleCm = static_cast<float>(FootRef.GetLocation().Z * BodyMesh->GetComponentScale().Z);
				const int32 Ball = Bones.FindBoneIndex(Side == 0 ? BallLeftBone : BallRightBone);
				HoistBallCm = Ball != INDEX_NONE ? static_cast<float>(FAnimationRuntime::GetComponentSpaceTransformRefPose(Bones, Ball).GetLocation().Z * BodyMesh->GetComponentScale().Z) : 3.f;
			}
		}
	}
	UE_LOG(LogAedir, Log, TEXT("[GetUp] %s starts hauling itself up by the hips, lying %s (belly up %.2f)."), *GetNameSafe(GetOwner()), LyingStyle == EAedirGetUpStyle::FromFront ? TEXT("face down") : TEXT("on its back"), ReadBellyWay().Z);
}

void UAedirBalanceComponent::LookWhileDown()
{
	// A body held by its muscles to the pose looks with the pose, which turns the neck and the waist about the chest.
	if (!bIsRagdoll || bHoisting || !BodyMesh || !CharacterOwner || !IsAuthoritative() || (BodyControl && BodyControl->IsReady()))
	{
		return;
	}
	const UAedirStatsComponent* StatsComponent = FindStats();
	if (StatsComponent && (StatsComponent->IsDead() || StatsComponent->IsDying() || StatsComponent->IsKnockedOut()))
	{
		return;
	}
	FBodyInstance* HeadBody = BodyMesh->GetBodyInstance(HeadBoneName);
	if (!HeadBody || !HeadBody->IsInstanceSimulatingPhysics())
	{
		return;
	}
	// A player looks where the camera does, anyone else at whom it fights.
	FVector Wanted = FVector::ZeroVector;
	if (CharacterOwner->IsPlayerControlled())
	{
		Wanted = CharacterOwner->GetControlRotation().Vector();
	}
	else if (const AAedirCreature* Self = Cast<AAedirCreature>(CharacterOwner); Self && Self->Combat && Self->Combat->GetAITarget())
	{
		Wanted = (Self->Combat->GetAITarget()->GetActorLocation() - HeadBody->GetUnrealWorldTransform().GetLocation()).GetSafeNormal();
	}
	if (Wanted.IsNearlyZero())
	{
		return;
	}
	const FVector Face = HeadBody->GetUnrealWorldTransform().GetRotation().RotateVector(HoistFaceLocal);
	const FVector Axis = FVector::CrossProduct(Face, Wanted);
	const float Angle = FMath::Atan2(static_cast<float>(Axis.Size()), static_cast<float>(FVector::DotProduct(Face, Wanted)));
	const float W = UE_TWO_PI * DownLookHz;
	const float LookStable = StableShare(W, GetWorld() ? FMath::Min(GetWorld()->GetDeltaSeconds(), AedirBodyHitchSeconds) : 0.f);
	// The neck turns the head against the chest, and the waist the chest against the hips: every turn is pushed off the
	// part below, so the body as a whole is not spun round on the ground like a top.
	FBodyInstance* ChestBody = BodyMesh->GetBodyInstance(TEXT("spine_05"));
	FBodyInstance* HipsBody = BodyMesh->GetBodyInstance(PelvisBoneName);
	const auto TurnAgainst = [](FBodyInstance* Part, FBodyInstance* Below, const FVector& AccelTorque)
	{
		// The torque is asked as an acceleration of the part turned (by its mean inertia); the part below takes as much back.
		const FVector Inertia = Part->GetBodyInertiaTensor();
		const FVector Torque = AccelTorque * static_cast<float>((Inertia.X + Inertia.Y + Inertia.Z) / 3.0);
		Part->AddTorqueInRadians(Torque, true, false);
		if (Below && Below->IsInstanceSimulatingPhysics())
		{
			Below->AddTorqueInRadians(-Torque, true, false);
		}
	};
	const FVector HeadRelative = HeadBody->GetUnrealWorldAngularVelocityInRadians() - (ChestBody ? ChestBody->GetUnrealWorldAngularVelocityInRadians() : FVector::ZeroVector);
	TurnAgainst(HeadBody, ChestBody, (Axis.GetSafeNormal() * (FMath::Min(Angle, FMath::DegreesToRadians(DownLookMaxDegrees)) * W * W) - HeadRelative * (2.f * W)) * (DownLookShare * LookStable));

	// The trunk turns from the waist after the head: the chest twisted about the spine towards where it looks, the belly less.
	if (ChestFaceLocal.IsNearlyZero())
	{
		if (const USkeletalMesh* Model = BodyMesh->GetSkeletalMeshAsset())
		{
			const int32 ChestIndex = Model->GetRefSkeleton().FindBoneIndex(TEXT("spine_05"));
			ChestFaceLocal = ChestIndex != INDEX_NONE ? FAnimationRuntime::GetComponentSpaceTransformRefPose(Model->GetRefSkeleton(), ChestIndex).GetRotation().UnrotateVector(FVector(0.f, 1.f, 0.f)).GetSafeNormal() : FVector(0.f, 1.f, 0.f);
		}
	}
	const FVector SpineAxis = (BodyMesh->GetBoneLocation(TEXT("neck_01")) - BodyMesh->GetBoneLocation(TEXT("spine_01"))).GetSafeNormal();
	if (ChestBody && ChestBody->IsInstanceSimulatingPhysics() && !SpineAxis.IsNearlyZero())
	{
		const FVector ChestFace = ChestBody->GetUnrealWorldTransform().GetRotation().RotateVector(ChestFaceLocal);
		const FVector FaceFlat = (ChestFace - SpineAxis * FVector::DotProduct(ChestFace, SpineAxis)).GetSafeNormal();
		const FVector WantFlat = (Wanted - SpineAxis * FVector::DotProduct(Wanted, SpineAxis)).GetSafeNormal();
		if (!FaceFlat.IsNearlyZero() && !WantFlat.IsNearlyZero())
		{
			const float Twist = FMath::Atan2(static_cast<float>(FVector::DotProduct(FVector::CrossProduct(FaceFlat, WantFlat), SpineAxis)), static_cast<float>(FVector::DotProduct(FaceFlat, WantFlat)));
			const float Most = FMath::DegreesToRadians(DownTwistMaxDegrees);
			const float Turn = FMath::Clamp(Twist, -Most, Most);
			for (const TPair<const TCHAR*, float>& Part : { TPair<const TCHAR*, float>(TEXT("spine_05"), 1.f), TPair<const TCHAR*, float>(TEXT("spine_03"), DownTwistBellyShare) })
			{
				if (FBodyInstance* Piece = BodyMesh->GetBodyInstance(Part.Key); Piece && Piece->IsInstanceSimulatingPhysics())
				{
					const FVector HipsSpin = HipsBody ? HipsBody->GetUnrealWorldAngularVelocityInRadians() : FVector::ZeroVector;
					const float Spin = static_cast<float>(FVector::DotProduct(Piece->GetUnrealWorldAngularVelocityInRadians() - HipsSpin, SpineAxis));
					TurnAgainst(Piece, HipsBody, SpineAxis * ((Turn * W * W - Spin * 2.f * W) * DownTwistShare * Part.Value * LookStable));
				}
			}
		}
	}
}

void UAedirBalanceComponent::UpdateKickLegContacts()
{
	const AAedirCreature* Self = Cast<AAedirCreature>(CharacterOwner);
	bool bLeft = false;
	FVector Foot = FVector::ZeroVector;
	float Alpha = 0.f;
	// Until the leg is wholly back from the kick: let solid again inside a body it would be thrown out of it.
	const int32 Leg = Self && Self->Combat && Self->Combat->GetKickPose(bLeft, Foot, Alpha) ? (bLeft ? 0 : 1) : -1;
	if (Leg == KickThroughLeg || !BodyMesh)
	{
		return;
	}
	const auto Let = [this](int32 Side, ECollisionResponse Response)
	{
		for (const TCHAR* Part : { TEXT("thigh"), TEXT("calf"), TEXT("foot"), TEXT("ball") })
		{
			if (FBodyInstance* Body = BodyMesh->GetBodyInstance(FName(*FString::Printf(TEXT("%s%s"), Part, Side == 0 ? TEXT("_l") : TEXT("_r")))))
			{
				Body->SetResponseToChannel(ECC_PhysicsBody, Response);
			}
		}
	};
	if (KickThroughLeg >= 0)
	{
		Let(KickThroughLeg, ECR_Block);
	}
	if (Leg >= 0)
	{
		Let(Leg, ECR_Ignore);
	}
	KickThroughLeg = Leg;
}

void UAedirBalanceComponent::StopHoist(const TCHAR* Why)
{
	if (!bHoisting)
	{
		return;
	}
	bHoisting = false;
	HoistDrive = 0.f;
	if (BodyControl)
	{
		BodyControl->SetHoist(0.f);
	}
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	++HoistFails;
	HoistRetryAt = Now + FMath::Lerp(static_cast<float>(HoistRetryRestSecondsMinMax.X), static_cast<float>(HoistRetryRestSecondsMinMax.Y), GetHoistCareful());
	UE_LOG(LogAedir, Log, TEXT("[GetUp] %s stops hauling itself up (%s) after %.2f s, the hips at most %.0f%% of the way up."), *GetNameSafe(GetOwner()), Why, HoistSeconds, HoistHighest * 100.f);
	UE_LOG(LogAedir, Log, TEXT("[DownWatch] %s failed try %d of this fall (%s) at step %.2f, able to get up for %.1f s: turned %.0f deg in all, at most %.0f deg/s, the head at most %.0f cm/s, the belly %.0f deg off where it goes, the hips %.0f cm off the step, lift %.2f."),
		*GetNameSafe(GetOwner()), HoistFails, Why, HoistProgress, Now - HoistAbleSince, HoistYawTurned, HoistYawMost, HoistHeadMost, HoistRollOff, HoistTrailLogged, GetUpLift);
}

bool UAedirBalanceComponent::IsGetUpKeyHeld() const
{
	static const IConsoleVariable* AutoGetUp = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.AutoGetUp"));
	const bool bChooses = bPlayerChoosesGetUp && CharacterOwner && CharacterOwner->IsPlayerControlled() && !(AutoGetUp && AutoGetUp->GetInt() != 0);
	if (!bChooses)
	{
		return true;
	}
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	if (Now - GetUpRequestTime > AedirGetUpRequestHoldSeconds || !BodyMesh)
	{
		return false;
	}
	// Once on the way up any of the walking keys keep it going: off the way they were first held, they lean the body back
	// into balance.
	if (bHoisting && HoistHeldSeconds > 0.f)
	{
		return true;
	}
	// Towards the feet: from the chest to the hips, as the body lies (or as it lay when it started getting up).
	const FVector Feetward = bHoisting ? -HoistHeadward : (BodyMesh->GetBoneLocation(PelvisBoneName) - BodyMesh->GetBoneLocation(ChestBoneName)).GetSafeNormal2D();
	return !Feetward.IsNearlyZero() && FVector::DotProduct(GetUpKeyWay.GetSafeNormal2D(), Feetward) >= GetUpKeyFeetCosine;
}

const TArray<FAedirGetUpStage>& UAedirBalanceComponent::HoistStages() const
{
	return (bHoisting ? HoistStyle : LyingStyle) == EAedirGetUpStyle::FromFront ? FrontGetUpStages : BackGetUpStages;
}

FAedirGetUpStage UAedirBalanceComponent::SampleHoistStage(float Progress) const
{
	const TArray<FAedirGetUpStage>& Stages = HoistStages();
	if (Stages.Num() == 0)
	{
		return FAedirGetUpStage();
	}
	const int32 From = FMath::Clamp(FMath::FloorToInt(Progress), 0, Stages.Num() - 1);
	const int32 To = FMath::Min(From + 1, Stages.Num() - 1);
	const float Alpha = FMath::SmoothStep(0.f, 1.f, FMath::Clamp(Progress - From, 0.f, 1.f));
	const FAedirGetUpStage& A = Stages[From];
	const FAedirGetUpStage& B = Stages[To];
	FAedirGetUpStage Out;
	Out.HipHeightCm = FMath::Lerp(A.HipHeightCm, B.HipHeightCm, Alpha);
	Out.HipBackCm = FMath::Lerp(A.HipBackCm, B.HipBackCm, Alpha);
	Out.TrunkDegrees = FMath::Lerp(A.TrunkDegrees, B.TrunkDegrees, Alpha);
	Out.HipBend = FMath::Lerp(A.HipBend, B.HipBend, Alpha);
	Out.KneeBend = FMath::Lerp(A.KneeBend, B.KneeBend, Alpha);
	Out.BackBow = FMath::Lerp(A.BackBow, B.BackBow, Alpha);
	Out.ArmRaise = FMath::Lerp(A.ArmRaise, B.ArmRaise, Alpha);
	Out.ElbowBend = FMath::Lerp(A.ElbowBend, B.ElbowBend, Alpha);
	Out.Hands = FMath::Lerp(A.Hands, B.Hands, Alpha);
	Out.Legs = FMath::Lerp(A.Legs, B.Legs, Alpha);
	Out.Seconds = B.Seconds;
	Out.Lead = FMath::Lerp(A.Lead, B.Lead, Alpha);
	// A step that gives the forward leg no bends of its own bends it as the other.
	const auto LeadHip = [](const FAedirGetUpStage& S) { return S.Lead > 0.f || S.LeadHipBend != 0.f ? S.LeadHipBend : S.HipBend; };
	const auto LeadKnee = [](const FAedirGetUpStage& S) { return S.Lead > 0.f || S.LeadKneeBend != 0.f ? S.LeadKneeBend : S.KneeBend; };
	Out.LeadHipBend = FMath::Lerp(LeadHip(A), LeadHip(B), Alpha);
	Out.LeadKneeBend = FMath::Lerp(LeadKnee(A), LeadKnee(B), Alpha);
	Out.LeadFootAheadCm = FMath::Lerp(A.LeadFootAheadCm, B.LeadFootAheadCm, Alpha);
	return Out;
}

bool UAedirBalanceComponent::GetHoistStage(FAedirGetUpStage& OutStage, float& OutProgress) const
{
	if (!bHoisting)
	{
		return false;
	}
	OutStage = SampleHoistStage(HoistProgress);
	OutProgress = HoistProgress;
	return true;
}

void UAedirBalanceComponent::UpdateHoist(float FrameSeconds)
{
	if (!bHoisting || !bIsRagdoll || !IsAuthoritative() || !BodyMesh || !CharacterOwner || FrameSeconds <= 0.f)
	{
		return;
	}
	// A long frame goes on as a short one: the pulls are forces, and the keys and the lift are read as they are.
	const float DeltaTime = FMath::Min(FrameSeconds, AedirBodyHitchSeconds);
	FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName);
	const TArray<FAedirGetUpStage>& Stages = HoistStages();
	if (!Pelvis || !Pelvis->IsInstanceSimulatingPhysics() || Stages.Num() < 2)
	{
		StopHoist(TEXT("no hips"));
		return;
	}
	const UWorld* World = GetWorld();
	const bool bFront = HoistStyle == EAedirGetUpStyle::FromFront;
	// Begun lying on its side, the body often settles onto its back or its belly as it starts: before its first step is
	// done it begins again the way it lies now, not turning itself all the way over to get up the way it first chose.
	if (const float BellyUp = static_cast<float>(ReadBellyWay().Z); HoistProgress < HoistRestyleBeforeStep && (bFront ? BellyUp > HoistRestyleBellyUp : BellyUp < -HoistRestyleBellyUp))
	{
		StopHoist(bFront ? TEXT("it lies on its back now") : TEXT("it lies face down now"));
		return;
	}
	const bool bHeld = IsGetUpKeyHeld();

	// Tired or hurt, the steps come the slower, the springs are the weaker and the lift the blows took comes back the slower.
	const UAedirStatsComponent* StatsComponent = FindStats();
	const float Tired = StatsComponent ? 1.f - FMath::Clamp(StatsComponent->GetStaminaFraction(), 0.f, 1.f) : 0.f;
	const float Hurt = StatsComponent ? 1.f - FMath::Clamp(StatsComponent->GetHealth() / FMath::Max(StatsComponent->GetMaxHealth(), 1.f), 0.f, 1.f) : 0.f;
	const int32 SteadyRise = CVarAedirGetUpSteady.GetValueOnGameThread();
	const bool bRollHeld = (SteadyRise & 1) != 0;
	const float Careful = (SteadyRise & 4) != 0 ? GetHoistCareful() : 0.f;
	const float Pace = HoistPace * FMath::Lerp(1.f, HoistCarefulPace, Careful);
	const float Fit = FMath::Lerp(1.f, HoistWeakestShare, FMath::Clamp(Tired * GetUpTiredShare + Hurt * GetUpHurtShare, 0.f, 1.f));
	const float Strength = FMath::Max(Fit, FMath::Lerp(Fit, HoistCarefulStrength, Careful));
	GetUpLift = FMath::Min(GetUpLift + GetUpLiftRecoverPerSecond * Strength * DeltaTime, 1.f);
	HoistSeconds += DeltaTime;

	const FVector Up = FVector::UpVector;
	const float Scale = static_cast<float>(BodyMesh->GetComponentScale().Z);
	const float Stand = FMath::Max(GetPelvisStandHeight(), 10.f);
	const float Size = Stand / 95.f;
	const FVector Hips = Pelvis->GetUnrealWorldTransform().GetLocation();
	const FVector HipsSpeed = Pelvis->GetUnrealWorldVelocity();
	FVector Ground;
	if (!TraceStandingGround(Hips + FVector(0.f, 0.f, 20.f), Hips - FVector(0.f, 0.f, 300.f), Ground, false))
	{
		Ground = FVector(Hips.X, Hips.Y, HoistGroundZ);
	}
	const float Height = static_cast<float>(Hips.Z - Ground.Z);
	HoistHighest = FMath::Max(HoistHighest, Height / Stand);
	// Someone standing walks into the body getting up: their capsule comes up against any part of it, its legs as well.
	if (World)
	{
		static const FName Parts[] = { TEXT("pelvis"), TEXT("spine_03"), TEXT("spine_05"), TEXT("thigh_l"), TEXT("thigh_r"), TEXT("calf_l"), TEXT("calf_r"), TEXT("foot_l"), TEXT("foot_r") };
		for (TActorIterator<AAedirCreature> It(World); It; ++It)
		{
			const AAedirCreature* Other = *It;
			const UCapsuleComponent* OtherCapsule = Other && Other != CharacterOwner ? Other->GetCapsuleComponent() : nullptr;
			if (!OtherCapsule || (Other->Balance && Other->Balance->IsRagdoll()) || FVector::Dist2D(Other->GetActorLocation(), Hips) > 250.f)
			{
				continue;
			}
			const float Reach = OtherCapsule->GetScaledCapsuleRadius() + 8.f * Size;
			const FVector At = Other->GetActorLocation();
			FName Nearest = NAME_None;
			float NearestCm = UE_BIG_NUMBER;
			for (const FName& Part : Parts)
			{
				const FVector PartAt = BodyMesh->GetBoneIndex(Part) != INDEX_NONE ? BodyMesh->GetBoneLocation(Part) : Hips;
				const float Off = static_cast<float>(FVector::Dist2D(At, PartAt));
				if (Off < NearestCm && At.Z - OtherCapsule->GetScaledCapsuleHalfHeight() < PartAt.Z + 10.f)
				{
					NearestCm = Off;
					Nearest = Part;
				}
			}
			static const IConsoleVariable* NearLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
			UE_CLOG(NearLog && NearLog->GetInt() != 0 && GFrameCounter % 30 == 0, LogAedir, Log, TEXT("[GetUp] %s getting up has %s %.0f cm from its %s (touching from %.0f), %.0f cm up, going %.0f cm/s"), *GetNameSafe(GetOwner()), *GetNameSafe(Other),
				NearestCm, *Nearest.ToString(), Reach, At.Z - OtherCapsule->GetScaledCapsuleHalfHeight() - Ground.Z, Other->GetVelocity().Size2D());
			if (NearestCm < Reach)
			{
				BumpedGettingUp(Other, BodyMesh->GetBoneLocation(Nearest), Nearest);
			}
		}
	}
	const FVector Headward = HoistHeadward;
	const FVector Right = FVector::CrossProduct(Up, Headward).GetSafeNormal();
	// The steps start from where the body lies when they begin: until then it may still be sliding or rolling to a stop.
	if (HoistProgress <= 0.f)
	{
		HoistAnchor = Hips;
	}

	const float Last = static_cast<float>(Stages.Num() - 1);
	// The last of the way it stands on its feet: the hips go up no further than the legs reach from them.
	const float FindFeet = FMath::Clamp((HoistProgress - (Last - HoistFeetFromSteps)) / FMath::Max(HoistFeetEaseSteps, 0.05f), 0.f, 1.f);
	float HipsMostCm = UE_BIG_NUMBER;
	for (int32 Side = 0; Side < 2 && FindFeet > 0.f && bHoistFeetSet; ++Side)
	{
		if (bHoistFootStepping[Side])
		{
			continue;
		}
		const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
		const FVector Thigh = BodyMesh->GetBoneLocation(FName(FString(TEXT("thigh")) + Suffix));
		const FVector Knee = BodyMesh->GetBoneLocation(FName(FString(TEXT("calf")) + Suffix));
		const FVector Ankle = BodyMesh->GetBoneLocation(FName(FString(TEXT("foot")) + Suffix));
		const float Leg = static_cast<float>(FVector::Dist(Thigh, Knee) + FVector::Dist(Knee, Ankle)) * HoistLegReachShare;
		const float Aside = FMath::Min(static_cast<float>(FVector::Dist2D(Thigh, HoistFootSpot[Side])), Leg * 0.9f);
		const float Down = FMath::Sqrt(FMath::Square(Leg) - FMath::Square(Aside));
		HipsMostCm = FMath::Min(HipsMostCm, static_cast<float>(HoistFootSpot[Side].Z - Ground.Z) + HoistAnkleCm + Down + static_cast<float>(Hips.Z - Thigh.Z));
	}
	// Where the step has the hips, and how far behind it they are.
	// Standing up off the feet, the hips are first carried forward over where the feet stand (the forward foot, and the other
	// brought in beside it), and only then up: over the first half of the last step.
	const float OverFeet = bHoistStandKnown ? FMath::SmoothStep(0.f, 1.f, FMath::Clamp((HoistProgress - (Last - 1.f)) / FMath::Max(HoistOverFeetSteps, 0.05f), 0.f, 1.f)) * FindFeet : 0.f;
	// Up on its feet the hips are raised only as far as the weight is over the feet: the rise draws the body up and over
	// them, and a body whose weight stays behind its feet is not held up off the ground by the pull (it hung there, arched
	// back, its hips lifted and its trunk never over the feet). The same distance leans the trunk over toward the feet,
	// and the lean goes as the weight comes over them.
	FVector WeightAt = FVector::ZeroVector;
	float WeightKg = 0.f;
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->IsInstanceSimulatingPhysics() && Body->GetBodyMass() > 0.f)
		{
			WeightAt += Body->GetCOMPosition() * Body->GetBodyMass();
			WeightKg += Body->GetBodyMass();
		}
	}
	WeightAt = WeightKg > 0.f ? WeightAt / WeightKg : Hips;
	const FVector FeetMiddle = (BodyMesh->GetBoneLocation(FootLeftBone) + BodyMesh->GetBoneLocation(FootRightBone)) * 0.5;
	const float WeightOffFeet = static_cast<float>(FVector::Dist2D(WeightAt, FeetMiddle)) / FMath::Max(Size, 0.1f);
	const FVector TowardFeet = FVector(FeetMiddle.X - WeightAt.X, FeetMiddle.Y - WeightAt.Y, 0.f).GetSafeNormal();
	const float OnFeet = CVarAedirGetUpOverFeet.GetValueOnGameThread() != 0 ? FMath::Clamp(HoistProgress - GetUpOverFeetFromStep, 0.f, 1.f) : 0.f;
	const float RiseLeft = OnFeet * FMath::Clamp((WeightOffFeet - GetUpOverFeetFreeCm) / FMath::Max(GetUpOverFeetRangeCm, 1.f), 0.f, 1.f);
	const auto HipsAt = [&](const FAedirGetUpStage& Stage)
	{
		FVector Flat = FVector(HoistAnchor.X, HoistAnchor.Y, 0.f) - Headward * (Stage.HipBackCm * Size);
		Flat = FMath::Lerp(Flat, FVector(HoistStandAt.X, HoistStandAt.Y, 0.f), OverFeet);
		float HeightCm = Stage.HipHeightCm * Size;
		HeightCm = FMath::Lerp(HeightCm, FMath::Min(HeightCm, GetUpOffFeetHipsCm * Size), RiseLeft);
		return FVector(Flat.X, Flat.Y, Ground.Z + FMath::Lerp(HeightCm, FMath::Min(HeightCm, HipsMostCm), FindFeet));
	};
	// The step comes along with hips that slid or were pushed off it.
	if ((SteadyRise & 2) != 0 && HoistProgress < Last - 1.f)
	{
		const FVector Astray = (Hips - HipsAt(SampleHoistStage(HoistProgress))) * FVector(1.f, 1.f, 0.f);
		const double Far = Astray.Size() - HoistAnchorSlackCm * Size;
		const bool bOnGround = HoistProgress < static_cast<float>(bFront ? HoistAnchorGroundSteps.X : HoistAnchorGroundSteps.Y);
		if (Far > 0.0 && (bOnGround || HoistStallFor > HoistAnchorStallSeconds))
		{
			HoistAnchor += Astray.GetSafeNormal() * (Far * (bOnGround ? 1.f : AedirFrame::Share(HoistAnchorFollowPerSecond, DeltaTime)));
		}
	}
	HoistTrailLogged = static_cast<float>(FVector::Dist(Hips, HipsAt(SampleHoistStage(HoistProgress))));

	// Held, the head comes up, then the hands go down, and once both are down the steps go on, as fast as the hips keep up
	// with them. Let go, the steps go back, slower, and back on the ground the pull fades and the body lies down again.
	const float HandsDownAt = (HoistHandDelaySeconds + (CVarAedirGetUpGather.GetValueOnGameThread() != 0 ? FMath::Max(HoistHandReachSeconds, HoistHandLeaveSeconds) : HoistHandReachSeconds) + HoistSecondHandLateSeconds) / FMath::Max(HoistPace, 0.25f);
	{
		// How it turns and how fast its head goes, for the log.
		const float YawNow = FMath::RadiansToDegrees(static_cast<float>(Pelvis->GetUnrealWorldAngularVelocityInRadians().Z));
		HoistYawMost = FMath::Max(HoistYawMost, FMath::Abs(YawNow));
		HoistYawTurned += YawNow * DeltaTime;
		const FBodyInstance* HeadNow = BodyMesh->GetBodyInstance(HeadBoneName);
		HoistHeadMost = HeadNow ? FMath::Max(HoistHeadMost, static_cast<float>(HeadNow->GetUnrealWorldVelocity().Size())) : HoistHeadMost;
	}
	const int32 Segment = FMath::Clamp(FMath::FloorToInt(HoistProgress), 0, Stages.Num() - 2);
	const float SegmentSeconds = FMath::Max(Stages[Segment + 1].Seconds, 0.05f);
	if (bHeld)
	{
		// A hurt body gathers itself a moment before anything moves, then goes into it eased.
		const bool bGather = CVarAedirGetUpGather.GetValueOnGameThread() != 0;
		// Only once a fall: begun again the other way (it rolled over), a pause with nothing holding it let it roll on over.
		const bool bGathered = !bGather || HoistSeconds >= HoistGatherPauseSeconds || GatheredForFall == RagdollStartTime;
		GatheredForFall = bGathered ? RagdollStartTime : GatheredForFall;
		UE_CLOG(bGathered && HoistHeldSeconds <= 0.f, LogAedir, Log, TEXT("[GetUp] %s starts moving into getting up %.2f s after deciding to."), *GetNameSafe(GetOwner()), HoistSeconds);
		HoistHeldSeconds += bGathered ? DeltaTime : 0.f;
		HoistDrive = bGathered ? FMath::FInterpConstantTo(HoistDrive, 1.f, DeltaTime, 1.f / FMath::Max(bGather ? FMath::Max(HoistRampSeconds, HoistGatherSeconds) : HoistRampSeconds, 0.01f)) : HoistDrive;
		if (HoistHeldSeconds >= HandsDownAt)
		{
			const float Keeping = 1.f - FMath::SmoothStep(HoistTrailFreeCm * Size, FMath::Max(HoistTrailStopCm, HoistTrailFreeCm + 1.f) * Size, HoistTrailLogged);
			const float Next = FMath::Min(HoistProgress + DeltaTime * Pace / SegmentSeconds * Strength * GetUpLift * Keeping, Last);
			// Each step is reached before the next begins: the body comes into it (the hips within HoistStepArriveCm of
			// where it has them) and only then goes on, or after HoistStepWaitSeconds at most if it cannot come closer.
			const float StepAt = FMath::FloorToFloat(Next);
			const bool bCrossing = StepAt > FMath::FloorToFloat(HoistProgress) && StepAt < Last;
			HoistStepWaited = bCrossing ? HoistStepWaited + DeltaTime : 0.f;
			HoistProgress = bCrossing && HoistTrailLogged > HoistStepArriveCm * Size && HoistStepWaited < HoistStepWaitSeconds ? StepAt - 0.001f : Next;
			// Stuck: the hips held behind the step, the step waiting on them. Only before the last half step: there the body
			// always stands or gives up by its own measure below. (Before, the whole last step was left out, and a body whose
			// hips could not come on over its feet in its first half hung there, arched back off the ground, for good.)
			if (HoistProgress - HoistStallFrom >= HoistStallProgress || HoistProgress >= Last - 0.5f)
			{
				HoistStallFrom = HoistProgress;
				HoistStallFor = 0.f;
			}
			else if ((HoistStallFor += DeltaTime) >= HoistStallSeconds)
			{
				UE_LOG(LogAedir, Log, TEXT("[GetUp] %s is stuck at step %.2f of %.0f, the hips %.0f cm off where it has them (lift %.2f, strength %.2f): it lets itself down to try again."), *GetNameSafe(GetOwner()), HoistProgress, Last, HoistTrailLogged, GetUpLift, Strength);
				StopHoist(TEXT("stuck"));
				return;
			}
		}
	}
	else
	{
		HoistProgress = FMath::Max(HoistProgress - DeltaTime / SegmentSeconds * GetUpSinkPace, 0.f);
		if (HoistProgress <= 0.f)
		{
			HoistDrive = FMath::FInterpConstantTo(HoistDrive, 0.f, DeltaTime, 1.f / FMath::Max(HoistRampSeconds, 0.01f));
			HoistHeldSeconds = FMath::Max(HoistHeldSeconds - DeltaTime, 0.f);
		}
	}
	const auto Ease = [this](float Share) { return bHoistEasedStart ? FMath::SmoothStep(0.f, 1.f, Share) : Share; };
	if (BodyControl)
	{
		BodyControl->SetHoist(Ease(HoistDrive));
	}
	const FAedirGetUpStage Stage = SampleHoistStage(HoistProgress);
	const FVector HipsWanted = HipsAt(Stage);
	// Until the hands are down the hips are left where they lie and only the head and the hands move.
	const float Lift = Ease(FMath::Clamp((HoistHeldSeconds - HandsDownAt) / FMath::Max(HoistRampSeconds, 0.01f), 0.f, 1.f));

	// The whole weight of the body is hauled at the hips.
	float Mass = 0.f;
	float UpperMass = 0.f;
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (Body && Body->IsInstanceSimulatingPhysics())
		{
			Mass += Body->GetBodyMass();
			const FName Bone = Body->BodySetup.IsValid() ? Body->BodySetup->BoneName : NAME_None;
			if (Bone != NAME_None && BodyMesh->BoneIsChildOf(Bone, TEXT("spine_02")))
			{
				UpperMass += Body->GetBodyMass();
			}
		}
	}
	const float Gravity = World ? FMath::Abs(World->GetGravityZ()) : 980.f;
	const float Pull = HoistDrive * GetUpLift * Lift;
	const float WantedHeight = static_cast<float>(HipsWanted.Z - Ground.Z);
	// Above where the step has them the hips are carried the less, down to none HoistCarryEaseCm above: the body sits down
	// into the step under its own weight instead of hanging from the pull.
	const float Carry = Gravity * HoistWeightShare * FMath::Clamp(1.f - (Height - WantedHeight) / FMath::Max(HoistCarryEaseCm * Size, 1.f), 0.f, 1.f);
	// Too high, the hips are drawn down into the step as well, as the legs fold under them (sitting back on the heels).
	// Each spring is taken as the frame's own step would carry it (implicit), so a long frame does not throw it past its mark.
	const float UpStable = CVarAedirStableSprings.GetValueOnGameThread() == 0 ? 1.f : 1.f / (1.f + HoistDampingPerSecond * Strength * DeltaTime + HoistSpringPerSecondSq * Strength * DeltaTime * DeltaTime);
	const float UpAccel = FMath::Clamp(Pull * Carry + Pull * UpStable * (HoistSpringPerSecondSq * Strength * (WantedHeight - Height) - HoistDampingPerSecond * Strength * static_cast<float>(HipsSpeed.Z)), -HoistMaxExtraAccel, Carry + HoistMaxExtraAccel);
	const FVector Over = HipsWanted - Hips;
	const float AcrossK = FMath::Lerp(HoistAcrossSpringPerSecondSq, HoistAcrossFeetSpringPerSecondSq, FindFeet) * Strength;
	const FVector AcrossAccel = (FVector(Over.X, Over.Y, 0.f) * AcrossK - FVector(HipsSpeed.X, HipsSpeed.Y, 0.f) * (2.f * FMath::Sqrt(AcrossK))) * (Pull * StableShare(FMath::Sqrt(AcrossK), DeltaTime));

	// The way the step has the trunk: flat towards where the head lay, up, and on over the feet. On its feet the trunk leans
	// over toward them by how far the weight is off them, upright once it is over them.
	const float TrunkRadians = FMath::DegreesToRadians(Stage.TrunkDegrees);
	FVector Trunk = (Headward * FMath::Cos(TrunkRadians) + Up * FMath::Sin(TrunkRadians)).GetSafeNormal();
	if (OnFeet > 0.f && !TowardFeet.IsNearlyZero())
	{
		const float LeanRadians = FMath::DegreesToRadians(FMath::Min(FMath::Max(WeightOffFeet - GetUpOverFeetFreeCm * 0.5f, 0.f) * GetUpTrunkTiltPerCm, GetUpTrunkTiltMaxDegrees));
		const FVector OverFeetTrunk = (Up * FMath::Cos(LeanRadians) + TowardFeet * FMath::Sin(LeanRadians)).GetSafeNormal();
		Trunk = FMath::Lerp(Trunk, OverFeetTrunk, OnFeet).GetSafeNormal();
	}
	// The chest is drawn out from the hips that way, carrying part of the weight above them; what it is lifted by is taken
	// off what the hips are, so the body as a whole is lifted no more than the hips ask.
	FBodyInstance* Chest = nullptr;
	for (const TCHAR* Name : { TEXT("spine_05"), TEXT("spine_04"), TEXT("spine_03") })
	{
		Chest = Chest ? Chest : BodyMesh->GetBodyInstance(Name);
	}
	FVector ChestForce = FVector::ZeroVector;
	// How steady the body is on what it has on the ground: as much as its lift and strength. The less, the more the weight
	// of a chest leaning off its step draws it on over, and the less the trunk is held up; the keys lean it back.
	const float Steady = FMath::Clamp(FMath::Max(Strength, FMath::Lerp(Strength, HoistCarefulSteady, Careful)) * GetUpLift, 0.f, 1.f);
	FVector Lean = FVector::ZeroVector;
	FVector Balancing = FVector::ZeroVector;
	if (Chest && Chest->IsInstanceSimulatingPhysics() && UpperMass > 0.f)
	{
		const FVector ChestAt = Chest->GetUnrealWorldTransform().GetLocation();
		const FVector ChestWanted = Hips + Trunk * (ChestAboveHips * Scale);
		// Off the step: the trunk tipped from the way the step has it, and the hips gone aside from where it has them. On the
		// hands the body cannot tip; it leans only as it comes up off them.
		const FVector HipsAside = Right * FVector::DotProduct(Hips - HipsWanted, Right);
		const float Unsupported = 1.f - FMath::Clamp(Stage.Hands * 2.f, 0.f, 1.f);
		Lean = FVector(ChestAt.X - ChestWanted.X + HipsAside.X, ChestAt.Y - ChestWanted.Y + HipsAside.Y, 0.f) * Unsupported;
		HoistLeanSmoothed = AedirFrame::Ease(HoistLeanSmoothed, Lean, DeltaTime, 8.f);
		const float ChestHeight = FMath::Max(static_cast<float>(ChestAt.Z - Ground.Z), 20.f * Size);
		const FVector Tip = Lean * (Gravity / ChestHeight * HoistTipShare * (1.f - Steady) * Lift);
		// The keys held off the way they first were lean the body that way; a body nobody plays leans back from its lean
		// a moment after it starts, as it feels it go.
		FVector Keys = FVector::ZeroVector;
		if (CharacterOwner->IsPlayerControlled())
		{
			Keys = bHeld ? (GetUpKeyWay - HoistNeutralKey).GetClampedToMaxSize(1.0) : FVector::ZeroVector;
		}
		else
		{
			HoistSelfLean = AedirFrame::Ease(HoistSelfLean, -HoistLeanSmoothed / FMath::Max(10.f * Size, 1.f), DeltaTime, 4.f);
			Keys = HoistSelfLean.GetClampedToMaxSize(1.0) * HoistSelfBalanceShare;
		}
		Balancing = Keys * (HoistKeyBalanceAccel * HoistDrive * Lift);
		const float ChestK = HoistChestSpringPerSecondSq * Strength * (HoistFreeHand == AedirBothHands ? FMath::Square(HoistSurrenderTrunkScale) : 1.f) * FMath::Lerp(HoistUnsteadyHoldShare, 1.f, Steady);
		const FVector ChestAccel = ((ChestWanted - ChestAt) * ChestK - (Chest->GetUnrealWorldVelocity() - HipsSpeed) * (2.f * FMath::Sqrt(ChestK))) * (Pull * StableShare(FMath::Sqrt(ChestK), DeltaTime)) + FVector(0.f, 0.f, Gravity * HoistChestCarryShare * Pull) + Tip + Balancing;
		ChestForce = ChestAccel.GetClampedToMaxSize(Gravity * HoistWeightShare + HoistMaxExtraAccel + HoistKeyBalanceAccel) * UpperMass;
		Chest->AddForce(ChestForce, true, false);
	}
	Pelvis->AddForce((AcrossAccel * FMath::Lerp(HoistUnsteadyHoldShare, 1.f, Steady) + Balancing * 0.5f + FVector(0.f, 0.f, UpAccel)) * Mass - FVector(0.f, 0.f, FMath::Max(ChestForce.Z, 0.0)), true, false);
	const float LeanCm = static_cast<float>(Lean.Size());
	if (LeanCm > HoistLeanLogged + 6.f * Size)
	{
		HoistLeanLogged = LeanCm;
		UE_CLOG(Steady < HoistTipUnsteady, LogAedir, Log, TEXT("[GetUp] %s leans %.0f cm off its step (steady %.2f, lift %.2f), leaning back at %.0f cm/s2."), *GetNameSafe(GetOwner()), LeanCm, Steady, GetUpLift, Balancing.Size());
	}
	// Leaning over past what it can hold, unsteady, it goes over; steady, a trunk still coming round to its step is no lean.
	if (LeanCm > HoistTipOverCm * Size && Lift > 0.5f && Steady < HoistTipUnsteady)
	{
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s leans %.0f cm off its step and goes over."), *GetNameSafe(GetOwner()), LeanCm);
		GetUpLift = 0.f;
		StopHoist(TEXT("tipped over"));
		return;
	}

	// The trunk is turned the way of the step about the hips, the chest more than the belly.
	// Arms held up in surrender weigh on it, with nothing under the hands: it is turned the harder.
	const float W = UE_TWO_PI * HoistUprightHz * FMath::Sqrt(Strength) * (HoistFreeHand == AedirBothHands ? HoistSurrenderTrunkScale : 1.f);
	// Where the step has the belly: down (face down) or up (on the back) with the trunk flat, the way it stands once upright.
	const FVector BellyWanted = (Headward * FMath::Sin(TrunkRadians) - Up * FMath::Cos(TrunkRadians)) * (bFront ? 1.f : -1.f);
	const float RollPull = HoistDrive * GetUpLift * FMath::Lerp(HoistRollEarlyShare, 1.f, Lift);
	// How hard the whole body is to roll about the spine through its hips, and how fast it rolls about it as a whole: the
	// roll is steered by that, not by the spin of the one light part it is put on, which a long frame threw past its mark.
	double RollInertia = 0.0;
	double RollMomentum = 0.0;
	const FVector RollAxis = (BodyMesh->GetBoneLocation(TEXT("neck_01")) - Hips).GetSafeNormal();
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (bRollHeld && Body && Body->IsInstanceSimulatingPhysics())
		{
			const FVector From = Body->GetCOMPosition() - Hips;
			const double OwnInertia = Body->GetBodyMass() * FMath::Square(6.0 * Size);
			RollInertia += Body->GetBodyMass() * (From - RollAxis * FVector::DotProduct(From, RollAxis)).SizeSquared() + OwnInertia;
			RollMomentum += Body->GetBodyMass() * FVector::DotProduct(FVector::CrossProduct(From, Body->GetUnrealWorldVelocity() - HipsSpeed), RollAxis) + OwnInertia * FVector::DotProduct(Body->GetUnrealWorldAngularVelocityInRadians(), RollAxis);
		}
	}
	const double RollSpin = RollInertia > 0.0 ? RollMomentum / RollInertia : 0.0;
	const auto Align = [&](const FName& BodyName, const FName& From, const FName& To, float Share, int32 BellyIndex)
	{
		FBodyInstance* Part = BodyMesh->GetBodyInstance(BodyName);
		const FVector Along = (BodyMesh->GetBoneLocation(To) - BodyMesh->GetBoneLocation(From)).GetSafeNormal();
		if (!Part || !Part->IsInstanceSimulatingPhysics())
		{
			return static_cast<float>(Along.Z);
		}
		const FVector Axis = FVector::CrossProduct(Along, Trunk);
		const float Angle = FMath::Atan2(static_cast<float>(Axis.Size()), static_cast<float>(FVector::DotProduct(Along, Trunk)));
		const FVector Spin = Part->GetUnrealWorldAngularVelocityInRadians();
		const FVector Tilting = Spin - Trunk * FVector::DotProduct(Spin, Trunk);
		Part->AddTorqueInRadians((Axis.GetSafeNormal() * (Angle * W * W) - Tilting * (2.f * W)) * (Pull * Share * FMath::Lerp(HoistUnsteadyHoldShare, 1.f, Steady) * StableShare(W, DeltaTime)), true, true);
		if (bRollHeld && !HoistBellyLocal[BellyIndex].IsNearlyZero())
		{
			const FVector Belly = Part->GetUnrealWorldTransform().GetRotation().RotateVector(HoistBellyLocal[BellyIndex]);
			const FVector Now = Belly - Along * FVector::DotProduct(Belly, Along);
			const FVector Goal = BellyWanted - Along * FVector::DotProduct(BellyWanted, Along);
			// Nearly along the spine, the way it should face says nothing about the roll.
			const float Tells = FMath::SmoothStep(0.2f, 0.6f, static_cast<float>(FMath::Min(Now.Size(), Goal.Size())));
			const float Roll = FMath::Atan2(static_cast<float>(FVector::DotProduct(FVector::CrossProduct(Now, Goal), Along)), static_cast<float>(FVector::DotProduct(Now, Goal)));
			const float Wr = UE_TWO_PI * HoistRollHz;
			const float Most = FMath::DegreesToRadians(HoistRollMostDegreesPerSecond);
			const float Rate = FMath::Clamp(Roll * Wr * 0.5f, -Most, Most) * Tells;
			// A third of the whole body's roll is borne by each of the three (1 Nm is 10000 kg cm2/s2).
			const double MostTorque = HoistRollMostNm * 10000.0 * Size * Steady;
			const double RollTorque = FMath::Clamp((Rate - RollSpin) * 2.0 * Wr * StableShare(Wr, DeltaTime) * RollInertia, -MostTorque, MostTorque) / 3.0;
			Part->AddTorqueInRadians(Along * (RollTorque * RollPull), true, false);
			// The part itself does not run ahead of the body it turns.
			Part->AddTorqueInRadians(Along * ((RollSpin - FVector::DotProduct(Spin, Along)) * 2.0 * Wr * StableShare(Wr, DeltaTime) * RollPull), true, true);
			HoistRollOff = BellyIndex == 0 ? FMath::RadiansToDegrees(Roll) : HoistRollOff;
		}
		return static_cast<float>(Along.Z);
	};
	Align(PelvisBoneName, PelvisBoneName, TEXT("spine_03"), 0.6f, 0);
	Align(TEXT("spine_03"), TEXT("spine_01"), TEXT("spine_05"), 0.8f, 1);
	const float ChestUp = Align(TEXT("spine_05"), TEXT("spine_01"), TEXT("neck_01"), 1.f, 2);

	// The head is taken up first, the face turned the way the body will stand (face down where the head lay, on the back
	// the feet's way), the neck the harder the longer the keys are held.
	const FVector StandFacing = HoistStyle == EAedirGetUpStyle::FromFront ? Headward : -Headward;
	const float HeadShare = FMath::Max(Ease(FMath::Clamp(HoistHeldSeconds * HoistPace / FMath::Max(HoistHeadSeconds, 0.01f), 0.f, 1.f)), HoistDrive * Lift);
	if (FBodyInstance* HeadBody = BodyMesh->GetBodyInstance(HeadBoneName); HeadBody && HeadBody->IsInstanceSimulatingPhysics() && HeadShare > 0.f)
	{
		const FVector Wanted = StandFacing * (1.f - HoistHeadLiftShare) + Up * HoistHeadLiftShare;
		const FVector Face = HeadBody->GetUnrealWorldTransform().GetRotation().RotateVector(HoistFaceLocal);
		const FVector Axis = FVector::CrossProduct(Face, Wanted.GetSafeNormal());
		const float Angle = FMath::Atan2(static_cast<float>(Axis.Size()), static_cast<float>(FVector::DotProduct(Face, Wanted.GetSafeNormal())));
		const float Wh = UE_TWO_PI * HoistHeadHz;
		HeadBody->AddTorqueInRadians((Axis.GetSafeNormal() * (Angle * Wh * Wh) - HeadBody->GetUnrealWorldAngularVelocityInRadians() * (2.f * Wh)) * (HeadShare * AedirStableSpring(Wh, DeltaTime)), true, true);
	}

	// The hands go down on the ground, the nearer one first, palms flat: face down beside the shoulders, on the back beside
	// the hips; the body leans on them for as long as the step has them down.
	if (HoistHand < 0 && HoistHeldSeconds * HoistPace >= HoistHandDelaySeconds)
	{
		HoistHand = BodyMesh->GetBoneLocation(TEXT("hand_l")).Z <= BodyMesh->GetBoneLocation(TEXT("hand_r")).Z ? 0 : 1;
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s puts its hands to the ground, the %s first."), *GetNameSafe(GetOwner()), HoistHand == 0 ? TEXT("left") : TEXT("right"));
	}
	// A hand in use, its button held or holding something, stays off the ground to fight or hold with; only one may.
	{
		const AAedirCreature* Self = Cast<AAedirCreature>(CharacterOwner);
		const UAedirFistArms* Fists = CharacterOwner->FindComponentByClass<UAedirFistArms>();
		const auto Pressed = [&](int32 Side) { return Fists && Fists->IsButtonHeld(Side == 0 ? EAedirHand::Left : EAedirHand::Right); };
		const auto HeldIn = [&](int32 Side) { return Self && Self->Interaction ? Self->Interaction->GetHeldItem(Side == 0 ? EAedirHand::Left : EAedirHand::Right) : nullptr; };
		const int32 Was = HoistFreeHand;
		HoistFreeHand = Pressed(1) ? 1 : Pressed(0) ? 0 : (HoistFreeHand >= 0 && HeldIn(HoistFreeHand)) ? HoistFreeHand : HeldIn(1) ? 1 : HeldIn(0) ? 0 : -1;
		// Both hands on one thing: neither is free of it, both go down with it.
		if (HoistFreeHand >= 0 && !Pressed(HoistFreeHand) && HeldIn(0) && HeldIn(0) == HeldIn(1))
		{
			HoistFreeHand = -1;
		}
		if (CVarAedirGetUpLog.GetValueOnGameThread() >= 2 && GFrameCounter % 8 == 0)
		{
			const UAedirGaitComponent* PressGait = CharacterOwner->FindComponentByClass<UAedirGaitComponent>();
			UE_LOG(LogAedir, Log, TEXT("[PressUp] %s step %.2f after %.2f s, keeps hand %d on the wound: %s"), *GetNameSafe(GetOwner()), HoistProgress, HoistSeconds, HoistPressHand, PressGait ? *PressGait->DescribePress() : TEXT("-"));
		}
		// Nothing in the hands: the one on a wound stays there.
		if (HoistPressHand >= 0)
		{
			const UAedirGaitComponent* Gait = CharacterOwner->FindComponentByClass<UAedirGaitComponent>();
			HoistPressLostFor = Gait && Gait->IsPressingWound(HoistPressHand) ? 0.f : HoistPressLostFor + DeltaTime;
			if (HoistFreeHand >= 0 || bHoistBothHandsDown || HoistPressLostFor > HoistPressLostSeconds)
			{
				HoistPressHand = -1;
			}
			else
			{
				HoistFreeHand = HoistPressHand;
			}
		}
		// One hand kept up and the body getting no further up on the other: getting up wins, and that hand comes down too.
		// The furthest it has got, and how long since it got further.
		if (HoistProgress > HoistOneHandBest + 0.05f)
		{
			HoistOneHandBest = HoistProgress;
			HoistOneHandStallFor = 0.f;
		}
		HoistOneHandStallFor = HoistFreeHand >= 0 && HoistFreeHand <= 1 ? HoistOneHandStallFor + DeltaTime : 0.f;
		bHoistBothHandsDown |= HoistFreeHand >= 0 && HoistFreeHand <= 1 && HoistOneHandStallFor >= HoistOneHandStallSeconds;
		if (bHoistBothHandsDown && HoistFreeHand >= 0 && HoistFreeHand <= 1)
		{
			HoistFreeHand = -1;
		}
		// Giving up, both are held up as soon as the step lets go of them, and one of them, the one not first on the ground,
		// before that.
		if (Self && Self->Gesture && Self->Gesture->IsSurrendering())
		{
			if (Stage.Hands <= HoistSurrenderHandsBelow)
			{
				HoistFreeHand = AedirBothHands;
			}
			else if (bHoistSurrenderOneHand && HoistHand >= 0 && HoistHand <= 1)
			{
				HoistFreeHand = 1 - HoistHand;
			}
		}
		UE_CLOG(Was != HoistFreeHand, LogAedir, Log, TEXT("[GetUp] %s getting up keeps %s off the ground."), *GetNameSafe(GetOwner()), HoistFreeHand == AedirBothHands ? TEXT("both hands") : HoistFreeHand == 0 ? TEXT("its left hand") : HoistFreeHand == 1 ? TEXT("its right hand") : TEXT("neither hand"));
		if (HoistHand >= 0 && HoistHand == HoistFreeHand)
		{
			HoistHand = 1 - HoistFreeHand;
		}
	}
	// Held up, the arms bear on the shoulders: their weight is carried through the trunk to the hips, not left to fold it over.
	if (HoistFreeHand == AedirBothHands)
	{
		float Borne = 0.f;
		for (const TCHAR* Part : { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand") })
		{
			for (const TCHAR* Suffix : { TEXT("_l"), TEXT("_r") })
			{
				FBodyInstance* Piece = BodyMesh->GetBodyInstance(FName(FString(Part) + Suffix));
				if (Piece && Piece->IsInstanceSimulatingPhysics())
				{
					const float Lifted = Gravity * Piece->GetBodyMass() * HoistSurrenderArmBearShare;
					Piece->AddForce(FVector(0.f, 0.f, Lifted), true, false);
					Borne += Lifted;
				}
			}
		}
		Pelvis->AddForce(FVector(0.f, 0.f, -Borne), true, false);
	}
	float HandOff = 0.f;
	float PalmDown = 0.f;
	const float OneHandShare = HoistFreeHand >= 0 && HoistFreeHand != AedirBothHands ? 2.f : 1.f;
	for (int32 Side = 0; HoistHand >= 0 && Side < 2; ++Side)
	{
		if (Side == HoistFreeHand || HoistFreeHand == AedirBothHands)
		{
			continue;
		}
		// Eased in and out, so a hand that lay on a wound leaves it gently and comes down onto the ground the same way.
		const float Share = FMath::SmoothStep(0.f, 1.f, GetHoistHandReach(Side)) * Stage.Hands * HoistDrive;
		const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
		FBodyInstance* HandBody = BodyMesh->GetBodyInstance(FName(FString(TEXT("hand")) + Suffix));
		if (Share <= 0.f || !HandBody || !HandBody->IsInstanceSimulatingPhysics())
		{
			continue;
		}
		FVector Spot;
		if (bFront)
		{
			// Beside the shoulder, out from the chest and a little towards the head: not under the body lying on it.
			const FVector RawShoulder = BodyMesh->GetBoneLocation(FName(FString(TEXT("upperarm")) + Suffix));
			const FVector Outward = (RawShoulder - BodyMesh->GetBoneLocation(TEXT("spine_05"))).GetSafeNormal2D();
			Spot = RawShoulder + (Outward * HoistHandOutCm + Headward * HoistHandAheadCm) * Scale;
		}
		else
		{
			// Beside the hip, out to its side and a little towards the head, to push the trunk up from.
			const FVector RawHip = BodyMesh->GetBoneLocation(FName(FString(TEXT("thigh")) + Suffix));
			const float Outward = FVector::DotProduct(RawHip - Hips, Right) >= 0.0 ? 1.f : -1.f;
			Spot = RawHip + (Right * (Outward * HoistBackHandOutCm) + Headward * HoistBackHandAheadCm) * Scale;
		}
		FVector Under;
		if (!TraceStandingGround(Spot + FVector(0.f, 0.f, 10.f), Spot - FVector(0.f, 0.f, 200.f), Under, false))
		{
			Under = FVector(Spot.X, Spot.Y, Ground.Z);
		}
		Spot = Under + FVector(0.f, 0.f, HoistHandAboveGroundCm * Scale);
		const FVector HandAt = HandBody->GetUnrealWorldTransform().GetLocation();
		HandOff = FMath::Max(HandOff, static_cast<float>(FVector::Dist(Spot, HandAt)));
		// The hand is carried to its spot in an arc, not straight at it: the further it still has to go, the higher off the
		// ground and the further out from the trunk it is led, so on the way it passes over what lies there and round its own
		// body instead of through them, and comes down onto the spot from above.
		FVector Aim = Spot;
		const float ToGo = static_cast<float>(FVector::Dist2D(HandAt, Spot));
		if (ToGo > HoistHandArcFromCm * Scale)
		{
			const float Far = FMath::Clamp((ToGo - HoistHandArcFromCm * Scale) / FMath::Max(HoistHandArcFullCm * Scale, 1.f), 0.f, 1.f);
			const FVector TrunkFrom = Hips;
			const FVector TrunkTo = Chest ? Chest->GetUnrealWorldTransform().GetLocation() : Hips + Headward * (ChestAboveHips * Scale);
			const FVector OnTrunk = FMath::ClosestPointOnSegment(HandAt, TrunkFrom, TrunkTo);
			FVector Out = FVector(HandAt.X - OnTrunk.X, HandAt.Y - OnTrunk.Y, 0.f).GetSafeNormal();
			if (Out.IsNearlyZero())
			{
				Out = FVector(Spot.X - OnTrunk.X, Spot.Y - OnTrunk.Y, 0.f).GetSafeNormal();
			}
			Aim = Spot + FVector(0.f, 0.f, FMath::Min(ToGo * HoistHandArcLiftShare, HoistHandArcMaxCm * Scale) * Far) + Out * (HoistHandArcOutCm * Scale * Far);
		}
		const float Hk = HoistHandSpringPerSecondSq;
		const FVector HandAccel = ((Aim - HandAt) * Hk - HandBody->GetUnrealWorldVelocity() * (2.f * FMath::Sqrt(Hk))) * (Share * AedirStableSpring(FMath::Sqrt(Hk), DeltaTime)) + FVector(0.f, 0.f, Gravity * 0.5f * Share);
		// The hand carries the arm after it: the force is for the whole arm's weight.
		float ArmMass = 0.f;
		for (const TCHAR* Part : { TEXT("hand"), TEXT("lowerarm"), TEXT("upperarm") })
		{
			if (const FBodyInstance* Piece = BodyMesh->GetBodyInstance(FName(FString(Part) + Suffix)))
			{
				ArmMass += Piece->GetBodyMass();
			}
		}
		HandBody->AddForce(HandAccel.GetClampedToMaxSize(HoistHandMaxAccel) * FMath::Max(ArmMass, HandBody->GetBodyMass()), true, false);
		// The palm is turned flat to the ground, and the forearm with it, as it turns to lay a hand flat.
		const FVector Palm = HandBody->GetUnrealWorldTransform().GetRotation().RotateVector(HoistPalmLocal[Side]);
		const FVector PalmAxis = FVector::CrossProduct(Palm, -Up);
		const float PalmAngle = FMath::Atan2(static_cast<float>(PalmAxis.Size()), static_cast<float>(FVector::DotProduct(Palm, -Up)));
		// Stiff as it is, the turn is worked out as the step will take it, or each frame would overshoot the last and the hand
		// shake on the ground.
		const float Wp = UE_TWO_PI * HoistPalmHz;
		const float PalmStable = AedirStableSpring(Wp, DeltaTime);
		HandBody->AddTorqueInRadians((PalmAxis.GetSafeNormal() * (PalmAngle * Wp * Wp) - HandBody->GetUnrealWorldAngularVelocityInRadians() * (2.f * Wp)) * (Share * PalmStable), true, true);
		if (FBodyInstance* Forearm = BodyMesh->GetBodyInstance(FName(FString(TEXT("lowerarm")) + Suffix)); Forearm && Forearm->IsInstanceSimulatingPhysics())
		{
			Forearm->AddTorqueInRadians((PalmAxis.GetSafeNormal() * (PalmAngle * Wp * Wp) - Forearm->GetUnrealWorldAngularVelocityInRadians() * (2.f * Wp)) * (Share * 0.5f * PalmStable), true, true);
		}
		PalmDown += static_cast<float>(-Palm.Z) * 0.5f;
		// Leaning on the hands the chest comes up off the ground a little, before the hips are hauled up.
		if (Chest && Chest->IsInstanceSimulatingPhysics())
		{
			Chest->AddForce(FVector(0.f, 0.f, Gravity * HoistHandPushShare * 0.5f * OneHandShare * UpperMass * Share * (1.f - Lift)), true, false);
		}
	}
	HoistPalmDownLogged = PalmDown;

	// Face down the knees, on the back the feet, are held to the ground at their spot towards the feet: the knees under the
	// hips as they come up onto them, the feet drawn in to the hips.
	// A leg put forward has its foot held instead, flat on the ground ahead of where the step has the hips.
	float LegOff = 0.f;
	for (int32 Side = 0; Side < 2 && Stage.Legs > 0.f; ++Side)
	{
		const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
		const float Forward = Side == HoistLeadSide ? Stage.Lead : 0.f;
		float LegMass = 0.f;
		for (const TCHAR* Part : { TEXT("thigh"), TEXT("calf"), TEXT("foot") })
		{
			if (const FBodyInstance* Piece = BodyMesh->GetBodyInstance(FName(FString(Part) + Suffix)))
			{
				LegMass += Piece->GetBodyMass();
			}
		}
		const float Outward = FVector::DotProduct(BodyMesh->GetBoneLocation(FName(FString(TEXT("thigh")) + Suffix)) - Hips, Right) >= 0.0 ? 1.f : -1.f;
		const float Lk = GetUpLegSpringPerSecondSq * Strength;
		const auto Hold = [&](const TCHAR* Part, const FVector& Spot, float Share)
		{
			FBodyInstance* LegBody = BodyMesh->GetBodyInstance(FName(FString(Part) + Suffix));
			if (Share <= 0.f || !LegBody || !LegBody->IsInstanceSimulatingPhysics())
			{
				return;
			}
			const FVector LegAt = LegBody->GetUnrealWorldTransform().GetLocation();
			LegOff = FMath::Max(LegOff, static_cast<float>(FVector::Dist(Spot, LegAt)));
			const FVector LegAccel = ((Spot - LegAt) * Lk - LegBody->GetUnrealWorldVelocity() * (2.f * FMath::Sqrt(Lk))) * (Share * HoistDrive);
			LegBody->AddForce(LegAccel.GetClampedToMaxSize(HoistHandMaxAccel) * FMath::Max(LegMass, LegBody->GetBodyMass()), true, false);
		};
		const FVector Flat = FVector(HoistAnchor.X, HoistAnchor.Y, Ground.Z) - Headward * ((bFront ? GetUpKneeBackCm : GetUpFeetBackCm) * Size) + Right * (Outward * GetUpLegOutCm * Size);
		const float Kept = 1.f - FindFeet;
		Hold(bFront ? TEXT("calf") : TEXT("foot"), Flat + FVector(0.f, 0.f, (bFront ? 6.f : 5.f) * Size), Stage.Legs * (1.f - Forward) * Kept);
		const FVector Ahead = FVector(HipsWanted.X, HipsWanted.Y, Ground.Z) + Headward * (Stage.LeadFootAheadCm * Size) + Right * (Outward * GetUpLegOutCm * Size);
		// The foot coming forward is carried over the ground, not dragged along it, and set down flat where it goes.
		const FVector FootNow = BodyMesh->GetBoneLocation(FName(FString(TEXT("foot")) + Suffix));
		const float StillToGo = static_cast<float>(FVector::Dist2D(FootNow, Ahead));
		const float StepLift = Forward > 0.f && StillToGo > HoistLeadArrivedCm * Size ? FMath::Min(StillToGo * HoistStepLiftShare, HoistStepLiftMaxCm * Size) : 0.f;
		Hold(TEXT("foot"), Ahead + FVector(0.f, 0.f, 5.f * Size + StepLift), Stage.Legs * Forward * Kept);
		// A foot is not brought out from under the seat along the ground: the knee comes up and forward first, to over where
		// the foot goes (the shin upright over it), and the foot swings through under it.
		if (Forward > 0.f)
		{
			const float Shin = static_cast<float>(FVector::Dist(BodyMesh->GetBoneLocation(FName(FString(TEXT("calf")) + Suffix)), FootNow));
			Hold(TEXT("calf"), Ahead + FVector(0.f, 0.f, Shin + HoistAnkleCm), Stage.Legs * Forward * Kept * HoistLeadKneeShare);
		}
	}
	const bool bFeetFound = UpdateHoistFeet(FindFeet, Hips, Right, Ground.Z, Size, Strength, DeltaTime);

	// And the hips are turned to face the way the body will stand: face down where the head lay, on the back the feet's way.
	const FVector Facing = FVector::CrossProduct(BodyMesh->GetBoneLocation(TEXT("thigh_r")) - BodyMesh->GetBoneLocation(TEXT("thigh_l")), Up).GetSafeNormal2D();
	if (!bRollHeld && !Facing.IsNearlyZero())
	{
		const float Off = FMath::Atan2(static_cast<float>(FVector::CrossProduct(Facing, StandFacing).Z), static_cast<float>(FVector::DotProduct(Facing, StandFacing)));
		const float Wt = UE_TWO_PI * HoistTurnHz;
		const float YawSpin = static_cast<float>(Pelvis->GetUnrealWorldAngularVelocityInRadians().Z);
		Pelvis->AddTorqueInRadians(Up * ((Off * Wt * Wt - YawSpin * 2.f * Wt) * Pull * StableShare(Wt, DeltaTime)), true, true);
	}

	static const IConsoleVariable* HitLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (HitLog && HitLog->GetInt() != 0 && GFrameCounter % 15 == 0)
	{
		const auto KneeBent = [&](const TCHAR* Suffix)
		{
			const FVector Thigh = BodyMesh->GetBoneLocation(FName(FString(TEXT("calf")) + Suffix)) - BodyMesh->GetBoneLocation(FName(FString(TEXT("thigh")) + Suffix));
			const FVector Shin = BodyMesh->GetBoneLocation(FName(FString(TEXT("foot")) + Suffix)) - BodyMesh->GetBoneLocation(FName(FString(TEXT("calf")) + Suffix));
			return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Thigh.GetSafeNormal(), Shin.GetSafeNormal())), -1.f, 1.f)));
		};
		const FConstraintInstance* LeftKnee = BodyMesh->FindConstraintInstance(TEXT("calf_l"));
		UE_LOG(LogAedir, Log, TEXT("[Hoist] %s knees bent %.0f and %.0f deg (the step %.0f), the left knee's twist range %.0f, its twist now %.0f"), *GetNameSafe(GetOwner()), KneeBent(TEXT("_l")), KneeBent(TEXT("_r")), Stage.KneeBend,
			LeftKnee ? LeftKnee->GetAngularTwistLimit() : -1.f, LeftKnee ? FMath::RadiansToDegrees(LeftKnee->GetCurrentTwist()) : 0.f);
		UE_LOG(LogAedir, Log, TEXT("[Hoist] %s %.2f s held: step %.2f, hips %.0f cm up (wanted %.0f), %.0f cm off the step, rising %.0f cm/s, pull %.2f (lift %.2f, keys %d), chest up %.2f, belly up %.2f, trunk %.0f deg, hands %.2f (the furthest %.0f cm off), palms down %.2f, %s %.2f (the furthest %.0f cm off); the feet %.0f and %.0f cm ahead of the hips, %.0f and %.0f aside, the %s leading"),
			*GetNameSafe(GetOwner()), HoistHeldSeconds, HoistProgress, Height, WantedHeight, HoistTrailLogged, HipsSpeed.Z, Pull, GetUpLift, bHeld ? 1 : 0, ChestUp, ReadBellyWay().Z, Stage.TrunkDegrees,
			Stage.Hands, HandOff, HoistPalmDownLogged, bFront ? TEXT("knees") : TEXT("feet"), Stage.Legs, LegOff,
			FVector::DotProduct(BodyMesh->GetBoneLocation(FootLeftBone) - Hips, StandFacing), FVector::DotProduct(BodyMesh->GetBoneLocation(FootRightBone) - Hips, StandFacing),
			FVector::DotProduct(BodyMesh->GetBoneLocation(FootLeftBone) - Hips, Right), FVector::DotProduct(BodyMesh->GetBoneLocation(FootRightBone) - Hips, Right), HoistLeadSide == 0 ? TEXT("left") : TEXT("right"));
	}

	// How far the hips, and the whole weight, still are from over the feet, every frame of getting up.
	// How fast each hand moves (cm/s) and how much of its hold on a wound it still keeps.
	if (CVarAedirGetUpLog.GetValueOnGameThread() != 0 && BodyMesh)
	{
		const FBodyInstance* Hands[2] = { BodyMesh->GetBodyInstance(TEXT("hand_l")), BodyMesh->GetBodyInstance(TEXT("hand_r")) };
		UE_LOG(LogAedir, Log, TEXT("[GetUpHands] %s %.2f s from deciding, %.2f s moving: hands %.0f and %.0f cm/s, keeping %.2f and %.2f of their hold"), *GetNameSafe(GetOwner()), HoistSeconds, HoistHeldSeconds,
			Hands[0] ? Hands[0]->GetUnrealWorldVelocity().Size() : -1.0, Hands[1] ? Hands[1]->GetUnrealWorldVelocity().Size() : -1.0, GetHoistHandStay(0), GetHoistHandStay(1));
	}
	if (CVarAedirGetUpLog.GetValueOnGameThread() != 0)
	{
		const FVector ChestNow = Chest ? Chest->GetUnrealWorldTransform().GetLocation() : Hips;
		UE_LOG(LogAedir, Log, TEXT("[GetUpLog] %s t %.3f step %.2f of %.0f held %d: hips %.1f cm up (wanted %.1f), %.1f cm from over the feet, chest %.1f cm from over them, chest up %.2f, trunk %.0f deg (step %.0f), pull %.2f lift %.2f, %.1f cm off the step, stall %.2f s, the weight %.1f cm off the feet (rise held back %.2f), belly up %.2f, %.0f deg off where it goes, turning %.0f deg/s"),
			*GetNameSafe(GetOwner()), World ? World->GetTimeSeconds() : 0.0, HoistProgress, Last, bHeld ? 1 : 0, Height, WantedHeight, FVector::Dist2D(Hips, FeetMiddle), FVector::Dist2D(ChestNow, FeetMiddle), ChestUp,
			FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>((ChestNow - Hips).GetSafeNormal().Z), -1.f, 1.f))), Stage.TrunkDegrees, Pull, GetUpLift, HoistTrailLogged, HoistStallFor, WeightOffFeet, RiseLeft,
			ReadBellyWay().Z, HoistRollOff, FMath::RadiansToDegrees(Pelvis->GetUnrealWorldAngularVelocityInRadians().Z));
	}
	// Into the last step, up far enough, upright and steady for a moment: on its feet, standing and stepping take it over.
	// With both feet on the ground under it that is sooner.
	const bool bLastStep = HoistProgress >= Last - (bFeetFound ? FMath::Max(HoistDoneFromSteps, 0.5f) : 0.5f);
	HoistLastStepFor = bLastStep ? HoistLastStepFor + DeltaTime : 0.f;
	// Giving up it stands only to sink again: it need not have come all the way upright.
	const bool bGivingUp = HoistFreeHand == AedirBothHands;
	const bool bEasy = bGivingUp || HoistLastStepFor >= HoistDoneEasySeconds;
	// High enough on its legs but its trunk still swaying over them, it stands on it all the same before long: the muscles
	// of standing bring the trunk up, where the pull at the hips alone keeps it swaying.
	const float Late = FMath::Clamp((HoistLastStepFor - HoistDoneEasySeconds) / FMath::Max(HoistDoneLateSeconds - HoistDoneEasySeconds, 0.05f), 0.f, 1.f);
	const float UprightAsked = FMath::Min3(bEasy ? FMath::Lerp(HoistDoneEasyUpright, HoistDoneLateUpright, Late) : HoistDoneUpright, bGivingUp ? HoistSurrenderUpright : 1.f, bFeetFound ? HoistDoneFeetUpright : 1.f);
	const float SpeedAsked = HoistDoneSpeedCm * FMath::Lerp(1.f, 1.6f, Late);
	const float HeightAsked = Stand * FMath::Min(bEasy ? HoistDoneEasyHeightShare : HoistDoneHeightShare, bFeetFound ? HoistDoneFeetHeightShare : 1.f);
	const bool bUp = bLastStep && Height >= HeightAsked && ChestUp >= UprightAsked && HipsSpeed.Size() < SpeedAsked;
	if (!bUp && HoistLastStepFor >= HoistGiveUpSeconds)
	{
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s cannot come up the last of the way (hips %.0f of %.0f cm, chest up %.2f): it lies down to try again."), *GetNameSafe(GetOwner()), Height, Stand, ChestUp);
		GetUpLift = 0.f;
		StopHoist(TEXT("could not stand"));
		return;
	}
	HoistDoneFor = bUp ? HoistDoneFor + DeltaTime : 0.f;
	if (HoistDoneFor >= (bFeetFound ? FMath::Min(HoistDoneFeetHoldSeconds, HoistDoneHoldSeconds) : HoistDoneHoldSeconds))
	{
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s is hauled up onto its feet in %.2f s, the hips %.0f cm up, the chest up %.2f, lift %.2f, step %.2f of %.0f, its feet %s."), *GetNameSafe(GetOwner()), HoistSeconds, Height, ChestUp, GetUpLift, HoistProgress, Last, bFeetFound ? TEXT("found") : TEXT("not found"));
		UE_LOG(LogAedir, Log, TEXT("[DownWatch] %s is up at try %d of this fall, %.1f s after it could get up: turned %.0f deg in all, at most %.0f deg/s, the head at most %.0f cm/s."),
			*GetNameSafe(GetOwner()), HoistFails + 1, (World ? World->GetTimeSeconds() : 0.0) - HoistAbleSince, HoistYawTurned, HoistYawMost, HoistHeadMost);
		bHoisting = false;
		bHoistFinished = true;
		return;
	}
	// Let go and come to rest back on the ground, it lies there again.
	HoistRestFor = !bHeld && HoistDrive <= 0.f && HipsSpeed.Size() < HoistDoneSpeedCm ? HoistRestFor + DeltaTime : 0.f;
	if (HoistRestFor >= 0.4f)
	{
		StopHoist(TEXT("let go"));
	}
}

bool UAedirBalanceComponent::UpdateHoistFeet(float Share, const FVector& Hips, const FVector& Right, double GroundZ, float Size, float Strength, float DeltaTime)
{
	if (Share <= 0.f || !BodyMesh)
	{
		bHoistFeetSet = false;
		bHoistStandKnown = false;
		return false;
	}
	const FVector Facing = HoistStyle == EAedirGetUpStyle::FromFront ? HoistHeadward : -HoistHeadward;
	const auto GroundAt = [&](const FVector& At)
	{
		FVector Under;
		return FVector(At.X, At.Y, TraceStandingGround(FVector(At.X, At.Y, Hips.Z + 10.0), FVector(At.X, At.Y, GroundZ - 80.0), Under, false) ? Under.Z : GroundZ);
	};
	FVector Home[2];
	FVector Ankle[2];
	float Outward[2] = { -1.f, 1.f };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
		Outward[Side] = FVector::DotProduct(BodyMesh->GetBoneLocation(FName(FString(TEXT("thigh")) + Suffix)) - Hips, Right) >= 0.0 ? 1.f : -1.f;
		Home[Side] = GroundAt(Hips + Right * (Outward[Side] * GetUpLegOutCm * Size) + Facing * (HoistFootAheadCm * Size));
		Ankle[Side] = BodyMesh->GetBoneLocation(Side == 0 ? FootLeftBone : FootRightBone);
		if (!bHoistFeetSet)
		{
			// Each foot stands where it is.
			HoistFootSpot[Side] = GroundAt(Ankle[Side]);
			bHoistFootStepping[Side] = false;
		}
	}
	// Up off a foot put forward, that foot stays where it was set down and bears the body; the other is brought in beside it,
	// and the hips come over the two. Without one put forward, the feet are brought in under the hips.
	const bool bLunged = HoistStyle == EAedirGetUpStyle::FromFront && HoistLeadSide >= 0 && HoistLeadSide <= 1
		&& FVector::DotProduct(HoistFootSpot[HoistLeadSide] - Hips, Facing) > HoistLeadPlantedAheadCm * Size;
	if (bLunged)
	{
		const int32 Lead = HoistLeadSide;
		const int32 Rear = 1 - Lead;
		if (!bHoistFootStepping[Lead])
		{
			Home[Lead] = HoistFootSpot[Lead];
		}
		Home[Rear] = GroundAt(HoistFootSpot[Lead] + Right * ((Outward[Rear] - Outward[Lead]) * GetUpLegOutCm * Size));
	}
	// Where it stands: between the feet as they will be.
	HoistStandAt = bLunged ? (Home[0] + Home[1]) * 0.5 : (HoistFootSpot[0] + HoistFootSpot[1]) * 0.5;
	bHoistStandKnown = true;
	bHoistFeetSet = true;
	// The one further from under its hip is stepped in first, the other bearing the body meanwhile.
	if (!bHoistFootStepping[0] && !bHoistFootStepping[1])
	{
		const double Off[2] = { FVector::Dist2D(HoistFootSpot[0], Home[0]), FVector::Dist2D(HoistFootSpot[1], Home[1]) };
		const int32 Side = Off[0] > Off[1] ? 0 : 1;
		if (Off[Side] > HoistFootTriggerCm * Size)
		{
			bHoistFootStepping[Side] = true;
			HoistFootElapsed[Side] = 0.f;
			HoistFootFrom[Side] = FVector(Ankle[Side].X, Ankle[Side].Y, FMath::Max(Ankle[Side].Z - HoistAnkleCm, HoistFootSpot[Side].Z));
			UE_LOG(LogAedir, Verbose, TEXT("[GetUp] %s steps its %s foot %.0f cm in under it."), *GetNameSafe(GetOwner()), Side == 0 ? TEXT("left") : TEXT("right"), Off[Side]);
		}
	}
	bool bFound = Share >= 1.f;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
		FBodyInstance* Foot = BodyMesh->GetBodyInstance(Side == 0 ? FootLeftBone : FootRightBone);
		if (!Foot || !Foot->IsInstanceSimulatingPhysics())
		{
			continue;
		}
		const FVector At = Foot->GetUnrealWorldTransform().GetLocation();
		// Hanging from the shin or up on its toes, the ankle is over the ground by as much more as the toes are under it.
		const float ToesBelow = static_cast<float>(At.Z - BodyMesh->GetBoneLocation(Side == 0 ? BallLeftBone : BallRightBone).Z) + HoistBallCm;
		FVector Spot = HoistFootSpot[Side];
		FVector SpotSpeed = FVector::ZeroVector;
		if (bHoistFootStepping[Side])
		{
			HoistFootElapsed[Side] += DeltaTime;
			const float T = FMath::Clamp(HoistFootElapsed[Side] / FMath::Max(HoistFootStepSeconds, 0.05f), 0.f, 1.f);
			Spot = FMath::Lerp(HoistFootFrom[Side], Home[Side], FMath::SmoothStep(0.f, 1.f, T)) + FVector(0.f, 0.f, FMath::Sin(UE_PI * T) * HoistFootStepCm * Size);
			if (T < 1.f)
			{
				SpotSpeed = ((Home[Side] - HoistFootFrom[Side]) * (6.f * T * (1.f - T)) + FVector(0.f, 0.f, UE_PI * FMath::Cos(UE_PI * T) * HoistFootStepCm * Size)) / FMath::Max(HoistFootStepSeconds, 0.05f);
			}
			HoistFootSpot[Side] = Home[Side];
			// Left behind on the way it is given as long again to get there.
			bHoistFootStepping[Side] = T < 1.f || (FVector::Dist2D(At, Home[Side]) > HoistFeetFoundCm * Size && HoistFootElapsed[Side] < HoistFootStepSeconds * 2.f);
		}
		const FVector Wanted = Spot + FVector(0.f, 0.f, FMath::Max(HoistAnkleCm, ToesBelow));
		bFound &= !bHoistFootStepping[Side] && FVector::Dist(Wanted, At) < HoistFeetFoundCm * Size;
		float LegMass = 0.f;
		for (const TCHAR* Part : { TEXT("thigh"), TEXT("calf"), TEXT("foot") })
		{
			if (const FBodyInstance* Piece = BodyMesh->GetBodyInstance(FName(FString(Part) + Suffix)))
			{
				LegMass += Piece->GetBodyMass();
			}
		}
		// Held hard where it stands along the ground, so the legs straightening do not push it out behind the body; up and down
		// only softly, or pressed into the ground through a straight leg it throws the hips up.
		const float K = HoistFootSpringPerSecondSq * Strength;
		const float Kv = HoistFootLiftSpringPerSecondSq * Strength;
		const float Pull = Share * HoistDrive;
		const FVector Off = Wanted - At;
		const FVector Slip = SpotSpeed - Foot->GetUnrealWorldVelocity();
		FVector Accel = FVector(Off.X * K + Slip.X * 2.f * FMath::Sqrt(K), Off.Y * K + Slip.Y * 2.f * FMath::Sqrt(K), 0.f) * (Pull * AedirStableSpring(FMath::Sqrt(K), DeltaTime))
			+ FVector(0.f, 0.f, Off.Z * Kv + Slip.Z * 2.f * FMath::Sqrt(Kv)) * (Pull * AedirStableSpring(FMath::Sqrt(Kv), DeltaTime));
		// A foot standing on its toes is not pushed down any further: through the straight leg that pulled the hips down.
		const float ToesOff = static_cast<float>(BodyMesh->GetBoneLocation(Side == 0 ? BallLeftBone : BallRightBone).Z - HoistBallCm - HoistFootSpot[Side].Z);
		if (!bHoistFootStepping[Side] && ToesOff < HoistToesDownCm * Size)
		{
			Accel.Z = FMath::Max(Accel.Z, 0.0);
		}
		Foot->AddForce(Accel.GetClampedToMaxSize(HoistHandMaxAccel) * FMath::Max(LegMass, Foot->GetBodyMass()), true, false);
		// Flat on the ground, the toes the way the body faces.
		const FQuat Flat = FRotator(0.f, static_cast<float>(Facing.Rotation().Yaw) - 90.f, 0.f).Quaternion() * HoistFootRest[Side];
		FQuat Turn = Flat * Foot->GetUnrealWorldTransform().GetRotation().Inverse();
		Turn.EnforceShortestArcWith(FQuat::Identity);
		const float W = UE_TWO_PI * HoistFootHz;
		const FVector Spin = Turn.ToRotationVector() * (W * W) - Foot->GetUnrealWorldAngularVelocityInRadians() * (2.f * W);
		Foot->AddTorqueInRadians(Spin * (Pull * AedirStableSpring(W, DeltaTime)), true, true);
		static const IConsoleVariable* HitLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
		UE_CLOG(HitLog && HitLog->GetInt() != 0 && GFrameCounter % 15 == 0, LogAedir, Log, TEXT("[HoistFoot] %s's %s foot: %s, %.0f cm from where it should be (%.0f up), %.0f cm from under its hip, turned %.0f deg (toes %.0f cm under the ankle, pointing %.2f up, %.2f the way it faces), hips %.0f cm up"), *GetNameSafe(GetOwner()), Side == 0 ? TEXT("left") : TEXT("right"),
			bHoistFootStepping[Side] ? TEXT("stepping") : TEXT("standing"), FVector::Dist(Wanted, At), Wanted.Z - At.Z, FVector::Dist2D(At, Home[Side]), FMath::RadiansToDegrees(Turn.GetAngle()), ToesBelow,
			(BodyMesh->GetBoneLocation(Side == 0 ? BallLeftBone : BallRightBone) - At).GetSafeNormal().Z, FVector::DotProduct((BodyMesh->GetBoneLocation(Side == 0 ? BallLeftBone : BallRightBone) - At).GetSafeNormal(), Facing), Hips.Z - GroundZ);
	}
	return bFound;
}

void UAedirBalanceComponent::UpdateGetUp(float DeltaTime)
{
	if (GetUpLeft <= 0.f)
	{
		return;
	}
	// The body lifts itself as long as the keys are held (a body nobody plays, always), at the pace of what lift it still has
	// after the blows it took; let go, or with no lift left, it sinks back, and back on the ground it lies down again.
	static const IConsoleVariable* AutoGetUp = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.AutoGetUp"));
	const bool bChooses = bPlayerChoosesGetUp && CharacterOwner && CharacterOwner->IsPlayerControlled() && !(AutoGetUp && AutoGetUp->GetInt() != 0);
	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const bool bHeld = !bChooses || Now - GetUpRequestTime <= AedirGetUpRequestHoldSeconds;
	// A long frame is neither a let-go nor a rise: the keys could not be read in it.
	if (DeltaTime > AedirBodyHitchSeconds)
	{
		return;
	}
	GetUpLift = FMath::Min(GetUpLift + GetUpLiftRecoverPerSecond * DeltaTime, 1.f);
	float Pace = bHeld ? FMath::Lerp(-GetUpSinkPace, 1.f, GetUpLift) : -GetUpSinkPace;
	// The moves go on only as fast as the hips are really lifted: the muscles pull the physical hips after the pose, and
	// the further they trail below it, the slower the pose goes on, until it waits for them. Struck, or weak, the body
	// rises the slower for it; it is the hips that get up, the rest following them.
	const FBodyInstance* LiftedPelvis = BodyMesh ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr;
	if (BodyControl && LiftedPelvis && Pace > 0.f)
	{
		const float Trail = static_cast<float>(BodyControl->GetPoseLocation(PelvisBoneName).Z - LiftedPelvis->GetUnrealWorldTransform().GetLocation().Z);
		const float Wait = FMath::Clamp((Trail - GetUpHipTrailFreeCm) / FMath::Max(GetUpHipTrailStopCm - GetUpHipTrailFreeCm, 1.f), 0.f, 1.f);
		Pace *= 1.f - Wait;
		GetUpHipTrailMost = FMath::Max(GetUpHipTrailMost, Trail);
		GetUpHipTrailSum += Trail * DeltaTime;
		UE_CLOG(GFrameCounter % 12 == 0, LogAedir, Verbose, TEXT("[GetUp] %s at %.0f%%: the pose has the hips at %.1f, the body at %.1f, the bone at %.1f"), *GetNameSafe(GetOwner()), GetGetUpProgress() * 100.f,
			BodyControl->GetPoseLocation(PelvisBoneName).Z, LiftedPelvis->GetUnrealWorldTransform().GetLocation().Z, BodyMesh->GetBoneLocation(PelvisBoneName).Z);
		GetUpRiseSeconds += DeltaTime;
		GetUpWaitedSeconds += Wait * DeltaTime;
	}
	GetUpLeft = FMath::Clamp(GetUpLeft - DeltaTime * Pace, 0.f, GetUpTotal);
	if (IsAuthoritative() && Pace < 0.f && GetUpLeft >= GetUpTotal)
	{
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s sank back to the ground (%s)."), *GetNameSafe(GetOwner()), bHeld ? TEXT("no lift left") : TEXT("let go"));
		GetUpLeft = 0.f;
		EnterRagdoll(GetUpRetrySeconds);
		return;
	}
	// Towards the way of the keys: the hips go over that way, and the body turns round to face it as it rises.
	const FVector KeyWay = bChooses && bHeld ? GetUpKeyWay : FVector::ZeroVector;
	const FVector KeyLocal = CharacterOwner ? CharacterOwner->GetActorTransform().InverseTransformVectorNoScale(KeyWay) : FVector::ZeroVector;
	GetUpLean = FMath::Vector2DInterpTo(GetUpLean, FVector2D(KeyLocal.X, KeyLocal.Y) * FMath::Max(Pace, 0.f), DeltaTime, AedirGetUpLeanInterpSpeed);
	if (IsAuthoritative() && CharacterOwner && !KeyWay.IsNearlyZero() && Pace > 0.f)
	{
		const float Wanted = static_cast<float>(KeyWay.Rotation().Yaw);
		const float Yaw = static_cast<float>(CharacterOwner->GetActorRotation().Yaw);
		const float Turned = FMath::FixedTurn(Yaw, Wanted, GetUpTurnDegreesPerSecond * Pace * DeltaTime);
		CharacterOwner->SetActorRotation(FRotator(0.f, Turned, 0.f), ETeleportType::None);
	}
	if (GetUpLeft <= 0.f)
	{
		UE_LOG(LogAedir, Log, TEXT("[GetUp] %s is up, lift %.2f, facing %.0f; the hips trailed the pose by %.0f cm on average, at most %.0f, and it waited for them %.2f s of %.2f."), *GetNameSafe(GetOwner()), GetUpLift, CharacterOwner ? CharacterOwner->GetActorRotation().Yaw : 0.0, GetUpRiseSeconds > 0.f ? GetUpHipTrailSum / GetUpRiseSeconds : 0.f, GetUpHipTrailMost, GetUpWaitedSeconds, GetUpRiseSeconds);
	}
	// The moves are over, but the hips never made it up: the body did not get up.
	if (GetUpLeft <= 0.f && BodyControl && IsAuthoritative())
	{
		const FBodyInstance* Pelvis = BodyMesh ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr;
		const float Short = Pelvis ? static_cast<float>(BodyControl->GetPoseLocation(PelvisBoneName).Z - Pelvis->GetUnrealWorldTransform().GetLocation().Z) : 0.f;
		if (Short > PelvisDriftFreeCm * AedirGetUpDriftFreeScale)
		{
			UE_LOG(LogAedir, Log, TEXT("[Fall] %s did not make it up: hips %.0f cm short."), *GetNameSafe(GetOwner()), Short);
			EnterRagdoll(MinRagdollSeconds);
			return;
		}
	}
	if (GetUpLeft <= 0.f)
	{
		if (UCharacterMovementComponent* Movement = CharacterOwner ? CharacterOwner->GetCharacterMovement() : nullptr)
		{
			Movement->SetMovementMode(MOVE_Walking);
		}
		UpdateMotors(0.f, true);
	}
}

void UAedirBalanceComponent::ApplyBodyContacts(bool bRagdoll)
{
	if (!BodyMesh)
	{
		return;
	}

	// Standing, the legs are placed on the ground by the pose, and the floor under the feet would only push them out of it.
	// A skeletal mesh takes its responses from the component, so a body has to be told through its shapes.
	for (FBodyInstance* Body : BodyMesh->Bodies)
	{
		const UBodySetup* Setup = Body ? Body->GetBodySetup() : nullptr;
		if (!Setup)
		{
			continue;
		}

		const FString Bone = Setup->BoneName.ToString();
		const bool bLeg = Bone.Contains(TEXT("thigh")) || Bone.Contains(TEXT("calf")) || Bone.Contains(TEXT("foot")) || Bone.Contains(TEXT("ball"));
		// Nothing goes through a body, nor through what its hands hold (made part of the hand's body): the hands and forearms,
		// the fastest of it and carrying the weapons, are swept from where they were to where they go each step; every part
		// keeps its own way of moving in mind as it meets another.
		const bool bSwift = Bone.Contains(TEXT("hand")) || Bone.Contains(TEXT("lowerarm"));
		if (Body->bUseCCD != (bSwift && bBodiesSwept))
		{
			Body->SetUseCCD(bSwift && bBodiesSwept);
		}
		if (Body->GetUseMACD() != bBodiesSwept)
		{
			Body->SetUseMACD(bBodiesSwept);
		}
		for (int32 Shape = 0; Shape < Setup->AggGeom.GetElementCount(); ++Shape)
		{
			Body->SetShapeCollisionEnabled(Shape, bLeg && (!bRagdoll || LieSettleLeft > 0.f) ? ECollisionEnabled::QueryOnly : ECollisionEnabled::QueryAndPhysics);
		}
	}
}

void UAedirBalanceComponent::ReshapeBodyPhysics()
{
	BodyMesh->RecreatePhysicsState();
	BodyMesh->SetAllBodiesBelowSimulatePhysics(PelvisBoneName, true, true);
	BodyMesh->SetAllBodiesPhysicsBlendWeight(1.f);
	ApplyBodyContacts(false);
	LooseJointLimits.Reset();
	if (CVarAedirKneesFromAsset.GetValueOnGameThread() != 0)
	{
		WidenKnees();
	}
	FitJointsToSkeleton();
	ApplyJointLimits(false);
	ApplyLegPhysics(false);
	if (FBodyInstance* Pelvis = BodyMesh->GetBodyInstance(PelvisBoneName))
	{
		Pelvis->SetInstanceSimulatePhysics(false);
	}
	// Made again at the size it was just given on coming into the world: held in its pose a moment again first.
	if (SpawnAge < 3.f && !bIsRagdoll)
	{
		SpawnPosedLeft = SpawnPosedSeconds;
	}
	// Made again at any time (as when its strength changes), the new bodies lie as the mesh was made, not yet in the pose,
	// for their first frames: nothing read off them is a lean to go over by, nor an arm caught.
	if (!bIsRagdoll)
	{
		ToppleSpawnSettleLeft = AedirToppleSpawnSettleSeconds;
	}
	// New bodies, so the muscles are made on them again, or the hips are tied to the capsule again.
	if (UsesBodyControl())
	{
		if (!BodyControl)
		{
			BodyControl = NewObject<UAedirBodyControlComponent>(CharacterOwner, TEXT("AedirBodyMuscles"));
			BodyControl->RegisterComponent();
		}
		BodyControl->Setup(BodyMesh, BodyCapsule);
		BodyControl->SetLimp(bIsRagdoll);
	}
	else if (UsesPhysicalHips())
	{
		SetupHipJoint();
	}
	// New bodies, so the mask that keeps its own weapons off it again.
	if (AAedirCreature* Creature = Cast<AAedirCreature>(CharacterOwner))
	{
		Creature->ApplyBodyMask();
	}
	if (MotorComponent)
	{
		MotorComponent->SetSkeletalMeshComponent(BodyMesh);
		UpdateMotors(0.f, true);
	}
}

void UAedirBalanceComponent::ApplyLegPhysics(bool bRagdoll)
{
	// The legs stay physical. A body on its feet carries their weight through the pose, so they do not sag out of the steps, and only when it falls does gravity have them.
	if (BodyMesh)
	{
		for (const FName& Thigh : { FName(TEXT("thigh_l")), FName(TEXT("thigh_r")) })
		{
			BodyMesh->ForEachBodyBelow(Thigh, true, false, [bRagdoll](FBodyInstance* Body)
			{
				Body->SetEnableGravity(bRagdoll);
			});
		}
	}
}

void UAedirBalanceComponent::FitJointsToSkeleton()
{
	const USkeletalMesh* Asset = BodyMesh ? BodyMesh->GetSkeletalMeshAsset() : nullptr;
	if (!Asset)
	{
		return;
	}
	const FReferenceSkeleton& Skeleton = Asset->GetRefSkeleton();
	for (FConstraintInstance* Joint : BodyMesh->Constraints)
	{
		const int32 Child = Skeleton.FindBoneIndex(Joint->ConstraintBone1);
		const int32 Parent = Skeleton.FindBoneIndex(Joint->ConstraintBone2);
		if (Child == INDEX_NONE || Parent == INDEX_NONE)
		{
			continue;
		}
		// Only a joint up the bone's own chain; one tied across (a shin to the hips) is left as it was made.
		int32 Up = Skeleton.GetParentIndex(Child);
		while (Up != INDEX_NONE && Up != Parent)
		{
			Up = Skeleton.GetParentIndex(Up);
		}
		if (Up != Parent)
		{
			continue;
		}
		const FVector OnParent = Asset->GetComposedRefPoseMatrix(Parent).InverseTransformPosition(Asset->GetComposedRefPoseMatrix(Child).GetOrigin());
		// The joint in the simulation is laid at the body's size; the stored one stays unscaled.
		Joint->SetRefPosition(EConstraintFrame::Frame1, FVector::ZeroVector);
		Joint->SetRefPosition(EConstraintFrame::Frame2, OnParent * Joint->GetLastKnownScale());
		Joint->Pos2 = OnParent;
	}
}

void UAedirBalanceComponent::ApplyJointLimits(bool bRagdoll, bool bArmsOnly)
{
	if (!BodyMesh)
	{
		return;
	}

	// The joint limits of the physics asset are made for a limp body. The living pose goes past them, and its muscles would fight them.
	if (LooseJointLimits.IsEmpty())
	{
		for (const FConstraintInstance* Joint : BodyMesh->Constraints)
		{
			LooseJointLimits.Add(Joint->ProfileInstance);
		}
	}

	// Standing, the living pose gets more room than the limp one, but a joint still never turns the way it cannot: a
	// shoulder does not go over backwards, a neck does not turn the head round, whatever the muscles or a blow ask of it.
	const auto Living = [](bool bLimpJoint, EAngularConstraintMotion Motion, float Degrees, float& OutDegrees)
	{
		OutDegrees = Degrees;
		if (bLimpJoint || Motion == ACM_Free)
		{
			return Motion;
		}
		const float Asset = Motion == ACM_Locked ? 0.f : Degrees;
		OutDegrees = FMath::Min(Asset * AedirLivingJointScale + (Motion == ACM_Locked ? AedirLivingLockedExtraDegrees : AedirLivingJointExtraDegrees), AedirLivingJointMaxDegrees);
		return ACM_Limited;
	};
	for (int32 Index = 0; Index < BodyMesh->Constraints.Num() && Index < LooseJointLimits.Num(); ++Index)
	{
		FConstraintInstance* Joint = BodyMesh->Constraints[Index];
		const FConstraintProfileProperties& Loose = LooseJointLimits[Index];
		float Swing1 = 0.f;
		float Swing2 = 0.f;
		float Twist = 0.f;
		// The joints of a broken arm from where it broke out keep the limp limits standing too.
		const FString JointName = Joint->JointName.ToString();
		const int32 JointBreak = UAedirWoundComponent::GetBoneBreakLevel(Joint->JointName);
		const int32 SideBreak = JointName.EndsWith(TEXT("_l")) ? (BrokenArmJoints & 3) : JointName.EndsWith(TEXT("_r")) ? ((BrokenArmJoints >> 2) & 3) : 0;
		const bool bBrokenArm = (JointName.StartsWith(TEXT("upperarm")) || JointName.StartsWith(TEXT("lowerarm")) || JointName.StartsWith(TEXT("hand")))
			&& JointBreak > 0 && JointBreak <= SideBreak;
		const bool bArmJoint = JointName.StartsWith(TEXT("upperarm")) || JointName.StartsWith(TEXT("lowerarm")) || JointName.StartsWith(TEXT("hand")) || JointName.StartsWith(TEXT("clavicle"));
		// Down but awake the arms are the body's own to use, with the room they have standing.
		const bool bLimpJoint = (bRagdoll && LieSettleLeft <= 0.f && !(bArmJoint && bDownArmsAwake)) || bBrokenArm;
		if (bArmsOnly && !bArmJoint)
		{
			continue;
		}
		EAngularConstraintMotion Swing1Motion = Living(bLimpJoint, Loose.ConeLimit.Swing1Motion, Loose.ConeLimit.Swing1LimitDegrees, Swing1);
		EAngularConstraintMotion Swing2Motion = Living(bLimpJoint, Loose.ConeLimit.Swing2Motion, Loose.ConeLimit.Swing2LimitDegrees, Swing2);
		EAngularConstraintMotion TwistMotion = Living(bLimpJoint, Loose.TwistLimit.TwistMotion, Loose.TwistLimit.TwistLimitDegrees, Twist);
		// A living wrist and forearm turn a held weapon much further than the limp ones of the asset: the weapon's poses ask it.
		static IConsoleVariable* WideArmJoints = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.WideArmJoints"), 1, TEXT("Living wrists and forearms turn further than the limp limits (1) or not (0)."));
		if (!bLimpJoint && WideArmJoints->GetInt() != 0)
		{
			const FString Name = Joint->JointName.ToString();
			if (Name.StartsWith(TEXT("hand")))
			{
				Swing1 = FMath::Max(Swing1, AedirLivingWristDegrees);
				Swing2 = FMath::Max(Swing2, AedirLivingWristDegrees);
				Twist = FMath::Max(Twist, AedirLivingWristDegrees);
			}
			else if (Name.StartsWith(TEXT("lowerarm")))
			{
				Swing1 = FMath::Max(Swing1, AedirLivingForearmSwingDegrees);
				Swing2 = FMath::Max(Swing2, AedirLivingForearmSwingDegrees);
				Twist = FMath::Max(Twist, AedirLivingForearmTwistDegrees);
				// Lying, with no weapon's pose to fill, an elbow is a hinge: pressed by the ground and the body's own weight it
				// folded sideways and back on itself.
				if (bRagdoll)
				{
					Swing1 = FMath::Min(Swing1, DownElbowSideDegrees);
					Swing2 = FMath::Min(Swing2, DownElbowSideDegrees);
					Twist = FMath::Min(Twist, DownElbowBendDegrees);
				}
			}
		}
		// Only just come round, the arms' joints go from a limp body's room to theirs little by little: at once, an arm lying
		// past it was thrown into it.
		if (bRagdoll && bArmJoint && !bLimpJoint && JointsWake < 1.f)
		{
			const auto Ease = [this](EAngularConstraintMotion& Motion, float& Degrees, EAngularConstraintMotion LimpMotion, float LimpDegrees)
			{
				const float From = LimpMotion == ACM_Locked ? 0.f : LimpMotion == ACM_Free ? AedirLivingJointMaxDegrees : LimpDegrees;
				Degrees = FMath::Lerp(From, Degrees, JointsWake);
				Motion = Degrees > 0.5f ? ACM_Limited : LimpMotion;
			};
			Ease(Swing1Motion, Swing1, Loose.ConeLimit.Swing1Motion, Loose.ConeLimit.Swing1LimitDegrees);
			Ease(Swing2Motion, Swing2, Loose.ConeLimit.Swing2Motion, Loose.ConeLimit.Swing2LimitDegrees);
			Ease(TwistMotion, Twist, Loose.TwistLimit.TwistMotion, Loose.TwistLimit.TwistLimitDegrees);
		}
		// Just laid down, the joints go from the room they had living to a limp body's over the settle: given it at once,
		// the legs folded past it were thrown back inside.
		if (bRagdoll && LieSettleLeft > 0.f && !bLimpJoint && !(bArmJoint && bDownArmsAwake))
		{
			const float LivingShare = FMath::SmoothStep(0.f, 1.f, LieSettleLeft / FMath::Max(LieSettleSeconds, 0.05f));
			const auto Narrow = [LivingShare](EAngularConstraintMotion& Motion, float& Degrees, EAngularConstraintMotion LimpMotion, float LimpDegrees)
			{
				const float To = LimpMotion == ACM_Locked ? 0.f : LimpMotion == ACM_Free ? AedirLivingJointMaxDegrees : LimpDegrees;
				Degrees = FMath::Lerp(To, Degrees, LivingShare);
				Motion = LimpMotion == ACM_Free ? ACM_Free : Degrees > 0.5f ? ACM_Limited : LimpMotion;
			};
			Narrow(Swing1Motion, Swing1, Loose.ConeLimit.Swing1Motion, Loose.ConeLimit.Swing1LimitDegrees);
			Narrow(Swing2Motion, Swing2, Loose.ConeLimit.Swing2Motion, Loose.ConeLimit.Swing2LimitDegrees);
			Narrow(TwistMotion, Twist, Loose.TwistLimit.TwistMotion, Loose.TwistLimit.TwistLimitDegrees);
		}
		static IConsoleVariable* FreeWrist = IConsoleManager::Get().RegisterConsoleVariable(TEXT("aedir.DevFreeJoint"), TEXT(""), TEXT("Dev: joints whose name holds this are left free."));
		const FString FreeName = FreeWrist->GetString();
		TArray<FString> FreeNames;
		FreeName.ParseIntoArray(FreeNames, TEXT(","));
		const bool bFree = FreeNames.ContainsByPredicate([Joint](const FString& Name) { return Joint->JointName.ToString().Contains(Name); });
		if (bFree)
		{
			UE_LOG(LogTemp, Log, TEXT("[Joint] %s left free"), *Joint->JointName.ToString());
		}
		Joint->SetAngularSwing1Limit(bFree ? ACM_Free : Swing1Motion, Swing1);
		Joint->SetAngularSwing2Limit(bFree ? ACM_Free : Swing2Motion, Swing2);
		Joint->SetAngularTwistLimit(bFree ? ACM_Free : TwistMotion, Twist);
		// No joint pulls towards a pose of its own: the muscles alone hold the living pose, and a dead or broken limb falls
		// where its weight takes it, only dragged a little.
		Joint->SetAngularDriveMode(EAngularDriveMode::SLERP);
		Joint->SetOrientationDriveSLERP(false);
		Joint->SetOrientationDriveTwistAndSwing(false, false);
		Joint->SetAngularVelocityDriveSLERP(JointDragPerSecond > 0.f);
		Joint->SetAngularVelocityDriveTwistAndSwing(false, false);
		Joint->SetAngularDriveParams(0.f, JointDragPerSecond, 0.f);
	}
}

const FAedirBoneMotor& UAedirBalanceComponent::GetBoneMotor(FName BoneName) const
{
	const FString Bone = BoneName.ToString();
	if (Bone.Contains(TEXT("hand")))
	{
		return HandMotor;
	}
	if (Bone.Contains(TEXT("lowerarm")))
	{
		return LowerArmMotor;
	}
	if (Bone.Contains(TEXT("upperarm")) || Bone.Contains(TEXT("clavicle")))
	{
		return UpperArmMotor;
	}
	if (Bone.Contains(TEXT("foot")) || Bone.Contains(TEXT("ball")))
	{
		return FootMotor;
	}
	if (Bone.Contains(TEXT("calf")))
	{
		return CalfMotor;
	}
	if (Bone.Contains(TEXT("thigh")))
	{
		return ThighMotor;
	}
	if (Bone.Contains(TEXT("head")) || Bone.Contains(TEXT("neck")))
	{
		return HeadMotor;
	}
	return SpineMotor;
}

void UAedirBalanceComponent::ProcessHit(AActor* OtherActor, UPrimitiveComponent* OtherComponent, const FHitResult& Hit)
{
	AActor* Owner = GetOwner();
	if (!IsAuthoritative() || OtherActor == Owner)
	{
		return;
	}
	// Running into someone shoves both: each loses balance by how fast they met, and the trunks jolt apart.
	if (AAedirCreature* Other = Cast<AAedirCreature>(OtherActor))
	{
		BumpInto(Other, Hit);
		return;
	}

	// What the body has just let go of is not an impact.
	if (const AAedirItemActor* Released = Cast<AAedirItemActor>(OtherActor); Released && Released->WasJustReleasedBy(Owner))
	{
		return;
	}
	// A weapon in someone's hand hurts only by what its blow does to the body, which the fight works out; brushing the
	// capsule with it is no second blow.
	if (const AAedirItemActor* Item = Cast<AAedirItemActor>(OtherActor); Item && Item->IsHeld())
	{
		return;
	}

	UAedirStatsComponent* StatsComponent = FindStats();
	const float Athletism = StatsComponent ? StatsComponent->Athletism : 0.f;
	// The movement has already stopped the body by now; what it hit with is how fast it was going just before.
	const FVector OwnerVelocity = LastVelocity.SizeSquared() > Owner->GetVelocity().SizeSquared() ? LastVelocity : Owner->GetVelocity();
	static const IConsoleVariable* BumpLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (BumpLog && BumpLog->GetInt() != 0 && OwnerVelocity.Size2D() > 150.f)
	{
		UE_LOG(LogAedir, Log, TEXT("[Bump] %s runs into %s (%s), normal %s, going %.0f cm/s, %.0f into it"), *GetNameSafe(Owner), *GetNameSafe(OtherActor), *GetNameSafe(OtherComponent),
			*Hit.ImpactNormal.ToCompactString(), OwnerVelocity.Size2D(), FVector::DotProduct(OwnerVelocity, -Hit.ImpactNormal));
	}

	if (OtherComponent && OtherComponent->IsSimulatingPhysics())
	{
		// Shins and feet are walked into things all the time; objects only hurt at the knee and above.
		const float FeetZ = static_cast<float>(Owner->GetActorLocation().Z) - (BodyCapsule ? BodyCapsule->GetScaledCapsuleHalfHeight() : 0.f);
		const float KneeHeight = ObjectImpactMinHeightCm * static_cast<float>(Owner->GetActorScale3D().Z);
		if (Hit.ImpactPoint.Z - FeetZ < KneeHeight)
		{
			return;
		}

		// Walking into something light that lies still is no blow: it is pushed. Something heavy is run into as a wall.
		const bool bStill = OtherComponent->GetComponentVelocity().SizeSquared() < AedirObjectImpactMinSpeed * AedirObjectImpactMinSpeed;
		if (bStill && OtherComponent->GetMass() < StillObjectWallMassKg)
		{
			return;
		}
		if (bStill)
		{
			RunIntoWall(OwnerVelocity, Hit, StatsComponent, Athletism);
			return;
		}

		const FVector RelativeVelocity = OtherComponent->GetComponentVelocity() - OwnerVelocity;
		const float ImpactScore = OtherComponent->GetMass() * static_cast<float>(RelativeVelocity.Size());

		if (ImpactScore > ObjectImpactMassSpeedThreshold)
		{
			const FVector Direction = (Owner->GetActorLocation() - OtherComponent->GetComponentLocation()).GetSafeNormal();
			ApplyBalanceImpact(Direction, FMath::Clamp(ImpactScore * ImpactBalanceScale * AedirObjectImpactBalanceMultiplier, 0.f, 1.f));

			if (StatsComponent)
			{
				UE_LOG(LogAedir, Log, TEXT("%s was struck by %s, score %.0f, %.1f damage."), *GetNameSafe(Owner), *GetNameSafe(OtherActor), ImpactScore, ImpactScore * AedirObjectImpactDamagePerScore);
				StatsComponent->ApplyDamage(ImpactScore * AedirObjectImpactDamagePerScore);
			}
		}
		return;
	}

	// Upward-facing surfaces are ground contact, which is handled by the landing logic instead.
	if (Hit.ImpactNormal.Z > AedirWalkableNormalZ)
	{
		return;
	}

	RunIntoWall(OwnerVelocity, Hit, StatsComponent, Athletism);
}

void UAedirBalanceComponent::RunIntoWall(const FVector& OwnerVelocity, const FHitResult& Hit, UAedirStatsComponent* StatsComponent, float Athletism)
{
	// What is stood on is no wall.
	if (bIsRagdoll || Hit.ImpactNormal.Z > AedirWalkableNormalZ)
	{
		return;
	}
	// Nor is a doorstep or a stone no higher than the knee (aedir.StepOver): the foot goes up onto it.
	if (const UAedirCharacterMovementComponent* Walk = CharacterOwner ? Cast<UAedirCharacterMovementComponent>(CharacterOwner->GetCharacterMovement()) : nullptr; Walk && Walk->IsLowThing(Hit))
	{
		return;
	}
	const UWorld* World = GetWorld();
	if (World && World->GetTimeSeconds() - LastBumpTime < BumpRepeatSeconds)
	{
		return;
	}
	const float ApproachSpeed = static_cast<float>(FVector::DotProduct(OwnerVelocity, -Hit.ImpactNormal));
	if (ApproachSpeed <= WallImpactSpeedThreshold)
	{
		return;
	}

	if (World)
	{
		LastBumpTime = World->GetTimeSeconds();
	}
	const float Excess = ApproachSpeed - WallImpactSpeedThreshold;
	const float Share = Excess / FMath::Max(WallImpactFullLossSpeed, 1.f);
	UAedirSfxSubsystem::Play(this, EAedirSfx::BodyImpact, Hit.ImpactPoint, FMath::Clamp(Share, 0.2f, 1.f));
	// Thrown back off it, the way it came.
	ApplyBalanceImpact(Hit.ImpactNormal.GetSafeNormal2D(), FMath::Clamp(Share, 0.f, AedirWallImpactMaxLoss));
	UE_LOG(LogAedir, Log, TEXT("[Bump] %s runs into %s at %.0f cm/s, balance %.2f"), *GetNameSafe(GetOwner()), *GetNameSafe(Hit.GetActor()), ApproachSpeed, Balance);
	// The part of the body that met it is thrown back off it, and the trunk a little with it, each by its own weight and
	// only by how much harder than harmless it came in. Held up by the pose, the trunk is bent back off it all the same.
	if (BodyMesh)
	{
		FName Part = NAME_None;
		double Nearest = TNumericLimits<double>::Max();
		float PartMass = 0.f;
		// The part nearest the thing itself, looked for straight towards it from each part; failing that, the one nearest
		// where the body touched it.
		UPrimitiveComponent* Met = Hit.GetComponent();
		const FVector Into = -Hit.ImpactNormal.GetSafeNormal2D();
		bool bReached = false;
		// Something standing higher than the knee is met by the body above it: the feet step on under it, the trunk, arms
		// and head carry on into it. A lower thing is tripped over with the legs.
		const double FeetZ = GetOwner()->GetActorLocation().Z - (BodyCapsule ? BodyCapsule->GetScaledCapsuleHalfHeight() : 0.f);
		const double KneeZ = FeetZ + ObjectImpactMinHeightCm * GetOwner()->GetActorScale3D().Z;
		const bool bTall = Met && Met->Bounds.GetBox().Max.Z > KneeZ;
		for (const FBodyInstance* Body : BodyMesh->Bodies)
		{
			if (!Body || !Body->BodySetup.IsValid())
			{
				continue;
			}
			const FVector At = BodyMesh->GetBoneLocation(Body->BodySetup->BoneName);
			if (bTall && At.Z < KneeZ)
			{
				continue;
			}
			FHitResult Reach;
			const bool bReaches = Met && Met->LineTraceComponent(Reach, At, At + Into * AedirWallPartReachCm, FCollisionQueryParams(SCENE_QUERY_STAT(AedirWallPart), false));
			const double Away = bReaches ? FVector::DistSquared(At, Reach.ImpactPoint) : FVector::DistSquared(At, Hit.ImpactPoint);
			if ((bReaches && !bReached) || (bReaches == bReached && Away < Nearest))
			{
				bReached = bReached || bReaches;
				Nearest = Away;
				Part = Body->BodySetup->BoneName;
				PartMass = Body->GetBodyMass();
			}
		}
		const FVector Back = Hit.ImpactNormal.GetSafeNormal2D();
		if (Part != NAME_None)
		{
			MulticastBoneImpulse(Part, Back * (PartMass * Excess * WallImpactPartRebound), Hit.ImpactPoint);
		}
		const FBodyInstance* Trunk = BodyMesh->GetBodyInstance(TEXT("spine_03"));
		if (Trunk && Part != TEXT("spine_03"))
		{
			MulticastBoneImpulse(TEXT("spine_03"), Back * (Trunk->GetBodyMass() * Excess * WallImpactTrunkRebound), BodyMesh->GetBoneLocation(TEXT("spine_03")));
		}
		UE_LOG(LogAedir, Log, TEXT("[Bump] %s meets it with its %s, thrown back by %.0f cm/s; it stands %.0f cm up from the feet, touched %.0f cm up"), *GetNameSafe(GetOwner()), *Part.ToString(), Excess * WallImpactPartRebound,
			Met ? Met->Bounds.GetBox().Max.Z - (GetOwner()->GetActorLocation().Z - (BodyCapsule ? BodyCapsule->GetScaledCapsuleHalfHeight() : 0.f)) : 0.0,
			Hit.ImpactPoint.Z - (GetOwner()->GetActorLocation().Z - (BodyCapsule ? BodyCapsule->GetScaledCapsuleHalfHeight() : 0.f)));
	}

	if (StatsComponent)
	{
		StatsComponent->ApplyDamage(Excess * AedirWallImpactDamagePerSpeed * (1.f - Athletism / AedirAthletismDamageScale), EAedirHarm::Knock);
	}
}

void UAedirBalanceComponent::BumpInto(AAedirCreature* Other, const FHitResult& Hit)
{
	UAedirBalanceComponent* OtherBalance = Other ? Other->Balance.Get() : nullptr;
	const UWorld* World = GetWorld();
	// Walked into while getting up: the body has no footing to take it on, loses its lift and is shoved over. Whichever of
	// the two tells of the touch.
	if (OtherBalance && World && bHoisting && !OtherBalance->IsRagdoll())
	{
		BumpedGettingUp(Other, Hit.ImpactPoint);
		return;
	}
	if (OtherBalance && World && OtherBalance->IsHoisting() && !bIsRagdoll)
	{
		OtherBalance->BumpedGettingUp(Cast<AAedirCreature>(GetOwner()), Hit.ImpactPoint);
		return;
	}
	if (!OtherBalance || !World || bIsRagdoll || OtherBalance->IsRagdoll() || World->GetTimeSeconds() - LastBumpTime < BumpRepeatSeconds)
	{
		return;
	}
	const FVector Mine = LastVelocity.SizeSquared() > GetOwner()->GetVelocity().SizeSquared() ? LastVelocity : GetOwner()->GetVelocity();
	const FVector Theirs = Other->GetVelocity();
	const FVector Toward = (Other->GetActorLocation() - GetOwner()->GetActorLocation()).GetSafeNormal2D();
	const float Closing = static_cast<float>(FVector::DotProduct(Mine - Theirs, Toward));
	if (Closing < BumpMinSpeed)
	{
		return;
	}
	LastBumpTime = World->GetTimeSeconds();
	OtherBalance->LastBumpTime = LastBumpTime;

	// Whoever runs in loses less than whoever is run into, as a charge goes.
	const float Excess = Closing - BumpMinSpeed;
	OtherBalance->ApplyBalanceImpact(Toward, FMath::Min(Excess * BumpLossPerSpeed * 1.4f, BumpMaxLoss));
	ApplyBalanceImpact(-Toward, FMath::Min(Excess * BumpLossPerSpeed * 0.6f, BumpMaxLoss));
	MulticastBoneImpulse(TEXT("spine_03"), -Toward * (Closing * BumpImpulsePerSpeed * 0.6f), Hit.ImpactPoint);
	OtherBalance->MulticastBoneImpulse(TEXT("spine_03"), Toward * (Closing * BumpImpulsePerSpeed), Hit.ImpactPoint);
}

void UAedirBalanceComponent::BumpedGettingUp(const AAedirCreature* By, const FVector& Point, FName Part)
{
	const UWorld* World = GetWorld();
	if (!By || !World || !bHoisting || World->GetTimeSeconds() - LastBumpTime < BumpRepeatSeconds)
	{
		return;
	}
	const FBodyInstance* Pelvis = BodyMesh ? BodyMesh->GetBodyInstance(PelvisBoneName) : nullptr;
	const FVector Hips = Pelvis ? Pelvis->GetUnrealWorldTransform().GetLocation() : GetOwner()->GetActorLocation();
	const FVector Pushed = (Hips - By->GetActorLocation()).GetSafeNormal2D();
	// Held up against it, a walker still leans into it as hard as it walks: what it would be going counts, not only what it is.
	const UCharacterMovementComponent* ByMovement = By->GetCharacterMovement();
	const FVector Meant = ByMovement && ByMovement->GetMaxAcceleration() > 0.f ? ByMovement->GetCurrentAcceleration() / ByMovement->GetMaxAcceleration() * ByMovement->GetMaxSpeed() : FVector::ZeroVector;
	const FVector Going = Meant.SizeSquared() > By->GetVelocity().SizeSquared() ? Meant : By->GetVelocity();
	const float Met = static_cast<float>(FVector::DotProduct(Going - (Pelvis ? Pelvis->GetUnrealWorldVelocity() : FVector::ZeroVector), Pushed));
	if (Met < GetUpBumpMinSpeed)
	{
		return;
	}
	LastBumpTime = World->GetTimeSeconds();
	GetUpLift = FMath::Max(GetUpLift - (Met - GetUpBumpMinSpeed + 40.f) * GetUpBumpLiftPerSpeed, 0.f);
	MulticastBoneImpulse(Part != NAME_None && BodyMesh && BodyMesh->GetBodyInstance(Part) ? Part : FName(TEXT("spine_03")), Pushed * (Met * BumpImpulsePerSpeed), Point);
	UE_LOG(LogAedir, Log, TEXT("[GetUp] %s is run into by %s at %.0f cm/s on its %s getting up: lift %.2f"), *GetNameSafe(GetOwner()), *GetNameSafe(By), Met, *Part.ToString(), GetUpLift);
}

void UAedirBalanceComponent::OnRep_Ragdoll()
{
	SetRagdollPresentation(bIsRagdoll);
}

void UAedirBalanceComponent::OnCapsuleHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit)
{
	ProcessHit(OtherActor, OtherComponent, Hit);
}

void UAedirBalanceComponent::OnMeshHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent, FVector NormalImpulse, const FHitResult& Hit)
{
	// A weapon in a hand is part of the hand's body: met by the physics far enough out from the hand, it is the weapon that
	// struck, against another one in a hand or against the world, and that is heard.
	if (const AAedirCreature* Self = Cast<AAedirCreature>(GetOwner()); Self && Self->Combat && Self->Interaction && BodyMesh)
	{
		const auto HandSide = [](const FName& Bone) { const FString Name = Bone.ToString(); return Name.StartsWith(TEXT("hand_l")) ? 0 : Name.StartsWith(TEXT("hand_r")) ? 1 : -1; };
		const int32 Side = HandSide(Hit.MyBoneName);
		const EAedirHand Hand = Side == 1 ? EAedirHand::Right : EAedirHand::Left;
		const AAedirItemActor* Mine = Side >= 0 ? Self->Interaction->GetHeldItem(Hand) : nullptr;
		if (Mine && Mine->ItemClass == EAedirItemClass::Weapon && FVector::Dist(FVector(Hit.ImpactPoint), BodyMesh->GetBoneLocation(Hit.MyBoneName)) > AedirHeldContactFromHandCm)
		{
			const AAedirItemActor* OtherItem = nullptr;
			const AActor* OtherHolder = nullptr;
			bool bHeard = true;
			if (const AAedirCreature* OtherBody = Cast<AAedirCreature>(OtherActor))
			{
				const int32 OtherSide = HandSide(Hit.BoneName);
				OtherItem = OtherSide >= 0 && OtherBody->Interaction ? OtherBody->Interaction->GetHeldItem(OtherSide == 1 ? EAedirHand::Right : EAedirHand::Left) : nullptr;
				if (OtherItem && OtherBody->GetMesh() && FVector::Dist(FVector(Hit.ImpactPoint), OtherBody->GetMesh()->GetBoneLocation(Hit.BoneName)) <= AedirHeldContactFromHandCm)
				{
					OtherItem = nullptr;
				}
				OtherHolder = OtherBody;
				// A weapon on a body is a blow, which the blade's own sweep weighs.
				bHeard = OtherItem != nullptr;
			}
			else if (const AAedirItemActor* Thing = Cast<AAedirItemActor>(OtherActor))
			{
				// Only a thing in a hand is struck as steel on steel: what a body wears or carries on it is the body.
				const AAedirCreature* ThingHolder = Cast<AAedirCreature>(Thing->Holder.Get());
				const bool bInHand = ThingHolder && ThingHolder->Interaction && (ThingHolder->Interaction->GetHeldItem(EAedirHand::Left) == Thing || ThingHolder->Interaction->GetHeldItem(EAedirHand::Right) == Thing);
				OtherItem = bInHand ? Thing : nullptr;
				OtherHolder = Thing->Holder.Get();
				bHeard = OtherItem != nullptr;
			}
			// Its own other weapon, or the same one in both its hands, is not something it strikes.
			bHeard = bHeard && OtherHolder != Self && OtherItem != Mine;
			if (bHeard)
			{
				const FBodyInstance* MyPart = BodyMesh->GetBodyInstance(Hit.MyBoneName);
				const FVector MyVelocity = MyPart ? MyPart->GetUnrealWorldVelocityAtPoint(Hit.ImpactPoint) : FVector::ZeroVector;
				const FVector OtherVelocity = OtherComponent && OtherComponent->IsSimulatingPhysics(Hit.BoneName) ? OtherComponent->GetPhysicsLinearVelocityAtPoint(Hit.ImpactPoint, Hit.BoneName) : FVector::ZeroVector;
				Self->Combat->OnHeldPhysicalContact(Hand, Hit, OtherItem, OtherHolder, MyVelocity - OtherVelocity);
			}
		}
	}
	// A part of the body striking the ground or something fixed hard is hurt by it. What the body itself carries, in a hand,
	// on its belt or on its way between the two as it is drawn or put away, is not something it strikes.
	const AAedirItemActor* Carried = Cast<AAedirItemActor>(OtherActor);
	const bool bOwnThing = Carried && (Carried->Holder == GetOwner() || Carried->GetAttachParentActor() == GetOwner() || Carried->WasJustReleasedBy(GetOwner()));
	static const IConsoleVariable* OwnHitLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (bOwnThing && OwnHitLog && OwnHitLog->GetInt() != 0)
	{
		const FBodyInstance* Part = BodyMesh ? BodyMesh->GetBodyInstance(Hit.MyBoneName) : nullptr;
		UE_LOG(LogAedir, Log, TEXT("[Impact] %s %s meets its own %s at %.0f cm/s: no harm"), *GetNameSafe(GetOwner()), *Hit.MyBoneName.ToString(), *GetNameSafe(OtherActor),
			Part ? NormalImpulse.Size() / FMath::Max(Part->GetBodyMass(), 0.5f) : 0.f);
	}
	if (OtherActor != GetOwner() && !bOwnThing && !Cast<AAedirCreature>(OtherActor) && !(OtherComponent && OtherComponent->IsSimulatingPhysics()))
	{
		HurtPartOnImpact(Hit.MyBoneName, NormalImpulse, Hit);
	}
	ProcessHit(OtherActor, OtherComponent, Hit);
}

void UAedirBalanceComponent::HurtPartOnImpact(FName Bone, const FVector& NormalImpulse, const FHitResult& Hit, bool bFromApproach)
{
	const FBodyInstance* Part = BodyMesh && Bone != NAME_None ? BodyMesh->GetBodyInstance(Bone) : nullptr;
	const UWorld* World = GetWorld();
	static const IConsoleVariable* TouchLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (TouchLog && TouchLog->GetInt() > 2)
	{
		UE_LOG(LogAedir, Log, TEXT("[Impact] %s mesh hit on %s, simulating %d"), *GetNameSafe(GetOwner()), *Bone.ToString(), Part && Part->IsInstanceSimulatingPhysics() ? 1 : 0);
	}
	if (!IsAuthoritative() || !Part || !Part->IsInstanceSimulatingPhysics() || !World)
	{
		return;
	}
	// How fast it was stopped: the push the hit gave it over its weight, but never faster than it was going into what it
	// met the frame before (the push out of the ground of a part put into it is no speed it came at).
	const float Mass = FMath::Max(Part->GetBodyMass(), 0.5f);
	const double Now = World->GetTimeSeconds();
	if (Now < PartImpactQuietUntil)
	{
		return;
	}
	float Speed = static_cast<float>(NormalImpulse.Size()) / Mass;
	// Weighed from the speed it came at already (bFromApproach), the push is that speed.
	if (!bFromApproach && LastPartVelocity.IsValidIndex(Part->InstanceBodyIndex))
	{
		// Along the line the two met on, whichever way round the hit gives it.
		const FVector Across = Hit.ImpactNormal.IsNearlyZero() ? NormalImpulse.GetSafeNormal() : FVector(Hit.ImpactNormal);
		const float Came = FMath::Abs(static_cast<float>(FVector::DotProduct(LastPartVelocity[Part->InstanceBodyIndex], Across)));
		Speed = FMath::Min(Speed, Came + ImpactApproachSlackCmPerSecond);
	}
	static const IConsoleVariable* ImpactLog = IConsoleManager::Get().FindConsoleVariable(TEXT("aedir.HitLog"));
	if (ImpactLog && ImpactLog->GetInt() > 1)
	{
		UE_LOG(LogAedir, Log, TEXT("[Impact] %s %s touches %s, stopped by %.0f cm/s"), *GetNameSafe(GetOwner()), *Bone.ToString(), *GetNameSafe(Hit.GetActor()), Speed);
	}
	// Lying awake, an arm swung against the ground or brought down on it is moved on purpose: a punch or a guard thrown
	// from the ground, a hand put down. It is hurt only by a blow far harder than that, as from a fall.
	const FString PartName = Bone.ToString();
	const bool bArm = PartName.StartsWith(TEXT("hand")) || PartName.StartsWith(TEXT("lowerarm")) || PartName.StartsWith(TEXT("upperarm")) || PartName.StartsWith(TEXT("clavicle"))
		|| PartName.StartsWith(TEXT("index")) || PartName.StartsWith(TEXT("middle")) || PartName.StartsWith(TEXT("ring")) || PartName.StartsWith(TEXT("pinky")) || PartName.StartsWith(TEXT("thumb"));
	const UAedirStatsComponent* LyingStats = FindStats();
	const bool bAwakeDown = bIsRagdoll && FallWatchLeft <= 0.f && !(LyingStats && (LyingStats->IsDead() || LyingStats->IsDying() || LyingStats->IsKnockedOut()));
	// On its feet, an arm put against the ground or something fixed is moved there by its own hold, which presses it in
	// however slowly it came: its push is no measure of a blow. A fist thrown into it is weighed by the speed it came at.
	if (bArm && !bIsRagdoll)
	{
		return;
	}
	const float Harmless = bArm && bAwakeDown ? FMath::Max(ImpactHarmlessSpeed, DownArmHarmlessSpeed) : ImpactHarmlessSpeed;
	double& Last = LastPartImpactTime.FindOrAdd(Bone);
	if (Speed <= Harmless || Now - Last < 0.25)
	{
		return;
	}
	Last = Now;
	const float Joules = 0.5f * Mass * FMath::Square(Speed / 100.f) * ImpactWoundShare;
	const AAedirCreature* Creature = Cast<AAedirCreature>(GetOwner());
	if (Creature && Creature->Wounds)
	{
		Creature->Wounds->AddWound(Bone, Hit.ImpactPoint, Hit.ImpactNormal, EAedirDamageType::Blunt, Joules, 0.f, Hit.ImpactNormal, Speed);
	}
	if (UAedirStatsComponent* StatsComponent = FindStats())
	{
		// Knocked over, a body only knocks itself; come down from a height, it breaks.
		StatsComponent->ApplyDamage((Speed - Harmless) * ImpactDamagePerSpeed, Speed >= ImpactBreakSpeed ? EAedirHarm::Blow : Bone == HeadBoneName ? EAedirHarm::HeadKnock : EAedirHarm::Knock);
	}
	UAedirSfxSubsystem::Play(this, EAedirSfx::BodyImpact, Hit.ImpactPoint, FMath::Clamp((Speed - Harmless) / ImpactHarmlessSpeed, 0.2f, 1.f));
	// Struck hard against the ground or something fixed, from a fall or thrown against it, it knocks dust off where it met.
	if (Creature && Creature->Combat)
	{
		Creature->Combat->KnockDust(Hit.ImpactPoint, Hit.ImpactNormal, 0.5f * Mass * FMath::Square(Speed / 100.f), TEXT("body against the ground"));
	}
	UE_LOG(LogAedir, Log, TEXT("[Impact] %s %s hits %s at %.0f cm/s, %.0f J, %.1f damage"), *GetNameSafe(GetOwner()), *Bone.ToString(), *GetNameSafe(Hit.GetActor()), Speed, Joules, (Speed - Harmless) * ImpactDamagePerSpeed);
}

float UAedirBalanceComponent::KnockFist(FName Bone, float Speed, const FHitResult& Hit)
{
	// A fist driven into something fixed: the knuckles' knock, the hand hurt by it and sprung back off it, the forearm with it.
	const FName Forearm(*Bone.ToString().Replace(TEXT("hand"), TEXT("lowerarm")));
	return KnockPart(Bone, Forearm, Speed, FistWorldBounceShare, FistWorldBounceMaxSpeed, Hit);
}

float UAedirBalanceComponent::KnockFoot(FName Bone, float Speed, const FHitResult& Hit)
{
	// A foot kicked into something fixed, the shin with it.
	const FName Shin(*Bone.ToString().Replace(TEXT("foot"), TEXT("calf")));
	return KnockPart(Bone, Shin, Speed, KickWorldBounceShare, KickWorldBounceMaxSpeed, Hit);
}

float UAedirBalanceComponent::KnockHead(float Speed, const FHitResult& Hit, float SoundTake, const FVector& MarkAt)
{
	return KnockPart(HeadBoneName, TEXT("neck_01"), Speed, KickWorldBounceShare, KickWorldBounceMaxSpeed, Hit, EAedirSfx::PunchBody, SoundTake, &MarkAt, HeadKnockDamageShare, HeadKnockWoundShare);
}

float UAedirBalanceComponent::KnockPart(FName Bone, FName BehindBone, float Speed, float BounceShare, float BounceMax, const FHitResult& Hit, EAedirSfx Sound, float SoundTake,
	const FVector* MarkAt, float DamageShare, float WoundShare)
{
	const float SpeedShare = FMath::Clamp(FMath::GetRangePct(FistWorldSoundMinSpeed, FistWorldSoundMaxSpeed, Speed), 0.f, 1.f);
	UAedirSfxSubsystem::Play(this, Sound, Hit.ImpactPoint, FMath::Lerp(0.7f, 1.f, SpeedShare), SoundTake >= 0.f ? SoundTake : FMath::Lerp(0.3f, 0.6f, SpeedShare));
	const FVector Away = Hit.ImpactNormal.GetSafeNormal();
	const float Back = FMath::Clamp(Speed * BounceShare, 0.f, BounceMax);
	FBodyInstance* Struck = BodyMesh ? BodyMesh->GetBodyInstance(Bone) : nullptr;
	FBodyInstance* Behind = BodyMesh ? BodyMesh->GetBodyInstance(BehindBone) : nullptr;
	for (const TPair<FBodyInstance*, float>& Part : { TPair<FBodyInstance*, float>(Struck, 1.f), TPair<FBodyInstance*, float>(Behind, 0.6f) })
	{
		if (Part.Key && Part.Key->IsInstanceSimulatingPhysics())
		{
			// Whatever speed it still has into the thing goes, and it comes off it.
			const FVector Going = Part.Key->GetUnrealWorldVelocity();
			Part.Key->SetLinearVelocity(Going - Away * FMath::Min(FVector::DotProduct(Going, Away), 0.0) + Away * (Back * Part.Value), false);
		}
	}
	float Damage = 0.f;
	float CrushJoules = 0.f;
	const EAedirDustGround Ground = AAedirDustPuff::GroundOf(Hit);
	const float Harmless = Bone == HeadBoneName ? HeadKnockHarmlessSpeed : FistWorldHarmlessSpeed;
	if (Speed > Harmless)
	{
		// The weight behind the blow comes to a stop in the hand or the foot, all of it on something that does not give. It is marked on the knuckles or the toes, at the
		// side of them that struck: what it struck lies off the skin, and a mark there was drawn on nothing.
		const float Joules = 0.5f * FistWorldWoundKg * FMath::Square(Speed / 100.f) * FistWorldWoundShare * WoundShare;
		const AAedirCreature* Own = Cast<AAedirCreature>(GetOwner());
		if (Own && Own->Wounds && BodyMesh)
		{
			const FString Name = Bone.ToString();
			const FName Front(*Name.Replace(TEXT("hand"), TEXT("middle_01")).Replace(TEXT("foot"), TEXT("ball")));
			const FVector At = MarkAt ? *MarkAt : BodyMesh->GetBoneIndex(Front) != INDEX_NONE ? BodyMesh->GetBoneLocation(Front) : BodyMesh->GetBoneLocation(Bone);
			// Weighed by how fast it struck as any blunt blow is, so a hand brought against a wall is not worn as a punch.
			Own->Wounds->AddWound(Bone, At - Away * FistWorldMarkOutCm, -Away, EAedirDamageType::Blunt, Joules, 0.f, Away, Speed);
			// The knuckles, the brow or the toes are crushed on it as by blows on one place, the harder the thing the more: after a
			// few the skin splits and bleeds, its blood flicked back off the thing and up; a bad one cracks the bone.
			const float Hard = Ground == EAedirDustGround::Stone || Ground == EAedirDustGround::Metal ? KnockHardStone : Ground == EAedirDustGround::Dry ? KnockHardEarth : KnockHardWood;
			CrushJoules = 0.5f * (Bone == HeadBoneName ? HeadKnockCrushKg : FistWorldWoundKg) * FMath::Square(Speed / 100.f) * FistWorldCrushShare * Hard;
			if (Own->Combat)
			{
				Own->Wounds->SetCrushSprayWay(Away + FVector(0.f, 0.f, 0.6f));
				Own->Combat->CrushPlace(const_cast<AAedirCreature*>(Own), Bone, At - Away * FistWorldMarkOutCm, -Away, CrushJoules, 0.f);
				Own->Wounds->SetCrushSprayWay(FVector::ZeroVector);
			}
		}
		Damage = (Speed - Harmless) * FistWorldDamagePerSpeed * DamageShare;
		if (UAedirStatsComponent* StatsComponent = FindStats())
		{
			StatsComponent->ApplyDamage(Damage, Bone == HeadBoneName ? EAedirHarm::HeadKnock : EAedirHarm::Knock);
		}
	}
	KnockWatchBone = Bone;
	KnockWatchFrom = BodyMesh ? BodyMesh->GetBoneLocation(Bone) : FVector::ZeroVector;
	KnockWatchAway = Away;
	KnockWatchLeft = AedirKnockWatchSeconds;
	KnockWatchMost = 0.f;
	UE_LOG(LogAedir, Log, TEXT("[Impact] %s strikes %s (%s) with the %s at %.0f cm/s: %.1f damage, %.0f J crushing it, sprung back at %.0f cm/s"), *GetNameSafe(GetOwner()), *GetNameSafe(Hit.GetActor()),
		*StaticEnum<EAedirDustGround>()->GetNameStringByValue(static_cast<int64>(Ground)), *Bone.ToString(), Speed, Damage, CrushJoules, Back);
	return Damage;
}

void UAedirBalanceComponent::WatchKnock(float DeltaTime)
{
	// For the log: how far what was knocked really came back off the thing.
	if (KnockWatchLeft <= 0.f || !BodyMesh)
	{
		return;
	}
	KnockWatchMost = FMath::Max(KnockWatchMost, static_cast<float>(FVector::DotProduct(BodyMesh->GetBoneLocation(KnockWatchBone) - KnockWatchFrom, KnockWatchAway)));
	KnockWatchLeft -= DeltaTime;
	UE_CLOG(KnockWatchLeft <= 0.f, LogAedir, Log, TEXT("[Impact] %s's %s came %.1f cm back off it"), *GetNameSafe(GetOwner()), *KnockWatchBone.ToString(), KnockWatchMost);
}

void UAedirBalanceComponent::WatchPartImpacts()
{
	if (!bIsRagdoll || !BodyMesh || !IsAuthoritative())
	{
		LastPartVelocity.Reset();
		return;
	}
	const UWorld* World = GetWorld();
	if (LastPartVelocity.Num() != BodyMesh->Bodies.Num())
	{
		LastPartVelocity.Init(FVector::ZeroVector, BodyMesh->Bodies.Num());
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirPartImpact), false, GetOwner());
	for (int32 Index = 0; Index < BodyMesh->Bodies.Num(); ++Index)
	{
		const FBodyInstance* Body = BodyMesh->Bodies[Index];
		if (!Body || !Body->IsInstanceSimulatingPhysics() || !Body->BodySetup.IsValid())
		{
			continue;
		}
		const FVector Before = LastPartVelocity[Index];
		const FVector Now = Body->GetUnrealWorldVelocity();
		LastPartVelocity[Index] = Now;
		// Stopped short against the ground or something that does not give: as hard as it was going into it.
		const float Lost = static_cast<float>(Before.Size() - Now.Size());
		if (Lost <= AedirPartStopCm || !World)
		{
			continue;
		}
		const FVector From = Body->GetCOMPosition();
		const float Radius = static_cast<float>(Body->GetBodyBounds().GetExtent().GetMin()) + 12.f;
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, From, From + Before.GetSafeNormal() * Radius, ECC_WorldStatic, Params)
			&& !Cast<AAedirCreature>(Hit.GetActor()) && !(Hit.GetComponent() && Hit.GetComponent()->IsSimulatingPhysics()))
		{
			const float Into = static_cast<float>(FVector::DotProduct(Before, -Hit.ImpactNormal));
			Hit.MyBoneName = Body->BodySetup->BoneName;
			HurtPartOnImpact(Hit.MyBoneName, -Hit.ImpactNormal * (FMath::Max(Into, 0.f) * Body->GetBodyMass()), Hit, true);
		}
	}
}

void UAedirBalanceComponent::HoldBodiesStill(bool bHold)
{
	if (!BodyMesh)
	{
		return;
	}
	if (bHold)
	{
		HeldBodyMotion.Reset();
		for (const FBodyInstance* Body : BodyMesh->Bodies)
		{
			HeldBodyMotion.Emplace(Body ? Body->GetUnrealWorldVelocity() : FVector::ZeroVector, Body ? Body->GetUnrealWorldAngularVelocityInRadians() : FVector::ZeroVector);
		}
		return;
	}
	// In time all but stopped the solver pushes bodies out of the ground with speeds of a whole step's work done in a sliver
	// of one, which they would leave with: they take up again what they were doing.
	float Fastest = 0.f;
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		Fastest = Body && Body->IsInstanceSimulatingPhysics() ? FMath::Max(Fastest, static_cast<float>(Body->GetUnrealWorldVelocity().Size())) : Fastest;
	}
	UE_LOG(LogAedir, Log, TEXT("[PhotoCamera] %s: its fastest part was going %.0f cm/s, put back to what it did before"), *GetNameSafe(GetOwner()), Fastest);
	for (int32 Index = 0; Index < BodyMesh->Bodies.Num() && Index < HeldBodyMotion.Num(); ++Index)
	{
		if (FBodyInstance* Body = BodyMesh->Bodies[Index]; Body && Body->IsInstanceSimulatingPhysics())
		{
			// Whatever pushed on it meanwhile is dropped.
			Body->ClearForces(false);
			Body->ClearTorques(false);
			Body->SetLinearVelocity(HeldBodyMotion[Index].Key, false);
			Body->SetAngularVelocityInRadians(HeldBodyMotion[Index].Value, false);
		}
	}
	HeldBodyMotion.Reset();
}

void UAedirBalanceComponent::SetupMotors()
{
	if (!BodyMesh || !CharacterOwner)
	{
		return;
	}

	for (TArray<FName>& Group : MotorGroupBones)
	{
		Group.Reset();
	}

	// Group 0 = spine and head, 1 = left arm, 2 = right arm, 3 = left leg, 4 = right leg.
	for (const FBodyInstance* Body : BodyMesh->Bodies)
	{
		if (!Body || !Body->BodySetup.IsValid())
		{
			continue;
		}

		const FName BoneName = Body->BodySetup->BoneName;
		if (BoneName == PelvisBoneName || BoneName == NAME_None)
		{
			continue;
		}

		const EAedirBodyZone Zone = UAedirCombatComponent::ClassifyBodyZone(BoneName);
		EAedirLimb Limb = EAedirLimb::LeftArm;
		if (UAedirCombatComponent::GetBoneLimb(BoneName, Limb))
		{
			switch (Limb)
			{
			case EAedirLimb::LeftArm:
				MotorGroupBones[1].Add(BoneName);
				break;
			case EAedirLimb::RightArm:
				MotorGroupBones[2].Add(BoneName);
				break;
			case EAedirLimb::LeftLeg:
				MotorGroupBones[3].Add(BoneName);
				break;
			case EAedirLimb::RightLeg:
				MotorGroupBones[4].Add(BoneName);
				break;
			}
		}
		else if (Zone == EAedirBodyZone::Head || Zone == EAedirBodyZone::Torso)
		{
			MotorGroupBones[0].Add(BoneName);
		}
	}

	MotorComponent = NewObject<UPhysicalAnimationComponent>(CharacterOwner, TEXT("AedirPhysicalMotors"));
	if (!MotorComponent)
	{
		return;
	}

	MotorComponent->RegisterComponent();
	MotorComponent->SetSkeletalMeshComponent(BodyMesh);
	UpdateMotors(0.f, true);
}

void UAedirBalanceComponent::UpdatePosedArms()
{
	// An arm holding a weapon up in the stance is moved by the pose (its bodies follow the animation as it is), and goes back to
	// its muscles when the stance is let go or the body falls.
	const UAedirCombatComponent* Combat = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirCombatComponent>() : nullptr;
	if (!BodyControl)
	{
		return;
	}
	// aedir.DirectPose: the body shown and moved as the pose has it, with no physics in it, to get the pose right before the
	// physics is let back in. Getting up is never posed: the body lifts itself off the ground by its own muscles, its hips
	// first, against its weight and the blows it takes (bPhysicalGetUp).
	BodyControl->SetWholePosed((CVarAedirDirectPose.GetValueOnGameThread() != 0 || SpawnPosedLeft > 0.f) && !bIsRagdoll && !(bPhysicalGetUp && IsGettingUp()) && HoistSettleLeft <= 0.f);
	BodyControl->SetHoldEase(HoistSettleLeft > 0.f && HoistSettleSeconds > KINDA_SMALL_NUMBER ? FMath::SmoothStep(0.f, 1.f, 1.f - HoistSettleLeft / HoistSettleSeconds) : 1.f);
	const bool bLeft = Combat && !bIsRagdoll && Combat->WantsPosedArm(EAedirHand::Left);
	const bool bRight = Combat && !bIsRagdoll && Combat->WantsPosedArm(EAedirHand::Right);
	BodyControl->SetArmsPosed(bLeft, bRight);
}

void UAedirBalanceComponent::LimitArmSpin()
{
	// A living arm never whips round faster than its muscles can turn it: a hard tug at the hand (a sudden throw of the mouse,
	// a blade striking something) flung the hand and the weapon welded to it round a whole turn within a few frames, the
	// weapon tumbling in the fist. The forearm and hand are held to what a strong swing can reach.
	if (!BodyMesh || bIsRagdoll || CVarAedirArmSpinLimit.GetValueOnGameThread() == 0)
	{
		return;
	}
	const TCHAR* const Parts[] = { TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("lowerarm_r"), TEXT("hand_r") };
	const float Limits[] = { AedirForearmMaxSpinDegrees, AedirHandMaxSpinDegrees, AedirForearmMaxSpinDegrees, AedirHandMaxSpinDegrees };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Parts); ++Index)
	{
		FBodyInstance* Body = BodyMesh->GetBodyInstance(FName(Parts[Index]));
		if (!Body || !Body->IsInstanceSimulatingPhysics())
		{
			continue;
		}
		const FVector Spin = Body->GetUnrealWorldAngularVelocityInRadians();
		const float Limit = FMath::DegreesToRadians(Limits[Index]);
		if (Spin.SizeSquared() > Limit * Limit)
		{
			Body->SetAngularVelocityInRadians(Spin.GetSafeNormal() * Limit, false);
		}
	}
}

void UAedirBalanceComponent::UpdateArmTraps(float DeltaTime)
{
	UpdateArmFree(DeltaTime);
	// A hand turned far round against its joint limits can come to rest there, the wrong way over, and the muscles that
	// should bring it back only press it harder into the limit. A living arm does not stay caught like that: an arm held
	// that far off its pose for a moment is put back where the pose has it, upper arm, forearm and hand together.
	UAedirProceduralAnimInstance* Pose = BodyMesh ? Cast<UAedirProceduralAnimInstance>(BodyMesh->GetAnimInstance()) : nullptr;
	if (!Pose || bIsRagdoll || CVarAedirArmTrapRelease.GetValueOnGameThread() == 0)
	{
		ArmTrapSeconds[0] = ArmTrapSeconds[1] = 0.f;
		return;
	}
	const UAedirStatsComponent* Stats = FindStats();
	if (Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut()))
	{
		return;
	}
	// Just spawned, or put back in its pose, the arms are still on their way to it.
	if (SpawnPosedLeft > 0.f || SpawnAge < ArmTrapSpawnSeconds || ToppleSpawnSettleLeft > 0.f || BodyTeleportGrace > 0.f || IsGettingUp())
	{
		ArmTrapSeconds[0] = ArmTrapSeconds[1] = 0.f;
		return;
	}
	// A long frame (a hitch, the first after loading) is not that long caught.
	DeltaTime = FMath::Min(DeltaTime, AedirToppleLongestFrameSeconds);
	const UAedirCombatComponent* Combat = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirCombatComponent>() : nullptr;
	const bool bBothHands = Combat && Combat->GetGripJointForce() >= 0.f;
	bool bRelease[2] = { false, false };
	// For the log: how far off its pose the hand was, how fast it went, and why it counted as caught.
	FVector4f Seen[2] = { FVector4f::Zero(), FVector4f::Zero() };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FName HandName = Side == 0 ? FName(TEXT("hand_l")) : FName(TEXT("hand_r"));
		const FBodyInstance* Hand = BodyMesh->GetBodyInstance(HandName);
		// An arm moved by the pose itself cannot be caught against its joints: it is where the pose puts it.
		if (!Hand || (BodyControl && BodyControl->IsArmPosed(Side == 1)))
		{
			ArmTrapSeconds[Side] = 0.f;
			continue;
		}
		const FQuat Target = Pose->GetPoseArmWorld(Side, 2).GetRotation();
		const float OffDegrees = FMath::RadiansToDegrees(static_cast<float>(Hand->GetUnrealWorldTransform().GetRotation().AngularDistance(Target)));
		const bool bStill = Hand->GetUnrealWorldAngularVelocityInRadians().Size() < AedirArmTrapStillRadPerSecond && Hand->GetUnrealWorldVelocity().Size() < AedirArmTrapStillCmPerSecond;
		// Caught also where the hand stands well away from where the pose has it: an arm stopped against the limits of its
		// joints on the way, which the muscles only press harder into.
		const float OffCm = static_cast<float>(FVector::Dist(Hand->GetUnrealWorldTransform().GetLocation(), Pose->GetPoseArmWorld(Side, 2).GetLocation()));
		if (CVarAedirArmTrapRelease.GetValueOnGameThread() == 2 && GFrameCounter % 30 == 0)
		{
			UE_LOG(LogTemp, Log, TEXT("[ArmTrapDbg] side %d off %.0f spin %.2f"), Side, OffDegrees, Hand->GetUnrealWorldAngularVelocityInRadians().Size());
		}
		// Far enough off, it is caught even while it shakes there. An arm held off by something it has run into is not caught:
		// it goes on pushing against it, and never through it.
		// Going on towards its pose, however far behind a fast swing has left it, the arm is following, not caught.
		const FVector ToPose = (Pose->GetPoseArmWorld(Side, 2).GetLocation() - Hand->GetUnrealWorldTransform().GetLocation()).GetSafeNormal();
		const bool bFollowing = FVector::DotProduct(Hand->GetUnrealWorldVelocity(), ToPose) >= ArmTrapFollowCmPerSecond;
		const bool bCaught = (((OffDegrees > AedirArmTrapDegrees || OffCm > AedirArmTrapCm) && bStill) || (OffCm > AedirArmTrapFarCm && !bFollowing)) && !IsArmAgainstSomething(Side);
		Seen[Side] = FVector4f(OffDegrees, OffCm, static_cast<float>(Hand->GetUnrealWorldVelocity().Size()), static_cast<float>(Hand->GetUnrealWorldAngularVelocityInRadians().Size()));
		ArmTrapSeconds[Side] = bCaught ? ArmTrapSeconds[Side] + DeltaTime : 0.f;
		ArmTrapCooldown[Side] = FMath::Max(ArmTrapCooldown[Side] - DeltaTime, 0.f);
		if (ArmTrapSeconds[Side] >= AedirArmTrapSeconds && ArmTrapCooldown[Side] <= 0.f)
		{
			bRelease[Side] = true;
		}
	}
	// Both hands on one grip go back together, or the one left caught pulls the other in again.
	if (bBothHands && (bRelease[0] || bRelease[1]))
	{
		bRelease[0] = bRelease[1] = true;
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (!bRelease[Side] || (BodyControl && BodyControl->IsArmPosed(Side == 1)))
		{
			continue;
		}
		ArmTrapSeconds[Side] = 0.f;
		ArmTrapCooldown[Side] = AedirArmTrapCooldownSeconds;
		// Not put back at once, which is seen as a jump: its muscles, harder for a moment, pull it back to its pose.
		SetArmFree(Side, true);
		ArmFreeLeft[Side] = ArmFreeSeconds;
		UE_LOG(LogTemp, Log, TEXT("[ArmTrap] %s arm of %s let go to pull itself back: %.0f deg and %.0f cm off its pose, going %.0f cm/s and turning %.1f rad/s, %.2f s after it was let into its physics"), Side == 0 ? TEXT("left") : TEXT("right"), *GetNameSafe(CharacterOwner),
			Seen[Side].X, Seen[Side].Y, Seen[Side].Z, Seen[Side].W, SpawnAge);
	}
}

void UAedirBalanceComponent::UpdateJointGuard(float DeltaTime)
{
	// The elbows and the knees, which fold one way only. The joints of the physics give them room every way, so a blow, the
	// ground or a weapon caught on something can press one back over; the muscles, pulling to the pose by the shortest
	// way, can then hold it there. Measured each frame by the bones themselves, past its range it is turned back.
	const int32 Mode = CVarAedirJointGuard.GetValueOnGameThread();
	UAedirProceduralAnimInstance* Pose = BodyMesh ? Cast<UAedirProceduralAnimInstance>(BodyMesh->GetAnimInstance()) : nullptr;
	if (Mode == 0 || !BodyMesh || !Pose || DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	const UAedirStatsComponent* Stats = FindStats();
	const bool bLimp = bIsRagdoll || (Stats && (Stats->IsDead() || Stats->IsKnockedOut()));
	JointGuardLogTime = FMath::Max(JointGuardLogTime - DeltaTime, 0.f);
	static const FName Chains[4][3] = {
		{ TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l") },
		{ TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r") },
		{ TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l") },
		{ TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r") },
	};
	// Along the upper bone, and the lower one's way off that line, in the upper bone's frame.
	const auto Fold = [](const FTransform& Upper, const FVector& Joint, const FVector& End, FVector& OutAlong, FVector& OutLower)
	{
		OutAlong = Upper.InverseTransformVectorNoScale(Joint - Upper.GetLocation()).GetSafeNormal();
		OutLower = Upper.InverseTransformVectorNoScale(End - Joint).GetSafeNormal();
	};
	const UAedirWoundComponent* Wounds = GetOwner() ? GetOwner()->FindComponentByClass<UAedirWoundComponent>() : nullptr;
	for (int32 Limb = 0; Limb < 4; ++Limb)
	{
		const bool bArm = Limb < 2;
		// A limb broken at or above the joint, or cut off below it, has no range left to keep: it hangs as it falls.
		const EAedirLimb Which = Limb == 0 ? EAedirLimb::LeftArm : Limb == 1 ? EAedirLimb::RightArm : Limb == 2 ? EAedirLimb::LeftLeg : EAedirLimb::RightLeg;
		if (Wounds && (Wounds->GetBreakLevel(Which) >= 2 || Wounds->IsSevered(Chains[Limb][1]) || Wounds->IsSevered(Chains[Limb][2]) || Wounds->IsSevered(Chains[Limb][0])))
		{
			continue;
		}
		const int32 UpperIndex = BodyMesh->GetBoneIndex(Chains[Limb][0]);
		const int32 JointIndex = BodyMesh->GetBoneIndex(Chains[Limb][1]);
		const int32 EndIndex = BodyMesh->GetBoneIndex(Chains[Limb][2]);
		if (UpperIndex == INDEX_NONE || JointIndex == INDEX_NONE || EndIndex == INDEX_NONE)
		{
			continue;
		}
		// The way it folds: first as the skeleton is made (a little folded the right way), then, for an arm, learned from the
		// pose wherever the pose folds it well.
		if (JointFoldWay[Limb].IsNearlyZero() && BodyMesh->GetSkeletalMeshAsset())
		{
			const USkeletalMesh* Asset = BodyMesh->GetSkeletalMeshAsset();
			const FTransform RefUpper(Asset->GetComposedRefPoseMatrix(UpperIndex));
			FVector Along;
			FVector Lower;
			Fold(RefUpper, Asset->GetComposedRefPoseMatrix(JointIndex).GetOrigin(), Asset->GetComposedRefPoseMatrix(EndIndex).GetOrigin(), Along, Lower);
			const FVector Off = Lower - Along * FVector::DotProduct(Lower, Along);
			if (Off.Size() > 0.01)
			{
				JointFoldWay[Limb] = Off.GetSafeNormal();
			}
		}
		// An arm's pose turns the upper arm about its length as it likes, so the way its elbow folds in the upper arm's frame is
		// the pose's own of this frame wherever the pose folds it well, and the last such otherwise.
		if (bArm)
		{
			FVector Along;
			FVector Lower;
			Fold(Pose->GetPoseArmWorld(Limb, 0), Pose->GetPoseArmWorld(Limb, 1).GetLocation(), Pose->GetPoseArmWorld(Limb, 2).GetLocation(), Along, Lower);
			const FVector Off = Lower - Along * FVector::DotProduct(Lower, Along);
			if (FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(static_cast<float>(FVector::DotProduct(Along, Lower)), -1.f, 1.f))) >= JointGuardLearnFromDegrees && Off.SizeSquared() > KINDA_SMALL_NUMBER)
			{
				JointFoldWay[Limb] = Off.GetSafeNormal();
			}
		}
		FBodyInstance* UpperBody = BodyMesh->GetBodyInstance(Chains[Limb][0]);
		FBodyInstance* LowerBody = BodyMesh->GetBodyInstance(Chains[Limb][1]);
		if (JointFoldWay[Limb].IsNearlyZero() || !UpperBody || !LowerBody || !LowerBody->IsInstanceSimulatingPhysics() || bLimp)
		{
			continue;
		}
		const FTransform Upper = BodyMesh->GetBoneTransform(UpperIndex);
		const FVector JointAt = BodyMesh->GetBoneLocation(Chains[Limb][1]);
		const FVector EndAt = BodyMesh->GetBoneLocation(Chains[Limb][2]);
		FVector Along;
		FVector Lower;
		Fold(Upper, JointAt, EndAt, Along, Lower);
		const FVector Way = (JointFoldWay[Limb] - Along * FVector::DotProduct(JointFoldWay[Limb], Along)).GetSafeNormal();
		const FVector Side = FVector::CrossProduct(Along, Way);
		// How far the lower bone is turned forward along its fold (positive), back over it (negative), and to the side.
		const float Folded = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(FVector::DotProduct(Lower, Way)), static_cast<float>(FVector::DotProduct(Lower, Along))));
		const float Sideways = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(static_cast<float>(FVector::DotProduct(Lower, Side)), -1.f, 1.f)));
		const float Back = FMath::Max(-Folded - JointGuardBackDegrees, 0.f);
		// A knee does not bend to the side; an elbow's side is the upper arm's turn, which the shoulder may give it.
		const float Aside = bArm ? 0.f : FMath::Max(FMath::Abs(Sideways) - JointGuardSideDegrees, 0.f);
		UE_CLOG(Mode >= 3 && GFrameCounter % 60 == 0, LogAedir, Log, TEXT("[JointGuard] %s %s folds towards %s in the world, folded %.0f deg, %.0f to the side"), *GetNameSafe(GetOwner()), *Chains[Limb][1].ToString(),
			*GetOwner()->GetActorTransform().InverseTransformVectorNoScale(Upper.TransformVectorNoScale(Way)).ToCompactString(), Folded, Sideways);
		if (Back <= 0.f && Aside <= 0.f)
		{
			continue;
		}
		// Turned back: the lower bone is spun about the joint, relative to the upper one, towards its fold and in from the side.
		const FVector Toward = (Way * (Back > 0.f ? 1.0 : 0.0) - Side * (Aside > 0.f ? FMath::Sign(Sideways) : 0.0)).GetSafeNormal();
		const FVector AxisLocal = FVector::CrossProduct(Lower, Toward).GetSafeNormal();
		if (AxisLocal.IsNearlyZero())
		{
			continue;
		}
		const FVector Axis = Upper.TransformVectorNoScale(AxisLocal);
		const float Excess = FMath::Max(Back, Aside);
		const float Rate = FMath::DegreesToRadians(FMath::Min(Excess * JointGuardReturnDegPerDegree, JointGuardMaxReturnDeg));
		const FVector UpperSpin = UpperBody->GetUnrealWorldAngularVelocityInRadians();
		const FVector LowerSpin = LowerBody->GetUnrealWorldAngularVelocityInRadians();
		const float Going = static_cast<float>(FVector::DotProduct(LowerSpin - UpperSpin, Axis));
		if (Going < Rate)
		{
			LowerBody->SetAngularVelocityInRadians(LowerSpin + Axis * (Rate - Going), false);
		}
		// An arm's muscles pull harder to the pose for a moment, so it is held where it is put back.
		if (bArm && !(BodyControl && BodyControl->IsArmPosed(Limb == 1)))
		{
			if (ArmFreeLeft[Limb] <= 0.f)
			{
				SetArmFree(Limb, true);
			}
			ArmFreeLeft[Limb] = FMath::Max(ArmFreeLeft[Limb], JointGuardBoostSeconds);
		}
		UE_CLOG(Mode >= 2 && JointGuardLogTime <= 0.f, LogAedir, Log, TEXT("[JointGuard] %s %s folded %.0f deg, %.0f to the side: %.0f deg past its range, turned back at %.0f deg/s"),
			*GetNameSafe(GetOwner()), *Chains[Limb][1].ToString(), Folded, Sideways, Excess, FMath::RadiansToDegrees(Rate - FMath::Min(Going, Rate)));
		if (Mode >= 2 && JointGuardLogTime <= 0.f)
		{
			JointGuardLogTime = 0.1f;
		}
	}
}

void UAedirBalanceComponent::SetArmFree(int32 Side, bool bFree, bool bThrough)
{
	const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
	const TCHAR* const ArmBones[] = { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand") };
	// Through things only when let through on purpose; and made solid again however it ends.
	const bool bPass = bFree && bThrough;
	if (bPass != bArmFreeThrough[Side])
	{
		bArmFreeThrough[Side] = bPass;
		const ECollisionResponse Response = bPass ? ECR_Ignore : ECR_Block;
		for (const TCHAR* Part : ArmBones)
		{
			if (FBodyInstance* Body = BodyMesh ? BodyMesh->GetBodyInstance(FName(*FString::Printf(TEXT("%s%s"), Part, Suffix))) : nullptr)
			{
				Body->SetResponseToChannel(ECC_WorldStatic, Response);
				Body->SetResponseToChannel(ECC_WorldDynamic, Response);
				Body->SetResponseToChannel(ECC_PhysicsBody, Response);
			}
		}
	}
	if (BodyControl)
	{
		BodyControl->SetArmBoost(Side == 1, bFree);
	}
}

void UAedirBalanceComponent::LetArmThrough(int32 Side, float Seconds)
{
	if (Side < 0 || Side > 1)
	{
		return;
	}
	SetArmFree(Side, true, true);
	ArmFreeLeft[Side] = FMath::Max(ArmFreeLeft[Side], Seconds);
}

bool UAedirBalanceComponent::IsArmAgainstSomething(int32 Side) const
{
	// A little round the hand and the middle of the forearm: anything there but this body and the things it holds.
	const UWorld* World = GetWorld();
	if (!World || !BodyMesh)
	{
		return false;
	}
	const TCHAR* Suffix = Side == 0 ? TEXT("_l") : TEXT("_r");
	const FVector Hand = BodyMesh->GetBoneLocation(FName(*FString::Printf(TEXT("hand%s"), Suffix)));
	const FVector Elbow = BodyMesh->GetBoneLocation(FName(*FString::Printf(TEXT("lowerarm%s"), Suffix)));
	FCollisionQueryParams Params(SCENE_QUERY_STAT(AedirArmAgainst), false, GetOwner());
	if (const AAedirCreature* Self = Cast<AAedirCreature>(GetOwner()); Self && Self->Interaction)
	{
		for (const EAedirHand Held : { EAedirHand::Left, EAedirHand::Right })
		{
			Params.AddIgnoredActor(Self->Interaction->GetHeldItem(Held));
		}
	}
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_PhysicsBody);
	Objects.AddObjectTypesToQuery(AAedirItemActor::HeldWeaponChannel);
	const FCollisionShape Round = FCollisionShape::MakeSphere(ArmAgainstReachCm);
	for (const FVector& At : { Hand, (Hand + Elbow) * 0.5 })
	{
		if (World->OverlapAnyTestByObjectType(At, FQuat::Identity, Objects, Round, Params))
		{
			return true;
		}
	}
	// Its blade stopped against something holds the arm off too: the arm goes on pushing it, and is not let go to pull back.
	// Both hands on one grip share the blade.
	if (const AAedirCreature* Self = Cast<AAedirCreature>(GetOwner()); Self && Self->Interaction)
	{
		for (const EAedirHand HeldHand : { EAedirHand::Left, EAedirHand::Right })
		{
			const AAedirItemActor* Held = Self->Interaction->GetHeldItem(HeldHand);
			const float Length = Held ? Held->GetWeaponLength() : 0.f;
			if (!Held || Length <= 1.f)
			{
				continue;
			}
			const FVector Along = Held->GetActorForwardVector();
			const FVector From = Held->GetGripWorld() + Along * (Length * FMath::Clamp(HeldAgainstFromShare, 0.f, 1.f));
			const FVector To = Held->GetGripWorld() + Along * Length;
			const float HalfLength = static_cast<float>(FVector::Dist(From, To)) * 0.5f;
			if (HalfLength <= 0.f)
			{
				continue;
			}
			// A capsule along the blade: its length runs up its own Z.
			const FQuat Lying = FRotationMatrix::MakeFromZ(Along).ToQuat();
			if (World->OverlapAnyTestByObjectType((From + To) * 0.5, Lying, Objects, FCollisionShape::MakeCapsule(HeldAgainstReachCm, HalfLength + HeldAgainstReachCm), Params))
			{
				return true;
			}
		}
	}
	return false;
}

void UAedirBalanceComponent::LetBodyThrough(float Seconds)
{
	SetBodyThrough(true);
	BodyThroughLeft = FMath::Max(BodyThroughLeft, Seconds);
}

void UAedirBalanceComponent::SetBodyThrough(bool bThrough)
{
	if (BodyControl)
	{
		BodyControl->SetPassable(bThrough);
	}
}

void UAedirBalanceComponent::UpdateArmFree(float DeltaTime)
{
	if (BodyThroughLeft > 0.f)
	{
		BodyThroughLeft -= DeltaTime;
		if (BodyThroughLeft <= 0.f)
		{
			SetBodyThrough(false);
		}
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		if (ArmFreeLeft[Side] > 0.f)
		{
			ArmFreeLeft[Side] -= DeltaTime;
			if (ArmFreeLeft[Side] <= 0.f)
			{
				SetArmFree(Side, false);
			}
		}
	}
}

void UAedirBalanceComponent::UpdateMotors(float DeltaTime, bool bForce)
{
	if (!MotorComponent)
	{
		return;
	}

	const bool bWasFlinching = Flinch > 0.f;
	Flinch = FMath::Max(Flinch - DeltaTime / HitFlinchSeconds, 0.f);
	MotorUpdateTimer -= DeltaTime;
	// The arm tuning changed from the console: everything is applied again.
	const FVector ArmTuning(CVarAedirArmHold.GetValueOnGameThread(), CVarAedirGrippedArmShare.GetValueOnGameThread(), CVarAedirArmDamping.GetValueOnGameThread());
	if (ArmTuning != AppliedArmTuning)
	{
		AppliedArmTuning = ArmTuning;
		bForce = true;
	}
	if (!bForce && MotorUpdateTimer > 0.f)
	{
		return;
	}
	MotorUpdateTimer = IsGettingUp() || bWasFlinching ? HitFlinchMotorInterval : 0.2f;

	const UAedirStatsComponent* Stats = FindStats();
	const float StaminaFraction = Stats ? FMath::Clamp(Stats->GetStaminaFraction(), 0.f, 1.f) : 1.f;
	const UAedirCombatComponent* Combat = CharacterOwner ? CharacterOwner->FindComponentByClass<UAedirCombatComponent>() : nullptr;

	float Common = FMath::Lerp(0.35f, 1.f, StaminaFraction) * (1.f - 0.6f * GetDazeFactor());
	if (StaggerSeconds > 0.f)
	{
		Common *= 0.7f;
	}
	// Just struck, the body gives to the blow and finds its strength again over a moment; the arms keep theirs, and go on
	// with what they were doing while the trunk gives.
	const float FlinchGive = 1.f - HitFlinchMaxSlack * FMath::SmoothStep(0.f, 1.f, Flinch);
	const bool bFlinchArmsKeep = !bIsRagdoll && FlinchGive > KINDA_SMALL_NUMBER;
	Common *= FlinchGive;
	// Coming up off the ground the limbs are still heavy and find their strength as the body rises.
	Common *= FMath::Lerp(1.f, GetUpMuscleShare, GetGetUpShare());
	// A limp body tenses gradually as it starts to move, instead of being snapped into the first pose of getting up.
	if (IsGettingUp())
	{
		Common *= FMath::Max(FMath::SmoothStep(0.f, AedirGetUpTenseSeconds, GetUpTotal - GetUpLeft), RagdollMotorShare);
	}
	// Fallen but alive and awake, the body keeps some tone: it goes down bending at the knees and hips and catching itself
	// on its arms, not as a log. Dead or senseless it is slack.
	if (Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut()))
	{
		Common = RagdollMotorShare;
	}
	else if (bIsRagdoll)
	{
		const float Loose = GetFallLoose();
		Common = FMath::Max(FMath::Lerp(RagdollMotorShare, AedirLivingFallMotorShare * Loose, GetWakeStrength()), FMath::Lerp(DownAwakeMotorShare * Loose, 1.f, FMath::SmoothStep(0.f, 1.f, HoistTense)) * FMath::Lerp(TiredStrengthShare, 1.f, StaminaFraction) * (1.f - 0.6f * GetDazeFactor()) * GetWakeStrength());
	}

	float Strength[5];
	Strength[0] = Common;
	const float ArmCommon = bFlinchArmsKeep && !(Stats && (Stats->IsDead() || Stats->IsDying() || Stats->IsKnockedOut())) ? Common / FlinchGive : Common;
	Strength[1] = ArmCommon * (1.f - 0.75f * (Combat ? Combat->GetLimbInjury(EAedirLimb::LeftArm) : 0.f));
	Strength[2] = ArmCommon * (1.f - 0.75f * (Combat ? Combat->GetLimbInjury(EAedirLimb::RightArm) : 0.f));
	Strength[3] = Common * (1.f - 0.75f * (Combat ? Combat->GetLimbInjury(EAedirLimb::LeftLeg) : 0.f));
	Strength[4] = Common * (1.f - 0.75f * (Combat ? Combat->GetLimbInjury(EAedirLimb::RightLeg) : 0.f));
	// A hand held onto a weapon by the grip follows the weapon; its arm only keeps a little of its own will.
	if (Combat && Combat->GetGripJointForce() >= 0.f && !bIsRagdoll)
	{
		Strength[Combat->GetGripHand() == EAedirHand::Left ? 2 : 1] *= CVarAedirGrippedArmShare.GetValueOnGameThread();
	}

	for (int32 GroupIndex = 0; GroupIndex < 5; ++GroupIndex)
	{
		if (bForce || FMath::Abs(Strength[GroupIndex] - AppliedMotorStrength[GroupIndex]) > 0.04f)
		{
			ApplyMotorGroup(GroupIndex, Strength[GroupIndex]);
		}
	}
}

void UAedirBalanceComponent::UpdateLegBlend(float DeltaTime)
{
	if (!BodyMesh)
	{
		return;
	}

	// The whole body is physical, held to the pose by its muscles.
	LegPhysicsBlend = 1.f;
	ArmPhysicsBlend = 1.f;
	for (int32 GroupIndex = 0; GroupIndex < UE_ARRAY_COUNT(MotorGroupBones); ++GroupIndex)
	{
		for (const FName& BoneName : MotorGroupBones[GroupIndex])
		{
			if (FBodyInstance* Body = BodyMesh->GetBodyInstance(BoneName))
			{
				Body->PhysicsBlendWeight = 1.f;
			}
		}
	}
}

void UAedirBalanceComponent::ApplyMotorGroup(int32 GroupIndex, float Strength)
{
	if (!MotorComponent || GroupIndex < 0 || GroupIndex >= 5)
	{
		return;
	}

	AppliedMotorStrength[GroupIndex] = Strength;

	// A loose body only keeps a faint memory of the pose at its joints. A living one is pulled to where the pose is in the world, as hard as its muscles can.
	const UAedirStatsComponent* Stats = FindStats();
	const bool bLoose = bIsRagdoll || (Stats && Stats->IsDead());

	// Muscles that hold a pose loosely enough for weight, momentum and blows to show: the legs firm to stand on, the trunk
	// and the head give, the arms most of all.
	const bool bArm = GroupIndex == 1 || GroupIndex == 2;
	const bool bLeg = GroupIndex == 3 || GroupIndex == 4;
	const float Hold = bLoose ? 1.f : bArm ? CVarAedirArmHold.GetValueOnGameThread() : bLeg ? 1.f : BalanceTrunkMuscleShare;
	for (const FName& BoneName : MotorGroupBones[GroupIndex])
	{
		const FAedirBoneMotor& Motor = GetBoneMotor(BoneName);
		FPhysicalAnimationData Data;
		// With physical hips every part is held by its joint to the part above it, so the body moves as one chain.
		Data.bIsLocalSimulation = bLoose || bHipJointActive;
		Data.OrientationStrength = Motor.OrientationStrength * Strength * FMath::Sqrt(Hold);
		Data.AngularVelocityStrength = Motor.AngularVelocityStrength * Strength * (GroupIndex == 1 || GroupIndex == 2 ? CVarAedirArmDamping.GetValueOnGameThread() : 1.f);
		Data.PositionStrength = bLoose ? 0.f : Motor.PositionStrength * Strength * Hold;
		Data.VelocityStrength = bLoose ? 0.f : Motor.VelocityStrength * Strength * (GroupIndex == 1 || GroupIndex == 2 ? CVarAedirArmDamping.GetValueOnGameThread() : 1.f);
		Data.MaxLinearForce = Motor.MaxLinearForce;
		Data.MaxAngularForce = Motor.MaxAngularForce;
		MotorComponent->ApplyPhysicalAnimationSettings(BoneName, Data);
	}
}

float UAedirBalanceComponent::GetFallLoose() const
{
	const UWorld* World = GetWorld();
	if (!bIsRagdoll || bHoisting || IsGettingUp() || !World)
	{
		return 1.f;
	}
	const float Since = static_cast<float>(World->GetTimeSeconds() - RagdollStartTime) - FallLooseSeconds;
	const float Back = Since <= 0.f ? 0.f : FMath::SmoothStep(0.f, 1.f, Since / FMath::Max(FallLooseReturnSeconds, 0.01f));
	return FMath::Lerp(FMath::Clamp(FallLooseShare, 0.f, 1.f), 1.f, Back);
}
