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

// What one player, or another person of the world (by "Npc:" and the name), has done to this person so far, from -100 to 100.
USTRUCT()
struct AEDIR_API FAedirNpcRelationship
{
	GENERATED_BODY()

	UPROPERTY()
	FString PlayerKey;

	UPROPERTY()
	int32 Value = 0;
};

// A run of blows planned before the first is thrown: how many sweeps of the mouse follow one another before the guard is
// taken again, and how many times the usual wait it keeps its guard after it.
struct FAedirNpcCombo
{
	int32 Blows = 1;
	float RestShare = 1.f;
};

struct FAedirDialogueTopic
{
	FText Label;
	FText Response;
	EAedirNpcAction Action = EAedirNpcAction::None;
	bool bEndsTalk = false;
	// Told to a follower: these alone are offered when only the orders are asked for.
	bool bOrder = false;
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

	// A run of blows against a foe in the fight stance (which guards it in part) has between the first pair of blows at no
	// aggression and the second at the most; against one out of it, its hands down, the third, thrown back to back to bring
	// it down quickly.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo")
	FIntPoint ComboBlowsCalmMinMax = FIntPoint(1, 2);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo")
	FIntPoint ComboBlowsFierceMinMax = FIntPoint(4, 5);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo")
	FIntPoint ComboBlowsOpenFoeMinMax = FIntPoint(4, 6);

	// A foe whose health, senses or breath is below this share looks less and less able to defend itself: the aggression a
	// run is planned with rises by up to ComboFoeWeakAggression as the lowest of them goes to none.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo", meta=(ClampMin="0.01", ClampMax="1"))
	float ComboFoeWeakFrom = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo", meta=(ClampMin="0", ClampMax="1"))
	float ComboFoeWeakAggression = 0.6f;

	// Its own breath below ComboTiredFrom of its stamina, a run is shortened down to ComboTiredBlowsShare of its blows with
	// none left, and the guard after it kept up to ComboTiredRestShare times as long.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo", meta=(ClampMin="0.01", ClampMax="1"))
	float ComboTiredFrom = 0.6f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo", meta=(ClampMin="0", ClampMax="1"))
	float ComboTiredBlowsShare = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo", meta=(ClampMin="1"))
	float ComboTiredRestShare = 2.f;

	// Bare-handed, a blow of the run sweeps the mouse this share of the way over to the far side, where the other fist is
	// then drawn back for the next; the last sweeps ComboLastSweepAcross of the way before the mouse comes back to the middle.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo", meta=(ClampMin="0", ClampMax="1"))
	float ComboSweepAcross = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo", meta=(ClampMin="0", ClampMax="1"))
	float ComboLastSweepAcross = 1.f;

	// The run goes on while the foe stays within the reach of the blow and this much more (cm, at the body's own scale):
	// the feet step in after it as the next sweep is thrown.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Combo", meta=(ClampMin="0", Units="cm"))
	float ComboReachSlackCm = 40.f;

	// How many blows the next run against that foe has, from its own aggression, the foe's stance and state and its own
	// breath. Logged under aedir.NpcComboLog.
	FAedirNpcCombo PlanCombination(const AAedirCreature* Foe) const;
	static bool IsComboLogOn();
	// For aedir.NpcComboLog: one sweep of the mouse in a run, and the run's end back on guard.
	void LogComboSweep(int32 Blow, int32 Blows, const FVector2D& From, const FVector2D& To, bool bBlade) const;
	void LogComboGuard(int32 Thrown, int32 Blows, const TCHAR* Why, float DistanceCm) const;

	// Its own weapon struck or fallen out of its hand is gone back for before it runs: as long as it lies within RearmReachCm,
	// for RearmMostSeconds at the most, fists up until it has lain as long as any dropped thing (DroppedItemWaitSeconds).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc", meta=(ClampMin="0", Units="cm"))
	float RearmReachCm = 500.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc", meta=(ClampMin="0", Units="s"))
	float RearmMostSeconds = 10.f;

	bool MayRearm() const;

	// Someone thought of above this (of 100) is a close friend: only for a close friend does it step into a fight, and not
	// when the other one is a close friend as well. Everyone else watches.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Sides", meta=(ClampMin="-100", ClampMax="100"))
	int32 CloseFriendAbove = 50;

	// How far off it steps in or stops to watch.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Sides", meta=(ClampMin="0", Units="cm"))
	float RallyRangeCm = 2500.f;

	// With no weapon it steps in against an armed one only from this aggression up. A follower defends its leader all the same.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Sides", meta=(ClampMin="0", ClampMax="1"))
	float UnarmedRallyAggression = 0.6f;

	// Watching: so long after the last blow it saw, or after the two leave off; and how fast it turns to them (deg/s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Sides", meta=(ClampMin="0", Units="s"))
	float WatchFightSeconds = 8.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Sides", meta=(ClampMin="0", Units="s"))
	float WatchAfterFightSeconds = 3.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Sides", meta=(ClampMin="0", Units="deg"))
	float WatchTurnSpeed = 180.f;

	// A follower told to wait fights only what comes within the first of its post and leaves it beyond the second; one that
	// follows does the same by the distance from its leader.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Orders")
	FVector2D FollowerPostReachCmMinMax = FVector2D(350.0, 550.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Orders")
	FVector2D FollowerLeashCmMinMax = FVector2D(1500.0, 2000.0);

	// Pushed or drawn further than this from its post it goes back there.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Orders", meta=(ClampMin="0", Units="cm"))
	float FollowerPostSlackCm = 150.f;

	// Told to follow in the middle of a fight it leaves its foe until it is this near its leader.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Npc|Orders", meta=(ClampMin="0", Units="cm"))
	float CalledBackNearCm = 300.f;

	// What this person thinks of another, a player or not, from -100 to 100: how their groups stand, their own liking, and
	// all that has passed between them.
	int32 GetRelationshipTo(const AAedirCreature* Other) const;
	void SetRelationshipTo(const AAedirCreature* Other, int32 Value);
	bool IsCloseFriendOf(const AAedirCreature* Other) const;
	static FString GetPersonKey(const AAedirCreature* Person);

	// Server only. Somebody was struck: those about who see it step in for a close friend or stop and watch.
	static void TellWitnesses(AAedirCreature* Victim, AAedirCreature* Attacker);
	// A foe of its group that is not after it, nor after a close friend, is left alone (and its fight watched).
	bool LeavesFightAlone(AAedirCreature* Foe);
	bool IsWatchingFight() const;
	AAedirCreature* GetWatchedFighter() const;
	bool IsFighting() const;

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

	void WatchFight(AAedirCreature* One, AAedirCreature* Other);
	bool UpdateWatching(float DeltaSeconds);
	TWeakObjectPtr<AAedirCreature> WatchedFighters[2];
	double WatchUntil = 0.0;

	// In a fight a follower still does as it is told: true while it keeps to the order and lets the foe be.
	bool UpdateOrderInFight(float DeltaSeconds);
	void SetPost(const FVector& Where);
	FVector PostLocation = FVector::ZeroVector;
	bool bHasPost = false;
	bool bReturnsToPost = false;
	bool bKeepsOrder = false;
	bool bCalledBack = false;

	void UpdateOwnWeapon(float DeltaSeconds);
	TWeakObjectPtr<AAedirItemActor> OwnWeapon;
	float UnarmedSeconds = 0.f;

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
