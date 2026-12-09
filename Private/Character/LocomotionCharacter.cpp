// Copyright Red Eye Digital, LLC. All Rights Reserved.

#include "Character/LocomotionCharacter.h"

#include "Data/Enums.h"
#include "EnhancedInputComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/Controller.h"
#include "Combat/CombatComponent.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "PhysicalMaterials/PhysicalMaterial.h" 
#include "Net/UnrealNetwork.h"
#include "Player/LocomotionPlayerController.h"


ALocomotionCharacter::ALocomotionCharacter()
{
	// Set size for collision capsule
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);
		
	// Don't rotate when the controller rotates. Let that just affect the camera.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	// Configure character movement
	GetCharacterMovement()->bOrientRotationToMovement = true;
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);

	GetCharacterMovement()->JumpZVelocity = 500.f;
	GetCharacterMovement()->AirControl = 0.35f;
	GetCharacterMovement()->MaxWalkSpeed = 600.f;
	GetCharacterMovement()->MinAnalogWalkSpeed = 20.f;
	GetCharacterMovement()->BrakingDecelerationWalking = 2000.f;
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;

	// Create a camera boom (pulls in towards the player if there is a collision)
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = 300.0f;
	CameraBoom->SetRelativeLocation(FVector(0.0f, 0.0f, 60.0f));
	CameraBoom->SocketOffset = FVector(0.0f, 20.0f, 0.0f);
	CameraBoom->bUsePawnControlRotation = true;

	// Create a follow camera
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;
	
	// Combat
	Combat = CreateDefaultSubobject<UCombatComponent>("Combat");
	Combat->SetIsReplicated(true);
	
	TurningStatus = ETurningInPlace::NotTurning;
	
	// Replication
	bReplicates = true;
}

void ALocomotionCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ALocomotionCharacter, ReplicatedAcceleration, COND_SimulatedOnly); // NEW: owner and server already know their acceleration; only other clients need it
}

void ALocomotionCharacter::BeginPlay()
{
	Super::BeginPlay();
	
	GetMesh()->AddTickPrerequisiteActor(this); //the mesh (and its ABP) updates after this character's Tick,it always reads AO_Yaw from the same frame
		
	if (ALocomotionPlayerController* PC = Cast<ALocomotionPlayerController>(GetController());IsValid(PC))
	{
		PC->bPawnAlive = true;
	}
}

void ALocomotionCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	
	if (const UCharacterMovementComponent* CMC = GetCharacterMovement()) // safety check
	{
		const FVector CurrentAccel = CMC->GetCurrentAcceleration(); // real acceleration (valid on owner and server only)
		if (HasAuthority()) // the server publishes it for everyone else
		{
			ReplicatedAcceleration = CurrentAccel; // replicated to simulated proxies
		}
		const bool bHasRealAccel = IsLocallyControlled() || HasAuthority(); // these machines have true acceleration
		AnimAcceleration = bHasRealAccel ? CurrentAccel : FVector(ReplicatedAcceleration); // other clients use the replicated copy
		AnimAcceleration.Z = 0.f; // ground movement only
	}
	
	const bool bAimingNow = IsValid(Combat) && Combat->bAiming; // same aiming flag the ABP uses
	if (bAimingNow && (HasAuthority() || IsLocallyControlled()) && IsValid(Controller)) // owner + server decide rotation; other clients get it replicated
	{
		const float YawGap = FMath::Abs(FMath::FindDeltaAngleDegrees(GetActorRotation().Yaw, Controller->GetControlRotation().Yaw)); // how far the body faces from the camera
		const bool bMoving = GetVelocity().Size2D() > 10.f; // same threshold as ShouldMove
		const bool bSmoothTurn = bMoving && YawGap > 5.f; // moving and not yet facing the camera
		bUseControllerRotationYaw = !bSmoothTurn; // instant lock once aligned or standing still (turn in place needs this)
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement()) // non-const, so we can change the flag
		{
			MoveComp->bUseControllerDesiredRotation = bSmoothTurn; // smooth turn at Rotation Rate while catching up
		}
	}	
	CalculateTurnInPlaceParameters(DeltaTime);
}

