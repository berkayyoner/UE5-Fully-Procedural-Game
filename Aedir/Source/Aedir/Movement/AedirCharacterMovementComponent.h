#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "AedirCharacterMovementComponent.generated.h"

class FNetworkPredictionData_Client;
class UAedirFootstepComponent;
class UAedirStatsComponent;

UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UAedirCharacterMovementComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float WalkSpeed = 100.f;

	// On a broken leg the body hobbles: this share of its speed, and no faster than a walk.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float BrokenLegSpeedShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float RunSpeedMultiplier = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float CrouchSpeedMultiplier = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float ForwardSpeedMultiplier = 1.f;

	// Going any way but straight ahead of where the body faces is slower: full speed up to ForwardFullArcDegrees off the
	// facing, the diagonal share at 45 degrees, the side share at 90 and the back share straight behind, eased between.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", ClampMax="45"))
	float ForwardFullArcDegrees = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", ClampMax="1"))
	float DiagonalSpeedMultiplier = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float SideSpeedMultiplier = 0.65f;

	// How much of that slowing the speeding up takes too (1: getting up to speed sideways is as much slower).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", ClampMax="1"))
	float DirectionalAccelerationShare = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float BackSpeedMultiplier = 0.55f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float FightStanceSpeedMultiplier = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float MinStaminaToRun = 5.f;

	// Run out of breath (below MinStaminaToRun), the body cannot run again until its stamina is back to this share of the
	// most it has: run dry, it caught a few points of breath and ran on, so it never tired.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", ClampMax="1"))
	float RunAgainStaminaShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float RunStaminaPerSecond = 16.f;

	// Athletics gained per second of running.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Aedir|Movement")
	float RunAthleticsPerSecond = 0.0015f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float JumpStaminaCost = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float MinStaminaToJump = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float MaxCarrySlowdown = 0.45f;

	// What the hands hold (weapons and carried objects) slows a run on top of the whole load: nothing up to
	// HandLoadRunSlowKgMin, falling to HandLoadRunSpeedShareAtMax of the run speed at HandLoadRunSlowKgMax and beyond.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", Units="kg"))
	float HandLoadRunSlowKgMin = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", Units="kg"))
	float HandLoadRunSlowKgMax = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", ClampMax="1"))
	float HandLoadRunSpeedShareAtMax = 0.5f;

	// Shape of the fall between the two weights: 1 is even, below 1 the first kilos tell more (a two-handed sword
	// clearly, a dagger barely).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0.1", ClampMax="3"))
	float HandLoadRunSlowExponent = 0.85f;

	// The share of that slowdown a walk (not running) still feels.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", ClampMax="1"))
	float HandLoadWalkSlowShare = 0.15f;

	// The speed share the hands' load leaves now (1 with empty hands), running or walking as the body moves now.
	UFUNCTION(BlueprintPure, Category="Aedir|Movement")
	float GetHandLoadSpeedMultiplier() const;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Aedir|Movement")
	bool bWantsToRun = false;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Aedir|Movement")
	bool bWantsFightStance = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float RotationRateMoving = 360.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float BodyLagYawMoving = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float MaxBodyHeadYawWhileMoving = 60.f;

	// Standing still, how far the look may go round from the body before the feet step round after it (degrees): up to
	// this the head and trunk alone take the look however long it stays there, past it they cannot follow and the feet
	// step round at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", ClampMax="180", Units="Degrees"))
	float StandingTurnYaw = 90.f;

	// A turn in place ends once the body is within this many degrees of the look.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0", Units="Degrees"))
	float StandingTurnFinishYaw = 5.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float TurnInPlaceRate = 130.f;

	// Turning in place, how fast the turn rate may grow and fall (degrees per second squared), so the body gathers the
	// turn as the feet step round rather than wrenching the hips at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="1"))
	float TurnInPlaceAcceleration = 360.f;

	// Largest change of the body turn rate in degrees per second squared while moving.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float BodyTurnAcceleration = 900.f;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Aedir|Movement")
	bool bTurningInPlace = false;

	float BodyYawRate = 0.f;


	// Speed left on the steepest walkable slope, going up and going down.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float SlopeUpSpeedScale = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float SlopeDownSpeedScale = 0.72f;

	// Set by the gait while the feet find stairs.
	void SetStairSpeedScale(float Scale) { StairSpeedScale = Scale; }

	// Seconds the body crouches down before the legs push off.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement")
	float JumpWindupSeconds = 0.5f;

	// Starts the crouch before a jump; the jump itself fires when the wind-up ends. Returns false when a jump cannot start now.
	// With the key still held it goes down but does not push off until ReleaseJumpWindup.
	bool BeginJumpWindup(bool bKeyHeld = false);

	// The key came up: the jump goes on, as if it had not been waited for. Returns false when none was waiting.
	bool ReleaseJumpWindup();

	// A jump waiting for its key is given up: the body eases back out of the dip, over this long (s).
	void CancelJumpWindup();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="0.05", Units="s"))
	float JumpWindupEaseBackSeconds = 1.f;

	// 0 when no jump is winding up, rising to 1 at the push-off.
	float GetJumpWindupAlpha() const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	// The steep side of a low stone is walked on too, while LowThingCm is set: one no higher than that over the feet, looked
	// at LowThingLookCm further in, on a side no steeper than LowThingMostSlopeDegrees.
	virtual bool IsWalkable(const FHitResult& Hit) const override;
	// Set by the gait (aedir.StepOver); 0: only ordinary slopes are walked on.
	float LowThingCm = 0.f;
	// What was met there is no higher than LowThingCm over the feet: it is stepped onto, not run into. Never while that is 0.
	bool IsLowThing(const FHitResult& Hit) const;
	// Dev (aedir.StepOverLog 1): says why the capsule did not go up a step.
	bool bLogStepRefused = false;
	virtual bool StepUp(const FVector& GravDir, const FVector& Delta, const FHitResult& Hit, FStepDownResult* OutStepDownResult = nullptr) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="5", Units="cm"))
	float LowThingLookCm = 45.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement", meta=(ClampMin="45", ClampMax="88", Units="deg"))
	float LowThingMostSlopeDegrees = 80.f;

	double NextStepRefusedLog = 0.0;

	virtual void PhysicsRotation(float DeltaTime) override;
	virtual float GetMaxSpeed() const override;
	virtual float GetMaxAcceleration() const override;
	virtual bool DoJump(bool bReplayingMoves, float DeltaTime) override;
	virtual void UpdateFromCompressedFlags(uint8 Flags) override;
	virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
	virtual void HandleImpact(const FHitResult& Hit, float TimeSlice = 0.f, const FVector& MoveDelta = FVector::ZeroVector) override;

	// Running into a wall or anything fixed knocks dust off it by the body's energy into it: none below the first number
	// (J), the most from the second; a walk into it is too gentle to puff.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement|Fx")
	FVector2D BumpDustJoulesMinMax = FVector2D(90.f, 350.f);

	// The weight the body brings into the wall, for that energy.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Movement|Fx", meta=(ClampMin="0", Units="kg"))
	float BumpDustBodyKg = 70.f;

	UFUNCTION(BlueprintCallable, Category="Aedir|Movement")
	void SetWantsToRun(bool bNewWantsToRun);
	// The share of RunStaminaPerSecond a run costs now (less for one running for its life).
	void SetRunStaminaShare(float Share) { RunStaminaShare = FMath::Clamp(Share, 0.f, 1.f); }
	float RunStaminaShare = 1.f;
	// Run out of breath and not yet back to RunAgainStaminaShare of it.
	bool bOutOfBreath = false;
	double NextRunLogTime = 0.0;

	UFUNCTION(BlueprintCallable, Category="Aedir|Movement")
	void SetWantsFightStance(bool bNewWantsFightStance);

	UFUNCTION(BlueprintPure, Category="Aedir|Movement")
	bool CanRunNow() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Movement")
	bool IsRunningNow() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Movement")
	bool IsTurningInPlace() const;

	UFUNCTION(BlueprintPure, Category="Aedir|Movement")
	float GetYawDeltaToControl() const;

	// The top speed's share for going this way on the ground (world direction), against going straight ahead: 1 ahead, less to the side and back.
	float GetDirectionalSpeedShare(const FVector& Direction) const;

private:
	UAedirStatsComponent* GetOwnerStats() const;
	UAedirFootstepComponent* GetOwnerFootsteps() const;
	float GetCarryRatio() const;
	float GetDirectionalSpeedMultiplier() const;
	float GetDirectionalMultiplierFor(const FVector& MoveDirection) const;
	void SetBodyYaw(float NewYaw);
	void UpdateSurfaceFriction();

	float StairSpeedScale = 1.f;
	float JumpWindupRemaining = 0.f;
	bool bJumpWindupFired = false;
	bool bJumpWindupHeld = false;
	// How fast a given-up wind-up eases back (its seconds per second); 0 when none does.
	float JumpWindupEaseBack = 0.f;
	float BaseGroundFriction = 8.f;
	float BaseBrakingDecelerationWalking = 1400.f;
	float BaseMaxAcceleration = 1400.f;
};
