#include "setup.h"
#include "game_files.h"
#include "imgui.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace
{
// The first episode is shareware: it may be passed on for free.
const char* const SOURCES[] = {
   "https://archive.org/download/Keen4e-sw/keen4.zip",
   "https://dosgames.com/files/DOSBOX_KEEN4.ZIP",
};

SDL_Window* window;
char game_folder[1000], download_path[1200], message[300];
SDL_Process* download;
size_t source;
bool complete;

void say(const char* text) { SDL_strlcpy(message, text, sizeof message); }

void take(const char* path)
{
   switch (game_files_take(path, game_folder))
   {
      case GameFiles::Complete: complete = true; break;
      case GameFiles::Incomplete: say("Some files are still missing. Open them too, or the whole zip file."); break;
      case GameFiles::NotRecognized: say("This is not the right file. Open the zip file or KEEN4E.EXE of episode 4, version 1.4 EGA."); break;
      case GameFiles::CannotWrite: say("The game cannot be saved here. Move this program to another folder and start it again."); break;
   }
}

#ifdef __EMSCRIPTEN__
constexpr const char* CHOSEN_FILE = "/chosen";

extern "C" EMSCRIPTEN_KEEPALIVE void setup_file_chosen()
{
   take(CHOSEN_FILE);
   SDL_RemovePath(CHOSEN_FILE);
}

// clang-format off
EM_JS(void, open_file_chooser, (), {
   const input = document.createElement("input");
   input.type = "file";
   input.multiple = true;
   input.onchange = async () => {
      for (const file of input.files) {
         FS.writeFile("/chosen", new Uint8Array(await file.arrayBuffer()));
         _setup_file_chosen();
      }
   };
   input.click();
});
// clang-format on

// A page may not read files from other sites, so the browser downloads the file and the player chooses it.
void start_download() { SDL_OpenURL(SOURCES[0]); }
void check_download() {}
#else
// The answer can arrive on another thread.
void SDLCALL on_file_chosen(void*, const char* const* files, int)
{
   const auto run = [](SDL_MainThreadCallback callback, const char* text) {
      SDL_RunOnMainThread(callback, SDL_strdup(text), false);
   };
   if (!files)
      run([](void* text) { say(static_cast<char*>(text)); SDL_free(text); }, "Choosing a file does not work here. Drop the file onto this window instead.");
   else if (*files)
      run([](void* path) { take(static_cast<char*>(path)); SDL_free(path); }, *files);
}

void open_file_chooser()
{
   say("");
   static const SDL_DialogFileFilter filters[] = {{"The game (zip, exe, ck4)", "zip;ZIP;exe;EXE;ck4;CK4"}, {"All files", "*"}};
   SDL_ShowOpenFileDialog(on_file_chosen, nullptr, window, filters, SDL_arraysize(filters), nullptr, false);
}

// Windows, macOS and SteamOS all bring the program "curl".
void start_curl()
{
   char program[400] = "curl";
#ifdef SDL_PLATFORM_WINDOWS
   const char* windows = SDL_getenv("SystemRoot");
   SDL_snprintf(program, sizeof program, "%s\\System32\\curl.exe", windows ? windows : "C:\\Windows");
#endif
   const char* arguments[] = {program, "-fsSL", "--connect-timeout", "15", "--max-time", "120", "-o", download_path, SOURCES[source], nullptr};
   // Steam makes programs use its own libraries, which curl does not get along with.
   SDL_Environment* environment = SDL_CreateEnvironment(true);
   SDL_UnsetEnvironmentVariable(environment, "LD_LIBRARY_PATH");
   SDL_UnsetEnvironmentVariable(environment, "LD_PRELOAD");
   const SDL_PropertiesID options = SDL_CreateProperties();
   SDL_SetPointerProperty(options, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, arguments);
   SDL_SetPointerProperty(options, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
   SDL_SetBooleanProperty(options, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);  // no console window
   download = SDL_CreateProcessWithProperties(options);
   SDL_DestroyProperties(options);
   SDL_DestroyEnvironment(environment);
}

// Tries one source after another until a download starts.
void download_from_next_source()
{
   for (; source < SDL_arraysize(SOURCES); source++)
   {
      start_curl();
      if (download) return;
   }
   say("The download did not work. Check your internet connection and try again.");
}

void start_download()
{
   say("");
   source = 0;
   download_from_next_source();
}

void check_download()
{
   if (!download || !SDL_WaitProcess(download, false, nullptr)) return;
   SDL_DestroyProcess(download);
   download = nullptr;
   const bool arrived = SDL_GetPathInfo(download_path, nullptr) && game_files_take(download_path, game_folder) == GameFiles::Complete;
   SDL_RemovePath(download_path);
   if (arrived)
   {
      complete = true;
      return;
   }
   source++;
   download_from_next_source();
}
#endif
}  // namespace

void setup_start(SDL_Window* on_window, const char* game, const char* save)
{
   window = on_window;
   SDL_strlcpy(game_folder, game, sizeof game_folder);
   SDL_snprintf(download_path, sizeof download_path, "%s/download.zip", save);
}

void setup_event(const SDL_Event& event)
{
   if (event.type == SDL_EVENT_DROP_FILE && !download) take(event.drop.data);
}

namespace
{
void centered_text(const char* text, float size, ImU32 color)
{
   ImGui::PushFont(nullptr, size);
   ImGui::PushStyleColor(ImGuiCol_Text, color);
   const float width = ImGui::GetWindowSize().x, padding = ImGui::GetStyle().WindowPadding.x;
   const float room = width - 2 * padding, needed = ImGui::CalcTextSize(text, nullptr, false, room).x;
   ImGui::SetCursorPosX((width - needed) / 2);
   ImGui::PushTextWrapPos(width - padding);
   ImGui::TextUnformatted(text);
   ImGui::PopTextWrapPos();
   ImGui::PopStyleColor();
   ImGui::PopFont();
}

void space(float height) { ImGui::Dummy(ImVec2(0, height)); }

bool main_button(const char* text, ImVec2 size)
{
   ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(41, 115, 219, 255));
   ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(61, 138, 242, 255));
   ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(33, 97, 189, 255));
   const bool pressed = ImGui::Button(text, size);
   ImGui::PopStyleColor(3);
   return pressed;
}
}  // namespace