void ALocomotionCharacter::Dodge(float Forward, float Right)
{
	if (GetCharacterMovement()->IsFalling() || IsDodging()) return; // the same gate
	UAnimMontage* Montage = GetDodgeMontage(Forward, Right); // choose the roll
	if (!Montage) return; // nothing chosen
	PlayAnimMontage(Montage); // play now on this machine so the owner sees no lag
	if (!HasAuthority()) // a client must also ask the server
	{
		Server_Dodge(Forward, Right); // the server plays the same montage
	}
	else
	{
		Multicast_Dodge(Montage); //the host tells every client to play the same montage
	}
}

void ALocomotionCharacter::Server_Dodge_Implementation(float Forward, float Right)
{
	if (GetCharacterMovement()->IsFalling() || IsDodging()) return; //the server re-checks and never trusts the client
	if (UAnimMontage* Montage = GetDodgeMontage(Forward, Right)) //choose again on the server
	{
		PlayAnimMontage(Montage); // plays on server
		Multicast_Dodge(Montage); //starts the same montage on every client so simulated proxies animate and move
	}
}

UAnimMontage* ALocomotionCharacter::GetDodgeMontage(float Forward, float Right) const
{
	constexpr float Deadzone = 0.1f; // ignore tiny values
	if (FMath::Abs(Forward) > Deadzone) // forward and back come first
	{
		return Forward > 0.f ? DodgeForwardMontage : DodgeBackMontage; // swap these two if your test shows them reversed
	}
	if (FMath::Abs(Right) > Deadzone) // otherwise use sideways
	{
		return Right > 0.f ? DodgeRightMontage : DodgeLeftMontage; 
	}
	return nullptr;
}

bool ALocomotionCharacter::IsDodging() const
{
	const UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr; // get the anim instance safely
	if (!AnimInstance) return false; // nothing to check
	return AnimInstance->Montage_IsPlaying(DodgeForwardMontage)
	|| AnimInstance->Montage_IsPlaying(DodgeBackMontage)
	|| AnimInstance->Montage_IsPlaying(DodgeLeftMontage)
	|| AnimInstance->Montage_IsPlaying(DodgeRightMontage); // true if any of the four is playing
}

void ALocomotionCharacter::Landed(const FHitResult& Hit)
{
	Super::Landed(Hit);
	const float FallSpeed = FMath::Abs(GetVelocity().Z); // downward speed at impact
	LandState = (FallSpeed >= HeavyLandSpeed) ? ELandState::Heavy : ELandState::Light; //  pick the land type	
}

FRotator ALocomotionCharacter::GetFixedAimRotation() const
{
	FRotator AimRotation = GetBaseAimRotation();
	if (AimRotation.Pitch > 90.f && !IsLocallyControlled()) //this is for other players looking at our character
	{
		// map pitch from [270, 360] to [-90, 0]
		const FVector2D InRange(270.f, 360.f);
		const FVector2D OutRange(-90.f, 0.f);
		AimRotation.Pitch = FMath::GetMappedRangeValueClamped(InRange, OutRange, AimRotation.Pitch); //this will overwrite our AimRotation
	}
	return AimRotation; //Fixed Value	
}

