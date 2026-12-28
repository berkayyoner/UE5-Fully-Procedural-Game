#include "Aedir.h"

#include "Chaos/Collision/CollisionConstraintAllocator.h"
#include "Chaos/Collision/ParticlePairMidPhase.h"
#include "Chaos/PBDRigidsEvolutionGBF.h"
#include "Components/PrimitiveComponent.h"
#include "Creature/AedirCreature.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Items/AedirItemActor.h"
#include "PBDRigidsSolver.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"

// What fills the physics' collision finding: every pair of bodies it holds after the last step, put in kinds.
namespace
{
	struct FPairSide
	{
		const AActor* Actor = nullptr;
		FString Kind;
		FString Part;
	};

	FPairSide PairSide(const Chaos::FGeometryParticleHandle* Particle)
	{
		FPairSide Side;
		Side.Kind = TEXT("unknown");
		const IPhysicsProxyBase* Proxy = Particle ? Particle->PhysicsProxy() : nullptr;
		if (!Proxy || Proxy->GetType() != EPhysicsProxyType::SingleParticleProxy)
		{
			return Side;
		}
		const Chaos::FSingleParticlePhysicsProxy* Single = static_cast<const Chaos::FSingleParticlePhysicsProxy*>(Proxy);
		const FBodyInstance* Body = FPhysicsUserData::Get<FBodyInstance>(Single->GetGameThreadAPI().UserData());
		const UPrimitiveComponent* Component = Body ? Body->OwnerComponent.Get() : nullptr;
		if (!Component)
		{
			return Side;
		}
		Side.Actor = Component->GetOwner();
		Side.Part = Body->BodySetup.IsValid() && !Body->BodySetup->BoneName.IsNone() ? Body->BodySetup->BoneName.ToString() : Component->GetName();
		const AAedirItemActor* Item = Cast<AAedirItemActor>(Side.Actor);
		if (Cast<AAedirCreature>(Side.Actor))
		{
			Side.Kind = Component->IsA<USkeletalMeshComponent>() ? TEXT("body") : FString(TEXT("creature ")) + Component->GetClass()->GetName();
		}
		else if (Item)
		{
			Side.Kind = Item->IsHeld() ? TEXT("held item") : TEXT("loose item");
		}
		else
		{
			Side.Kind = Component->GetClass()->GetName();
			Side.Part = (Side.Actor ? Side.Actor->GetName() + TEXT(".") : FString()) + Component->GetName();
		}
		return Side;
	}

	struct FPairCount
	{
		int32 Pairs = 0;
		int32 Asleep = 0;
		int32 Contacts = 0;
	};

	void LogPairs(const TCHAR* Title, TMap<FString, FPairCount>& Counts, int32 Most)
	{
		Counts.ValueSort([](const FPairCount& A, const FPairCount& B) { return A.Pairs > B.Pairs; });
		int32 Shown = 0;
		for (const TPair<FString, FPairCount>& Entry : Counts)
		{
			if (Shown++ >= Most)
			{
				break;
			}
			UE_LOG(LogAedir, Display, TEXT("[PairCensus] %s %s: %d pairs, %d asleep, %d touching"), Title, *Entry.Key, Entry.Value.Pairs, Entry.Value.Asleep, Entry.Value.Contacts);
		}
	}

	FAutoConsoleCommandWithWorldAndArgs CmdAedirPairCensus(TEXT("aedir.PairCensus"), TEXT("Counts the pairs of bodies the physics weighs for collision, by kind and by part: [lines per list, 25 by default]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			// Between frames, when the physics has ended its steps, its pairs can be read from here.
			FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
			Chaos::FPBDRigidsSolver* Solver = Scene ? Scene->GetSolver() : nullptr;
			if (!Solver || !Solver->GetEvolution())
			{
				return;
			}
			const int32 Most = Args.IsValidIndex(0) ? FMath::Max(FCString::Atoi(*Args[0]), 1) : 25;
			TMap<FString, FPairCount> Kinds;
			TMap<FString, FPairCount> OwnParts;
			TMap<FString, FPairCount> Fixed;
			FPairCount All;
			Solver->GetEvolution()->GetCollisionConstraints().GetConstraintAllocator().VisitMidPhases([&](Chaos::FParticlePairMidPhase& Pair)
			{
				if (!Pair.IsValid())
				{
					return Chaos::ECollisionVisitorResult::Continue;
				}
				FPairSide A = PairSide(Pair.GetParticle0());
				FPairSide B = PairSide(Pair.GetParticle1());
				if (B.Kind < A.Kind || (B.Kind == A.Kind && B.Part < A.Part))
				{
					Swap(A, B);
				}
				int32 Contacts = 0;
				Pair.VisitConstCollisions([&Contacts](const Chaos::FPBDCollisionConstraint&)
				{
					++Contacts;
					return Chaos::ECollisionVisitorResult::Continue;
				});
				const auto Add = [&Pair, Contacts](FPairCount& Count)
				{
					++Count.Pairs;
					Count.Asleep += Pair.IsSleeping() ? 1 : 0;
					Count.Contacts += Contacts > 0 ? 1 : 0;
				};
				const bool bOwn = A.Actor && A.Actor == B.Actor;
				Add(All);
				Add(Kinds.FindOrAdd((bOwn ? TEXT("same owner: ") : TEXT("")) + A.Kind + TEXT(" - ") + B.Kind));
				if (bOwn && A.Kind == TEXT("body"))
				{
					Add(OwnParts.FindOrAdd(A.Part + TEXT(" - ") + B.Part));
				}
				for (const FPairSide* Side : { &A, &B })
				{
					if (Side->Actor && !Cast<AAedirCreature>(Side->Actor) && !Cast<AAedirItemActor>(Side->Actor))
					{
						Add(Fixed.FindOrAdd(Side->Kind + TEXT(" ") + Side->Part));
					}
				}
				return Chaos::ECollisionVisitorResult::Continue;
			});
			UE_LOG(LogAedir, Display, TEXT("[PairCensus] in all %d pairs, %d asleep, %d touching"), All.Pairs, All.Asleep, All.Contacts);
			LogPairs(TEXT("kind"), Kinds, Most);
			LogPairs(TEXT("own body"), OwnParts, Most);
			LogPairs(TEXT("world"), Fixed, Most);
		}));
}
