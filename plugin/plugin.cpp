// Copyright 2026 ETF2L Contributors, davenonymous
//
// The Metamod:Source plugin: at load, before SourceMod loads its extensions
// and plugins, it finds the engine_srv.so and server_srv.so the server runs
// and has sync_overrides write the gamedata overrides of SourceMod's
// gamedata directory from them, logging to the server console.

#include <ISmmPlugin.h>

#include <dlfcn.h>

#include <exception>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>

#include "gamedata_recipes/check.hpp"
#include "gamedata_recipes/overrides.hpp"
#include "gamedata_recipes/platform.hpp"

namespace fs = std::filesystem;
namespace gr = gamedata_recipes;

namespace {

#if defined(__x86_64__)
constexpr gr::Platform kPlatform = gr::Platform::Linux64;
#else
constexpr gr::Platform kPlatform = gr::Platform::Linux;
#endif

// The file the function at that address was loaded from.
fs::path library_file_of(const void *address) {
	Dl_info info{};
	if (dladdr(address, &info) == 0 || info.dli_fname == nullptr) {
		throw std::runtime_error("cannot tell which library a factory belongs to");
	}
	return info.dli_fname;
}

class GamedataRecipesPlugin : public ISmmPlugin {
public:
	bool Load(PluginId id, ISmmAPI *ismm, char *error, size_t maxlen, bool late) override;
	bool Unload(char *, size_t) override { return true; }
	const char *GetAuthor() override { return "ETF2L Contributors, davenonymous"; }
	const char *GetName() override { return "Gamedata Recipes"; }
	const char *GetDescription() override {
		return "Computes SourceMod gamedata offsets from the running binaries and writes them as gamedata overrides";
	}
	const char *GetURL() override { return "https://github.com/etf2l/mm-gamedata-recipes"; }
	const char *GetLicense() override { return "MIT"; }
	const char *GetVersion() override { return GDR_VERSION; }
	const char *GetDate() override { return __DATE__; }
	const char *GetLogTag() override { return "GDRECIPES"; }
};

GamedataRecipesPlugin g_plugin;

} // namespace

PLUGIN_EXPOSE(GamedataRecipesPlugin, g_plugin);

bool GamedataRecipesPlugin::Load(PluginId id, ISmmAPI *ismm, char *error, size_t maxlen, bool late) {
	PLUGIN_SAVEVARS();
	if (late) {
		META_LOG(g_PLAPI, "loaded late: gamedata SourceMod has read already keeps its values until the next start");
	}
	try {
		const std::map<gr::Library, fs::path> loaded_files = {
		    {gr::Library::Engine, library_file_of(reinterpret_cast<const void *>(ismm->GetEngineFactory(false)))},
		    {gr::Library::Server, library_file_of(reinterpret_cast<const void *>(ismm->GetServerFactory(false)))},
		};
		// Only the running platform's binaries are there.
		gr::Binaries binaries([&](gr::Library library, gr::Platform platform) -> std::optional<fs::path> {
			if (platform != kPlatform) {
				return std::nullopt;
			}
			return loaded_files.at(library);
		});
		const fs::path gamedata_dir = fs::path(ismm->GetBaseDir()) / "addons" / "sourcemod" / "gamedata";
		gr::sync_overrides(gamedata_dir, kPlatform, binaries,
		                   [](const std::string &message) { META_LOG(g_PLAPI, "%s", message.c_str()); });
	} catch (const std::exception &failure) {
		// Never fail the load: SourceMod still has the gamedata files' own values.
		META_LOG(g_PLAPI, "%s", failure.what());
	}
	return true;
}
