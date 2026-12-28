/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: resource.h
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Resource Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#pragma once
#include <Vital.sandbox/Engine/public/core.h>


///////////////////////////////
// Vital: Manager: Resource //
///////////////////////////////

namespace Vital::Manager {
    class Resource : public godot::Node, public Tool::Base<Resource> {
        friend class Tool::Base<Resource>;
        
        public:
            static constexpr const char* Name = "Resource.manager";
            inline static const std::unordered_set<std::string> Types = {"shared", "server", "client"};

            enum class State {
                Loaded,
                Running
            };

            struct Script {
                std::string src;
                std::string type;
            };

            struct Manifest {
                std::string ref;
                std::string name;
                std::string author;
                std::string version;
                std::vector<Script> scripts;
                std::vector<std::string> files;
                std::vector<std::string> models;
                std::vector<std::string> dependencies;
                std::unordered_map<std::string, std::string> script_hashes;
                std::unordered_map<std::string, std::string> file_hashes;
            };
        private:
            // Internals //
            struct Internal {
                private:
                    inline static std::mutex state_mutex;
                    inline static std::unordered_map<std::string, int32_t> run_ids;
                    inline static std::unordered_map<std::string, uint32_t> resource_lifecycle_gen;
                    #if !defined(VSDK_Client)
                    inline static std::unordered_set<std::string> resource_restarting;
                    inline static std::unordered_set<std::string> resource_restart_pending;
                    #endif
                public:
                    // Helpers //
                    static std::string chunk_name(const std::string& resource, const std::string& src);
                    static Tool::Stack pack_manifest(const Manifest& manifest);
                    static void unpack_manifest(const Tool::Stack& args, std::vector<Script>& scripts, std::vector<std::string>& files, std::vector<std::string>& models, std::vector<std::string>& dependencies);
                    static void log_errors(const std::string& name, const std::string& headline, const std::vector<std::string>& errors);
                    static bool validate_scripts(const std::string& name, std::vector<std::pair<std::string, std::string>>& sources);
                    static void execute_scripts(const std::string& name, std::vector<std::pair<std::string, std::string>>& sources);
                    static void load_models(const std::string& name);
                    static void execute_resource(std::string name);
                    #if defined(VSDK_Client)
                    static bool register_resource(std::string name, const std::vector<Script>& scripts, const std::vector<std::string>& files, const std::vector<std::string>& models, const std::vector<std::string>& dependencies);
                    #else
                    static bool parse_manifest(Manifest& resource, Tool::YAML& manifest, const std::string& base, std::vector<std::string>& errors);
                    static bool reload_manifest(const std::string& name, std::vector<std::string>& errors);
                    static bool resolve_dependencies(const std::string& name, std::vector<std::string>& order, std::vector<std::string>& errors, std::vector<std::string>& stack);
                    static Tool::Stack build_packet(const std::string& event, const std::string& name, const Manifest* manifest = nullptr);
                    #endif


                    // Lifecycle //
                    static uint32_t lifecycle_get(const std::string& name);
                    static uint32_t lifecycle_bump(const std::string& name);
                    #if !defined(VSDK_Client)
                    static void finish_restart_cycle(const std::string& name);
                    #endif


                    // Checkers //
                    static bool is_loaded(const std::string& name);
                    static bool is_running(const std::string& name);
                    #if defined(VSDK_Client)
                    static bool is_pending(const std::string& name);
                    #endif


                    // Getters //
                    static const Manifest* get_resource(const std::string& name);
                    static std::vector<const Manifest*> get_all_resources();
                    static std::vector<const Manifest*> get_resources(State type);
                    static int32_t get_run_id(const std::string& name);
                    #if !defined(VSDK_Client)
                    static const std::string& get_package();
                    static std::vector<std::string> get_package_bootstrap();
                    #endif


                    // Setters //
                    #if defined(VSDK_Client)
                    static void set_run_id(const std::string& name, int32_t id);
                    #endif


                    // Misc //
                    static bool start(std::string name);
                    static bool stop(std::string name);
                    static void stop_all();
                    #if !defined(VSDK_Client)
                    static void scan();
                    static bool restart(std::string name);
                    static void start_all();
                    static void restart_all();
                    static int32_t next_run_id(const std::string& name);
                    #endif
            };


            // Members //
            mutable std::mutex mutex;
            std::vector<Manifest> resources;
            std::unordered_set<std::string> running;
            #if !defined(VSDK_Client)
            std::vector<std::string> resource_order;
            #endif


            // Instantiators //
            Resource() = default;
            ~Resource() = default;
        public:
            // Managers //
            void init();
            #if !defined(VSDK_Client)
            void sync(int peer_id) const;
            #endif


            // Checkers //
            static bool is_name(const std::string& name);
            static bool is_type(const std::string& type);
            bool is_loaded(const std::string& name) const;
            bool is_running(const std::string& name) const;
            #if defined(VSDK_Client)
            bool is_pending(const std::string& name) const;
            #endif


            // Getters //
            const Manifest* get_resource(const std::string& name) const;
            std::vector<const Manifest*> get_all_resources() const;
            std::vector<const Manifest*> get_resources(State type) const;
            int get_resource_count(State type) const;
            static std::string get_resource_base(const std::string& name, bool require_running = false);
            static std::string get_resources_root();
            static std::string get_resource_root_directory();
            static std::string get_resource_from_vm(Vital::Sandbox::Machine* vm);
            static std::pair<std::string, std::string> get_resource_scoped_path(Vital::Sandbox::Machine* vm, std::string path);


            // Misc //
            bool start(std::string name);
            bool stop(std::string name);
            void stop_all();
            #if !defined(VSDK_Client)
            void scan();
            bool restart(std::string name);
            void start_all();
            void restart_all();
            #endif
    };
}