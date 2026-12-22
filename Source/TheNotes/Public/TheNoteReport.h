// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"

/** Where the player was and looked at one moment before the report, a second apart. */
struct FTheNoteTrailPoint
{
    /** Seconds before the report was opened. */
    float SecondsAgo = 0.0f;
    FVector Location = FVector::ZeroVector;
    FRotator View = FRotator::ZeroRotator;
    float FramesPerSecond = 0.0f;
};

/**
 * One bug report written in the running game: what the person said and everything the game knew at that moment.
 *
 * It travels as a zip - report.txt for a person, report.json for the editor, screenshot.png, and the files the
 * project adds. The project adds its own facts from UTheNotesReportSubsystem::OnGatherReport.
 */
struct THENOTES_API FTheNoteReport
{
    static const TCHAR* TextFileName() { return TEXT("report.txt"); }
    static const TCHAR* JsonFileName() { return TEXT("report.json"); }
    static const TCHAR* ScreenshotFileName() { return TEXT("screenshot.png"); }

    /** The report's identity: the note the editor makes of it has the same one, so opening it twice makes one note. */
    FGuid Id;

    /** What the person wrote. */
    FString Text;

    FDateTime CreatedUtc = FDateTime(0);

    /** Long package name of the level, such as /Game/Maps/L_Main. */
    FString Level;

    FVector CameraLocation = FVector::ZeroVector;
    FRotator CameraRotation = FRotator::ZeroRotator;
    float CameraFieldOfView = 90.0f;

    /** The player's pawn; meaningless while bHasPlayer is false - a menu, a cutscene with no pawn. */
    bool bHasPlayer = false;
    FVector PlayerLocation = FVector::ZeroVector;
    FRotator PlayerRotation = FRotator::ZeroRotator;

    /** Everything else known in a line, in the order it was added: a name and a value. */
    TArray<TPair<FString, FString>> Facts;

    /** Where the player walked before the report, oldest first. */
    TArray<FTheNoteTrailPoint> Trail;

    /** Texts the archive carries as files of their own, by name - system.txt. Not kept in the json. */
    TMap<FString, FString> TextFiles;

    /** Files of this computer copied into the archive, name in the archive to path. Not kept in the json. */
    TMap<FString, FString> Files;

    void AddFact(const FString& Name, const FString& Value) { Facts.Emplace(Name, Value); }

    /** Where the thing reported is: the player when there is one, the camera when not. */
    FVector GetPlace() const { return bHasPlayer ? PlayerLocation : CameraLocation; }

    /** The first line of the text, short enough for a title. */
    FString GetTitle() const;

    /** The report as a person reads it. */
    FString ToText() const;

    FString ToJson() const;

    /** Reads what ToJson wrote. False, with the reason, for anything that is not a report. */
    static bool FromJson(const FString& Json, FTheNoteReport& OutReport, FString& OutError);
};

/**
 * Writes a zip in memory, deflated. The engine's own writer is a Developer module a Shipping game does not have.
 * For files that together stay under 4 GB.
 */
class THENOTES_API FTheNoteZip
{
public:
    void Add(const FString& Name, TConstArrayView64<uint8> Data);
    void AddText(const FString& Name, const FString& Text);

    /** Closes the archive and hands over its bytes. */
    TArray64<uint8> Finish();

private:
    TArray64<uint8> Bytes;
    TArray64<uint8> Directory;
    uint16 Count = 0;
};
