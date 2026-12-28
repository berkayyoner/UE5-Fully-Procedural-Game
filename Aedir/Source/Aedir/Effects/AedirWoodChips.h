#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AedirWoodChips.generated.h"

// Chips of wood knocked out where a blade bites into wood: small pale flakes thrown off the cut, tumbling as they fall, then
// lying where they land for a while before they are gone. Seen only, never touched.
UCLASS(NotPlaceable, Transient)
class AEDIR_API AAedirWoodChips : public AActor
{
	GENERATED_BODY()

public:
	AAedirWoodChips();

	// Throws chips at Point, out along Normal, the blade having come the way Swing; Strength 0 to 1 sets how many and how
	// big. They land on anything but the Striker (the blade that cut them, right there as they leave). The chips thrown,
	// or none.
	static AAedirWoodChips* Spawn(UWorld* World, const FVector& Point, const FVector& Normal, const FVector& Swing, float Strength, const AActor* Striker = nullptr);

	int32 GetChipCount() const { return Chips.Num(); }
	// How many of them have come down and lie, and the middle of where they lie (the middle of all of them while none do).
	int32 GetLyingChips(FVector& OutMiddle) const;

	// How many of the chips are of the darker wood, and how many of those lie on something other than wood.
	int32 GetDarkChips(int32& OutOffWood) const;

	virtual void Tick(float DeltaSeconds) override;

	// How many chips fly off at the least and at full strength.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0"))
	FIntPoint ChipCountMinMax = FIntPoint(3, 16);

	// How long a chip is (cm), smallest and largest; the stronger blow knocks out the bigger ones.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0.05", Units="cm"))
	FVector2D ChipLengthCmMinMax = FVector2D(0.5, 2.4);

	// A chip's width and thickness for its length.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0.01"))
	float ChipWidthShare = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0.01"))
	float ChipThickShare = 0.12f;

	// How fast a chip leaves the wood, slowest and fastest (cm/s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0", Units="cm/s"))
	FVector2D ChipSpeedMinMax = FVector2D(120.0, 420.0);

	// How much of a chip's throw goes on the way the blade came rather than straight out of the wood.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0", ClampMax="1"))
	float ChipSwingShare = 0.35f;

	// How fast a chip tumbles, slowest and fastest (turns a second).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0"))
	FVector2D ChipSpinMinMax = FVector2D(2.0, 9.0);

	// How much of its speed a chip keeps each second against the air.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0", ClampMax="1"))
	float ChipKeptSpeedShare = 0.4f;

	// How long a chip lies where it landed, and how long it then takes to shrink away (s).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0", Units="s"))
	float LieSeconds = 30.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0.01", Units="s"))
	float FadeSeconds = 3.f;

	// A chip that has not landed in this long is gone (one thrown off a ledge or into the air past anything).
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0.1", Units="s"))
	float MostFlightSeconds = 4.f;

	// The fresh wood's colour inside the cut, the palest and the darkest of the chips.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips")
	FLinearColor PaleColor = FLinearColor(0.42f, 0.29f, 0.15f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips")
	FLinearColor DarkColor = FLinearColor(0.2f, 0.13f, 0.06f);

	// A dark chip lain on the earth, grass or stone rather than on wood is drawn this colour instead: as dark as the soil under
	// it, it would be lost there. On wood it keeps its own.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips")
	FLinearColor DarkOnGroundColor = FLinearColor(0.3f, 0.2f, 0.1f);

	// How many of the chips are of the darker wood (bark and the old wood under it), 0 to 1.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Aedir|Chips", meta=(ClampMin="0", ClampMax="1"))
	float ChipDarkShare = 0.35f;

private:
	TWeakObjectPtr<const AActor> Striker;

	// The shape and the material the chips are drawn with, held from the class's defaults so they are cooked with the game.
	UPROPERTY()
	TObjectPtr<class UStaticMesh> CubeShape;

	UPROPERTY()
	TObjectPtr<class UMaterialInterface> CubeMaterial;

	// Two kinds of chips drawn, the pale heartwood and the darker bark-side flakes.
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> PaleFlakes;

	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> DarkFlakes;

	// The dark flakes as they are drawn once lain off the wood, one for each of those above, shown in its stead.
	UPROPERTY(Transient)
	TObjectPtr<class UInstancedStaticMeshComponent> DarkOnGroundFlakes;

	struct FAedirChip
	{
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		FQuat Turn = FQuat::Identity;
		FVector SpinAxis = FVector::UpVector;
		float SpinSpeed = 0.f;
		FVector Size = FVector::OneVector;
		float Flight = 0.f;
		bool bLanded = false;
		bool bDark = false;
		// Lain on something other than wood.
		bool bOffWood = false;
		int32 Instance = 0;
	};
	TArray<FAedirChip> Chips;
	float LandedFor = 0.f;
	bool bAllLanded = false;

	void Throw(const FVector& Point, const FVector& Normal, const FVector& Swing, float Share);
	void StepChips(float DeltaSeconds);
	class UInstancedStaticMeshComponent* MakeFlakes(class UStaticMesh* Cube, class UMaterialInterface* Base, const FLinearColor& Color);
};
