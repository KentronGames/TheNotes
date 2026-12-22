// (c) 2026 Kentron Cowboys. All rights reserved.

#pragma once

#include "CoreMinimal.h"

#include "TheNoteReport.h"

/** Brings a bug report written in the game back into the editor: its level, its camera, its picture, and a note where it happened. */
struct THENOTESEDITOR_API FTheNotesReportOpener
{
    /** Asks for the archive and opens it. */
    static void OpenWithDialog();

    /**
     * Opens the report's level (asking to save what is unsaved), loads the world around the place, puts the viewport where
     * the player's camera was, leaves a note with the text, and shows the picture. A report opened again finds its note.
     */
    static bool Open(const FString& ArchivePath, FString& OutError);

    /** Reads an archive: the report and its picture's PNG bytes, empty when it has none. */
    static bool ReadArchive(const FString& ArchivePath, FTheNoteReport& OutReport, TArray<uint8>& OutPicture, FString& OutError);

    /** The note a report becomes. */
    static struct FTheNoteRecord MakeRecord(const FTheNoteReport& Report);
};
