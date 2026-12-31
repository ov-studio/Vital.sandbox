/*----------------------------------------------------------------
     Resource: Vital.sandbox
     Script: Manager: resource.cpp
     Author: ov-studio
     Developer(s): Aviril, Tron, Mario, Аниса, A-Variakojiene
     DOC: 14/09/2022
     Desc: Resource Manager
----------------------------------------------------------------*/


//////////////
// Imports //
//////////////

#include <Vital.sandbox/Manager/public/resource.h>
#include <Vital.sandbox/Manager/public/network.h>
#include <Vital.sandbox/Manager/public/asset.h>
#include <Vital.sandbox/Manager/public/sandbox.h>
#include <Vital.sandbox/Engine/public/model.h>


///////////////////////////////
// Vital: Manager: Resource //
///////////////////////////////

namespace Vital::Manager {
    // Helpers //
    std::string Resource::Internal::chunk_name(const std::string& resource, const std::string& src) {
        return fmt::format("{}/{}", resource, src);
    }

    Tool::Stack Resource::Internal::pack_manifest(const Manifest& manifest) {
        Tool::Stack out;
        Tool::Stack scripts;
        Tool::Stack files;
        Tool::Stack models;
        Tool::Stack dependencies;
        for (const auto& s : manifest.scripts) {
            Tool::Stack entry;
            entry.object["src"] = Tool::Stack_Value(s.src);
            entry.object["type"] = Tool::Stack_Value(s.type);
            scripts.array.push_back(Tool::Stack_Value(std::move(entry)));
        }
        out.object["scripts"] = Tool::Stack_Value(std::move(scripts));
        for (const auto& f : manifest.files) files.array.push_back(Tool::Stack_Value(f));
        out.object["files"] = Tool::Stack_Value(std::move(files));
        for (const auto& f : manifest.models) models.array.push_back(Tool::Stack_Value(f));
        out.object["models"] = Tool::Stack_Value(std::move(models));
        for (const auto& d : manifest.dependencies) dependencies.array.push_back(Tool::Stack_Value(d));
        out.object["dependencies"] = Tool::Stack_Value(std::move(dependencies));
        return out;
    }

    void Resource::Internal::unpack_manifest(const Tool::Stack& arguments, std::vector<Script>& scripts, std::vector<std::string>& files, std::vector<std::string>& models, std::vector<std::string>& dependencies) {
        if (const auto sv = arguments.get("scripts")) {
            const auto& nested = *sv -> as<std::shared_ptr<Tool::Stack>>();
            scripts.reserve(nested.array.size());
            for (const auto& entry : nested.array) {
                const auto& s = *entry.as<std::shared_ptr<Tool::Stack>>();
                scripts.push_back({ s.object.at("src").as<std::string>(), s.object.at("type").as<std::string>() });
            }
        }
        if (const auto sv = arguments.get("files")) {
            const auto& nested = *sv -> as<std::shared_ptr<Tool::Stack>>();
            files.reserve(nested.array.size());
            for (const auto& entry : nested.array) files.push_back(entry.as<std::string>());
        }
        if (const auto sv = arguments.get("models")) {
            const auto& nested = *sv -> as<std::shared_ptr<Tool::Stack>>();
            models.reserve(nested.array.size());
            for (const auto& entry : nested.array) models.push_back(entry.as<std::string>());
        }
        if (const auto sv = arguments.get("dependencies")) {
            const auto& nested = *sv -> as<std::shared_ptr<Tool::Stack>>();
            dependencies.reserve(nested.array.size());
            for (const auto& entry : nested.array) dependencies.push_back(entry.as<std::string>());
        }
    }

    void Resource::Internal::log_errors(const std::string& name, const std::string& headline, const std::vector<std::string>& errors) {
        std::string report = fmt::format("resource `{}` {}\n", name, headline);
        report += fmt::format("> Errors ({}):\n", errors.size());
        for (const auto& err : errors) report += fmt::format("> {}\n", err);
        Manager::Resource::get_singleton() -> log("error", report);
    }

    bool Resource::Internal::validate_scripts(const std::string& name, std::vector<std::pair<std::string, std::string>>& sources) {
        Tool::assert_main_thread("Resource::Internal::validate_scripts");
        auto vm = Manager::Sandbox::get_singleton() -> get_vm();
        const Manifest* resource;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            resource = Internal::get_resource(name);
        }
        if (!resource) return false;

