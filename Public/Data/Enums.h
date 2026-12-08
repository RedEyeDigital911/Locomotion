#pragma once
#include "CoreMinimal.h"
#include "Enums.generated.h"

UENUM(BlueprintType)
enum class ETurningInPlace : uint8
{
	NotTurning UMETA(DisplayName = "NotTurning"),
	Left UMETA(DisplayName = "TurningLeft"),
	Right UMETA(DisplayName = "TurningRight"),
	
};

UENUM(BlueprintType) // readable by the ABP's Blend Poses
enum class ECardinalDirection : uint8 //pivot and strafe stop direction
{
	Forward UMETA(DisplayName = "Forward"),   // default (value 0)
	Backward UMETA(DisplayName = "Backward"),
	Left UMETA(DisplayName = "Left"),       
	Right UMETA(DisplayName = "Right"),  
	FrontRight UMETA(DisplayName = "FrontRight"),
	FrontLeft UMETA(DisplayName = "FrontLeft"),
	BackRight UMETA(DisplayName = "BackRight"),
	BackLeft UMETA(DisplayName = "BackLeft"),    
};

UENUM(BlueprintType) 
enum class EFootstepType : uint8 // what kind of step the notify reports
{
    Walk UMETA(DisplayName = "Walk"),            
    Jog UMETA(DisplayName = "Jog"),             
    Crouch UMETA(DisplayName = "Crouch"),        
    Scuff UMETA(DisplayName = "Scuff"),         
    LandLight UMETA(DisplayName = "Land Light"), 
    LandHeavy UMETA(DisplayName = "Land Heavy"),
};


UENUM(BlueprintType) 
enum class ELandState : uint8
{
	Light UMETA(DisplayName = "Light"), // ordinary jumps
	Heavy  UMETA(DisplayName = "Heavy") //long falls
};