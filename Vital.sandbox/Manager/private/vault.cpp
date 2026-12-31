/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: vault.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 25/12/2026
     Desc: Vault Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Manager/public/vault.h>
#include <Vital.sandbox/Manager/public/kit.h>
#include <Vital.sandbox/Manager/public/resource.h>


////////////////////////////
// Vital: Manager: Vault //
////////////////////////////

#if defined(VSDK_Client)
namespace Vital::Manager::Vault {
    namespace Internal {
        constexpr const char* NAME = "Vault.manager";
        constexpr const char* INDEX_URL = "https://raw.githubusercontent.com/" VSDK_VAULT_REPO "/main/vault.json";
        constexpr const char* DOWNLOAD_PREFIX = "https://github.com/";
        constexpr const char* RECORD = ".vault_record";
        constexpr const char* KEPT = "data";
        std::mutex mutex;

        std::string get_string(const rapidjson::Value& entry, const char* key) {
            return entry.HasMember(key) && entry[key].IsString() ? entry[key].GetString() : "";
        }

        std::vector<std::string> get_list(const rapidjson::Value& entry, const char* key) {
            std::vector<std::string> result;
            if (!entry.HasMember(key) || !entry[key].IsArray()) return result;
            for (const auto& value : entry[key].GetArray()) if (value.IsString()) result.emplace_back(value.GetString());
            return result;
        }

        const rapidjson::Value* find(const rapidjson::Document& index, const std::string& id) {
            if (index.HasParseError() || !index.IsObject() || !index.HasMember("resources") || !index["resources"].IsArray()) return nullptr;
            for (const auto& entry : index["resources"].GetArray()) {
                if (entry.IsObject() && get_string(entry, "id") == id) return &entry;
            }
            return nullptr;
        }

        bool is_kept(const std::filesystem::path& relative) {
            auto part = relative.begin();
            if (part == relative.end() || *part != "resources") return false;
            if (++part == relative.end() || ++part == relative.end() || *part != KEPT) return false;
            return ++part != relative.end();
        }

        std::map<std::string, std::string> hash_files(const std::filesystem::path& root) {
            std::map<std::string, std::string> result;
            for (const auto& item : std::filesystem::recursive_directory_iterator(root)) {
                if (item.is_directory()) continue;
                const std::filesystem::path relative = item.path().lexically_relative(root);
                if (relative != RECORD && !is_kept(relative)) result[relative.generic_string()] = Tool::Crypto::hash_file("sha256", item.path().string());
            }
            return result;
        }

        bool is_current(const std::filesystem::path& target, const std::string& version) {
            std::ifstream record(target / RECORD);
            std::string line;
            if (!std::getline(record, line) || line != version) return false;

            std::map<std::string, std::string> expected;
            while (std::getline(record, line)) {
                const std::size_t split = line.find(' ');
                if (split != std::string::npos) expected[line.substr(split + 1)] = line.substr(0, split);
            }
            return expected == hash_files(target);
        }

