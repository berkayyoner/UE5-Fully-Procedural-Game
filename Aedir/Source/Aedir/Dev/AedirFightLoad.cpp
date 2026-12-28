#include "Aedir.h"

#include "Components/CapsuleComponent.h"
#include "Creature/AedirStatsComponent.h"
#include "Creature/AedirWayFinder.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Npc/AedirNpc.h"
#include "Physics/AedirBalanceComponent.h"

// The same fight every time, for comparing what a frame costs: pairs of foes at fixed places, too far from the next pair to join
// it, none of them hurt, so the fight goes on as long as it is measured. The chance everything draws on starts anew with it.
// Run with a fixed step (-UseFixedTimeStep -FPS=30), so the same stretch of game time is the same number of frames.
namespace
{
	constexpr float FightLoadPairRoomCm = 800.f;
	constexpr float FightLoadApartCm = 220.f;
	constexpr int32 FightLoadAcross = 5;
	TArray<TWeakObjectPtr<AAedirNpc>> FightLoadPeople;

	AAedirNpc* FightLoadSpawn(UWorld* World, const FVector& Where, float Yaw, bool bEnemy, int32 Number, FName Weapon)
	{
		FVector Ground = Where;
		FAedirWayFinder::FindGround(World, Where, 500.f, 1500.f, nullptr, Ground);
		const FTransform At(FRotator(0.f, Yaw, 0.f), Ground + FVector(0.0, 0.0, AAedirNpc::StaticClass()->GetDefaultObject<AAedirNpc>()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.0));
		AAedirNpc* Npc = World->SpawnActorDeferred<AAedirNpc>(AAedirNpc::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
		if (Npc)
		{
			Npc->Role_Npc = bEnemy ? EAedirNpcRole::Enemy : EAedirNpcRole::Follower;
			Npc->NpcName = FText::FromString(FString::Printf(TEXT("%s %d"), bEnemy ? TEXT("Foe") : TEXT("Friend"), Number));
			Npc->StartWeapon = Weapon;
			Npc->FinishSpawning(At);
			Npc->SetAggression(0.7f);
			if (Npc->Stats)
			{
				Npc->Stats->bInvulnerable = true;
			}
			FightLoadPeople.Add(Npc);
		}
		return Npc;
	}

	FAutoConsoleCommandWithWorldAndArgs CmdAedirFightLoad(TEXT("aedir.FightLoad"), TEXT("The same fight of pairs at fixed places every time: <pairs> <seed> <x m> <y m> <yaw> of the near side's middle; every other pair has swords. 'state' logs how the fight stands."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World || Args.IsEmpty())
			{
				return;
			}
			if (Args[0] == TEXT("state"))
			{
				int32 Alive = 0;
				int32 Down = 0;
				int32 Pairs = 0;
				double Apart = 0.0;
				double Moved = 0.0;
				for (int32 Index = 0; Index < FightLoadPeople.Num(); ++Index)
				{
					const AAedirNpc* One = FightLoadPeople[Index].Get();
					const AAedirNpc* Other = FightLoadPeople.IsValidIndex(Index ^ 1) ? FightLoadPeople[Index ^ 1].Get() : nullptr;
					if (!One)
					{
						continue;
					}
					++Alive;
					Down += One->Balance && One->Balance->IsRagdoll() ? 1 : 0;
					Moved += One->GetVelocity().Size2D();
					if (Other && (Index & 1) == 0)
					{
						++Pairs;
						Apart += FVector::Dist2D(One->GetActorLocation(), Other->GetActorLocation());
					}
				}
				UE_LOG(LogAedir, Display, TEXT("[FightLoad] state: %d people, %d down, pairs %.0f cm apart, moving at %.0f cm/s, frame %llu, step %.2f ms"), Alive, Down, Apart / FMath::Max(Pairs, 1), Moved / FMath::Max(Alive, 1), GFrameCounter, World->GetDeltaSeconds() * 1000.f);
				return;
			}
			if (Args.Num() < 5)
			{
				return;
			}
			const int32 Pairs = FMath::Clamp(FCString::Atoi(*Args[0]), 1, 60);
			const int32 Seed = FCString::Atoi(*Args[1]);
			for (const TWeakObjectPtr<AAedirNpc>& Old : FightLoadPeople)
			{
				if (Old.IsValid())
				{
					Old->Destroy();
				}
			}
			FightLoadPeople.Reset();
			FMath::RandInit(Seed);
			FMath::SRandInit(Seed);
			const double Begun = FPlatformTime::Seconds();
			const FVector Near(FCString::Atod(*Args[2]) * 100.0, FCString::Atod(*Args[3]) * 100.0, 0.0);
			const float Yaw = FCString::Atof(*Args[4]);
			const FVector Ahead = FRotator(0.f, Yaw, 0.f).Vector();
			const FVector Right(-Ahead.Y, Ahead.X, 0.0);
			for (int32 Pair = 0; Pair < Pairs; ++Pair)
			{
				const FVector Middle = Near + Ahead * ((Pair / FightLoadAcross + 1) * FightLoadPairRoomCm) + Right * ((Pair % FightLoadAcross - (FightLoadAcross - 1) * 0.5f) * FightLoadPairRoomCm);
				const FName Weapon = Pair % 2 == 0 ? FName(TEXT("BloodySword")) : NAME_None;
				FightLoadSpawn(World, Middle - Right * (FightLoadApartCm * 0.5f), Yaw + 90.f, false, Pair, Weapon);
				FightLoadSpawn(World, Middle + Right * (FightLoadApartCm * 0.5f), Yaw - 90.f, true, Pair, Weapon);
			}
			UE_LOG(LogAedir, Display, TEXT("[FightLoad] %d pairs, seed %d, %d people stand, made in %.1f ms"), Pairs, Seed, FightLoadPeople.Num(), (FPlatformTime::Seconds() - Begun) * 1000.0);
		}));
}
