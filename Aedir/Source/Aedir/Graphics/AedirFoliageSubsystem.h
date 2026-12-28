#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/ObjectKey.h"
#include "AedirFoliageSubsystem.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialParameterCollection;
class UStaticMesh;

// Grass and flowers of the world: they lean away from whoever walks through, move with the wind of the weather, and stay flattened for a while where they were stepped on.
UCLASS()
class AEDIR_API UAedirFoliageSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override { return true; }

	// A meadow and trees planted in the editor and saved in the level are taken up as if planted now.
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	// Whether the first solid thing over a point is the ground, not a rock, a prop or a roof.
	static bool IsBareGround(const UWorld& InWorld, const FVector& Point);

	// The actor the grass and trees are planted on wears this tag; in the editor it is saved with the level.
	static const FName MeadowTag;

	// Covers a stretch of ground, skipping what stands on it. Around is the middle, on the ground.
	// FlowerShare of the plants are flowers; below zero, the open meadow's own share.
	void PlantMeadow(const FVector& Around, float HalfSizeCm, float DensityPerSquareMeter, int32 RandomSeed, float FlowerShare = -1.f);

	// The engine's tree wind sways every branch by the time since the game began times the wind speed, so a speed that
	// changes while the weather turns sweeps the sway through many swings at once and the trees whip. The speed is held
	// here, and the weather moves only how far the branches bend.
	UPROPERTY(EditAnywhere, Category = "Aedir|Wind", meta = (ClampMin = "0.0"))
	float TreeWindSpeed = 10.f;

	// How far the branches bend in the calmest weather and in the wildest storm.
	UPROPERTY(EditAnywhere, Category = "Aedir|Wind", meta = (ClampMin = "0.0"))
	float TreeWindAmplitudeMin = 0.15f;

	UPROPERTY(EditAnywhere, Category = "Aedir|Wind", meta = (ClampMin = "0.0"))
	float TreeWindAmplitudeMax = 1.3f;

	// Seconds the wind on grass and trees takes to go from dead calm to a full storm, or back, when the weather turns.
	UPROPERTY(EditAnywhere, Category = "Aedir|Wind", meta = (ClampMin = "0.1"))
	float WindChangeSeconds = 20.f;

	// A patch's bounds only grow as its blades bend and rise (true), instead of being measured again over every blade of the
	// patch each frame one of them moves (false). A bent blade turns about its root, so the grown box still holds every
	// blade and the grass is drawn and culled the same.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Aedir|Grass")
	bool bGrassGrowingBounds = true;

	// The wind as the grass and trees feel it now, from dead calm (0) to a full storm (1): it follows the weather at the even
	// pace above, so whatever else the wind moves builds up and dies down with them.
	float GetWindShare() const { return FMath::Max(WindNow, 0.f); }

	// The level way the wind blows, the same for everything it moves.
	static FVector GetWindDirection();

	// Stands trees in a ring around a place, with a trunk that can be walked into. They sway on the wind of the weather.
	void PlantTrees(const FVector& Around, float InnerCm, float OuterCm, int32 Count, int32 RandomSeed);
	// Stands trees at the given places (each on the ground, with its yaw and scale), the same models swaying on the same wind.
	// Their trunks stop things as plain round posts, all in one collision-only instanced mesh, so a whole wood stays cheap.
	// Returns how many were stood.
	int32 PlantTreesAt(const TArray<FTransform>& Places);

	// Pulls grass out where the ground is worn bare: Share gives, for a level point (cm), how much of the grass there goes, 0 none
	// to 1 all, each blade taken by chance in that share, the same every time for the same seed. Returns how many were pulled.
	int32 ClearGrassWhere(TFunctionRef<float(const FVector2D&)> Share, int32 RandomSeed);

	// The tag of the pieces a tree's trunk stops things with: where its bark is drawn, a short round piece between each two of
	// its model's baked rings, as thick as the bark there, standing on its middle (see FAedirTrunkFit).
	static const FName TrunkTag;

	// The drawn trees, one instanced mesh per model, for measuring how well their trunks fit.
	const TArray<TObjectPtr<class UInstancedSkinnedMeshComponent>>& GetTreeMeshes() const { return TreeMeshes; }

	int32 GetTreeCount() const { return TreeCount; }
	int32 GetCrushedCount() const { return Crushed.Num(); }

	// For measuring: how many blades lie bent now, and whether the bounds each patch is drawn by hold every one of its blades as
	// they stand (worked out afresh from all of them). With bGoToEdge the player is first set down just inside the outermost
	// blade of the largest patch, facing out over it.
	void LogGrassState(bool bGoToEdge) const;
	int32 GetInstanceCount() const;

	// Whether grass grows within the radius of the point, for what a step on it sounds like.
	bool IsGrassAt(const FVector& Point, float RadiusCm) const;