bool setup_interface()
{
   check_download();
#ifdef __EMSCRIPTEN__
   const char* const explanation = "Download Commander Keen 4 for free, then open the file here.";
   const char* const download_text = "1.  Download the game";
   const char* const choose_text = "2.  Open the downloaded file";
   const char* const hint = "The game stays in this browser. Nothing is uploaded.";
#else
   const char* const explanation = "Commander Keen 4 is needed to play. It is a free download.";
   const char* const download_text = "Download and play";
   const char* const choose_text = "Use my own copy";
   const char* const hint = "Only needed once, 0.6 MB";
#endif
   const ImGuiViewport* screen = ImGui::GetMainViewport();
   const float text_size = ImGui::GetStyle().FontSizeBase, unit = ImGui::GetFontSize();
   const ImU32 white = ImGui::GetColorU32(ImGuiCol_Text), grey = ImGui::GetColorU32(ImGuiCol_TextDisabled), yellow = IM_COL32(255, 204, 92, 255);
   const ImVec2 button(-FLT_MIN, 2.8f * unit);
   ImGui::SetNextWindowPos(screen->Pos);
   ImGui::SetNextWindowSize(screen->Size);
   const float side = SDL_max(unit, (screen->Size.x - 24 * unit) / 2);
   ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(side, 0));
   ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
   ImGui::Begin("setup", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
   ImGui::SetCursorPosY(SDL_max(unit, (screen->Size.y - 19 * unit) / 2));

   centered_text("Keen Memories", 2.2f * text_size, white);
   centered_text(explanation, text_size, grey);
   space(1.2f * unit);
   ImGui::BeginDisabled(download != nullptr);
   if (main_button(download ? "Downloading..." : download_text, button)) start_download();
   ImGui::SetItemDefaultFocus();
   if (ImGui::IsWindowAppearing()) ImGui::SetNavCursorVisible(true);  // so that the first press on a gamepad already counts
   if (ImGui::Button(choose_text, button)) open_file_chooser();
   ImGui::EndDisabled();
   space(0.4f * unit);
   if (*message)
      centered_text(message, text_size, yellow);
   else
      centered_text(hint, 0.85f * text_size, grey);

   ImGui::End();
   ImGui::PopStyleVar(2);
   return complete;
}
