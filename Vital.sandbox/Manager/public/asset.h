/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: asset.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Asset Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>
#include <Vital.sandbox/Manager/public/network.h>


////////////////////////////
// Vital: Manager: Asset //
////////////////////////////

namespace Vital::Manager {
    class Asset : public godot::Node, public Tool::Base<Asset> {
        friend class Tool::Base<Asset>;

        public:
            // Constants //
            static constexpr const char* Name = "Asset.manager";
        private:
            // Internals //
            struct Internal {
                // Constants //
                static constexpr int HTTP_PORT = 7778;
                #if defined(VSDK_Client)
                static constexpr int MAX_DOWNLOADS = 4;
                static constexpr size_t MAX_ASSET_SIZE = 1024ull * 1024 * 1024;
                #endif


                // Types //
                struct Asset_Entry {
                    std::string hash;
                    std::string group = "";
                };

                #if defined(VSDK_Client)
                struct Manifest_Entry {
                    std::string path, hash, group;
                };

                struct Download {
                    std::string path;
                    std::unordered_set<std::string> groups;
                    std::atomic<bool> cancelled { false };
                    std::unordered_map<std::string, uint32_t> gens;
                };

                struct Pending_Spawn {
                    godot::ObjectID placeholder;
                    int authority_peer = 1;
                };
                #endif


                // Helpers //
                static bool is_valid_asset_path(const std::string& path);
                static bool is_within_resources(const std::string& root_dir, const std::string& path);
                static std::string hash_file(const std::string& path);
                #if !defined(VSDK_Client)
                static void send_json(httplib::Response& res, const rapidjson::Value& value);
                #endif
            };


            // Members //
            mutable std::shared_mutex registered_assets_mutex;
            std::unordered_map<std::string, Internal::Asset_Entry> registered_assets;
            #if defined(VSDK_Client)
            std::unordered_map<std::string, std::shared_ptr<Internal::Download>> active_downloads;
            std::unordered_map<std::string, std::vector<Internal::Pending_Spawn>> spawn_queue;
            std::unordered_map<std::string, int> group_pending_counts;
            std::unordered_map<std::string, uint32_t> group_generations;
            std::deque<std::function<void()>> download_queue;
            std::shared_ptr<bool> lifetime = std::make_shared<bool>(true);
            std::string server_http_ip;
            std::string server_id;
            uint32_t spawn_generation = 0;
            int running_downloads = 0;
            #else
            Tool::HTTP::Server http_server;
            std::unordered_set<int> pending_manifest_peers;
            #endif


            // Instantiators //
            Asset();
            ~Asset();


            // Helpers //
            #if defined(VSDK_Client)
            void download_file(const std::string& path, const std::string& expected_hash, const std::string& base_url, const std::string& group);
            void pump_downloads();


            // Events //
            void on_manifest(const Tool::Stack& arguments);
            void on_file_ready(const std::string& path, const std::string& group);
            #endif
        public:
            // Managers //
            void init();
            void clear();
            void register_asset(const std::string& path, const std::string& group = "", bool silenced = false);
            void register_assets(const std::vector<std::string>& paths, const std::string& group = "");
            void unregister_group(const std::string& group);
            void broadcast_manifest(int peer_id = -1, bool deferred = false);
            #if !defined(VSDK_Client)
            bool start_http_server();
            void stop_http_server();
            #endif


            // Checkers //
            #if !defined(VSDK_Client)
            bool is_http_server_running() const;
            #else
            bool is_downloading(const std::string& path) const;
            bool is_downloading() const;
            bool is_group_pending(const std::string& group) const;
            #endif


            // Getters //
            #if !defined(VSDK_Client)
            int get_http_port() const;
            #else
            std::string get_resources_root() const;
            #endif


            // Setters //
            #if !defined(VSDK_Client)
            void set_http_port(int port);
            #else
            void set_server_http_ip(const std::string& ip);
            void set_server_id(const std::string& ip, int port);
            #endif


            // Misc //
            #if defined(VSDK_Client)
            void cancel_group(const std::string& group);
            void cancel_all();
            // TODO: REMOVE IT? or move under Model?
            void queue_spawn(const std::string& name, godot::ObjectID placeholder, int authority_peer = 1);
            void flush_spawn_queue(const std::string& loaded_name);
            void flush_ready_spawns();
            void clear_spawn_queue(const std::string& loaded_name);
            void clear_spawn_queue_prefix(const std::string& prefix);
            #endif
    };
}
