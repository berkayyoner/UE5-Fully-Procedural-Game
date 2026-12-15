#include "Combat/AedirSkinPassSubsystem.h"

#include "Aedir.h"
#include "Chaos/ContactModification.h"
#include "Chaos/ParticleHandle.h"
#include "Chaos/SimCallbackObject.h"
#include "Chaos/SimCallbackInput.h"
#include "Engine/World.h"
#include "PBDRigidsSolver.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"

#include <atomic>

namespace
{
	TAutoConsoleVariable<int32> CVarAedirSkinPass(TEXT("aedir.SkinPass"), 1, TEXT("A fast edge goes through the skin to the muscle (1) or stops at the skin as everything else does (0). 2 also says how deep each went; 3 says it with the edge stopped at the skin."));

	// An edge come to rest in the cut is not thrown out of it: the skin closes on it over this long.
	constexpr float SkinPassEaseSeconds = 1.f;

	struct FAedirSkinPassPair
	{
		const void* Weapon = nullptr;
		const void* Part = nullptr;
		float DepthCm = 0.f;
	};

	struct FAedirSkinPassInput : public Chaos::FSimCallbackInput
	{
		TArray<FAedirSkinPassPair> Pairs;
		bool bOnlyWatch = false;
		void Reset() { Pairs.Reset(); bOnlyWatch = false; }
	};
}

class FAedirSkinPassCallback : public Chaos::TSimCallbackObject<FAedirSkinPassInput, Chaos::FSimCallbackNoOutput, Chaos::ESimCallbackOptions::ContactModification>
{
public:
	// The deepest any edge let in has been since this was last read, in cm (aedir.SkinPass 2 and 3).
	std::atomic<float> DeepestCm{ 0.f };

private:
	virtual void OnContactModification_Internal(Chaos::FCollisionContactModifier& Modifier) override
	{
		const FAedirSkinPassInput* Input = GetConsumerInput_Internal();
		if (!Input || Input->Pairs.IsEmpty())
		{
			return;
		}
		for (Chaos::FContactPairModifier& Contact : Modifier)
		{
			const Chaos::TVec2<Chaos::FGeometryParticleHandle*> Two = Contact.GetParticlePair();
			const void* First = Two[0] ? Two[0]->PhysicsProxy() : nullptr;
			const void* Second = Two[1] ? Two[1]->PhysicsProxy() : nullptr;
			for (const FAedirSkinPassPair& Pair : Input->Pairs)
			{
				if ((Pair.Weapon == First && Pair.Part == Second) || (Pair.Weapon == Second && Pair.Part == First))
				{
					for (int32 Point = 0; Point < Contact.GetNumContacts(); ++Point)
					{
						const float Deep = static_cast<float>(-Contact.GetSeparation(Point));
						if (Deep > DeepestCm.load(std::memory_order_relaxed))
						{
							DeepestCm.store(Deep, std::memory_order_relaxed);
						}
						if (!Input->bOnlyWatch)
						{
							Contact.ModifyTargetSeparation(-Pair.DepthCm, Point);
						}
					}
					break;
				}
			}
		}
	}
};

const void* UAedirSkinPassSubsystem::NameOf(const FBodyInstance* Body)
{
	// A weapon welded into the hand is part of the hand's body, as the physics sees it.
	const FBodyInstance* Root = Body && Body->WeldParent ? Body->WeldParent : Body;
	const FPhysicsActorHandle Handle = Root ? Root->GetPhysicsActor() : nullptr;
	return Handle ? static_cast<const IPhysicsProxyBase*>(Handle) : nullptr;
}

UAedirSkinPassSubsystem::FPass* UAedirSkinPassSubsystem::Find(const FBodyInstance* Weapon, const FBodyInstance* Part)
{
	const void* A = NameOf(Weapon);
	const void* B = NameOf(Part);
	return A && B ? Passes.FindByPredicate([A, B](const FPass& Pass) { return Pass.Weapon == A && Pass.Part == B; }) : nullptr;
}

void UAedirSkinPassSubsystem::LetIn(const FBodyInstance* Weapon, const FBodyInstance* Part, float DepthCm, float Seconds)
{
	const void* A = NameOf(Weapon);
	const void* B = NameOf(Part);
	if (!A || !B || A == B || DepthCm <= 0.f || CVarAedirSkinPass.GetValueOnGameThread() == 0)
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	FPass* Pass = Find(Weapon, Part);
	if (!Pass)
	{
		Pass = &Passes.AddDefaulted_GetRef();
		Pass->Weapon = A;
		Pass->Part = B;
	}
	// Already in deeper, it is not pushed out to the depth of a slower moment.
	Pass->DepthCm = FMath::Max(DepthCm, Now <= Pass->Until ? Pass->DepthCm : 0.f);
	Pass->Until = Now + Seconds;
}

bool UAedirSkinPassSubsystem::KeepIn(const FBodyInstance* Weapon, const FBodyInstance* Part, float Seconds)
{
	FPass* Pass = Find(Weapon, Part);
	if (!Pass)
	{
		return false;
	}
	Pass->Until = FMath::Max(Pass->Until, GetWorld()->GetTimeSeconds() + Seconds);
	return true;
}

float UAedirSkinPassSubsystem::GetDepth(const FBodyInstance* Weapon, const FBodyInstance* Part) const
{
	const FPass* Pass = const_cast<UAedirSkinPassSubsystem*>(this)->Find(Weapon, Part);
	return Pass ? Pass->DepthCm : 0.f;
}

void UAedirSkinPassSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const double Now = GetWorld()->GetTimeSeconds();
	Passes.RemoveAll([Now](const FPass& Pass) { return Now > Pass.Until + SkinPassEaseSeconds; });
	if (Passes.IsEmpty() && bToldEmpty)
	{
		return;
	}
	if (!Callback)
	{
		FPhysScene* Scene = GetWorld()->GetPhysicsScene();
		if (!Scene || !Scene->GetSolver())
		{
			return;
		}
		Callback = Scene->GetSolver()->CreateAndRegisterSimCallbackObject_External<FAedirSkinPassCallback>();
	}
	const int32 Mode = CVarAedirSkinPass.GetValueOnGameThread();
	if (Mode >= 2)
	{
		if (const float Deep = Callback->DeepestCm.exchange(0.f); Deep > 0.f)
		{
			UE_LOG(LogAedir, Display, TEXT("[SkinPass] %d let in, the deepest %.2f cm past the skin"), Passes.Num(), Deep);
		}
	}
	// What was told stands until something else is: the last word, when no edge is in any body, is that none is.
	FAedirSkinPassInput* Input = Callback->GetProducerInputData_External();
	Input->Pairs.Reset();
	Input->bOnlyWatch = Mode == 3;
	for (const FPass& Pass : Passes)
	{
		const float Left = 1.f - FMath::Clamp(static_cast<float>(Now - Pass.Until) / SkinPassEaseSeconds, 0.f, 1.f);
		Input->Pairs.Add({ Pass.Weapon, Pass.Part, Pass.DepthCm * Left });
	}
	bToldEmpty = Passes.IsEmpty();
}

void UAedirSkinPassSubsystem::Deinitialize()
{
	if (Callback)
	{
		if (FPhysScene* Scene = GetWorld() ? GetWorld()->GetPhysicsScene() : nullptr; Scene && Scene->GetSolver())
		{
			Scene->GetSolver()->UnregisterAndFreeSimCallbackObject_External(Callback);
		}
		Callback = nullptr;
	}
	Passes.Reset();
	Super::Deinitialize();
}