        std::vector<std::string> errors;
        for (const auto& script : resource -> scripts) {
            #if defined(VSDK_Client)
            if (!Resource::is_type(script.type)) continue;
            #endif
            std::string source;
            try { source = Tool::File::read_text(Resource::get_resource_base(name), script.src); }
            catch (...) { errors.push_back(fmt::format("`{}` failed to read", script.src)); continue; }
            auto err = vm -> compile_string(source, Internal::chunk_name(resource -> ref, script.src));
            if (!err.empty()) { errors.push_back(fmt::format("`{}` failed to compile ({})", script.src, err)); continue; }
            if (Resource::is_type(script.type)) sources.emplace_back(script.src, std::move(source));
        }
        if (!errors.empty()) {
            Internal::log_errors(name, "failed to start", errors);
            return false;
        }
        return true;
    }

    void Resource::Internal::execute_scripts(const std::string& name, std::vector<std::pair<std::string, std::string>>& sources) {
        Tool::assert_main_thread("Resource::Internal::execute_scripts");
        auto vm = Manager::Sandbox::get_singleton() -> get_vm();
        const Manifest* resource;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            resource = Internal::get_resource(name);
        }
        if (!resource) return;

        vm -> create_environment(name);
        vm -> pop(1);
        for (const auto& [src, source] : sources) {
            vm -> get_reference("env", name, true);
            vm -> load_string(source, Internal::chunk_name(resource -> ref, src), true, vm -> get_count());
            vm -> pop(1);
        }
    }

    void Resource::Internal::load_models(const std::string& name) {
        Tool::assert_main_thread("Resource::Internal::load_models");
        const Manifest* resource;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            resource = Internal::get_resource(name);
        }
        if (!resource) return;

        #if !defined(VSDK_Client)
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            const_cast<Manifest*>(resource) -> models = Engine::Model::filter_resource_models(name, resource -> files);
        }
        #endif
        if (resource -> models.empty()) return;
        Engine::Model::sync_resource_models(name, resource -> models);
    }

    void Resource::Internal::execute_resource(std::string name) {
        Tool::assert_main_thread("Resource::Internal::execute_resource");
        std::vector<std::pair<std::string, std::string>> sources;
        if (!Internal::validate_scripts(name, sources)) return;

        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            Manager::Resource::get_singleton() -> running.insert(name);
            #if !defined(VSDK_Client)
            Manager::Resource::get_singleton() -> resource_order.erase(std::remove(Manager::Resource::get_singleton() -> resource_order.begin(), Manager::Resource::get_singleton() -> resource_order.end(), name), Manager::Resource::get_singleton() -> resource_order.end());
            Manager::Resource::get_singleton() -> resource_order.push_back(name);
            #endif
        }
        #if !defined(VSDK_Client)
        Internal::next_run_id(name);
        #endif
        Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` started", name));

        Internal::load_models(name);
        Internal::execute_scripts(name, sources);
        #if !defined(VSDK_Client)
            Engine::Core::get_singleton() -> enqueue([name]() {
                Tool::Stack packet;
                {
                    std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
                    if (!Internal::is_running(name)) return;
                    const Manifest* resource = Internal::get_resource(name);
                    if (!resource) return;
                    packet = Internal::build_packet("resource:start", name, resource);
                }
                Manager::Network::get_singleton() -> broadcast(std::move(packet));
                Manager::Sandbox::get_singleton() -> signal("resource:start", Tool::Stack_Value(name));
            });
        #else
            Manager::Sandbox::get_singleton() -> signal("resource:start", Tool::Stack_Value(name));
            Tool::Stack ready = Tool::Stack::make_packet(Resource::Name, {
                Tool::Stack_Value(std::string("resource:ready")),
                Tool::Stack_Value(name)
            });
            ready.object["run"] = Tool::Stack_Value(Internal::get_run_id(name));
            Manager::Network::get_singleton() -> send_to_server(ready);
        #endif
    }

    #if defined(VSDK_Client)
    bool Resource::Internal::register_resource(std::string name, const std::vector<Script>& scripts, const std::vector<std::string>& files, const std::vector<std::string>& models, const std::vector<std::string>& dependencies) {
        Tool::assert_main_thread("Resource::Internal::register_resource");
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            if (Internal::is_running(name)) return false;
            Manager::Resource::get_singleton() -> resources.erase(std::remove_if(Manager::Resource::get_singleton() -> resources.begin(), Manager::Resource::get_singleton() -> resources.end(), [&](const Manifest& m) { return m.ref == name; }), Manager::Resource::get_singleton() -> resources.end());
            Manifest manifest;
            manifest.ref = name;
            manifest.name = name;
            manifest.scripts = scripts;
            manifest.files = files;
            manifest.models = models;
            manifest.dependencies = dependencies;
            Manager::Resource::get_singleton() -> resources.push_back(std::move(manifest));
        }
        Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` registered from server — {} script(s), {} file(s), {} model(s)", name, scripts.size(), files.size(), models.size()));

        if (!Internal::is_pending(name)) {
            const uint32_t gen = Internal::lifecycle_get(name);
            Engine::Core::get_singleton() -> enqueue([name, gen]() {
                Engine::Core::get_singleton() -> enqueue([name, gen]() {
                    if (Internal::lifecycle_get(name) != gen) {
                        Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` deferred start skipped — newer stop/restart", name));
                        return;
                    }
                    Internal::start(name);
                });
            });
        }
        return true;
    }
    #else
    bool Resource::Internal::parse_manifest(Manifest& resource, Tool::YAML& manifest, const std::string& base, std::vector<std::string>& errors) {
        resource.name = manifest.get_str("name", resource.ref);
        resource.author = manifest.get_str("author", "");
        resource.version = manifest.get_str("version", "");
        resource.scripts.clear();
        resource.files.clear();
        resource.models.clear();
        resource.dependencies.clear();
        resource.script_hashes.clear();
        resource.file_hashes.clear();
        if (!manifest.has("scripts") || !manifest.get_root()["scripts"].is_seq()) return false;

        for (ryml::ConstNodeRef node : manifest.get_root()["scripts"]) {
            if (!node.is_map() || !Tool::YAML::has(node, "src") || !Tool::YAML::has(node, "type")) { errors.push_back("script entry missing `src` or `type`"); continue; }
            const std::string src = Tool::YAML::get_str(node, "src");
            const std::string type = Tool::YAML::get_str(node, "type");
            if (!Resource::Types.count(type)) { errors.push_back(fmt::format("script `{}` has invalid type `{}`", src, type)); continue; }
            auto expanded = Tool::File::glob(base, src);
            if (expanded.empty()) { errors.push_back(fmt::format("script pattern `{}` matched no files", src)); continue; }
            for (const auto& s : expanded) {
                resource.scripts.push_back({ s, type });
                resource.script_hashes[s] = Tool::File::hash(base, s);
            }
        }
        if (manifest.has("files") && manifest.get_root()["files"].is_seq()) {
            for (ryml::ConstNodeRef node : manifest.get_root()["files"]) {
                std::string file_pattern;
                node >> file_pattern;
                auto expanded = Tool::File::glob(base, file_pattern);
                if (expanded.empty()) { errors.push_back(fmt::format("file pattern `{}` matched no files", file_pattern)); continue; }
                for (const auto& f : expanded) {
                    resource.files.push_back(f);
                    resource.file_hashes[f] = Tool::File::hash(base, f);
                }
            }
        }
        if (manifest.has("dependencies") && manifest.get_root()["dependencies"].is_seq()) {
            for (ryml::ConstNodeRef node : manifest.get_root()["dependencies"]) {
                std::string dependency;
                node >> dependency;
                if (!Resource::is_name(dependency)) { errors.push_back(fmt::format("dependency `{}` has an invalid name", dependency)); continue; }
                if (dependency == resource.ref) { errors.push_back("resource cannot list itself as a dependency"); continue; }
                resource.dependencies.push_back(dependency);
            }
        }
        return errors.empty();
    }

    bool Resource::Internal::reload_manifest(const std::string& name, std::vector<std::string>& errors) {
        const std::string base = Resource::get_resource_base(name);
        try {
            if (!Tool::File::exists(base, "manifest.yaml")) { errors.push_back("manifest.yaml not found"); return false; }
        }
        catch (...) { errors.push_back("resource directory not found"); return false; }

        std::string content;
        try { content = Tool::File::read_text(base, "manifest.yaml"); }
        catch (...) { errors.push_back("failed to read manifest.yaml"); return false; }

        Tool::YAML manifest;
        try { manifest.parse(content); }
        catch (const std::exception& e) { errors.push_back(fmt::format("malformed yaml — {}", e.what())); return false; }

        std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
        auto it = std::find_if(Manager::Resource::get_singleton() -> resources.begin(), Manager::Resource::get_singleton() -> resources.end(), [&](const Manifest& m) { return m.ref == name; });
        if (it == Manager::Resource::get_singleton() -> resources.end()) { errors.push_back("resource not loaded"); return false; }
        return Internal::parse_manifest(*it, manifest, base, errors);
    }

    bool Resource::Internal::resolve_dependencies(const std::string& name, std::vector<std::string>& order, std::vector<std::string>& errors, std::vector<std::string>& stack) {
        auto cycle_start = std::find(stack.begin(), stack.end(), name);
        if (cycle_start != stack.end()) {
            std::string chain;
            for (auto it = cycle_start; it != stack.end(); ++it) chain += fmt::format("`{}` -> ", *it);
            chain += fmt::format("`{}`", name);
            errors.push_back(fmt::format("circular dependency detected: {}", chain));
            return false;
        }
        
        std::vector<std::string> dependencies;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            auto resource = Internal::get_resource(name);
            if (!resource) {
                errors.push_back(fmt::format("dependency `{}` not found", name));
                return false;
            }
            dependencies = resource -> dependencies;
        }
        stack.push_back(name);
        
        bool ok = true;
        for (const auto& dependency : dependencies) {
            if (std::find(order.begin(), order.end(), dependency) != order.end()) continue;
            bool already_running;
            {
                std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
                already_running = Internal::is_running(dependency);
            }
            if (already_running) continue;
            if (!Internal::resolve_dependencies(dependency, order, errors, stack)) ok = false;
        }
        stack.pop_back();
        if (ok) order.push_back(name);
        return ok;
    }

    Tool::Stack Resource::Internal::build_packet(const std::string& event, const std::string& name, const Manifest* manifest) {
        Tool::Stack packet = Tool::Stack::make_packet(Resource::Name, { 
            Tool::Stack_Value(event) 
        });
        packet.object["name"] = Tool::Stack_Value(name);
        if (manifest) {
            packet.object["run"] = Tool::Stack_Value(Internal::get_run_id(name));
            auto packed = Internal::pack_manifest(*manifest);
            packet.object["scripts"] = std::move(packed.object["scripts"]);
            packet.object["files"] = std::move(packed.object["files"]);
            packet.object["models"] = std::move(packed.object["models"]);
            packet.object["dependencies"] = std::move(packed.object["dependencies"]);
        }
        return packet;
    }
    #endif


    // Lifecycle //
    uint32_t Resource::Internal::lifecycle_bump(const std::string& name) {
        std::lock_guard<std::mutex> lock(state_mutex);
        return ++resource_lifecycle_gen[name];
    }

    uint32_t Resource::Internal::lifecycle_get(const std::string& name) {
        std::lock_guard<std::mutex> lock(state_mutex);
        auto it = resource_lifecycle_gen.find(name);
        return it == resource_lifecycle_gen.end() ? 0u : it -> second;
    }

    #if !defined(VSDK_Client)
    void Resource::Internal::finish_restart_cycle(const std::string& name) {
        bool again = false;
        {
            std::lock_guard<std::mutex> lock(state_mutex);
            resource_restarting.erase(name);
            if (resource_restart_pending.count(name)) {
                resource_restart_pending.erase(name);
                again = true;
            }
        }
        if (again) {
            Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` applying coalesced restart", name));
            Manager::Resource::get_singleton() -> restart(name);
        }
    }
    #endif


    // Checkers //
    bool Resource::Internal::is_loaded(const std::string& name) {
        return std::any_of(Manager::Resource::get_singleton() -> resources.begin(), Manager::Resource::get_singleton() -> resources.end(), [&](const Manifest& r) { return r.ref == name; });
    }

    bool Resource::Internal::is_running(const std::string& name) {
        return Manager::Resource::get_singleton() -> running.count(name) > 0;
    }

    #if defined(VSDK_Client)
    bool Resource::Internal::is_pending(const std::string& name) {
        return Manager::Asset::get_singleton() -> is_group_pending(name);
    }
    #endif


    // Getters //
    const Resource::Manifest* Resource::Internal::get_resource(const std::string& name) {
        for (const auto& resource : Manager::Resource::get_singleton() -> resources) {
            if (resource.ref == name) return &resource;
        }
        return nullptr;
    }

    std::vector<const Resource::Manifest*> Resource::Internal::get_all_resources() {
        std::vector<const Manifest*> result;
        result.reserve(Manager::Resource::get_singleton() -> resources.size());
        for (const auto& resource : Manager::Resource::get_singleton() -> resources) result.push_back(&resource);
        return result;
    }

    std::vector<const Resource::Manifest*> Resource::Internal::get_resources(State type) {
        std::vector<const Manifest*> result;
        switch (type) {
            case State::Loaded: {
                result.reserve(Manager::Resource::get_singleton() -> resources.size());
                for (const auto& r : Manager::Resource::get_singleton() -> resources) result.push_back(&r);
                break;
            }
            case State::Running: {
                result.reserve(Manager::Resource::get_singleton() -> running.size());
                for (const auto& name : Manager::Resource::get_singleton() -> running) result.push_back(get_resource(name));
                break;
            }
        }
        return result;
    }

    int32_t Resource::Internal::get_run_id(const std::string& name) {
        std::lock_guard<std::mutex> lock(state_mutex);
        auto it = run_ids.find(name);
        return it == run_ids.end() ? 0 : it -> second;
    }

    #if !defined(VSDK_Client)
    const std::string& Resource::Internal::get_package() {
        static const std::string package = []() -> std::string {
            std::string name;
            if (Tool::Singleplayer::is_active()) name = Tool::Singleplayer::get_options() -> package;
            if (name.empty()) name = Engine::Core::get_singleton() -> get_server_config().get_server_package();
            if (!name.empty() && !is_name(name)) {
                Tool::log("error", "Resource.manager", fmt::format("invalid package name `{}` — ignoring", name));
                name.clear();
            }
            return name;
        }();
        return package;
    }

    std::vector<std::string> Resource::Internal::get_package_bootstrap() {
        std::vector<std::string> result;
        try {
            Tool::YAML manifest;
            manifest.parse(Tool::File::read_text(Resource::get_resource_root_directory(), "manifest.yaml"));
            if (manifest.has("bootstrap") && manifest.get_root()["bootstrap"].is_seq()) {
                for (ryml::ConstNodeRef node : manifest.get_root()["bootstrap"]) {
                    std::string name;
                    node >> name;
                    result.push_back(name);
                }
            }
        }
        catch (const std::exception& e) { Manager::Resource::get_singleton() -> log("error", fmt::format("failed to read manifest of package `{}`\n> Reason: {}", Internal::get_package(), e.what())); }
        catch (...) { Manager::Resource::get_singleton() -> log("error", fmt::format("failed to read manifest of package `{}`", Internal::get_package())); }
        if (result.empty()) Manager::Resource::get_singleton() -> log("error", fmt::format("package `{}` has no `bootstrap` list — nothing to start", Internal::get_package()));
        return result;
    }
    #endif


    // Setters //
    #if defined(VSDK_Client)
    void Resource::Internal::set_run_id(const std::string& name, int32_t id) {
        std::lock_guard<std::mutex> lock(state_mutex);
        run_ids[name] = id;
    }
    #endif


    // Misc //
    bool Resource::Internal::start(std::string name) {
        Tool::assert_main_thread("Resource::Internal::start");
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            #if !defined(VSDK_Client)
            if (!Internal::is_loaded(name)) { Manager::Resource::get_singleton() -> log("error", fmt::format("cannot start `{}` — resource not loaded", name)); return false; }
            #endif
            if (Internal::is_running(name)) { Manager::Resource::get_singleton() -> log("error", fmt::format("cannot start `{}` — already running", name)); return false; }
            #if defined(VSDK_Client)
            if (Internal::is_pending(name)) { Manager::Resource::get_singleton() -> log("error", fmt::format("cannot start `{}` — already pending", name)); return false; }
            #endif
        }

        #if !defined(VSDK_Client)
        {
            std::vector<std::string> reload_errors;
            if (!Internal::reload_manifest(name, reload_errors)) {
                Internal::log_errors(name, "failed to start", reload_errors);
                return false;
            }
        }
        {
            std::vector<std::string> order;
            std::vector<std::string> errors;
            std::vector<std::string> stack;
            if (!Internal::resolve_dependencies(name, order, errors, stack)) {
                Internal::log_errors(name, "failed to start", errors);
                return false;
            }
            for (const auto& dependency : order) {
                if (dependency == name) continue;
                bool already_running;
                {
                    std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
                    already_running = Internal::is_running(dependency);
                }
                if (!already_running && !Internal::start(dependency)) {
                    Manager::Resource::get_singleton() -> log("error", fmt::format("cannot start `{}` — dependency `{}` failed to start", name, dependency));
                    return false;
                }
            }
        }
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            auto resource = Internal::get_resource(name);
            std::vector<std::string> asset_paths;
            for (const auto& file : resource -> files) asset_paths.push_back(fmt::format("resources/{}/{}", name, file));
            for (const auto& script : resource -> scripts) {
                if (script.type == "shared" || script.type == "client") asset_paths.push_back(fmt::format("resources/{}/{}", name, script.src));
            }
            Manager::Asset::get_singleton() -> register_assets(asset_paths, name);
            Manager::Asset::get_singleton() -> broadcast_manifest(-1, true);
        }
        #endif
        Internal::execute_resource(name);
        return true;
    }

    bool Resource::Internal::stop(std::string name) {
        Tool::assert_main_thread("Resource::Internal::stop");
        auto vm = Manager::Sandbox::get_singleton() -> get_vm();
        bool was_running;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            #if defined(VSDK_Client)
                Internal::lifecycle_bump(name);
                if (!Internal::is_running(name) && !Internal::is_pending(name)) {
                    Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` stop ignored — already stopped", name));
                    return true;
                }
                if (Internal::is_pending(name)) {
                    Manager::Asset::get_singleton() -> cancel_group(name);
                    Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` download cancelled", name));
                }
            #else
                if (!Internal::is_running(name)) {
                    Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` stop ignored — already stopped", name));
                    return true;
                }
                Manager::Asset::get_singleton() -> unregister_group(name);
            #endif

            was_running = Internal::is_running(name);
            if (was_running) {
                Manager::Resource::get_singleton() -> running.erase(name);
                #if !defined(VSDK_Client)
                Manager::Resource::get_singleton() -> resource_order.erase(std::remove(Manager::Resource::get_singleton() -> resource_order.begin(), Manager::Resource::get_singleton() -> resource_order.end(), name), Manager::Resource::get_singleton() -> resource_order.end());
                #endif
            }
            #if defined(VSDK_Client)
            Manager::Resource::get_singleton() -> resources.erase(std::remove_if(Manager::Resource::get_singleton() -> resources.begin(), Manager::Resource::get_singleton() -> resources.end(), [&](const Manifest& m) { return m.ref == name; }), Manager::Resource::get_singleton() -> resources.end());
            #endif
        }

        if (was_running) {
            vm -> clear_environment_id(name);
            #if defined(VSDK_Client)
            Engine::Model::unload_resource_models(name);
            Engine::Model::clear_spawn_queue_prefix(fmt::format(":{}/", name));
            #endif
        }
        Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` stopped", name));

        #if !defined(VSDK_Client)
            Engine::Core::get_singleton() -> enqueue([name]() {
                Manager::Network::get_singleton() -> broadcast(Internal::build_packet("resource:stop", name));
                Manager::Sandbox::get_singleton() -> signal("resource:stop", Tool::Stack_Value(name));
            });
        #else
            if (was_running) Manager::Sandbox::get_singleton() -> signal("resource:stop", Tool::Stack_Value(name));
        #endif
        return true;
    }

    void Resource::Internal::stop_all() {
        Tool::assert_main_thread("Resource::Internal::stop_all");
        Manager::Resource::get_singleton() -> log("sbox", "stopping all resources...");

        int count = 0;
        std::unordered_set<std::string> snapshot;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            snapshot = Manager::Resource::get_singleton() -> running;
            #if defined(VSDK_Client)
            for (const auto& resource : Manager::Resource::get_singleton() -> resources) {
                if (!snapshot.count(resource.ref) && Internal::is_pending(resource.ref)) snapshot.insert(resource.ref);
            }
            #endif
        }
        for (const auto& name : snapshot) if (stop(name)) count++;
        Manager::Resource::get_singleton() -> log("sbox", fmt::format("all resources stopped — {} resource(s) stopped", count));
    }

    #if !defined(VSDK_Client)
    void Resource::Internal::scan() {
        Tool::assert_main_thread("Resource::Internal::scan");
        std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
        Manager::Resource::get_singleton() -> log("sbox", "rescanning resources...");
        Manager::Resource::get_singleton() -> resources.clear();
        std::vector<std::string> contents;
        try { contents = Tool::File::contents(Resource::get_resource_root_directory(), Resource::get_resources_root(), true); }
        catch (...) { Manager::Resource::get_singleton() -> log("error", fmt::format("resource scan skipped — `{}/` directory not found", Resource::get_resources_root())); return; }

        std::unordered_map<std::string, int> resource_count;
        for (const auto& path : contents) resource_count[path.substr(path.find_last_of("/\\") + 1)]++;
        auto try_read = [](const std::string& base, const std::string& file, std::string& out) -> bool {
            try { out = Tool::File::read_text(base, file); return true; }
            catch (...) { return false; }
        };

        for (const auto& path : contents) {
            const std::string name = path.substr(path.find_last_of("/\\") + 1);
            if (!Resource::is_name(name)) { Manager::Resource::get_singleton() -> log("error", fmt::format("invalid resource name `{}` — skipping", name)); continue; }
            if (resource_count[name] > 1) { Manager::Resource::get_singleton() -> log("error", fmt::format("duplicate resource `{}` — skipping", name)); continue; }
            if (!Tool::File::exists(Resource::get_resource_base(name), "manifest.yaml")) continue;

            std::string content;
            if (!try_read(Resource::get_resource_base(name), "manifest.yaml", content)) { Manager::Resource::get_singleton() -> log("error", fmt::format("failed to read manifest of resource `{}` — skipping", name)); continue; }
            Tool::YAML manifest;
            try { manifest.parse(content); }
            catch (const std::exception& e) { Manager::Resource::get_singleton() -> log("error", fmt::format("malformed yaml in manifest of resource `{}` — skipping\n> Reason: {}", name, e.what())); continue; }
            Manifest resource;
            resource.ref = name;
            std::vector<std::string> errors;
            if (!Internal::parse_manifest(resource, manifest, Resource::get_resource_base(name), errors)) {
                if (!errors.empty()) {
                    Internal::log_errors(name, "skipped", errors);
                }
                else Manager::Resource::get_singleton() -> log("error", fmt::format("resource `{}` has no valid `scripts` section — skipping", name));
                continue;
            }
            Manager::Resource::get_singleton() -> resources.push_back(std::move(resource));
        }

        std::string report = fmt::format("scan complete — {} resource(s) loaded\n", Manager::Resource::get_singleton() -> resources.size());
        for (const auto& resource : Manager::Resource::get_singleton() -> resources) report += fmt::format("> `{}`\n", resource.ref);
        Manager::Resource::get_singleton() -> log("sbox", report);
        std::vector<std::string> stale;
        for (const auto& name : Manager::Resource::get_singleton() -> running) if (!Internal::is_loaded(name)) stale.push_back(name);
        for (const auto& name : stale) Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` no longer exists — stopping", name));
        if (!stale.empty()) {
            Engine::Core::get_singleton() -> enqueue([stale]() {
                for (const auto& name : stale) Internal::stop(name);
            });
        }
    }

    bool Resource::Internal::restart(std::string name) {
        Tool::assert_main_thread("Resource::Internal::restart");
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            if (!Internal::is_running(name)) { Manager::Resource::get_singleton() -> log("error", fmt::format("cannot restart `{}` — not running", name)); return false; }
        }

        std::unordered_map<std::string, std::string> old_script_hashes;
        std::unordered_map<std::string, std::string> old_file_hashes;
        std::vector<std::string> old_dependencies;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            const auto resource = Internal::get_resource(name);
            if (!resource) return false;
            old_script_hashes = resource -> script_hashes;
            old_file_hashes = resource -> file_hashes;
            old_dependencies = resource -> dependencies;
        }
        {
            std::vector<std::string> errors;
            if (!Internal::reload_manifest(name, errors)) {
                if (!errors.empty()) Internal::log_errors(name, "restart aborted", errors);
                else Manager::Resource::get_singleton() -> log("error", fmt::format("resource `{}` has no valid `scripts` section — skipping restart", name));
                return false;
            }
        }

        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            const auto resource = Internal::get_resource(name);
            if (!resource) return false;

            auto to_map = [](const std::vector<std::string>& values) {
                std::unordered_map<std::string, std::string> map;
                for (const auto& value : values) map[value] = value;
                return map;
            };

            auto diff = [](const std::unordered_map<std::string, std::string>& old_map, const std::unordered_map<std::string, std::string>& new_map, const std::string& label, std::vector<std::string>& changes) {
                for (const auto& [k, v] : old_map) {
                    if (!new_map.count(k)) changes.push_back(fmt::format("`{}` ({} deleted)", k, label));
                    else if (new_map.at(k) != v) changes.push_back(fmt::format("`{}` ({} modified)", k, label));
                }
                for (const auto& [k, v] : new_map) {
                    if (!old_map.count(k)) changes.push_back(fmt::format("`{}` ({} added)", k, label));
                }
            };

            std::vector<std::string> changes;
            diff(old_script_hashes, resource -> script_hashes, "script", changes);
            diff(old_file_hashes, resource -> file_hashes, "file", changes);
            diff(to_map(old_dependencies), to_map(resource -> dependencies), "dependency", changes);
            std::string report = fmt::format("resource `{}` restarted\n", name);
            if (changes.empty()) report += "> No changes detected";
            else {
                report += fmt::format("> Changes ({}):\n", changes.size());
                for (const auto& change : changes) report += fmt::format("> {}\n", change);
            }
            Manager::Resource::get_singleton() -> log("sbox", report);
        }
        {
            std::lock_guard<std::mutex> lock(state_mutex);
            if (resource_restarting.count(name)) {
                resource_restart_pending.insert(name);
                Manager::Resource::get_singleton() -> log("sbox", fmt::format("resource `{}` restart coalesced — already in progress", name));
                return true;
            }
            resource_restarting.insert(name);
        }

        stop(name);
        Engine::Core::get_singleton() -> enqueue([name]() {
            Engine::Core::get_singleton() -> enqueue([name]() {
                Engine::Core::get_singleton() -> enqueue([name]() {
                    Internal::start(name);
                    Internal::finish_restart_cycle(name);
                });
            });
        });
        return true;
    }

    void Resource::Internal::start_all() {
        Tool::assert_main_thread("Resource::Internal::start_all");
        Manager::Resource::get_singleton() -> log("sbox", "starting all resources...");

        int count = 0;
        std::vector<const Manifest*> all;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            all = Internal::get_all_resources();
        }
        for (auto resource : all) {
            {
                std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
                if (Internal::is_running(resource -> ref)) continue;
            }
            if (start(resource -> ref)) count++;
        }
        Manager::Resource::get_singleton() -> log("sbox", fmt::format("all resources started — {} resource(s) started", count));
    }

    void Resource::Internal::restart_all() {
        Tool::assert_main_thread("Resource::Internal::restart_all");
        Manager::Resource::get_singleton() -> log("sbox", "restarting all resources...");

        int count = 0;
        std::unordered_set<std::string> snapshot;
        {
            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
            snapshot = Manager::Resource::get_singleton() -> running;
        }
        for (const auto& name : snapshot) if (restart(name)) count++;
        Manager::Resource::get_singleton() -> log("sbox", fmt::format("all resources restarted — {} resource(s) restarted", count));
    }

    int32_t Resource::Internal::next_run_id(const std::string& name) {
        std::lock_guard<std::mutex> lock(state_mutex);
        return ++run_ids[name];
    }
    #endif
}

namespace Vital::Manager {
    // Managers //
    void Resource::init() {
        static bool initialized = false;
        if (initialized) return;
        initialized = true;
        
        #if defined(VSDK_Client)
            Tool::Event::bind("asset:group_ready", [this](Tool::Stack arguments) {
                if (!arguments.object.count("group")) return;
                const std::string name = arguments.object.at("group").as<std::string>();
                {
                    std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
                    if (!Internal::is_loaded(name) || Internal::is_running(name)) return;
                }
                log("sbox", fmt::format("resource `{}` all assets ready — executing scripts", name));
                Engine::Core::get_singleton() -> enqueue([name]() { Internal::start(name); });
            });

            Tool::Event::bind("network:packet", [this](Tool::Stack arguments) {
                if (!arguments.is_packet(Resource::Name)) return;
                if (arguments.array.empty() || !arguments.has("name")) return;

                const std::string message = arguments.array[0].as<std::string>();
                const std::string name = arguments.object.at("name").as<std::string>();
                if (message == "resource:start") {
                    std::vector<Script> scripts;
                    std::vector<std::string> files;
                    std::vector<std::string> models;
                    std::vector<std::string> dependencies;
                    Internal::unpack_manifest(arguments, scripts, files, models, dependencies);
                    log("sbox", fmt::format("resource `{}` start received from server", name));
                    const bool has_run = arguments.object.count("run") > 0;
                    const int32_t run = has_run ? arguments.object.at("run").as<int32_t>() : 0;
                    Engine::Core::get_singleton() -> enqueue([name, scripts, files, models, dependencies, has_run, run]() {
                        {
                            std::lock_guard<std::mutex> lock(Manager::Resource::get_singleton() -> mutex);
                            if (Internal::is_running(name)) return;
                        }
                        if (has_run) Internal::set_run_id(name, run);
                        Internal::register_resource(name, scripts, files, models, dependencies);
                    });
                }
                else if (message == "resource:stop") {
                    log("sbox", fmt::format("resource `{}` stop received from server", name));
                    Engine::Core::get_singleton() -> enqueue([name]() { 
                        Internal::stop(name); 
                    });
                }
            });
        #else
            scan();
    
            Engine::Core::get_singleton() -> enqueue([]() {
                const auto& server_config = Manager::Network::get_singleton() -> get_server_config();
                const std::vector<std::string> bootstrap = Internal::get_package().empty() ? server_config.get_bootstrap() : Internal::get_package_bootstrap();
                if (bootstrap.empty()) return;
                Manager::Resource::get_singleton() -> log("sbox", fmt::format("bootstrapping {} resource(s)...", bootstrap.size()));
                
                int count = 0;
                for (const auto& name : bootstrap) {
                    if (Manager::Resource::get_singleton() -> is_running(name)) continue;
                    if (Internal::start(name)) count++;
                }
                Manager::Resource::get_singleton() -> log("sbox", fmt::format("bootstrap complete — {} resource(s) started", count));
            });
    
            Tool::Event::bind("peer:join", [](Tool::Stack arguments) {
                if (arguments.array.empty()) return;
                const int peer_id = arguments.array[0].as<int32_t>();
                Engine::Core::get_singleton() -> enqueue([peer_id]() { Manager::Resource::get_singleton() -> sync(peer_id); });
            });

            Tool::Event::bind("network:packet", [](Tool::Stack arguments) {
                if (!arguments.is_packet(Resource::Name)) return;
                if (arguments.array.empty()) return;

                const std::string message = arguments.array[0].as<std::string>();
                if (message == "resource:ready") {
                    if (arguments.array.size() < 2 || !arguments.has("sender")) return;
                    const int32_t sender = arguments.object.at("sender").as<int32_t>();
                    const std::string resource_name = arguments.array[1].as<std::string>();
                    if (arguments.object.count("run") && arguments.object.at("run").as<int32_t>() != Internal::get_run_id(resource_name)) {
                        Manager::Resource::get_singleton() -> log("sbox", fmt::format("ignored stale ready for `{}` from peer {} (older run)", resource_name, sender));
                        return;
                    }
                    Manager::Sandbox::get_singleton() -> signal("peer:resource:start", Tool::Stack_Value(sender), Tool::Stack_Value(resource_name));
                }
            });
        #endif
    }

    #if !defined(VSDK_Client)
    void Resource::sync(int peer_id) const {
        Manager::Asset::get_singleton() -> broadcast_manifest(peer_id);
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& name : resource_order) {
            auto resource = Internal::get_resource(name);
            if (!resource) continue;
            Manager::Network::get_singleton() -> send(Internal::build_packet("resource:start", name, resource), peer_id);
        }
    }
    #endif


    // Checkers //
    bool Resource::is_name(const std::string& name) {
        if (name.empty() || !Tool::File::sanitize(name)) return false;
        for (const char c : name) {
            if (!std::isalnum(static_cast<unsigned char>(c)) && (c != '_')) return false;
        }
        return true;
    }

    bool Resource::is_type(const std::string& type) {
        return (type == "shared") || (type == Tool::get_platform());
    }

    bool Resource::is_loaded(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex);
        return Internal::is_loaded(name);
    }

    bool Resource::is_running(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex);
        return Internal::is_running(name);
    }

    #if defined(VSDK_Client)
    bool Resource::is_pending(const std::string& name) const {
        return Internal::is_pending(name);
    }
    #endif


    // Getters //
    const Resource::Manifest* Resource::get_resource(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex);
        return Internal::get_resource(name);
    }

    std::vector<const Resource::Manifest*> Resource::get_all_resources() const {
        std::lock_guard<std::mutex> lock(mutex);
        return Internal::get_all_resources();
    }

    std::vector<const Resource::Manifest*> Resource::get_resources(State type) const {
        std::lock_guard<std::mutex> lock(mutex);
        return Internal::get_resources(type);
    }

    int Resource::get_resource_count(State type) const {
        std::lock_guard<std::mutex> lock(mutex);
        return static_cast<int>(Internal::get_resources(type).size());
    }

    std::string Resource::get_resource_base(const std::string& name, bool require_running) {
        if (!is_name(name)) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "invalid resource name");
        if (require_running && !Manager::Resource::get_singleton() -> is_running(name)) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, fmt::format("resource `{}` not running", name));
        return fmt::format("{}/{}/{}", get_resource_root_directory(), get_resources_root(), name);
    }

    std::string Resource::get_resources_root() {
        #if defined(VSDK_Client)
            return Manager::Asset::get_singleton() -> get_resources_root();
        #endif
        return "resources";
    }

    std::string Resource::get_resource_root_directory() {
        #if !defined(VSDK_Client)
        if (!Internal::get_package().empty()) {
            if (!Tool::Singleplayer::is_active()) return Tool::get_directory("packages", Internal::get_package());
            return fmt::format("{}/resources/singleplayer/{}", Tool::to_std_string(Tool::to_godot_string(Tool::get_directory()).get_base_dir()), Internal::get_package());
        }
        #endif
        return Tool::get_directory();
    }

    std::string Resource::get_resource_from_vm(Vital::Sandbox::Machine* vm) {
        Tool::assert_main_thread("Resource::get_resource_from_vm");
        return vm -> get_environment_id();
    }

    std::pair<std::string, std::string> Resource::get_resource_scoped_path(Vital::Sandbox::Machine* vm, std::string path) {
        if (!path.empty() && path[0] == ':') {
            const size_t slash = path.find('/');
            if (slash == std::string::npos) throw Tool::Log::fetch("request-failed", Tool::Log::Type::error, "invalid resource-scoped path — missing `/` after name");
            const std::string target = path.substr(1, slash - 1);
            get_resource_base(target, true);
            return { target, path.substr(slash + 1) };
        }
        return { get_resource_from_vm(vm), path };
    }


    // Misc //
    bool Resource::start(std::string name) {
        Engine::Core::get_singleton() -> enqueue([name]() { Internal::start(name); });
        return true;
    }

    bool Resource::stop(std::string name) {
        Engine::Core::get_singleton() -> enqueue([name]() { Internal::stop(name); });
        return true;
    }

    void Resource::stop_all() {
        Engine::Core::get_singleton() -> enqueue([]() { Internal::stop_all(); });
    }

    #if !defined(VSDK_Client)
    void Resource::scan() {
        Engine::Core::get_singleton() -> enqueue([]() { Internal::scan(); });
    }

    bool Resource::restart(std::string name) {
        Engine::Core::get_singleton() -> enqueue([name]() { Internal::restart(name); });
        return true;
    }

    void Resource::start_all() {
        Engine::Core::get_singleton() -> enqueue([]() { Internal::start_all(); });
    }

    void Resource::restart_all() {
        Engine::Core::get_singleton() -> enqueue([]() { Internal::restart_all(); });
    }
    #endif
}
