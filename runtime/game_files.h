// The four files of the original game: recognized by their content, taken from anywhere, kept in one folder.
#pragma once

// Whether the folder holds the right version of all four files.
bool game_files_complete(const char* folder);

// Looks for the game in a zip archive, a folder, or any of the four files. The other files may lie next to the given one.
// Files found earlier are remembered, so they can also be given one after another.
enum class GameFiles { Complete, Incomplete, NotRecognized, CannotWrite };
GameFiles game_files_take(const char* path, const char* folder);
