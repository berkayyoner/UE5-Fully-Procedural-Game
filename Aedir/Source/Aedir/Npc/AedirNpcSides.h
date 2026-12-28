#pragma once

#include "CoreMinimal.h"
#include "Npc/AedirNpc.h"

// The rules by which people take sides in a fight and keep to an order in one, on plain numbers, so they can be tested
// without a world.
namespace AedirNpcSides
{
	// How a person thinks of another before either has done anything: the liking between their groups, and up to Spread more
	// or less of their own, the same for the two whichever is asked. From -100 to 100.
	AEDIR_API int32 BaseLiking(float GroupLiking, float Spread, const FString& KeyA, const FString& KeyB);

	// Whether one who sees somebody struck steps in: only for a close friend (above CloseFriendAbove), and never when the one
	// who struck is a close friend too.
	AEDIR_API bool StepsIn(int32 ToVictim, int32 ToAttacker, int32 CloseFriendAbove);

	// Empty hands against a weapon take at least LeastAggression.
	AEDIR_API bool Dares(bool bArmed, bool bAttackerArmed, float Aggression, float LeastAggression);

	struct AEDIR_API FOrderInFight
	{
		EAedirNpcOrder Order = EAedirNpcOrder::Routine;
		// Sent for an item, or called back to the leader and not there yet.
		bool bFetching = false;
		bool bCalledBack = false;
		// It keeps to the order now and lets the foe be.
		bool bKeeping = false;
		float FoeFromPostCm = 0.f;
		float FoeFromLeaderCm = 0.f;
		// It takes up a foe within the first and lets it go beyond the second: from its post, and from its leader.
		FVector2D PostReachCm = FVector2D::ZeroVector;
		FVector2D LeashCm = FVector2D::ZeroVector;
	};

	// Whether a follower does as told instead of fighting the foe it sees.
	AEDIR_API bool KeepsToOrder(const FOrderInFight& State);
}
