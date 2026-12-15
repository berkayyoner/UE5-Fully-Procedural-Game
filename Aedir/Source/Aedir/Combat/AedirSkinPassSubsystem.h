#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "AedirSkinPassSubsystem.generated.h"

struct FBodyInstance;
class FAedirSkinPassCallback;

// A fast edge goes through the skin and is stopped by the muscle under it. The bodies' shapes end at the skin, so the
// physics is told, pair by pair, how deep the one may go into the other before they push each other apart; what is not told
// of stops at the skin as ever.
UCLASS()
class AEDIR_API UAedirSkinPassSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAedirSkinPassSubsystem, STATGROUP_Tickables); }
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override { return WorldType == EWorldType::Game || WorldType == EWorldType::PIE; }

	// Lets the weapon this deep into the body part for this long.
	void LetIn(const FBodyInstance* Weapon, const FBodyInstance* Part, float DepthCm, float Seconds);
	// Let in already, it stays let in for this long more. Says whether it was.
	bool KeepIn(const FBodyInstance* Weapon, const FBodyInstance* Part, float Seconds);
	// How deep the weapon may go into the part now, 0 when it stops at the skin.
	float GetDepth(const FBodyInstance* Weapon, const FBodyInstance* Part) const;

private:
	struct FPass
	{
		// The physics' own names for the two bodies: compared only, never read through.
		const void* Weapon = nullptr;
		const void* Part = nullptr;
		float DepthCm = 0.f;
		double Until = 0.0;
	};
	TArray<FPass> Passes;
	FAedirSkinPassCallback* Callback = nullptr;
	bool bToldEmpty = true;

	static const void* NameOf(const FBodyInstance* Body);
	FPass* Find(const FBodyInstance* Weapon, const FBodyInstance* Part);
};
