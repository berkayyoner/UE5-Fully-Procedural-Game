#include "AedirGroupSettings.h"

namespace
{
	FAedirGroupRelationEntry GroupSettingsMakeRelation(const TCHAR* GroupA, const TCHAR* GroupB, EAedirRelation Relation)
	{
		FAedirGroupRelationEntry Entry;
		Entry.GroupA = FName(GroupA);
		Entry.GroupB = FName(GroupB);
		Entry.Relation = Relation;
		return Entry;
	}
}

UAedirGroupSettings::UAedirGroupSettings()
{
	CategoryName = TEXT("Game");
	SectionName = TEXT("Aedir Groups");

	if (Groups.IsEmpty())
	{
		Groups = { FName(TEXT("Heroes")), FName(TEXT("Bandits")), FName(TEXT("Wildlife")), FName(TEXT("Guards")), FName(TEXT("Villagers")) };
		Relations =
		{
			GroupSettingsMakeRelation(TEXT("Heroes"), TEXT("Bandits"), EAedirRelation::Enemy),
			GroupSettingsMakeRelation(TEXT("Heroes"), TEXT("Guards"), EAedirRelation::Ally),
			GroupSettingsMakeRelation(TEXT("Guards"), TEXT("Bandits"), EAedirRelation::Enemy),
			GroupSettingsMakeRelation(TEXT("Heroes"), TEXT("Wildlife"), EAedirRelation::Neutral),
			// The village folk are on the side of the player and the guards: a blow among them pushes but does no harm.
			GroupSettingsMakeRelation(TEXT("Heroes"), TEXT("Villagers"), EAedirRelation::Ally),
			GroupSettingsMakeRelation(TEXT("Guards"), TEXT("Villagers"), EAedirRelation::Ally),
			// Bandits raid the villages: they fall on the village folk, and the folk fight back.
			GroupSettingsMakeRelation(TEXT("Bandits"), TEXT("Villagers"), EAedirRelation::Enemy)
		};
	}
}
