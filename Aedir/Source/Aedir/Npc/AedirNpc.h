#pragma once

#include "CoreMinimal.h"
#include "Creature/AedirCreature.h"
#include "AedirNpc.generated.h"

class AAedirItemActor;
class AAedirPlayerCharacter;

UENUM(BlueprintType)
enum class EAedirNpcRole : uint8
{
	Neutral,
	Follower,
	Enemy
};

UENUM(BlueprintType)
enum class EAedirNpcOrder : uint8
{
	Routine,
	Following,
	Waiting,
	GoingTo
};

UENUM(BlueprintType)
enum class EAedirNpcAction : uint8
{
	None,
	Follow,
	Stay,
	PartWays,
	Compliment,
	Threaten,
	GiveHeld,
	AskHelp,
	GoThere
};

// What one player has done to this person so far, from -100 to 100.
USTRUCT()
struct AEDIR_API FAedirNpcRelationship
{
	GENERATED_BODY()

	UPROPERTY()
	FString PlayerKey;

	UPROPERTY()
	int32 Value = 0;
};

struct FAedirDialogueTopic
{
	FText Label;
	FText Response;
	EAedirNpcAction Action = EAedirNpcAction::None;
	bool bEndsTalk = false;
};

// A person of the world: stands about, needs food and water, sees its enemies, follows when asked, and talks unless it is out for blood.
UCLASS()
class AEDIR_API AAedirNpc : public AAedirCreature
{
	GENERATED_BODY()

public:
	// Fists, and a one-handed blade, moved as the player moves them: by a hand on a mouse, here the fighting mind's.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Aedir|Fists")
	TObjectPtr<class UAedirFistArms> FistArms;

	AAedirNpc(const FObjectInitializer& ObjectInitializer);

	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc")
	EAedirNpcRole Role_Npc = EAedirNpcRole::Neutral;