        std::string get_commit(const rapidjson::Value& entry, const std::string& id) {
            const std::string commit = get_string(entry, "commit");
            const std::string url = get_string(entry, "archive_url");
            const std::string path = get_string(entry, "path");
            const bool pinned = commit.size() == 40 && std::all_of(commit.begin(), commit.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
            if (!pinned || url.rfind(DOWNLOAD_PREFIX, 0) != 0 || url.find(commit) == std::string::npos) throw std::runtime_error(fmt::format("`{}` has no verified download", id));
            if (!path.empty() && !Tool::File::sanitize(path)) throw std::runtime_error(fmt::format("`{}` has an invalid path", id));
            return commit;
        }

        void fetch(const rapidjson::Value& entry, const std::string& id, const std::filesystem::path& target) {
            const std::filesystem::path cache(Tool::get_directory("cache", "vault"));
            const std::filesystem::path zip = cache / (id + ".zip");
            const std::filesystem::path stage = cache / id;
            struct Cleanup {
                std::filesystem::path zip, stage;
                ~Cleanup() {
                    std::error_code ec;
                    std::filesystem::remove(zip, ec);
                    std::filesystem::remove_all(stage, ec);
                }
            } cleanup { zip, stage };

            Tool::log("sbox", NAME, fmt::format("downloading `{}`...", id));
            if (!Tool::HTTP::download(get_string(entry, "archive_url"), zip.string(), Tool::HTTP::DEFAULT_MAX_DOWNLOAD, {}, 600)) throw std::runtime_error(fmt::format("`{}` download failed", id));
            if (!Manager::Kit::get_singleton() -> extract(zip.string(), stage.string())) throw std::runtime_error(fmt::format("`{}` extraction failed", id));

            std::filesystem::path source;
            for (const auto& item : std::filesystem::directory_iterator(stage)) {
                if (item.is_directory()) { source = item.path(); break; }
            }
            const std::string path = get_string(entry, "path");
            if (!path.empty()) source /= path;
            if (source.empty() || !std::filesystem::exists(source / "manifest.yaml")) throw std::runtime_error(fmt::format("`{}` has no manifest", id));
            std::filesystem::create_directories(target);
            std::filesystem::copy(source, target, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
        }

        void sync(const rapidjson::Document& index, const rapidjson::Value& game, const std::string& id, const std::filesystem::path& target) {
            std::string version = get_commit(game, id);
            std::vector<std::string> queue = get_list(game, "dependencies");
            std::vector<std::pair<std::string, const rapidjson::Value*>> dependencies;
            std::unordered_set<std::string> seen;
            for (std::size_t i = 0; i < queue.size(); ++i) {
                const std::string name = queue[i];
                if (!seen.insert(name).second) continue;
                if (!Manager::Resource::is_name(name)) throw std::runtime_error(fmt::format("`{}` is not a valid resource name", name));

                const rapidjson::Value* entry = find(index, name);
                dependencies.emplace_back(name, entry);
                if (!entry) continue;
                version += fmt::format(" {}={}", name, get_commit(*entry, name));
                for (auto& dependency : get_list(*entry, "dependencies")) queue.push_back(std::move(dependency));
            }
            if (is_current(target, version)) return;

            std::filesystem::path stage = target, old = target;
            stage.replace_filename(fmt::format(".{}.new", id));
            old.replace_filename(fmt::format(".{}.old", id));
            std::filesystem::remove_all(stage);
            std::filesystem::remove_all(old);
            fetch(game, id, stage);
            if (!std::filesystem::is_directory(stage / "resources")) throw std::runtime_error(fmt::format("`{}` has no `resources` folder", id));
            for (const auto& [name, entry] : dependencies) {
                const std::filesystem::path folder = stage / "resources" / name;
                if (std::filesystem::exists(folder / "manifest.yaml")) continue;
                if (!entry) throw std::runtime_error(fmt::format("dependency `{}` is not available in the vault", name));
                fetch(*entry, name, folder);
            }
            if (std::filesystem::is_directory(target / "resources")) {
                for (const auto& item : std::filesystem::directory_iterator(target / "resources")) {
                    const std::filesystem::path kept = item.path() / KEPT;
                    if (!std::filesystem::is_directory(kept)) continue;
                    const std::filesystem::path destination = stage / "resources" / item.path().filename() / KEPT;
                    std::filesystem::create_directories(destination);
                    std::filesystem::copy(kept, destination, std::filesystem::copy_options::recursive | std::filesystem::copy_options::skip_existing);
                }
            }

            const auto files = hash_files(stage);
            {
                std::ofstream record(stage / RECORD, std::ios::trunc);
                record << version << '\n';
                for (const auto& [path, hash] : files) record << hash << ' ' << path << '\n';
            }
            if (std::filesystem::exists(target)) std::filesystem::rename(target, old);
            std::filesystem::rename(stage, target);
            std::filesystem::remove_all(old);
        }
    }

    void install(const std::string& id) {
        std::lock_guard<std::mutex> lock(Internal::mutex);
        const std::filesystem::path target(Tool::get_directory("resources", "singleplayer", id));
        const bool installed = std::filesystem::exists(target / "manifest.yaml");

        try {
            rapidjson::Document index;
            index.Parse(Tool::HTTP::get(Internal::INDEX_URL, {}, 15).c_str());
            const rapidjson::Value* game = Internal::find(index, id);
            if (!game) throw std::runtime_error(fmt::format("`{}` is not available in the vault", id));
            const auto tags = Internal::get_list(*game, "tags");
            if (std::find(tags.begin(), tags.end(), "singleplayer") == tags.end()) throw std::runtime_error(fmt::format("`{}` is not a singleplayer game", id));
            Internal::sync(index, *game, id, target);
        }
        catch (const std::exception& e) {
            if (!installed) throw;
            Tool::log("warn", Internal::NAME, fmt::format("launching local `{}` — {}", id, e.what()));
        }
    }
}
#endif