private:
	struct FCrushed
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
		int32 Instance = 0;
		// How it stood, and the axis it tips over about, away from the foot that stepped by it.
		FQuat StandingRotation = FQuat::Identity;
		FVector TipAxis = FVector::ForwardVector;
		float Share = 0.f;
		// How far the steps on it have pressed it down; it bends there over a moment.
		float Pressed = 0.f;
		float HoldSeconds = 0.f;
	};

	void UpdateBending();
	void UpdateWind(float DeltaTime);
	void EnsureMeadowActor();
	// Keeps a component made at run time out of the level file, and one made in the editor in it.
	void AddToMeadow(USceneComponent* Component);
	void EnsureTreeWindData();
	// Stands the pieces the trunk of one tree stops things with, fitted to its model's bark; false if its model has no baked trunk.
	bool FitTrunk(const class UInstancedSkinnedMeshComponent* Trees, const FTransform& Placed);
	void CrushUnderFeet();
	void ApplyGrassSettings();
	int32 AppliedGrassShadows = -1;
	int32 AppliedGrassKnownBounds = -1;
	float AppliedGrassThinOut = -1.f;
	int32 AppliedGrassDistance = -1;
	int32 AppliedGrassPatches = -1;
	void Recover(float DeltaTime);
	void SetInstanceFlatness(FCrushed& Entry);
	// The blades of a patch whose bounds reach into the sphere, found as the engine finds them (the model's bounding sphere
	// on each blade as it now stands) but only among the blades planted near it, not every blade of the patch.
	void FindBladesInSphere(UInstancedStaticMeshComponent* Patch, const FVector& Center, float Radius, bool bWorldSpace, TArray<int32>& OutBlades) const;
	// The scanned Megascans grass clumps, when they are in the project.
	static TArray<UStaticMesh*> LoadScannedGrass();
	// Grows the scanned grass where the saved meadow has blades of an older grass, as tall as those were, fewer since a clump covers more ground.
	void ReplantWithScannedGrass(AActor* Meadow);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Patches;

	UPROPERTY(Transient)
	TObjectPtr<AActor> MeadowActor;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> Collection;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UInstancedSkinnedMeshComponent>> TreeMeshes;

	UPROPERTY(Transient)
	TObjectPtr<UObject> TreeWindData;

	int32 TreeCount = 0;
	TArray<FCrushed> Crushed;
	TSet<TPair<UInstancedStaticMeshComponent*, int32>> CrushedKeys;
	// Each patch's blades by the square of ground they are planted on, in the patch's own frame: bending a blade turns it
	// about its root and never moves it, so the squares hold until the patch gains or loses blades.
	struct FBladeGrid
	{
		int32 Blades = -1;
		// The farthest any blade's bounds reach from where it is planted.
		float Reach = 0.f;
		TMap<FIntPoint, TArray<int32>> Cells;
	};
	mutable TMap<TObjectKey<UInstancedStaticMeshComponent>, FBladeGrid> BladeGrids;
	float CrushTimer = 0.f;
	// Below zero until the first tick, which takes the weather's wind as it is.
	float WindNow = -1.f;
	bool bBendSet = false;
};
