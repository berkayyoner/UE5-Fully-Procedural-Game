#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AedirVillageSettings.generated.h"

// The demo's village and its fenced pen (UAedirVillageSubsystem): where they stand, how big everything in them is, and what
// is laid round them. Every number the village reads is here.
UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Aedir Village"))
class AEDIR_API UAedirVillageSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	static const UAedirVillageSettings& Get() { return *GetDefault<UAedirVillageSettings>(); }

	// The village and the pen are built at the start of play on the demo map, and the player starts inside the pen.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village")
	bool bBuildVillage = true;

	// Seed of every choice the village makes.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village")
	int32 Seed = 7121;

	// ---- The pen: a square paddock fenced all round, its gate left open towards the village. It is the fighting ground.

	// Side of the pen inside its fence (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Pen", meta=(ClampMin="10.0", Units="m"))
	float PenSideM = 30.f;

	// How far the middle of the pen may stand from the camp's middle (m), nearest and furthest.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Pen", meta=(Units="m"))
	FVector2D PenDistanceMinMaxM = FVector2D(30.0, 110.0);

	// The places for the pen are tried this far apart (m), and this many of the best are compared by the houses they have room for.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Pen", meta=(ClampMin="1.0", Units="m"))
	float PenSearchStepM = 4.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Pen", meta=(ClampMin="1"))
	int32 PenSitesCompared = 40;

	// Most the ground may rise from the lowest to the highest point inside the pen (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Pen", meta=(ClampMin="0.0", Units="m"))
	float PenMaxRiseM = 0.9f;

	// Width of the open gateway, with nothing across it (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Pen", meta=(ClampMin="3.0", Units="m"))
	float PenGateWidthM = 3.6f;

	// Height and thickness of what stops bodies along the fence (cm): as tall as the fence's top rail, as thick as its posts.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Pen", meta=(ClampMin="50.0", Units="cm"))
	float FenceStopHeightCm = 135.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Pen", meta=(ClampMin="5.0", Units="cm"))
	float FenceStopThicknessCm = 24.f;

	// ---- The village: houses round a green with a well, a lane from the pen's gate, a road out, gardens and a field.

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="1", ClampMax="12"))
	int32 HouseCount = 8;

	// How many of the houses (the nearest the pen first) can be gone into: a floor, a hearth, a table and a bed, a door that opens.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0", ClampMax="12"))
	int32 OpenHouseCount = 3;

	// The green's middle lies this far beyond the pen's gate (m), and the houses stand round it this far from that middle (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="m"))
	float GreenBeyondGateM = 24.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="m"))
	FVector2D GreenRadiusMinMaxM = FVector2D(13.0, 17.0);

	// The scanned timber-frame walls are scaled up by this much, so the 2 m pieces make a storey a grown man walks under.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.8", ClampMax="2.0"))
	float KitScale = 1.25f;

	// A house's length along its front and its depth across, gable to gable (m), before KitScale.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="m"))
	FVector2D HouseLengthMinMaxM = FVector2D(6.0, 7.0);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="m"))
	float HouseDepthM = 4.f;

	// The doorway in a house's front: its width before KitScale (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="m"))
	float DoorWidthM = 1.08f;

	// Most the ground may rise across a house's floor (cm): no more than a step.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="cm"))
	float HouseMaxRiseCm = 40.f;

	// The thatch: its thickness, and how far it reaches past the walls at the eaves and past the gables (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="cm"))
	float ThatchThicknessCm = 34.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="cm"))
	float ThatchEaveOverhangCm = 60.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="cm"))
	float ThatchGableOverhangCm = 40.f;

	// Size of one scanned square of thatch laid on the roof (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="10.0", Units="cm"))
	float ThatchTileCm = 190.f;

	// How far the thatch's texture wanders over the roof (cm), so no square of it is seen twice alike.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="cm"))
	float ThatchWanderCm = 90.f;

	// How far the ridge hangs between the gables, how lumpy the thatch lies and how ragged its cut ends are (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="cm"))
	float ThatchSagCm = 14.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="cm"))
	float ThatchLumpCm = 5.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="cm"))
	float ThatchRaggedCm = 9.f;

	// The loose straws at the thatch's cut ends: how many to a metre of edge, how wide and how long they stand out (cm); this
	// share of them hangs down, the longest so far.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0", ClampMax="600"))
	int32 ThatchStrawsPerMetre = 170;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.1", Units="cm"))
	float ThatchStrawWideCm = 0.8f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="cm"))
	FVector2D ThatchStrawLongMinMaxCm = FVector2D(4.0, 14.0);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", ClampMax="1.0"))
	float ThatchHangingShare = 0.1f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="cm"))
	float ThatchHangingMostCm = 30.f;

	// How far the cut end of the thatch swells out between its upper and its lower edge (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="cm"))
	float ThatchEndSwellCm = 5.f;

	// How steep the slopes are that carry a body over a doorstep and a door sill (degrees); under what counts as walkable.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="10.0", ClampMax="44.0", Units="deg"))
	float StepSlopeDegrees = 38.f;

	// The rafters under the thatch, and the crossed sticks that pin its ridge: how far apart and how thick (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="30.0", Units="cm"))
	float RafterSpacingCm = 85.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="2.0", Units="cm"))
	float RafterThicknessCm = 10.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="40.0", Units="cm"))
	float RidgeStickSpacingCm = 95.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="1.0", Units="cm"))
	float RidgeStickCm = 6.f;

	// The stone footing the walls stand on: how high one course of it is, how long its stones are, and how far it stands up
	// past the foot of the wall (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="5.0", Units="cm"))
	float FootingCourseCm = 17.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="10.0", Units="cm"))
	float FootingStoneCm = 34.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="cm"))
	float FootingAboveFloorCm = 9.f;

	// Length of the split logs in the woodpiles (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="10.0", Units="cm"))
	float LogLengthCm = 42.f;

	// The hearth of a house that can be gone into: its flames (cm) and their light (candelas), and a soft light under the
	// roof that keeps the room from going black by day (candelas, its reach in cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="cm"))
	float HearthFlameCm = 55.f;

	// The hearth's flames are drawn on this many crossed cards, this wide for their height, and shine this much brighter
	// than the page's white.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="1", ClampMax="12"))
	int32 HearthFlameCards = 4;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.1"))
	float HearthFlameWidthShare = 0.95f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0"))
	float HearthFlameBrightness = 5.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses")
	float HearthCandelas = 420.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses")
	float RoomFillCandelas = 38.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(Units="cm"))
	float RoomFillReachCm = 650.f;

	// The smoke that seeps out through the thatch: how high and how wide its wisp stands (cm) and how thick it is (0 none, 1 hides much of what is behind it).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="cm"))
	float SmokeHeightCm = 800.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="10.0", Units="cm"))
	float SmokeWidthCm = 620.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", ClampMax="4.0"))
	float SmokeThickness = 1.1f;

	// The smoke leans with the wind: by this share of its height in the wildest wind, by two thirds of that in a wind of so many
	// cm a second, coming round to a change of the wind in about so many seconds.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", ClampMax="2.0"))
	float SmokeLeanMost = 0.9f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="1.0"))
	float SmokeLeanWindCm = 450.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses", meta=(ClampMin="0.0", Units="s"))
	float SmokeLeanSeconds = 3.f;

	// Half the width of the road out of the village, of the lane from the pen and of the paths to the doors (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="m"))
	float RoadHalfWidthM = 1.9f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="m"))
	float LaneHalfWidthM = 1.5f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="m"))
	float PathHalfWidthM = 0.7f;

	// How far the road runs out of the village (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="m"))
	float RoadLengthM = 150.f;

	// The ploughed strip beyond the houses: its length and width (m) and the spacing of its furrows (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="m"))
	FVector2D FieldLengthWidthM = FVector2D(44.0, 14.0);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="cm"))
	float FurrowSpacingCm = 90.f;

	// Grass sown round the village: half the side of the square (m) and blades per square metre.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="m"))
	float MeadowHalfM = 75.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground")
	float MeadowDensity = 10.f;

	// Share of those plants that are flowers: grazed and trodden ground keeps few.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", ClampMax="1.0"))
	float MeadowFlowerShare = 0.02f;

	// The crop standing on the ploughed strip: how much of its length is sown, and how far apart the plants stand in a row (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", ClampMax="1.0"))
	float FieldSownShare = 0.85f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="10.0", Units="cm"))
	float FieldPlantCm = 24.f;

	// How tall the young corn stands (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="cm"))
	FVector2D CropHeightMinMaxCm = FVector2D(26.0, 44.0);

	// How high the ridges between the furrows stand (cm), in the field and on the garden beds.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", Units="cm"))
	float RidgeHeightCm = 15.f;

	// How far the worn ground runs out into the grass (cm): broken and patchy, never a ruled edge.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="10.0", Units="cm"))
	float WornEdgeCm = 230.f;

	// The two wheel ruts of the lane and the road: how far apart (cm), and how much grass stands between them (0 to 1).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", Units="cm"))
	float RutGaugeCm = 130.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", ClampMax="1.0"))
	float GrassBetweenRuts = 0.6f;

	// The meadow's own colours seen from afar and the worn border of ways and yards: 0 the plain ground, 1 all of what stands below.
	// The console command aedir.GroundLook sets it while playing.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", ClampMax="1.0"))
	float GroundLook = 0.f;

	// How much dry and lush stretches change the meadow's colour, and how much light and dark of tufts it has beyond the real grass.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", ClampMax="1.0"))
	float MeadowVariation = 0.85f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", ClampMax="1.0"))
	float MeadowTufts = 0.7f;

	// How far from the worn ground the grass thins and yellows (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", Units="cm"))
	float WornBorderCm = 130.f;

	// The dry and the lush grass (linear; a brightness of 0.42 leaves the ground as light as it is).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground")
	FLinearColor MeadowDry = FLinearColor(0.58f, 0.48f, 0.20f);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground")
	FLinearColor MeadowDeep = FLinearColor(0.22f, 0.36f, 0.10f);

	// Tufts of rank grass where no foot or scythe comes: at the walls, along the fences, on the edges of the ways. How far apart
	// (cm), how high (cm), and how many of the places keep one (0 to 1).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="10.0", Units="cm"))
	float TuftSpacingCm = 26.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(Units="cm"))
	FVector2D TuftHeightMinMaxCm = FVector2D(14.0, 42.0);

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Ground", meta=(ClampMin="0.0", ClampMax="1.0"))
	float TuftShare = 0.7f;

	// What stands about in the yards: washing, chopping block, troughs, tools.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Houses")
	bool bYardThings = true;

	// ---- Round the village: rock outcrops on the hills that ring it, boulders on the rough ground nearer, a wood's edge.

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(ClampMin="0"))
	int32 OutcropCount = 22;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(Units="m"))
	float OutcropSpacingM = 32.f;

	// Outcrops stand within this distance of the village's middle (m), and ground only this share as steep or as high on a
	// crest as the open land needs still carries one here.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(Units="m"))
	float OutcropReachM = 240.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(ClampMin="0.05", ClampMax="1.0"))
	float OutcropEase = 0.45f;

	// Trees stand within this distance of the village's middle (m), at most this many.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(Units="m"))
	float WoodReachM = 270.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(ClampMin="0"))
	int32 WoodMaxTrees = 1400;

	// Everything the village keeps clear of rocks and trees: this far round its houses, pen, lanes and field (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(Units="m"))
	float KeepClearM = 7.f;

	// The walkable ground the village's people find their way over: half the side of the square round its middle (m).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(Units="m"))
	float NavHalfM = 150.f;

	// Side of a cell of the walkable ground (cm): small enough for the doorways.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Surroundings", meta=(ClampMin="5.0", Units="cm"))
	float NavCellCm = 12.f;

	// ---- Doors.

	// How far a door swings open (degrees), how stiffly it is swung there and held shut (per second squared per radian; a
	// body leaning on it pushes it aside), its damping as a share of critical and its weight (kg).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="30.0", ClampMax="170.0"))
	float DoorOpenDegrees = 90.f;

	// Width of one upright plank of a door (cm).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="8.0", Units="cm"))
	float DoorPlankCm = 21.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0"))
	float DoorStiffness = 18.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0"))
	float DoorDampingShare = 1.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="1.0"))
	float DoorMassKg = 30.f;

	// A door told to shut falls on its latch this near to shut (degrees); from then on it holds until it is opened.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.1", ClampMax="15.0"))
	float DoorLatchDegrees = 2.5f;

	// The same two for doors taken by hand (aedir.DoorByHand), when somebody else swings one: it goes softer and shuts closer.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0"))
	float DoorByHandStiffness = 5.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.1", ClampMax="15.0"))
	float DoorByHandLatchDegrees = 0.6f;

	// How near (cm) and how squarely (cosine of the angle off the way one faces) a door has to be for the use key to swing it.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(Units="cm"))
	float DoorUseRangeCm = 220.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="-1.0", ClampMax="1.0"))
	float DoorUseFacing = 0.2f;

	// What the hinge holds back a door swung by hand with: always (Nm), and more the faster it turns (Nm for each radian a second).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0"))
	float DoorFrictionNm = 5.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0"))
	float DoorDragNm = 4.f;

	// The fastest a door swung by hand turns (degrees a second): it hits nobody hard.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="10.0"))
	float DoorMostDegreesPerSecond = 170.f;

	// The iron handle, one on each face: how high its middle is over the foot of the door, and how far in from the free edge.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="30.0", Units="cm"))
	float DoorHandleHeightCm = 102.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="4.0", Units="cm"))
	float DoorHandleInCm = 10.f;

	// Let go of within this share of its swing from shut, a door slides shut by itself at this speed (degrees a second) and falls softly on its latch.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0", ClampMax="1.0"))
	float DoorSlideShare = 0.1f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.5"))
	float DoorSlideDegreesPerSecond = 9.f;

	// How hard a body must push a door on its latch, from the side it opens away from, for the latch to give (N). From the other side it takes the handle.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0"))
	float DoorLatchForceN = 45.f;

	// A body walking into a door: how hard it pushes (N), and how much of its own speed the door gets where it is pushed.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0"))
	float DoorBodyPushN = 170.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0", ClampMax="1.5"))
	float DoorWalkPushShare = 0.6f;

	// The fastest a door turns before somebody walking into it (degrees a second): it swings with the walker and strikes nobody.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="5.0"))
	float DoorWalkMostDegreesPerSecond = 60.f;

	// For so long after a crash the door flies ahead of the body that struck it without the two touching again (s).
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0", ClampMax="2.0"))
	float DoorCrashClearSeconds = 0.35f;

	// Coming at a door faster than this (cm/s), a body crashes into it, and the door flies open at this share of its speed.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0", Units="cm"))
	float DoorCrashSpeedCm = 220.f;

	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0"))
	float DoorCrashShare = 1.2f;

	// How near the leaf a body is to be pushing it, and how near before it the leaf stops for somebody in its way.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.5", Units="cm"))
	float DoorTouchCm = 6.f;

	// How far out from the door's face the wrist of a hand on the handle is.
	UPROPERTY(Config, EditAnywhere, BlueprintReadWrite, Category="Aedir|Village|Doors", meta=(ClampMin="0.0", Units="cm"))
	float DoorWristOutCm = 10.f;
};