void ALocomotionCharacter::PlayFootstep(EFootstepType StepType)
{
	if (GetNetMode() == NM_DedicatedServer) return; // a dedicated server has no audio, skip the work
    const USkeletalMeshComponent* MeshComp = GetMesh(); 
    if (!IsValid(MeshComp)) return; // safety check

    const FVector FootL = MeshComp->GetSocketLocation(TEXT("foot_l")); // left foot world position
    const FVector FootR = MeshComp->GetSocketLocation(TEXT("foot_r")); // right foot world position
    FVector ContactPoint = (FootL.Z <= FootR.Z) ? FootL : FootR; // the lower foot is the one that just landed
    if (StepType == EFootstepType::LandLight || StepType == EFootstepType::LandHeavy) // two-footed impact
    {
        ContactPoint = (FootL + FootR) * 0.5f; // play landings between the feet
    }

    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(FootstepTrace), true, this); // ignore our own capsule and mesh
    Params.bReturnPhysicalMaterial = true; //  required to get the surface type back
    const FVector Start = ContactPoint + FVector(0.f, 0.f, 20.f); // start slightly above the foot
    const FVector End = ContactPoint - FVector(0.f, 0.f, FootstepTraceLength); // look down for the ground
    if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params)) return; // no ground, no sound

    const EPhysicalSurface Surface = UPhysicalMaterial::DetermineSurfaceType(Hit.PhysMaterial.Get()); // which surface we hit
    USoundBase* Sound = DefaultFootstepSound; // fallback
    if (const TObjectPtr<USoundBase>* Found = FootstepSounds.Find(Surface)) // look up this surface's cue
    {
        Sound = *Found;
    }
    if (!IsValid(Sound)) return; // nothing assigned

    float Volume = 1.f; //loudness by step type
    switch (StepType)
    {
        case EFootstepType::Crouch:    Volume = 0.4f; break; //  quiet
        case EFootstepType::Walk:      Volume = 0.7f; break; // medium
        case EFootstepType::Jog:       Volume = 1.0f; break; // louder
        case EFootstepType::Scuff:     Volume = 0.6f; break; 
        case EFootstepType::LandLight: Volume = 1.0f; break; 
        case EFootstepType::LandHeavy: Volume = 1.3f; break; 
        default: break;
    }

    UGameplayStatics::PlaySoundAtLocation(this, Sound, Hit.ImpactPoint, Volume, 1.f, 0.f, FootstepAttenuation); // NEW: positional sound at the contact point
}

void ALocomotionCharacter::Multicast_Dodge_Implementation(UAnimMontage* Montage)
{
	if (HasAuthority() || IsLocallyControlled()) return; // the server and the owning player have already played it
	PlayAnimMontage(Montage); // other players' copies play it now  
}

void ALocomotionCharacter::Input_Aim_Pressed()
{
	if (!IsValid(Combat)) return;
	Combat->Initiate_Aim_Pressed();
	OnAim(true); //pressing right mouse button	
}

void ALocomotionCharacter::Input_Aim_Released()
{
	if (!IsValid(Combat)) return;
	Combat->Initiate_Aim_Released();
	OnAim(false); //calling the OnAim Bool that will be implemented on blueprints
}

