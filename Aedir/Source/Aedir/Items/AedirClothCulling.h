#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirClothCulling.generated.h"

class USkeletalMeshComponent;

// Cloth the player cannot tell apart from still cloth is not simulated: a body's shirt, cord and the rest lie still (held
// where they last hung, going with the body) while the body is farther from the camera than the distance below, or nearer
// but out of sight for a moment. Coming near or into sight, the cloth starts again from the pose the body holds then. The
// player's own body always moves its cloth. Cloth someone else holds still (dev commands, the soil's hold) is left alone.
// Moving cloth of a body past a nearer distance is solved with fewer steps: it swings the same, only less finely.
// With many bodies about, only the nearest keep their cloth: the first few finely, the next coarse, the rest let it rest
// in the body's skinned pose, blended there and back over a moment. The braies' cloth can rest on every body, the player's too.
UCLASS()
class AEDIR_API UAedirClothCulling : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	// Distance from the camera in cm: a body's cloth lies still beyond Y, seen or not, and moves again only nearer than X. The
	// gap keeps cloth at the edge from waking (and starting afresh from the pose) again and again.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "0.0"))
	FVector2D ClothCullDistanceMinMax = FVector2D(1800.f, 2000.f);

	// A nearer body's cloth lies still once the body has not been drawn for this long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "0.0"))
	float ClothCullUnseenSeconds = 0.5f;

	// Woken, the cloth starts from the body's pose now (true), or goes on from where it was held (false).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth")
	bool bClothCullWakeFromPose = true;

	// Distance from the camera in cm: a body's moving cloth is solved coarser beyond Y, and finely again only nearer than X.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "0.0"))
	FVector2D ClothCoarseDistanceMinMax = FVector2D(600.f, 800.f);

	// Coarse cloth: substeps a frame, at most the garment's own.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "1"))
	int32 ClothCoarseSubsteps = 2;

	// Coarse cloth: the most solver passes a substep, at most the garment's own.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "1"))
	int32 ClothCoarseMaxIterations = 3;

	// Bodies nobody plays, counted nearest first among those near and in sight: up to X keep their cloth solved finely, up to
	// Y coarse, and the cloth of the rest rests in the skinned pose. The player's cloth always moves fully.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "0"))
	FIntPoint ClothSimNpcCountMinMax = FIntPoint(4, 10);

	// A body's cloth goes finer (or wakes) again only once it is this much (cm) nearer than the first body kept out of that
	// group: bodies fighting at about the same distance do not swap their cloth back and forth as they trade places.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "0.0"))
	float ClothSimSwapSlackCm = 150.f;

	// Seconds the cloth takes to blend into the skinned pose when it rests, and back out when it wakes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "0.01"))
	float ClothRestBlendSeconds = 0.3f;

	// How often the cloth of every body is sorted into moving and still.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Cloth", meta = (ClampMin = "0.02"))
	float ClothCullCheckSeconds = 0.1f;

	// How many cloths now lie still.
	int32 GetCulledCount() const { return Culled.Num(); }

	// How many cloths now rest in the skinned pose.
	int32 GetRestedCount() const { return Rested.Num(); }

private:
	void Sort();
	// Moves the cloth that rests or wakes on towards its share, every frame.
	void Blend();
	void Rest(USkeletalMeshComponent* Mesh);
	void Unrest(USkeletalMeshComponent* Mesh, bool bAtOnce);
	void Wake(USkeletalMeshComponent* Mesh) const;
	void RestoreAll();
	// Solves the cloth coarse (true) or with the garment's own steps (false).
	void SetCoarse(USkeletalMeshComponent* Mesh, bool bCoarse) const;

	// The cloths this has stilled.
	TSet<TWeakObjectPtr<USkeletalMeshComponent>> Culled;

	// The cloths this solves coarse.
	TSet<TWeakObjectPtr<USkeletalMeshComponent>> Coarse;

	// The cloths resting in the skinned pose.
	TSet<TWeakObjectPtr<USkeletalMeshComponent>> Rested;

	// The cloths blending, and the share of cloth over skin each is going to (0 resting, 1 moving).
	TMap<TWeakObjectPtr<USkeletalMeshComponent>, float> Blending;

	double LastBlendTime = -1.0;

	FTimerHandle SortTimer;
	FTimerHandle BlendTimer;
};
