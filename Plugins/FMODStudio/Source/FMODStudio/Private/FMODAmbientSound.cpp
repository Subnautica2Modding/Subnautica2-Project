// Copyright (c), Firelight Technologies Pty, Ltd. 2012-2026.

#include "FMODAmbientSound.h"
#include "FMODEvent.h"
#include "FMODSettings.h"
#include "Logging/MessageLog.h"
#include "Misc/UObjectToken.h"
#include "Misc/MapErrors.h"

#define LOCTEXT_NAMESPACE "FMODAmbientSound"

AFMODAmbientSound::AFMODAmbientSound(const FObjectInitializer &ObjectInitializer)
    : Super(ObjectInitializer)
{
    // modkit: create the component class from AudioComponentClass; it's unresolved for the editor CDO (UWEAudio loads after FMODStudio)
    const UClass* AudioComponentClass = GetDefault<UFMODSettings>()->AudioComponentClass.Get();
    AudioComponent = CastChecked<UFMODAudioComponent>(ObjectInitializer.CreateDefaultSubobject(this, TEXT("FMODAudioComponent0"),
        UFMODAudioComponent::StaticClass(), AudioComponentClass ? AudioComponentClass : UFMODAudioComponent::StaticClass()));

    AudioComponent->bAutoActivate = true;
    AudioComponent->bStopWhenOwnerDestroyed = true;
    AudioComponent->Mobility = EComponentMobility::Movable;

    RootComponent = AudioComponent;

    bReplicates = false;
    SetHidden(true);
    SetCanBeDamaged(true);
}

#if WITH_EDITOR

void AFMODAmbientSound::CheckForErrors(void)
{
    Super::CheckForErrors();

    if (!AudioComponent)
    {
        FFormatNamedArguments Arguments;
        Arguments.Add(TEXT("ActorName"), FText::FromString(GetName()));
        FMessageLog("MapCheck")
            .Warning()
            ->AddToken(FUObjectToken::Create(this))
            ->AddToken(FTextToken::Create(FText::Format(
                LOCTEXT("MapCheck_Message_AudioComponentNull", "{ActorName} : Ambient sound actor has NULL AudioComponent property - please delete"),
                Arguments)))
            ->AddToken(FMapErrorToken::Create(FMapErrors::AudioComponentNull));
    }
    else if (AudioComponent->Event == NULL)
    {
        FFormatNamedArguments Arguments;
        Arguments.Add(TEXT("ActorName"), FText::FromString(GetName()));
        FMessageLog("MapCheck")
            .Warning()
            ->AddToken(FUObjectToken::Create(this))
            ->AddToken(FTextToken::Create(
                FText::Format(LOCTEXT("MapCheck_Message_EventNull", "{ActorName} : Ambient sound actor has NULL Event property"), Arguments)))
            ->AddToken(FMapErrorToken::Create(FMapErrors::SoundCueNull));
    }
}

bool AFMODAmbientSound::GetReferencedContentObjects(TArray<UObject *> &Objects) const
{
    if (IsValid(AudioComponent) && AudioComponent->Event)
    {
        Objects.Add(AudioComponent->Event);
    }
    return true;
}

#endif

#undef LOCTEXT_NAMESPACE