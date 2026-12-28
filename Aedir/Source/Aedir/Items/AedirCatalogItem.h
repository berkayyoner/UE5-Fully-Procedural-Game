#pragma once

#include "CoreMinimal.h"
#include "Items/AedirItemActor.h"
#include "AedirCatalogItem.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
struct FAedirItemDef;

enum class EAedirCatalogShape : uint8
{
	Cube,
	Cylinder,
	Sphere
};

// Item actor configured from UAedirItemCatalog. The visuals are engine primitives tinted with the definition colour.
UCLASS(Blueprintable)
class AEDIR_API AAedirCatalogItem : public AAedirItemActor
{
	GENERATED_BODY()

public:
	AAedirCatalogItem();

	UPROPERTY(ReplicatedUsing=OnRep_CatalogId, EditAnywhere, BlueprintReadOnly, Category="Aedir|Item")
	FName CatalogId;

	// A weapon shown by a model is solid as a box at least this thick (cm) across its flat, whatever the model: a blade as
	// thin as steel is would be driven through another's as soon as the two sank half its thickness into each other.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item", meta=(ClampMin="0"))
	float WeaponLeastSolidThicknessCm = 2.f;

	// Whether a soft garment worn on the body is seen by the ray traced bounced light. Seen, the light bounced in from
	// under it comes back black off its inside (a worn model has no lit surface of its own for the bounce), so the body
	// seen through a slit or hole in it is black, not in the dim shade it is in; unseen, the body under it is lit as in
	// shade, the garment keeping its shadow. Hard armour stays seen.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item")
	bool bWornClothInRayTracing = false;

	// A thing shown by a model collides as the model is shaped, in convex pieces: cut along its length into slices at most
	// ShapeHullSliceCm long (at most ShapeHullMaxSlices), each slice parted again into the model's own separate pieces, so a
	// guard, a hook, a spike or a rim is solid where it is drawn and catches what meets it. A slice is also cut wherever the
	// model's cross section grows or shrinks by more than ShapeHullStepCm on any side within ShapeHullBinCm along it, so a
	// guard is a slab of its own with its faces square to the blade and no slope from the blade up to it that a blade
	// pressed along could ride over. Pieces overlap ShapeHullOverlapCm (never across such a step), keep at most
	// ShapeHullPoints points, are never thinner than ShapeHullMinThicknessCm (a weapon's WeaponLeastSolidThicknessCm), and
	// there are at most ShapeHullMaxCount of them. Off, it collides as its plain box.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape")
	bool bShapeHulls = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="0.5", Units="cm"))
	float ShapeHullSliceCm = 4.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="1"))
	int32 ShapeHullMaxSlices = 28;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="0", Units="cm"))
	float ShapeHullOverlapCm = 0.4f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="0.2", Units="cm"))
	float ShapeHullStepCm = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="0.2", Units="cm"))
	float ShapeHullBinCm = 0.5f;

	// Pieces of the model within this of each other (cm) in a slice are taken as one.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="0", Units="cm"))
	float ShapeHullJoinCm = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="8"))
	int32 ShapeHullPoints = 32;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="0.1", Units="cm"))
	float ShapeHullMinThicknessCm = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item|Shape", meta=(ClampMin="1"))
	int32 ShapeHullMaxCount = 64;

	// Server only. Spawns the item with the given catalog id. Returns null for an unknown id.
	static AAedirCatalogItem* SpawnCatalogItem(UWorld* World, FName Id, const FTransform& Transform);

	virtual void BeginPlay() override;

	// In the editor the item shows as it will in the game, so it can be placed by eye.
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// Whether worn clothes are simulated as cloth, and turning it on or off for every one in the world at once.
	static bool IsClothOn();
	static void SetClothOn(UWorld* World, bool bOn);

	// Armor is worn on the server. Every other item uses the base behaviour.
	virtual void Use_Implementation(AAedirCreature* User) override;