void ALocomotionCharacter::CalculateTurnInPlaceParameters(float DeltaTime)
{
	const bool bIsAiming = IsValid(Combat) && Combat->bAiming; //turn in place only applies while aiming (bAiming is replicated)
	if (bWasAimingLastFrame && !bIsAiming) // NEW: aiming was just released 
	{
		if (HasAuthority() || IsLocallyControlled()) // NEW: owner and server set rotation; other clients receive it through replication
		{
			FRotator BodyRotation = GetActorRotation(); // NEW: capsule currently faces the camera
			BodyRotation.Yaw += AO_Yaw; // NEW: add the root-bone offset so the capsule matches where the body visibly faces
			SetActorRotation(BodyRotation); // NEW: capsule now lines up with the mesh, so zeroing AO_Yaw causes no pop
		}
	}
	bWasAimingLastFrame = bIsAiming; // remember for next frame

	if (!bIsAiming) // unchanged: your existing not-aiming branch	
	{
		StartingAimRotation = FRotator(0.f, GetActorRotation().Yaw, 0.f); // track where the BODY faces, so pressing aim measures camera vs body
		AO_Yaw = 0.f; // no root offset while not aiming
		InterpAO_Yaw = 0.f; // clear any leftover interpolation
		TurningStatus = ETurningInPlace::NotTurning; // never report a turn while not aiming
		return;
	}
	
	//Get velocity, see if its zero
	FVector Velocity = GetVelocity();
	Velocity.Z = 0.f;
	float Speed = Velocity.Size(); //or use Size2d and you don't have to zero out the Z
	bool bIsInAir = GetCharacterMovement()->IsFalling();	// See if we are falling
	const FRotator AimSource = IsValid(Controller) ? Controller->GetControlRotation() : GetBaseAimRotation(); // NEW: control rotation (what the capsule follows), not the lagged camera view; remote copies with no controller fall back as before	
	
	if (Speed == 0.f && !bIsInAir) 	//standing branch
	{
		FRotator CurrentAimRotation(0.f, AimSource.Yaw, 0.f); //get current aim rotation
		FRotator DeltaAimRotation = UKismetMathLibrary::NormalizedDeltaRotator(CurrentAimRotation, StartingAimRotation); //get delta aim rotation, starting set in beginplay
		AO_Yaw = DeltaAimRotation.Yaw;  // Store the Yaw of the delta aim rotation (AO_Yaw0
		
		if (TurningStatus == ETurningInPlace::NotTurning)
		{
			InterpAO_Yaw = AO_Yaw; // set InterpAO_Yaw to AO_Yaw
		}
			
		TurnInPlace(DeltaTime); // interpolates the InterpAO_Yaw value to zero
	}
		
	if (Speed > 0.f || bIsInAir) //moving branch
	{
		StartingAimRotation = FRotator(0.f, AimSource.Yaw, 0.f); //reset initial aim rotation to the current actual aim rotation
		AO_Yaw = FMath::FInterpTo(-AO_Yaw, 0.f, DeltaTime, AOYawReturnSpeed); // CHANGED: was AO_Yaw = 0.f (snap). -AO_Yaw undoes last frame's end-of-function flip, then eases the legs to facing
		//AO_Yaw = 0.f;
		
		FRotator AimRotation = GetBaseAimRotation();
		FRotator MovementRotation = UKismetMathLibrary::MakeRotFromX(GetVelocity());
		MovementOffsetYaw = UKismetMathLibrary::NormalizedDeltaRotator(MovementRotation, AimRotation).Yaw; //delta between our movement rotation and our aim rotation
		TurningStatus = ETurningInPlace::NotTurning;
	}
	AO_Yaw *= -1.f; //makes sure AO_Yaw is not backwards
}

void ALocomotionCharacter::TurnInPlace(float DeltaTime)
{
	if (AO_Yaw > 90.f) //if AO_Yaw >90
	{
		TurningStatus = ETurningInPlace::Right;
	}
	else if (AO_Yaw < -90.f)
	{
		TurningStatus = ETurningInPlace::Left;
	}
	if (TurningStatus !=ETurningInPlace::NotTurning) //we are turning 
	{
		InterpAO_Yaw = FMath::FInterpTo( InterpAO_Yaw, 0.f, DeltaTime, 4.0F);
		AO_Yaw = InterpAO_Yaw;
		if (FMath::Abs(AO_Yaw) < 5.f)
		{
			TurningStatus = ETurningInPlace::NotTurning;
			StartingAimRotation = FRotator(0.f, GetBaseAimRotation().Yaw, 0.f); //reset initial aim rotation to our actual aim rotation
		}
	}
}

void ALocomotionCharacter::PossessedBy(AController* EventController)
{
	Super::PossessedBy(EventController);
}

void ALocomotionCharacter::SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	
	UEnhancedInputComponent* LocoInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent);

	LocoInputComponent->BindAction(AimWeaponAction, ETriggerEvent::Started, this, &ThisClass::Input_Aim_Pressed);
	LocoInputComponent->BindAction(AimWeaponAction, ETriggerEvent::Completed, this, &ThisClass::Input_Aim_Released);
}

void ALocomotionCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	if (ALocomotionPlayerController* PC = Cast<ALocomotionPlayerController>(GetController()); IsValid(PC))
	{
		PC->bPawnAlive = true;
	}
}