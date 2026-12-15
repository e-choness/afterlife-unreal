#include "AlGameMode.h"

#include "AlScreen.h"
#include "AlVisitor.h"
#include "GameFramework/SpectatorPawn.h"

AAlGameMode::AAlGameMode()
{
	DefaultPawnClass = AAlVisitor::StaticClass();
	HUDClass = AAlScreen::StaticClass();
}

UClass* AAlGameMode::GetDefaultPawnClassForController_Implementation(AController* InController)
{
	FString Tour;
	return FParse::Value(FCommandLine::Get(), TEXT("altour="), Tour) ? ASpectatorPawn::StaticClass() : Super::GetDefaultPawnClassForController_Implementation(InController);
}
