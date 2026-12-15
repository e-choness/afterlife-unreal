#pragma once

#include "GameFramework/GameModeBase.h"
#include "AlGameMode.generated.h"

UCLASS()
class AFTERLIGHT_API AAlGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AAlGameMode();
	/** The picture tour needs no visitor. */
	virtual UClass* GetDefaultPawnClassForController_Implementation(AController* InController) override;
};
