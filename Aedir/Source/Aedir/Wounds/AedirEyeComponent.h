#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Wounds/AedirWoundTypes.h"
#include "AedirEyeComponent.generated.h"

class UMaterialInstanceDynamic;
class UPostProcessComponent;
class USkeletalMeshComponent;

// What one eye has from the wounds on it now.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirEyeState
{
	GENERATED_BODY()

	// How red its sight is with blood, 0 clear to 1.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Eyes")
	float Blood = 0.f;

	// Cut or crushed past seeing, until the wound that did it heals.
	UPROPERTY(BlueprintReadOnly, Category="Aedir|Eyes")
	bool bDestroyed = false;
};

// The eyes, read from the wounds on the face: a cut or stab at an eye bleeds into it and reddens its half of the view; one
// cut deep, stabbed or crushed blurs its half past seeing anything in it, after which the other eye's sight widens over the whole view but cannot
// judge how far things are; both gone, the view is black, and after a while the body comes to sense itself and the ground
// right round it, grey, and nothing further. Drawn by one post-process pass on the view of the one playing this body, under
// the interface, which is drawn after it.
UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirEyeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirEyeComponent();

	UFUNCTION(BlueprintPure, Category="Aedir|Eyes")
	FAedirEyeState GetEye(bool bLeft) const { return Eyes[bLeft ? 0 : 1]; }

	UFUNCTION(BlueprintPure, Category="Aedir|Eyes")
	bool IsBlind() const { return Eyes[0].bDestroyed && Eyes[1].bDestroyed; }

	// Where the eye is on the body now, in the world. False when the body has no head.
	bool GetEyeLocation(bool bLeft, FVector& OutLocation) const;

	// Which eye of this body a place in the world is at, 0 the left, 1 the right, INDEX_NONE neither (further than
	// EyeReachCm from both); by the body's own eyes, or the defaults when it has none.
	static int32 FindEyeAt(const AActor* Body, const FVector& WorldLocation);

	// Told by the body's wounds: a place blows have landed on again and again has come this far.
	void OnCrushReached(FName Bone, const FVector& WorldLocation, EAedirCrush Stage);

	// Sight back: the wounds on the eyes until now no longer count (they stay on the face as they are).
	void HealEyes();

	// Reads the wounds again at once rather than at the next look.
	void Refresh();

	// The eyes and the view as they are now, in a line.
	FString Describe() const;

	// A wound counts for an eye when it lies within this of it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes", meta=(ClampMin="0.5", Units="cm"))
	float EyeReachCm = 4.5f;

	// The eyes' bones, looked for on the face and then the body; a body without them has its eyes this far from the head
	// bone (forward, out to the side, up, in the body's frame).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes")
	FName LeftEyeBone = TEXT("FACIAL_L_Eye");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes")
	FName RightEyeBone = TEXT("FACIAL_R_Eye");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes")
	FName HeadBone = TEXT("head");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes")
	FVector EyeOffsetFromHead = FVector(9.f, 3.2f, 7.f);

	// How red a bleeding eye's half goes, from the lightest cut to the worst; it stays so while the wound bleeds (its clot
	// time times BloodClotScale), then clears over BloodFadeSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes")
	FVector2D BloodMinMax = FVector2D(0.45f, 0.8f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes", meta=(ClampMin="0"))
	float BloodClotScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes", meta=(ClampMin="0", Units="s"))
	float BloodFadeSeconds = 20.f;

	// What puts an eye out: a cut this far into the muscle (0 the skin, 1 to the bone) or to the bone, a stab this bad, or
	// blows landing on it again and again until it is crushed (DestroyCrush). It stays out for the wound's healing time times
	// DestroyedHealScale.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes", meta=(ClampMin="0", ClampMax="1"))
	float DestroyCutDeepShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes", meta=(ClampMin="0", ClampMax="1"))
	float DestroyPunctureSeverity = 0.35f;

	// The crush at least that puts an eye out, as the wound component tells it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes")
	EAedirCrush DestroyCrush = EAedirCrush::FleshCrushed;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes", meta=(ClampMin="0"))
	float DestroyedHealScale = 1.f;

	// How often the wounds are read.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes", meta=(ClampMin="0.02", Units="s"))
	float ReadSeconds = 0.1f;

	// One eye put out: its half stays blurred this long, then the other's sight widens over the whole view in WidenSeconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0", Units="s"))
	float HalfBlurSeconds = 1.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0.05", Units="s"))
	float WidenSeconds = 2.5f;

	// Blind: all black this long, then over BlindAdaptSeconds the body comes to sense itself.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0", Units="s"))
	float BlindDarkSeconds = 10.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0.05", Units="s"))
	float BlindAdaptSeconds = 5.f;

	// The sensed reach round the body, from this bone: all of it within the first of the pair, none past the second; and how
	// bright the grey of it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen")
	FName SelfSightBone = TEXT("spine_03");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen")
	FVector2D SelfSightRadiusMinMax = FVector2D(90.f, 160.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0"))
	float SelfSightGain = 1.f;

	// The blood's colour: the picture is multiplied by RedTint and lifted by RedLift in red, at full redness; a red half
	// fades into the other over RedSoftness of the screen's width either side of the middle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen")
	FLinearColor RedTint = FLinearColor(1.f, 0.3f, 0.25f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0", ClampMax="1"))
	float RedLift = 0.05f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0.01", ClampMax="0.5"))
	float RedSoftness = 0.22f;

	// The lost eye's half is blurred over this far, a share of the screen's width: shapes melt into patches of colour and
	// nothing in it can be made out.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0", ClampMax="0.15"))
	float LostBlurShare = 0.045f;

	// The blurred half fades into the seeing one over this share of the screen's width, about the middle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0.01", ClampMax="1"))
	float LostSeamShare = 0.35f;

	// One eye's sight cannot judge distance: everything is seen twice, the two pictures apart by up to DoubleImageShare of
	// the screen, the more the further a thing is from a distance that wanders round FocusDistanceCm at FocusDriftSpeed
	// (radians a second), so near and far shift against each other.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0", ClampMax="0.1"))
	float DoubleImageShare = 0.012f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="10", Units="cm"))
	float FocusDistanceCm = 400.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen", meta=(ClampMin="0"))
	float FocusDriftSpeed = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Eyes|Screen")
	FSoftObjectPath ScreenMaterial = FSoftObjectPath(TEXT("/Game/Aedir/PostProcess/M_AedirEyeSight.M_AedirEyeSight"));

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	USkeletalMeshComponent* GetBodyMesh() const;
	double GetWoundTime() const;
	void ReadWounds();
	bool IsLocalView() const;
	void UpdateView(float DeltaTime);
	bool EnsureScreen();

	FAedirEyeState Eyes[2];
	// Server time each eye was last crushed out, below 0 when never.
	double CrushedAt[2] = { -1.0, -1.0 };
	FDelegateHandle CrushHandle;
	float ReadTimer = 0.f;
	// Wounds opened before this (wound time) no longer count for the eyes.
	double HealedBefore = -1.0;

	// How long each eye has been out, and the body blind, in game seconds.
	float OutSeconds[2] = { 0.f, 0.f };
	float BlindSeconds = 0.f;

	// The view's settings last set, and last logged.
	float ShownRed[2] = { 0.f, 0.f };
	float ShownLost[2] = { 0.f, 0.f };
	float ShownBreak = 0.f;
	float ShownBlind = 0.f;
	float ShownSelf = 0.f;
	float LoggedRed[2] = { 0.f, 0.f };
	float LoggedLost[2] = { 0.f, 0.f };
	float LoggedBreak = 0.f;
	float LoggedBlind = 0.f;
	float LoggedSelf = 0.f;
	float LogTimer = 0.f;
	bool bScreenMissing = false;

	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> Screen;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ScreenInstance;
};
