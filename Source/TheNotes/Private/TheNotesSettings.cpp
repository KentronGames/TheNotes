// (c) 2026 Kentron Cowboys. All rights reserved.

#include "TheNotesSettings.h"

#include "HAL/PlatformProcess.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Paths.h"

#include "TheNote.h"
#include "TheNotesModule.h"

UTheNotesSettings::UTheNotesSettings()
{
    CategoryName = TEXT("Plugins");
    NotesDirectory = DefaultNotesDirectory();
    NoteIconTint = DefaultIconTint();

    // Left empty: unset means the plugin's own mark, read from its Resources folder as a PNG.
    // A project that wants a different one names a texture here and nothing else changes.
}

TArray<FString> UTheNotesSettings::GetPathLookNames()
{
    TArray<FString> Names;
    if(const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>())
    {
        for(const TSoftObjectPtr<UMaterialInterface>& Look : Settings->PathLooks)
        {
            if(!Look.IsNull())
            {
                Names.Add(Look.GetAssetName());
            }
        }
    }
    return Names;
}

UMaterialInterface* UTheNotesSettings::ResolvePathLook(const FString& Name)
{
    const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
    if(!Settings || Settings->PathLooks.Num() == 0)
    {
        return nullptr;
    }
    const TSoftObjectPtr<UMaterialInterface>* Chosen = Settings->PathLooks.FindByPredicate([&Name](const TSoftObjectPtr<UMaterialInterface>& Look) { return !Name.IsEmpty() && Look.GetAssetName() == Name; });
    UMaterialInterface* Loaded = (Chosen ? *Chosen : Settings->PathLooks[0]).LoadSynchronous();
    if(!Loaded)
    {
        UE_LOG(LogTheNotes, Warning, TEXT("The path look %s could not be loaded; the arrow is drawn in the debug colour"), Name.IsEmpty() ? TEXT("(the first)") : *Name);
    }
    return Loaded;
}

FString UTheNotesSettings::ResolvedNotesDirectory()
{
    const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
    FString Directory = Settings ? Settings->NotesDirectory : FString();
    Directory.TrimStartAndEndInline();
    if(Directory.IsEmpty())
    {
        Directory = DefaultNotesDirectory();
    }

    // Relative means relative to the project, not to whatever directory the process was started in:
    // the editor, a commandlet and a test runner all have different working directories.
    if(FPaths::IsRelative(Directory))
    {
        Directory = FPaths::ProjectDir() / Directory;
    }
    return FPaths::ConvertRelativePathToFull(Directory);
}

FColor UTheNotesSettings::ResolvedIconTint(const FString& Collection)
{
    const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
    if(!Settings)
    {
        return DefaultIconTint();
    }

    if(!Collection.IsEmpty())
    {
        if(const FColor* Named = Settings->CollectionIconTints.Find(Collection))
        {
            return *Named;
        }
    }
    return Settings->NoteIconTint;
}

const FTheNoteKind* UTheNotesSettings::FindKind(const FName Kind)
{
    const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
    if(Kind.IsNone() || !Settings)
    {
        return nullptr;
    }
    return Settings->Kinds.FindByPredicate([Kind](const FTheNoteKind& Each) { return Each.Name == Kind; });
}

ETheNoteRole UTheNotesSettings::RoleOf(const FName Kind)
{
    const FTheNoteKind* Found = FindKind(Kind);
    return Found ? Found->Role : ETheNoteRole::None;
}

const FTheNoteKind* UTheNotesSettings::FindKindOfRole(const ETheNoteRole Role, const FName Type)
{
    const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
    if(!Settings || Role == ETheNoteRole::None)
    {
        return nullptr;
    }
    return Settings->Kinds.FindByPredicate([Role, Type](const FTheNoteKind& Each) { return Each.Role == Role && (Type.IsNone() || Each.Type == Type); });
}

const FTheNoteKind* UTheNotesSettings::ResolveKind(const FString& Word)
{
    const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
    if(!Settings || Word.IsEmpty())
    {
        return nullptr;
    }
    if(const FTheNoteKind* ByName = Settings->Kinds.FindByPredicate([&Word](const FTheNoteKind& Each) { return Each.Name.ToString().Equals(Word, ESearchCase::IgnoreCase); }))
    {
        return ByName;
    }
    for(const FTheNoteKind& Each : Settings->Kinds)
    {
        const FString Role = StaticEnum<ETheNoteRole>()->GetNameStringByValue(static_cast<int64>(Each.Role));
        if((Each.Role != ETheNoteRole::Point && Each.Role != ETheNoteRole::None && Role.Equals(Word, ESearchCase::IgnoreCase)) || (Each.Role == ETheNoteRole::Point && Each.Type.ToString().Equals(Word, ESearchCase::IgnoreCase)))
        {
            return &Each;
        }
    }
    return nullptr;
}

TSubclassOf<ATheNote> UTheNotesSettings::ResolvedNoteActorClass()
{
    const UTheNotesSettings* Settings = GetDefault<UTheNotesSettings>();
    if(Settings && Settings->NoteActorClass.IsValid())
    {
        UClass* Configured = Settings->NoteActorClass.TryLoadClass<ATheNote>();
        if(Configured)
        {
            return Configured;
        }

        // A misconfigured class must not cost the developer his notes: the notes still exist and
        // still need an actor, so fall back rather than spawn nothing and look like data loss.
        UE_LOG(LogTheNotes, Warning, TEXT("NoteActorClass '%s' does not resolve to a TheNote subclass; using ATheNote"), *Settings->NoteActorClass.ToString());
    }
    return ATheNote::StaticClass();
}

UTheNotesUserSettings::UTheNotesUserSettings()
{
    CategoryName = TEXT("Plugins");
}

FString UTheNotesUserSettings::ResolvedAuthorName()
{
    const UTheNotesUserSettings* Settings = GetDefault<UTheNotesUserSettings>();
    FString Author = Settings ? Settings->AuthorName : FString();
    Author.TrimStartAndEndInline();
    if(Author.IsEmpty())
    {
        Author = FPlatformProcess::UserName();
    }

    // The author is also a directory name. A machine account can carry a domain separator, and a
    // configured name can carry anything at all, so it is sanitised here rather than at every use.
    return FPaths::MakeValidFileName(Author, TEXT('_'));
}
