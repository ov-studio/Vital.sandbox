/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: vault.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 25/12/2026
     Desc: Vault Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Vital/tool.h>


////////////////////////////
// Vital: Manager: Vault //
////////////////////////////

#if defined(VSDK_Client)
namespace Vital::Manager {
    class Vault : public Tool::Base<Vault> {
        friend class Tool::Base<Vault>;

        public:
            static constexpr const char* Name = "Vault.manager";
        private:
            // Constants //
            static constexpr const char* index_url = "https://raw.githubusercontent.com/" VSDK_VAULT_REPO "/main/vault.json";
            static constexpr const char* download_prefix = "https://github.com/";
            static constexpr const char* record_file = ".vault_record";
            static constexpr const char* data_directory = "data";


            // Internals //
            struct Internal {
                struct Cleanup {
                    std::filesystem::path zip, stage;
                    ~Cleanup();
                };


                // Helpers //
                static bool is_data(const std::filesystem::path& relative);
                static bool is_current(const std::filesystem::path& target, const std::string& version);
                static bool is_singleplayer(const rapidjson::Value& entry);
                static std::string get_string(const rapidjson::Value& entry, const char* key);
                static std::vector<std::string> get_list(const rapidjson::Value& entry, const char* key);
                static std::string get_commit(const rapidjson::Value& entry, const std::string& id);
                static const rapidjson::Value* find(const rapidjson::Document& index, const std::string& id);
                static std::map<std::string, std::string> hash_files(const std::filesystem::path& root);
                static void fetch(const rapidjson::Value& entry, const std::string& id, const std::filesystem::path& target);
                static void sync(const rapidjson::Document& index, const rapidjson::Value& game, const std::string& id, const std::filesystem::path& target);
            };


            // Members //
            inline static std::mutex mutex;
        public:
            // Managers //
            static void install(const std::string& id);
    };
}
#endif
