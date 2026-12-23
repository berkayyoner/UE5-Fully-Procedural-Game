#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "AedirDevTools.generated.h"

class AAedirPlayerCharacter;
class UWorld;

DECLARE_MULTICAST_DELEGATE_OneParam(FAedirDevReported, const FString&);

// Developer console commands used by the player character wrappers. Implemented in non-shipping builds only.
UCLASS()
class AEDIR_API UAedirDevTools : public UObject
{
	GENERATED_BODY()

public:
	// Runs one command by its console name with the raw argument string. Authority only for the commands that change the world.
	static void Execute(AAedirPlayerCharacter* Player, const FString& Command, const FString& Args);

	static void SpawnItem(AAedirPlayerCharacter* Player, const FString& Args);
	static void ListItems(AAedirPlayerCharacter* Player, const FString& Args);
	static void SpawnEnemy(AAedirPlayerCharacter* Player, const FString& Args);
	static void KillAll(AAedirPlayerCharacter* Player, const FString& Args);
	static void SetWeather(AAedirPlayerCharacter* Player, const FString& Args);
	static void Heal(AAedirPlayerCharacter* Player, const FString& Args);
	static void Hurt(AAedirPlayerCharacter* Player, const FString& Args);
	static void God(AAedirPlayerCharacter* Player, const FString& Args);
	static void GiveSkill(AAedirPlayerCharacter* Player, const FString& Args);
	static void SetRace(AAedirPlayerCharacter* Player, const FString& Args);
	static void Wound(AAedirPlayerCharacter* Player, const FString& Args);
	static void ClutchTest(AAedirPlayerCharacter* Player, const FString& Args);
	static void ScaleCheck(AAedirPlayerCharacter* Player, const FString& Args);
	static void BloodTest(AAedirPlayerCharacter* Player, const FString& Args);
	static void DebugBody(AAedirPlayerCharacter* Player, const FString& Args);
	static void Help(AAedirPlayerCharacter* Player, const FString& Args);
	static void SetStat(AAedirPlayerCharacter* Player, const FString& Args);
	static void PrintStats(AAedirPlayerCharacter* Player, const FString& Args);
	static void Push(AAedirPlayerCharacter* Player, const FString& Args);
	static void Knockdown(AAedirPlayerCharacter* Player, const FString& Args);
	// SetHealth <value> / SetBlood <value>: of the one clicked in the console, or else the player's own.
	static void SetHealthOrBlood(AAedirPlayerCharacter* Player, const FString& Args, bool bBlood);
	// AI [0|1]: the ones nobody plays wait where they are and fight nobody (0), or go on (1); toggles without a value.
	static void ToggleAI(AAedirPlayerCharacter* Player, const FString& Args);
	// Freeze: holds the one clicked in the console (a body or a thing) still as it is now, where it is; again lets it go.
	static void Freeze(AAedirPlayerCharacter* Player, const FString& Args);
	// Sparks [strength 0-1]: the sparks of steel struck on steel, an arm's length in front of the player at chest height.
	static void Sparks(AAedirPlayerCharacter* Player, const FString& Args);
	static void FallTest(AAedirPlayerCharacter* Player, const FString& Args);
	static void GaitInfo(AAedirPlayerCharacter* Player, const FString& Args);
	static void ReachTest(AAedirPlayerCharacter* Player, const FString& Args);
	static void CrouchTest(AAedirPlayerCharacter* Player, const FString& Args);
	static void PlaceWall(AAedirPlayerCharacter* Player, const FString& Args);
	static void FaceTree(AAedirPlayerCharacter* Player, const FString& Args);
	static void AutoMove(AAedirPlayerCharacter* Player, const FString& Args);
	static void ShotCam(AAedirPlayerCharacter* Player, const FString& Args);
	static void PlaceItem(AAedirPlayerCharacter* Player, const FString& Args);
	static void PoseArm(AAedirPlayerCharacter* Player, const FString& Args);
	static void GripInfo(AAedirPlayerCharacter* Player, const FString& Args);
	// JitterProbe <seconds> <label>: measures how much the hands and the held item shake, in the body's own frame.
	static void JitterProbe(AAedirPlayerCharacter* Player, const FString& Args);
	// HipProbe <seconds> <label>: how far the hips are from where the pose has them, and the most they jump in a frame.
	static void HipProbe(AAedirPlayerCharacter* Player, const FString& Args);
	// ItemProbe <seconds> <label>: the fastest every loose item near the body goes in that time, and how far it ends from where it lay.
	static void ItemProbe(AAedirPlayerCharacter* Player, const FString& Args);
	// HoldGap: for what each hand holds, how far the palm and the finger tips are from the model shown (its box), in cm.
	static void HoldGap(AAedirPlayerCharacter* Player, const FString& Args);
	// GrabPiece: steps up to the part cut off last, looks at it and puts out the right hand as the player would; two seconds
	// on, says what the hand holds.
	static void GrabPiece(AAedirPlayerCharacter* Player, const FString& Args);
	// ClothGap <part of the worn model's name>: as the body stands now, how far that garment's points between the crotch and
	// the waist stand off the nearest skin, by the way they face (back, back-side, side, front).
	static void ClothGap(AAedirPlayerCharacter* Player, const FString& Args);
	// GripProbe <seconds> <label>: the second hand on what the first holds, seen from the weapon every frame: how far it
	// slides along and round it and how far it turns from where it took hold, and how crooked its knuckles lie to the handle.
	static void GripProbe(AAedirPlayerCharacter* Player, const FString& Args);
	// MouseDrive <hand 0|1> <seconds> <ampX> <ampY> <hz>: moves the mouse in a figure for that hand, as a player swinging would.
	static void MouseDrive(AAedirPlayerCharacter* Player, const FString& Args);

	// Spawns hostile bandits in a row centred on Center, facing FacePoint. Works in every build, fast travel ambushes use it too. Returns the number spawned.
	// Armed ones carry WeaponId from the item catalog, or one of the bandits' weapons at random when it is none.
	static int32 SpawnBandits(UWorld* World, const FVector& Center, const FVector& FacePoint, int32 Count, bool bArmed, FName WeaponId = NAME_None);
	// SpawnArmedEnemy [count] [weapon]: armed bandits facing the player, with the catalog weapon named, or each a random one.
	static void SpawnArmedEnemy(AAedirPlayerCharacter* Player, const FString& Args);

	// Every dev command report is also sent here, so the in-game console can show it.
	static FAedirDevReported& OnReported();
};
