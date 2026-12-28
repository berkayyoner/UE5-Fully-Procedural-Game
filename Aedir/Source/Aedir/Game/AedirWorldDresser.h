#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Game/AedirWorldPlan.h"
#include "AedirWorldDresser.generated.h"

class AActor;
class UInstancedStaticMeshComponent;
class UStaticMesh;

// Stands what AedirWorldPlan lays out on the land at the start of play: rock outcrops on the hills, the woods and their
// floors, lone trees in the open. Everything is drawn as instanced meshes on one actor, so the whole land costs few draws.
UCLASS()
class AEDIR_API UAedirWorldDresser : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// Reads the land and dresses it, once a play. Start is the middle of the camp, kept clear. Forced, it dresses even when
	// the settings leave the land undressed (the console command aedir.DressWorld, to compare the two in one run).
	void DressWorld(const FVector& Start, bool bForce = false);

	// Dresses only the land round the demo's village, once a play, whatever the settings say of the whole land: outcrops on
	// the slopes in sight of it and woods at its edge, as UAedirVillageSettings asks. Camp is the camp's middle, kept clear
	// as the whole land's plan keeps it; KeepClear says where the village itself stands.
	void DressVillage(const FVector2D& FocusCm, const FVector2D& CampCm, TFunction<bool(const FVector2D&)> KeepClear);

	// Worn by the rocks and dead wood the scenery used to scatter over the open land; dressing the land takes them up.
	static const FName ScatterTag;

	const FAedirLandGrid& GetLand() const { return Land; }
	int32 GetOutcropCount() const { return Outcrops.Num(); }
	int32 GetTreeCount() const { return Trees.Num(); }
	// Where to stand to look up at an outcrop from below it, and the way to face.
	bool GetOutcropView(int32 Index, FVector2D& OutStandCm, float& OutYaw) const;
	// The same, for the outcrop nearest a point.
	bool GetNearestOutcropView(const FVector2D& Cm, FVector2D& OutStandCm, float& OutYaw) const;

private:
	// A rock family: the models one outcrop may be built of, and those of its scree.
	struct FRockFamily
	{
		TArray<FString> Rocks;
	};

	// The instanced mesh of one scanned model, "Folder/SM_Name" under the Megascans folder; made on first use.
	// Reads the land, plans and stands it: the whole land, or only what Ask asks for. False when there was nothing to dress.
	bool Dress(const FVector2D& StartCm, int32 Seed, const FAedirPlanAsk* Ask);
	UInstancedStaticMeshComponent* MeshesOf(const FString& Model, bool bCollide);
	// Keeps a piece for its mesh; all are handed over at once when the land is dressed.
	void Queue(UInstancedStaticMeshComponent* Instances, const FTransform& Where);
	// The ground under a point, read off the landscape itself (cm).
	float GroundZ(const FVector2D& Cm) const;
	void StandOutcrop(const FAedirPlanOutcrop& Outcrop, FRandomStream& Random);
	void StandWoods(FRandomStream& Random);

	FAedirLandGrid Land;
	TArray<FAedirPlanOutcrop> Outcrops;
	TArray<FAedirPlanTree> Trees;
	TArray<FRockFamily> Families;
	TMap<UInstancedStaticMeshComponent*, TArray<FTransform>> Pending;
	// While the village is dressed round: the ground nothing may be stood on.
	TFunction<bool(const FVector2D&)> KeepOut;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Dressing;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UInstancedStaticMeshComponent>> Meshes;
};
