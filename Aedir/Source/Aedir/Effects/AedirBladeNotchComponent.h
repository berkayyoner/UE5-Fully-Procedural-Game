#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AedirBladeNotchComponent.generated.h"

class AAedirItemActor;
class UDecalComponent;

// A nick in a steel edge, in the blade's own space: where it is, the way across the blade it goes through (the flat's
// normal), and how long it is along the edge.
USTRUCT(BlueprintType)
struct AEDIR_API FAedirBladeNotch
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch")
	FVector Local = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch")
	FVector LocalAcross = FVector::ForwardVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch", meta=(Units="cm"))
	float SizeCm = 1.f;
};

// The nicks a steel blade has taken from stone and steel, kept with it wherever it goes and saved with it: each is drawn as
// a small mark through the blade at the edge, dark where the steel is torn out, bright where it is scraped round it.
UCLASS(ClassGroup=Aedir)
class AEDIR_API UAedirBladeNotchComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirBladeNotchComponent();

	// The item's nicks, made for it the first time it takes one.
	static UAedirBladeNotchComponent* FindOrAdd(AAedirItemActor* Item);

	// A nick at WorldPoint on the blade, through it along WorldAcross, SizeCm long. One close to an old nick deepens that one.
	void AddNotch(const FVector& WorldPoint, const FVector& WorldAcross, float SizeCm);

	// The nicks as saved, put back on the blade.
	void SetNotches(const TArray<FAedirBladeNotch>& InNotches);
	const TArray<FAedirBladeNotch>& GetNotches() const { return Notches; }

	// No more than this many nicks are kept on one blade; past it the oldest goes.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch", meta=(ClampMin="1"))
	int32 MostNotches = 24;

	// A new nick this near an old one (cm, along the blade) deepens it rather than adding one.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch", meta=(ClampMin="0", Units="cm"))
	float SameNotchCm = 0.6f;

	// A nick deepened grows by this share of the new one's length, up to NotchMostCm.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch", meta=(ClampMin="0", ClampMax="1"))
	float DeepenShare = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch", meta=(ClampMin="0.05", Units="cm"))
	float NotchMostCm = 2.5f;

	// How far the mark reaches through the blade on each side of the place (cm): past both its faces.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch", meta=(ClampMin="0.05", Units="cm"))
	float ThroughCm = 1.5f;

	// How wide a mark is across the edge for its length.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Notch", meta=(ClampMin="0.05"))
	float WidthShare = 0.7f;

private:
	UPROPERTY(EditAnywhere, Category="Aedir|Notch")
	TArray<FAedirBladeNotch> Notches;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UDecalComponent>> Marks;

	void Redraw();
	USceneComponent* GetBlade() const;
};