private:
	UFUNCTION()
	void OnRep_CatalogId();

	void ApplyDefinition();
	int32 UsesSpent = 0;
	void BuildVisual(const FAedirItemDef& Def);
	void BuildDetails(FName Id);
	void AddDetail(EAedirCatalogShape Shape, const FVector& CenterCm, const FVector& SizeCm, const FRotator& Rotation, const FLinearColor& Color);
	void ClearDetails();
	// The body of convex pieces shaped as the shown models are, shared by every item of the same kind. False when the models
	// give no points to shape it from, and the item collides as its box.
	bool BuildShapeHulls(const FAedirItemDef& Def, const TArray<UStaticMeshComponent*>& Shown);
	UStaticMesh* GetShapeMesh(EAedirCatalogShape Shape) const;
	UMaterialInstanceDynamic* CreateColorMaterial(const FLinearColor& Color);

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CylinderMesh;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> SphereMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> BaseMaterial;

	// A blade's scabbard, built along it from the catalog.
	void BuildSheath(const FAedirItemDef& Def);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> DetailMeshes;

	UPROPERTY(Transient)
	TObjectPtr<class USkeletalMeshComponent> WornMesh;

	// A piece of armour lying on the ground: its worn model laid out on its back, a pair side by side, instead of a box.
	UPROPERTY(Transient)
	TArray<TObjectPtr<class UPoseableMeshComponent>> LaidPieces;

	bool BuildLaidArmour(const FAedirItemDef& Def);

	// Where each shown model sits on the item, in cm as on a bone of scale one. Under a bone of another scale its place spreads
	// with the bone's scale whatever the root's own scale is (the root of a shaped body is held at one), as it was fitted.
	TArray<FVector> DetailHomesCm;
	// The scale of the bone or component the item hangs from, which it passes on to what hangs from the item; one when loose.
	FVector GetCarrierScale() const;
	// A place on the root as it is now into that home measure, and back.
	FVector RelativeToHome(const FVector& Relative) const;
	FVector HomeToRelative(const FVector& HomeCm) const;

	// The pieces of a pair worn apart, and where each sits on the item as the whole model had it (its place in the home measure).
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> SplitParts;
	TArray<FTransform> SplitPartHomes;
	// How much the shown model has been grown for the body wearing it, so it is grown only once.
	float AppliedWornGrowth = 1.f;
	// How many times as big as the body the worn pieces were fitted on the body wearing it is.
	float GetWornGrowth() const;
	// Logs where each worn piece sits on its bone.
	void LogWornPlaces() const;

public:
	// A garment drawn out over another below the waist (a shirt over trousers) is drawn out only while there is one under
	// it to clear: over the bare braies it hangs as cut.
	void SetLayeredOver(bool bOver);

	// Worn pieces were fitted on a body of this size; on a bigger or smaller one they are grown or shrunk as it is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item")
	float WornFittedBodyScale = 0.87f;

private:
	void BuildSplitParts(const FAedirItemDef& Def, UStaticMeshComponent* Model, const FVector& Scale3D);
	// Worn, each piece goes on its nearest bone; taken off, the item is built again.
	void WearSplitParts(const FAedirItemDef& Def);

	virtual void ApplyWornLook() override;
	virtual void ClearWornLook() override;

	// The blood soaked into it and the cuts in it: the clothing materials draw both in the cloth (AedirClothMarks); any
	// other look has the blood drawn over it as on the skin. Blood dries over StainDryGameHours.
	virtual void RefreshStains() override;
	UPROPERTY(Transient)
	TObjectPtr<class UTexture2D> MarksData;
	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> StainMaterial;
	UPROPERTY(Transient)
	TObjectPtr<class UTexture2D> StainData;
	FTimerHandle StainDryTimer;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Item")
	float StainDryGameHours = 1.f;

private:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	FName AppliedCatalogId = NAME_None;
};
