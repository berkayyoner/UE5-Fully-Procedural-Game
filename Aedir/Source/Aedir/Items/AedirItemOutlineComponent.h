#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AedirItemOutlineComponent.generated.h"

class AActor;
class UMaterialInstanceDynamic;
class UPostProcessComponent;

// A thin, half-clear white edge round the item the player is looking at (the one its name is shown for): the item is
// drawn into the custom stencil and one post-process pass lights the pixels just outside its silhouette. The edge fades in
// when the item is targeted and out when it is not; an item still fading out keeps its own stencil value, so it fades
// while the next one fades in. A door's handle is outlined the same way. Switched off with the "Item outline" setting.
UCLASS(ClassGroup=(Aedir), meta=(BlueprintSpawnableComponent))
class AEDIR_API UAedirItemOutlineComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirItemOutlineComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	// How far the outline has faded in round the targeted item, 0 to 1.
	float GetFadeIn() const { return FadeIn; }

	// Seconds the edge takes to fade in when an item is targeted, and out when it no longer is.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Outline", meta=(ClampMin="0", Units="s"))
	float FadeInSeconds = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Outline", meta=(ClampMin="0", Units="s"))
	float FadeOutSeconds = 0.25f;

	// How wide the edge is, in pixels of the rendered picture.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Outline", meta=(ClampMin="0.5", ClampMax="8"))
	float WidthPixels = 2.f;

	// How much the edge covers what is behind it at full fade: 0 not seen, 1 solid.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Outline", meta=(ClampMin="0", ClampMax="1"))
	float Opacity = 0.45f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Outline")
	FLinearColor Tint = FLinearColor::White;

	// How bright the edge is lit, times its tint: the edge is drawn into the scene's light before the exposure is undone,
	// where 1 is about the white of the screen.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Outline", meta=(ClampMin="0"))
	float Brightness = 1.f;

	// The edge is not drawn where something nearer than the item by more than this stands in front of it (cm).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Outline", meta=(ClampMin="0", Units="cm"))
	float OccluderToleranceCm = 40.f;

	UPROPERTY(EditAnywhere, Category="Aedir|Outline")
	FSoftObjectPath OutlineMaterial = FSoftObjectPath(TEXT("/Game/Aedir/PostProcess/M_AedirItemOutline.M_AedirItemOutline"));

private:
	// Draws every shown mesh of the item into the custom stencil with this value, or stops drawing it there.
	void MarkItem(AActor* Item, int32 Stencil) const;
	void UnmarkItem(AActor* Item) const;

	// Stops drawing the faded-out item into the custom stencil, unless it is the one targeted again.
	void ReleaseFading();

	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> Screen;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ScreenInstance;

	TWeakObjectPtr<AActor> Targeted;
	TWeakObjectPtr<AActor> Fading;
	float FadeIn = 0.f;
	float FadeOut = 0.f;
	bool bLastEnabled = true;
	bool bWasFading = false;
	double LastLogTime = -1.0;
	TWeakObjectPtr<AActor> LastLoggedTarget;
};
