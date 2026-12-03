#include "SuzieGameplayTags.h"
#include "SuziePlugin.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "GameplayTagsManager.h"
#include "GameplayTagContainer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/OutputDevice.h"
#include "Misc/ScopeLock.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"

namespace
{
    FString GetMissingTagsIniPath()
    {
        return FPaths::ProjectConfigDir() / TEXT("Tags") / TEXT("SuzieMissingTags.ini");
    }

    // Tag="..." entries of a GameplayTagList ini
    TArray<FString> ReadTagsFromIni(const FString& Path)
    {
        TArray<FString> Tags;
        TArray<FString> Lines;
        if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
        {
            return Tags;
        }
        for (const FString& Line : Lines)
        {
            const int32 Start = Line.Find(TEXT("Tag=\""));
            if (Start == INDEX_NONE) continue;
            const int32 End = Line.Find(TEXT("\""), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + 5);
            if (End != INDEX_NONE)
            {
                Tags.Add(Line.Mid(Start + 5, End - Start - 5));
            }
        }
        return Tags;
    }
}

// Collects tag names from the "not registered" / "Invalid GameplayTag" warnings and appends them to a tag ini on the game thread
class FSuzieMissingTagLogListener : public FOutputDevice
{
public:
    FSuzieMissingTagLogListener()
    {
        IniPath = GetMissingTagsIniPath();
        KnownTags.Append(ReadTagsFromIni(IniPath));
        TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FSuzieMissingTagLogListener::Flush), 2.0f);
    }

    virtual ~FSuzieMissingTagLogListener() override
    {
        FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
        Flush(0.0f);
    }

    virtual bool CanBeUsedOnAnyThread() const override { return true; }
    virtual bool CanBeUsedOnMultipleThreads() const override { return true; }

    virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
    {
        static const FName NAME_LogGameplayTags(TEXT("LogGameplayTags"));
        if (Category != NAME_LogGameplayTags || !Message)
        {
            return;
        }

        FString TagString;
        const FStringView View(Message);
        if (View.Contains(TEXT("is not registered in this project")))
        {
            // "[Modkit] FGameplayTagContainer::...: Tag '<tag>' is not registered in this project - ..."
            const int32 Start = View.Find(TEXT("Tag '"));
            const int32 End = Start != INDEX_NONE ? View.Find(TEXT("'"), Start + 5) : INDEX_NONE;
            if (End != INDEX_NONE)
            {
                TagString = FString(View.Mid(Start + 5, End - Start - 5));
            }
        }
        else if (const int32 Start = View.Find(TEXT("Invalid GameplayTag ")); Start != INDEX_NONE)
        {
            // "Invalid GameplayTag <tag> found in property/object ..."
            const int32 TagStart = Start + 20;
            const int32 End = View.Find(TEXT(" found in "), TagStart);
            if (End != INDEX_NONE)
            {
                TagString = FString(View.Mid(TagStart, End - TagStart));
            }
        }

        TagString.TrimStartAndEndInline();
        if (TagString.IsEmpty() || TagString.Contains(TEXT(" ")) || TagString.Contains(TEXT("\"")))
        {
            return;
        }

        FScopeLock Lock(&Mutex);
        if (!KnownTags.Contains(TagString))
        {
            KnownTags.Add(TagString);
            PendingTags.Add(TagString);
        }
    }

private:
    bool Flush(float)
    {
        TArray<FString> TagsToWrite;
        {
            FScopeLock Lock(&Mutex);
            TagsToWrite = MoveTemp(PendingTags);
            PendingTags.Reset();
        }
        if (TagsToWrite.IsEmpty())
        {
            return true;
        }

        FString Text;
        if (!FPaths::FileExists(IniPath))
        {
            Text += TEXT("; Tags used by cooked content that no tag source registered, collected by Suzie from load warnings\r\n");
            Text += TEXT("[/Script/GameplayTags.GameplayTagsList]\r\n");
        }
        for (const FString& Tag : TagsToWrite)
        {
            Text += FString::Printf(TEXT("+GameplayTagList=(Tag=\"%s\",DevComment=\"Suzie: missing tag from cooked content\")\r\n"), *Tag);
        }

        if (FFileHelper::SaveStringToFile(Text, *IniPath, FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append))
        {
            UE_LOG(LogSuzie, Display, TEXT("Added %d missing gameplay tags to %s (registered on next editor launch): %s"),
                TagsToWrite.Num(), *IniPath, *FString::Join(TagsToWrite, TEXT(", ")));
        }
        else
        {
            UE_LOG(LogSuzie, Warning, TEXT("Failed to write missing gameplay tags to %s"), *IniPath);
        }
        return true;
    }

    FString IniPath;
    FCriticalSection Mutex;
    TSet<FString> KnownTags;
    TArray<FString> PendingTags;
    FTSTicker::FDelegateHandle TickerHandle;
};

FSuzieGameplayTags& FSuzieGameplayTags::Get()
{
    static FSuzieGameplayTags Instance;
    return Instance;
}

FSuzieGameplayTags::~FSuzieGameplayTags() = default;

void FSuzieGameplayTags::StartMissingTagCollector()
{
    if (!MissingTagListener && GLog)
    {
        MissingTagListener = MakeUnique<FSuzieMissingTagLogListener>();
        GLog->AddOutputDevice(MissingTagListener.Get());
    }
}

void FSuzieGameplayTags::StopMissingTagCollector()
{
    if (MissingTagListener)
    {
        if (GLog)
        {
            GLog->RemoveOutputDevice(MissingTagListener.Get());
        }
        MissingTagListener.Reset();
    }
}

