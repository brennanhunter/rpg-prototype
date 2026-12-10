// The 3D view of the fight: two characters on a line and a camera, driven by the combat controller's state.
// Plain functions and file-level state, no reflected class, so it can be changed with Live Coding.

#pragma once

#include "CoreMinimal.h"

class ARhythmCombatController;

namespace RhythmCombatStage
{
	// Call once per frame from the controller. Spawns the stage on first use.
	void Update(ARhythmCombatController& PC, float DeltaSeconds);

	// World position just above the enemy's head, for HUD markers. False when there is no stage.
	bool GetEnemyHead(FVector& OutLocation);
}
