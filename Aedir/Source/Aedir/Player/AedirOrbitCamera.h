#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Camera/CameraTypes.h"
#include "CollisionQueryParams.h"
#include "AedirOrbitCamera.generated.h"

// Z: the photo camera, a free one. The world stops on the frame Z was pressed in (playing alone: the game is paused, so
// physics, bodies, cloth, hair, drops, particles, rain and the AI all stand still), and the view comes off its place behind
// the body and flies: the mouse looks, W S A D go where it looks and across, Space or E up, Ctrl or Q down, Shift faster, the
// wheel sets the speed. It starts exactly where the view was, goes no farther from the body than MaxDistanceCm, and slides
// along the ground and walls, never through. Z again lets the world go on from that same frame and eases the view back to
// the body's own, round the body and never at once. The camera and its input go on while the game is paused, by real time.
UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirOrbitCameraComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirOrbitCameraComponent();

	// Z: lets the view fly free, or sends it back to the body.
	void Toggle();

	// Up, or still easing back to the body's view.
	bool IsOrbitWanted() const { return bWanted; }
	bool IsShown() const { return BlendShare > 0.f; }

	// The mouse, in the units the player's look takes (sensitivity already applied): turns the view.
	void AddTurn(float YawInput, float PitchInput);
	// The wheel, in notches: forward flies faster.
	void AddSpeed(float Notches);

	// Takes the body's own view as the game worked it out and puts the free one over it, wholly while it flies and less and less on the way home.
	void ApplyToView(FMinimalViewInfo& InOutView);

	// Degrees the view turns for one unit of the mouse.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="0.1"))
	float DegreesPerInput = 2.5f;

	// How far the view may look up (positive) and down (negative), in degrees.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera")
	FVector2D PitchMinMax = FVector2D(-89.0, 89.0);

	// The farthest the view may fly from the body, in cm (from PivotBoneName raised by PivotRaiseCm). Kept short, so the
	// camera cannot be sent off to look round corners and over hills for what the body itself could not see.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="50"))
	float MaxDistanceCm = 400.f;

	// How fast it flies (cm/s), the bounds the wheel moves that within, what one notch multiplies it by, and Shift.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="1"))
	float FlySpeedCm = 200.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera")
	FVector2D FlySpeedMinMaxCm = FVector2D(25.0, 800.0);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="1.01"))
	float WheelSpeedScale = 1.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="1"))
	float FastScale = 2.5f;

	// How quickly the view turns after the mouse and picks up or loses speed (the larger, the closer it follows).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="0.5"))
	float TurnFollowSpeed = 18.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="0.5"))
	float MoveFollowSpeed = 10.f;

	// The bone its distance is measured from and it goes home round, raised by PivotRaiseCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera")
	FName PivotBoneName = TEXT("spine_03");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera")
	float PivotRaiseCm = 10.f;

	// Seconds the view takes back to the body's own.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="0.05"))
	float BlendOutSeconds = 0.9f;

	// Kept this far off walls and the ground, in cm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="1"))
	float WallProbeRadiusCm = 12.f;

	// The world stops while the orbit is up (playing alone only); off, the game runs on under it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera")
	bool bFreezeWorld = true;

	// While the orbit is out, every other creature the body's own eyes cannot see is left out of the picture (it, what it
	// carries and what hangs on it): seen from the eye bone, within SightFieldDegrees across round where the body looks,
	// with a clear line to at least one of SightPointBones, or nearer than SightNearCm (felt, if not seen).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera")
	bool bHideUnseen = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera")
	FName EyeBoneName = TEXT("head");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="10", ClampMax="360"))
	float SightFieldDegrees = 200.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera")
	TArray<FName> SightPointBones = { TEXT("head"), TEXT("spine_03"), TEXT("pelvis") };
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="0"))
	float SightNearCm = 80.f;
	// How often a second the eyes are asked (real time), and how long one must have been out of sight before it is left
	// out, so it does not flicker on the edge of sight. Seen again, it is back at once.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="1", ClampMax="60"))
	float SightChecksPerSecond = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|OrbitCamera", meta=(ClampMin="0"))
	float HideAfterSeconds = 0.3f;

	// Whether this creature is left out of the picture now, unseen by the body's own eyes (never while the orbit is home).
	bool IsLeftOut(const AActor* Creature) const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	// The orbit as a place round the pivot: the way the view looks at the pivot, how far off it is, and how far its aim
	// is turned off the pivot.
	struct FOrbitPlace
	{
		FRotator Aim = FRotator::ZeroRotator;
		double DistanceCm = 0.0;
		FRotator AimOff = FRotator::ZeroRotator;
	};

	FVector FindPivot() const;
	FOrbitPlace PlaceOf(const FVector& Location, const FRotator& Rotation, const FVector& Pivot) const;
	FVector LocationOf(const FOrbitPlace& Place, const FVector& Pivot) const;
	// The way the keys send it now, across its look and up (each -1 to 1), and whether Shift is held.
	FVector WantedFlight(bool& bOutFast) const;
	// From one place towards another, sliding along what stands in the way; with bGroundOnly only the ground does.
	FVector GlideTo(const FVector& From, const FVector& To, bool bGroundOnly) const;
	void SetFrozen(bool bFrozen);
	// How far the bone and the cloth point that moved most have gone since this was last asked (cm), and whose they are.
	void MeasureMoved(float& OutBoneCm, float& OutClothCm, FString& OutWho);
	bool EyesSee(const class ACharacter* Other, const FVector& Eye, const FVector& LookWay, const FCollisionQueryParams& BaseParams, FString* OutWhy) const;
	void UpdateUnseen(float Dt);
	void ShowAll();
	class APlayerController* GetViewController() const;

	bool bWanted = false;
	// Set when the view is let go: it starts flying from what is shown.
	bool bStartFromView = false;
	// 0 the body's own view, 1 the free one; eased by SmoothStep on the way home.
	float BlendShare = 0.f;
	// The pause is this camera's own, to be lifted by it alone.
	bool bPausedWorld = false;
	// What the world said of the view moving while paused, put back with the pause lifted.
	bool bCameraMovedWhenPaused = false;
	int32 FramesSinceResume = 12;
	// The frame Z was pressed in is still played to its end; only from the first still one is the stillness measured.
	bool bMeasureStill = false;
	uint64 PauseFrame = 0;
	// Only for the log: where every bone and cloth point of the creatures near was when last asked.
	TMap<TWeakObjectPtr<class USkeletalMeshComponent>, TArray<FVector>> LastBonePlaces;
	TMap<TWeakObjectPtr<class USkeletalMeshComponent>, TArray<FVector>> LastClothPlaces;

	FVector Location = FVector::ZeroVector;
	FVector Velocity = FVector::ZeroVector;
	FRotator Look = FRotator::ZeroRotator;
	FRotator TargetLook = FRotator::ZeroRotator;
	// The way round from the body's view to the free one, kept from one frame to the next on the way home.
	FRotator AimWay = FRotator::ZeroRotator;
	FRotator OffWay = FRotator::ZeroRotator;

	uint64 LastViewFrame = 0;
	FRotator LastShownRotation = FRotator::ZeroRotator;
	FVector LastShownLocation = FVector::ZeroVector;

	// When each creature was last seen (real seconds), the creatures left out now and every actor hidden for them in this
	// player's view, to be given back exactly.
	TMap<TWeakObjectPtr<AActor>, double> LastSeenSeconds;
	TSet<TWeakObjectPtr<AActor>> LeftOut;
	TArray<TWeakObjectPtr<AActor>> HiddenActors;
	float SightClock = 0.f;
	bool bSightStarted = false;
};
