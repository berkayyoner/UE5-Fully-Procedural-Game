#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirVillage.generated.h"

class AActor;
class AAedirDoor;
class UBoxComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture2D;

// A place in the village where somebody of the village can stand about at their work: by the well, in a doorway, at the
// woodpile, at the field's edge, by the pen's fence. Kind names what is there.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirVillagerSpot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Village")
	FName Kind;

	UPROPERTY(BlueprintReadOnly, Category="Aedir|Village")
	FTransform Where;
};

// The demo's village, built at the start of play beside the camp: a fenced pen whose gate stands open towards a green with a
// well, timber-framed thatched houses round the green (some with a room inside and a door that opens), a lane, a road out,
// gardens and a ploughed strip; the ground under all of it worn to earth, mud and dry soil; rock outcrops and woods round it.
// The player starts in the pen, which is the fighting ground.
UCLASS()
class AEDIR_API UAedirVillageSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// The meadow's colours and the worn borders of the ways, 0 (plain) to 1.
	void SetGroundLook(float Amount) const;

	virtual void Deinitialize() override;

	// Builds it all once, beside the camp whose middle is on the ground at Camp, facing CampYaw. The camp is left as it is.
	void BuildVillage(const FVector& Camp, float CampYaw);

	bool IsBuilt() const { return bBuilt; }

	// The pen's middle on the ground, its X pointing out through the gate.
	FTransform GetPenFrame() const { return PenFrame; }

	// The middle of the village's green, on the ground.
	FVector GetGreen() const { return Green; }

	const TArray<FAedirVillagerSpot>& GetVillagerSpots() const { return VillagerSpots; }

	// Worn by the actors that mark the villager spots, with the spot's kind as a second tag.
	static const FName VillagerSpotTag;

	// A place to look at the village from, by name (pen, pen_back, gate, lane, green, door, inside, inside2, road, field,
	// rocks, vista): where to stand (cm, on the ground) and which way to face.
	bool GetView(FName Name, FVector& OutStand, float& OutYaw) const;
	TArray<FName> GetViewNames() const;

	// The doors that can be gone through, the nearest the pen first.
	const TArray<TObjectPtr<AAedirDoor>>& GetDoors() const { return Doors; }

	// Logs a walk the village's people would take over the walkable ground: from the pen's middle out of the gate to the first
	// house's room, and down the road. Returns false when there is no walkable ground yet.
	bool LogWalks() const;

