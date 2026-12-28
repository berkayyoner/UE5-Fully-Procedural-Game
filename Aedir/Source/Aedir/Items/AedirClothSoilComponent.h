#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AedirClothSoilComponent.generated.h"

class UMaterialInstanceDynamic;
class USkeletalMeshComponent;

// Where on the body the dirt lies, as the clothing materials read it (cloth_soil.py).
enum class EAedirSoilRegion : uint8
{
	KneeL,
	KneeR,
	Seat,
	Hem,
	Front,
	Back,
	Left,
	Right,
	Count
};

// The wet and the dirt of what a creature wears. Rain wets it where no roof is overhead, water soaks it, and it dries
// slowly after, faster in wind; the wet cloth is darker, glossier, its fuzz flattened, and it hangs heavier and closer to
// the body. Dirt is laid where the body touches the ground (knees kneeling, the seat sitting, the side it fell on, harder
// the faster it landed) and on the hems walking, mud on wet ground and dust on dry; water and washing take it off.
// Everything is drawn by the clothing materials (M_AedirLinen, M_AedirClothWorn) from the parameters set here.
UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirClothSoilComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirClothSoilComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// Takes this share of the dirt out and leaves the cloth soaked, as a wash at a lavoir does.
	UFUNCTION(BlueprintCallable, Category="Aedir|ClothSoil")
	void Wash(float Share);

	UFUNCTION(BlueprintPure, Category="Aedir|ClothSoil")
	float GetWetness() const { return Wetness; }

	UFUNCTION(BlueprintPure, Category="Aedir|ClothSoil")
	float GetDirt(int32 Region) const { return Dirt.IsValidIndex(Region) ? Dirt[Region] : 0.f; }

	// For tests and shots: sets the wetness and every region's dirt at once.
	void SetSoil(float NewWetness, float NewDirt, float NewMudShare);

	// The whole state, for saving: the wetness, each region's dirt (EAedirSoilRegion order) and how much of it is mud.
	void GetSoilState(float& OutWetness, TArray<float>& OutDirt, float& OutMudShare) const;
	void SetSoilState(float NewWetness, const TArray<float>& NewDirt, float NewMudShare);

	// The cloth of everything worn starts again from where the posed body holds it, SettleDelaySeconds from now: after a
	// garment goes on or comes back after a fall, or the body is moved at a stroke, cloth carried there in one step comes
	// through the body and stays caught in it.
	void SettleCloth();

	// Stops the cloth of everything worn where it hangs, or lets it go on from there (the free camera).
	void HoldCloth(bool bHold);

	// How long after it is asked the cloth is settled, so the body's pose has reached the garments first.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0))
	float SettleDelaySeconds = 0.15f;

	// A move of the body this far (cm) between two frames counts as a stroke that settles the cloth.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=10))
	float SettleMoveCm = 150.f;

	// A hitch, a frame at least this long (s) and SettleHitchRatio times the one before, carries the body too far in one
	// step of the cloth, as a stroke does: it settles the cloth too. Frames that are slow all along do not.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0.02))
	float SettleHitchSeconds = 0.1f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=1.5))
	float SettleHitchRatio = 3.f;

	// How often the soil is worked out and drawn, per second.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=1))
	float UpdatesPerSecond = 5.f;

	// Rain soaks the cloth through in this many seconds at full rain, standing in the open.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=1))
	float SoakSecondsInRain = 90.f;

	// Snow wets it this share as fast as rain, melting on it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0, ClampMax=1))
	float SnowWetShare = 0.25f;

	// In water it is soaked in this many seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0.1))
	float SoakSecondsInWater = 3.f;

	// From soaked to dry: DrySecondsMax in still air, DrySecondsMin in a wind of DryWindForMs metres a second or more.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=1))
	float DrySecondsMin = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=1))
	float DrySecondsMax = 1500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0.1))
	float DryWindForMs = 8.f;

	// How far above it the roof that keeps the rain off may be.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0))
	float ShelterTraceCm = 3000.f;

	// A part of the body this close to the ground touches it.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0))
	float GroundContactCm = 9.f;

	// Lying or kneeling on the ground, the touching region gets this much dirt a second (sliding over it, up to twice).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0))
	float ContactDirtPerSecond = 0.015f;

	// Landing on it: FallDirtMin at FallSpeedMin cm/s, up to FallDirtMax at FallSpeedMax; slower touches lay no more than
	// the contact does.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0))
	float FallSpeedMin = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0))
	float FallSpeedMax = 600.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0, ClampMax=1))
	float FallDirtMin = 0.08f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0, ClampMax=1))
	float FallDirtMax = 0.3f;

	// Walking: the hems get this much dirt a metre, dust on dry ground and mud on ground wet past MudWetnessMin (all mud
	// from MudWetnessMax).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0))
	float HemDustPerMetre = 0.0008f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0))
	float HemMudPerMetre = 0.008f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0, ClampMax=1))
	float MudWetnessMin = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0, ClampMax=1))
	float MudWetnessMax = 0.7f;

	// Dirt taken out a second in water, and by rain on soaked cloth.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0, ClampMax=1))
	float WaterWashPerSecond = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0, ClampMax=1))
	float RainRinsePerSecond = 0.002f;

	// Soaked cloth: gravity on it this many times as strong, its damping this many times its own, and drawn this much more
	// to its place on the body, so it hangs heavy and clings.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=1))
	float WetGravityScale = 1.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=1))
	float WetDampingScale = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|ClothSoil", meta=(ClampMin=0, ClampMax=1))
	float WetAnimDriveAdd = 0.12f;

private:
	struct FGarment
	{
		TWeakObjectPtr<USkeletalMeshComponent> Mesh;
		TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Looks;
		float HemZ = 0.f;
		float BodyScale = 1.f;
		// The cloth's own settings, which the wet ones scale.
		float Damping = 0.01f;
		float GravityScale = 1.f;
		FVector2D AnimDrive = FVector2D::ZeroVector;
		FVector2D AnimDriveDamping = FVector2D::ZeroVector;
		bool bHasCloth = false;
		float AppliedWet = -1.f;
	};

	void Step(float Seconds);
	void FindGarments();
	void TouchGround(float Seconds);
	void WalkHems(float Seconds);
	void Draw();
	void ApplyClothWeight(FGarment& Garment);
	bool IsSheltered() const;
	void LogSoil() const;
	void LogClothMotion(float DeltaTime);
	void AddDirt(EAedirSoilRegion Region, float Amount, float GroundWet);

	float Wetness = 0.f;
	TArray<float> Dirt;
	float MudShare = 0.f;
	TArray<FGarment> Garments;
	float Accumulated = 0.f;
	float SettleIn = -1.f;
	FVector LastPlace = FVector::ZeroVector;
	bool bPlaced = false;
	float LastDelta = 0.f;
	float ShelterTimer = 0.f;
	bool bSheltered = false;
	float GarmentTimer = 0.f;
	FVector LastFeet = FVector::ZeroVector;
	bool bHasLastFeet = false;
	TArray<FVector> LastContactPoints;
	TArray<bool> WasTouching;
	bool bDirty = true;
	int32 DrawnDebug = 0;
	// Each simulated piece's cloth points last frame, for aedir.ClothMotionLog.
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, TArray<FVector3f>> LastClothPoints;
};
