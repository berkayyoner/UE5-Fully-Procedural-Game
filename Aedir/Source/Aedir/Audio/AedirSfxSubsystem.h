#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirSfxSubsystem.generated.h"

class USoundBase;
class USoundAttenuation;

// The sounds of a fight: steel on steel, steel and wood on the world, blows on flesh, cuts, stabs, bones, armour, swings
// through the air and bodies into walls. Each kind has a few takes, chosen at random and pitched a little each time.
UENUM()
enum class EAedirSfx : uint8
{
	Clash,
	MetalHit,
	WoodHit,
	WoodCut,
	// A fist on the trunk, the upper arms or the legs, one in the face, and one on a forearm, wrist or hand; each take
	// belongs to a share of the full speed of a punch, and the one nearest the blow's speed is played.
	PunchBody,
	PunchFace,
	PunchForearm,
	BodyImpact,
	Cut,
	Stab,
	Bone,
	Armour,
	Whoosh,
	// Steel scraping along steel, its takes belonging to how fast the blades slide; and a weapon dropped on the ground.
	MetalScrape,
	MetalDrop,
	Count UMETA(Hidden)
};

UCLASS()
class AEDIR_API UAedirSfxSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	// Plays a sound of this kind at a place, as loud and as low as the blow behind it (0 a touch, 1 a full blow). The same
	// kind at the same place is heard only once within a moment. A kind whose takes belong to speeds plays the take nearest
	// SpeedShare (0 the slowest blow, 1 the fastest); left below 0, or for any other kind, a take is chosen at random.
	// PitchScale lowers or raises it on top of that (1 as recorded).
	static void Play(const UObject* WorldContext, EAedirSfx Kind, const FVector& Location, float Strength, float SpeedShare = -1.f, float PitchScale = 1.f);

	static const TCHAR* GetName(EAedirSfx Kind);

	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

private:
	void PlayAt(EAedirSfx Kind, const FVector& Location, float Strength, float SpeedShare, float PitchScale);
	const TArray<TObjectPtr<USoundBase>>& GetTakes(EAedirSfx Kind);

	// Every take of every kind, kept loaded; Takes holds them by kind.
	UPROPERTY()
	TArray<TObjectPtr<USoundBase>> AllTakes;
	TArray<TObjectPtr<USoundBase>> Takes[static_cast<int32>(EAedirSfx::Count)];
	// The speed share each loaded take of a kind belongs to, for the kinds that have them.
	TArray<float> TakeSpeeds[static_cast<int32>(EAedirSfx::Count)];
	bool bLoaded[static_cast<int32>(EAedirSfx::Count)] = {};
	// Every take of every kind, loaded in the background as the world begins, so the first blow of a kind does not stop
	// the game to read its sounds from disk; held for as long as the world is.
	TSharedPtr<struct FStreamableHandle> TakesPreload;

	UPROPERTY()
	TObjectPtr<USoundAttenuation> Attenuation;

	struct FRecent
	{
		EAedirSfx Kind;
		FVector Location;
		double Time;
	};
	TArray<FRecent> Recent;
};