void FSuzieGameplayTags::CollectFromJmap(const TSharedPtr<FJsonObject>& GlobalObjectMap)
{
    for (auto It = GlobalObjectMap->Values.CreateConstIterator(); It; ++It)
    {
        const TSharedPtr<FJsonObject> Definition = It.Value()->AsObject();
        if (!Definition || Definition->GetStringField(TEXT("type")) != TEXT("Object"))
        {
            continue;
        }
        // GameplayTagsSettings derives from UGameplayTagsList and is the backing list of the
        // DefaultGameplayTags.ini tag source (its CDO carries the ini-loaded GameplayTagList)
        FString ClassPath;
        if (!Definition->TryGetStringField(TEXT("class"), ClassPath) ||
            (ClassPath != TEXT("/Script/GameplayTags.GameplayTagsList") && ClassPath != TEXT("/Script/GameplayTags.GameplayTagsSettings")))
        {
            continue;
        }
        const TSharedPtr<FJsonObject>* PropertyValues = nullptr;
        if (!Definition->TryGetObjectField(TEXT("property_values"), PropertyValues))
        {
            continue;
        }
        const TArray<TSharedPtr<FJsonValue>>* TagRows = nullptr;
        if (!(*PropertyValues)->TryGetArrayField(TEXT("GameplayTagList"), TagRows))
        {
            continue;
        }

        const int32 NumCollectedBefore = CollectedTagNames.Num();
        for (const TSharedPtr<FJsonValue>& TagRowValue : *TagRows)
        {
            const TSharedPtr<FJsonObject> TagRow = TagRowValue->AsObject();
            if (!TagRow)
            {
                continue;
            }
            FString TagString;
            if (!TagRow->TryGetStringField(TEXT("Tag"), TagString) || TagString.IsEmpty())
            {
                continue;
            }
            const FName TagName(*TagString);
            bool bAlreadyCollected = false;
            CollectedTagNameSet.Add(TagName, &bAlreadyCollected);
            if (!bAlreadyCollected)
            {
                CollectedTagNames.Add(TagName);
            }
        }
        UE_LOG(LogSuzie, Display, TEXT("Collected %d gameplay tags from %s"), CollectedTagNames.Num() - NumCollectedBefore, *It.Key());
    }
}

void FSuzieGameplayTags::RegisterCollectedTags()
{
    // Tags collected from load warnings on earlier launches, registered through the same path as the jmap tags
    const TArray<FString> MissingTags = ReadTagsFromIni(GetMissingTagsIniPath());
    for (const FString& TagString : MissingTags)
    {
        const FName TagName(*TagString);
        bool bAlreadyCollected = false;
        CollectedTagNameSet.Add(TagName, &bAlreadyCollected);
        if (!bAlreadyCollected)
        {
            CollectedTagNames.Add(TagName);
        }
    }
    if (!MissingTags.IsEmpty())
    {
        UE_LOG(LogSuzie, Display, TEXT("Collected %d gameplay tags from %s"), MissingTags.Num(), *GetMissingTagsIniPath());
    }

    if (CollectedTagNames.IsEmpty())
    {
        return;
    }

    // Native registration was sealed during the OnPostEngineInit broadcast (before this editor
    // module loads), so the legacy FName path and FNativeGameplayTag both fail here. The editor-only
    // injection path stores the tags so they survive every later tag tree reconstruction.
    UGameplayTagsManager& Manager = UGameplayTagsManager::Get();
    Manager.AddEditorOnlyNativeGameplayTags(CollectedTagNames);

    UE_LOG(LogSuzie, Display, TEXT("Registered %d native gameplay tags from jmap"), CollectedTagNames.Num());

    WriteRegisteredTagsReport(Manager);
}

void FSuzieGameplayTags::WriteRegisteredTagsReport(const UGameplayTagsManager& Manager) const
{
    const FString OutputDir = FPaths::ProjectDir() / TEXT("Automation");

    // {
    //     TArray<FString> Lines;
    //     Lines.Reserve(CollectedTagNames.Num());
    //     for (const FName& TagName : CollectedTagNames)
    //     {
    //         Lines.Add(TagName.ToString());
    //     }
    //     Lines.Sort();
    //     Lines.Insert(FString::Printf(TEXT("# %d gameplay tags harvested from jmap by Suzie"), Lines.Num()), 0);
    //     const FString Path = OutputDir / TEXT("GameplayTags.txt");
    //     if (FFileHelper::SaveStringArrayToFile(Lines, *Path))
    //     {
    //         UE_LOG(LogSuzie, Display, TEXT("Wrote harvested gameplay tag list to %s"), *Path);
    //     }
    //     else
    //     {
    //         UE_LOG(LogSuzie, Warning, TEXT("Failed to write harvested gameplay tag list to %s"), *Path);
    //     }
    // }

    {
        FGameplayTagContainer AllTags;
        Manager.RequestAllGameplayTags(AllTags, /*OnlyIncludeDictionaryTags*/ false);

        TArray<FString> Lines;
        Lines.Reserve(AllTags.Num());
        for (const FGameplayTag& Tag : AllTags)
        {
            Lines.Add(Tag.GetTagName().ToString());
        }
        Lines.Sort();
        const FString Path = OutputDir / TEXT("GameplayTags.txt");
        if (FFileHelper::SaveStringArrayToFile(Lines, *Path))
        {
            UE_LOG(LogSuzie, Display, TEXT("Wrote full registered gameplay tag list (%d tags) to %s"), AllTags.Num(), *Path);
        }
        else
        {
            UE_LOG(LogSuzie, Warning, TEXT("Failed to write registered gameplay tag list to %s"), *Path);
        }
    }
}