	// A placed NPC with a name takes its role, biography and weapon from these when the game starts.
	UPROPERTY(Replicated, EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc")
	FText NpcName;

	// How aggressive they are, 0 to 1: the more, the less they wait between one swing and the next, from a second down to a
	// tenth of one. Below 0 it is chosen at random as they come into the world.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc")
	float Aggression = -1.f;

	// A looter strips the armour it lacks off the dead once the fight is over. Below 0 it is chosen as they come into the
	// world, LooterChance of the time; 0 never, 1 always.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc")
	int32 Looter = -1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc", meta=(ClampMin="0", ClampMax="1"))
	float LooterChance = 0.3f;

	// In a fight, a weapon with empty hands or a piece of armour it lacks is gone for when it lies at most this share of the
	// way to the foe (0.5: twice as near as the foe).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc", meta=(ClampMin="0", ClampMax="1"))
	float FightLootShare = 0.5f;

	// A weapon or anything else let go of lies at least this long (seconds, from the first to the second, each body its own)
	// before a person goes to take it up.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc")
	FVector2D DroppedItemWaitSeconds = FVector2D(2.0, 3.5);

	bool HasLainLongEnough(const AAedirItemActor* Item) const;

	bool IsLooter() const { return Looter > 0; }

	// Aggression 0 to 1, and how long it waits between swings that comes from it.
	void SetAggression(float Share);

	// The catalog id of the weapon they carry from the start, or none.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc")
	FName StartWeapon;

	// A word to someone passing within this distance, looking this way, every so many seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter")
	float ChatterRemarkRangeCm = 420.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter")
	float ChatterRemarkMinSeconds = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter")
	float ChatterRemarkMaxSeconds = 70.f;

	// Two idle people closer than this stop and talk, every so many seconds, and break off when one is further than the
	// second distance; between lines a short pause.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter")
	float ChatterTalkRangeCm = 250.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter")
	float ChatterTalkLeaveCm = 380.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter")
	float ChatterTalkMinSeconds = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter")
	float ChatterTalkMaxSeconds = 120.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter")
	float ChatterPauseSeconds = 0.6f;

	// A friend in sight is told how it looks: tired out at this share of its blood or less, badly hurt below the second or
	// with a broken bone, all but bled white at the third or less. Looked for this often (s); the same friend is not told
	// again for so long (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter", meta=(ClampMin="0", ClampMax="1"))
	float ChatterWornBlood = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter", meta=(ClampMin="0", ClampMax="1"))
	float ChatterHurtBlood = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter", meta=(ClampMin="0", ClampMax="1"))
	float ChatterDyingBlood = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter", meta=(ClampMin="0.2", Units="s"))
	float ChatterHurtLookSeconds = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Chatter", meta=(ClampMin="0", Units="s"))
	float ChatterHurtRepeatSeconds = 90.f;

	UPROPERTY(Replicated, BlueprintReadOnly, Category="Aedir|Npc")
	EAedirNpcOrder Order = EAedirNpcOrder::Routine;

	UPROPERTY(Replicated)
	TObjectPtr<AAedirCreature> Leader;

	UPROPERTY(Replicated)
	TArray<FAedirNpcRelationship> Relationships;

	// Who they are, what they say about themselves.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc", meta=(MultiLine=true))
	FText Biography;

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	void InitNpc(EAedirNpcRole NewRole, const FText& NewName, const FText& NewBiography);

	int32 GetRelationship(const FString& PlayerKey) const;
	void ChangeRelationship(const FString& PlayerKey, int32 Delta);
	FText GetStandingText(const FString& PlayerKey) const;

	bool CanTalkTo(const AAedirCreature* Other) const;
	FText GetGreeting(const AAedirPlayerCharacter* Player) const;
	void BuildTopics(const AAedirPlayerCharacter* Player, TArray<FAedirDialogueTopic>& OutTopics) const;

	// Server only.
	void PerformAction(AAedirPlayerCharacter* Player, EAedirNpcAction Action);
	void OnAttackedBy(AAedirCreature* Attacker);

	bool TakesOrdersFrom(const AAedirPlayerCharacter* Player) const;

	// Server only. Goes to the spot and waits there until told to follow again.
	void OrderGoTo(AAedirPlayerCharacter* Player, const FVector& Where);

	// Server only. Goes for the item, takes it and puts it on, then follows again.
	void OrderFetch(AAedirPlayerCharacter* Player, AAedirItemActor* Item);

	// Server only. What they carry and wear, by catalog id, and the same gear given back to them after a load.
	void CollectGear(TArray<FName>& OutGear) const;
	void RestoreGear(const TArray<FName>& Gear);

	// In a conversation the NPC stands, turns to face whoever it talks to and keeps its eyes on them, its head moving as it speaks.
	void BeginConversation(AAedirCreature* With);
	void EndConversation();
	void Speak(const FText& Line);
	bool IsInConversation() const { return TalkPartner.IsValid(); }

	// Says a line aloud: it shows as a subtitle to anyone within earshot and the head moves with it.
	void SayLine(const FText& Line, bool bToPlayer = false);
	// Given up: says so aloud, begging or yielding as fits the moment.
	void SaySurrender();
	bool IsAlive() const;

	void SetHome(const FVector& Location, float Yaw);
	const FVector& GetHomeLocation() const { return HomeLocation; }
	float GetHomeYaw() const { return HomeYaw; }

private:
	void UpdateConversation(float DeltaSeconds);

	// Remarks to the player, shouts in a fight and talks with other NPCs.
	void UpdateChatter(float DeltaSeconds);
	bool IsFreeToChat() const;
	void EndChat();
	void RemarkOnBlow();
	TWeakObjectPtr<AAedirNpc> ChatPartner;
	int32 ChatTalk = INDEX_NONE;
	int32 ChatLine = 0;
	float ChatWait = 0.f;
	float LineSeconds = 0.f;
	float RemarkTimer = FMath::FRandRange(5.f, 25.f);
	TWeakObjectPtr<const AAedirCreature> LastHurtRemarked;
	double LastHurtRemarkTime = -1000.0;
	float HurtLookTimer = 0.f;
	float TalkTimer = FMath::FRandRange(8.f, 40.f);
	TWeakObjectPtr<AAedirCreature> TalkPartner;
	float SpeakSeconds = 0.f;
	float TalkSeconds = 0.f;

	void UpdateOrders(float DeltaSeconds);
	void UpdateNeeds(float DeltaSeconds);
	void FollowTo(const FVector& Where, float StopDistance, float RunDistance, float DeltaSeconds);
	void UpdateWeaponReadiness(float DeltaSeconds);
	void UpdateItemSearch(float DeltaSeconds);
	void UpdateFetch(float DeltaSeconds);
	void FinishFetch(AAedirItemActor* Item);
	void GiveUpFetch();
	void ClearFetch();
	bool HasWeapon() const;
	bool LacksItem(const AAedirItemActor* Item) const;
	bool CanSeeItem(const AAedirItemActor* Item) const;
	bool IsStuckOnTheWay(float DistanceLeft, float DeltaSeconds);
	FText PickRumour(const FString& PlayerKey) const;

	FVector HomeLocation = FVector::ZeroVector;
	float HomeYaw = 0.f;
	bool bHasHome = false;
	float NextComplimentTime = 0.f;
	float BestLeaderDistance = BIG_NUMBER;
	float NoProgressSeconds = 0.f;

	UPROPERTY(Transient)
	TObjectPtr<AAedirItemActor> FetchItem;

	bool bFetchOrdered = false;
	int32 FetchReaches = 0;
	FVector GoToGoal = FVector::ZeroVector;
	float BestWayDistance = BIG_NUMBER;
	float WayStuckSeconds = 0.f;
	float CalmSeconds = 0.f;
	float ItemSearchTimer = 0.f;
	TMap<TWeakObjectPtr<AAedirItemActor>, double> ItemsGivenUp;

	// Something on the ground gone for in the middle of a fight.
	bool bFightLoot = false;
	float FightLootTimer = 0.f;
	void UpdateFightLoot(float DeltaSeconds);

	// A dead body being stripped: whose, of which part, by which hand, and for how long it has been held.
	TWeakObjectPtr<AAedirCreature> LootBody;
	FName LootBone;
	float LootHeldSeconds = 0.f;
	float LootSearchTimer = 0.f;
	bool UpdateCorpseLoot(float DeltaSeconds);
};
