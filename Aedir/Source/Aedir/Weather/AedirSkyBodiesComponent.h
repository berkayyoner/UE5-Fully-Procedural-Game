#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Weather/AedirSky.h"
#include "AedirSkyBodiesComponent.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPostProcessComponent;
class UStaticMesh;
class UStaticMeshComponent;

// What the sky shows beside the sun: the two moons as lit discs, the corona and diamond ring of a total eclipse, the stars
// and the glow all round the horizon at totality, drawn far past the clouds round the eye so the clouds and the haze
// cover them as they would. It also keeps the eye from making up all the light an eclipse takes.
// Each is a small see-through card or the inside of a sphere, shown only while it can be seen.
UCLASS()
class AEDIR_API UAedirSkyBodiesComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UAedirSkyBodiesComponent();

	// Puts everything where the sky has it now, round the eye. SunClearLux is the clear sun's light on the game's scale.
	void Show(const FAedirSkyState& Sky, const FVector& Eye, float SunClearLux, float CloudCover);

private:
	bool Build();
	UStaticMeshComponent* MakeCard(UStaticMesh* Mesh, UMaterialInterface* Material, int32 SortPriority, TObjectPtr<UMaterialInstanceDynamic>& OutMaterial);
	void PlaceCard(UStaticMeshComponent* Card, const FVector& Eye, const FVector& Direction, const FVector& North, float Distance, float HalfAngleDegrees) const;
	void ShowEyeLimit(float EclipseDusk);

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Moons;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> MoonMaterials;

	// The soft glow round each moon, drawn behind its disc; none if its material has not been made yet.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> MoonGlows;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> MoonGlowMaterials;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Corona;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CoronaMaterial;

	// The diamond ring's flare, drawn over the moon's edge.
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Flare;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FlareMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Stars;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> StarsMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UPostProcessComponent> EyeLimit;

	// The level's own exposure bias, which the eclipse darkens from.
	float SceneExposureBias = 0.f;
	float SceneExposurePriority = 0.f;
	bool bBuilt = false;
	bool bBuildFailed = false;
};
