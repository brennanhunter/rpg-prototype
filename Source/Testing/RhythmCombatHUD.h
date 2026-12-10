// Grey-box combat prototype: draws the rhythm track, dummy health and results.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "RhythmCombatHUD.generated.h"

UCLASS()
class TESTING_API ARhythmCombatHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void DrawCentredText(const FString& Text, const FLinearColor& Colour, float CentreX, float Y, float Scale);
};
