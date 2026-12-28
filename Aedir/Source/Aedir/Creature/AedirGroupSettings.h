#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AedirCreatureTypes.h"
#include "AedirGroupSettings.generated.h"

UCLASS(Config=Game, DefaultConfig, meta=(DisplayName="Aedir Groups"))
class AEDIR_API UAedirGroupSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAedirGroupSettings();

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups")
	TArray<FName> Groups;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups")
	EAedirRelation DefaultRelation = EAedirRelation::Neutral;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups")
	EAedirRelation SameGroupRelation = EAedirRelation::Ally;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups")
	TArray<FAedirGroupRelationEntry> Relations;

	// How the people of the world think of each other before anything has passed between them, from -100 to 100, by how their
	// groups stand; each two like each other up to PersonalLikingSpread more or less than that, always the same two alike.
	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups", meta=(ClampMin="-100", ClampMax="100"))
	float SameGroupLiking = 35.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups", meta=(ClampMin="-100", ClampMax="100"))
	float AllyLiking = 10.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups", meta=(ClampMin="-100", ClampMax="100"))
	float NeutralLiking = 0.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups", meta=(ClampMin="-100", ClampMax="100"))
	float EnemyLiking = -60.f;

	UPROPERTY(Config, EditAnywhere, Category="Aedir|Groups", meta=(ClampMin="0", ClampMax="100"))
	float PersonalLikingSpread = 40.f;
};
