#include "RhythmCombatGameMode.h"

#include "GameFramework/SpectatorPawn.h"
#include "RhythmCombatController.h"
#include "RhythmCombatHUD.h"

ARhythmCombatGameMode::ARhythmCombatGameMode()
{
	PlayerControllerClass = ARhythmCombatController::StaticClass();
	HUDClass = ARhythmCombatHUD::StaticClass();
	DefaultPawnClass = nullptr;
}