private:
	struct FHouse
	{
		FVector2D Middle = FVector2D::ZeroVector;
		// Out of the front, the side with the door.
		FVector2D Front = FVector2D(1.0, 0.0);
		float LengthCm = 700.f;
		float DepthCm = 500.f;
		// Where the walls stand (the highest ground under them) and the lowest ground under them.
		float FloorZ = 0.f;
		float LowZ = 0.f;
		// Along the front from the middle, where the doorway's middle is (cm).
		float DoorAlongCm = 0.f;
		bool bOpen = false;
	};

	struct FLine
	{
		TArray<FVector2D> Points;
		float HalfWidthCm = 100.f;
	};

	// ---- Choosing where things stand.
	bool ChoosePenSite(const FVector2D& Camp, float CampYaw, float Wider);
	void PlanHouses(FRandomStream& Random);
	void PlanGround(FRandomStream& Random);
	bool IsFootprintClear(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfDepthCm) const;
	// How many things stand in a turned box that must not be moved (trees, anything big, anything by the camp). Loose rocks and
	// logs out on the land go to OutRemovable instead, when it is given, and are not counted.
	int32 CountObstacles(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfDepthCm, TArray<AActor*>* OutRemovable = nullptr, TMap<FString, int32>* OutBlockers = nullptr) const;
	// Takes up the loose rocks and logs in a turned box; returns how many.
	int32 ClearFootprint(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfDepthCm);
	float GroundZ(const FVector2D& Cm) const;
	void RiseOver(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfDepthCm, float& OutLow, float& OutHigh) const;
	bool KeepsClear(const FVector2D& Cm, float MarginCm) const;

	// ---- Building.
	void BuildPen(FRandomStream& Random);
	void BuildHouse(const FHouse& House, int32 Index, FRandomStream& Random);
	void BuildRoom(const FHouse& House, int32 Index, FRandomStream& Random);
	void BuildYards(FRandomStream& Random);
	// The daily life round a house: what is done there goes by the house's number.
	void DressYard(const FHouse& House, int32 Index, FRandomStream& Random);
	// Whether a thing this wide can stand here without standing in a way, a plot, a house or a tree.
	bool IsYardFree(const FVector2D& At, float RadiusCm) const;
	// A line between two posts with washing hung on it.
	void AddWashing(const FVector2D& From, const FVector2D& To, FRandomStream& Random);
	// A tool leant with its long side up against something that lies the way of Toward.
	void AddLeaning(const TCHAR* Name, const FVector2D& Foot, const FVector2D& Toward, float LeanDegrees, bool bOtherEndUp);
	// The ridges of earth between the furrows of a plot.
	void AddRidges(const FVector2D& Middle, const FVector2D& Along, float HalfLengthCm, float HalfWidthCm, float SpacingCm, float HeightCm, float EdgeCm);
	// Rank grass at the walls, along the fences and on the edges of the ways.
	void SowTufts(FRandomStream& Random);
	UInstancedStaticMeshComponent* Plants(const TCHAR* Name);
	UMaterialInterface* ClothLook(const FLinearColor& Dye, FRandomStream& Random);
	// A fence that stops bodies: of woven wattle, or of posts and rails.
	void BuildFence(const FVector2D& From, const FVector2D& To, bool bWattle, FRandomStream& Random);
	void AddFloor(const FHouse& House);
	void PaintGround();
	void SowAndClear();
	void MarkSpots();
	void MakeWalkable();
	void MoveStart();

	// ---- Pieces.
	UStaticMesh* Kit(const TCHAR* Name) const;
	UStaticMeshComponent* AddMesh(UStaticMesh* Mesh, const FTransform& Where);
	// Puts a scanned model's own maps on a piece of it.
	void Dress(class UMeshComponent* Piece, const UStaticMesh* Mesh);
	UInstancedStaticMeshComponent* Instances(UStaticMesh* Mesh);
	UBoxComponent* AddStop(const FVector& Middle, const FQuat& Turn, const FVector& Extent, bool bBlocksCamera);
	// A slope up to an edge, for bodies' feet alone, so that nobody running is stopped by its upright side. Edge is the middle of the edge.
	void AddRise(const FVector2D& Edge, const FVector2D& Out, float TopZ, float HeightCm, float HalfWidthCm);
	// A model stood on the ground (or at Z when given) at a point, turned, scaled, with a box that stops bodies round it.
	UStaticMeshComponent* AddProp(const TCHAR* Name, const FVector2D& At, float Yaw, float Scale, bool bStop, float Z = TNumericLimits<float>::Lowest());
	// A long piece (beam, pole, rail) laid from A to B, as thick as ThicknessCm across.
	UStaticMeshComponent* AddBeam(UStaticMesh* Mesh, const FVector& A, const FVector& B, float ThicknessCm);
	// The same, as one of many drawn together: rafters, ridge sticks.
	void AddPole(UStaticMesh* Mesh, const FVector& A, const FVector& B, float ThicknessCm);
	// A wall piece of the timber-frame kit standing from A to B on the ground at Z, its height scaled by the kit's scale.
	float AddWall(const FVector2D& From, const FVector2D& To, const FVector2D& Outward, float Z, FRandomStream& Random);
	// A piece of the kit with a face to both sides, its own Y outwards.
	void AddTwoFaced(UStaticMesh* Mesh, const FVector& Foot, const FVector2D& Along, const FVector& Scale);
	// A heap of straw: a low dome of thatch.
	void AddHayHeap(const FVector2D& At, float RadiusCm, float HeightCm, FRandomStream& Random);
	// A pile of split logs against a wall.
	void AddWoodpile(const FVector2D& At, const FVector2D& Along, float LengthCm, FRandomStream& Random);
	// The thatch of a house: two slopes from the ridge over the eaves, thick, with their undersides showing in the room.
	void AddThatch(const FTransform& Frame, float LengthCm, float DepthCm, float WallTopCm, float RiseCm, bool bOneSlope);
	void AddSmoke(const FVector& At, float Scale);
	// Leans the smoke over the roofs with the wind there is.
	void LeanSmoke();
	void AddSpot(FName Kind, const FVector2D& At, float Yaw);
	void AddView(FName Name, const FVector2D& Stand, const FVector2D& LookAt);

	UMaterialInterface* Thatch();
	UMaterialInterface* Hay();

	bool bBuilt = false;
	FTransform PenFrame;
	FVector Green = FVector::ZeroVector;
	FVector2D CampCm = FVector2D::ZeroVector;
	FVector2D PenMiddle = FVector2D::ZeroVector;
	FVector2D PenX = FVector2D(1.0, 0.0);
	FVector2D PenY = FVector2D(0.0, 1.0);
	float PenHalfCm = 1500.f;
	FVector2D GreenCm = FVector2D::ZeroVector;
	float GreenRadiusCm = 1500.f;
	TArray<FHouse> Houses;
	FLine Lane;
	FLine Road;
	TArray<FLine> Paths;
	// The ploughed strip and the gardens, each a middle, an along axis, and half its length and width.
	struct FPlot { FVector2D Middle; FVector2D Along; float HalfLengthCm; float HalfWidthCm; };
	TArray<FPlot> Fields;
	TArray<FPlot> Gardens;
	// The shed in the pen's back fence: its middle on the fence line, along the fence, half its width and its depth outside.
	FVector2D ShedMiddle = FVector2D::ZeroVector;
	float ShedHalfWidthCm = 375.f;
	float ShedDepthCm = 350.f;
	TArray<FAedirVillagerSpot> VillagerSpots;
	TMap<FName, TPair<FVector, float>> Views;
	// What stood in the way of the pen, and how often, for the log.
	TMap<FString, int32> Blockers;
	FVector2D WoodpileSpot = FVector2D::ZeroVector;
	FVector2D HaystackSpot = FVector2D::ZeroVector;

	// The ground mask the landscape reads: earth, mud, dry soil and stone, a byte each per cell.
	TArray<uint8> Mask;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Village;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UStaticMesh>, TObjectPtr<UInstancedStaticMeshComponent>> InstancesByMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AAedirDoor>> Doors;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> ThatchMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> HayMaterial;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> FloorMaterial;

	// Dark turned earth, for the ridges of the field and the garden beds.
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> TilledMaterial;

	// The scanned material of each model folder, made once (null where the folder has no maps).
	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UMaterialInterface>> Dressings;

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> MaskTexture;

	UPROPERTY(Transient)
	TMap<FString, TObjectPtr<UInstancedStaticMeshComponent>> PlantsByName;

	// The smoke over each roof, how far each stands over at its top for a lean of 1 (cm), and how it leans now (share of its height).
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Smokes;
	TArray<float> SmokesTall;
	FVector2D SmokeLean = FVector2D::ZeroVector;
	FVector2D SmokeLeanDrawn = FVector2D::ZeroVector;
	FTimerHandle SmokeTimer;
};
